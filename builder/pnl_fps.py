#!/usr/bin/env python3
"""60 fps patches of FPSLocker's collection (github.com/masagrator/FPSLocker-Warehouse) for the Peanuts engine on Linux: one YAML file for one build of one game (its FORMAT.md),
turned into what the engine applies at a game's start, with no new build of the game.

  convert(text, build, image) -> (plan, ops)
      text   the YAML file; build: the main module's build ID (32 hex digits, lower case); image: its rewritten image (<pack>/main.patched.bin)
      plan   DM_FPSLOCKER_PLAN rows (the engine's dm/host/fpslocker_plan.h): the MASTER_WRITE and DECLARATIONS parts, each word with the one it replaces
      ops    PNL_FPS_OPS lines (scripts/patch_upstream.py): the ALL_FPS part, looked at on every frame
Everything is worked out here for 60 frames a second, so the engine evaluates nothing. What cannot be done exactly raises Unsupported, and then nothing is applied.
SPDX-License-Identifier: GPL-3.0-or-later"""
import ast, math, re, struct

FPS = 60.0
AUX = 0x4000   # fpslocker_plan.h FPW_AUX_PAGE: the page of added code, and that of added data
INTS = {'int8': 'b', 'int16': 'h', 'int32': 'i', 'int64': 'q', 'uint8': 'B', 'uint16': 'H', 'uint32': 'I', 'uint64': 'Q'}
TYPES = {**INTS, 'float': 'f', 'double': 'd'}


class Unsupported(Exception):
    pass


# ---- values and expressions (TinyExpr's syntax) ----
def trunc_dec(v, n): return math.trunc(v * 10 ** int(n)) / 10 ** int(n)


FUNCS = {'abs': abs, 'ceil': math.ceil, 'floor': math.floor, 'sqrt': math.sqrt, 'pow': math.pow, 'exp': math.exp, 'ln': math.log, 'log': math.log10, 'log10': math.log10,
         'sin': math.sin, 'cos': math.cos, 'tan': math.tan, 'TruncDec': trunc_dec}
NAMES = {'FPS_TARGET': FPS, 'FRAMETIME_TARGET': 1000.0 / FPS, 'VSYNC_TARGET': 1.0, 'FPS_LOCK_TARGET': FPS + 2, 'pi': math.pi, 'e': math.e}   # (60 is the display's rate too: + 2)


def evaluate(s):
    try: tree = ast.parse(str(s).strip().replace('^', '**'), mode='eval')
    except SyntaxError: raise Unsupported(f'expression {s!r}')

    def go(n):
        if isinstance(n, ast.Expression): return go(n.body)
        if isinstance(n, ast.Constant) and type(n.value) in (int, float): return float(n.value)
        if isinstance(n, ast.Name) and n.id in NAMES: return NAMES[n.id]
        if isinstance(n, ast.UnaryOp) and isinstance(n.op, (ast.USub, ast.UAdd)): return -go(n.operand) if isinstance(n.op, ast.USub) else go(n.operand)
        if isinstance(n, ast.BinOp):
            a, b = go(n.left), go(n.right)
            if isinstance(n.op, ast.Pow) and isinstance(n.left, (ast.UnaryOp, ast.BinOp)): raise Unsupported(f'expression {s!r}: powers')   # TinyExpr binds them another way
            f = {ast.Add: lambda: a + b, ast.Sub: lambda: a - b, ast.Mult: lambda: a * b, ast.Div: lambda: a / b, ast.Mod: lambda: math.fmod(a, b), ast.Pow: lambda: a ** b}.get(type(n.op))
            if f: return f()
        if isinstance(n, ast.Call) and isinstance(n.func, ast.Name) and n.func.id in FUNCS and not n.keywords: return float(FUNCS[n.func.id](*map(go, n.args)))
        raise Unsupported(f'expression {s!r}')
    try: return go(tree)
    except (ZeroDivisionError, ValueError, OverflowError, TypeError): raise Unsupported(f'expression {s!r}')


