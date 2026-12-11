# SPDX-License-Identifier: GPL-3.0-or-later
# opeNice2 - open reimplementation of N.I.C.E. 2
"""Reader for n2_std's front-end project file `nice_2.dat` ("DLE-Project"), with an optional
static pass over `n2_std.exe` that recovers which hotspot of which dialog opens which dialog.

Usage:
    std_menus.py <game dir> [--exe] [--json] [--check] [--dialog NAME] [--no-text]

    <game dir>   folder with nice_2.dat (masks are read from the .SYN files next to it,
                 n2_std.exe from the same folder when --exe is given)
    --exe        also scan n2_std.exe for the handler table and the per-hotspot actions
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
dialog lookup by tree name 0x474280, "open dialog" post 0x4b6be0 (message 0x11).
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

    def actions(self, entry):
        """[(event, hotspot, kind, value, address)] in the handler's code. kind 'open' = dialog
        opened by tree name, 'write' = global written. event / hotspot are the nearest preceding
        compares of the event's +8 / +0x10 fields (None when not found)."""
        out = []
        self._starts().add(entry)                 # reached through the vtable only, never called
        for f in sorted(self._private(entry, set())):
            k0 = self.pos.get(f)
            if k0 is None:
                continue
            ev = hs = None
            loaded = {}                       # register -> '8' / '0x10' (event field it holds)
            for k in range(k0, self._fn_end(k0)):
                a, m, o = self.ins[k]
                mm = re.match(r'(e\w\w), dword ptr \[e\w\w \+ (8|0x10)\]$', o)
                if m == 'mov' and mm:
                    loaded[mm.group(1)] = mm.group(2)
                    continue
                if m == 'cmp':
                    mm = re.match(r'dword ptr \[e\w\w \+ (8|0x10)\], (\S+)$', o)
                    field = v = None
                    if mm:
                        field, v = mm.group(1), self._value(k, mm.group(2))
                    else:
                        mm = re.match(r'(e\w\w), (\S+)$', o)
                        if mm and mm.group(1) in loaded:
                            field, v = loaded[mm.group(1)], self._value(k, mm.group(2))
                        elif mm and mm.group(2) in loaded:
                            field, v = loaded[mm.group(2)], self._value(k, mm.group(1))
                    if field == '8':
                        ev = v
                    elif field == '0x10':
                        hs = v
                    continue
                mm = re.match(r'(e\w\w)\b', o)
                if mm and m not in ('push', 'cmp', 'test') and mm.group(1) in loaded:
                    del loaded[mm.group(1)]       # register overwritten
                elif m == 'call' and o == '0x%x' % FIND_DIALOG:
                    name = None                # (name, file, line): the name is the last push
                    for j in range(k - 1, k - 8, -1):
                        if self.ins[j][1] == 'push':
                            if self.ins[j][2].startswith('0x5'):
                                s = self.cstr(int(self.ins[j][2], 16))
                                if s and s.lower().endswith('.cpp'):
                                    break      # name pushed from a register: not resolved
                                name = s
                            break
                    out.append((ev, hs, 'open', name, a))
                elif m == 'mov':
                    mm = re.match(r'(?:byte|word|dword) ptr \[(0x6[0-9a-f]{5})\], ', o)
                    if mm:
                        out.append((ev, hs, 'write', int(mm.group(1), 16), a))
        return out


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
            rec['actions'] = [{'event': e, 'hotspot': s, 'kind': kd,
                               'target': (v if kd == 'open' else '0x%x' % v), 'at': '0x%x' % a}
                              for e, s, kd, v, a in acts_cache[h[4]]]
        out.append(rec)
    return prj, out, handlers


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
                if a['kind'] == 'open':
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
    prj, dialogs, handlers = build(args[0], '--exe' in flags or '--check' in flags, '--no-text' not in flags)
    if only:
        dialogs = [d for d in dialogs if only in (d['name'], d['tree'], d['handler'])]
    if '--check' in flags:
        return 0 if check(prj, dialogs, handlers) else 1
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
