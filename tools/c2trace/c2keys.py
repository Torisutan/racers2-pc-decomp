"""The symbol numbers (keys) VC6 SP5's back end (C2.DLL 8966) gives a function's symbols, and what they order: the
allocation stream, its replay, each commutative sort the keys decide, and the edits of the stream that flip one.
docs/c2-backend.md, "Operand order of commutative operations"; docs/levers/x87.md says how to use it on a wall.

    python tools/c2keys.py 0x7B0330                     # an annotated function: stream, replay check, sorted sites
    python tools/c2keys.py 0x7B0330 --flip S4           # the stream edits that reverse site S4's two operands
    python tools/c2keys.py 0x7B0330 --retail            # with the x87 operand swaps of ours against retail's image
    python tools/c2keys.py C:/scratch/x.cpp g --flags "/O2 /GX"   # a scratch file (MSYS_NO_PATHCONV=1 in Git Bash)

The allocator, as read in C2.DLL 8966 (Ghidra addresses):

- SymInit (0x1071B9B0, from the per-function loop at 0x1071B966) resets the key counter (0x1079BC4C) to 0 and takes
  four blocks of 32 keys: frame 0..31 (current block 0x1079BC70), global 32..63 (0x1079BC68), temp 64..95
  (0x1079BC5C), other 96..127 (0x1079BC64); the hash block (0x1079BC74) is taken at the first value-numbering
  temporary. Key 0 is a dummy frame symbol, allocated and marked free (kind 0x10) but never put on a list.
- SymAllocPool (0x107079C3): a block is 12 bytes of header and 32 symbols of 0x54 bytes; its 32 keys are numbered
  from the counter when the block is made, so a class that fills its block takes the next 32 keys after every block
  any class took before.
- SymAlloc (0x107017EB, fastcall, kind in cl; class byte table 0x10702810 indexed by kind - 3, jump table
  0x107027F8): kinds 0-3 and 6 temp, 4 and 5 frame (locals, parameters, their field views), 7 and 8 global,
  9-11 other, 15 hash (12-14: no class). Only temp (list 0x1079BC60) and frame (list 0x1079BC84) have a free list,
  popped before a fresh slot; global, other and hash always take a fresh slot.
- SymFree (0x10706247, fastcall ecx = symbol): a chain (+0x0C) whose head has kind 3 goes on the temp list, any
  other chain on the frame list (a global's key included), each member pushed in chain order (last in, first out).
  A value-numbering temporary has kind 3 once made (SymMakeHashVar 0x10707EBC stores it), so it is freed onto the
  temp list and its key is reused by later temporaries.
- Creators: SymMakeUserVar 0x1071DB20 (a front-end symbol: local, parameter, c1 temporary `$T`), SymMakeEquiv
  0x10703BA0 (a field view of a frame or global symbol, same class as its base), SymMakeTmpReg 0x10702AF5 and
  0x10710033 (a temporary), SymMakeHashVar 0x10707EBC (called by 0x10707E22, the value-numbering table).

The tool records every allocation, block and free of the traced function under the debugger (tools/c2dbg.py), labels
each with what made it (the reader: a parameter or a local at its first reference; an inline expansion: the callee's
parameters and locals; the splice that frees them; the optimiser), replays the stream with the model above and
checks that it gives every traced key, then prints each comparison of the commutative sort (0x1070F6AE) with its
operands' weights, recomputed from the keys (tools/c2addr.py's hash) and checked against the weights the compiler
stored. `--flip S<n>` searches the edits of the stream that reverse one site: k more allocations of a class at a
point (one more local first referenced there, one more inline parameter or temporary; value-numbering temporaries
when a site's leaf is one), one named symbol fewer, or a named symbol's first reference moved before another's; each
is replayed, the site's two weights recomputed, and the other sites it flips listed beside it. `--variant FILE`
traces a variant of the definition (as tools/trial.py takes one) from a copy of the unit, src/ untouched.
"""
import argparse
import io
import os
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import c2addr  # noqa: E402

C2_BASE = 0x10700000
NL = "\n"

