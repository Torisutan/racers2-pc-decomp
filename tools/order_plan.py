"""order_plan.py - which operand of a sum or product VC6 loads first, and what in the source decides it.

WHY. When the OG and our build differ only in `fld a; fadd b` against `fld b; fadd a`, writing b + a changes nothing: C2 sorts the
operands and the text order of a commutative pair is lost. What decides is a sort key, and the key depends on where the
function first mentions each symbol. This tool shows the pairs that are turned round against retail with the compiler's own keys.

  python tools/order_plan.py --pc 0x004626e0                  source, flags and function from the ledger
  python tools/order_plan.py --pc 0x004626e0 --src src/x/X.cpp [--func S]   another source file; S = part of the mangled name
  python tools/order_plan.py --pc 0x004626e0 --ids            symbol numbers (lower = the compiler met it earlier)
  python tools/order_plan.py --pc 0x004626e0 --il first|last  the statements in the first or last round of the optimiser, with keys
  python tools/order_plan.py --pc 0x004626e0 --keys           every sum and product of the last round with the keys of all operands
  python tools/order_plan.py --check-all [--jobs 2]           the rule against every byte-equal DONE row (accuracy figure)
  python tools/order_plan.py --selftest
Run it with tools/.venv/Scripts/python.exe (needs capstone). Exit: 0 done, 1 a check failed, 2 the function could not be examined.

WHAT IT DOES. It compiles the file with the project's SP5 compiler under a small debugger and reads C2.DLL's expression trees right
after the operands were sorted, so numbers and keys are the compiler's own. It then compares our code with retail. It writes
nothing outside a private folder below the usual build folder; several runs at once are safe. Windows only, SP5 C2.DLL
(12.00.8966) only; a row recorded with another backend is examined with SP5 and the output says so.

THE RULE. The larger key is loaded first. key = depth, then size, then a hash of 16 bits.
  named variable, member of a local struct, global   depth 0  size 1  hash 32 * id
  *p, offset 0 (the x of a Vector behind a pointer)  depth 0  size 1  hash (low byte of 32 * id(p)) * 256 + 7: only id mod 8 counts
  p->m, offset above 0                               depth 1  size 2  hash 32 * id(p) + 2 * offset + 40
  constant                                           size 0: always last;    expression: deeper, so before its simple partners
Then one exchange: if the first of a pair is *p or p->m and the second a named variable in memory, the variable is loaded first.
Ids: parameters first (the last one = 1), then the function's own text in the order it mentions things, then the inlined code level
by level. A member of a local struct has an id of its own. Declaration order and names do not count. Locals fill 01-1f, then go on at
100; globals start at 20. So for two variables, or two pointers with one offset, the one MET LATER is loaded first.
Temporaries: in the last round a repeated address `p + offset` is a temporary, shown as t#n. Its hash uses 64 * n, so behind it at offset 0
only n mod 4 counts and ANY earlier text can turn the pair, not just the line itself. The output says `temporary` there; such a
pair only tells that the number of expressions before it is off by one to three, so do not try spellings on it.

READING THE RESULT. `turned round` = retail loads the other one first. Below it stand the operands with their keys and what retail
needs. `same offset` = both operands are [p+n] with the same n; they are told apart by where the pointer was loaded from.
`cannot tell` = even that is the same or unknown on one side; look at these places by hand, they are NOT known to be right.
An id is a target, never evidence: rule 0 still asks for the statement in the developers' text that mentions the symbol earlier or later.

VALIDATION (--check-all, 2026-12-23, 280 files, 86 s with 2 jobs): 4632 DONE rows that are byte-equal with SP5. All 22287 operand keys that
the formulas above cover are the compiler's keys. Of the pairs that could be found in the code 1560 stand in the order of the
rule and 9 the other way round (99.4 %); without pairs that contain a constant 1010 and 8 (99.2 %). 401 pairs occur in both orders and count for neither.
Of the 9, four compare a converted integer, where the exchange does not happen; the others are not explained. NOT covered: 9792 further
pairs that could not be found in the listing (integer sums, address arithmetic, values already in a register). Integer pairs are
compared with retail but not explained. That ids follow the first mention rests on small tests (some are in --selftest), not on a count."""
import argparse, collections, contextlib, ctypes as C, ctypes.wintypes as W, difflib, io, json, os, re, shutil, sqlite3, struct, sys, tempfile
import concurrent.futures as cf
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import match_function_2 as M  # noqa: E402
try:
    import capstone
except ImportError:
    sys.exit('order_plan: capstone is missing; run with tools/.venv/Scripts/python.exe (docs/ai/tooling.md)')

ROOT = M.ROOT
DB = os.path.join(ROOT, 'docs', 'evidence', '_db', 'lr2.sqlite')
C2_STAMP = 0x39a4a91a                             # PE time stamp of the SP5 C2.DLL the addresses below belong to
C2_BASE, C2_SIZE = 0x10700000, 0xba000
SORTED = 0x1070bbbc                               # the operands of a list have just been sorted, eax = the node
CURRENT = 0x107ac378                              # -> the function being compiled


class OrderError(Exception):
    pass


# ------------------------------------------------------------------------------------------ a small debugger for the 32-bit CL.EXE
class _StartupInfo(C.Structure):
    _fields_ = [('cb', W.DWORD), ('a', C.c_void_p * 3), ('b', W.DWORD * 8), ('w', W.WORD), ('cb2', W.WORD), ('r', C.c_void_p),
                ('h', C.c_void_p * 3)]


class _ProcessInfo(C.Structure):
    _fields_ = [('process', W.HANDLE), ('thread', W.HANDLE), ('pid', W.DWORD), ('tid', W.DWORD)]


class _Event(C.Structure):
    _fields_ = [('code', W.DWORD), ('pid', W.DWORD), ('tid', W.DWORD), ('pad', W.DWORD), ('u', C.c_ubyte * 160)]


class _Context(C.Structure):                      # WOW64_CONTEXT
    _fields_ = [('flags', W.DWORD), ('dr', W.DWORD * 6), ('fp', C.c_ubyte * 112)] + \
               [(n, W.DWORD) for n in 'gs fs es ds edi esi ebx edx ecx eax ebp eip cs efl esp ss'.split()] + [('ext', C.c_ubyte * 512)]


