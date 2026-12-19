# SPDX-License-Identifier: GPL-3.0-or-later
# opennice - open reimplementation of N.I.C.E. 2
"""Reader for n2_std's front-end project file `nice_2.dat` ("DLE-Project"), with an optional
static pass over `n2_std.exe` that recovers which hotspot of which dialog opens which dialog.

Usage:
    std_menus.py <game dir> [--exe] [--graph] [--json] [--check] [--dialog NAME] [--no-text]

    <game dir>   folder with nice_2.dat (masks are read from the .SYN files next to it,
                 n2_std.exe from the same folder when --exe is given)
    --exe        also scan n2_std.exe for the handler table and the per-hotspot actions
    --graph      transition graph: every way from dialog to dialog (opens, back, side menus,
                 requesters, page redirects) with its trigger and code address
    --json       machine-readable output (dialog -> widgets -> hotspot / action)
    --check      consistency checks (counts, references), exit code 1 on a failure
    --no-text    do not resolve |n| language references to text

File format: see docs/formats.md, section "nice_2.dat". Summary:
    u8 len + "DLE-Project v4", then the rest is one LZW stream (MSB-first codes of 9..14 bits,
    256 = reset, 257 = end, first free code 258, the width grows when the next free code reaches
    the current maximum). Decompressed: u8 len + "DLE-Project v3", u32 build, u32 unknown,
    u32 name count, u32 string count, u32 record bytes, names and strings (u16 length + bytes),
    the record stream (6-byte records: u16 name index, u32 string index), then one u32-size-
    prefixed blob per "(blob)" pair of the table section (table images).
Engine side (n2_std, German GOG 1.0.4): loader 0x460e70 (counts and tables), v2/v3/v4 switch
0x4612dc..0x46141e, LZW reader 0x4923a0 / 0x492460, handler table 0x582e68 ({name, object}),
dialog lookup by tree name 0x474280, "open dialog" post 0x4b6be0 (message 0x11), side menu
0x47a120, requester 0x479ea0, page redirect 0x47c100 / 0x47be90, back stack 0x47c130 / 0x47c1e0.
The scan follows compares in linear order, so the graph can hold edges that never happen at run
time (shared helpers); event codes: EVENTS below.
"""
import json
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

# ---------------------------------------------------------------- LZW and container

def unlzw(src, pos=0):
    """Decompress the LZW stream of a v4 project (reader 0x492460)."""
    out = bytearray()
    prefix = [0] * 0x4000
    suffix = bytearray(0x4000)
    width, maxc, free = 9, 0x1ff, 0x102
    buf = nbits = 0
    prev = None
    first = 0
    n = len(src)
    while True:
        while nbits <= 24:
            b = src[pos] if pos < n else 0xff      # the reader ORs -1 in at the end of the file
            pos += 1
            buf |= (b << (24 - nbits)) & 0xffffffff
            nbits += 8
        code = buf >> (32 - width)
        buf = (buf << width) & 0xffffffff
        nbits -= width
        if code == 0x101:
            break
        if prev is None:                           # first code after a reset is a literal
            out.append(code)
            prev = first = code
            continue
        if code == 0x100:
            width, maxc, free = 9, 0x1ff, 0x102
            prev = None
            continue
        stack = bytearray()
        c = code
        if code >= free:                           # code not yet in the table (KwKwK)
            stack.append(first)
            c = prev
        while c > 0xff:
            stack.append(suffix[c])
            c = prefix[c]
        stack.append(c)
        first = c
        out += stack[::-1]
        if free <= maxc:
            prefix[free] = prev
            suffix[free] = first
            free += 1
            if free == maxc and width < 14:
                width += 1
                maxc = (1 << width) - 1
        prev = code
    return bytes(out)