# --- C2.DLL 8966 addresses -------------------------------------------------------------------------------------------
SYM_INIT = 0x1071B9B0       # SymInit: a new table for the function
SYM_INIT_CALLER = 0x1071B966
SYM_ALLOC = 0x107017EB      # SymAlloc(kind in cl) -> eax = symbol (0x54 bytes)
SYM_POOL = 0x107079C3       # SymAllocPool -> eax = block; its first symbol at +0x0C
SYM_FREE = 0x10706247       # SymFree(ecx = symbol): the chain from it, on the temp or frame list
SYM_USERVAR = 0x1071DB20    # SymMakeUserVar(ecx = front-end symbol record; +8 its symbol, +0x18 its name)
SYM_EQUIV = 0x10703BA0      # SymMakeEquiv(ecx = base symbol, edx = type; [esp+4] size, [esp+8] offset)
COMPARE = 0x1070F6AE        # the commutative sort's comparator (tools/c2operands.py)
INL_TOP = 0x107180FD        # inline expansion of one function (tools/c2trace.py): returns when inlining is done
INL_COPY = 0x107187AE       # a site's expansion is committed (tracer.site holds the callee)
INL_RETURNED = 0x10718890   # the expansion's own sites are done
CREATORS = {0x1071BA4D: "dummy", 0x1071DB70: "user", 0x10703C39: "view", 0x10702AFF: "temp", 0x1071003D: "temp",
            0x10707EC6: "hash"}
SPLICE_FREES = {0x1075C52B: "argument", 0x1075C539: "parameter"}

S_KIND, S_ROOT, S_CHAIN, S_TYPE, S_DEF, S_KEY, S_SIZE, S_OFFSET = 0x04, 0x08, 0x0C, 0x10, 0x14, 0x1C, 0x20, 0x24

# --- the model (pure) ------------------------------------------------------------------------------------------------
TEMP, FRAME, GLOBAL, OTHER, HASH = "temp", "frame", "global", "other", "hash"
CLASSES = (FRAME, GLOBAL, TEMP, OTHER)      # SymInit's four blocks, in the order it takes them
FREE_LISTS = (TEMP, FRAME)


def class_of(kind):
    """SymAlloc's class of a symbol kind (the byte table at 0x1070280D, from kind 0)."""
    if kind in (0, 1, 2, 3, 6):
        return TEMP
    if kind in (4, 5):
        return FRAME
    if kind in (7, 8):
        return GLOBAL
    if kind in (9, 10, 11):
        return OTHER
    if kind == 15:
        return HASH
    return None


class Allocator:
    """The key allocator: per-class current block of 32 keys, the temp and frame free lists (LIFO)."""

    def __init__(self):
        self.next = 0
        self.cur = {}
        self.blocks = []
        self.free = {TEMP: [], FRAME: []}
        for c in CLASSES:
            self.cur[c] = self.block()
        self.cur[HASH] = None

    def block(self):
        b = [self.next, 0]          # first key, used slots
        self.next += 32
        self.blocks.append(b[0])
        return b

    def alloc(self, cls):
        if cls in FREE_LISTS and self.free[cls]:
            return self.free[cls].pop()
        b = self.cur.get(cls)
        if b is None or b[1] >= 32:
            b = self.cur[cls] = self.block()
        b[1] += 1
        return b[0] + b[1] - 1

    def release(self, head_kind, keys):
        """SymFree of a chain: every member to the temp list when the head is a temporary, else the frame list."""
        lst = self.free[TEMP if head_kind == 3 else FRAME]
        for k in keys:
            lst.append(k)


def replay(events, edits=()):
    """Replay an allocation stream: {sid: key}. Events: ("init",), ("alloc", sid, cls), ("free", head_kind, [sid..]).
    The dummy (key 0) is an alloc like any other. Edits (applied first):
      ("ins", pos, cls, k)   k fresh allocations of cls before event pos (never freed)
      ("del", sid)           the symbol's allocation and its frees dropped
      ("move", sid, pos)     the symbol's allocation moved before event pos"""
    evs = [(i, e) for i, e in enumerate(events)]
    inserted = []
    for ed in edits:
        if ed[0] == "del":
            evs = [(i, e) for i, e in evs if not (e[0] == "alloc" and e[1] == ed[1])]
            evs = [(i, (e[0], e[1], [s for s in e[2] if s != ed[1]]) if e[0] == "free" else e) for i, e in evs]
        elif ed[0] == "move":
            ev = next(e for _, e in evs if e[0] == "alloc" and e[1] == ed[1])
            evs = [(i, e) for i, e in evs if not (e[0] == "alloc" and e[1] == ed[1])]
            evs.append((ed[2] - 0.5, ev))
        elif ed[0] == "ins":
            for j in range(ed[3]):
                inserted.append((ed[1] - 0.25 + j * 1e-3, ("alloc", ("ins", ed[1], j, ed[2]), ed[2])))
    evs = sorted(evs + inserted, key=lambda x: x[0])
    a = Allocator()
    keys = {}
    for _, e in evs:
        if e[0] == "alloc":
            keys[e[1]] = a.alloc(e[2])
        elif e[0] == "free":
            ks = [keys[s] for s in e[2] if s in keys]
            a.release(e[1], ks)
    return keys