def _kernel():
    if os.name != 'nt':
        raise OrderError('needs Windows: it reads the running compiler through the Windows debugging interface')
    k = C.WinDLL('kernel32', use_last_error=True)
    for f in ('ReadProcessMemory', 'WriteProcessMemory'):
        getattr(k, f).argtypes = [W.HANDLE, C.c_void_p, C.c_void_p, C.c_size_t, C.c_void_p]
    k.Wow64GetThreadContext.argtypes = k.Wow64SetThreadContext.argtypes = [W.HANDLE, C.c_void_p]
    k.GetFinalPathNameByHandleW.argtypes = [W.HANDLE, W.LPWSTR, W.DWORD, W.DWORD]
    k.FlushInstructionCache.argtypes = [W.HANDLE, C.c_void_p, C.c_size_t]
    k.CloseHandle.argtypes = [W.HANDLE]
    k.WaitForSingleObject.argtypes = [W.HANDLE, W.DWORD]
    return k


class Debugger:
    """Runs one command and calls back whenever C2.DLL reaches an address."""

    def __init__(self):
        self.k, self.process, self.slide, self.code = _kernel(), None, 0, None

    def read(self, a, n):
        b = C.create_string_buffer(n)
        self.k.ReadProcessMemory(self.process, a + self.slide if C2_BASE <= a < C2_BASE + C2_SIZE else a, b, n, None)
        return b.raw

    def u32(self, a):
        return struct.unpack('<I', self.read(a, 4))[0]

    def text(self, a):
        return self.read(a, 200).split(b'\0')[0].decode('latin-1')

    def _write(self, a, b):
        self.k.WriteProcessMemory(self.process, a, b, len(b), None)
        self.k.FlushInstructionCache(self.process, a, len(b))

    def run(self, cmd, cwd, env, stops):
        k, si, pi = self.k, _StartupInfo(), _ProcessInfo()
        si.cb, si.b[7] = C.sizeof(si), 0x100      # its own (empty) output handles: the messages were seen in the first compile
        block = C.create_unicode_buffer('\0'.join('%s=%s' % x for x in env.items()) + '\0\0')
        # DEBUG_PROCESS is 1, DEBUG_ONLY_THIS_PROCESS is 2: SP5's CL.EXE loads C2.DLL itself
        if not k.CreateProcessW(None, C.create_unicode_buffer(cmd), None, None, False, 2 | 0x400 | 0x8000000, block, cwd, C.byref(si), C.byref(pi)):
            raise OrderError('CL.EXE did not start (Windows error %d)' % C.get_last_error())
        self.process = pi.process
        threads, orig, step, ev = {}, {}, None, _Event()
        while True:
            k.WaitForDebugEvent(C.byref(ev), -1)
            go, u = 0x10002, bytes(ev.u)
            if ev.code == 3:                      # process created
                threads[ev.tid] = struct.unpack_from('<Q', u, 16)[0]
                k.CloseHandle(struct.unpack_from('<Q', u, 0)[0])
            elif ev.code == 2:
                threads[ev.tid] = struct.unpack_from('<Q', u, 0)[0]
            elif ev.code == 6:                    # DLL loaded
                fh, base = struct.unpack_from('<QQ', u, 0)
                name = C.create_unicode_buffer(600)
                k.GetFinalPathNameByHandleW(fh, name, 600, 0)
                if name.value.upper().endswith('\\C2.DLL'):
                    self.slide = base - C2_BASE
                    for a in stops:
                        orig[a] = self.read(a, 1)
                        self._write(a + self.slide, b'\xcc')
                k.CloseHandle(fh)
            elif ev.code == 5:                    # process ended
                self.code = struct.unpack_from('<I', u, 0)[0]
                k.ContinueDebugEvent(ev.pid, ev.tid, go)
                break
            elif ev.code == 1:
                code, at = struct.unpack_from('<I', u, 0)[0], struct.unpack_from('<Q', u, 16)[0]
                if code in (0x80000003, 0x4000001f):
                    a = at - self.slide
                    if a in orig:
                        x = _Context()
                        x.flags = 0x10007
                        k.Wow64GetThreadContext(threads[ev.tid], C.byref(x))
                        self._write(at, orig[a])
                        stops[a](self, x)
                        x.eip, step = at, at
                        x.efl |= 0x100
                        k.Wow64SetThreadContext(threads[ev.tid], C.byref(x))
                elif code in (0x80000004, 0x4000001e):
                    if step:
                        self._write(step, b'\xcc')
                        step = None
                else:
                    go = 0x80010001
            k.ContinueDebugEvent(ev.pid, ev.tid, go)
        k.WaitForSingleObject(pi.process, 10000)  # it holds the work folder until it is really gone
        k.CloseHandle(pi.process)
        k.CloseHandle(pi.thread)


# ------------------------------------------------------------------------------------------ C2's expression trees
OPS = {0x16d: '+', 0x16e: '-', 0x16f: '*', 0x175: '/'}
UNARY = {0x162, 0x15d, 0x15a, 0x15b, 0x15e, 0x15f, 0x161}


class Node:
    __slots__ = ('kind', 'name', 'off', 'key', 'id', 'kids', 'op', 'base', 'index', 'dst')

    def __init__(self):
        self.kind, self.name, self.off, self.key, self.id, self.kids, self.op = '', '', 0, 0, 0, [], 0
        self.base = self.index = self.dst = None

    def __repr__(self):
        off = '+%d' % self.off if self.off else ''
        if self.kind == 'sym':
            return '%s%s#%x' % (self.name, off, self.id)
        if self.kind == 'const':
            return 'const'
        if self.kind == 'mem':
            return '[%r%s%s]' % (self.base or '', '+%r' % self.index if self.index else '', off)
        return '(%s)' % (' %s ' % OPS.get(self.op, 'op%x' % self.op)).join(map(repr, self.kids)) if len(self.kids) > 1 else \
            'op%x(%s)' % (self.op, self.kids[0] if self.kids else '')