class Project:
    """Parsed project: objects (list of dicts), tables (dict name -> Table), counts."""

    def __init__(self, path):
        raw = open(path, 'rb').read()
        tag = raw[1:1 + raw[0]].decode('latin1')
        if tag == 'DLE-Project v4':
            d = unlzw(raw, 1 + raw[0])
            inner = d[1:1 + d[0]].decode('latin1')
            if inner != 'DLE-Project v3':
                raise ValueError('unexpected inner tag %r' % inner)
            p = 1 + d[0]
        elif tag == 'DLE-Project v3':
            d, p = raw, 1 + raw[0]
        else:
            raise ValueError('not a DLE-Project v3/v4 file: %r' % tag)
        self.version = tag
        self.build, self.param2 = struct.unpack_from('<II', d, p)
        p += 8
        nn, ns, nrec = struct.unpack_from('<III', d, p)
        p += 12

        def rs(p):
            n = struct.unpack_from('<H', d, p)[0]
            return d[p + 2:p + 2 + n].decode('latin1'), p + 2 + n
        self.names = []
        self.strings = []
        for _ in range(nn):
            s, p = rs(p)
            self.names.append(s)
        for _ in range(ns):
            s, p = rs(p)
            self.strings.append(s)
        if nrec % 6:
            raise ValueError('record stream not a multiple of 6 bytes')
        recs = [struct.unpack_from('<HI', d, p + i) for i in range(0, nrec, 6)]
        p += nrec
        self.n_records = len(recs)
        # objects
        self.objects = []
        cur = None
        i = 0
        while i < len(recs):
            k, v = recs[i]
            key, val = self.names[k], self.strings[v]
            i += 1
            if key == '::EOP':
                break
            if key == '::Object':
                cur = {'class': val}
                self.objects.append(cur)
            else:
                cur[key] = val
        # tables: base.*, then per table tbl.* / (blob) pairs / prop.* records, '::seq_end' separators
        self.tables = {}
        self.table_order = []
        t = None
        blob = []
        for k, v in recs[i:]:
            key, val = self.names[k], self.strings[v]
            if key == 'tbl.Name':
                t = Table(val)
                self.table_order.append(t)
            elif key.startswith('tbl.'):
                t.head[key[4:]] = int(val)
            elif key == '(blob)':
                blob.append((t, val))
            elif key == 'prop.m_sName':
                t.props.append([val])
            elif key.startswith('prop.'):
                t.props[-1].append(int(val))
        # blobs follow the record stream in order: u32 size + bytes
        for j in range(0, len(blob), 2):
            tb, bname = blob[j]
            size = int(blob[j + 1][1])
            n = struct.unpack_from('<I', d, p)[0]
            if n != size:
                raise ValueError('blob size mismatch in table %r' % tb.name)
            tb.images[bname] = d[p + 4:p + 4 + n]
            p += 4 + n
        self.tail = len(d) - p
        for tb in self.table_order:
            if tb.name:
                self.tables[tb.name] = tb
        self._lang = None

    # tree: level 1 project, 2 group, 3 dialog, 4 component
    def dialogs(self):
        out = []
        group = None
        for o in self.objects:
            lvl = o.get('::CLevel')
            if lvl == '2':
                group = o.get('Gruppe.m_Name', '')
            elif lvl == '3':
                o['_group'] = group
                o['_children'] = []
                out.append(o)
            elif lvl == '4' and out:
                out[-1]['_children'].append(o)
        return out

    def lang(self):
        """Language table named in Project.m_ProjektParam (lang_table/lang_index/lang_text)."""
        if self._lang is None:
            par = dict(re.findall(r'\((\w+)=([^)]*)\)', self.objects[0].get('Project.m_ProjektParam', '')))
            tb = self.tables.get(par.get('lang_table', ''))
            self._lang = {}
            if tb:
                for r in tb.rows():
                    try:
                        self._lang[int(r[par.get('lang_index', 'Index')])] = r[par.get('lang_text', '')]
                    except (ValueError, KeyError):
                        pass
        return self._lang

    def text(self, title, limit=32):
        """Resolve '|n|' language references in a title; other |...| bindings stay as they are."""
        def rep(m):
            s = self.lang().get(int(m.group(1)))
            return s if s is not None else m.group(0)
        s = re.sub(r'\|(\d+)\|', rep, title).replace('\r', ' ').replace('\n', ' ')
        return s if len(s) <= limit else s[:limit - 1] + '~'


class Table:
    """Embedded database table: header fields, properties [name, offset, max size, type], images."""

    def __init__(self, name):
        self.name = name
        self.head = {}
        self.props = []
        self.images = {}

    def rows(self):
        img = self.images.get('tbl.m_Image', b'')
        rs = self.head.get('m_nRecordSize', 0)
        out = []
        for r in range(self.head.get('m_nRecords', 0) if rs else 0):
            rec = {}
            for name, off, size, typ in self.props:
                raw = img[r * rs + off:r * rs + off + size]
                if typ == 10:                         # text, NUL terminated
                    rec[name] = raw.split(b'\0')[0].decode('latin1')
                elif size == 2:
                    rec[name] = struct.unpack('<h', raw)[0]
                elif size == 4:
                    rec[name] = struct.unpack('<i', raw)[0]
                else:
                    rec[name] = raw.hex()
            out.append(rec)
        return out


# ---------------------------------------------------------------- hotspot masks

class Masks:
    """Scene masks: 8-bit colour-mapped TGA inside <folder>\\<folder>.SYN; pixel value = hotspot index."""

    def __init__(self, game_dir):
        self.dir = game_dir
        self.cache = {}

    def get(self, rel):
        key = rel.lower()
        if key in self.cache:
            return self.cache[key]
        img = None
        parts = rel.replace('/', '\\').split('\\')
        folder = os.path.join(self.dir, *parts[:-1])
        cands = [os.path.join(folder, parts[-2] + '.SYN')] if len(parts) > 1 else []
        try:
            import synlib
            for c in cands:
                if os.path.exists(c):
                    data = synlib.SynFile(c).get(parts[-1])
                    img = self._tga(data)
                    break
            if img is None and os.path.exists(os.path.join(self.dir, *parts)):
                img = self._tga(open(os.path.join(self.dir, *parts), 'rb').read())
        except (KeyError, ValueError, ImportError, OSError):
            img = None
        self.cache[key] = img
        return img

    @staticmethod
    def _tga(d):
        idl, cmt, it, cf, cl, cd, x0, y0, w, h, bpp, desc = struct.unpack_from('<BBBHHBHHHHBB', d, 0)
        if it != 1 or bpp != 8:
            return None
        off = 18 + idl + (cl * cd + 7) // 8 if cmt else 18 + idl
        return (w, h, desc & 0x20, d[off:off + w * h])

    @staticmethod
    def at(img, x, y):
        w, h, top, px = img
        if not (0 <= x < w and 0 <= y < h):
            return 0
        return px[(y if top else h - 1 - y) * w + x]


# ---------------------------------------------------------------- n2_std.exe scan

