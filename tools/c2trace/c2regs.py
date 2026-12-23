"""Register-allocation decoders for tools/c2trace.py (VC6 SP5 C2.DLL 8966): see docs/c2-backend.md, "Registers".

The global allocator (color.c, sub_1072FB58) pops candidates from a list sorted by priority (+0x0C), then by the
number of the last tuple writing the candidate (+0x40), both largest first. For each popped candidate this prints its
name, priority, spill cost, reference count and the outcome: memory (spill cost < 1), or the register the chooser
(sub_10732F7C) picked, with the per-register costs it compared.

Forcing (c2trace --force NAME[#K]=REG, --force-retail): when the named candidate pops (RA_POP), its allowed-register
set (+0x20) is narrowed in place to the one register asked, and the chooser does the rest (docs/c2-backend.md,
"Forcing a register"). A candidate is named by its key (the source name, else its kind: const, temp, var, param)
and its pop rank among the candidates of that key (1 = first to pop). A register outside the candidate's allowed set
is refused, never forced: not allowed from the start (live across a call, a byte value, ebp under a frame pointer),
taken by an interfering candidate that popped earlier, or the candidate left in memory.
"""
import re
import struct

C2_BASE = 0x10700000
RA_DRIVER = 0x1072FB58       # GlobalRegAlloc(fn): ecx = function context
RA_POP = 0x1072FDFF          # esi = candidate just popped from the worklist
RA_MEMORY = 0x1072FDC7       # call sub_10732001: candidate left in memory (spill cost < 1)
RA_CHOSEN = 0x1072FE64       # after sub_10732F7C: candidate +0x10 = &regs[r] (0x107AC730 + r*0x54)
RA_COSTS = 0x1079D868        # int[9]: per-register cost the chooser compared
RA_OPTFLAG = 0x107AC0B4      # bit 23 of the optimisation word: loop weights and some size checks
REGS = 0x107AC730
REG_NAMES = {1: "eax", 2: "ecx", 3: "edx", 4: "ebx", 5: "esp", 6: "ebp", 7: "esi", 8: "edi"}
ORDER = (1, 2, 3, 7, 8, 4, 6)   # 0x107A09E8: eax ecx edx esi edi ebx ebp

KIND = {3: "var", 4: "temp", 5: "param", 0xD: "const"}   # operand kind at +4
REG_NUMBERS = {v: k for k, v in REG_NAMES.items()}
FORCEABLE = ("eax", "ecx", "edx", "ebx", "esi", "edi", "ebp")
RA_WORKLIST = 0x1079D864     # head of the candidates not yet popped, linked through +0x14

# priorities (sub_10724B25, fastcall; its frame: [esp+0x24] the block's weight w, [esp+0x28] the block). At the end of
# each block it adds w*K*(the candidate's reference costs in the block, +0x18) to +0x0C of every candidate referenced
# there and subtracts w*K from every candidate live through it without a reference; esi = w*K, eax = the candidate.
PRIO_ENTRY = 0x10724B25
PRIO_REFD = 0x1072540E       # a candidate of the block's referenced list (+0x10 still null)
PRIO_LIVE_REFD = 0x1072542D  # a live candidate with a reference in the block (bit 0x10 of +6)
PRIO_LIVE = 0x1072545B       # a live candidate without one: sub [eax+0xC], esi
PRIO_RETURNS = (0x1072FC35, 0x1072FD67)   # the driver's two calls of sub_10724B25 return here, before the sort
TUPLE_LINE = 0x10            # a tuple's line, counted from the function's definition line (1)


# --- forcing: the pure parts (tools/tests/test_c2regs.py) -------------------------------------------------------------

class Force:
    """One --force: the candidate `key` (a source name or a kind word), its pop rank (None: every candidate of the
    key) and the register asked."""

    def __init__(self, key, rank, reg, why=""):
        self.key, self.rank, self.reg, self.why = key, rank, reg, why

    def spec(self):
        return "%s%s=%s" % (self.key, "" if self.rank is None else "#%d" % self.rank, self.reg)

    def matches(self, key, rank):
        return key == self.key and (self.rank is None or self.rank == rank)

    def __eq__(self, other):
        return isinstance(other, Force) and (self.key, self.rank, self.reg) == (other.key, other.rank, other.reg)

    def __repr__(self):
        return "Force(%s)" % self.spec()


FORCE_SPEC = re.compile(r"([A-Za-z_$@?][\w$@?:~]*)(?:#(\d+))?=([a-z]+)")


def parse_force(spec):
    """'count#2=esi' -> Force('count', 2, 'esi'); 'this=edi' -> every candidate named this. Raises ValueError."""
    m = FORCE_SPEC.fullmatch(spec.strip())
    if not m:
        raise ValueError("--force takes NAME[#RANK]=REG (count#2=esi, this=edi, const#1=ebx), got %r" % spec)
    key, rank, reg = m.group(1), m.group(2), m.group(3)
    if reg not in FORCEABLE:
        raise ValueError("--force %s: %s is not a register the allocator gives (%s)" % (spec, reg, " ".join(FORCEABLE)))
    if rank is not None and int(rank) < 1:
        raise ValueError("--force %s: ranks count from 1" % spec)
    return Force(key, int(rank) if rank is not None else None, reg)


def candidate_key(name, kind):
    """The key a candidate is forced by: its source name, else its kind word."""
    return name or KIND.get(kind, "kind%d" % kind)


def refusal(reg, original, current, spill, holders=(), rebuilt=False):
    """None when `reg` can be forced on a candidate whose allowed set was `original` at the allocator's first pop and
    is `current` at its own pop (register names), else the reason. `holders`: candidates already given `reg`;
    `rebuilt`: the candidate's set is another set object than at the first pop (C2 replaced it after it emptied)."""
    if spill < 1:
        return "left in memory (spill cost %d < 1): the allocator gives it no register" % spill
    if reg in current:
        return None
    if rebuilt:
        return "%s is not in its allowed set, rebuilt during allocation (%s; %s at the start)" % (
            reg, ",".join(current) or "-", ",".join(original) or "-")
    if reg not in original:
        return "%s is not in its allowed set (%s)" % (reg, ",".join(original) or "-")
    return "%s was taken by an interfering candidate that popped earlier%s" % (
        reg, (" (" + ", ".join(holders) + ")") if holders else "")