def read_symbol(d, at, n):
    f = struct.unpack('<12I', d.read(at, 48))
    n.id = f[7]
    if not f[0] and f[2] and f[2] != at:          # a member: the struct's symbol holds the name
        p = struct.unpack('<8I', d.read(f[2], 32))
        if p[0]:
            n.off, f = f[9], p
    n.name = 't'
    if f[0]:
        q = d.u32(f[0] + 0x18)
        n.name = (d.text(q) if q > 0x10000 else '') or '?'


def read_node(d, a, depth=0):
    r = d.read(a, 0x34)
    w, n, k = struct.unpack('<13I', r), Node(), r[8]
    n.op, n.key = w[1] & 0xffff, w[3]
    if depth > 14:
        n.kind = 'const'
    elif k in (1, 2, 3, 4):
        made = d.u32(w[5] + 0x14) if w[5] > 0x10000 else 0
        if made and k < 3:                        # a temporary: show what it was made of, under the key of the use
            n = read_node(d, made, depth + 1)
            n.key = w[3]
        else:
            n.kind = 'sym'
            if w[5] > 0x10000:
                read_symbol(d, w[5], n)
    elif k in (5, 6):
        n.kind, n.off = 'mem', w[9]
        n.base = read_node(d, w[10], depth + 1) if w[10] else None
        n.index = read_node(d, w[11], depth + 1) if w[11] else None
        b = n.base
        if b and b.kind == 'op' and b.op == 0x16d and len(b.kids) == 2 and b.kids[1].kind == 'const' and isinstance(b.kids[1].name, int):
            n.off, n.base = n.off + b.kids[1].name, b.kids[0]
        n.off &= 0xffffffff
    elif k >= 12:
        n.kind, c = 'op', w[6]
        while c and len(n.kids) < 40:
            n.kids.append(read_node(d, c, depth + 1))
            c = d.u32(c)
    else:
        n.kind, n.name = 'const', struct.unpack('<i', r[0x18:0x1c])[0] if k == 7 else ''
    return n


def strip(n):
    while n.kind == 'op' and n.op in UNARY and len(n.kids) == 1:
        n = n.kids[0]
    return n


def walk(n):
    for k in n.kids + [n.base, n.index]:
        if k is not None:
            yield from walk(k)
    yield n


def round_of(trees, which):
    """The trees of the first or the last round (the optimiser visits a root again in every round)."""
    seen, out = set(), []
    for t in trees if which == 'first' else reversed(trees):
        if t[0] in seen:
            break
        seen.add(t[0])
        out.append(t[1])
    return out if which == 'first' else out[::-1]


def formula(n):
    """The hash the rule gives a plain operand, or None where the rule says nothing."""
    s = n if n.kind == 'sym' else n.base if n.kind == 'mem' and not n.index else None
    if s is None or s.kind != 'sym' or s.id > 0x7ff or n.off >= 0x1000 or n.key & 0xffff == n.id:   # the last: an address, `&x`
        return None
    h = (64 if s.name == 't' else 32) * s.id
    return (h if n.kind == 'sym' else h + 2 * n.off + 40 if n.off else (h & 0xff) << 8 | 7) & 0xffff


def parts(n):
    return n.key >> 24, n.key >> 16 & 255, n.key & 0xffff


def temporary(n):
    m = strip(n)
    return m.kind == 'mem' and m.base is not None and m.base.kind == 'sym' and m.base.name == 't'


def describe(n):
    s = '%-34r depth %d size %d hash %04x' % ((n,) + parts(n))
    if temporary(n):
        s += '  temporary %x, mod 4 = %d' % (strip(n).base.id, strip(n).base.id & 3)
    return s


def needs(a, b):
    """What retail's order asks for, when our build loads a before b."""
    if temporary(a) and temporary(b) and not strip(a).off and not strip(b).off:
        return 'both go through numbered temporaries: only n mod 4 counts, any earlier text can turn this pair'
    if (temporary(a) or temporary(b)):
        return 'one side is a numbered temporary; its number depends on all text before it'
    if parts(a)[:2] != parts(b)[:2]:
        return 'depth or size decides here, not the ids: in retail one side is another kind of operand (a named local, a value already loaded, an inline)'
    p, q = strip(a), strip(b)
    if p.kind == q.kind == 'sym':
        return 'retail needs %r met AFTER %r (or in a deeper inline)' % (q, p)
    if p.kind == q.kind == 'mem' and p.base and q.base:
        return 'same pointer: the larger offset goes first' if repr(p.base) == repr(q.base) else \
            'retail needs the pointer %r met AFTER %r' % (q.base, p.base)
    return 'variable against pointer load: a variable in memory goes first'