HANDLER_TABLE = 0x582e68     # {char *name, handler object *}, zero terminated
FIND_DIALOG = 0x474280       # (tree name, source file, line) -> dialog
POST = 0x4b6be0              # (this, message, wparam, lparam); message 0x11 = open dialog
EVENT_SLOT = 5               # vtable slot of the handler's event function
EV_HOTSPOT = 8               # event code of a hotspot click; +0x10 = hotspot index
SIDE_MENU = 0x47a120         # (tree name, flag): side menu pulled in at a screen edge, runs over the content
REQUESTER = 0x479ea0         # (Requester table Name, ...): modal requester, dialog = the row's Dialog field
REDIRECT = 0x47be90          # switch to the dialog named in variable RedirectToDialog (then cleared)
REDIRECT_SET = 0x47c100      # (tree name): RedirectToDialog = name (side menu page change)
PUSH_BACK = 0x47c130         # (tree name): CallingFrom = name, pushed on the back stack (30 x 30 B, 0x65bf98)
BACK_TOP = 0x47c1e0          # name on top of the back stack ("back to the caller")
SWITCH = 0x47a170            # engine: run a dialog (used by the four above; not a handler action)
BASE_EVENT = 0x478950        # base class event function every handler calls first
VAR_GET = 0x460330           # (name): named variable of the store 0x65c320
VAR_SET_STR = 0x48a190       # variable = string
VAR_SET_INT = 0x46e5d0       # variable = integer
CUR_CONTENT = 0x65bf3c       # current content dialog: a side menu posts "open" with it to close itself
APP_INIT = 0x519850          # loads nice_2.dat, then opens STARTDIALOG (0x519b52)
KEYS = {0x1b: 'Esc', 0xd: 'Enter', 0x70: 'F1', 0x77: 'F8', 0x7b: 'F12'}
# event codes (event +8); +0xc word parameter, +0x10 long parameter, +0x18 / +0x1c mouse x / y
EVENTS = {
    0: 'other window message (0x4a9310 default)',
    1: 'mouse move (WM_MOUSEMOVE; 0x4a9310)',
    2: 'left button down (WM_LBUTTONDOWN)',
    3: 'left button up (WM_LBUTTONUP)',
    4: 'left double click (WM_LBUTTONDBLCLK)',
    6: 'key down (WM_KEYDOWN, +0xc virtual key; base handler: F1 help, F8 version, F12 screenshot)',
    7: 'mouse over a hotspot (scene 0x491280 turns 1 into 7, +0x10 index)',
    8: 'hotspot click (scene turns 2 into 8, +0x10 index)',
    9: 'hotspot double click (scene turns 4 into 9)',
    0xb: 'idle: no input queued (event fetch 0x4aa7b0, 0x4aaccf) [i]',
    0xe: 'close: the run loop 0x4ad440 ends the dialog',
    0xf: 'event media: base handler plays the EreignisMedien entry (0x479b30)',
    0x10: 'dialog opened (posted by the run loop 0x4ad440 with +0xc 0xffff, +0x10 -1)',
    0x11: 'open dialog +0x10: the run loop closes the current dialog and runs that one',
    0x12: 'character typed (WM_CHAR, +0xc char; Esc 0x1b = back, Enter 0x0d = next on some pages)',
    0x13: 'mouse event forwarded to a child component in its own coordinates (0x4adcd5) [i]',
    0x14: 'video finished (MS_S_ENDOFSTREAM from the stream update, 0x4b2e9b / 0x4b3397)',
    0x15: 'timer tick of a handler timer (timer object 0x52efd0; 4, 64 or 128 ms)',
    0x16: 'refresh unit texts (kW / km/h conversion, base handler 0x478e30)',
    0x17: 'child dialog started (sent to the parent, +0x10 child)',
    0x19: 'application: flush the event queue (0x4aa200)',
    0x1a: 'application: dialog switched (0x4aa200, from the run loop)',
    0x2b7f: 'register a sub-object with the dialog (base handler)',
    0xdf17: 'session lost (SESSIONAUSWAHL posts it to itself, 0x4daeb4; shows the SessionEnde requester)',
    0xedf6: 'one-shot 4 s timer of SPIELMODI (0x4d37f0)',
}