VALUE_NAME = re.compile(r"[A-Za-z_]\w*")


def forces_from_pairs(pairs, candidates):
    """Force list for --force-retail. `pairs`: [(our register, framemap's value name, retail's register)];
    `candidates`: the unforced run's [{key, rank, reg}]. A plain name or `this` forces every candidate of that name
    in our register, `constant N` every constant there; an unnamed value (a source line's text, a reload) is skipped.
    Returns (forces, notes)."""
    forces, notes, seen = [], [], set()
    for ours, name, retail in pairs:
        if name.startswith("constant "):
            key = "const"
        elif VALUE_NAME.fullmatch(name):
            key = name
        else:
            notes.append("%s in %s: unnamed value, not forced" % (name, ours))
            continue
        hit = [c for c in candidates if c["key"] == key and c.get("reg") == ours]
        if not hit:
            notes.append("%s in %s: no candidate %s holds %s in the unforced run" % (name, ours, key, ours))
            continue
        for c in hit:
            if (c["key"], c["rank"]) in seen:
                continue
            seen.add((c["key"], c["rank"]))
            forces.append(Force(c["key"], c["rank"], retail, why="%s: ours %s, retail %s" % (name, ours, retail)))
    return forces, notes


def set_members(ctx, setp, limit=64):
    """Members of a C2 bit set: a list of 32-bit chunks {base, next, bits}."""
    out = []
    if not setp:
        return out
    chunk = ctx.u32(setp)
    while chunk and len(out) < limit:
        base, nxt, bits = struct.unpack("<III", ctx.read(chunk, 12))
        for i in range(32):
            if bits & (1 << i):
                out.append(base + i)
        chunk = nxt
    return out


def source_name(ctx, op, raw=False):
    """The source name of the local or parameter a register candidate's operand stands for, else None.

    The operand's +0 points at the symbol record the front end gave the variable (null for the back end's own
    temporaries: induction variables, common subexpressions). That record's +0x18 is its name as the back end spells
    it (sub_10742388: '_' before a C name of an automatic, '$' or '@' for other kinds); its +0x0C is the frame offset
    and +0x10 the size. The names are there without /Zi or /Z7."""
    try:
        rec = ctx.u32(op)
        name = ctx.cstr(ctx.u32(rec + 0x18)) if rec else None
    except OSError:
        return None
    if name and not raw and name[0] in "_$@" and len(name) > 1:
        name = name[1:]
    return name or None


def narrow(ctx, setp, reg):
    """Write C2's bit set at setp so it holds the one register number `reg` (the chunk of base 0 gets the bit, any
    other chunk none). Returns the (address, bytes) written."""
    chunk = ctx.u32(setp)
    writes = []
    while chunk:
        base, nxt = struct.unpack("<II", ctx.read(chunk, 8))
        writes.append((chunk + 8, struct.pack("<I", (1 << reg) if base == 0 else 0)))
        chunk = nxt
    return writes