# ------------------------------------------------------------------------------------------ compiling
class Build:
    """One source file compiled with SP5 in a private folder: listing, object, expression trees."""

    def __init__(self, src, flags, wanted=None):
        self.trees = {}
        tc = M.toolchain_bin('sp5')
        dll = open(os.path.join(tc, 'C2.DLL'), 'rb').read()
        if struct.unpack_from('<I', dll, struct.unpack_from('<I', dll, 0x3c)[0] + 8)[0] != C2_STAMP:
            raise OrderError('this is not the SP5 C2.DLL (12.00.8966) whose addresses the tool knows')
        os.makedirs(M.BUILD_DIR, exist_ok=True)
        work = tempfile.mkdtemp(prefix='order_plan_', dir=M.BUILD_DIR)
        try:
            said = io.StringIO()
            try:
                with contextlib.redirect_stderr(said), contextlib.redirect_stdout(said):
                    obj = M.compile_obj(src, 'sp5', flags + ' /FA /Fao.asm', [], work_dir=work)
            except (SystemExit, Exception) as x:
                raise OrderError('%s does not compile with SP5, nothing can be said about it:\n%s' % (src, (said.getvalue() or str(x)).strip()[-1500:]))
            self.obj = M.coff_obj(open(obj, 'rb').read())
            M._coff_cache.clear()
            self.listing = parse_listing(open(os.path.join(work, 'o.asm'), encoding='latin-1').read())
            if wanted is None or wanted(self):
                env = dict(os.environ, PATH=tc + os.pathsep + os.environ.get('PATH', ''), INCLUDE=M._include_path([]))
                d = Debugger()
                d.run('"%s" %s "/Fo%s" "%s"' % (os.path.join(tc, 'CL.EXE'), flags, os.path.join(work, 'd.obj'), os.path.abspath(src)),
                      work, env, {SORTED: self._stop})
                if d.code:
                    raise OrderError('the compiler ended with code %s under the debugger' % d.code)
        finally:
            shutil.rmtree(work, ignore_errors=True)

    only = None                                   # the functions whose trees are wanted

    def _stop(self, d, x):
        f = d.u32(CURRENT)
        name = d.text(d.u32(f + 0x18)) if f > 0x10000 else '?'
        if self.only and name not in self.only:
            return
        n, to = read_node(d, x.eax), d.u32(x.eax + 0x1c)
        n = strip(n)
        if to > 0x10000 and d.read(to + 8, 1)[0] in (1, 2, 3, 4, 5, 6):
            n.dst = read_node(d, to)
        self.trees.setdefault(name, []).append((x.eax, n))

    def functions(self):
        co, out = self.obj, {}
        for si, fs in co['funcs_by_sec'].items():
            sec = co['sections'][si - 1]
            for v, name in fs:
                e = M._func_end(co, sec, v)
                raw = co['data'][sec['ptrraw'] + v:sec['ptrraw'] + e]
                out[name] = (raw, {r - v: '%s+%d' % (co['symbols'][y]['name'], struct.unpack_from('<i', raw, r - v)[0])
                                   for r, y, _ in sec['relocs'] if v <= r <= e - 4})
        return out


def parse_listing(text):
    """{function: (instructions, parameters)} from the /FA listing."""
    out, cur, equ, name = {}, None, {}, None
    for l in text.splitlines():
        m = re.match(r'(\S+)\s+PROC NEAR', l)
        if m:
            name, cur = m.group(1), []
            out[name] = (cur, {k for k, v in equ.items() if v > 0})
            equ = {}
            continue
        if re.match(r'\S+\s+ENDP', l):
            cur = None
        m = re.match(r'(\S+) = (-?\d+)\s*$', l)
        if m:
            equ[m.group(1)] = int(m.group(2))
        if cur is None:
            continue
        m = re.match(r'\t([a-z][a-z0-9]*)(?:\t(.*))?$', l.split(';')[0].rstrip())
        if m and m.group(1) != 'npad':
            cur.append((m.group(1) + ' ' + (m.group(2) or '')).strip())
    return out


# ------------------------------------------------------------------------------------------ operand order in machine code
class Val(str):
    """Signature of a value; .origin = where its pointer came from (to tell two [p+4] apart)."""
    origin = ''


def val(s, origin=''):
    v = Val(s)
    v.origin = origin or s
    return v


def listing_sig(params):
    def sig(o):
        o = re.sub(r'^\w+ PTR ', '', o)
        if o.startswith('__real@'):
            return 'K'
        m = re.match(r'(?:([^\[\s]+?)(?:\+(\d+))?)?(?:\[(.*)\])?$', o)
        if not m:
            return '?'
        n, off, br = m.groups()
        off = int(off or 0)
        q = re.search(r'([+-]\d+)$', br or '')
        if n:
            if re.match(r'\$T|tv', n):
                return 't'
            par = n in params
            n = re.sub(r'\$S?\d*$', '', n)
            if not br or not re.search('esp|ebp', br):
                return '%s+%d' % (n, off)
            return '%s@%s+%d' % (n, q.group(1) if q else '0', off + (4 if par else 0))
        return '*+%d' % (int(q.group(1)) if q else 0)
    return sig


def code_sig(o):
    m = re.search(r'\[(.*)\]', o)
    b = m.group(1) if m else o
    if b.startswith('esp'):
        return 'stack' + b[3:]
    if 'G' in b and not re.match('e..', b):
        return 'global'
    q = re.search(r'([+-]\d+)$', b)
    return '*' + (q.group(1) if q else '+0')


def origins(ins, globs=()):
    """Per instruction: what every register holds before it, as a text without register names; '@' = the global it names."""
    reg, out = {'ecx': 'ecx at entry'}, []
    look = lambda r: reg.get(r, '?')

    def mem(o):
        b = re.search(r'\[(.*)\]', o)
        return '[%s]' % re.sub(r'\be[a-ds][xi]\b|\bebp\b', lambda m: look(m.group()), b.group(1)) if b else o
    for j, l in enumerate(ins):
        out.append(dict(reg, **{'@': globs[j] or '?'} if globs else {}))
        m, _, o = l.partition(' ')
        p = re.split(r',(?![^\[]*\])', o)
        r = p[0]
        if m == 'call':
            reg.update(eax='result', ecx='?', edx='?')
        elif re.match(r'(e[a-d]x|e[sd]i|ebp)$', r) and m not in ('cmp', 'test', 'push'):
            if m == 'mov' and len(p) == 2:
                t = mem(p[1]) if '[' in p[1] else look(p[1]) if re.match('e..$', p[1]) else 'k' + p[1]
            elif m == 'lea':
                t = mem(p[1])[1:-1]
            elif m in ('add', 'sub') and len(p) == 2 and re.match(r'\d+$', p[1]):
                t = '%s%s%s' % (look(r), '+' if m == 'add' else '-', p[1])
            else:
                t = '?'
            reg[r] = t if '?' not in t and len(t) < 120 else '?'
    return out


def pointer_of(o, reg):
    b = re.search(r'\[(.*)\]', o)
    if not b:
        return ''
    if '@' in reg and 'G' in b.group(1):
        return reg['@']                           # a global: which one
    t = [reg.get(r, '?') for r in re.findall(r'e[a-ds][xi]|ebp', b.group(1))]
    return '?' if '?' in t else ' '.join(t)


