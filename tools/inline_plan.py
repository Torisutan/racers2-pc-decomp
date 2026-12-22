"""inline_plan.py - which calls VC6 expands inline in a function, and the budget that decided each one.

Compiles the TU with the row's backend + flags, keeps the front end's IL (CL /Bk) and replays C2's inliner on it. Use it
when the OG CALLS a helper our build expands, or the reverse: it says how much budget the source must spend differently.

  python tools/inline_plan.py --pc 0x0043cf40                  source, backend, flags and function from the ledger
  python tools/inline_plan.py --pc 0x0043cf40 --src src/x/X.cpp   the same for a row with no recorded source yet
  python tools/inline_plan.py --src src/x/X.cpp [--func S]     S = part of the mangled name; without it: every function
  python tools/inline_plan.py --src src/x/X.cpp --check        prediction against the compiler's own listing, only
  python tools/inline_plan.py --check-all [--jobs 6]           the same over all of src/ (accuracy figure)
  python tools/inline_plan.py --selftest

The rule (C2.DLL; the constants are the same in RTM, SP5 and SP6):
  budget = 2 x the function's own size, at least 1000, at most 35000; sizes are IL records, not bytes.
  A callee of size <= 40 is FREE. A larger one is expanded if it fits what is left, and is then paid for.
  Inside an expanded callee, its own calls share (left / call sites remaining, this one included), not the whole budget.
Reading a line: `size 54 left 123 -> INLINE (slack 69)` turns into a CALL once more than 69 extra is spent before it;
`size 54 left 24 -> CALL (short 30)` is expanded once 30 more is left. A number is a target, never evidence: rule 0 still
asks for dev-source evidence for whatever spends it.
Limits: it plans explicit calls; destructor calls the compiler adds on scope exit are not planned. Over all of src/ (sp5, 2026-12-22) 4121 of 4177 caller/callee
pairs agreed; most of the rest are calls VC6 keeps although the budget allows them, for reasons not modelled. So read the DIFF
lines first: a function named there is not explained by its budget alone. Backends rtm, sp5, base.
Exit: 0 = ok (--check: every pair agrees), 1 = --check found differences, 2 = did not run.

Derived from SMSG-decomp/MSVC6-tooling (crate msvc6-il, commit 6235a8308d09b2152f0e26af8d652df59eca4384), ported from Rust
to Python and reduced to the inline plan, 2026-12-22. This file is therefore licensed under the GNU Lesser General Public
License, version 3 (tools/licenses/LGPL-3.0.txt and GPL-3.0.txt), unlike the rest of the repository. No warranty."""
import argparse, collections, concurrent.futures as cf, glob, os, re, shutil, struct, sys, tempfile
import match_function_2 as M

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BACKENDS = ('sp5', 'base', 'rtm')
FREE, CAP, FLOOR, MAX_DEPTH, MAX_STEPS = 40, 35000, 1000, 64, 1 << 22
F_PCH, F_COMPILE, F_CANDIDATE, F_DTOR, F_TRY = 0x1, 0x20, 0x40, 0x100, 0x200      # function flags in the IL


class ILError(Exception):
    pass


# ---------------------------------------------------------------------------------------------- IL streams
class Cursor:
    def __init__(self, data, pos=0, compact=False):
        self.d, self.p, self.compact = data, pos, compact

    def end(self):
        return self.p >= len(self.d)

    def take(self, n):
        n = max(n, 0)
        if self.p + n > len(self.d):
            raise ILError('%#x: %d byte(s) run past the end' % (self.p, n))
        self.p += n
        return self.d[self.p - n:self.p]

    def byte(self):
        return self.take(1)[0]

    def u16(self):
        return struct.unpack('<H', self.take(2))[0]

    def u32(self):
        return struct.unpack('<I', self.take(4))[0]

    def _packed(self, fmt, size):                 # one signed byte, or 0x80 and the full value
        b = struct.unpack('b', self.take(1))[0]
        return b if b != -128 else struct.unpack(fmt, self.take(size))[0]

    def short(self):
        return self._packed('<h', 2)

    def long(self):
        return self._packed('<i', 4)

    def quad(self):
        return self._packed('<q', 8)

    def id(self):
        if self.compact:
            b = self.byte()
            if not b & 0x80:
                return b + 0x3fff80
            v = (b & 0x3f) | self.byte() << 6
            return v | self.byte() << 14 if b & 0x40 else v
        lo = self.u16()
        return (lo & 0x7fff) | self.u16() << 15 if lo & 0x8000 else lo

    def type(self):
        b = self.byte()
        return (b << 8 | self.byte()) & 0x7fff if b & 0x80 else b

    def str(self):
        n = self.d.find(b'\0', self.p, self.p + 0x81e)
        if n < 0:
            raise ILError('%#x: unterminated string' % self.p)
        s = self.take(n - self.p)
        self.p += 1
        return s.decode('latin-1')

    def comment(self):
        if self.byte() == 7:
            self.take(struct.unpack('b', self.take(1))[0])
        else:
            self.str()