def extend(tracer, want, forces=(), shifts=()):
    """Add the register trace to `tracer`; with `forces` ([Force]), narrow the named candidates' allowed sets.
    The candidates of the traced function are recorded in tracer.candidates: [{key, rank, id, prio, spill, allowed,
    original, reg, forced, refused}] in pop order."""
    base_install = tracer.install
    tracer.candidates = []
    tracer.forces = list(forces)

    def rel(a):
        return a - C2_BASE + tracer.base

    def cand_info(ctx, c):
        op = ctx.u32(c)
        cid = ctx.u32(c + 0x1C)
        if not op:
            return "#%d" % cid, "cand", None
        kind = ctx.u8(op + 4)
        label = "%s #%d" % (KIND.get(kind, "kind%d" % kind), cid)
        name = None if kind == 0xD else source_name(ctx, op, raw=tracer.raw)
        key = candidate_key(source_name(ctx, op) if kind != 0xD else None, kind)
        return ("%s (%s)" % (name, label) if name else label), key, cid

    def allowed_of(ctx, c):
        return [REG_NAMES[r] for r in set_members(ctx, ctx.u32(c + 0x20)) if r in REG_NAMES]

    state = {"pending": None, "original": {}, "ranks": {}, "first": True, "by_addr": {}}

    def on_driver(dbg, ctx):
        if tracer.active:
            state.update(original={}, ranks={}, first=True, by_addr={})
            tracer.say("")
            tracer.say("registers of %s  (global allocator; loop weights %s)"
                       % (tracer.fn, "on" if ctx.u32(rel(RA_OPTFLAG)) else "off: every block weighs 1"))

    def snapshot(ctx, c):
        """At the first pop no register is given yet: each candidate's set (by id: a record can be re-queued) and the
        set object it sits in. C2 replaces the set object of a candidate whose set empties (sub_10733230, 0x107332CE)."""
        n, p = 0, c
        while p and n < 100000:
            state["original"][ctx.u32(p + 0x1C)] = (ctx.u32(p + 0x20), allowed_of(ctx, p))
            p = ctx.u32(rel(RA_WORKLIST)) if p == c else ctx.u32(p + 0x14)
            n += 1

    def on_pop(dbg, ctx):
        if not tracer.active:
            return
        c = ctx.esi
        if state["first"]:
            snapshot(ctx, c)
            state["first"] = False
        allowed = allowed_of(ctx, c)
        label, key, cid = cand_info(ctx, c)
        rank = state["ranks"][key] = state["ranks"].get(key, 0) + 1
        rec = {"key": key, "rank": rank, "id": cid, "label": label, "prio": ctx.s32(c + 0xC),
               "spill": ctx.s32(c + 0x3C), "refs": ctx.s32(c + 0x24), "allowed": allowed,
               "original": state["original"].get(cid, (None, allowed))[1], "reg": None, "forced": None,
               "refused": None, "lastdef": ctx.u32(c + 0x40), "pass": len(tracer.prio["passes"]) - 1}
        rebuilt = cid in state["original"] and state["original"][cid][0] != ctx.u32(c + 0x20)
        tracer.candidates.append(rec)
        state["by_addr"][c] = rec
        state["pending"] = c
        if tracer.raw:
            sym = ctx.u32(c)
            tracer.say("    cand " + ctx.read(c, 0x44).hex())
            tracer.say("    sym  " + (ctx.read(sym, 0x40).hex() if sym else "-"))
        tracer.say("  %-28s prio %6d  spill %5d  refs %3d  last-def %5d  allowed %s"
                   % (label, rec["prio"], rec["spill"], rec["refs"], ctx.u32(c + 0x40), ",".join(allowed) or "-"))
        force = next((f for f in tracer.forces if f.matches(key, rank)), None)
        if force is None:
            return
        holders = ["%s#%d" % (r["key"], r["rank"]) for r in tracer.candidates if r["reg"] == force.reg]
        why = refusal(force.reg, rec["original"], allowed, rec["spill"], holders, rebuilt)
        if why:
            rec["refused"] = "%s#%d=%s: %s" % (key, rank, force.reg, why)
            tracer.say("  %28s force %s#%d=%s refused: %s" % ("", key, rank, force.reg, why))
            return
        for addr, data in narrow(ctx, ctx.u32(c + 0x20), REG_NUMBERS[force.reg]):
            dbg.write(addr, data)
        rec["forced"] = force.reg
        tracer.say("  %28s force %s#%d=%s: allowed narrowed to %s" % ("", key, rank, force.reg, force.reg))

    def on_memory(dbg, ctx):
        if tracer.active:
            rec = state["by_addr"].get(state["pending"])
            if rec is not None:
                rec["reg"] = "memory"
            tracer.say("  %28s -> memory" % "")

    def on_chosen(dbg, ctx):
        if not tracer.active:
            return
        c = ctx.esi
        r = (ctx.u32(c + 0x10) - rel(REGS)) // 0x54
        name = REG_NAMES.get(r, "r%d" % r)
        rec = state["by_addr"].get(c)
        if rec is not None:
            rec["reg"] = name
            if rec["forced"] and rec["forced"] != name:
                rec["refused"] = "%s#%d=%s: the chooser gave %s" % (rec["key"], rec["rank"], rec["forced"], name)
        costs = struct.unpack("<9i", ctx.read(rel(RA_COSTS), 36))
        if rec is not None:
            rec["costs"] = {REG_NAMES[x]: costs[x] for x in ORDER}
        shown = " ".join("%s:%d" % (REG_NAMES[x], costs[x]) for x in ORDER if costs[x])
        tracer.say("  %28s -> %s%s" % ("", name, ("   (costs " + shown + ")") if shown else ""))

    # priorities: each block's contribution to each candidate (sub_10724B25), per pass (the driver runs it again after
    # a candidate goes to memory, 0x1072FDE4), and --prio shifts written after it returns, before the sort
    tracer.prio = {"passes": [], "shifted": []}
    tracer.shifts = dict(shifts)        # candidate id -> priority added after sub_10724B25

    def current():
        return tracer.prio["passes"][-1] if tracer.prio["passes"] else None

    def on_prio_entry(dbg, ctx):
        if tracer.active:
            tracer.prio["passes"].append({"blocks": [], "contrib": {}, "before": {}, "ptr": {}, "known": {},
                                          "refs": {}})

    def block_of(ctx, ps):
        blk = ctx.u32(ctx.esp + 0x28)
        if blk not in ps["known"]:
            lines, t, end, n = set(), ctx.u32(blk + 0x1C), ctx.u32(blk + 0x20), 0
            while t and t != end and n < 2000:
                lines.add(ctx.u32(t + TUPLE_LINE))
                t, n = ctx.u32(t), n + 1
            ps["known"][blk] = len(ps["blocks"])
            ps["blocks"].append({"n": len(ps["blocks"]) + 1, "w": ctx.u32(ctx.esp + 0x24),
                                 "depth": ctx.u8(blk + 0x6E), "K": None,
                                 "lines": sorted(x for x in lines if 0 < x < 100000)})
        return ps["blocks"][ps["known"][blk]]

    def on_contrib(kind):
        def handler(dbg, ctx):
            ps = current()
            if not tracer.active or ps is None:
                return
            c, wk = ctx.eax, ctx.esi
            b = block_of(ctx, ps)
            b["K"] = wk // b["w"] if b["w"] else None
            cid = ctx.u32(c + 0x1C)
            ps["before"].setdefault(cid, ctx.s32(c + 0xC))
            refs = ctx.s32(c + 0x24)
            prev = ps["refs"].get(cid, 0)
            ps["refs"][cid] = refs
            cost = ctx.s32(c + 0x18) if kind != "live" else None
            delta = wk * cost if cost is not None else -wk
            ps["ptr"][cid] = c
            ps["contrib"].setdefault(cid, []).append(
                {"block": b["n"], "cost": cost, "refs": refs - prev, "delta": delta})
        return handler

    def on_prio_return(dbg, ctx):
        ps = current()
        if not tracer.active or not tracer.shifts or ps is None:
            return
        for cid, n in tracer.shifts.items():
            c = ps["ptr"].get(cid)
            if c is None or ps["before"].get(cid):     # a priority carried over from a pass already shifted
                continue
            p = ctx.s32(c + 0xC)
            dbg.write(c + 0xC, struct.pack("<i", p + n))
            tracer.prio["shifted"].append((cid, p, p + n))

    def install(dbg, base):
        base_install(dbg, base)
        if "regs" in want:
            dbg.add(rel(RA_DRIVER), on_driver)
            dbg.add(rel(RA_POP), on_pop)
            dbg.add(rel(RA_MEMORY), on_memory)
            dbg.add(rel(RA_CHOSEN), on_chosen)
            dbg.add(rel(PRIO_ENTRY), on_prio_entry)
            dbg.add(rel(PRIO_REFD), on_contrib("ref"))
            dbg.add(rel(PRIO_LIVE_REFD), on_contrib("ref"))
            dbg.add(rel(PRIO_LIVE), on_contrib("live"))
            for a in PRIO_RETURNS:
                dbg.add(rel(a), on_prio_return)

    tracer.install = install
    return tracer


# --- forced compiles: inertia, scores and the verdict (c2trace --force / --force-retail) -----------------------------

def same_object(a, b):
    """Two COFF objects equal byte for byte, the header's TimeDateStamp (bytes 4..8) aside."""
    return len(a) == len(b) and a[:4] == b[:4] and a[8:] == b[8:]