def term(mem, n, raw=False, depth=0):
    """An operand's hash as a c2addr.Term, read the way sub_1070DB59 combined it when the weight was taken.

    Two departures from c2addr.term: an expression's hash sums its operands' STORED hashes (operand +0x0C, which is
    what sub_1070DB59 reads), so each operand is read with this function too; and a memory node (kind 5 or 6) whose
    stored weight has a height (a load the optimiser turned into a memory operand after weighing it as an
    expression over its address) is read as that expression: its base's hash plus the constant the weight shows."""
    if not n or depth > 10:
        return c2addr.Term("other", "?")
    k = mem.u8(n + c2addr.N_KIND)
    w = mem.u32(n + c2addr.N_WEIGHT)
    if k in (5, 6) and (w >> 24) and mem.u32(n + c2addr.N_BASE):
        base = term(mem, mem.u32(n + c2addr.N_BASE), raw, depth + 1)
        disp = c2addr.s32(mem.u32(n + c2addr.N_DISP))
        t = c2addr.Term("expr", "load", parts=[base], const=((w & 0xFFFF) - base.hash()) & 0xFFFF, op=0x145)
        t.text = "load"
        return t
    if k >= 0x0C:
        parts, it = [], mem.u32(n + 0x18)
        while it and len(parts) < 16:
            parts.append(term(mem, it, raw, depth + 1))
            it = mem.u32(it)
        op = mem.u32(n + c2addr.N_OP)
        return c2addr.Term("expr", "op%X" % op, parts=parts, const=(op - 0x145) & 0xFFFF, op=op)
    if k in (1, 2, 3):
        desc = mem.u32(n + c2addr.N_DESC)
        if desc and k in (1, 2) and mem.u32(desc + c2addr.D_EXPR):
            import c2regs
            name = c2regs.source_name(mem, desc, raw) or "temp"
            return c2addr.Term("cse", "%s #%d" % (name, mem.u32(desc + c2addr.D_NUMBER)),
                               parts=[term(mem, mem.u32(desc + c2addr.D_EXPR), raw, depth + 1)])
    if k in (5, 6):
        disp = c2addr.s32(mem.u32(n + c2addr.N_DISP))
        base = mem.u32(n + c2addr.N_BASE)
        op = mem.u32(n + c2addr.N_OP)
        parts = [term(mem, base, raw, depth + 1)] if base else []
        return c2addr.Term("memory", "memory", number=disp, parts=parts,
                           const=(c2addr.fold(disp) + op - 0x145) & 0xFFFF)
    return c2addr.term(mem, n, raw, depth)


# --- the trace -------------------------------------------------------------------------------------------------------
class Stream:
    """One function's recorded stream: events for replay(), what each symbol is, and the sorted sites."""

    def __init__(self, raw):
        self.raw = raw
        self.events = []
        self.syms = {}          # sid -> dict(key, cls, kind, made, name, phase, ev)
        self.live = {}          # SYM address -> sid
        self.by_key = {}        # key -> live sid
        self.sites = []         # comparisons (dict)
        self.site_keys = {}
        self.blocks = []
        self.next_sid = 0

    def alloc(self, ptr, kind, key, made, phase):
        sid = self.next_sid
        self.next_sid += 1
        cls = class_of(kind)
        self.syms[sid] = {"key": key, "cls": cls, "kind": kind, "made": made, "name": None, "phase": phase,
                          "ev": len(self.events)}
        self.events.append(("alloc", sid, cls))
        self.live[ptr] = sid
        self.by_key[key] = sid
        return sid

    def free(self, head_kind, ptrs, why):
        sids = [self.live.pop(p) for p in ptrs if p in self.live]
        if sids:
            self.events.append(("free", head_kind, sids, why))
            for s in sids:
                self.syms[s].setdefault("freed", why)

    def check(self):
        """(reproduced, total, first mismatch) of the model's replay against the traced keys."""
        keys = replay([e[:3] for e in self.events])
        bad = [(s, keys.get(s), v["key"]) for s, v in self.syms.items() if keys.get(s) != v["key"]]
        return len(self.syms) - len(bad), len(self.syms), bad[:1]


def sym_text(v):
    name = v["name"]
    if v["made"] == "dummy":
        return "dummy"
    if name:
        return ("param " + name) if v["kind"] == 5 and v["made"] == "user" else name
    return "(%s)" % v["made"]