def x87(ins, sig, regs=None):
    """[(op, first loaded, other, instruction number)] of all float operations, by running the x87 stack."""
    st, out = [], []

    def top(k):
        while len(st) <= k:
            st.append(val('t', '?'))
        return st[k]

    def load(o, j, pre=''):
        s = sig(o)
        return val(pre + s, pointer_of(o, regs[j]) if regs and s[0] in '*g' else '')
    for j, l in enumerate(ins):
        m, _, o = l.partition(' ')
        mem = '[' in o or 'PTR' in o
        n = re.match(r'ST\((\d)\)', o)
        n = int(n.group(1)) if n else None
        if m == 'fld':
            st.insert(0, load(o, j) if mem else top(n))
        elif m == 'fild':
            st.insert(0, load(o, j, 'i'))
        elif m in ('fld1', 'fldz'):
            st.insert(0, val('K'))
        elif m in ('fst', 'fstp'):
            v = top(0)
            if not mem:
                top(n)
                st[n] = v
            if m == 'fstp':
                st.pop(0)
        elif m == 'fxch':
            n = 1 if n is None else n
            top(n)
            st[0], st[n] = st[n], st[0]
        elif re.match(r'f(add|sub|subr|mul|div|divr)p?$', m):
            b = m[1:-1] if m.endswith('p') else m[1:]
            op, rev, d = {'add': '+', 'sub': '-', 'subr': '-', 'mul': '*', 'div': '/', 'divr': '/'}[b], b.endswith('r'), 0
            if mem:
                x, y = top(0), load(o, j)
            elif m.endswith('p'):
                d = 1 if n is None else n
                top(d)
                x, y = st[d], st[0]
            else:
                g = [int(v) for v in re.findall(r'ST\((\d)\)', o)]
                d, s = g if len(g) == 2 else (0, g[0])
                top(max(d, s))
                x, y = st[d], st[s]
            out.append((op, x, y, j))
            a, b = (y, x) if rev else (x, y)
            st[d] = val('(%s%s%s)' % (a, op, b), '?' if '?' in (x.origin, y.origin) else '(%s%s%s)' % (a.origin, op, b.origin))
            if m.endswith('p'):
                st.pop(0)
        elif m.startswith(('fcom', 'fucom')):
            top(1)
            del st[:2 if m.endswith('pp') else 1 if m.endswith('p') else 0]
        elif m == 'fistp':
            top(0)
            st.pop(0)
        elif m == 'call':
            st = st[:7]
        elif m == 'ret':
            st = []
    return out


def ints(ins, sig, regs=None):
    """The same for add / imul / and / or / xor between registers and memory."""
    reg, out = {}, []

    def load(o, j):
        s = sig(o)
        return val(s, pointer_of(o, regs[j]) if regs and s[0] in '*g' else '')
    unknown = val('r', '?')
    for j, l in enumerate(ins):
        m, _, o = l.partition(' ')
        p = re.split(r',(?![^\[]*\])', o)
        if m in ('mov', 'movzx', 'movsx') and len(p) == 2:   # a byte or word load counts as a load of the whole register
            m, p = 'mov', [re.sub(r'^([a-d])[lhx]$', r'e\1x', re.sub(r'^([sd]i)$', r'e\1', q)) for q in p]
        r = re.match(r'e..$', p[0])
        if m == 'call':
            for k in ('eax', 'ecx', 'edx'):
                reg[k] = unknown
        elif not r or m in ('cmp', 'test', 'push'):
            continue
        elif m == 'xor' and p[0] == p[-1]:
            reg[p[0]] = val('K')
        elif m == 'mov' and len(p) == 2:
            reg[p[0]] = load(p[1], j) if '[' in p[1] else reg.get(p[1], unknown)
        elif m in ('add', 'imul', 'and', 'or', 'xor') and len(p) == 2:
            y = load(p[1], j) if '[' in p[1] else reg.get(p[1], unknown) if re.match('e..$', p[1]) else val('K')
            x = reg.get(p[0], unknown)
            if y != 'K':
                out.append((m, x, y, j))
            a, b = sorted((x, y))
            reg[p[0]] = val('(%s %s %s)' % (a, m, b), '?')
        else:
            reg[p[0]] = unknown
    return out


def machine_code(raw, base, relocs=()):
    """[(offset, text, global)] with addresses of the image and of relocations written as G; relocs = {offset: symbol}."""
    b = bytearray(raw)
    for o in relocs:
        if 0 <= o <= len(b) - 4:
            b[o:o + 4] = b'\0\0\x50\0'
    out = []
    for i in capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32).disasm(bytes(b), base):
        o = i.op_str.replace(' ', '')
        if i.mnemonic[0] == 'j' or i.mnemonic == 'call':
            o = re.sub(r'^0x[0-9a-f]+$|^\d+$', 'G', o)   # targets are not this tool's business
        o = re.sub(r'0x[0-9a-f]+', lambda m: 'G' if 0x401000 <= int(m.group(), 16) < 0x900000 else str(int(m.group(), 16)), o)
        o = re.sub(r'\[G\]', '[G+0]', o)
        o = re.sub(r'st\((\d)\)', r'ST(\1)', o)
        o = re.sub(r'\w+ptr\[', 'PTR [', o)
        at, g = i.address - base, re.search(r'0x([4-8][0-9a-f]{5})\b', i.op_str)
        name = next((relocs[k] for k in range(at, at + i.size) if k in relocs), '') if relocs else g.group(1) if g else ''
        out.append((at, (i.mnemonic + ' ' + o).strip(), name))
    while out and out[-1][1] == 'nop':
        out.pop()
    return out


def same_names(ours, retail):
    """Our instructions' globals under retail's addresses, learnt from the instructions both sides share."""
    votes = collections.defaultdict(collections.Counter)
    for g in difflib.SequenceMatcher(None, [x[1] for x in ours], [x[1] for x in retail], False).get_matching_blocks():
        for i in range(g.size):
            x, y = ours[g.a + i][2], retail[g.b + i][2]
            if x and y:
                votes[x][y] += 1
    return [votes[x[2]].most_common(1)[0][0] if votes.get(x[2]) else x[2] for x in ours]