def candidate_sequence(cands):
    """What identifies the candidates across compiles: key, rank, priority and spill cost, in pop order."""
    return [(c["key"], c["rank"], c["prio"], c["spill"]) for c in cands]


def verdict(base, forced, refused):
    """The reading of a forced compile. base/forced: {score, exact, bytes}. 'exact' (forcing alone closes it: a
    global-allocation wall), 'better' (another wall remains), 'unchanged' (the same bytes: not the global
    allocator's choice), 'same score' / 'worse' (the bytes moved, no closer); 'force-refused' when a force was refused
    and nothing turned exact."""
    if forced["exact"]:
        return "exact"
    if refused:
        return "force-refused"
    if forced["bytes"] == base["bytes"]:
        return "unchanged"
    if forced["score"] > base["score"]:
        return "better"
    return "worse" if forced["score"] < base["score"] else "same score"


def framemap_pairs(regs):
    """framemap's callee-saved table ({(our reg, value name): {"retail": Counter(retail reg: votes)}}) as
    [(our reg, name, retail reg)], each value paired with the retail register most of its aligned instructions use
    among those the allocator gives (an aligned push or esp-relative operand votes esp, which no candidate gets)."""
    out = []
    for (reg, name), g in regs.items():
        votes = {r: n for r, n in (g.get("retail") or {}).items() if r in FORCEABLE}
        if votes:
            best = max(sorted(votes), key=lambda r: votes[r])
            out.append((reg, name, best))
    return out


def function_code(obj_bytes, entry):
    """(code, relocations, start) of an annotated function in an object, else None."""
    import coff
    import decomp
    c = coff.Coff(obj_bytes)
    s, _ = decomp.find_symbol(c, entry)
    if s is None:
        return None
    sec = c.section(s.section)
    start, end = c.function_extent(s)
    code = sec.data[start:end]
    while code and code[-1] in (0x90, 0xCC):
        code = code[:-1]
    return code, [r for r in sec.relocs if start <= r[0] < end], start


_scorers = {}


def match_scorer(entry):
    """One tools/trial.py MatchScorer per function and run: `decomp.py match`'s status and score for an object (the
    units load once, about 7 s)."""
    import trial
    if entry.addr not in _scorers:
        _scorers[entry.addr] = trial.MatchScorer(entry.addr)
    return _scorers[entry.addr]


def scored(obj_bytes, entry, img, match=True):
    """{score, exact, status, masked, masked_exact, bytes, wall} of the function in an object against retail.
    score, exact and status are `decomp.py match`'s for that object (tools/trial.py's MatchScorer: the padding and
    the resolved relocation targets count, so `exact` is match's MATCH); masked and masked_exact are the fast
    comparison with relocation fields zeroed on both sides and the padding stripped, on another scale, whose exact
    verdict can hide a wrong call target, a wrong copy of a datum or the fill. match=False, or a scorer that can't
    load, leaves the masked numbers in score and exact (status None). walls.py's class when it isn't exact."""
    import coff
    import decomp
    import trial
    import walls
    got = function_code(obj_bytes, entry)
    if got is None:
        return None
    code, relocs, start = got
    retail = img.read(entry.addr, len(code)) or b""
    ours, theirs = trial.masked(code, relocs, start, retail)
    masked_exact = ours == theirs
    masked = 100.0 if masked_exact else min(99.9, trial.nav_score(ours, retail, entry.addr))
    out = {"score": masked, "exact": masked_exact, "status": None, "masked": masked, "masked_exact": masked_exact,
           "bytes": ours, "wall": None, "residue": ("none", [])}
    row = match_scorer(entry).row(coff.Coff(obj_bytes)) if match else None
    if row is not None:
        out.update(score=row["score"], exact=row["status"] == "MATCH", status=row["status"])
    if not masked_exact:
        # ours is unrelocated: each relocated call stands for one of retail's calls (walls.py pairs them by count)
        unresolved = {entry.addr + off - start: "reloc" for off, _, _ in relocs}
        wide = img.read(entry.addr, 4 * len(code) + 256) or retail
        out["wall"] = "%s (%s)" % walls.classify(
            walls.instructions(decomp.disasm_sized, code, entry.addr, unresolved),
            walls.instructions(decomp.disasm_sized, wide, entry.addr))
        out["residue"] = residue(trial.normalised(decomp.disasm(ours, entry.addr)),
                                 trial.normalised(decomp.disasm(theirs, entry.addr)))
    return out