def extend(tracer, want):
    """Add the key trace to a c2trace Tracer (want contains "keys")."""
    base_install = tracer.install
    st = {"stream": None, "phase": "reader", "inl": [], "count": {}, "streams": []}
    say = (lambda s: (out or sys.stdout).write(s + "\n"))
    tracer.key_streams = st["streams"]

    def active():
        return st["stream"] is not None

    def on_init(dbg, ctx):
        import c2dbg
        raw = c2dbg.current_function(ctx) or ""
        name = c2dbg.undecorate(raw)
        import c2trace
        short = c2trace.undecorate(raw)
        st["stream"] = Stream(raw) if (tracer.match(raw, name) or tracer.match(raw, short)) else None
        if st["stream"] is not None:
            st["stream"].name = name
            st["streams"].append(st["stream"])
        st["phase"], st["inl"], st["count"] = "reader", [], {}

    def on_alloc(dbg, ctx):
        if not active():
            return
        kind = ctx.ecx & 0xFF
        made = CREATORS.get(ctx.u32(ctx.esp) - tracer_base[0] + C2_BASE, "0x%X" % (ctx.u32(ctx.esp) - tracer_base[0] +
                                                                                   C2_BASE))

        def done(dbg, r):
            s = st["stream"]
            if s is None:
                return
            sym = r.eax
            s.alloc(sym, kind, r.u32(sym + S_KEY), made, st["phase"])
        ctx.on_return(done)

    def on_pool(dbg, ctx):
        if not active():
            return

        def done(dbg, r):
            if st["stream"] is not None:
                st["stream"].blocks.append((len(st["stream"].events), r.u32(r.eax + 0x0C + S_KEY)))
        ctx.on_return(done)

    def on_free(dbg, ctx):
        s = st["stream"]
        if s is None:
            return
        head = ctx.ecx
        ptrs, p = [], head
        while p and len(ptrs) < 4096:
            ptrs.append(p)
            p = ctx.u32(p + S_CHAIN)
        ret = ctx.u32(ctx.esp) - tracer_base[0] + C2_BASE
        why = ("splice " + SPLICE_FREES[ret]) if ret in SPLICE_FREES else st["phase"]
        s.free(ctx.u8(head + S_KIND), ptrs, why)

    def on_uservar(dbg, ctx):
        s = st["stream"]
        if s is None:
            return
        rec = ctx.ecx

        def done(dbg, r):
            sid = s.live.get(r.eax)
            if sid is not None and s.syms[sid]["name"] is None:
                nm = r.cstr(r.u32(rec + 0x18)) or "?"
                s.syms[sid]["name"] = nm[1:] if nm[:1] in "_" and len(nm) > 1 else nm
        ctx.on_return(done)

    def on_equiv(dbg, ctx):
        s = st["stream"]
        if s is None:
            return
        base, off = ctx.ecx, ctx.arg(1)

        def done(dbg, r):
            sid = s.live.get(r.eax)
            if sid is not None and s.syms[sid]["name"] is None:
                b = s.live.get(r.u32(base + S_ROOT)) if r.u32(base + S_ROOT) else s.live.get(base)
                bn = sym_text(s.syms[b]) if b is not None else "?"
                s.syms[sid]["name"] = "%s+%d:%d" % (bn, c2addr.s32(r.u32(r.eax + S_OFFSET)), r.u32(r.eax + S_SIZE))
        ctx.on_return(done)

    def on_top(dbg, ctx):
        if not active():
            return
        st["phase"] = "reader"

        def done(dbg, r):
            st["phase"] = "optimiser"
        ctx.on_return(done)

    def on_copy(dbg, ctx):
        if not active():
            return
        callee = tracer.site["callee"] if getattr(tracer, "site", None) else "?"
        callee = re.sub(r"\(.*", "", callee)
        callee = next((w for w in reversed(callee.split(" ")) if "::" in w), callee.split(" ")[-1])
        n = st["count"][callee] = st["count"].get(callee, 0) + 1
        label = "%s#%d" % (callee, n)
        depth = max(len(tracer.stack), 1)       # the driver level whose site this is (1: the function's own)
        st["inl"] = st["inl"][:depth - 1] + [label]
        st["phase"] = "inline " + "/".join(st["inl"])
        st["stream"].events.append(("mark", "expand", label))

    def on_returned(dbg, ctx):
        if not active():
            return
        depth = len(tracer.stack)               # the level whose sites are done (popped after this handler)
        st["inl"] = st["inl"][:max(depth - 1, 0)]
        st["phase"] = ("inline " + "/".join(st["inl"])) if st["inl"] else "reader (inlining)"

    def on_compare(dbg, ctx):
        s = st["stream"]
        if s is None:
            return
        a, b = ctx.ecx, ctx.edx
        wa, wb = ctx.u32(a + c2addr.N_WEIGHT), ctx.u32(b + c2addr.N_WEIGHT)
        ta, tb = term(ctx, a, tracer.raw), term(ctx, b, tracer.raw)
        pos = len(s.events)

        def done(dbg, r):
            res = c2addr.s32(r.eax)
            sids = {n: s.by_key.get(n) for n in ta.numbers() + tb.numbers()}
            key = (ta.show(), tb.show())
            s.sites.append({"ta": ta, "tb": tb, "wa": wa, "wb": wb, "res": res, "sids": sids, "pos": pos,
                            "key": key})
        ctx.on_return(done)

    tracer_base = [C2_BASE]

    def install(dbg, base):
        tracer_base[0] = base
        rel = lambda x: x - C2_BASE + base
        if "keys" in want:
            for x, h in ((SYM_INIT, on_init), (SYM_ALLOC, on_alloc), (SYM_POOL, on_pool), (SYM_FREE, on_free),
                         (SYM_USERVAR, on_uservar), (SYM_EQUIV, on_equiv), (INL_TOP, on_top), (INL_COPY, on_copy),
                         (INL_RETURNED, on_returned), (COMPARE, on_compare)):
                dbg.add(rel(x), h)
        base_install(dbg, base)

    tracer.install = install
    return tracer