def number(v):
    if type(v) in (int, float): return v
    if isinstance(v, str):
        try: return int(v, 0)
        except ValueError:
            try: return float(v)
            except ValueError: pass
    raise Unsupported(f'value {v!r}')


def pack(ty, v, expr=False):
    if ty not in TYPES: raise Unsupported(f'value type {ty!r}')
    out = b''
    for x in v if isinstance(v, list) else [v]:
        x = evaluate(x) if expr else number(x)
        try:
            if ty in INTS:
                if not math.isfinite(x) or not expr and x != int(x): raise Unsupported(f'{ty} value {x!r}')
                x, n = int(x), struct.calcsize(TYPES[ty])
                if x >= 1 << 8 * n or x < -(1 << 8 * n - 1): raise Unsupported(f'{ty} value {x!r}')
                out += (x & (1 << 8 * n) - 1).to_bytes(n, 'little')
            else: out += struct.pack('<' + TYPES[ty], x)
        except (OverflowError, struct.error): raise Unsupported(f'{ty} value {x!r}')
    return out


# ---- a small AArch64 assembler: the instructions FPSLocker's format has, in the forms its collection uses ----
CONDS = {c: i for i, c in enumerate('eq ne cs cc mi pl vs vc hi ls ge lt gt le al nv'.split())}
CONDS.update(hs=2, lo=3)


def reg(s, kinds='xw'):
    s = str(s).lower()
    if s in ('sp', 'wsp', 'xzr', 'wzr', 'lr'): k, n = ('w' if s[0] == 'w' else 'x'), 30 if s == 'lr' else 31
    else:
        m = re.fullmatch(r'([xwsdhq])(\d+)', s)
        if not m: raise Unsupported(f'register {s!r}')
        k, n = m[1], int(m[2])
        if n > (30 if k in 'xw' else 31): raise Unsupported(f'register {s!r}')
    if k not in kinds: raise Unsupported(f'register {s!r}')
    if k == 'x' and n == 18: raise Unsupported('x18')   # the engine's own
    return k, n


def is_reg(s): return isinstance(s, str) and re.fullmatch(r'sp|wsp|xzr|wzr|lr|[xwsdhq]\d+', s.lower()) is not None
def spreg(s): return str(s).lower() in ('sp', 'wsp')


def field(v, bits, what, signed=False):
    lo, hi = (-(1 << bits - 1), 1 << bits - 1) if signed else (0, 1 << bits)
    if not lo <= v < hi: raise Unsupported(f'{what}: {v:#x} out of range')
    return v & (1 << bits) - 1


def fp_imm8(v, single):
    for i in range(256):
        e = (i >> 4 & 7) ^ 4
        if (-1.0 if i & 128 else 1.0) * (1 + (i & 15) / 16) * 2.0 ** (e - 3) == float(v): return i
    raise Unsupported(f'fmov {v}')


def bitmask(v, size):   # the logical immediate's N:immr:imms, or None
    m = (1 << size) - 1; v &= m
    if v in (0, m): return None
    for e in (2, 4, 8, 16, 32, 64):
        if e > size: break
        p = v & (1 << e) - 1
        if any(v >> i & (1 << e) - 1 != p for i in range(0, size, e)): continue
        ones = bin(p).count('1')
        for r in range(e):
            base = (1 << ones) - 1
            if (base >> r | base << e - r) & (1 << e) - 1 == p:
                return (1 if e == 64 else 0) << 12 | r << 6 | (~(2 * e - 1) & 0x3f if e < 64 else 0) | ones - 1
        return None
    return None