def run_forced(addr, fname, unit, compile_trace, forces=(), retail=False, say=print):
    """Compile the unit unforced twice (the inertia and identity checks), work out the forces (given, or from
    framemap's pairs with retail=True), compile forced, and score both against retail. compile_trace(forces, obj,
    quiet, decorated) -> (tracer, rc) is c2trace's compile under the debugger, tracing the function of that
    decorated name. Returns the record written to
    build/c2trace/<unit>--<name>.force.json."""
    import ctxscan
    import decomp
    import funcsource
    import pe
    _, path, entry = ctxscan.find_entry(addr)
    if entry is None:
        raise SystemExit("no FUNCTION annotation for 0x%X" % addr)
    out_dir = decomp.BUILD / "c2dbg"
    out_dir.mkdir(parents=True, exist_ok=True)
    stem = unit.replace("/", "_")
    gated = decomp.BUILD / "obj" / (unit + ".obj")
    forces, pairs, notes = list(forces), [], []
    with funcsource.CheckoutLock():
        if retail:
            import framemap
            fm = framemap.analyse("0x%X" % addr)     # recompiles build/obj's object, as match does
            pairs = framemap_pairs(fm.regs)
        else:
            _, obj, err = decomp.compile_unit(unit, path, decomp.BUILD / "obj")
            if obj is None:
                raise SystemExit("the unit doesn't compile: %s" % err)
        gated_bytes = gated.read_bytes()
    import coff
    sym, err = decomp.find_symbol(coff.Coff(gated_bytes), entry)
    if sym is None:
        raise SystemExit("0x%X: %s" % (addr, err))
    raw = sym.name      # the decorated name picks one function out of overloads with the same undecorated name
    record = {"addr": "0x%X" % addr, "function": fname, "unit": unit, "mode": "retail" if retail else "given"}

    t1, rc1 = compile_trace([], out_dir / (stem + ".base.obj"), True, raw)
    t2, rc2 = compile_trace([], out_dir / (stem + ".base2.obj"), True, raw)
    base_bytes = (out_dir / (stem + ".base.obj")).read_bytes() if rc1 == 0 else b""
    inert = rc1 == 0 and same_object(base_bytes, gated_bytes)
    stable = rc2 == 0 and candidate_sequence(t1.candidates) == candidate_sequence(t2.candidates)
    say("inertia: the unforced object under build/c2dbg/ %s build/obj's (timestamp aside)"
        % ("equals" if inert else "DIFFERS FROM"))
    say("identity: candidate names and ranks %s across two unforced compiles (%d candidates)"
        % ("stable" if stable else "NOT STABLE", len(t1.candidates)))
    record.update(inert=inert, stable=stable,
                  candidates=[{k: c[k] for k in ("key", "rank", "prio", "spill", "reg")} for c in t1.candidates])
    if not t1.candidates:
        say("no register candidates recorded for %s: is the name right?" % fname)
    if not inert or not stable:
        say("refusing to report scores: the forced compile would not be comparable")
        record["verdict"] = "check failed"
        return save_force_record(unit, fname, record, say)

    if retail:
        forces, notes = forces_from_pairs(pairs, t1.candidates)
        record["pairs"] = [list(p) for p in pairs]
        say("")
        say("framemap pairs (our register, value, retail's register):")
        for p in pairs:
            say("  %-4s %-40s -> %s" % (p[0], p[1][:40], p[2]))
        for n in notes:
            say("  note: " + n)
    record["forces"] = [f.spec() for f in forces]
    record["notes"] = notes
    if not forces:
        say("nothing to force")
        record["verdict"] = "nothing to force"
        return save_force_record(unit, fname, record, say)
    say("forces: " + " ".join(f.spec() for f in forces))
    changing = [x for x in forces if any(x.matches(c["key"], c["rank"]) and c["reg"] != x.reg for c in t1.candidates)]
    if not changing:
        img = pe.Image(decomp.target_image())
        b = scored(gated_bytes, entry, img)
        say("residue of the unforced compile: %s" % residue_text(b["residue"]))
        say("verdict: agrees (every forced candidate already has that register unforced)")
        record.update(verdict="agrees", base_score=b["score"], residue=list(b["residue"]))
        return save_force_record(unit, fname, record, say)

    tf, rcf = compile_trace(forces, out_dir / (stem + ".force.obj"), False, raw)
    if rcf != 0:
        say("the forced compile failed (cl exited with %d)" % rcf)
        record["verdict"] = "compile failed"
        return save_force_record(unit, fname, record, say)
    img = pe.Image(decomp.target_image())
    b = scored(gated_bytes, entry, img)
    f = scored((out_dir / (stem + ".force.obj")).read_bytes(), entry, img)
    refused = [c["refused"] for c in tf.candidates if c["refused"]]
    refused += ["%s: no such candidate popped" % x.spec() for x in forces
                if not any(x.matches(c["key"], c["rank"]) for c in tf.candidates)]
    moved = candidate_sequence(tf.candidates) != candidate_sequence(t1.candidates)
    v = verdict(b, f, refused)
    say("")
    for r in refused:
        say("refused: " + r)
    if moved:
        say("note: the forced compile popped another candidate sequence than the unforced one")
    say("score: unforced %.1f, forced %.1f%s%s" % (b["score"], f["score"], scale_note(b, f),
                                                    "  EXACT (match: MATCH; a lead: the forced registers aren't source)"
                                                    if f["exact"] else masked_note(f)))
    if f["wall"]:
        say("wall after forcing: " + f["wall"])
    say("residue: unforced %s; forced %s" % (residue_text(b["residue"]), residue_text(f["residue"])))
    say("verdict: " + v)
    record.update(base_score=b["score"], forced_score=f["score"], forced_exact=f["exact"], wall=f["wall"],
                  refused=refused, sequence_moved=moved, verdict=v, residue=list(b["residue"]),
                  forced_residue=list(f["residue"]),
                  forced=[{k: c[k] for k in ("key", "rank", "reg", "forced", "refused")} for c in tf.candidates
                          if c["forced"] or c["refused"]])
    return save_force_record(unit, fname, record, say)


# --- why retail: the pop order retail's registers need, its priority gaps, and what in the source is worth them -------
#
# The pure parts (tools/tests/test_c2regs.py): retail's registers to pop-order constraints, the gaps, the shifts that
# satisfy them, and the per-block moves. The rule behind the constraints: the chooser takes the first free register of
# the order table (eax ecx edx esi edi ebx ebp) when no preference weighs in, so of two interfering candidates that can
# both have both registers, the one retail gives the earlier register popped first.

def order_index(reg):
    return ORDER.index(REG_NUMBERS[reg]) if reg in REG_NUMBERS and REG_NUMBERS[reg] in ORDER else None


def beats(x, y):
    """x pops before y: a higher priority, or an equal one with a later last write (+0x40)."""
    return x["prio"] > y["prio"] or (x["prio"] == y["prio"] and x["lastdef"] > y["lastdef"])


def gap(x, y):
    """What x's priority must gain (or y's lose) for x to pop before y; 0 when it already does. An equal priority
    suffices when x's last write is later."""
    if beats(x, y):
        return 0
    return y["prio"] - x["prio"] + (0 if x["lastdef"] > y["lastdef"] else 1)


def name_of(c):
    return "%s#%d" % (c["key"], c["rank"])