# --- the report ------------------------------------------------------------------------------------------------------
def distinct_sites(stream):
    """The last comparison of each distinct operand pair (the sort's final verdict), in order of first comparison,
    labelled S1, S2...; only pairs whose weights differ in the hash alone (same height and size) or tie."""
    first, last = {}, {}
    for c in stream.sites:
        k = frozenset(c["key"])
        first.setdefault(k, c)
        last[k] = c
    out = []
    for k, c in first.items():
        c = last[k]
        out.append(c)
    for i, c in enumerate(out):
        c["label"] = "S%d" % (i + 1)
    return out


def order(c):
    """(first term, second term, first weight, second weight, sids) of a comparison: the comparator's -1/0 keeps a."""
    if c["res"] > 0:
        return c["tb"], c["ta"], c["wb"], c["wa"]
    return c["ta"], c["tb"], c["wa"], c["wb"]


def origin(stream, sid):
    if sid is None:
        return "?"
    v = stream.syms[sid]
    where = v["phase"]
    return "%s %s, %s" % (v["cls"], sym_text(v), where)


def weight_text(t, w):
    return "%s [h%d s%d #%04X]" % (t.show(), w >> 24, (w >> 16) & 0xFF, w & 0xFFFF)


def hash_ok(c):
    return (c["ta"].hash() == c["wa"] & 0xFFFF) and (c["tb"].hash() == c["wb"] & 0xFFFF)


def recomputed(c, keys):
    """The site's two weights with every symbol number replaced by the replayed key of its symbol."""
    sids = c["sids"]

    def sh(n):
        s = sids.get(n)
        return keys.get(s, n) if s is not None else n
    wa = (c["wa"] & 0xFFFF0000) | c["ta"].hash(sh)
    wb = (c["wb"] & 0xFFFF0000) | c["tb"].hash(sh)
    return wa, wb


def verdict(wa, wb):
    """The comparator's answer for (a, b) in list order: a first unless b is heavier (descending, stable)."""
    return 1 if wb > wa else (-1 if wa > wb else 0)


def flips_under(sites, base_keys, keys):
    """The labels of the sites whose order the replayed keys reverse."""
    out = []
    for c in sites:
        if not c["sids"]:
            continue
        v0 = verdict(*recomputed(c, base_keys))
        v1 = verdict(*recomputed(c, keys))
        if (v0 > 0) != (v1 > 0):
            out.append(c["label"])
    return out


def point_text(stream, pos):
    """A source-level reading of an event position: the next allocation there."""
    for e in stream.events[pos:]:
        if e[0] == "alloc":
            v = stream.syms[e[1]]
            if v["cls"] == HASH:
                return "before value-numbering temporary #%d (%s)" % (v["key"], v["phase"])
            return "before %s %s (%s)" % (v["cls"], sym_text(v), v["phase"])
        if e[0] == "mark":
            return "before the expansion of %s" % e[2] if e[1] == "expand" else "after the splice of %s" % e[2]
    return "at the end"


def candidate_points(stream, limit, cap=160, hash_points=False):
    """Event positions worth trying, before `limit`: each named symbol's allocation in the reader and the inline
    expansions, and each expansion's start (the optimiser's own allocations follow them all); with hash_points, each
    value-numbering temporary the optimiser makes instead (one more distinct expression before it). At most `cap`,
    spread evenly."""
    pts = []
    for i, e in enumerate(stream.events[:limit]):
        if e[0] == "alloc":
            v = stream.syms[e[1]]
            if hash_points:
                if v["cls"] == HASH:
                    pts.append(i)
            elif v["phase"] != "optimiser" and (v["name"] or v["made"] in ("user", "view")):
                pts.append(i)
        elif e[0] == "mark" and e[1] == "expand" and not hash_points:
            pts.append(i)
    if len(pts) > cap:
        step = len(pts) / float(cap)
        pts = [pts[int(j * step)] for j in range(cap)]
    return pts