Sym = collections.namedtuple('Sym', 'cls id name refs ex size fflags last')
LABEL = 3


def read_sym(c, wide):
    at, cls = c.p, c.byte()
    sid, name, refs, ex, size, ff, last = None, '', None, None, 0, 0, False

    def cvtype():
        c.long() if wide else c.short()
    if cls in (1, 2):                             # variable
        c.byte(); sid = c.id(); c.byte(); name = c.str(); c.type(); c.take(3); c.long()
        if c.id() & 0x200:
            c.id()
        cvtype()
        if cls == 2:
            c.long()
    elif cls == LABEL:
        c.byte(); sid = c.id(); c.byte(); name = c.str(); refs = c.short(); c.byte()
    elif cls in (4, 0x0e, 0x10):                  # function: declared, defined, redirected
        sid = c.id(); c.byte(); name = c.str(); c.type(); c.byte(); c.long()
        fl = c.id()
        if fl & 0x200:
            c.id()
        cvtype()
        both = fl & 0xc == 0xc
        if both:
            c.byte(); c.long()
        if cls == 0x0e:
            if both:
                c.long()
            if not c.compact:
                ex = c.long() & 0xffffffff; c.long()
            size = c.short(); ff = c.id(); c.short()
            if c.compact:
                ex = c.long() & 0xffffffff; c.short()
        elif cls == 0x10:
            c.id()
    elif cls == 5:
        c.id(); sid = c.id(); c.long(); c.byte(); cvtype()
    elif cls == 6:
        last = True
    elif cls == 7:
        c.byte(); sid = c.id(); name = c.str(); c.type(); c.byte(); c.long(); c.byte(); c.long(); cvtype(); c.id(); c.long()
    elif cls == 8:
        c.byte(); sid = c.id(); name = c.str(); cvtype(); c.type(); c.byte(); c.long(); c.take(c.short())
    elif cls == 9:
        sid = c.id(); name = c.str(); c.byte(); c.str()
    elif cls == 0x0a:
        c.long(); c.str()
        for _ in range(c.long()):
            c.comment()
        last = True
    elif cls == 0x0b:
        c.byte(); sid = c.id(); name = c.str(); c.byte(); cvtype()
    elif cls == 0x0d:
        c.byte()
    elif cls == 0x12:
        sid = c.id(); name = c.str()
    elif cls in (0x16, 0x17):
        name = c.str()
    elif cls == 0x19:
        c.long()
    else:
        raise ILError('%#x: unknown symbol class %#x' % (at, cls))
    return Sym(cls, sid, name, refs, ex, size, ff, last)


# stamp -> (compact ids, wide sizes); None = the header carries flags
STAMPS = {0x0130937d: (0, 0), 0x01302051: (0, 0), 0x01309260: (0, 1), 0x0130937e: (0, 1), 0x013045cb: (1, 0),
          0x0130937f: (1, 0), 0x01309261: (1, 1), 0x01309380: (1, 1), 0x0130ba96: None, 0x013109f2: None}