def required_orders(cands, target, prio_at=None):
    """[(x, y)]: x must pop before y for retail's registers, where it doesn't now. `cands`: the unforced run's
    candidates in pop order ({key, rank, prio, lastdef, original, reg}); `target`: {"key#rank": retail register} for
    the candidates retail gives another register. A pair counts when one of the two is in `target`, their retail
    registers differ, each could have had the other's (both in both first-pop allowed sets), they held different
    registers unforced (two candidates in one register don't interfere), y's chooser costs (unforced) don't put x's
    register above y's, and no candidate popped before y holds x's register in retail (y couldn't have had it then). `prio_at(c, pass)`:
    c's priority in the pass y popped in (the driver reprioritises after a spill); default c's popped priority."""
    out = []
    for i, y in enumerate(cands):
        for x in cands[i + 1:]:
            if name_of(x) not in target and name_of(y) not in target:
                continue
            tx, ty = target.get(name_of(x), x.get("reg")), target.get(name_of(y), y.get("reg"))
            ix, iy = order_index(tx), order_index(ty)
            if ix is None or iy is None or tx == ty:
                continue
            if tx not in y.get("original", ()) or ty not in x.get("original", ()):
                continue
            yc = y.get("costs") or {}
            if yc.get(tx, 0) > yc.get(ty, 0):
                continue    # the chooser's costs keep y off tx even when it is free
            if x.get("reg") and x.get("reg") == y.get("reg"):
                continue    # one register held both unforced: they don't interfere, so their order doesn't matter
            if any(target.get(name_of(z), z.get("reg")) == tx and z.get("reg") != y.get("reg") for z in cands[:i]):
                continue    # an earlier candidate holds tx in retail too: y couldn't have had it either
            xv = dict(x, prio=prio_at(x, y.get("pass")) if prio_at else x["prio"])
            if ix < iy and not beats(xv, y):
                out.append((xv, y))
    return out


def unnamed_targets(pairs, cands, target):
    """{"key#rank": retail register} for framemap's values no candidate is named after (a reload, a source line's
    text, an inline's result the back end keeps as its own variable): when every such pair of our register R points
    at one retail register, no pair naming a candidate is in R, and the candidates not yet in `target` that hold R
    all go there."""
    keys = {c["key"] for c in cands}
    held = {(c["key"], c.get("reg")) for c in cands}
    def names_candidate(name, ours):
        key = "const" if name.startswith("constant ") else name if VALUE_NAME.fullmatch(name) else None
        return key in keys and (key, ours) in held
    named = {ours for ours, name, _ in pairs if names_candidate(name, ours)}
    wanted = {}
    for ours, name, retail in pairs:
        if ours in named:
            continue
        wanted.setdefault(ours, set()).add(retail)
    out = {}
    for ours, regs in wanted.items():
        if len(regs) != 1 or ours in regs:
            continue
        for c in cands:
            if c.get("reg") == ours and name_of(c) not in target:
                out[name_of(c)] = next(iter(regs))
    return out


def plan_shifts(orders, limit=64):
    """{"key#rank": added priority}: the smallest raises, applied in turn, that make each x of `orders` pop before
    its y (the priorities the pairs carry; the other candidates keep theirs)."""
    shift = {}
    for _ in range(limit):
        moved = False
        for x, y in orders:
            nx, ny = name_of(x), name_of(y)
            g = gap({"prio": x["prio"] + shift.get(nx, 0), "lastdef": x["lastdef"]},
                    {"prio": y["prio"] + shift.get(ny, 0), "lastdef": y["lastdef"]})
            if g:
                shift[nx] = shift.get(nx, 0) + g
                moved = True
        if not moved:
            break
    return shift


def pass_views(passes):
    """Per pass of sub_10724B25: {blocks: {n: block}, contrib: {id: {block n: entry}}, prio: {id: priority}}, the
    priority being the value before the pass plus the blocks' contributions."""
    out = []
    for ps in passes:
        contrib = {cid: by_block(es) for cid, es in ps["contrib"].items()}
        out.append({"blocks": {b["n"]: b for b in ps["blocks"]}, "contrib": contrib,
                    "prio": {cid: ps["before"].get(cid, 0) + sum(e["delta"] for e in c.values())
                             for cid, c in contrib.items()}})
    return out


def block_effect(entry):
    """A candidate's factor in a block's w*K: its reference costs, -1 live through it without one, 0 absent."""
    if entry is None:
        return 0
    return entry["cost"] if entry["cost"] is not None else -1


def moves(blocks, cx, cy, need):
    """Single source changes worth at least `need` to x's priority minus y's, smallest first: [(worth, text)].
    `blocks`: {n: {w, K, lines}}; cx/cy: {block n: contribution entry} of x and y. A variable reference costs 2
    (sub_10725751): one more in a block where the candidate is referenced adds 2*w*K, in a block it only crosses
    3*w*K (the crossing's -w*K goes too, and K grows by one: more still); a block crossed without a reference costs
    w*K; K is the number of candidates referenced in the block, so one more candidate referenced there changes x - y
    by w*(x's factor - y's factor)."""
    out = []
    for n, b in sorted(blocks.items()):
        w, k = b["w"], b["K"] or 0
        ex, ey = cx.get(n), cy.get(n)
        if ex is None and ey is None:
            continue
        wk = w * k
        if ex is not None:
            out.append((3 * wk if ex["cost"] is None else 2 * wk, "x: one more reference in block %d" % n))
        if ey is not None:
            if ey["cost"] is None:
                out.append((wk, "y: not live through block %d (a shorter live range)" % n))
            elif ey["refs"] > 1:
                out.append((2 * wk, "y: one reference fewer in block %d" % n))
            else:
                out.append((wk * ey["cost"] + wk, "y: no reference in block %d (only crossing it)" % n))
        d = w * (block_effect(ex) - block_effect(ey))
        if d:
            out.append((abs(d), "one %s candidate referenced in block %d (K %d -> %d)" % (
                "more" if d > 0 else "fewer", n, k, k + (1 if d > 0 else -1))))
    return sorted((m for m in out if m[0] >= need), key=lambda m: (m[0], m[1]))


def line_span(lines, def_line):
    """A block's source lines from its tuples' relative lines (1 = the definition line)."""
    if not lines or not def_line:
        return "-"
    lo, hi = def_line + min(lines) - 1, def_line + max(lines) - 1
    return "%d" % lo if lo == hi else "%d-%d" % (lo, hi)


def contribution_table(blocks, cx, cy, xname, yname, def_line):
    """Lines: per block where x or y counts, its lines, w, K and each one's contribution."""
    def cell(e):
        if e is None:
            return "-"
        if e["cost"] is None:
            return "%+d live" % e["delta"]
        return "%+d (%d ref%s, cost %d)" % (e["delta"], e["refs"], "" if e["refs"] == 1 else "s", e["cost"])
    rows = ["  %-6s %-9s %3s %3s  %-24s %-24s" % ("block", "lines", "w", "K", xname[:24], yname[:24])]
    for n, b in sorted(blocks.items()):
        ex, ey = cx.get(n), cy.get(n)
        if ex is None and ey is None:
            continue
        rows.append("  %-6d %-9s %3d %3s  %-24s %-24s" % (n, line_span(b["lines"], def_line), b["w"],
                                                          b["K"] if b["K"] is not None else "?", cell(ex), cell(ey)))
    return rows