def search_flips(stream, sites, targets, kmax=4):
    """The single edits that reverse every site of `targets`: [(edit text, the other sites it flips, edit)].

    Tried: k = 1..kmax more frame or temp allocations at each candidate point (a local first referenced there, one
    more inline parameter or local, one more temporary of the reader); one named symbol of the reader or an inline
    expansion fewer; each of the sites' own named symbols first referenced at an earlier candidate point. Runs of
    consecutive points where the same insertion has the same effect are given as one line."""
    events = [e[:3] for e in stream.events]
    base = replay(events)
    limit = min(t["pos"] for t in targets)
    want = {t["label"] for t in targets}
    used = {x for t in targets for x in t["sids"].values() if x is not None}
    found = []

    def effect(edit):
        fl = flips_under(sites, base, replay(events, [edit]))
        return [x for x in fl if x not in want] if want <= set(fl) else None
    pts = candidate_points(stream, limit)
    hpts = candidate_points(stream, limit, hash_points=True)         if any(stream.syms[x]["cls"] == HASH for x in used) else []
    for cls, points in ((FRAME, pts), (TEMP, pts), (HASH, hpts)):
        for k in range(1, kmax + 1):
            run = None
            for pos in points + [None]:
                eff = effect(("ins", pos, cls, k)) if pos is not None else None
                key = tuple(eff) if eff is not None else None
                if run and run[2] == key:
                    run[1] = pos
                    continue
                if run and run[2] is not None:
                    a_, b_ = point_text(stream, run[0]), point_text(stream, run[1])
                    where = a_ if run[0] == run[1] else "anywhere from %s to %s" % (a_, b_)
                    found.append(("+%d %s %s" % (k, cls, where), list(run[2]), ("ins", run[0], cls, k)))
                run = [pos, pos, key] if pos is not None else None
    for sid, v in stream.syms.items():
        if v["ev"] >= limit or sid in used or v["phase"] == "optimiser" or not v["name"]:
            continue
        if v["cls"] in (FRAME, TEMP):
            eff = effect(("del", sid))
            if eff is not None:
                found.append(("-1 %s: %s not made (%s)" % (v["cls"], sym_text(v), v["phase"]), eff, ("del", sid)))
    for sid in used:
        v = stream.syms[sid]
        if not v["name"] or v["phase"] == "optimiser" or v["kind"] == 5:
            continue
        for pos in pts:
            if pos >= v["ev"]:
                break
            w = stream.events[pos]
            if w[0] == "alloc" and stream.syms[w[1]]["kind"] == 5 and stream.syms[w[1]]["phase"] == "reader":
                continue    # the reader makes every parameter before the first local
            eff = effect(("move", sid, pos))
            if eff is not None:
                found.append(("%s first referenced %s" % (sym_text(v), point_text(stream, pos)), eff,
                              ("move", sid, pos)))
    return found


def key_decided(c):
    """A comparison the keys can decide: both weights computed, the same height and size (the hash breaks it)."""
    return c["wa"] and c["wb"] and (c["wa"] >> 16) == (c["wb"] >> 16)


def report(stream, out=print, flip=None, full=False, show_stream=False, site_filter=None, all_sites=False):
    n_ok, n, bad = stream.check()
    sites = distinct_sites(stream)
    decided = [c for c in sites if key_decided(c)]
    out("")
    out("keys of %s" % stream.name)
    allocs = [e for e in stream.events if e[0] == "alloc"]
    frees = [e for e in stream.events if e[0] == "free"]
    by_cls = {}
    for e in allocs:
        by_cls[e[2]] = by_cls.get(e[2], 0) + 1
    blocks = [k for _, k in stream.blocks]
    out("  %d allocations (%s), %d frees, %d blocks of 32 (the last at %s)" % (
        len(allocs), ", ".join("%s %d" % kv for kv in sorted(by_cls.items())), len(frees), len(blocks) + 4,
        blocks[-1] if blocks else 96))
    out("  replay: %d of %d keys reproduced by the allocator model%s" % (
        n_ok, n, "" if not bad else " (first miss: symbol %d traced %s, model %s)" % (bad[0][0], bad[0][2],
                                                                                       bad[0][1])))
    weighed = [c for c in sites if c["wa"] and c["wb"]]
    ok = sum(1 for c in weighed if hash_ok(c))
    derived = sum(1 for c in weighed if "load" in (c["ta"].show() + c["tb"].show()))
    out("  hash: %d of %d weighed comparisons recomputed from their keys (sub_1070DB59)%s; %d decided by keys "
        "(same height and size)" % (ok, len(weighed), "" if not derived else
                                     ", %d through a memory node weighed as a load (its constant read back)"
                                     % derived, len(decided)))
    in_sites = {s for c in decided for s in c["sids"].values() if s is not None}
    if show_stream:
        print_stream(stream, in_sites, full, out)
    shown = sites if all_sites else decided
    if site_filter:
        shown = [c for c in shown if site_filter in c["ta"].show() + " " + c["tb"].show()]
    out("  sorted sites (%s; the last verdict of each operand pair, heavier first):" % (
        "all" if all_sites else "decided by keys"))
    for c in shown:
        f, s, wf, ws = order(c)
        tie = "  (tie: list order)" if wf == ws else ""
        out("    %-5s %s  before  %s%s%s" % (c["label"], weight_text(f, wf), weight_text(s, ws), tie,
                                            "" if hash_ok(c) else "  [hash model differs]"))
        for n_, sid in sorted(c["sids"].items()):
            if sid is not None:
                out("            #%d: %s" % (n_, origin(stream, sid)))
    if flip:
        report_flip(stream, sites, decided, flip, out)
    return sites