class ExeScan:
    """Static, heuristic scan of n2_std.exe (needs pefile and capstone from the venv)."""

    def __init__(self, path):
        import pefile
        import capstone
        pe = pefile.PE(path)
        self.base = pe.OPTIONAL_HEADER.ImageBase
        self.img = pe.get_memory_mapped_image()
        text = pe.sections[0]
        va = self.base + text.VirtualAddress
        md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        md.skipdata = True
        self.ins = [(i.address, i.mnemonic, i.op_str)
                    for i in md.disasm(text.get_data()[:text.Misc_VirtualSize], va)]
        self.pos = {a: k for k, (a, _, _) in enumerate(self.ins)}
        self.calls = {}
        for k, (a, m, o) in enumerate(self.ins):
            if m == 'call' and o.startswith('0x'):
                self.calls.setdefault(int(o, 16), []).append(a)

    def u32(self, a):
        return struct.unpack_from('<I', self.img, a - self.base)[0]

    def cstr(self, a):
        try:
            o = a - self.base
            return self.img[o:self.img.index(b'\0', o)].decode('latin1')
        except (ValueError, IndexError):
            return None

    def handlers(self):
        """[(LH name, object, constructor, vtable, event function)] from the handler table."""
        out = []
        a = HANDLER_TABLE
        while self.u32(a):
            name, obj = self.cstr(self.u32(a)), self.u32(a + 4)
            ctor = vt = None
            pat = 'ecx, 0x%x' % obj
            for k, (ia, m, o) in enumerate(self.ins):        # static init: mov ecx, obj / call ctor
                if m == 'mov' and o == pat and self.ins[k + 1][1] == 'call':
                    ctor = int(self.ins[k + 1][2], 16)
                    break
            if ctor is not None:
                k = self.pos.get(ctor)
                if k is None:                                # ctor not on an instruction boundary
                    k = self._resync(ctor)
                for ia, m, o in self.ins[k:k + 80]:
                    mm = re.match(r'dword ptr \[e\w\w\], (0x5[0-9a-f]{5})$', o)
                    if m == 'mov' and mm:
                        vt = int(mm.group(1), 16)
                    if m == 'ret':
                        break
            ev = self.u32(vt + 4 * EVENT_SLOT) if vt else None
            out.append((name, obj, ctor, vt, ev))
            a += 8
        return out

    def _resync(self, addr):
        import capstone
        md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        o = addr - self.base
        extra = [(i.address, i.mnemonic, i.op_str) for i in md.disasm(self.img[o:o + 0x400], addr)]
        k = len(self.ins)
        self.ins += extra
        for j, (a, _, _) in enumerate(extra):
            self.pos.setdefault(a, k + j)
        return k

    def _fn_end(self, k):
        """Index after the function that starts at instruction k (next entry or padding run)."""
        starts = self._starts()
        a = self.ins[k][0]
        j = k + 1
        while j < len(self.ins) and self.ins[j][0] not in starts and self.ins[j][0] > a:
            j += 1
        return j

    def _starts(self):
        if not hasattr(self, '_st'):
            self._st = set(self.calls)
            for k in range(1, len(self.ins)):     # MSVC pads functions to 16 bytes with nop / int3
                a, m, _ = self.ins[k]
                if a % 16 == 0 and m not in ('nop', 'int3') and self.ins[k - 1][1] in ('nop', 'int3'):
                    self._st.add(a)
        return self._st

    def _private(self, entry, seen):
        """The event function plus helpers that are only called from inside the set."""
        seen.add(entry)
        k = self.pos.get(entry)
        if k is None:
            return seen
        for ia, m, o in self.ins[k:self._fn_end(k)]:
            if m == 'call' and o.startswith('0x'):
                t = int(o, 16)
                if t in seen or not (0x46e000 < t < 0x520000):
                    continue
                owners = {self._owner(c) for c in self.calls.get(t, [])}
                if owners <= seen:
                    self._private(t, seen)
        return seen

    def _owner(self, addr):
        """Nearest function start at or before addr."""
        import bisect
        starts = self._starts()
        if getattr(self, '_sorted_n', -1) != len(starts):
            self._sorted = sorted(starts)
            self._sorted_n = len(starts)
        j = bisect.bisect_right(self._sorted, addr)
        return self._sorted[j - 1] if j else None

    def _value(self, k, op):
        """Value of an operand at instruction k: immediate, or a register's last constant load."""
        op = op.strip()
        if re.match(r'^(0x[0-9a-f]+|\d+)$', op):
            return int(op, 0)
        if not re.match(r'^e[a-z]{2}$', op):
            return None
        for j in range(k - 1, max(0, k - 400), -1):
            a, m, o = self.ins[j]
            if m == 'call' and op in ('eax', 'ecx', 'edx'):
                return None
            if o.startswith(op + ','):
                mm = re.match(r'^e\w\w, (0x[0-9a-f]+|\d+)$', o)
                if m == 'mov' and mm:
                    return int(mm.group(1), 0)
                if m == 'xor' and o == '%s, %s' % (op, op):
                    return 0
                return None
            if m in ('inc', 'dec', 'pop', 'neg', 'not') and o == op:
                return None
        return None

    def _push_arg(self, k, n=0):
        """Operand of the n-th push before instruction k (0 = the last one, i.e. the first argument)."""
        j = k - 1
        while j > k - 24:
            m, o = self.ins[j][1], self.ins[j][2]
            if m == 'call':
                return None, j
            if m == 'push':
                if n == 0:
                    return o, j
                n -= 1
            j -= 1
        return None, j

    def _str_arg(self, k, n=0):
        o, j = self._push_arg(k, n)
        if o and re.match(r'^0x5[0-9a-f]{5}$', o):
            return self.cstr(int(o, 16))
        return None

    def _local(self, f):
        """Items of one function in code order: (event, hotspot, var test, kind, value, address).
        kind: open (dialog by tree name, then posted with message 0x11; value None = name in a
        register, 'BACK' = top of the back stack), side, requester, redirect, content (side menu
        closes back to the content dialog), calling (CallingFrom / back stack push), var (variable
        set, 'name=value'), write (global 0x6xxxxx written), call (value = target)."""
        if f in self._lc:
            return self._lc[f]
        out = []
        self._lc[f] = out
        k0 = self.pos.get(f)
        if k0 is None:
            return out
        ev = hs = cond = None
        loaded = {}                       # register -> '8' / '0x10' (event field it holds)
        for k in range(k0, self._fn_end(k0)):
            a, m, o = self.ins[k]
            mm = re.match(r'(e\w\w|ax|cx|dx), (?:dword|word) ptr \[e\w\w \+ (8|0xc|0x10)\]$', o)
            if m in ('mov', 'movzx') and mm:
                r = mm.group(1)
                loaded['e' + r if len(r) == 2 else r] = mm.group(2)
                continue
            if m == 'cmp':
                mm = re.match(r'(?:dword|word) ptr \[e\w\w \+ (8|0xc|0x10)\], (\S+)$', o)
                field = v = None
                if mm:
                    field, v = mm.group(1), self._value(k, mm.group(2))
                else:
                    mm = re.match(r'(e\w\w|ax|cx|dx), (\S+)$', o)
                    r = mm and (('e' + mm.group(1)) if len(mm.group(1)) == 2 else mm.group(1))
                    if mm and r in loaded:
                        field, v = loaded[r], self._value(k, mm.group(2))
                    elif mm and mm.group(2) in loaded:
                        field, v = loaded[mm.group(2)], self._value(k, mm.group(1))
                if field == '8':
                    if v != ev:
                        hs = None                 # a new event test starts a new hotspot / key test
                    ev = v
                elif field == '0x10':
                    hs = v
                elif field == '0xc' and ev in (6, 0x12) and v is not None:
                    hs = KEYS.get(v, 'key 0x%x' % v)    # key events: the key instead of a hotspot
                continue
            mm = re.match(r'(e\w\w)\b', o)
            if mm and m not in ('push', 'cmp', 'test') and mm.group(1) in loaded:
                del loaded[mm.group(1)]       # register overwritten
                continue
            if m == 'mov':
                mm = re.match(r'(?:byte|word|dword) ptr \[(0x6[0-9a-f]{5})\], ', o)
                if mm:
                    out.append((ev, hs, cond, 'write', int(mm.group(1), 16), a))
                continue
            if m != 'call' or not o.startswith('0x'):
                continue
            t = int(o, 16)
            item = None
            if t == FIND_DIALOG:
                arg, j = self._push_arg(k)
                name = None
                if arg and arg.startswith('0x5'):
                    name = self.cstr(int(arg, 16))
                    if name and name.lower().endswith('.cpp'):
                        name = None
                elif arg:
                    if any(self.ins[i][1] == 'call' and self.ins[i][2] == '0x%x' % BACK_TOP
                           for i in range(max(0, j - 8), j)):
                        name = 'BACK'
                    else:                     # name copied into a string object just before
                        for i in range(j - 1, max(0, j - 14), -1):
                            mm = re.match(r'^(0x5[0-9a-f]{5})$', self.ins[i][2])
                            if self.ins[i][1] == 'push' and mm:
                                t2 = self.cstr(int(mm.group(1), 16))
                                if t2 and t2.lower().endswith('.cpp'):
                                    continue          # the source file argument
                                if t2 and re.match(r'^[A-Z0-9]+$', t2):
                                    name = t2
                                break
                item = ('open', name)
                for i in range(k - 1, max(0, k - 40), -1):   # other branches: push name / jmp call
                    if self.ins[i][1] == 'jmp' and self.ins[i][2] == '0x%x' % a \
                            and self.ins[i - 1][1] == 'push' and self.ins[i - 1][2].startswith('0x5'):
                        alt = self.cstr(int(self.ins[i - 1][2], 16))
                        if alt and alt != name:
                            out.append((ev, hs, cond, 'open', alt, a))
            elif t == REDIRECT_SET:
                item = ('redirect', self._str_arg(k))
            elif t == SIDE_MENU:
                item = ('side', self._str_arg(k))
            elif t == REQUESTER:
                item = ('requester', self._str_arg(k))
            elif t == REDIRECT:
                item = ('redirect', None)
            elif t == PUSH_BACK:
                item = ('calling', self._str_arg(k))
            elif t == POST:
                msg, _ = self._push_arg(k, 1)
                lp, j = self._push_arg(k, 3)
                if msg == '0x11' and lp:
                    src = lp
                    if re.match(r'^e\w\w$', lp):
                        for i in range(j - 1, max(0, j - 10), -1):
                            if self.ins[i][2].startswith(lp + ','):
                                src = self.ins[i][2].split(', ', 1)[1]
                                break
                    if src == 'dword ptr [0x%x]' % CUR_CONTENT:
                        item = ('content', None)
            elif t == VAR_GET:
                name = self._str_arg(k)
                nxt = [self.ins[i] for i in range(k + 1, min(k + 4, len(self.ins)))]
                setter = next((x for x in nxt if x[1] == 'call'), None)
                if name and setter and setter[2] in ('0x%x' % VAR_SET_STR, '0x%x' % VAR_SET_INT):
                    v = self._str_arg(k, 1) if setter[2] == '0x%x' % VAR_SET_STR else \
                        self._value(k, self._push_arg(k, 1)[0] or '')
                    item = ('var', '%s=%s' % (name, v))
                elif name:                    # a read: remember the compared constant if any
                    for i in range(k + 1, min(k + 10, len(self.ins))):
                        mm = re.match(r'^esi, (0x5[0-9a-f]{5})$', self.ins[i][2])
                        if self.ins[i][1] == 'mov' and mm:
                            cond = '%s=%s' % (name, self.cstr(int(mm.group(1), 16)))
                            break
                    else:
                        cond = name
            elif 0x46e000 < t < 0x540000:
                item = ('call', t)
            if item:
                out.append((ev, hs, cond) + item + (a,))
        return out

    def set_event_fns(self, fns):
        """All handler event functions: the expansion does not walk from one handler into another."""
        self._lc, self._xc = {}, {}
        self._evfns = set(fns)
        self._starts().update(self._evfns)

    STOP = (FIND_DIALOG, POST, SIDE_MENU, REQUESTER, REDIRECT, REDIRECT_SET, PUSH_BACK, BACK_TOP, SWITCH, BASE_EVENT)

    def _expand(self, f, depth=0, path=()):
        """Transition items reachable from f through calls (at most 6 levels); the event,
        hotspot and variable test of a call site apply to callee items that have none."""
        if f in path or depth > 6:
            return []
        if depth and f in self._xc:
            return self._xc[f]
        out = []
        for ev, hs, cond, kind, val, a in self._local(f):
            if kind == 'write':
                continue
            if kind == 'call':
                if val in self.STOP or val in self._evfns:
                    continue
                for e2, h2, c2, k2, v2, a2 in self._expand(val, depth + 1, path + (f,)):
                    out.append((e2 if e2 is not None else ev, h2 if h2 is not None else hs,
                                c2 if c2 is not None else cond, k2, v2, a2))
            else:
                out.append((ev, hs, cond, kind, val, a))
        if depth:
            self._xc[f] = out
        return out

    def actions(self, entry):
        """[(event, hotspot, var test, kind, value, address)] of a handler's event function:
        transitions (see _local) found through all calls, globals written ('write') only in the
        handler's private helpers. event / hotspot are the nearest preceding compares of the
        event's +8 / +0x10 fields (None when not found); var test = the last variable read
        before it ('name=compared string'). Heuristic: linear code order, no branch tracking."""
        if not hasattr(self, '_lc'):
            self.set_event_fns([entry])
        self._starts().add(entry)                 # reached through the vtable only, never called
        out = []
        for f in sorted(self._private(entry, set())):
            out += [x for x in self._local(f) if x[3] == 'write']
        return self._expand(entry) + out