def by_block(entries):
    """A candidate's contribution entries summed per block (a candidate is met once per block in practice)."""
    out = {}
    for e in entries:
        o = out.get(e["block"])
        if o is None:
            out[e["block"]] = dict(e)
        else:
            o["delta"] += e["delta"]
            o["refs"] += e["refs"]
            if e["cost"] is not None:
                o["cost"] = (o["cost"] or 0) + e["cost"]
    return out


PRIO_SPEC = re.compile(r"([A-Za-z_$@?][\w$@?:~]*)#(\d+)=([+-]\d+)")


def parse_prio(spec):
    """'name_#1=+2' -> ('name_#1', 2): a priority added to that candidate after sub_10724B25. Raises ValueError."""
    m = PRIO_SPEC.fullmatch(spec.strip())
    if not m:
        raise ValueError("--prio takes NAME#RANK=+N or -N (name_#1=+2, this#1=-3), got %r" % spec)
    return "%s#%s" % (m.group(1), m.group(2)), int(m.group(3))


def definition_line(entry):
    """The 1-based line of the definition under a FUNCTION annotation (its return-type line)."""
    from pathlib import Path
    lines = Path(entry.path).read_text(encoding="utf-8", errors="replace").splitlines()
    i = entry.line
    while i < len(lines) and lines[i].lstrip().startswith("//"):
        i += 1
    return i + 1


def print_order(say, x, y, target, view, def_line, limit=8):
    """One constraint: the gap, both candidates' blocks, and the single changes worth the gap. Returns its record."""
    g = gap(x, y)
    say("")
    say("%s must pop before %s (retail: %s, %s): gap %d (priority %d vs %d, last write %d vs %d: %s)"
        % (name_of(x), name_of(y), target.get(name_of(x), x["reg"]), target.get(name_of(y), y["reg"]), g,
           x["prio"], y["prio"], x["lastdef"], y["lastdef"],
           "a tie is enough" if x["lastdef"] > y["lastdef"] else "a tie goes to " + name_of(y)))
    ps = view[y.get("pass", 0)]
    blocks, contrib = ps["blocks"], ps["contrib"]
    if len(view) > 1:
        say("  (pass %d of %d: the priorities of the pass %s popped in)" % (y.get("pass", 0) + 1, len(view), name_of(y)))
    cx, cy = contrib.get(x["id"], {}), contrib.get(y["id"], {})
    for row in contribution_table(blocks, cx, cy, name_of(x), name_of(y), def_line):
        say(row)
    ms = moves(blocks, cx, cy, g)
    say("  single changes worth %d or more to %s - %s:" % (g, name_of(x), name_of(y)))
    shown = []
    for worth, text in ms[:limit]:
        text = text.replace("x:", name_of(x) + ":").replace("y:", name_of(y) + ":")
        b = blocks[int(re.search(r"block (\d+)", text).group(1))]
        text = "%s (lines %s)" % (text, line_span(b["lines"], def_line))
        say("    %+4d  %s" % (worth, text))
        shown.append([worth, text])
    if not ms:
        say("    none in the blocks either one counts in")
    return {"x": name_of(x), "y": name_of(y), "gap": g, "moves": shown}