def print_stream(stream, in_sites, full, out):
    out("  stream (reader and inline expansions; the optimiser's own allocations only where a site reads them):")
    last_phase = None
    opt_count = 0
    for e in stream.events:
        if e[0] == "mark":
            out("    -- %s %s" % (e[1], e[2]))
            continue
        if e[0] == "free":
            if e[3].startswith("splice"):
                out("    free  %s: %s" % (e[3], " ".join("#%d %s" % (stream.syms[s]["key"],
                                                                       sym_text(stream.syms[s])) for s in e[2])))
            continue
        v = stream.syms[e[1]]
        if v["phase"] == "optimiser" and not full and e[1] not in in_sites:
            opt_count += 1
            continue
        if v["phase"] != last_phase:
            out("    [%s]" % v["phase"])
            last_phase = v["phase"]
        mark = "  <- read by a site" if e[1] in in_sites else ""
        out("    #%-5d %-6s %-5s %s%s" % (v["key"], v["cls"], v["made"], sym_text(v), mark))
    if opt_count:
        out("    (%d more optimiser allocations not read by a site)" % opt_count)


def report_flip(stream, sites, decided, flip, out):
    labels = [x.strip().upper() for x in flip.split(",") if x.strip()]
    targets = [c for c in sites if c["label"].upper() in labels]
    if len(targets) != len(labels):
        out("no site %s" % ", ".join(x for x in labels if x not in {c["label"] for c in targets}))
        return
    out("")
    for t in targets:
        f, s, wf, ws = order(t)
        out("flip %s: %s before %s now" % (t["label"], f.show(), s.show()))
        if not key_decided(t):
            out("  the two weights differ in height or size (h%d s%d against h%d s%d): no change of keys reorders "
                "them; only another shape of one operand does" % (wf >> 24, (wf >> 16) & 0xFF, ws >> 24,
                                                                   (ws >> 16) & 0xFF))
            return
    out("  edits of the stream that reverse %s (each replayed through the allocator; the other key-decided "
        "sites each one flips beside it):" % " and ".join(t["label"] for t in targets))
    found = search_flips(stream, decided, targets)
    if not found:
        out("  none: no single insertion, removal or move before the sites reverses them")
    alone = [x for x in found if not x[1]]
    rest = sorted([x for x in found if x[1]], key=lambda x: len(x[1]))
    for text, others, _ in (alone + rest)[:40]:
        out("  %s%s" % (text, "" if not others else "   (also flips %s)" % " ".join(others)))
    if len(found) > 40:
        out("  ... %d more" % (len(found) - 40))


# --- retail's side ---------------------------------------------------------------------------------------------------
def retail_swaps(addr, out=print):
    """Every x87 operand swap between ours and retail's image (fld A ... fop B against fld B ... fop A), with our
    source line where framemap has it."""
    import c2order
    target = "0x%X" % addr
    listings = c2order.Listings([target])
    entry, ours, retail = listings.get(target)
    lines, src = c2order.source_lines(target)
    n = min(len(ours), len(retail))
    found = 0
    out("")
    out("x87 operand swaps against retail in %s (ours | retail):" % entry.name)
    for k in range(n):
        o, r = ours[k], retail[k]
        if not (o[1] == r[1] and o[1].startswith("fld") and o[2] != r[2]):
            continue
        for j in range(k + 1, min(k + 4, n)):
            oj, rj = ours[j], retail[j]
            if not (oj[1].startswith("f") and rj[1].startswith("f")):
                continue
            if oj[2] == r[2] and rj[2] == o[2]:
                ln = c2order.line_at(lines, o[0] - entry.addr) if lines else None
                where = (" line %d: %s" % (ln, src[ln - 1].strip()) if ln and src and ln <= len(src) else "")
                out("  %08X  %s %s; %s %s  |  %s %s; %s %s%s" % (o[0], o[1], o[2], oj[1], oj[2], r[1], r[2],
                                                               rj[1], rj[2], where))
                found += 1
                break
    if not found:
        out("  none in the aligned listing (the difference is not a plain fld/fop swap, or the listings misalign "
            "before it: read `decomp.py diff`)")