def compare(ours, retail):
    """([(ours, retail, how)] turned round, [(ours, retail)] undecided, pairs in common)"""
    plain = lambda s: ''.join(sorted(re.split(r'([+*/()-])', s))) if '(' in s else str(s)
    keys = [[(r[0],) + tuple(sorted((plain(r[1]), plain(r[2])))) for r in q] for q in (ours, retail)]
    turned, unsure, n = [], [], 0
    for g in difflib.SequenceMatcher(None, keys[0], keys[1], False).get_matching_blocks():
        for i in range(g.size):
            r, s = ours[g.a + i], retail[g.b + i]
            n += 1
            if plain(r[1]) != plain(r[2]):
                if plain(r[1]) != plain(s[1]):
                    turned.append((r, s, ''))
                continue
            if r[1] in ('t', 'K', 'r'):           # two values nothing is known about
                continue
            a, b = (r[1].origin, r[2].origin), (s[1].origin, s[2].origin)
            if sum('?' in x for x in a) < 2 and sum('?' in x for x in b) < 2 and a[0] != a[1]:
                if a == b:                        # one known pointer is enough to see which side it is on
                    continue
                if a == b[::-1]:
                    turned.append((r, s, 'same offset'))
                    continue
            unsure.append((r, s))
    return turned, unsure, n


# ------------------------------------------------------------------------------------------ operands of the listing -> nodes of the tree
def leaf(n):
    n = strip(n)
    return '%s+%d' % (n.name, n.off) if n.kind == 'sym' else '*+%d' % n.off if n.kind == 'mem' else 'K' if n.kind == 'const' else 'op'


def stack_place(x):
    m = re.match(r'(.+)@([+-]?\d+)\+(-?\d+)$', x)
    return (m.group(1), int(m.group(2)) + int(m.group(3))) if m else (None, 0)


def fits(n, x):
    """Node n against operand x of the listing: True, False, or None = cannot tell."""
    m = strip(n)
    if m.kind == 'op':
        return '(' in x or None
    if m.kind == 'const':
        return x == 'K' or None
    if '(' in x or x in ('t', 'r'):
        return None
    if m.kind == 'mem':
        return x == '*+%d' % m.off
    if m.name in ('t', '?'):
        return None
    name, _ = stack_place(x)
    return name == m.name if name else x == '%s+%d' % (m.name, m.off)


def tree_pairs(trees):
    out = []
    for t in trees:
        for n in walk(t):
            if n.kind == 'op' and n.op in (0x16d, 0x16f) and len(n.kids) > 1:
                out.append((OPS[n.op], n.kids[0], n.kids[1]))
    return out


def locate(pairs, ops):
    """{instruction: [(first, second)]}: the pairs of the trees that can stand behind each float operation."""
    raw, vote = {}, collections.Counter()
    for op, x, y, j in ops:
        for o, a, b in pairs:
            if o != op:
                continue
            for u, v in ((x, y), (y, x)):
                p, q = fits(a, u), fits(b, v)
                if p is False or q is False or not (p or q):
                    continue
                places = []
                for n, z in ((a, u), (b, v)):     # where the struct would start on the stack if this member is meant
                    name, at = stack_place(z)
                    if name and strip(n).kind == 'sym':
                        places.append((name, at - strip(n).off))
                raw.setdefault(j, []).append((bool(p) + bool(q), a, b, places))
                vote.update(set(places))
                break
    best = {}
    for (name, at), c in vote.items():
        if c > vote.get((name, best.get(name)), 0):
            best[name] = at
    out = {}
    for j, c in raw.items():
        good = [x for x in c if all(best[n] == at for n, at in x[3])] or c
        top = max(x[0] for x in good)
        seen = {}
        for x in good:
            if x[0] == top:
                seen.setdefault((repr(x[1]), repr(x[2])), (x[1], x[2]))
        out[j] = list(seen.values())
    return out


# ------------------------------------------------------------------------------------------ one row
def ledger(pc):
    con = sqlite3.connect('file:%s?mode=ro' % DB.replace('\\', '/'), uri=True)
    try:
        r = con.execute('select key, src, size, backend, flags from fn where pc=?', (pc,)).fetchone()
        lab = r and con.execute("select json from fn_field where key=? and field='obj_label'", (r[0],)).fetchone()
    finally:
        con.close()
    if not r:
        raise OrderError('0x%08x is not in the ledger' % pc)
    import verify_tu as V
    return r[1], r[2], V.clean_backend(r[3]) or 'sp5', V.clean_flags(r[4]) or M.DEFAULT_FLAGS, json.loads(lab[0]) if lab and lab[0] else None


def choose(funcs, func, label, retail, size):
    if func:
        hit = [f for f in funcs if func in f]
        if len(hit) != 1:
            raise OrderError('%s compiled functions match %s%s' % (len(hit) or 'no', func, ''.join('\n  ' + h for h in (hit or sorted(funcs))[:60])))
        return hit[0]
    if label in funcs:
        return label
    text = [x[1] for x in retail]
    near = [(difflib.SequenceMatcher(None, text, [x[1] for x in machine_code(b, 0, r)], False).ratio(), f)
            for f, (b, r) in funcs.items() if .5 * size <= len(b) <= 1.7 * size + 16]
    if not near or max(near)[0] < .4:
        raise OrderError('no function of the file looks like this row: pass --func (part of the mangled name)')
    return max(near)[1]