def run_why(addr, fname, unit, compile_trace, prio=(), say=print):
    """--why-retail (prio empty) or --prio: compile unforced with each block's priority contributions recorded, work
    out the pop order retail's callee-saved registers need (framemap's pairs) and the gaps, print what in the source
    is worth them, then compile with the priorities shifted (planned, or the --prio ones) and score that against
    retail. Returns the record written to build/c2trace/<unit>--<name>.why.force.json."""
    import coff
    import ctxscan
    import decomp
    import framemap
    import funcsource
    import pe
    _, path, entry = ctxscan.find_entry(addr)
    if entry is None:
        raise SystemExit("no FUNCTION annotation for 0x%X" % addr)
    out_dir = decomp.BUILD / "c2dbg"
    out_dir.mkdir(parents=True, exist_ok=True)
    stem = unit.replace("/", "_")
    with funcsource.CheckoutLock():
        fm = framemap.analyse("0x%X" % addr)     # recompiles build/obj's object, as match does
        pairs = framemap_pairs(fm.regs)
        gated_bytes = (decomp.BUILD / "obj" / (unit + ".obj")).read_bytes()
    sym, err = decomp.find_symbol(coff.Coff(gated_bytes), entry)
    if sym is None:
        raise SystemExit("0x%X: %s" % (addr, err))
    raw = sym.name
    def_line = definition_line(entry)
    record = {"addr": "0x%X" % addr, "function": fname, "unit": unit, "mode": "prio" if prio else "why"}
    tag = (fname or "all") + ".why"

    t1, rc1 = compile_trace([], out_dir / (stem + ".base.obj"), True, raw)
    base_bytes = (out_dir / (stem + ".base.obj")).read_bytes() if rc1 == 0 else b""
    inert = rc1 == 0 and same_object(base_bytes, gated_bytes)
    say("inertia: the unforced object under build/c2dbg/ %s build/obj's (timestamp aside)"
        % ("equals" if inert else "DIFFERS FROM"))
    if not inert:
        record["verdict"] = "check failed"
        return save_force_record(unit, tag, record, say)
    cands = [c for c in t1.candidates if c["reg"] != "memory"]
    view = pass_views(t1.prio["passes"])
    off = sorted({name_of(c) for c in cands if view and view[c["pass"]]["prio"].get(c["id"]) != c["prio"]})
    say("priorities: %d pass(es) of sub_10724B25 (%s blocks); the block sums give every priority%s"
        % (len(view), "+".join(str(len(v["blocks"])) for v in view),
           "" if not off else " but those of " + ", ".join(off)))
    say("pop order unforced (priority, last write, register):")
    for c in cands:
        say("  %-22s %5d %5d  %s" % (name_of(c), c["prio"], c["lastdef"], c["reg"]))

    if prio:
        shifts = dict(prio)
    else:
        forces, notes = forces_from_pairs(pairs, t1.candidates)
        target = {}
        for f in forces:
            n = "%s#%d" % (f.key, f.rank)
            if any(name_of(c) == n and c["reg"] != f.reg for c in cands):
                target[n] = f.reg
        for n, reg in unnamed_targets(pairs, cands, target).items():
            target[n] = reg
            notes.append("%s: in our register of values framemap names no candidate after, taken to go to %s" % (n, reg))
        record["target"] = target
        say("")
        say("retail's registers: " + (" ".join("%s=%s" % kv for kv in sorted(target.items())) or "agree"))
        for n in notes:
            say("  note: " + n)
        orders = required_orders(cands, target, lambda c, p: view[p]["prio"].get(c["id"], c["prio"]))
        record["orders"] = [print_order(say, x, y, target, view, def_line) for x, y in orders]
        if not orders:
            say("no pop-order constraint follows from retail's registers")
        shifts = plan_shifts(orders)
    record["shifts"] = shifts
    if not shifts:
        record["verdict"] = "nothing to shift"
        return save_force_record(unit, tag, record, say)
    ids = {}
    for name, n in shifts.items():
        c = next((c for c in t1.candidates if name_of(c) == name), None)
        if c is None:
            raise SystemExit("--prio %s: no such candidate popped" % name)
        ids[c["id"]] = n
    say("")
    say("shifted compile: " + " ".join("%s%+d" % kv for kv in sorted(shifts.items())))
    ts, rcs = compile_trace([], out_dir / (stem + ".prio.obj"), True, raw, ids)
    if rcs != 0:
        record["verdict"] = "compile failed"
        return save_force_record(unit, tag, record, say)
    img = pe.Image(decomp.target_image())
    b = scored(gated_bytes, entry, img)
    f = scored((out_dir / (stem + ".prio.obj")).read_bytes(), entry, img)
    for c in ts.candidates:
        old = next((o for o in t1.candidates if name_of(o) == name_of(c)), None)
        if old is not None and old["reg"] != c["reg"]:
            say("  %-22s %s -> %s" % (name_of(c), old["reg"], c["reg"]))
    if f["exact"]:
        v = "exact"
    elif f["bytes"] == b["bytes"]:
        v = "unchanged"
    else:
        v = "better" if f["score"] > b["score"] else "worse" if f["score"] < b["score"] else "same score"
    say("score: unforced %.1f, shifted %.1f%s%s" % (b["score"], f["score"], scale_note(b, f),
                                                     "  EXACT (match: MATCH; a lead: the shifted priorities aren't "
                                                     "source)" if f["exact"] else masked_note(f)))
    if f["wall"]:
        say("wall after shifting: " + f["wall"])
    say("verdict: " + v)
    record.update(base_score=b["score"], shifted_score=f["score"], verdict=v)
    return save_force_record(unit, tag, record, say)


def scale_note(b, f):
    """Which scale the scores are on, with the masked pair beside match's."""
    if b.get("status") is None or f.get("status") is None:
        return " (masked: match's scorer unavailable)"
    return " (as decomp.py match scores them; masked %.1f, %.1f)" % (b["masked"], f["masked"])


def masked_note(f):
    """Why a compile exact under the mask isn't exact by match's comparison."""
    if f.get("masked_exact") and not f["exact"]:
        return "  masked-exact, but match says %s: a call target, a datum's copy or the fill differs" % f["status"]
    return ""


def residue_text(r):
    kind, pairs = r
    return kind + (" (" + ", ".join("ours %s, retail %s" % p for p in pairs) + ")" if pairs else "")


def save_force_record(unit, fname, record, say=print):
    import json
    import decomp
    d = decomp.BUILD / "c2trace"
    d.mkdir(parents=True, exist_ok=True)
    p = d / ("%s--%s.force.json" % (re.sub(r"[^\w.-]+", "_", unit), re.sub(r"[^\w.-]+", "_", fname or "all")))
    p.write_text(json.dumps(record, indent=1), encoding="utf-8")
    say("recorded: %s" % p.relative_to(decomp.ROOT).as_posix())
    return record


REGISTER_WORD = re.compile(r"\b(?:e?[abcd]x|[abcd][lh]|e?[sd]i|e?[sb]p)\b")
WIDE = {"al": "eax", "ah": "eax", "ax": "eax", "bl": "ebx", "bh": "ebx", "bx": "ebx", "cl": "ecx", "ch": "ecx",
        "cx": "ecx", "dl": "edx", "dh": "edx", "dx": "edx", "si": "esi", "di": "edi", "bp": "ebp", "sp": "esp"}


TWO_REGISTERS = re.compile(r"\[(e[a-z]{2}) \+ (e[a-z]{2})( [+-] 0x[0-9a-f]+| [+-] \d+)?\]")


def address_order(x):
    """An instruction with the two registers of a [base + index] address in a fixed order."""
    return TWO_REGISTERS.sub(lambda m: "[%s + %s%s]" % (min(m.group(1), m.group(2)), max(m.group(1), m.group(2)),
                                                        m.group(3) or ""), x)


def residue(ours, retail):
    """What still differs between two instruction lists ["mnemonic operands"]: 'none'; 'address order' (equal once
    the two registers of each [base + index] address are put in one order: code selection, docs/c2-backend.md "Base
    and index"); 'registers only' (equal once the registers are masked), with the (ours, retail) register pairs of the
    differing lines; 'order only' (the same instructions in another order: the schedule); 'order and registers'; or
    'instructions'."""
    if ours == retail:
        return "none", []
    if [address_order(x) for x in ours] == [address_order(x) for x in retail]:
        return "address order", []
    mo = [REGISTER_WORD.sub("R", x) for x in ours]
    mr = [REGISTER_WORD.sub("R", x) for x in retail]
    if mo == mr:
        pairs = set()
        for a, b in zip(ours, retail):
            if a != b:
                for x, y in zip(REGISTER_WORD.findall(a), REGISTER_WORD.findall(b)):
                    if x != y:
                        pairs.add((WIDE.get(x, x), WIDE.get(y, y)))
        return "registers only", sorted(pairs)
    if sorted(ours) == sorted(retail):
        return "order only", []
    if sorted(mo) == sorted(mr):
        return "order and registers", []
    return "instructions", []