def variant_command(unit, addr, variant_file):
    """The unit's compile command with the function at addr replaced by a variant definition (as tools/trial.py takes
    one): the unit's source, with the variant in place, is written to build/c2trace/variant/ beside copies of its
    directory's headers, and compiled from there with the original directory searched after it. src/ is untouched."""
    import shutil
    import c2trace
    import trial
    unit_, path, entry = trial.find_entry(addr)
    if entry is None or Path(entry.path).resolve() != Path(path).resolve():
        raise SystemExit("--variant: 0x%X is not defined in its unit's own source" % addr)
    lines = Path(path).read_text(encoding="latin-1").split(NL)
    first, last = trial.definition_span(lines, entry)
    text = Path(variant_file).read_text(encoding="latin-1").rstrip(NL)
    new = lines[:first - 1] + [text] + lines[last:]
    d = c2trace.OUT / "variant" / Path(path).parent.name
    if d.exists():
        shutil.rmtree(d)
    d.mkdir(parents=True)
    for f in Path(path).parent.iterdir():
        if f.is_file() and f.suffix.lower() in (".h", ".hpp", ".inl"):
            shutil.copy2(f, d / f.name)
    copy = d / Path(path).name
    copy.write_text(NL.join(new), encoding="latin-1", newline="")
    cmd = c2trace.build_command(unit)
    out = [str(copy) if os.path.normcase(x) == os.path.normcase(str(path)) else x for x in cmd]
    if str(copy) not in out:
        raise SystemExit("--variant: the unit's source isn't on its command line")
    k = out.index("/I") if "/I" in out else 1
    out[k:k] = ["/I", str(Path(path).parent)]
    return out


def main(argv=None):
    import c2dbg
    import c2trace
    import vc6
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("target", help="an annotated address, a unit, or a scratch .c/.cpp file (C:/... in Git Bash)")
    ap.add_argument("function", nargs="?", help="substring of the undecorated name (default: the address's)")
    ap.add_argument("--flip", metavar="S<n>", help="the stream edits that reverse this site")
    ap.add_argument("--retail", action="store_true", help="list ours' x87 operand swaps against retail's image")
    ap.add_argument("--stream", action="store_true", help="print the allocation stream")
    ap.add_argument("--full", action="store_true", help="with --stream: every optimiser allocation too")
    ap.add_argument("--site", metavar="TEXT", help="print only the sites whose operands' text contains TEXT")
    ap.add_argument("--all-sites", action="store_true", help="every comparison, not only those keys decide")
    ap.add_argument("--flags", default="/O2 /GX", help="compiler flags for a scratch file")
    ap.add_argument("--header-override", action="append", metavar="HEADER=FILE")
    ap.add_argument("--variant", metavar="FILE", help="trace a variant of the function's definition (an annotated "
                                                    "address only; the file holds the whole definition, as for "
                                                    "tools/trial.py)")
    a = ap.parse_args(argv)
    target = c2trace.msys_path(a.target)
    unit, fname, addr = target, a.function, None
    if re.fullmatch(r"0x[0-9A-Fa-f]+", target):
        addr = int(target, 16)
        unit, name = c2trace.find_address(addr)
        if unit is None:
            raise SystemExit("no FUNCTION annotation for %s" % target)
        fname = fname or name
    if not fname:
        raise SystemExit("name a function")
    match = lambda raw, name: fname in name or fname in (raw or "")
    sink = io.StringIO()
    tracer = c2trace.InlineTracer(match, {"inline"}, out=sink)
    tracer = extend(tracer, {"keys"})
    if a.variant:
        if addr is None:
            raise SystemExit("--variant needs an annotated address")
        cmd = variant_command(unit, addr, a.variant)
    else:
        cmd = c2trace.build_command(unit, a.flags.split() if os.path.isfile(unit) else (),
                                    overrides=c2trace.parse_overrides(a.header_override))
    c2trace.OUT.mkdir(parents=True, exist_ok=True)
    dbg = c2dbg.Debugger(cmd, env=vc6.env(), cwd=str(c2trace.OUT))
    dbg.on_module("c2.dll", lambda base: tracer.install(dbg, base))
    print("unit %s" % unit)
    rc = dbg.run()
    tracer.close()
    if not tracer.key_streams:
        print("no function matched %r" % fname)
    for s in tracer.key_streams:
        report(s, flip=a.flip, full=a.full, show_stream=a.stream, site_filter=a.site, all_sites=a.all_sites)
    if a.retail and addr is not None:
        retail_swaps(addr)
    if rc:
        print("cl exited with %d" % rc)
    return 0


if __name__ == "__main__":
    sys.exit(main())
