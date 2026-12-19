# SPDX-License-Identifier: GPL-3.0-or-later
# opennice - open reimplementation of N.I.C.E. 2
"""Small 32-bit x86 + x87 interpreter for checking reimplemented engine code.

It runs original n2_arc machine code on recorded game state (tools/probe.py):
exe image + globals dump + car state + stack. Only the instructions the
physics code needs are implemented; anything else raises, as does a read
from memory that was never loaded (so missing inputs show up at once).

x87 values are Python floats (IEEE double): the game runs the FPU at 53-bit
precision (control word 0x27F), so results match except for the wider
exponent range of the real registers. A few C runtime math helpers are
replaced by Python (fabs, sqrt, fmod, _ftol, sin, cos).

Special values follow the real x87 with all exceptions masked (checked
against the FPU with tk_emu/x87t.exe, 80k cases): invalid operations (0/0,
inf/inf, 0*inf, inf-inf, sqrt(<0), fsin/fcos(inf), fprem by 0) give the real
indefinite (negative quiet NaN 0xFFF8000000000000, f32 0xFFC00000); a NaN
operand is returned quieted; with two NaNs a quiet one beats a signalling one,
else the larger significand wins, else the positive one; loading a signalling
NaN quiets it; fist/fistp of NaN, inf or an out-of-range value store the
integer indefinite (0x8000, 0x80000000, 0x8000000000000000); compares with a
NaN set C0 = C2 = C3 = 1. fldcw is kept: its rounding control applies to
fist/fistp/frndint (precision control and arithmetic rounding stay 53-bit
nearest). Not modelled: values outside the double exponent range inside a
register (e.g. 1e300 * 1e300 / 1e300 is 1e300 on the x87, inf here), double
rounding of subnormal results, the 64-bit mantissa of fsin/fcos/fpatan
results, C1, the exception flags, partial fprem/fprem1 (exponent gap >= 64:
raises).

Uses capstone (pip install capstone) and pefile.
"""
import fractions
import math
import struct

import capstone
from capstone import x86 as X

PAGE = 0x1000


class EmuError(Exception):
    pass


class Memory:
    def __init__(self):
        self.pages = {}
        self.trace = None        # list of ('r'|'w', addr, size) when set

    def map_fast(self, addr, data):
        off = 0
        while off < len(data):
            a = addr + off
            base = a & ~0xFFF
            pg = self.pages.get(base)
            if pg is None:
                pg = self.pages[base] = bytearray(PAGE)
            n = min(PAGE - (a - base), len(data) - off)
            pg[a - base:a - base + n] = data[off:off + n]
            off += n

    def read(self, addr, n):
        if self.trace is not None:
            self.trace.append(('r', addr, n))
        out = bytearray()
        while n:
            base = addr & ~0xFFF
            pg = self.pages.get(base)
            if pg is None:
                raise EmuError(f'read from unmapped memory {addr:#x}')
            k = min(PAGE - (addr - base), n)
            out += pg[addr - base:addr - base + k]
            addr += k
            n -= k
        return bytes(out)

    def write(self, addr, data):
        if self.trace is not None:
            self.trace.append(('w', addr, len(data)))
        for base in {(addr + i) & ~0xFFF for i in range(len(data))}:
            if base not in self.pages:
                raise EmuError(f'write to unmapped memory {addr:#x}')
        self.map_fast(addr, data)


def _parity(v):
    return bin(v & 0xFF).count('1') % 2 == 0


def _s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v & 0x80000000 else v