class Asm:
    """names: variables ($name) and constants; calls: functions (_name()), their offsets in the added code. at: ('m', offset) in main or ('c', offset) in the added code"""
    def __init__(self, variables, consts, calls): self.vars, self.consts, self.calls = variables, consts, calls

    def val(self, v):
        if isinstance(v, str) and v.startswith('$'):
            if v[1:] in self.consts: return self.consts[v[1:]]
            raise Unsupported(f'{v}: not declared')
        v = number(v)
        if v != int(v): raise Unsupported(f'value {v!r}')
        return int(v)

    def lo12(self, v):   # an offset: a variable's place in its page
        if isinstance(v, str) and v.startswith('$') and v[1:] in self.vars: return self.vars[v[1:]] & 0xfff
        return self.val(v)

    def block(self, ins, where, start, target=None):
        """The words of a list of instructions: [(offset, op)], op a plan operation: 8 hex digits or a relocation"""
        rows, labels, off = [], {}, start
        for i in ins:
            if isinstance(i, str) and i.startswith(':'): labels[i] = off; continue
            if not isinstance(i, list) or not i: raise Unsupported(f'instruction {i!r}')
            rows.append((off, i)); off += 4
        return [(o, self.one([x for x in i], where, o, labels)) for o, i in rows]

    def branch(self, t, where, pc, labels, bits, what):   # a branch inside its own block
        if isinstance(t, str) and t.startswith(':'):
            if t not in labels: raise Unsupported(f'label {t}')
            d = labels[t] - pc
        elif isinstance(t, str) and re.fullmatch(r'[+-]\s*(0x[0-9a-fA-F]+|\d+)', t): d = int(t.replace(' ', ''), 0)
        elif where == 'm': d = self.val(t) - pc   # an address of main, from main
        else: raise Unsupported(f'{what} from the added code to main')
        if d & 3: raise Unsupported(f'{what} {t!r}')
        return field(d >> 2, bits, what, True)

    def one(self, i, where, pc, labels):
        r = self.ins(i, where, pc, labels)
        return r if isinstance(r, str) else struct.pack('<I', r).hex()

    def ins(self, i, where, pc, labels):
        op, a = str(i[0]).lower(), i[1:]
        if op == 'nop' and not a: return 0xD503201F
        if op == 'ret': return 0xD65F0000 | (reg(a[0], 'x')[1] if a else 30) << 5
        if op in ('br', 'blr') and len(a) == 1: return (0xD61F0000 if op == 'br' else 0xD63F0000) | reg(a[0], 'x')[1] << 5
        if op in ('b', 'bl') and len(a) == 1:
            t = a[0]; m = re.fullmatch(r'_(\w+)\(\)', str(t))
            if m:
                if m[1] not in self.calls: raise Unsupported(f'function {t}')
                return ('b' if op == 'b' else 'l') + f'{self.calls[m[1]]:#x}'
            if isinstance(t, str) and t[:1] in ':+-': return (0x14000000 if op == 'b' else 0x94000000) | self.branch(t, where, pc, labels, 26, op)
            v = self.val(t)
            if v & 3: raise Unsupported(f'{op} {t}')
            return ('t' if op == 'b' else 'u') + f'{v:#x}'
        if op.startswith('b.') and op[2:] in CONDS and len(a) == 1: return 0x54000000 | self.branch(a[0], where, pc, labels, 19, op) << 5 | CONDS[op[2:]]
        if op in ('cbz', 'cbnz') and len(a) == 2:
            k, n = reg(a[0]); return (0x34000000 if op == 'cbz' else 0x35000000) | (k == 'x') << 31 | self.branch(a[1], where, pc, labels, 19, op) << 5 | n
        if op in ('tbz', 'tbnz') and len(a) == 3:
            k, n = reg(a[0]); b = self.val(a[1]); field(b, 6 if k == 'x' else 5, op)
            return (0x36000000 if op == 'tbz' else 0x37000000) | b >> 5 << 31 | (b & 31) << 19 | self.branch(a[2], where, pc, labels, 14, op) << 5 | n
        if op == 'adrp' and len(a) == 2:
            n = reg(a[0], 'x')[1]
            if isinstance(a[1], str) and a[1].startswith('$') and a[1][1:] in self.vars: return f'p{n}:{self.vars[a[1][1:]] & ~0xfff:#x}'
            v = self.val(a[1])
            if v & 0xfff: raise Unsupported(f'adrp {a[1]}')
            return f'q{n}:{v:#x}'
        if op in ('add', 'sub', 'cmp') and len(a) >= (2 if op == 'cmp' else 3):
            if op == 'cmp': a = ['xzr' if reg(a[0])[0] == 'x' else 'wzr'] + a
            (k, d), (k1, n) = reg(a[0]), reg(a[1]); s = (k == 'x') << 31 | (op != 'add') << 30 | (op == 'cmp') << 29
            if k != k1: raise Unsupported(f'{i}')
            if is_reg(a[2]):
                k2, m = reg(a[2])
                if k2 != k or len(a) > 3 or spreg(a[0]) or spreg(a[1]) or spreg(a[2]): raise Unsupported(f'{i}')
                return 0x0B000000 | s | m << 16 | n << 5 | d
            if str(a[0]).lower() in ('xzr', 'wzr') and op != 'cmp' or str(a[1]).lower() in ('xzr', 'wzr'): raise Unsupported(f'{i}')
            v = self.lo12(a[2]); sh = self.val(a[3]) if len(a) == 4 else 0
            if sh not in (0, 12) or len(a) > 4: raise Unsupported(f'{i}')
            if v < 0: s ^= 1 << 30; v = -v
            if v > 0xfff and not v & 0xfff and not sh: v >>= 12; sh = 12
            return 0x11000000 | s | (sh == 12) << 22 | field(v, 12, op) << 10 | n << 5 | d
        if op == 'mov' and len(a) == 2:
            k, d = reg(a[0])
            if is_reg(a[1]):
                k1, m = reg(a[1])
                if k != k1: raise Unsupported(f'{i}')
                if spreg(a[0]) or spreg(a[1]): return 0x11000000 | (k == 'x') << 31 | m << 5 | d
                return 0x2A0003E0 | (k == 'x') << 31 | m << 16 | d
            size = 64 if k == 'x' else 32; v = self.val(a[1]); s = (k == 'x') << 31
            if not -(1 << size - 1) <= v < 1 << size or spreg(a[0]): raise Unsupported(f'{i}')
            v &= (1 << size) - 1
            for h in range(size // 16):
                if v & ~(0xffff << 16 * h) == 0: return 0x52800000 | s | h << 21 | (v >> 16 * h) << 5 | d
            inv = v ^ (1 << size) - 1
            for h in range(size // 16):
                if inv & ~(0xffff << 16 * h) == 0: return 0x12800000 | s | h << 21 | (inv >> 16 * h) << 5 | d
            b = bitmask(v, size)
            if b is None: raise Unsupported(f'{i}')
            return 0x320003E0 | s | b << 10 | d
        if op == 'movk' and len(a) in (2, 3):
            k, d = reg(a[0]); sh = self.val(a[2]) if len(a) == 3 else 0
            if sh not in ((0, 16, 32, 48) if k == 'x' else (0, 16)): raise Unsupported(f'{i}')
            return 0x72800000 | (k == 'x') << 31 | sh // 16 << 21 | field(self.val(a[1]), 16, op) << 5 | d
        if op == 'csel' and len(a) == 4 and a[3] in CONDS:
            (k, d), (k1, n), (k2, m) = map(reg, a[:3])
            if not k == k1 == k2: raise Unsupported(f'{i}')
            return 0x1A800000 | (k == 'x') << 31 | m << 16 | CONDS[a[3]] << 12 | n << 5 | d
        if op in ('mul', 'madd', 'sdiv', 'udiv') and len(a) == (4 if op == 'madd' else 3):
            rs = [reg(x) for x in a]
            if len({k for k, _ in rs}) != 1 or any(spreg(x) for x in a): raise Unsupported(f'{i}')
            s, (d, n, m) = (rs[0][0] == 'x') << 31, [r for _, r in rs[:3]]
            if op in ('sdiv', 'udiv'): return 0x1AC00800 | s | (op == 'sdiv') << 10 | m << 16 | n << 5 | d
            return 0x1B000000 | s | m << 16 | (rs[3][1] if op == 'madd' else 31) << 10 | n << 5 | d
        if op == 'lsl' and len(a) == 3 and not is_reg(a[2]):
            (k, d), (k1, n) = reg(a[0]), reg(a[1]); size = 64 if k == 'x' else 32; v = self.val(a[2])
            if k != k1 or not 0 <= v < size: raise Unsupported(f'{i}')
            return (0xD3400000 if k == 'x' else 0x53000000) | (-v % size) << 16 | (size - 1 - v) << 10 | n << 5 | d
        if op in ('ldr', 'str', 'ldrb', 'strb', 'ldrh', 'strh', 'ldur', 'stur', 'ldurh', 'sturh', 'ldp', 'stp'): return self.mem(op, a, i)
        if op[0] in 'fsu': return self.fp(op, a, i)
        raise Unsupported(f'instruction {i}')   # mrs and svc among them: the rewriter replaces those in the game's code, so words of them must not go in after it

    def mem(self, op, a, i):
        pair = op in ('ldp', 'stp'); load = op[0] == 'l'; nr = 2 if pair else 1
        if len(a) < nr + 1 or not isinstance(a[nr], list) or not 1 <= len(a[nr]) <= 2: raise Unsupported(f'{i}')
        rs = [reg(x, 'xwsdq') for x in a[:nr]]; b = reg(a[nr][0], 'x')[1]; rest = a[nr + 1:]
        if any(spreg(x) for x in a[:nr]) or str(a[nr][0]).lower() == 'xzr' or rs[0][0] != rs[-1][0] or len(a[nr]) == 2 and is_reg(a[nr][1]): raise Unsupported(f'{i}')
        v = self.lo12(a[nr][1]) if len(a[nr]) == 2 else 0; pre = rest == ['!']; post = len(rest) == 1 and not pre
        if len(rest) > 1 or post and len(a[nr]) == 2: raise Unsupported(f'{i}')
        if post: v = self.val(rest[0])
        k, t = rs[0]; vec = k in 'sdq'
        if pair:
            sz, lg = {'w': (0, 2), 'x': (2, 3), 's': (0, 2), 'd': (1, 3), 'q': (2, 4)}[k]
            if v & (1 << lg) - 1: raise Unsupported(f'{i}')
            return 0x28000000 | sz << 30 | vec << 26 | (3 if pre else 1 if post else 2) << 23 | load << 22 | field(v >> lg, 7, op, True) << 15 | rs[1][1] << 10 | b << 5 | t
        byte, half, un = op.endswith('b'), op.endswith('h'), 'ur' in op
        if (byte or half) and k != 'w' : raise Unsupported(f'{i}')
        lg = 0 if byte else 1 if half else {'w': 2, 'x': 3, 's': 2, 'd': 3, 'q': 4}[k]
        base = 0x38000000 | (lg & 3) << 30 | vec << 26 | ((1 if load else 0) | (2 if lg == 4 else 0)) << 22
        if pre or post: return base | field(v, 9, op, True) << 12 | (3 if pre else 1) << 10 | b << 5 | t
        if un or v < 0 or v & (1 << lg) - 1: return base | field(v, 9, op, True) << 12 | b << 5 | t
        return base | 1 << 24 | field(v >> lg, 12, op) << 10 | b << 5 | t

    def fp(self, op, a, i):
        def f(x): return reg(x, 'sd')
        ty = lambda k: (k == 'd') << 22
        two = {'fmul': 0x0800, 'fdiv': 0x1800, 'fadd': 0x2800, 'fsub': 0x3800, 'fminnm': 0x7800}
        if op in two and len(a) == 3:
            (k, d), (k1, n), (k2, m) = map(f, a)
            if k == k1 == k2: return 0x1E200000 | ty(k) | m << 16 | two[op] | n << 5 | d
        if op in ('fneg', 'fsqrt') and len(a) == 2:
            (k, d), (k1, n) = map(f, a)
            if k == k1: return (0x1E214000 if op == 'fneg' else 0x1E21C000) | ty(k) | n << 5 | d
        if op == 'fcvt' and len(a) == 2:
            (k, d), (k1, n) = map(f, a)
            if k != k1: return 0x1E224000 | ty(k1) | (k == 'd') << 15 | n << 5 | d
        if op == 'fmadd' and len(a) == 4:
            (k, d), (k1, n), (k2, m), (k3, r) = map(f, a)
            if k == k1 == k2 == k3: return 0x1F000000 | ty(k) | m << 16 | r << 10 | n << 5 | d
        if op == 'fcsel' and len(a) == 4 and a[3] in CONDS:
            (k, d), (k1, n), (k2, m) = map(f, a[:3])
            if k == k1 == k2: return 0x1E200C00 | ty(k) | m << 16 | CONDS[a[3]] << 12 | n << 5 | d
        if op in ('fcmp', 'fcmpe') and len(a) == 2:
            k, n = f(a[0]); e = (op == 'fcmpe') << 4
            if not is_reg(a[1]):
                if number(a[1]) == 0: return 0x1E202008 | ty(k) | e | n << 5
            else:
                k1, m = f(a[1])
                if k == k1: return 0x1E202000 | ty(k) | m << 16 | e | n << 5
        if op == 'fmov' and len(a) == 2:
            k, d = reg(a[0], 'xwsd')
            if not is_reg(a[1]):
                if k in 'sd': return 0x1E201000 | ty(k) | fp_imm8(number(a[1]), k == 's') << 13 | d
            else:
                k1, n = reg(a[1], 'xwsd')
                if k == k1 and k in 'sd': return 0x1E204000 | ty(k) | n << 5 | d
                if (k, k1) in (('s', 'w'), ('d', 'x')): return 0x1E270000 | (k == 'd') << 31 | ty(k) | n << 5 | d
                if (k, k1) in (('w', 's'), ('x', 'd')): return 0x1E260000 | (k == 'x') << 31 | ty(k1) | n << 5 | d
        if op in ('scvtf', 'ucvtf') and len(a) == 2:
            (k, d), (k1, n) = f(a[0]), reg(a[1]); return 0x1E220000 | (op == 'ucvtf') << 16 | ty(k) | (k1 == 'x') << 31 | n << 5 | d
        if op == 'fcvtzu' and len(a) == 2:
            (k, d), (k1, n) = reg(a[0]), f(a[1]); return 0x1E390000 | ty(k1) | (k == 'x') << 31 | n << 5 | d
        raise Unsupported(f'instruction {i}')


# The one built-in function the engine can give: ticks of the Switch's 19.2 MHz clock to nanoseconds (x0 to x0)
TICKS_NS = [['mov', 'x9', 625], ['mul', 'x0', 'x0', 'x9'], ['mov', 'x9', 12], ['udiv', 'x0', 'x0', 'x9'], ['ret']]


def convert(text, build, image):
    try: return _convert(text, build, image)
    except (KeyError, TypeError, ValueError, IndexError) as e: raise Unsupported(f'not in the format ({type(e).__name__}: {e})')


def _convert(text, build, image):
    import yaml
    text = re.sub(r'(?<=[\[,\s])(:[A-Za-z_]\w*)(?=\s*[\],])', r'"\1"', text)   # jump labels, which PyYAML does not take unquoted
    try: doc = yaml.load(text, Loader=yaml.SafeLoader)
    except yaml.YAMLError as e: raise Unsupported(f'not readable: {str(e).splitlines()[0]}')
    if not isinstance(doc, dict): raise Unsupported('empty')
    if not re.fullmatch('[0-9a-f]{32}', build): raise Unsupported(f'build {build!r}')
    if doc.get('Addons'): raise Unsupported('it needs extra files')
    lists = {k: doc.get(k) or [] for k in ('DECLARATIONS', 'MASTER_WRITE', 'ALL_FPS')}
    for v in lists.values():
        if not isinstance(v, list) or any(not isinstance(e, dict) or 'type' not in e for e in v): raise Unsupported('not in the format')
    if any(e['type'] == 'asm_a32' for e in lists['MASTER_WRITE']): raise Unsupported('a 32-bit game')
    # declarations: data first (its places), then the code in order
    data, variables, consts, calls, code, funcs = bytearray(), {}, {}, {}, 0, []
    for e in lists['DECLARATIONS']:
        n, t = str(e.get('name')), e['type']
        if t == 'const': consts[n] = int(number(e['value'])); continue
        if t == 'code': funcs.append((n, e['instructions'])); continue
        if t != 'variable': raise Unsupported(f'declaration {t}')
        b = pack(e['value_type'], e['evaluate'], True) if e.get('evaluate') is not None else pack(e['value_type'], e['default_value'])
        size = struct.calcsize(TYPES[e['value_type']]); data += bytes(-len(data) % size); variables[n] = len(data); data += b
    if '_convertTickToTimeSpan()' in text: funcs.insert(0, ('convertTickToTimeSpan', TICKS_NS))
    for n, ins in funcs:
        if not isinstance(ins, list): raise Unsupported('not in the format')
        calls[n] = code; code += 4 * sum(not (isinstance(i, str) and i.startswith(':')) for i in ins)
    if code > AUX or len(data) > AUX: raise Unsupported('too long')
    asm, words, aux = Asm(variables, consts, calls), {}, []
    for n, ins in funcs: aux += [(o, w) for o, w in asm.block(ins, 'c', calls[n])]

    def old(off):
        if off < 0 or off & 3 or off + 4 > len(image): raise Unsupported(f'main+{off:#x} is outside the game')
        return bytes(image[off:off + 4])
    for e in lists['MASTER_WRITE']:
        if e['type'] not in ('bytes', 'asm_a64'): raise Unsupported(f'write {e["type"]}')
        off = int(number(e['main_offset']))
        if e['type'] == 'asm_a64':
            if off & 3: raise Unsupported(f'code at {off:#x}')
            for o, w in asm.block(e['instructions'], 'm', off): old(o); words[o] = w
            continue
        for j, c in enumerate(pack(e['value_type'], e['value'])):
            o = off + j & ~3; w = words.get(o, old(o).hex())
            if not re.fullmatch('[0-9a-f]{8}', w): raise Unsupported(f'two writes at {o:#x}')
            w = bytearray.fromhex(w); w[off + j & 3] = c; words[o] = w.hex()
    plan = [f'm{o:#x},{old(o).hex()},{w}' for o, w in sorted(words.items()) if old(o).hex() != w]
    if words or variables:
        plan += [f'c{o:#x},-,{w}' for o, w in aux]
        data += bytes(-len(data) % 4)
        plan += [f'd{o:#x},-,{bytes(data[o:o + 4]).hex()}' for o in range(0, len(data), 4)]
    if len(plan) > 512: raise Unsupported('too long')

    # the frame's part: "w <region> <count> <offsets> <bytes>", with a condition before it: "i <region> <count> <offsets> <type> <comparison> <bytes>"; "r <fps>": a frame limit
    def place(a):
        if not isinstance(a, list) or not 2 <= len(a) <= 9: raise Unsupported(f'address {a!r}')
        if a[0] == 'VARIABLE':
            if a[1] not in variables or len(a) != 2: raise Unsupported(f'address {a!r}')
            return f'V 1 {variables[a[1]]:x}'
        if a[0] != 'MAIN': raise Unsupported(f'address {a!r}')   # HEAP and ALIAS: no file of the collection has them
        o = [int(number(x)) for x in a[1:]]
        return f'M {len(o)} ' + ' '.join(f'{x & (1 << 64) - 1:x}' for x in o)
    ops = []
    for e in lists['ALL_FPS']:
        t = e['type']
        if t == 'block': continue   # about FPSLocker's own frame delay, which there is none of here
        if t not in ('write', 'evaluate_write', 'compare', 'evaluate_compare'): raise Unsupported(f'{t}')
        cond = ''
        if t.endswith('compare'):
            if e.get('compare_type') not in ('<', '<=', '>', '>=', '==', '!='): raise Unsupported('comparison')
            ct = e['compare_value_type']; c = pack(ct, e['compare_value'])
            if len(c) != struct.calcsize(TYPES[ct]): raise Unsupported('comparison')
            cond = f'i {place(e["compare_address"])} {TYPES[ct]} {e["compare_type"]} {c.hex()} '
        if e.get('value_type') == 'refresh_rate':
            v = evaluate(e['value']) if t.startswith('evaluate') else float(number(e['value']))
            if not 5 <= v <= 1000: raise Unsupported(f'frame limit {v}')
            ops.append(cond + f'r {int(round(v))}'); continue
        ops.append(cond + f'w {place(e["address"])} {pack(e["value_type"], e["value"], t.startswith("evaluate")).hex()}')
    if len(ops) > 256 or any(len(o) > 1000 for o in ops): raise Unsupported('too long')
    if not plan and not ops and not lists['ALL_FPS']: raise Unsupported('nothing in it')
    return ';'.join(f'{build},{p}' for p in plan), '\n'.join(ops) + ('\n' if ops else '')


# ---- the launcher's side: one file for each game and build, fetched when the player turns its 60 fps patch on (pnl_tool.py fps-patch), applied at each start ----
SOURCE = 'https://raw.githubusercontent.com/masagrator/FPSLocker-Warehouse/v4/SaltySD/plugins/FPSLocker/patches'
OWN = re.compile(r'^(fpslocker|fps_|step_)', re.M)   # rows of a profile that sees to the frame rate itself


def patch_file(data, tid, build): return data / 'fps-patches' / tid.upper() / f'{build[:16].upper()}.yaml'


def fetch(data, tid, build, tsv):
    """Prints "state=ok", "state=own" (the game's profile has a 60 fps unlock of its own), "state=none" (no patch for this version) or "state=error" and "why=..." """
    import os, subprocess
    if OWN.search(tsv): print('state=own'); return 0
    f = patch_file(data, tid, build); f.parent.mkdir(parents=True, exist_ok=True); tmp = f.with_suffix('.part')
    r = subprocess.run(['curl', '-sSL', '--proto', '=https', '--max-time', '20', '--max-filesize', '1000000', '-o', str(tmp), '-w', '%{http_code}', f'{SOURCE}/{tid.upper()}/{build[:16].upper()}.yaml'],
                       capture_output=True, text=True)
    if r.returncode == 0 and r.stdout.strip() == '200' and tmp.is_file(): os.replace(tmp, f)
    else:
        if tmp.exists(): tmp.unlink()
        if r.returncode == 0 and r.stdout.strip() == '404': print('state=none'); return 0
        if not f.is_file(): print('state=error'); print('why=the list of patches could not be reached'); return 0   # (an earlier download goes on being used)
    return 1


def start_env(data, tid, build, image, tsv):
    """The start's environment lines with the patch on; [] and a reason when it cannot be used"""
    f = patch_file(data, tid, build)
    if OWN.search(tsv): return [], "the game's profile sets its frame rate itself"
    if not f.is_file(): return [], 'no patch for this version of the game'
    try: plan, ops = convert(f.read_text(encoding='utf-8-sig', errors='replace'), build[:32].lower(), image)
    except Unsupported as e: return [], f'not usable here: {e}'
    o = f.with_suffix('.ops'); o.write_text(ops)
    return ['DM_FPSLOCKER_INTERVAL=1', f'PNL_FPS_OPS={o}', f'PNL_FPS_NAME={f.name}'] + ([f'DM_FPSLOCKER_PLAN={plan}'] if plan else []), ''