# ---------------------------------------------------------------------------------------------- C2's operand grammar
class Grammar:
    """The operand tables C2 decodes a body with, found by their structure in the user's own C2.DLL."""

    def __init__(self, path):
        d = open(path, 'rb').read()
        pe = struct.unpack_from('<I', d, 0x3c)[0]
        n, opt = struct.unpack_from('<H', d, pe + 6)[0], struct.unpack_from('<H', d, pe + 20)[0]
        base = struct.unpack_from('<I', d, pe + 52)[0]
        self.segs = []
        for i in range(n):
            s = pe + 24 + opt + 40 * i
            va, rs, rp = struct.unpack_from('<3I', d, s + 12)
            if rs and not struct.unpack_from('<I', d, s + 36)[0] & 0x20:
                self.segs.append((base + va, d[rp:rp + rs]))
        self.pragma, at = self._pragmas(path)
        ptrs = [self._u32(at + 8 * i) for i in range(len(self.pragma))]
        ptrs = [p for p in ptrs if p and at - 0x100 <= p < at]
        if not ptrs:
            raise ILError('%s: no IL sub-op code strings' % path)
        self.fmt, at = self._fmt(min(ptrs), path)
        self.attr = self._attr(at, path)

    def _at(self, va, n):
        for start, b in self.segs:
            if start <= va and va - start + n <= len(b):
                return b[va - start:va - start + n]
        return None

    def _u32(self, va):
        b = self._at(va, 4)
        return struct.unpack('<I', b)[0] if b else None

    def _pragma(self, va):
        """(ok, codes): codes None = the sub-op has no operands."""
        b = self._at(va, 8)
        if not b:
            return False, None
        ptr, flag = struct.unpack('<2I', b)
        if flag > 1:
            return False, None
        if not ptr:
            return True, None
        for start, seg in self.segs:
            if start <= ptr < start + len(seg):
                e = seg.find(b'\0', ptr - start, ptr - start + 16)
                s = seg[ptr - start:e] if e >= 0 else None
                return (True, s) if s is not None and all(x < 0x80 for x in s) else (False, None)
        return False, None

    def _pragmas(self, path):
        for start, b in self.segs:
            for d in range(0, len(b) - 7, 4):
                va = start + d
                if self._pragma(va + 8) == (True, b'l') and self._pragma(va + 16) == (True, b's'):
                    v = []
                    while len(v) < 256:
                        ok, codes = self._pragma(va + 8 * len(v))
                        if not ok:
                            break
                        v.append(codes)
                    return v, va
        raise ILError('%s: no IL grammar table (not a supported C2.DLL)' % path)

    def _fmt(self, end, path):
        want = {0x4f: (0x0c,), 0x33: (6,), 0x26: (2, 8), 0x29: (2, 8), 0x3e: (5, 9), 0x54: (0x0d, 0x11)}
        for start, b in self.segs:
            if start < end <= start + len(b):
                hi = end - start
                for i in range(hi - 1, max(0, hi - 0x400) - 1, -1):      # the last table that fits
                    f = i - 0x4f
                    if b[i] != 0x0c or f < max(0, hi - 0x400):
                        continue
                    e = f
                    while e < hi and b[e] <= 0x1f:
                        e += 1
                    t = b[f:e]
                    if len(t) > 0x54 and all(t[k] in v for k, v in want.items()):
                        return t, start + f
        raise ILError('%s: no IL operand format table' % path)

    def _attr(self, fmt_at, path):
        best, ops = None, len(self.fmt)
        for n in range(ops - 8, ops + 17):
            raw = self._at(fmt_at - 2 * n, 2 * n)
            if not raw:
                continue
            a = struct.unpack('<%dH' % n, raw)
            if all(a[o] & 0x1000 for o in (0x38, 0x39, 0x3a, 0x41, 0x4b)) and \
                    not any(a[o] & 0x1000 for o in (0x02, 0x26, 0x30, 0x33)):
                if best is None or abs(n - ops - 2) < abs(len(best) - ops - 2):
                    best = a
        if not best:
            raise ILError('%s: no IL op attribute table' % path)
        return best

    def ends_statement(self, op):
        return op == 0x4b or bool(op < len(self.attr) and self.attr[op] & 0x1000)


# ---------------------------------------------------------------------------------------------- function bodies
def _type(c):
    t = c.type()
    size = (t >> 4) & 0x1f
    if t & 0xf == 6 and size == 0:
        size = c.long()
    return t & 0xf, size


def _const(c):
    kind, size = _type(c)
    if kind in (5, 10):
        if size != 10:
            raise ILError('%#x: floating constant of size %d' % (c.p, size))
        c.take(12)
    elif size == 8 and kind in (1, 2, 6):
        c.quad()
    else:
        c.long()


def read_rec(c, g, dlp):
    """(op, first id, [longs]) of one record."""
    at, op = c.p, c.byte()
    if op >= len(g.fmt):
        raise ILError('%#x: op %#x is beyond the format table' % (at, op))
    f, ids, longs = g.fmt[op], [], []
    if f in (0, 0x10):
        pass
    elif f == 1:
        _type(c)
        if dlp and op == 0x27:
            c.long()
    elif f in (2, 8):
        ids.append(c.id())
        if f == 2 and dlp and op == 0x28:
            c.long()
    elif f == 3:
        ids.append(c.id()); _type(c); c.take(2)
    elif f == 4:
        ids.append(c.id()); c.byte()
    elif f in (5, 9):
        _type(c); c.byte()
    elif f == 6:
        _const(c)
    elif f in (7, 0x12):
        _type(c); ids.append(c.id())
    elif f == 0x0a:
        c.byte()
    elif f == 0x0c:
        _pragma_args(c, g, at)
    elif f in (0x0d, 0x11):
        longs.append(c.long())
    elif f == 0x0e:
        _type(c); ids += [c.id(), c.id()]
    elif f == 0x0f:
        c.short()
    elif f == 0x13:
        _type(c); longs.append(c.long())
    elif f == 0x14:
        longs += [c.long(), c.long()]
    elif f == 0x15:
        ids += [c.id(), c.id()]; c.short()
    else:
        raise ILError('%#x: op %#x has unreadable format %#x' % (at, op, f))
    return op, ids[0] if ids else None, longs