# ---------------------------------------------------------------- report

def _int(s, default=0):
    try:
        return int(s)
    except (TypeError, ValueError):
        return default


MEDIA_KEYS = ('Picture.m_sPicture', 'Scene.m_sScenePicture', 'Video.m_sName',
              'FLIAnim.m_FLINAME', 'VisComp.m_SoundName')


def build(game_dir, use_exe=False, texts=True):
    prj = Project(os.path.join(game_dir, 'nice_2.dat'))
    masks = Masks(game_dir)
    tips = {}
    hs_table = prj.tables.get('{intern:hotspots}')
    if hs_table:
        for r in hs_table.rows():
            tips.setdefault((r['Key'], r['Index']), r.get('MainText', ''))
    scan = handlers = None
    if use_exe:
        scan = ExeScan(os.path.join(game_dir, 'n2_std.exe'))
        handlers = {h[0]: h for h in scan.handlers()}
        scan._starts().update(h[4] for h in handlers.values() if h[4])
        scan.set_event_fns(h[4] for h in handlers.values() if h[4])
    acts_cache = {}
    out = []
    for dl in prj.dialogs():
        rec = {
            'name': dl.get('Dialog.m_Name', ''), 'tree': dl.get('Spec.m_NameInTree', ''),
            'id': _int(dl.get('VisComp.m_nID')), 'group': dl.get('_group', ''),
            'handler': dl.get('Dialog.m_sHandlerName', ''), 'table': dl.get('Dialog.m_sTable', ''),
            'rect': [_int(dl.get('VisComp.m_n' + c)) for c in 'XYWH'], 'widgets': [],
        }
        scene = next((c for c in dl['_children'] if c['class'] == 'Scene'), None)
        mask = None
        if scene:
            rec['background'] = scene.get('Scene.m_sScenePicture', '')
            rec['mask'] = scene.get('Scene.m_sMaskPicture', '')
            rec['hotspot_key'] = scene.get('Scene.m_sHotSpotID', '')
            if not rec['mask'].startswith('<<'):
                mask = masks.get(rec['mask'])
            rec['mask_found'] = mask is not None
        sx = sy = 1
        if mask and scene:
            sx = max(1, round(int(scene.get('VisComp.m_nW', 640)) / mask[0]))
            sy = max(1, round(int(scene.get('VisComp.m_nH', 480)) / mask[1]))
        used = set()
        for c in dl['_children']:
            w = {'class': c['class'], 'name': c.get('Spec.m_NameInTree', ''),
                 'id': _int(c.get('VisComp.m_nID')),
                 'rect': [_int(c.get('VisComp.m_n' + k)) for k in 'XYWH']}
            t = c.get('VisComp.m_sTitle', '')
            if t and c['class'] in ('Label', 'EditField'):
                w['title'] = t
                if texts:
                    w['text'] = prj.text(t)
            for k in MEDIA_KEYS:                 # objects carry every class's fields: use the own ones
                own = k.split('.')[0] in ('VisComp', c['class'].replace('FLI_Anim', 'FLIAnim'))
                if own and c.get(k) and not c[k].startswith('<<'):
                    w['media'] = c[k]
            if c['class'] == 'SubDialog':
                w['bind'] = {k[7:]: c[k] for k in ('SubDlg.m_sTable', 'SubDlg.m_sGuard', 'SubDlg.m_sComps')
                             if c.get(k)}
            if c.get('VisComp.m_bVisible') == '0':
                w['hidden'] = True
            if mask and c['class'] in ('Label', 'Picture', 'EditField', 'OneBitAnim'):
                x, y, ww, hh = w['rect']
                idx = Masks.at(mask, (x + ww // 2) // sx, (y + hh // 2) // sy)
                if idx:
                    w['hotspot'] = idx
                    used.add(idx)
            rec['widgets'].append(w)
        if mask:
            rec['hotspots'] = sorted(set(mask[3]) - {0})
            if texts and scene:
                rec['tips'] = {i: prj.text(tips[(rec['hotspot_key'], i)], 40)
                               for i in rec['hotspots'] if (rec['hotspot_key'], i) in tips}
        if handlers is not None and rec['handler'] in handlers:
            h = handlers[rec['handler']]
            rec['event_fn'] = h[4]
            if h[4] not in acts_cache:
                acts_cache[h[4]] = scan.actions(h[4]) if h[4] else []
            rec['actions'] = [{'event': e, 'hotspot': s, 'var': c, 'kind': kd,
                               'target': ('0x%x' % v if kd == 'write' else v), 'at': '0x%x' % a}
                              for e, s, c, kd, v, a in acts_cache[h[4]]]
        out.append(rec)
    return prj, out, handlers


# transitions made by engine code rather than by a dialog handler: (source, target, kind, trigger, address)
ENGINE_EDGES = [
    ('(start)', 'STARTDIALOG', 'open', 'app init after loading nice_2.dat', APP_INIT),
    ('*', 'ERRORWINDOW', 'side', 'key F8 in any dialog: version text (base handler 0x47a9c0)', 0x47ac51),
    ('*', 'EddiHilfe', 'requester', 'key F1 in any dialog: help requester (base handler 0x47a9c0)', 0x47aa13),
]
# dialogs no transition reaches, and why
EXPLAINED = {
    'FoxHuntSession': 'no handler, no tree name, no code reference: unused template',
    'RTypKosten': 'requester type without handler; no Requester table row names it: unused',
}
EV_SHORT = {1: 'mouse move', 2: 'button down', 3: 'button up', 4: 'double click', 6: 'key down',
            7: 'hover', 8: 'click', 9: 'double click', 0xb: 'idle', 0xf: 'media', 0x10: 'opened',
            0x12: 'char', 0x14: 'video end', 0x15: 'timer', 0x16: 'units', 0xedf6: 'timer 4 s'}


def _trigger(a):
    ev, hs, var = a.get('event'), a.get('hotspot'), a.get('var')
    s = EV_SHORT.get(ev, 'event %s' % ev if ev is not None else 'code')
    if hs is not None and ev in (7, 8, 9):
        s += ' %s' % hs
    elif isinstance(hs, str):
        s += ' %s' % hs
    if ev in (1, 7) and a['kind'] == 'side':
        s = 'mouse at the screen edge'
    if var:
        s += ' [%s]' % var
    return s


def graph(prj, dialogs):
    """Transition edges [(source, target, kind, trigger, address)] from the scan plus the engine's
    own transitions. kind: open (replaces the content dialog), side (side menu over it), requester
    (modal), back (top of the back stack: every dialog that pushed itself before opening the
    source). HAUPTMENU also leads to MSHAUPTMENUE (0x474280 swaps the name in multiplayer)."""
    req = {}
    tb = prj.tables.get('Requester')
    if tb:
        req = {r['Name']: r['Dialog'] for r in tb.rows()}
    callers = {}                       # target -> names pushed with PUSH_BACK before opening it
    for d in dialogs:
        pushed = {a['target'] for a in d.get('actions', []) if a['kind'] == 'calling' and a['target']}
        for a in d.get('actions', []):
            if a['kind'] == 'open' and a['target'] not in (None, 'BACK'):
                callers.setdefault(a['target'], set()).update(pushed)
    edges = list(ENGINE_EDGES)
    for d in dialogs:
        src = d['tree'] or d['name']
        for a in d.get('actions', []):
            k, t = a['kind'], a['target']
            at = int(a['at'], 16)
            if k == 'open' and t == 'BACK':
                for c in sorted(callers.get(src, ())) or ['(caller)']:
                    edges.append((src, c, 'back', _trigger(a), at))
            elif k == 'redirect' and t:
                edges.append((src, t, 'side', _trigger(a) + ' (via RedirectToDialog)', at))
            elif k in ('open', 'side'):
                edges.append((src, t or '?', k, _trigger(a), at))
                if t == 'HAUPTMENU':
                    edges.append((src, 'MSHAUPTMENUE', k, _trigger(a) + ' (multiplayer)', at))
            elif k == 'requester':
                edges.append((src, req.get(t, '(requester)'), k, '%s: %s' % (t or 'name in a register', _trigger(a)), at))
    seen = set()
    out = []
    for e in edges:
        if e[:4] not in seen:
            seen.add(e[:4])
            out.append(e)
    return out


def reach(dialogs, edges):
    """Dialogs reached from the start; '*' edges apply once anything is reached."""
    got = {'(start)'}
    while True:
        n = len(got)
        for s, t, k, trig, a in edges:
            if s in got or s == '*':
                got.add(t)
        if len(got) == n:
            return got


def check(prj, dialogs, handlers):
    ok = True

    def say(cond, msg):
        nonlocal ok
        print(('ok   ' if cond else 'FAIL ') + msg)
        ok = ok and cond
    from collections import Counter
    cls = Counter(o['class'] for o in prj.objects)
    say(len(prj.names) > 0 and len(prj.strings) > 0, 'names %d, strings %d, records %d'
        % (len(prj.names), len(prj.strings), prj.n_records))
    say(prj.tail == 0, 'blobs end exactly at the end of the data (tail %d)' % prj.tail)
    say(cls['CoreDialogObj'] == len(dialogs), 'dialogs %d = CoreDialogObj objects' % len(dialogs))
    lv = Counter(o.get('::CLevel') for o in prj.objects)
    say(lv['1'] == 1 and lv['3'] == len(dialogs), 'levels %s' % dict(sorted(lv.items())))
    say(all(t.head.get('m_nRecords', 0) * t.head.get('m_nRecordSize', 0) ==
            len(t.images.get('tbl.m_Image', b'')) for t in prj.table_order),
        'table images = records x record size (%d tables)' % len(prj.table_order))
    trees = {d['tree'] for d in dialogs}
    missing = [d['name'] for d in dialogs if d.get('mask') and not d['mask'].startswith('<<')
               and not d.get('mask_found')]
    say(not missing, 'every named mask found (%d dialogs with mask)' % sum(1 for d in dialogs if d.get('mask_found'))
        + ('' if not missing else ', missing: %s' % missing))
    if handlers is not None:
        names = {d['handler'] for d in dialogs if d['handler']}
        say(names <= set(handlers), 'every dialog handler name is in the exe table (%d of %d used)'
            % (len(names), len(handlers)))
        say(all(h[4] for h in handlers.values()), 'every handler has an event function')
        tg = Counter()
        bad = set()
        for d in dialogs:
            for a in d.get('actions', []):
                if a['kind'] == 'open' and a['target'] != 'BACK':
                    if a['target'] is None:
                        tg[None] += 1              # name passed in a register: not recovered
                        continue
                    tg[a['target']] += 1
                    if a['target'] not in trees:
                        bad.add(a['target'])
        say(not bad, 'open-dialog targets resolve to dialog tree names (%d distinct, %d opens with the '
            'name in a register)' % (len(tg) - (None in tg), tg[None])
            + ('' if not bad else ', unresolved: %s' % sorted(bad)))
        nh = nbad = 0
        for d in dialogs:
            hs = set(d.get('hotspots', []))
            for a in d.get('actions', []):
                if a['event'] == EV_HOTSPOT and isinstance(a['hotspot'], int) and hs:
                    nh += 1
                    if a['hotspot'] not in hs:
                        nbad += 1
        say(True, 'hotspot actions checked against the mask: %d, not in the mask: %d (shared handlers '
            'serve several dialogs)' % (nh, nbad))
        edges = graph(prj, dialogs)
        got = reach(dialogs, edges)
        names = [d['tree'] or d['name'] for d in dialogs]
        lost = [n for n in names if n not in got and n not in EXPLAINED]
        say(not lost, 'transition graph: %d edges, %d of %d dialogs reached from the start, %d explained'
            % (len(edges), sum(1 for n in names if n in got), len(names),
               sum(1 for n in names if n in EXPLAINED and n not in got))
            + ('' if not lost else ', not reached: %s' % lost))
        bad = sorted({t for s_, t, k, tr, a in edges if t not in got and t not in names and not t.startswith('(')})
        say(not bad, 'every edge target is a dialog' + ('' if not bad else ': %s' % bad))
    return ok


def main(argv):
    args = [a for a in argv if not a.startswith('--')]
    if not args:
        print(__doc__)
        return 2
    flags = set(a for a in argv if a.startswith('--'))
    only = None
    if '--dialog' in argv:
        only = argv[argv.index('--dialog') + 1]
        args = [a for a in args if a != only]
    prj, dialogs, handlers = build(args[0], bool(flags & {'--exe', '--check', '--graph'}), '--no-text' not in flags)
    if only:
        dialogs = [d for d in dialogs if only in (d['name'], d['tree'], d['handler'])]
    if '--check' in flags:
        return 0 if check(prj, dialogs, handlers) else 1
    if '--graph' in flags:
        for s_, t, k, trig, a in sorted(graph(prj, dialogs), key=lambda e: (e[0], e[2], e[1], e[3])):
            print('%-16s -> %-16s %-9s %s  (0x%x)' % (s_, t, k, trig, a))
        return 0
    if '--json' in flags:
        print(json.dumps(dialogs, indent=1, ensure_ascii=False))
        return 0
    for d in dialogs:
        print('%s [%s] %s  handler=%s table=%s rect=%s' % (d['name'], d['tree'], d['group'], d['handler'] or '-',
                                                       d['table'] or '-', d['rect']))
        if d.get('background'):
            print('    scene %s  mask %s%s' % (d['background'], d.get('mask', ''),
                                             '' if d.get('mask_found', True) else ' (not found)'))
        for w in d['widgets']:
            if w['class'] in ('Label', 'EditField') or 'hotspot' in w or w['class'] in ('SubDialog', 'Video'):
                s = '    %-10s %-18s %s' % (w['class'], w['name'][:18], w['rect'])
                if 'hotspot' in w:
                    s += ' hs=%d' % w['hotspot']
                if 'text' in w:
                    s += ' "%s"' % w['text']
                elif 'title' in w:
                    s += ' %s' % w['title'][:32]
                if 'bind' in w:
                    s += ' %s' % {k: v[:40] for k, v in w['bind'].items()}
                if 'media' in w:
                    s += ' media=%s' % w['media']
                print(s)
        for a in d.get('actions', []):
            if a['kind'] == 'open':
                print('    -> event %s hotspot %s: open %s  (%s)' % (a['event'], a['hotspot'], a['target'], a['at']))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