class CPU:
    """Registers, flags, x87 stack and the fetch/execute loop."""
    REG32 = {X.X86_REG_EAX: 'eax', X.X86_REG_EBX: 'ebx', X.X86_REG_ECX: 'ecx', X.X86_REG_EDX: 'edx',
             X.X86_REG_ESI: 'esi', X.X86_REG_EDI: 'edi', X.X86_REG_EBP: 'ebp', X.X86_REG_ESP: 'esp'}
    REG16 = {X.X86_REG_AX: 'eax', X.X86_REG_BX: 'ebx', X.X86_REG_CX: 'ecx', X.X86_REG_DX: 'edx',
             X.X86_REG_SI: 'esi', X.X86_REG_DI: 'edi', X.X86_REG_BP: 'ebp', X.X86_REG_SP: 'esp'}
    REG8L = {X.X86_REG_AL: 'eax', X.X86_REG_BL: 'ebx', X.X86_REG_CL: 'ecx', X.X86_REG_DL: 'edx'}
    REG8H = {X.X86_REG_AH: 'eax', X.X86_REG_BH: 'ebx', X.X86_REG_CH: 'ecx', X.X86_REG_DH: 'edx'}

    def __init__(self, mem, code):
        self.mem = mem
        self.code = code                 # (base va, bytes) of the exe's .text
        self.r = dict.fromkeys(['eax', 'ebx', 'ecx', 'edx', 'esi', 'edi', 'ebp', 'esp'], 0)
        self.eip = 0
        self.cf = self.zf = self.sf = self.of = self.pf = False
        self.st = []                     # x87 stack, st[0] = ST(0)
        self.c0 = self.c2 = self.c3 = False
        self.cw = 0x27F                  # x87 control word (rounding control used by fist/frndint)
        self.stubs = {}                  # address -> python function(cpu)
        self.md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        self.md.detail = True
        self.cache = {}
        self.steps = 0
        self.rng_calls = 0

    # ---- operands ----
    def ea(self, m):
        a = m.disp
        if m.base:
            a += self.r[self.REG32[m.base]]
        if m.index:
            a += self.r[self.REG32[m.index]] * m.scale
        return a & 0xFFFFFFFF

    def get(self, op):
        if op.type == X.X86_OP_IMM:
            return op.imm & ((1 << (8 * op.size)) - 1)
        if op.type == X.X86_OP_REG:
            r = op.reg
            if r in self.REG32:
                return self.r[self.REG32[r]]
            if r in self.REG16:
                return self.r[self.REG16[r]] & 0xFFFF
            if r in self.REG8L:
                return self.r[self.REG8L[r]] & 0xFF
            if r in self.REG8H:
                return (self.r[self.REG8H[r]] >> 8) & 0xFF
            raise EmuError(f'register {r}')
        return int.from_bytes(self.mem.read(self.ea(op.mem), op.size), 'little')

    def put(self, op, v):
        v &= (1 << (8 * op.size)) - 1
        if op.type == X.X86_OP_REG:
            r = op.reg
            if r in self.REG32:
                self.r[self.REG32[r]] = v
            elif r in self.REG16:
                n = self.REG16[r]
                self.r[n] = (self.r[n] & 0xFFFF0000) | v
            elif r in self.REG8L:
                n = self.REG8L[r]
                self.r[n] = (self.r[n] & 0xFFFFFF00) | v
            elif r in self.REG8H:
                n = self.REG8H[r]
                self.r[n] = (self.r[n] & 0xFFFF00FF) | (v << 8)
            else:
                raise EmuError(f'register {r}')
        else:
            self.mem.write(self.ea(op.mem), v.to_bytes(op.size, 'little'))

    # ---- stack ----
    def push(self, v):
        self.r['esp'] = (self.r['esp'] - 4) & 0xFFFFFFFF
        self.mem.write(self.r['esp'], (v & 0xFFFFFFFF).to_bytes(4, 'little'))

    def pop(self):
        v = int.from_bytes(self.mem.read(self.r['esp'], 4), 'little')
        self.r['esp'] = (self.r['esp'] + 4) & 0xFFFFFFFF
        return v

    def arg_f64(self, n):
        """n-th double argument of a cdecl call, right after the call (esp -> return address)."""
        return struct.unpack('<d', self.mem.read(self.r['esp'] + 4 + 8 * n, 8))[0]

    # ---- x87 ----
    def fload(self, op):
        """Operand value; a signalling NaN from memory stays signalling (fld quiets it)."""
        if op.type == X.X86_OP_REG:
            return self.st[op.reg - X.X86_REG_ST0]
        raw = self.mem.read(self.ea(op.mem), op.size)
        if op.size == 4:
            u = int.from_bytes(raw, 'little')
            if u & 0x7F800000 == 0x7F800000 and u & 0x7FFFFF:      # f32 NaN: widen the payload by hand
                return _f64((u >> 31) << 63 | 0x7FF << 52 | (u & 0x7FFFFF) << 29)
            return struct.unpack('<f', raw)[0]
        return struct.unpack('<d', raw)[0]

    def fstore(self, op, v):
        if op.type == X.X86_OP_REG:
            self.st[op.reg - X.X86_REG_ST0] = v
            return
        if op.size == 4:
            if v != v:                   # NaN: sign and top payload bits, quiet
                u = _u64(v)
                raw = ((u >> 63) << 31 | 0x7FC00000 | (u >> 29) & 0x7FFFFF).to_bytes(4, 'little')
            else:
                try:
                    raw = struct.pack('<f', v)
                except OverflowError:
                    raw = struct.pack('<f', math.copysign(math.inf, v))
        else:
            raw = struct.pack('<d', v)
        self.mem.write(self.ea(op.mem), raw)

    def fpush(self, v):
        if len(self.st) >= 8:
            raise EmuError('x87 stack overflow')
        self.st.insert(0, float(v))

    def fpop(self):
        return self.st.pop(0)

    def fsw(self):
        top = (8 - len(self.st)) & 7
        return (self.c0 << 8) | (self.c2 << 10) | (top << 11) | (self.c3 << 14)

    def fcompare(self, a, b):
        if math.isnan(a) or math.isnan(b):
            self.c0 = self.c2 = self.c3 = True
        else:
            self.c0, self.c2, self.c3 = a < b, False, a == b

    # ---- flags ----
    def set_logic(self, v, size):
        bits = 8 * size
        v &= (1 << bits) - 1
        self.zf = v == 0
        self.sf = bool(v >> (bits - 1))
        self.cf = self.of = False
        self.pf = _parity(v)

    def set_sub(self, a, b, size):
        bits = 8 * size
        mask = (1 << bits) - 1
        r = (a - b) & mask
        self.cf = (a & mask) < (b & mask)
        sa, sb, sr = a >> (bits - 1) & 1, b >> (bits - 1) & 1, r >> (bits - 1) & 1
        self.of = sa != sb and sr != sa
        self.pf = _parity(r)
        self.zf = r == 0
        self.sf = bool(sr)
        return r

    def set_add(self, a, b, size):
        bits = 8 * size
        mask = (1 << bits) - 1
        r = (a + b) & mask
        self.cf = (a & mask) + (b & mask) > mask
        sa, sb, sr = a >> (bits - 1) & 1, b >> (bits - 1) & 1, r >> (bits - 1) & 1
        self.of = sa == sb and sr != sa
        self.pf = _parity(r)
        self.zf = r == 0
        self.sf = bool(sr)
        return r

    def cond(self, m):
        return {
            'je': self.zf, 'jne': not self.zf, 'jb': self.cf, 'jae': not self.cf,
            'jbe': self.cf or self.zf, 'ja': not (self.cf or self.zf),
            'jl': self.sf != self.of, 'jge': self.sf == self.of,
            'jle': self.zf or self.sf != self.of, 'jg': not self.zf and self.sf == self.of,
            'js': self.sf, 'jns': not self.sf, 'jo': self.of, 'jno': not self.of,
            'jp': self.pf, 'jnp': not self.pf,
        }[m]

    # ---- decode / run ----
    def insn(self, a):
        i = self.cache.get(a)
        if i is None:
            base, data = self.code
            i = next(self.md.disasm(data[a - base:a - base + 16], a))
            self.cache[a] = i
        return i

    def run(self, until, max_steps=2_000_000, hits=1):
        """Execute from self.eip until eip is in `until` (a set) for the `hits`-th time."""
        n = 0
        while True:
            if self.eip in until:
                n += 1
                if n >= hits:
                    return self.eip
            if self.steps >= max_steps:
                raise EmuError('step limit')
            self.step()

    def step(self):
        if self.eip in self.stubs:              # before decoding: stubs may sit outside .text (imports)
            self.steps += 1
            self.stubs[self.eip](self)
            return
        i = self.insn(self.eip)
        self.steps += 1
        nxt = self.eip + i.size
        m = i.mnemonic
        ops = i.operands
        r = self.r
        if m in ('mov', 'movsx', 'movzx'):
            v = self.get(ops[1])
            if m == 'movsx':
                bits = 8 * ops[1].size
                if v >> (bits - 1):
                    v -= 1 << bits
            self.put(ops[0], v)
        elif m == 'lea':
            self.put(ops[0], self.ea(ops[1].mem))
        elif m in ('add', 'sub', 'cmp', 'and', 'or', 'xor', 'test'):
            a, b = self.get(ops[0]), self.get(ops[1])
            if ops[1].type == X.X86_OP_IMM and ops[1].size < ops[0].size:
                b = ops[1].imm & ((1 << (8 * ops[0].size)) - 1)
            size = ops[0].size
            if m == 'add':
                self.put(ops[0], self.set_add(a, b, size))
            elif m in ('sub', 'cmp'):
                v = self.set_sub(a, b, size)
                if m == 'sub':
                    self.put(ops[0], v)
            else:
                v = {'and': a & b, 'test': a & b, 'or': a | b, 'xor': a ^ b}[m]
                self.set_logic(v, size)
                if m != 'test':
                    self.put(ops[0], v)
        elif m in ('adc', 'sbb'):
            a, b = self.get(ops[0]), self.get(ops[1]) + (1 if self.cf else 0)
            size = ops[0].size
            self.put(ops[0], self.set_add(a, b, size) if m == 'adc' else self.set_sub(a, b, size))
        elif m in ('inc', 'dec'):
            cf = self.cf
            a = self.get(ops[0])
            v = self.set_add(a, 1, ops[0].size) if m == 'inc' else self.set_sub(a, 1, ops[0].size)
            self.cf = cf
            self.put(ops[0], v)
        elif m == 'neg':
            a = self.get(ops[0])
            self.put(ops[0], self.set_sub(0, a, ops[0].size))
            self.cf = a != 0
        elif m == 'not':
            self.put(ops[0], ~self.get(ops[0]))
        elif m in ('shl', 'shr', 'sar'):
            a = self.get(ops[0])
            c = (self.get(ops[1]) if len(ops) > 1 else 1) & 31
            bits = 8 * ops[0].size
            if c:
                if m == 'shl':
                    v = a << c
                elif m == 'shr':
                    v = a >> c
                else:
                    v = (a - (1 << bits) if a >> (bits - 1) else a) >> c
                self.set_logic(v, ops[0].size)
                self.put(ops[0], v)
        elif m == 'imul':
            if len(ops) == 3:
                v = _s32(self.get(ops[1])) * _s32(self.get(ops[2]))
                self.put(ops[0], v)
            elif len(ops) == 2:
                v = _s32(self.get(ops[0])) * _s32(self.get(ops[1]))
                self.put(ops[0], v)
            else:
                v = _s32(r['eax']) * _s32(self.get(ops[0]))
                r['eax'], r['edx'] = v & 0xFFFFFFFF, (v >> 32) & 0xFFFFFFFF
        elif m == 'cdq':
            r['edx'] = 0xFFFFFFFF if r['eax'] & 0x80000000 else 0
        elif m == 'idiv':
            d = _s32(self.get(ops[0]))
            n = (_s32(r['edx']) << 32) | r['eax']
            q = int(n / d)
            r['eax'], r['edx'] = q & 0xFFFFFFFF, (n - q * d) & 0xFFFFFFFF
        elif m == 'push':
            self.push(self.get(ops[0]))
        elif m == 'pop':
            self.put(ops[0], self.pop())
        elif m == 'leave':
            r['esp'] = r['ebp']
            r['ebp'] = self.pop()
        elif m == 'call':
            t = self.get(ops[0])
            self.push(nxt)
            nxt = t
        elif m == 'ret':
            nxt = self.pop()
            if ops:
                r['esp'] = (r['esp'] + ops[0].imm) & 0xFFFFFFFF
        elif m == 'jmp':
            nxt = self.get(ops[0])
        elif m.startswith('j'):
            c = self.cond(m)
            if c is None:
                raise EmuError(f'{m} at {self.eip:#x}')
            if c:
                nxt = self.get(ops[0])
        elif m.startswith('set'):
            self.put(ops[0], 1 if self.cond('j' + m[3:]) else 0)
        elif m == 'rep movsd':
            while r['ecx']:
                self.mem.write(r['edi'], self.mem.read(r['esi'], 4))
                r['esi'] += 4
                r['edi'] += 4
                r['ecx'] -= 1
        elif m in ('rep stosd', 'stosd', 'rep stosb', 'stosb'):
            n = 4 if m.endswith('d') else 1
            val = (r['eax'] & ((1 << (8 * n)) - 1)).to_bytes(n, 'little')
            cnt = r['ecx'] if m.startswith('rep') else 1
            for _ in range(cnt):
                self.mem.write(r['edi'], val)
                r['edi'] = (r['edi'] + n) & 0xFFFFFFFF
            if m.startswith('rep'):
                r['ecx'] = 0
        elif m in ('rep movsb', 'movsb', 'movsd'):
            n = 4 if m.endswith('d') else 1
            cnt = r['ecx'] if m.startswith('rep') else 1
            for _ in range(cnt):
                self.mem.write(r['edi'], self.mem.read(r['esi'], n))
                r['esi'] = (r['esi'] + n) & 0xFFFFFFFF
                r['edi'] = (r['edi'] + n) & 0xFFFFFFFF
            if m.startswith('rep'):
                r['ecx'] = 0
        elif m == 'repne scasb':                    # strlen idiom (direction flag clear)
            al = r['eax'] & 0xff
            while r['ecx']:
                b = self.mem.read(r['edi'], 1)[0]
                r['edi'] = (r['edi'] + 1) & 0xFFFFFFFF
                r['ecx'] = (r['ecx'] - 1) & 0xFFFFFFFF
                self.set_sub(al, b, 1)
                if b == al:
                    break
        elif m == 'xchg':
            a, b = self.get(ops[0]), self.get(ops[1])
            self.put(ops[0], b)
            self.put(ops[1], a)
        elif m == 'mul':
            v = r['eax'] * self.get(ops[0])
            r['eax'], r['edx'] = v & 0xFFFFFFFF, v >> 32
            self.cf = self.of = r['edx'] != 0
        elif m == 'div':
            d = self.get(ops[0])
            n = (r['edx'] << 32) | r['eax']
            r['eax'], r['edx'] = (n // d) & 0xFFFFFFFF, n % d
        elif m == 'sahf':
            ah = (r['eax'] >> 8) & 0xFF
            self.cf, self.zf, self.sf = bool(ah & 1), bool(ah & 0x40), bool(ah & 0x80)
            self.pf = bool(ah & 4)
        elif m in ('cld', 'nop', 'wait'):
            pass
        elif m.startswith('f'):
            self.fstep(i, m, ops)
        else:
            raise EmuError(f'unhandled {m} {i.op_str} at {self.eip:#x}')
        self.eip = nxt & 0xFFFFFFFF

    def fstep(self, i, m, ops):
        st = self.st
        if m == 'fld':
            self.fpush(_quiet(self.fload(ops[0])))
        elif m == 'fild':
            raw = self.mem.read(self.ea(ops[0].mem), ops[0].size)
            self.fpush(int.from_bytes(raw, 'little', signed=True))
        elif m in ('fst', 'fstp'):
            self.fstore(ops[0], st[0])
            if m == 'fstp':
                self.fpop()
        elif m in ('fist', 'fistp'):
            n = ops[0].size
            v = _to_int(st[0], 8 * n, self.cw >> 10 & 3)
            self.mem.write(self.ea(ops[0].mem), (v & ((1 << (8 * n)) - 1)).to_bytes(n, 'little'))
            if m == 'fistp':
                self.fpop()
        elif m == 'fld1':
            self.fpush(1.0)
        elif m == 'fldz':
            self.fpush(0.0)
        elif m == 'fxch':
            k = ops[-1].reg - X.X86_REG_ST0 if ops else 1   # capstone lists st(0), st(i)
            st[0], st[k] = st[k], st[0]
        elif m == 'fchs':
            st[0] = -st[0]
        elif m == 'fabs':
            st[0] = abs(st[0])
        elif m == 'fsqrt':                      # negative: the indefinite NaN
            st[0] = _sqrt87(st[0])
        elif m in ('fsin', 'fcos'):
            x = st[0]
            self.c2 = False
            if x != x:
                pass
            elif math.isinf(x):
                st[0] = NAN_IND
            elif abs(x) >= 2.0 ** 63:           # out of range: operand kept, C2 = 1
                self.c2 = True
            else:
                st[0] = math.sin(x) if m == 'fsin' else math.cos(x)
        elif m == 'frndint':
            x = st[0]
            if x == x and not math.isinf(x) and abs(x) < 2.0 ** 52:
                st[0] = math.copysign(float(_round_rc(x, self.cw >> 10 & 3)), x)
        elif m in ('fprem', 'fprem1'):
            st[0] = self.fprem(st[0], st[1], m == 'fprem1')
        elif m == 'fpatan':                     # st(1) = atan(st(1) / st(0)), pop
            y, x = st[1], st[0]
            st[1] = _nan2(y, x) if x != x or y != y else math.atan2(y, x)
            st.pop(0)
        elif m in ('fadd', 'fsub', 'fsubr', 'fmul', 'fdiv', 'fdivr',
                   'faddp', 'fsubp', 'fsubrp', 'fmulp', 'fdivp', 'fdivrp',
                   'fiadd', 'fisub', 'fimul', 'fidiv'):
            pop = m.endswith('p') and m not in ('fsubr',)
            base = m[:-1] if pop else m
            if base.startswith('fi'):
                raw = self.mem.read(self.ea(ops[0].mem), ops[0].size)
                src, di = float(int.from_bytes(raw, 'little', signed=True)), 0
                base = 'f' + base[2:]
            elif len(ops) == 2:            # fop st(a), st(b): st(a) = st(a) op st(b)
                di = ops[0].reg - X.X86_REG_ST0
                src = st[ops[1].reg - X.X86_REG_ST0]
            elif len(ops) == 1 and ops[0].type == X.X86_OP_REG:
                if pop:                    # fopp st(i): st(i) = st(i) op st(0)
                    di, src = ops[0].reg - X.X86_REG_ST0, st[0]
                else:                      # fop st(i) -> st(0) = st(0) op st(i)
                    di, src = 0, st[ops[0].reg - X.X86_REG_ST0]
            elif len(ops) == 1:
                di, src = 0, self.fload(ops[0])
            else:                          # faddp etc. without operands: st(1) op st(0)
                di, src = 1, st[0]
            if base not in _ARITH:
                raise EmuError(m)
            st[di] = _arith87(base, st[di], src)
            if pop:
                self.fpop()
        elif m in ('fcom', 'fcomp', 'fcompp', 'fucom', 'fucomp', 'fucompp'):
            b = self.fload(ops[0]) if ops else st[1]
            self.fcompare(st[0], b)
            if m.endswith('pp'):
                self.fpop()
                self.fpop()
            elif m.endswith('p'):
                self.fpop()
        elif m == 'ftst':
            self.fcompare(st[0], 0.0)
        elif m in ('fnstsw', 'fstsw'):
            self.put(ops[0], self.fsw())
        elif m in ('fnstcw', 'fstcw'):
            self.put(ops[0], self.cw)
        elif m == 'fldcw':
            self.cw = self.get(ops[0]) & 0xFFFF
        else:
            raise EmuError(f'unhandled {m} {i.op_str} at {self.eip:#x}')

    def fprem(self, x, y, ieee):
        """fprem (remainder of the truncated quotient) / fprem1 (nearest quotient); sets C0 C3 C2."""
        self.c2 = False
        if x != x or y != y:
            return _nan2(x, y)
        if y == 0 or math.isinf(x):
            return NAN_IND
        if math.isinf(y) or x == 0:
            self.c0 = self.c3 = False
            return x
        if math.frexp(x)[1] - math.frexp(y)[1] >= 64:
            raise EmuError('partial fprem (exponent gap >= 64) not modelled')
        q = fractions.Fraction(x) / fractions.Fraction(y)
        q = round(q) if ieee else int(q)
        r = math.remainder(x, y) if ieee else math.fmod(x, y)
        if r == 0:
            r = math.copysign(0.0, x)
        q = abs(q)
        self.c0, self.c3 = bool(q & 4), bool(q & 2)
        return r


_ARITH = ('fadd', 'fsub', 'fsubr', 'fmul', 'fdiv', 'fdivr')


def _f64(u):
    return struct.unpack('<d', u.to_bytes(8, 'little'))[0]


def _u64(x):
    return int.from_bytes(struct.pack('<d', x), 'little')


NAN_IND = _f64(0xFFF8000000000000)      # x87 'real indefinite': result of an invalid operation
_QBIT = 1 << 51                         # quiet bit of a double NaN


def _quiet(x):
    """A signalling NaN becomes quiet (x87 loads and arithmetic); anything else is unchanged."""
    return _f64(_u64(x) | _QBIT) if x != x else x


def _nan2(a, b):
    """x87 result of an operation with a NaN operand (a, b in any order)."""
    if b == b:
        return _quiet(a)
    if a == a:
        return _quiet(b)
    ua, ub = _u64(a), _u64(b)
    if (ua ^ ub) & _QBIT:                       # quiet beats signalling
        return a if ua & _QBIT else b
    fa, fb = ua & ((1 << 63) - 1), ub & ((1 << 63) - 1)
    if fa != fb:                                # larger significand
        return _quiet(a if fa > fb else b)
    return _quiet(a if ua < ub else b)          # same significand: the positive one


def _arith87(op, d, s):
    """d op s as the x87 computes it (53-bit precision, round to nearest, exceptions masked)."""
    if d != d or s != s:
        return _nan2(d, s)
    if op == 'fsubr' or op == 'fdivr':
        op, d, s = op[:-1], s, d
    if op == 'fadd':
        return NAN_IND if math.isinf(d) and math.isinf(s) and d != s else d + s
    if op == 'fsub':
        return NAN_IND if math.isinf(d) and math.isinf(s) and d == s else d - s
    if op == 'fmul':
        return NAN_IND if (d == 0 and math.isinf(s)) or (s == 0 and math.isinf(d)) else d * s
    if (d == 0 and s == 0) or (math.isinf(d) and math.isinf(s)):
        return NAN_IND
    if s == 0:
        return math.copysign(math.inf, d) * math.copysign(1.0, s)
    return d / s


def _round_rc(x, rc):
    """x rounded to an integer by x87 rounding control rc (0 nearest even, 1 down, 2 up, 3 toward 0)."""
    return (round, math.floor, math.ceil, math.trunc)[rc](x)


def _to_int(x, bits, rc):
    """fist/fistp: NaN, inf and out-of-range values give the integer indefinite (-2**(bits-1))."""
    if x != x or math.isinf(x):
        return -1 << (bits - 1)
    v = _round_rc(x, rc)
    return v if -(1 << (bits - 1)) <= v < 1 << (bits - 1) else -1 << (bits - 1)


# ---- C runtime helpers of n2_arc (German 1.0.4) ----
def _ret(cpu):
    cpu.eip = cpu.pop()


def stub_fabs(cpu):
    cpu.fpush(abs(cpu.arg_f64(0)))
    _ret(cpu)


def stub_sqrt(cpu):
    cpu.fpush(_sqrt87(cpu.arg_f64(0)))
    _ret(cpu)


def stub_fmod(cpu):
    # x87 fprem rules for the special cases (x or y NaN, y = 0, x = inf); the CRT's own
    # special-case dispatcher (0x45eda4) was not traced
    x, y = cpu.arg_f64(0), cpu.arg_f64(1)
    if x != x or y != y:
        v = _nan2(x, y)
    elif y == 0 or math.isinf(x):
        v = NAN_IND
    else:
        v = math.fmod(x, y)
    cpu.fpush(v)
    _ret(cpu)


def stub_ftol(cpu):
    # fistp qword with rounding control 'toward zero'; NaN, inf and |x| >= 2**63 give
    # the integer indefinite 0x80000000_00000000
    v = _to_int(cpu.fpop(), 64, 3) & 0xFFFFFFFFFFFFFFFF
    cpu.r['eax'], cpu.r['edx'] = v & 0xFFFFFFFF, v >> 32
    _ret(cpu)


def _sincos(x, f):
    # CRT 0x45c6f4 / 0x45c644: a NaN comes back quieted (sign kept), +-inf gives the
    # indefinite (domain error); |x| >= 2**63 is reduced with fprem1 by the CRT, here exactly
    if x != x:
        return _quiet(x)
    if math.isinf(x):
        return NAN_IND
    return f(x)


def stub_cos(cpu):
    # x87 fcos returns a 64-bit-mantissa value; math.cos is the double nearest to it in
    # all but rare cases (checked against recordings, see docs/hook.md)
    cpu.fpush(_sincos(cpu.arg_f64(0), math.cos))
    _ret(cpu)


def stub_sin(cpu):
    cpu.fpush(_sincos(cpu.arg_f64(0), math.sin))
    _ret(cpu)


def _sqrt87(x):
    """fsqrt: a negative operand (not -0) gives the x87 indefinite, a NaN comes back quieted."""
    if x != x:
        return _quiet(x)
    if x < 0:
        return NAN_IND
    return math.sqrt(x)


N2_ARC_STUBS = {0x45c790: stub_fabs, 0x45c584: stub_sqrt, 0x45c3c0: stub_fmod, 0x45c030: stub_ftol,
                0x45c644: stub_cos, 0x45c6f4: stub_sin}


def load_exe(path):
    """-> (Memory with all sections mapped, (text base, text bytes))."""
    import pefile
    pe = pefile.PE(path)
    base = pe.OPTIONAL_HEADER.ImageBase
    mem = Memory()
    text = None
    for s in pe.sections:
        va = base + s.VirtualAddress
        data = s.get_data()
        size = max(s.Misc_VirtualSize, len(data))
        mem.map_fast(va, data + bytes(size - len(data)))
        if s.Name.rstrip(b'\0') == b'.text':
            text = (va, data)
    return mem, text