def _pragma_args(c, g, at):
    sub = c.short() & 0xff
    if sub >= len(g.pragma):
        raise ILError('%#x: sub-op %#x is outside the table' % (at, sub))
    for code in g.pragma[sub] or b'':
        if code in (0x02, 0x0e, 0x15):
            c.short()
        elif code == 0x0b:
            c.comment()
        elif code == 0x0c:
            c.take(c.short())
        elif code == 0x14:
            c.long()
        elif code in (0x16, 0x18, 0x73):
            c.id()
        elif code == 0x17:
            while c.short() != -1:
                c.byte()
        elif code == 0x6c:
            c.long() if c.compact else c.short()
        else:
            raise ILError('%#x: sub-op %#x has unknown code %#x' % (at, sub, code))


SYM, LABEL_OP, PARAM, CONST, BITFIELD, GOTO, SWITCH, CALL, ICALL, ENTRY = 0x26, 0x29, 0x2d, 0x33, 0x37, 0x3a, 0x3b, 0x3e, 0x40, 0x46
ENDLIST, ENDSCOPE, EXHEAD, EH_LIVE, EH_UNWIND, EH_LEAVE, CTEMP = 0x4c, 0x54, 0x5b, 0x5c, 0x5d, 0x5e, 0x9b
# operands popped / pushed per op; an op listed nowhere leaves the stack alone
ARITY = {}
for _pq, _ops in {
        (2, 1): [*range(0x02, 0x08), *range(0x09, 0x0e), *range(0x0f, 0x14), *range(0x15, 0x1a), 0x1b, 0x1c, *range(0x1f, 0x25),
                 0x27, 0x28, 0x32, 0x35, 0x36, 0x44, EH_LIVE, 0x68, 0x77, 0x8b],
        (1, 1): [0x08, 0x0e, 0x1a, 0x2c, 0x30, 0x34, 0x55, 0x59, 0x5a, 0x8d, 0xa0],
        (1, 0): [0x38, 0x39, 0x3c, 0x3d, 0x41, 0x4b], (3, 1): [0x42],
        (0, 1): [0x5d, 0x5e, 0x60, 0x61, 0x62, 0x8e, 0x8f, 0x90]}.items():
    for _o in _ops:
        ARITY[_o] = _pq
del ARITY[0x07]                                   # 0x07 is not an op


class Call:
    __slots__ = ('callee', 'this', 'slot', 'intrinsic', 'cleanup', 'exit', 'dead')

    def __init__(self, callee, slot=False, intrinsic=False):
        self.callee, self.slot, self.intrinsic = callee, slot, intrinsic
        self.cleanup = self.exit = self.dead = False

    def dying(self, dead):
        c = Call(self.callee, self.slot, self.intrinsic)
        c.exit, c.dead = True, dead
        return c