def examine(a):
    pc = int(a.pc, 16)
    src, size, backend, flags, label = ledger(pc)
    src = a.src or src
    if not src or not size:
        raise OrderError('0x%08x has no %s in the ledger yet%s' % (pc, 'size' if src else 'source file', '' if src else ': pass --src too'))
    if not os.path.isabs(src) and not os.path.exists(src):
        src = os.path.join(ROOT, src)
    if not os.path.exists(src):
        raise OrderError('%s does not exist' % src)
    raw = M.retail_read(pc, size)
    if raw is None:
        raise OrderError('the retail image cannot be read at 0x%08x' % pc)
    retail, chosen = machine_code(raw, pc), []

    def wanted(b):                                # choose the function first, so that only its trees are read
        chosen.append(choose(b.functions(), a.func, label, retail, size))
        b.only = {chosen[0]}
        return True
    b = Build(src, flags, wanted)
    name = chosen[0]
    code, relocs = b.functions()[name]
    ours = machine_code(code[:max(size, len(code))], 0, relocs)
    ins, params = b.listing.get(name, ([], set()))
    trees = b.trees.get(name, [])
    if backend != 'sp5':
        print('NOTE the row is recorded with backend %s; this is SP5' % backend)
    same = sum(g.size for g in difflib.SequenceMatcher(None, [x[1] for x in retail], [x[1] for x in ours], False).get_matching_blocks())
    print('%08x %s  equal instructions %d of %d (ours %d)' % (pc, name, same, len(retail), len(ours)))
    frame = [next((x[1] for x in q[:40] if x[1].startswith('sub esp,')), 'none') for q in (ours, retail)]
    if frame[0] != frame[1]:
        print('NOTE the stack frames differ (%s, retail %s): operands on the stack cannot be paired reliably yet' % tuple(frame))
    if not trees:
        print('NOTE the compiler sorted nothing in this function: it has no sum or product with two operands')
    lops = {r[3]: r for r in x87(ins, listing_sig(params))}
    found = locate(tree_pairs(round_of(trees, 'last')), lops.values())
    ot, rt = [x[1] for x in ours], [x[1] for x in retail]
    og, rg = origins(ot, same_names(ours, retail)), origins(rt, [x[2] for x in retail])
    aligned = len(ins) == len([x for x in ours if x[0] < len(code)]) or [x.split()[0] for x in ins[:len(ours)]] == [x.split()[0] for x in ot[:len(ins)]]
    for kind, f in (('float', x87), ('integer', ints)):
        turned, unsure, n = compare(f(ot, code_sig, og), f(rt, code_sig, rg))
        print('  %-7s operations in common %d, turned round %d, cannot tell %d' % (kind, n, len(turned), len(unsure)))
        for r, s, how in turned:
            j = r[3]
            l = lops.get(j) if kind == 'float' and aligned else None
            say = lambda v, w: '%s' % (l[w] if l else v) + (' through ' + v.origin if how else '')
            print('  TURNED ours +%03x, retail %08x, %s%s: ours loads %s first, retail %s' % (
                ours[j][0], pc + retail[s[3]][0], r[0], ' (%s)' % how if how else '', say(r[1], 1), say(r[2], 2)))
            cand = found.get(j, []) if l else []
            for x, y in cand[:4]:
                print('      1st %s\n      2nd %s\n      %s' % (describe(x), describe(y), needs(x, y)))
            if not cand:
                print('      not found in the trees (%s)' % ('integer operations are not located' if kind == 'integer' else 'a value already on the stack'))
            elif len(cand) > 1:
                print('      %d pairs of the trees fit this place%s' % (len(cand), ', 4 shown' if len(cand) > 4 else ''))
        for r, s in unsure[:12]:
            print('  CANNOT TELL ours +%03x, retail %08x, %s: both operands are %s; ours %s | %s, retail %s | %s' % (
                (ours[r[3]][0], pc + retail[s[3]][0], r[0], r[1]) + tuple(v.origin[:60] for v in (r[1], r[2], s[1], s[2]))))
        if len(unsure) > 12:
            print('  ... and %d more' % (len(unsure) - 12))
    if a.ids:
        ids = collections.defaultdict(set)
        for _, t in trees:
            for n in walk(t):
                for m in (n, n.dst):
                    if m is not None and m.kind == 'sym' and m.name != 't':
                        ids[m.id].add(m.name + ('+%d' % m.off if m.off else ''))
        print('IDS (in the order the compiler met them)\n  ' + '  '.join('%x:%s' % (i, '/'.join(sorted(ids[i]))) for i in sorted(ids)))
    if a.il:
        print('%s ROUND' % a.il.upper())
        for t in round_of(trees, a.il):
            print('  %r = %r' % (t.dst if t.dst is not None else '', t))
    if a.keys:
        print('KEYS (last round; loaded first = left)')
        for t in round_of(trees, 'last'):
            for n in walk(t):
                if n.kind == 'op' and n.op in OPS and len(n.kids) > 1:
                    print('  %s %s' % (OPS[n.op], '   '.join('%r %d.%d.%04x' % ((k,) + parts(k)) for k in n.kids)))
    return 0


# ------------------------------------------------------------------------------------------ the rule against matched rows
def check_file(job):
    """Counters and misses for the byte-equal rows of one file."""
    src, rows = job
    n, miss = collections.Counter(), []
    try:
        for flags in sorted({r[2] for r in rows}):
            b = Build(os.path.join(ROOT, src), flags)
            fs = b.functions()
            for pc, size, fl, label in rows:
                if fl != flags or label not in fs:
                    n['rows without a usable label'] += fl == flags
                    continue
                raw, rel = fs[label]
                og, mask = M.retail_read(pc, size), {x for r in rel for x in range(r, r + 4)}
                if len(raw) < size or any(raw[i] != og[i] for i in range(size) if i not in mask):
                    n['rows not equal with SP5'] += 1
                    continue
                n['rows'] += 1
                trees = b.trees.get(label, [])
                for t in round_of(trees, 'last'):
                    for m in (k for x in walk(t) if x.op in OPS for k in x.kids):
                        w = formula(m)
                        if w is not None and parts(m)[1]:
                            n['keys of operands'] += 1
                            n['keys of operands as the rule says'] += w == parts(m)[2]
                ins, params = b.listing.get(label, ([], set()))
                ops = [r for r in x87(ins, listing_sig(params)) if r[0] in '+*']
                done = set()
                for op, a, c in tree_pairs(round_of(trees, 'last')):
                    p, q = strip(a), strip(c)
                    if (op, repr(p), repr(q)) in done:
                        continue
                    done.add((op, repr(p), repr(q)))
                    if p.kind == 'mem' and q.kind == 'sym' and q.name != 't':
                        a, c = c, a               # the exchange
                    yes = no = 0
                    for o, x, y, _ in ops:
                        if o != op:
                            continue
                        yes += bool(fits(a, x) and fits(c, y))
                        no += bool(fits(a, y) and fits(c, x))
                    k = 'both' if yes and no else 'hit' if yes else 'miss' if no else 'not located'
                    n['pairs ' + k] += 1
                    if 'const' not in (p.kind, q.kind):
                        n['pairs without constant ' + k] += 1
                    if k == 'miss':
                        miss.append('%08x %s %r | %r' % (pc, op, a, c))
        return src, n, miss, None
    except (OrderError, SystemExit) as x:
        return src, n, miss, str(x)