def body_calls(g, recs, label_refs):
    """The calls of a body in the order C2 meets them (a call after the calls in its arguments)."""
    frames = [[None, [], []]]                     # [pending call, calls of its head, items]; an item = (symbol, calls)
    out, live, cleanup, mode, dead = [], [], set(), 0, False

    def pop():
        return frames[-1][2].pop() if frames[-1][2] else (None, [])

    def push(sym=None, calls=()):
        frames[-1][2].append((sym, list(calls)))
    for op, sid, longs in recs:
        cleaned, done = [], None
        if op in (SYM, PARAM):
            push(sid)
        elif op in (CONST, CTEMP):
            push()
        elif op in (0x99, 0x9a):                  # the next call takes an object (0x9a: through a slot)
            mode = op - 0x98
        elif op in (CALL, ICALL):
            this = pop() if mode else (None, [])
            callee = pop()
            call = Call(callee[0], mode == 2, op == ICALL)
            mode = 0
            frames.append([call, callee[1] + this[1] + [call], []])
        elif op == ENTRY:
            if mode:
                pop()
            mode = 0
            pop()
            frames.append([None, [], []])
        elif op == SWITCH:
            pop()
            frames.append([None, [], []])
        elif op == BITFIELD:
            w, o, a = pop(), pop(), pop()
            push(None, a[1] + o[1] + w[1])
        elif op == ENDLIST:
            if len(frames) > 1:
                done, calls, items = frames.pop()
                if done:
                    push(None, calls + [x for i in items for x in i[1]])
        else:
            p, q = ARITY.get(op, (0, 0))
            args = [pop() for _ in range(p)]
            if op == EH_LIVE:
                cleaned = args[0][1]
                args = args[1:]
            if q:
                push(None, [x for a in reversed(args) for x in a[1]])
        if len(frames) == 1 and op != ENDLIST and g.ends_statement(op) and not (op == ENDSCOPE and longs[:1] == [0]):
            frames[0][2].clear()
        if done:
            done.dead = dead
            out.append(done)
        if op == GOTO:
            dead = True
        elif op == LABEL_OP and sid is not None and label_refs.get(sid, 1) > 0:
            dead = False
        if op == EH_LIVE:
            cleanup.update(map(id, cleaned))
            live.append(((longs[0] if longs else 0) & 7, [x for x in out if any(x is y for y in cleaned)]))
        elif op in (EH_UNWIND, EH_LEAVE):
            count, flags = (longs + [0, 0])[:2]
            pops, start = flags & 0x20, max(0, len(live) - max(count, 0))
            if flags & 7 != 2 and (op == EH_LEAVE or pops):
                out += [x.dying(dead) for kind, xs in reversed(live[start:]) if kind != 2 for x in xs]
            if op == EH_UNWIND or pops:
                del live[start:]
    for x in out:
        x.cleanup = not x.exit and id(x) in cleanup
    return out


class Unit:
    """One TU's IL set (<base>gl, <base>sy, <base>ex)."""

    def __init__(self, base, grammar):
        gl, sy, self.ex = (open(base + e, 'rb').read() for e in ('gl', 'sy', 'ex'))
        self.g = grammar
        c = Cursor(gl)
        if c.byte() != 0x11 or c.u16() not in (0x0386, 0x2386):
            raise ILError('%sgl: not a VC6 IL stream' % base)
        stamp = c.u32()
        if stamp not in STAMPS:
            raise ILError('%sgl: unknown IL version %#x' % (base, stamp))
        c.u32(); c.byte()
        self.dlp = False
        if STAMPS[stamp] is None:
            f = c.u32()
            c.short(); c.short(); c.short()
            c.compact, wide, self.dlp = bool(f & 1), bool(f & 2), bool(f & 8)
        else:
            c.compact, wide = map(bool, STAMPS[stamp])
        self.compact = c.compact
        syms = []
        while not c.end():
            syms.append(read_sym(c, wide))
            if syms[-1].last:
                break
        n = len(syms)
        c = Cursor(sy, 0, self.compact)
        while not c.end():
            syms.append(read_sym(c, wide))
        self.names = {s.id: s.name for s in syms if s.id is not None}
        self.defs = {s.id: s for s in syms if s.id is not None and s.ex is not None}
        self.label_refs = {s.id: s.refs for s in syms[n:] if s.cls == LABEL and s.id is not None}
        self.by_name = {s.name: s.id for s in self.defs.values()}
        self.bodies, self.errors, self.steps = {}, {}, 0

    def name(self, i):
        return self.names.get(i) or '#%x' % i

    def roots(self):
        return [s.id for s in sorted(self.defs.values(), key=lambda s: (s.ex, s.id)) if s.fflags & F_COMPILE]

    def calls_of(self, i):
        if i not in self.bodies:
            self.bodies[i] = None
            s = self.defs.get(i)
            if s:
                try:
                    self.bodies[i] = body_calls(self.g, self._body(s), self.label_refs)
                except ILError as e:
                    self.errors[s.name] = str(e)
        return self.bodies[i]

    def _body(self, s):
        if s.fflags & F_PCH:
            raise ILError('its body is in a precompiled header')
        if s.ex >= len(self.ex):
            raise ILError('body offset past the end of the stream')
        c, v = Cursor(self.ex, s.ex, self.compact), []
        while True:
            r = read_rec(c, self.g, self.dlp)
            v.append(r)
            if r[0] == ENDSCOPE and r[2][:1] == [0]:
                return v
            if r[0] == 0x4d or c.end():
                raise ILError('the body has no end')

    def candidate(self, i):
        return i in self.defs and bool(self.defs[i].fflags & F_CANDIDATE)

    def refusal(self, root, callee):
        r, c = self.defs[root].fflags, self.defs[callee].fflags
        if c & F_TRY:
            return 'try block in the callee'
        if c & F_DTOR and not r & (F_DTOR | F_TRY):
            return 'callee has objects to destroy, caller has none'
        return None

    def plan(self, root):
        s = self.defs[root]
        budget = min(max(s.size * 2, FLOOR), CAP)
        w = {'name': s.name, 'size': s.size, 'budget': budget}
        w['sites'], w['calls'], w['spent'] = self._walk(root, root, budget, [s.size], [root])
        return w

    def _walk(self, root, body, budget, running, stack):
        direct, cands = [], []
        for c in self.calls_of(body) or []:
            if c.callee is None or c.slot or c.intrinsic or c.dead or c.cleanup:
                continue
            if self.candidate(c.callee):
                cands.append((c.callee, self.refusal(root, c.callee)))
            else:
                direct.append(c.callee)
        n, left, sites = sum(1 for _, r in cands if not r), budget, []
        for i, refused in cands:
            self.steps += 1
            if self.steps > MAX_STEPS:
                self.errors['plan'] = 'stopped after %d call sites' % MAX_STEPS
                break
            size = self.defs[i].size
            x = {'id': i, 'name': self.name(i), 'size': size, 'left': left, 'sites': [], 'calls': [], 'inline': False}
            sites.append(x)
            if refused:
                x['why'] = refused
                direct.append(i)
                continue
            remain, n = n, n - 1
            if i in stack:
                x['why'] = 'recursive'
            elif len(stack) > MAX_DEPTH:
                x['why'] = 'nested too deep'
            elif running[0] > CAP:
                x['why'] = 'total size past %d' % CAP
            elif size > FREE and size > left:
                x['why'] = 'short %d' % (size - left)
            elif self.calls_of(i) is None:
                x['why'] = 'body not readable'
            else:
                x['inline'] = True
                x['why'] = 'free' if size <= FREE else 'slack %d' % (left - size)
                running[0] += size
                if size > FREE:
                    left -= size
                x['share'] = left // remain
                x['sites'], x['calls'], spent = self._walk(root, i, x['share'], running, stack + [i])
                left -= spent
            if not x['inline']:
                direct.append(i)
        return sites, direct, budget - left


def text(w):
    out = ['%s\n  size %d, budget %d, spent %d' % (w['name'], w['size'], w['budget'], w['spent'])]

    def lines(sites, depth):
        for k, x in enumerate(sites, 1):
            s = '  ' * depth + '%2d. %s  size %d left %d -> %s (%s)' % (
                k, x['name'], x['size'], x['left'], 'INLINE' if x['inline'] else 'CALL', x['why'])
            out.append(s + (', its calls share %d' % x['share'] if x['sites'] else ''))
            lines(x['sites'], depth + 2)
    lines(w['sites'], 1)
    return '\n'.join(out)


# ---------------------------------------------------------------------------------------------- the compiler's listing
def listing_calls(asm):
    """{function: Counter of call/jmp targets} from CL /FAs."""
    out, cur, funclet = {}, None, False
    for raw in asm.splitlines():
        w = raw.split(';')[0].split()
        if len(w) > 1 and not raw[:1].isspace():
            if w[1] == 'PROC':
                cur, funclet = out.setdefault(w[0], collections.Counter()), False
            elif w[1] == 'ENDP':
                cur, funclet = None, False
            elif w[1] == 'SEGMENT':
                funclet = w[0] == 'text$x'
            elif w[1] == 'ENDS':
                funclet = False
            continue
        if cur is not None and not funclet and len(w) > 1 and w[0] in ('call', 'jmp'):
            cur[w[3] if w[1:3] == ['DWORD', 'PTR'] and len(w) > 3 else w[1]] += 1
    return out


def is_thunk(name):
    return name.startswith('??_9') or bool(re.match(r'[GHOPWX]|\$[0-5]', name.partition('@@')[2]))


def check(u, asm):
    """(functions, pairs, agreeing, [(function, callee, planned, listed)])"""
    def listed(n):
        if n in u.by_name:
            return u.by_name[n]
        m = re.match(r'[_@](.*?)(?:@\d+)?$', n)   # C names carry their decoration in the listing only
        return u.by_name.get(m.group(1)) if m else None

    def called(calls, sites, out):
        out.update(calls)
        for x in sites:
            if x['inline']:
                seen.add(x['id'])
                called(x['calls'], x['sites'], out)
        return out
    funcs = pairs = agree = 0
    diffs = []
    for name, targets in sorted(listing_calls(asm).items()):
        root = listed(name)
        if root is None or is_thunk(name):
            continue
        funcs += 1
        w, seen, have = u.plan(root), set(), collections.Counter()
        plan = called(w['calls'], w['sites'], collections.Counter())
        for t, k in targets.items():
            if listed(t) is not None:
                have[listed(t)] += k
        for i in sorted(set(plan) | seen | set(have)):
            if i == root or not u.candidate(i):
                continue
            pairs += 1
            if plan[i] == have[i]:
                agree += 1
            else:
                diffs.append((name, u.name(i), plan[i], have[i]))
    return funcs, pairs, agree, diffs