def check_all(jobs):
    import verify_tu as V
    con = sqlite3.connect('file:%s?mode=ro' % DB.replace('\\', '/'), uri=True)
    todo = collections.defaultdict(list)
    for pc, size, src, be, fl, lab in con.execute(
            "select pc, size, src, backend, flags, (select json from fn_field where key=f.key and field='obj_label') from fn f "
            "where state='DONE' and src like 'src/%'"):
        if (V.clean_backend(be) or 'sp5') == 'sp5' and size and lab:
            todo[src].append((pc, size, V.clean_flags(fl) or M.DEFAULT_FLAGS, json.loads(lab)))
    con.close()
    M.toolchain_bin('sp5')
    total, failed = collections.Counter(), 0
    with cf.ProcessPoolExecutor(jobs) as ex:
        for src, n, miss, why in ex.map(check_file, sorted(todo.items(), key=lambda x: -len(x[1]))):
            total.update(n)
            for m in miss:
                print('MISS ' + m)
            if why:
                failed += 1
                print('NOT RUN %s: %s' % (src, why.splitlines()[0]))
    for k in sorted(total):
        print('  %-40s %d' % (k, total[k]))
    hit, bad = total['pairs hit'], total['pairs miss']
    print('CHECK-ALL (sp5): %d file(s), %d not run; %d rows; %d of %d located pairs in the order of the rule (%.1f %%)' % (
        len(todo), failed, total['rows'], hit, hit + bad, 100.0 * hit / max(1, hit + bad)))
    return 2 if not hit else int(bool(failed))


PROBE = '''struct V { float x, y, z; };
float g;
float Later(float *p, float *q) { return p[1] * q[1]; }
float Swapped(float *q, float *p) { return p[1] * q[1]; }
float Text(float *p, float *q) { return q[1] * p[1]; }
float Offset(V *v) { return v->y + v->z; }
float First(V *v) { return v->x + v->z; }
float Const(V *v) { return 2.0f * v->y; }
'''


def selftest():
    fails = []

    def check(what, ok):
        print('%s %s' % ('ok  ' if ok else 'FAIL', what))
        if not ok:
            fails.append(what)
    os.makedirs(M.BUILD_DIR, exist_ok=True)
    d = tempfile.mkdtemp(prefix='order_plan_self_', dir=M.BUILD_DIR)
    try:
        make, made = tempfile.mkdtemp, []
        tempfile.mkdtemp = lambda **k: made.append(make(**k)) or made[-1]
        p = os.path.join(d, 'probe.cpp')
        open(p, 'w').write(PROBE)
        b = Build(p, M.DEFAULT_FLAGS)
        first = {}
        for name, trees in b.trees.items():
            q = tree_pairs(round_of(trees, 'last'))
            ops = x87(b.listing[name][0], listing_sig(b.listing[name][1]), origins(b.listing[name][0]))
            first[re.match(r'\?(\w+)@', name).group(1)] = (q, ops)
        base = lambda n: strip(first[n][0][0][1]).base.name
        check('the pointer with the higher number is first: p in f(p, q), q in f(q, p)', base('Later') == '_p' and base('Swapped') == '_q')
        check('writing the product the other way round changes nothing', base('Text') == '_p')
        check('through one pointer the larger offset is first', strip(first['Offset'][0][0][1]).off == 8 and first['Offset'][1][0][1] == '*+8')
        check('a constant is last', strip(first['Const'][0][0][2]).kind == 'const')
        keys = [(formula(n), n.key & 0xffff) for t in b.trees.values() for _, r in t for n in walk(r) if n.kind == 'mem' and formula(n) is not None]
        check('%d keys follow the formula' % len(keys), keys and all(x == y for x, y in keys))
        head = ['mov eax,PTR [esp+4]', 'mov ecx,PTR [esp+8]']
        run = lambda *t: x87(head + list(t), code_sig, origins(head + list(t)))
        one, two = run('fld PTR [eax+4]', 'fmul PTR [ecx+4]'), run('fld PTR [ecx+4]', 'fmul PTR [eax+4]')
        t, u, _ = compare(one, two)
        check('two operands with the same offset are told apart by their pointers', len(t) == 1 and t[0][2] == 'same offset' and not u)
        t, u, _ = compare(one, one)
        check('equal code gives no finding', not t and not u)
        t, u, _ = compare(one, run('fld PTR [edx+4]', 'fmul PTR [eax+4]'))
        check('an unknown pointer gives `cannot tell`, not silence', not t and len(u) == 1)
        open(p, 'w').write('int f( { }\n')
        try:
            Build(p, M.DEFAULT_FLAGS)
            check('a file that does not compile is refused', False)
        except OrderError as x:
            check('a file that does not compile is refused', 'does not compile' in str(x))
        left = [x for x in made if os.path.exists(x)]
        check('no temporary folder is left (%d made)' % len(made), made and not left)
    finally:
        tempfile.mkdtemp = make
        shutil.rmtree(d, ignore_errors=True)
    print('SELFTEST ' + ('FAIL' if fails else 'PASS'))
    return int(bool(fails))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--pc', help='ledger row: source, flags and function come from it')
    ap.add_argument('--src')
    ap.add_argument('--func', help='part of the mangled name')
    ap.add_argument('--ids', action='store_true')
    ap.add_argument('--il', choices=('first', 'last'))
    ap.add_argument('--keys', action='store_true')
    ap.add_argument('--check-all', action='store_true')
    ap.add_argument('--jobs', type=int, default=2)
    ap.add_argument('--selftest', action='store_true')
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    if a.check_all:
        return check_all(a.jobs)
    if not a.pc:
        ap.error('--pc, --check-all or --selftest')
    return examine(a)


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (OrderError, OSError) as e:
        print('order_plan: %s' % e, file=sys.stderr)
        sys.exit(2)