# ---------------------------------------------------------------------------------------------- driver
def analyse(src, backend='sp5', flags=None):
    """(Unit, listing text) of one source, compiled in a private directory."""
    if backend not in BACKENDS:
        raise ILError('backend %s has no known inline plan (use %s)' % (backend, ', '.join(BACKENDS)))
    os.makedirs(M.CACHE, exist_ok=True)
    work = tempfile.mkdtemp(prefix='inline_plan_', dir=M.CACHE)
    try:
        M.compile_obj(src, backend, (flags or M.DEFAULT_FLAGS) + ' /FAs /Fail.asm /Bkil.', [os.path.dirname(os.path.abspath(src))],
                      work_dir=work)
        if not os.path.exists(os.path.join(work, 'il.ex')):
            raise ILError('%s: the compiler kept no IL' % src)
        u = Unit(os.path.join(work, 'il.'), Grammar(os.path.join(M.toolchain_bin(backend), 'C2.DLL')))
        return u, open(os.path.join(work, 'il.asm'), encoding='latin-1').read()
    finally:
        shutil.rmtree(work, ignore_errors=True)


def from_ledger(pc):
    """(src, backend, flags, part of the mangled name) of a ledger row."""
    import lr2db, sqlite3
    con = sqlite3.connect('file:%s?mode=ro' % lr2db.DB_PATH.replace('\\', '/'), uri=True)
    try:
        r = con.execute('SELECT src, backend, flags, ps2_name FROM fn WHERE pc=?', (pc,)).fetchone()
        lab = con.execute("SELECT x.json FROM fn_field x JOIN fn f ON f.key=x.key WHERE f.pc=? AND x.field='obj_label'",
                          (pc,)).fetchone()
    finally:
        con.close()
    if not r:
        raise ILError('0x%08x is not in the ledger' % pc)
    m = re.search(r'\?\S+?@@', lab[0]) if lab else None
    if m:
        return r[0], r[1], r[2], m.group(0)
    op = re.match(r'(\w+)::operator ?([^\s\w(]+|\(\))\s*\(', r[3] or '')
    if op:                                        # C::operator*=(...) is mangled ??XC@@
        from variant_search import OPERATORS
        code = next((k for k, v in OPERATORS.items() if v == op.group(2)), None)
        if code:
            return r[0], r[1], r[2], '??%s%s@@' % (code, op.group(1))
    q = re.match(r'(?:.*\s)?((?:\w+::)*)(~?\w+)\s*\(', (r[3] or '').split(' const')[0])
    if not q:
        raise ILError('0x%08x: no function name in "%s": pass --src and --func' % (pc, r[3]))
    scope = [s for s in q.group(1).split('::') if s]
    name = q.group(2)
    if scope and name == scope[-1]:
        head = '??0'
    elif name.startswith('~'):
        head = '??1'
    else:
        head = '?%s@' % name
    return r[0], r[1], r[2], head + ''.join(s + '@' for s in reversed(scope)) + '@'


def _check_one(src):
    try:
        u, asm = analyse(src)
        return src, check(u, asm), dict(u.errors), None
    except (ILError, SystemExit) as e:
        return src, None, {}, str(e)[:300]


def check_all(jobs):
    srcs = sorted(glob.glob(os.path.join(ROOT, 'src', '**', '*.cpp'), recursive=True))
    M.toolchain_bin('sp5')
    total, failed = [0, 0, 0], 0
    with cf.ProcessPoolExecutor(jobs) as ex:
        for src, r, errors, why in ex.map(_check_one, srcs):
            rel = os.path.relpath(src, ROOT).replace('\\', '/')
            if why:
                failed += 1
                print('NOT RUN %s: %s' % (rel, why.splitlines()[0] if why else '?'))
                continue
            total = [a + b for a, b in zip(total, r[:3])]
            for f, c, p, l in r[3]:
                print('DIFF %s  %s -> %s: planned %d, listing %d' % (rel, f, c, p, l))
            for f, e in errors.items():
                print('NOTE %s  %s: %s' % (rel, f, e))
    print('CHECK-ALL (sp5): %d file(s), %d not run; %d functions, %d of %d caller/callee pairs agree' % (
        len(srcs), failed, total[0], total[2], total[1]))
    return 2 if failed == len(srcs) else int(total[1] != total[2] or failed > 0)


PROBE = '''extern "C" int ext(int*);
inline void Leaf(int*p){ %s }
inline void Mid(int*p){ ext(p); Leaf(p); ext(p+1); }
void Few(int*p){ %s }
void Many(int*p){ %s }
'''


def selftest():
    """Both directions: with 4 sites every nested Leaf is expanded, with 12 sites 7 stay calls (measured on RTM, SP5, SP6)."""
    mids = lambda n: ' '.join('Mid(p+%d);' % (i * 50) for i in range(n))
    bad = 0
    os.makedirs(M.CACHE, exist_ok=True)
    d = tempfile.mkdtemp(prefix='inline_plan_self_', dir=M.CACHE)
    try:
        src = os.path.join(d, 'probe.cpp')
        with open(src, 'w') as fh:
            fh.write(PROBE % (' '.join('p[%d]+=p[%d]*%d;' % (i, i + 1, i + 3) for i in range(12)), mids(4), mids(12)))
        for backend in BACKENDS:
            u, asm = analyse(src, backend)
            real, got = listing_calls(asm), {}
            leaf = next(i for i in u.defs if u.name(i).startswith('?Leaf@@'))
            for fn in ('Few', 'Many'):
                root = next(i for i in u.defs if u.name(i).startswith('?%s@@' % fn))
                got[fn] = (sum(x['calls'].count(leaf) for x in u.plan(root)['sites']), real[u.name(root)][u.name(leaf)])
            ok = got == {'Few': (0, 0), 'Many': (7, 7)} and not check(u, asm)[3] and not u.errors
            bad += not ok
            print('%-4s %-4s (planned, listed) calls of Leaf: Few %s, Many %s' % ('ok' if ok else 'FAIL', backend, got['Few'], got['Many']))
    finally:
        shutil.rmtree(d, ignore_errors=True)
    print('SELFTEST: %s' % ('FAIL' if bad else 'PASS'))
    return 1 if bad else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--pc', help='ledger row: source, backend, flags and function come from it')
    ap.add_argument('--src')
    ap.add_argument('--func', help='part of the mangled name (repeatable by comma)')
    ap.add_argument('--backend', choices=BACKENDS)
    ap.add_argument('--flags')
    ap.add_argument('--check', action='store_true')
    ap.add_argument('--check-all', action='store_true')
    ap.add_argument('--jobs', type=int, default=6)
    ap.add_argument('--selftest', action='store_true')
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    if a.check_all:
        return check_all(a.jobs)
    src, backend, flags, func = a.src, a.backend, a.flags, a.func
    if a.pc:
        try:
            s, b, f, n = from_ledger(int(a.pc, 16))
            src, backend, flags, func = src or s, backend or b, flags or f, func or n
        except ILError:
            if not (src and func):
                raise
    if a.pc and not src:
        raise ILError('%s has no source file in the ledger yet: pass --src too' % a.pc)
    if not src:
        ap.error('--pc, --src, --check-all or --selftest')
    if not os.path.isabs(src) and not os.path.exists(src):
        src = os.path.join(ROOT, src)
    u, asm = analyse(src, backend or 'sp5', flags)
    if not a.check:
        want = [s for s in (func or '').split(',') if s]
        hit = [r for r in u.roots() if not want or any(s in u.name(r) for s in want)]
        if not hit:
            names = [u.name(r) for r in u.roots()]
            raise ILError('no compiled function matches %s; the source has:\n  %s' % (func, '\n  '.join(names[:60])))
        for r in hit:
            w = u.plan(r)
            if w['sites'] or want:
                print(text(w) + ('' if w['sites'] else '\n  no inline candidates') + '\n')
    for f, e in u.errors.items():
        print('NOTE %s: %s' % (f, e))
    funcs, pairs, agree, diffs = check(u, asm)
    for f, c, p, l in diffs:
        print('DIFF %s -> %s: planned %d, listing %d' % (f, c, p, l))
    print('CHECK (whole file, plan against the compiler listing): %d functions, %d of %d caller/callee pairs agree' % (funcs, agree, pairs))
    return 1 if a.check and diffs else 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (ILError, OSError) as e:
        print('inline_plan: %s' % e, file=sys.stderr)
        sys.exit(2)
