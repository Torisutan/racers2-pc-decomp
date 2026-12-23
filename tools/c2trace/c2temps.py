"""Expression-temporary register decoders for tools/c2trace.py --temps (VC6 SP5 C2.DLL 8966): see docs/c2-backend.md,
"Temporaries".

After the global allocation (color.c) has given registers to the candidates it keeps, regasg.c gives one to every
expression temporary left, in one forward walk over the function's tuples (driver sub_107336F4):

- sub_107336F4 empties the register map (0x1079D6EC, one occupant per register 0..8), makes eight empty conflict
  sets (0x1079D6CC.., one per register 1..8: the temporaries that may not take it), builds them (sub_10738C8A and
  sub_107392C7 under the global optimiser, else sub_10751166), sets the rotation cursor (0x1079D710) to the start of
  the order table (0x107ADFF4: eax ecx edx esi edi ebx ebp), then walks every instruction tuple (+9 bit 0) of the
  function in order: sub_107384C2 on its sources, then sub_1073855D on its destinations. The map and the cursor are
  not touched again by the walk: no block boundary resets either.
- sub_107384C2 (sources): a register operand of a temporary is rewritten to the register holding it and the register
  is freed unless the same tuple writes the temporary again (sub_107235BA): a temporary lives from its definition to
  its one use. A globally allocated candidate's register is freed in the map at its use.
- sub_1073855D (destinations): a temporary not in the map yet is given a register by sub_1073C97C (RegAssign); a
  globally allocated candidate's register is marked occupied by it.
- sub_1073C97C (ecx the operand, edx the tuple; the temporary is the operand's +0x18 record: +0x1C its id, +0x2C its
  preference): the preference (set by sub_10738C8A, or here from a `mov t, reg` or a `lea t, [reg]`/`[reg+disp]`)
  if that register is free and the temporary isn't in its conflict set; then, under /O2 (0x107AC0B4), the rotation
  over eax ecx edx from the cursor, the cursor then set after the register taken; then first fit over the table;
  then sub_10767FA8 (move another temporary's register), sub_10768205 (under the global optimiser, one destination
  only); then an eviction (sub_1076860C, sub_1076839F / sub_1076925B) or a spill (sub_1078BA26).
- sub_10738C8A (conflicts): per block, backwards from its live-out registers (block +0x28); a temporary is live from
  its use back to its definition; at a global register's definition (or a call's clobber set, a destination operand
  of kind 10, or a hard register written) every live temporary joins that register's set; at a global register's
  use that isn't live yet, likewise. A one-byte temporary joins ebp's, esi's and edi's sets. The preference: a
  temporary used by `mov reg, t` (a register destination) prefers that register; one defined by `mov t, reg` prefers
  the source register (the definition is met last, so it wins).

This module traces each pick: the temporary, its tuple, the map and the conflicts it saw, its preference, the cursor
before and after, the path taken and the register; and predicts the pick from that state by the rules above, so a
disagreement between the reading and the compiler shows up per pick.
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

C2_BASE = 0x10700000
DRIVER = 0x107336F4        # fastcall(fn): regasg's driver
SOURCES = 0x107384C2       # fastcall(tuple): sources (frees)
DESTS = 0x1073855D         # fastcall(tuple): destinations (picks)
ASSIGN = 0x1073C97C        # fastcall(operand, tuple) -> register record
SET_REG = 0x1073CC74       # fastcall(reg, temp): the map takes the temporary
FALLBACKS = {0x10767FA8: "move", 0x10768205: "hoist", 0x1076860C: "evict-search", 0x1076925B: "evict",
             0x1078BA26: "spill"}
MAP = 0x1079D6EC           # occupant *[9]
CONFLICTS = 0x1079D6C8     # set *[9] (index 1..8 used)
CURSOR = 0x1079D710        # u32 *: an entry of TABLE
TABLE = 0x107ADFF4         # u32[]: register numbers, 0-terminated
OPT_ROTATE = 0x107AC0B4    # /O2 (the rotation)
OPT_GLOBAL = 0x107AC058    # the global optimiser (sub_10768205 is tried)
REGS = 0x107AC730          # register records, 0x54 bytes each (+4 kind 1, +8 the full register, +0x1C its number)
MNEMONICS = 0x107A5A90     # char *[]: the machine opcode's name (index = tuple opcode)
# the split pass (after regasg, under the global optimiser and /O2): a read-modify instruction's memory operand
# becomes a load into a free register (`add [m], r` -> `mov x, [m]; add x, r; mov [m], x`)
SPLIT = 0x107337EC         # fastcall(fn)
SPLIT_BLOCK = 0x1073385C   # each block: the cursor is set to the table's last index
SPLIT_PICK = 0x1073A0FD    # fastcall(live set, byte) -> register number
SPLIT_PICK_SITES = {0x10733A7C: "op", 0x10733B52: "byte"}   # return addresses
SPLIT_DO = 0x1073C419      # fastcall(tuple, operand; register, 1 = a destination)
SPLIT_CURSOR = 0x107AC2DC  # u32: index into TABLE
SPLIT_LEN = 0x107AC2E0     # u32: the table's length
OP_FLAGS = 0x107A0494      # u32[opcode]: 0x400 = the split pass picks a register for it
UNLINK = 0x1070211E        # fastcall(tuple): a tuple leaves the list (a later pass removed it)
REJOIN = 0x1073E113        # fastcall(fn): after the schedule, a split whose pieces stayed together is undone

REG_NAMES = {0: "-", 1: "eax", 2: "ecx", 3: "edx", 4: "ebx", 5: "esp", 6: "ebp", 7: "esi", 8: "edi",
             9: "ax", 10: "cx", 11: "dx", 12: "bx", 13: "sp", 14: "bp", 15: "si", 16: "di",
             17: "al", 18: "cl", 19: "dl", 20: "bl", 21: "ah", 22: "ch", 23: "dh", 24: "bh"}
FULL = {9: 1, 10: 2, 11: 3, 12: 4, 13: 5, 14: 6, 15: 7, 16: 8, 17: 1, 18: 2, 19: 3, 20: 4, 21: 1, 22: 2, 23: 3,
        24: 4}


def predict(st):
    """The register sub_1073C97C gives from the state it saw, by the rules as read: (path, register, cursor index
    after). st: pref (register number or 0), busy {reg: occupant}, conf {reg: bool}, table [regs], cursor index,
    rotate (bool)."""
    table, busy, conf = st["table"], st["busy"], st["conf"]

    def free(r):
        return not busy.get(r) and not conf.get(r)

    p = st["pref"]
    if p and free(p):
        return "pref", p, st["cursor"]
    if st["rotate"]:
        start = i = st["cursor"]
        while True:
            if i >= len(table) or not (1 <= table[i] <= 3):
                i = 0
                if start == 0:
                    break
            r = table[i]
            i += 1
            if free(r):
                if i >= len(table) or not (1 <= table[i] <= 3):
                    i = 0
                return "rotation", r, i
            if i == start:
                break
    for r in table:
        if free(r):
            return "first-fit", r, st["cursor"]
    return "fallback", None, st["cursor"]


def predict_split(st):
    """The register sub_1073A0FD gives: (round, register, cursor after). st: table, length, cursor, used {reg},
    live {reg}, byte. Round 0 from the entry after the cursor round to it (the cursor's own entry not examined),
    registers already used in the function only; round 1 from the table's start to the cursor, any register; round
    2 first fit over the table. A one-byte pick takes eax..ebx only."""
    table, n, c = st["table"], st["length"], st["cursor"]

    def ok(r, any_reg):
        return r and (any_reg or r in st["used"]) and (not st["byte"] or r < 5) and r not in st["live"]

    for rnd in (0, 1):
        i = 0 if rnd else (0 if c + 1 >= n else c + 1)
        while i != c:
            r = table[i] if i < len(table) else 0
            if ok(r, rnd == 1):
                return rnd, r, i
            i = 0 if i + 1 >= n else i + 1
    for i, r in enumerate(table):
        if (not st["byte"] or r <= 4) and r not in st["live"]:
            return 2, r, i
    return 2, 0, c


def extend(tracer, want):
    base_install = tracer.install

    def rel(a):
        return a - C2_BASE + tracer.base

    st = {"pass": None, "tuple": None, "index": 0, "pending": None, "fallback": [], "texts": {}}
    tracer.temps = []          # one record per regasg pass: {"fn", "table", "picks": [...]}

    def reg_of(ctx, rec):
        if not rec:
            return None
        lo = rel(REGS)
        if lo <= rec < lo + 0x54 * 25 and (rec - lo) % 0x54 == 0:
            return (rec - lo) // 0x54
        return None

    def mnemonic(ctx, op):
        try:
            if 0 <= op < 0x144:
                s = ctx.cstr(ctx.u32(rel(MNEMONICS) + 4 * op), 24)
                if s:
                    return s
        except OSError:
            pass
        return "op%x" % op

    def sym_name(ctx, s):
        try:
            n = ctx.cstr(ctx.u32(s + 0x18), 60)
        except OSError:
            return None
        if n and n.isprintable():
            return n[1:] if n[0] in "_$" and len(n) > 1 and not tracer.raw else n
        return None

    def var_name(ctx, v):
        try:
            s = ctx.u32(v)
            return sym_name(ctx, s) if s else None
        except OSError:
            return None

    def storage(ctx, s):
        r = reg_of(ctx, s)
        if r is not None:
            return REG_NAMES.get(r, "r%d" % r)
        try:
            return "t%d" % ctx.u32(s + 0x1C)
        except OSError:
            return "t?"

    def operand(ctx, p):
        kind = ctx.u8(p + 8)
        if kind == 1:
            return storage(ctx, ctx.u32(p + 0x18))
        if kind == 2:
            # a variable in memory: +4 its kind (3 local, 4 temporary, 5 parameter; anything else static storage,
            # printed with a "g:" prefix)
            v = ctx.u32(p + 0x14)
            n = var_name(ctx, v) if v else None
            k = ctx.u8(v + 4) if v else 0
            return "[%s%s]" % ("" if k in (3, 4, 5) else "g:", n or "var#%d" % (ctx.u32(v + 0x1C) if v else 0))
        if kind in (5, 6):
            parts = []
            base, index = ctx.u32(p + 0x28), ctx.u32(p + 0x2C)
            symp = ctx.u32(p + 0x20)
            if symp:
                parts.append(sym_name(ctx, symp) or "sym")
            if base:
                parts.append(storage(ctx, ctx.u32(base + 0x18)))
            if index:
                scale = 1 << (ctx.u8(p + 0x10) & 0xF)
                parts.append(storage(ctx, ctx.u32(index + 0x18)) + ("*%d" % scale if scale > 1 else ""))
            disp = ctx.s32(p + 0x24)
            t = "+".join(parts)
            if disp or not t:
                t += ("%+#x" % disp) if t else "%#x" % disp
            return "[%s]" % t
        if kind == 3:
            v = ctx.u32(p + 0x14)
            n = sym_name(ctx, v) if v else None
            return "&%s" % (n or "addr")
        if kind == 7:
            return "%#x" % ctx.u32(p + 0x18)
        if kind == 10:
            return "{clobber}"
        return "k%d" % kind

    def operands(ctx, p):
        out = []
        n = 0
        while p and n < 8:
            n += 1
            if ctx.u16(p + 10) != 0x8000:     # the flags operand
                out.append(operand(ctx, p))
            p = ctx.u32(p)
        return out

    def text(ctx, t):
        try:
            m = mnemonic(ctx, ctx.u32(t + 4))
            dst = operands(ctx, ctx.u32(t + 0x1C))
            src = operands(ctx, ctx.u32(t + 0x18))
            return ("%s %s <- %s" % (m, ",".join(dst), ",".join(src))).strip()
        except OSError:
            return "(tuple unreadable)"

    def reg_set(ctx, rid):
        """{reg: bool}: whether temporary rid is in each register's conflict set (sub_1070251D)."""
        out = {}
        for r in range(1, 9):
            try:
                head = ctx.u32(ctx.u32(rel(CONFLICTS) + 4 * r))
            except OSError:
                continue
            node, hit, guard = head, False, 0
            while node and guard < 10000:
                guard += 1
                b = ctx.u32(node)
                if (rid & ~31) <= b:
                    if b == (rid & ~31):
                        hit = bool(ctx.u32(node + 8) >> (rid & 31) & 1)
                    break
                node = ctx.u32(node + 4)
            out[r] = hit
        return out

    def busy_map(ctx):
        out = {}
        for r in range(1, 9):
            occ = ctx.u32(rel(MAP) + 4 * r)
            if occ:
                k = ctx.u8(occ + 4)
                try:
                    out[r] = "t%d" % ctx.u32(occ + 0x1C) if k != 3 else (var_name(ctx, occ) or "var")
                except OSError:
                    out[r] = "?"
        return out

    def table(ctx):
        out = []
        for i in range(12):
            r = ctx.u32(rel(TABLE) + 4 * i)
            if not r:
                break
            out.append(r)
        return out

    def cursor_index(ctx):
        return (ctx.u32(rel(CURSOR)) - rel(TABLE)) // 4

    def on_driver(dbg, ctx):
        if not tracer.active:
            return
        st["pass"] = {"fn": tracer.fn, "raw": getattr(tracer, "fn_raw", None), "picks": [], "table": None,
                      "rotate": bool(ctx.u32(rel(OPT_ROTATE))), "global": bool(ctx.u32(rel(OPT_GLOBAL)))}
        st["index"] = 0
        st["pending"] = None
        st["phase"] = None
        fn_rec = ctx.ecx
        tracer.temps.append(st["pass"])
        p = st["pass"]

        if getattr(tracer, "temps_dump", False):
            p["entry_dump"] = walk(ctx, ctx.ecx)

        def done(dbg, rctx):
            if getattr(tracer, "temps_dump", False):
                p["exit_dump"] = walk(rctx, fn_rec)
            # the tuples now carry registers: the picks' instructions as the allocator left them
            for pk in p["picks"]:
                try:
                    pk["after"] = text(rctx, pk["tuple"])
                except OSError:
                    pk["after"] = None
            report(p)
        ctx.on_return(done)

    def walk(ctx, fn):
        """[(index, text)]: every instruction tuple of the function, in the driver's order."""
        out = []
        t = ctx.u32(ctx.u32(ctx.u32(fn + 8)) + 0x1C)
        i = 0
        while t and len(out) < 20000:
            if ctx.u8(t + 9) & 1:
                i += 1
                out.append((i, text(ctx, t)))
            t = ctx.u32(t)
        return out

    def on_sources(dbg, ctx):
        if not tracer.active or st["pass"] is None:
            return
        st["index"] += 1
        st["tuple"] = ctx.ecx

    def on_assign(dbg, ctx):
        if not tracer.active or st["pass"] is None:
            return
        p = st["pass"]
        if p["table"] is None:
            p["table"] = table(ctx)
        if st["pending"] is not None:
            st["pending"]["note"] = "no return seen (restarted)"
            st["pending"] = None
        opnd, tup = ctx.ecx, ctx.edx
        temp = ctx.u32(opnd + 0x18)
        rid = ctx.u32(temp + 0x1C)
        pref = ctx.u32(temp + 0x2C)
        pk = {"n": len(p["picks"]) + 1, "index": st["index"], "tuple": tup, "temp": rid,
              "size": ctx.u16(opnd + 10) & 0xFFF, "text": text(ctx, tup),
              "pref_in": ctx.u32(pref + 0x1C) if pref else 0, "busy": busy_map(ctx), "conf": reg_set(ctx, rid),
              "cursor": cursor_index(ctx), "fallbacks": []}
        p["picks"].append(pk)
        st["pending"] = pk

        def ret(dbg, rctx):
            r = reg_of(rctx, rctx.eax)
            pk["reg"] = r
            pref2 = rctx.u32(temp + 0x2C)
            pk["pref"] = rctx.u32(pref2 + 0x1C) if pref2 else 0
            pk["cursor_after"] = cursor_index(rctx)
            model = {"pref": pk["pref"], "busy": {k: 1 for k in pk["busy"]}, "conf": pk["conf"],
                     "table": p["table"], "cursor": pk["cursor"], "rotate": p["rotate"]}
            path, preg, pcur = predict(model)
            pk["path"] = path if not pk["fallbacks"] else "+".join(pk["fallbacks"])
            pk["predicted"] = (path, preg, pcur)
            pk["agrees"] = (preg == r and pcur == pk["cursor_after"]) if path != "fallback" else bool(pk["fallbacks"])
            st["pending"] = None
        ctx.on_return(ret)

    def on_fallback(name):
        def h(dbg, ctx):
            if tracer.active and st["pending"] is not None:
                st["pending"]["fallbacks"].append(name)
        return h

    def regname(r):
        return REG_NAMES.get(r, "-") if r is not None else "?"

    def report(p):
        tbl = p["table"] or []
        if p.get("exit_dump"):
            before = dict(p.get("entry_dump") or [])
            tracer.say("")
            tracer.say("tuples of %s (before -> after the temporaries' pass)" % p["fn"])
            for i, t in p["exit_dump"]:
                b = before.get(i)
                tracer.say("  @%-4d %s%s" % (i, t, "" if b == t else "      (was %s)" % b))
        tracer.say("")
        tracer.say("temporaries of %s  (order %s; rotation %s)" % (
            p["fn"], " ".join(regname(r) for r in tbl), "on (/O2)" if p["rotate"] else "off"))
        for pk in p["picks"]:
            busy = " ".join("%s=%s" % (regname(r), o) for r, o in sorted(pk["busy"].items()))
            conf = " ".join(regname(r) for r, c in sorted(pk["conf"].items()) if c)
            cur = tbl[pk["cursor"]] if 0 <= pk["cursor"] < len(tbl) else 0
            cur2 = tbl[pk.get("cursor_after", -1)] if 0 <= pk.get("cursor_after", -1) < len(tbl) else 0
            mark = "" if pk.get("agrees") else "   MODEL DISAGREES (predicted %s %s)" % (
                pk["predicted"][0], regname(pk["predicted"][1])) if "predicted" in pk else "   (no return)"
            tracer.say("  #%-3d @%-4d t%-4d %-4s %-11s cursor %s->%s  pref %-4s conflicts [%s]  busy [%s]%s" % (
                pk["n"], pk["index"], pk["temp"], regname(pk.get("reg")), pk.get("path", "?"), regname(cur),
                regname(cur2), regname(pk.get("pref")) if pk.get("pref") else "-", conf, busy, mark))
            tracer.say("        %s" % (pk.get("after") or pk["text"]))

    def set_bits(ctx, head_ptr):
        out = set()
        node, guard = ctx.u32(head_ptr), 0
        while node and guard < 1000:
            guard += 1
            b, w = ctx.u32(node), ctx.u32(node + 8)
            out |= {b + k for k in range(32) if w >> k & 1}
            node = ctx.u32(node + 4)
        return out

    def on_unlink(dbg, ctx):
        if not tracer.active or st["pass"] is None:
            return
        caller = ctx.u32(ctx.esp) - tracer.base + C2_BASE
        st["pass"].setdefault("unlinked", []).append((ctx.ecx, text(ctx, ctx.ecx), caller, st.get("phase")))

    def on_rejoin(dbg, ctx):
        if tracer.active and st["pass"] is not None:
            st["phase"] = "rejoin"
            gone = {t for t, _, _, _ in st["pass"].get("unlinked") or []}
            for pk in st["pass"]["picks"]:
                if pk["tuple"] not in gone:
                    pk["late"] = text(ctx, pk["tuple"])
            ctx.on_return(lambda dbg, rctx: st.update(phase=None))

    def on_split(dbg, ctx):
        if not tracer.active or st["pass"] is None:
            return
        p = st["pass"]
        p["split"] = []
        p["blocks"] = 0
        ctx.on_return(lambda dbg, rctx: report_split(p))

    def on_split_block(dbg, ctx):
        if tracer.active and st["pass"] is not None and "split" in st["pass"]:
            st["pass"]["blocks"] += 1

    def on_split_pick(dbg, ctx):
        if not tracer.active or st["pass"] is None or "split" not in st["pass"]:
            return
        p = st["pass"]
        site = SPLIT_PICK_SITES.get(ctx.u32(ctx.esp) - tracer.base + C2_BASE, "?")
        tup = ctx.ebp if site == "op" else ctx.u32(ctx.esp + 4 + 0x10)
        used = {r for r in range(1, 9) if ctx.u8(rel(REGS) + 0x54 * r + 5) & 0x10}
        pk = {"block": p["blocks"], "site": site, "tuple": tup, "text": text(ctx, tup) if site == "op" else "",
              "live": set_bits(ctx, ctx.ecx) & set(range(1, 9)), "byte": ctx.edx, "used": used,
              "cursor": ctx.u32(rel(SPLIT_CURSOR)), "length": ctx.u32(rel(SPLIT_LEN)), "split": None}
        p["split"].append(pk)

        def ret(dbg, rctx):
            pk["reg"] = rctx.eax
            pk["cursor_after"] = rctx.u32(rel(SPLIT_CURSOR))
            rnd, r, c = predict_split(dict(pk, table=p["table"] or table(rctx)))
            pk["round"] = rnd
            pk["agrees"] = r == pk["reg"] and (c == pk["cursor_after"] or not r)
            pk["predicted"] = (rnd, r, c)
        ctx.on_return(ret)

    def on_split_do(dbg, ctx):
        if not tracer.active or st["pass"] is None or not st["pass"].get("split"):
            return
        pk = st["pass"]["split"][-1]
        pk["split"] = ("dest " if ctx.arg(1) else "src ") + operand(ctx, ctx.edx)
        pk["split_reg"] = ctx.arg(0)

    def report_split(p):
        tbl = p["table"] or []
        tracer.say("")
        tracer.say("split pass of %s (sub_107337EC: blocks walked backwards; per block the cursor restarts after "
                   "the table's end)" % p["fn"])
        last = None
        for k, pk in enumerate(p["split"], 1):
            if pk["block"] != last:
                tracer.say("  block %d" % pk["block"])
                last = pk["block"]
            cur = tbl[pk["cursor"]] if pk["cursor"] < len(tbl) else 0
            cur2 = tbl[pk["cursor_after"]] if pk.get("cursor_after", 99) < len(tbl) else 0
            mark = "" if pk.get("agrees") else "   MODEL DISAGREES (predicted round %d %s)" % (
                pk["predicted"][0], regname(pk["predicted"][1])) if "predicted" in pk else "   (no return)"
            what = ("splits %s" % pk["split"]) if pk["split"] else "no operand split (the cursor moved anyway)"
            tracer.say("  ^%-3d %-4s round %s  cursor %s->%s  live [%s]  unused [%s]%s  %s%s" % (
                k, regname(pk.get("reg")), pk.get("round", "?"), regname(cur), regname(cur2),
                " ".join(regname(r) for r in sorted(pk["live"])),
                " ".join(regname(r) for r in tbl if r not in pk["used"]), " byte" if pk["byte"] else "", what, mark))
            if pk["text"]:
                tracer.say("        %s" % pk["text"])

    def install(dbg, base):
        base_install(dbg, base)
        dbg.add(rel(UNLINK), on_unlink)
        dbg.add(rel(REJOIN), on_rejoin)
        dbg.add(rel(SPLIT), on_split)
        dbg.add(rel(SPLIT_BLOCK), on_split_block)
        dbg.add(rel(SPLIT_PICK), on_split_pick)
        dbg.add(rel(SPLIT_DO), on_split_do)
        dbg.add(rel(DRIVER), on_driver)
        dbg.add(rel(SOURCES), on_sources)
        dbg.add(rel(ASSIGN), on_assign)
        for a, n in FALLBACKS.items():
            dbg.add(rel(a), on_fallback(n))

    tracer.install = install
    return tracer


# --- validation: the trace against the compiled code ---------------------------------------------------------------
import re  # noqa: E402

_MEM = re.compile(r"\[([^\]]*)\]")


def _mem_shape(text, frame_regs=("esp",)):
    """A memory operand's shape for lining up: 'stack' for a frame slot, (base, disp) for a register base, 'abs'
    for a global."""
    inner = text.strip()
    parts = [p.strip() for p in re.split(r"\+|(?=-)", inner.replace(" ", "")) if p.strip()]
    regs = [p for p in parts if re.fullmatch(r"e?[a-d]x|e?[sd]i|e?[sb]p|[a-d][lh]", p) or "*" in p]
    disp = 0
    for p in parts:
        if re.fullmatch(r"-?0x[0-9a-fA-F]+|-?\d+", p):
            disp += int(p, 0)
    if not regs:
        if inner.startswith("g:"):
            return "abs"
        if re.fullmatch(r"[A-Za-z_?@$][\w?@$:<>~]*|var#\d+", inner) and not inner.startswith("0x"):
            return "stack"     # a named local, parameter or temporary: a frame slot
        return "abs"
    if regs[0] in frame_regs and len(regs) == 1:
        return "stack"
    return (tuple(sorted(regs)), disp)


_FULLNAME = {"al": "eax", "ah": "eax", "ax": "eax", "cl": "ecx", "ch": "ecx", "cx": "ecx", "dl": "edx", "dh": "edx",
             "dx": "edx", "bl": "ebx", "bh": "ebx", "bx": "ebx", "si": "esi", "di": "edi", "bp": "ebp"}


def _full(r):
    return _FULLNAME.get(r, r)


def _key_from_trace(mnem, reg, src):
    reg = _full(reg)
    if mnem == "lea" and (src or "").startswith("&"):
        return (mnem, reg, "stack")        # a frame slot's address
    m = _MEM.search(src or "")
    return (mnem, reg, _mem_shape(m.group(1)) if m else None)


def _key_from_asm(mnem, ops, frame_regs):
    parts = [p.strip() for p in ops.split(",")]
    if not parts or not parts[0]:
        return None
    dst = _full(parts[0])
    m = _MEM.search(ops)
    return (mnem, dst, _mem_shape(m.group(1), frame_regs) if m else None)


def expected_keys(p):
    """[(what, key)]: the instructions the traced picks should leave in the code: a temporary's defining
    instruction (mnemonic, its register, its memory operand's shape) and a split's load."""
    out = []
    for pk in p["picks"]:
        if pk.get("reg") is None:
            continue
        after = pk.get("after") or ""
        m = re.match(r"(\S+) (\S*) <- (.*)$", after)
        if not m:
            continue
        mnem, dst, src = m.groups()
        reg = dst.split(",")[0]
        if mnem in ("mov", "lea", "movzx", "movsx"):
            out.append(("t%d" % pk["temp"], _key_from_trace(mnem, reg, src), pk))
    for k, pk in enumerate(p.get("split") or [], 1):
        if pk.get("split") and pk.get("split_reg"):
            reg = REG_NAMES.get(pk["split_reg"], "?")
            m = _MEM.search(pk["split"])
            out.append(("^%d" % k, ("mov", reg, _mem_shape(m.group(1)) if m else None), pk))
    return out


def line_up(p, ins):
    """Each expected instruction found in the compiled function (a multiset match): (found, missing)."""
    frame_regs = ("esp",)
    if len(ins) > 2 and ins[0][1] == "push" and ins[0][2] == "ebp" and ins[1][1] == "mov" and ins[1][2] == "ebp, esp":
        frame_regs = ("esp", "ebp")
    pool = {}
    for _, mn, ops in ins:
        k = _key_from_asm(mn, ops.replace("dword ptr ", "").replace("byte ptr ", "").replace("word ptr ", ""),
                          frame_regs)
        if k:
            pool[k] = pool.get(k, 0) + 1
    shapes = set()
    for _, mn, ops in ins:
        o = ops.replace("dword ptr ", "").replace("byte ptr ", "").replace("word ptr ", "")
        mm = _MEM.search(o)
        if mm:
            shapes.add((mn, _mem_shape(mm.group(1), frame_regs)))

    def kept_memory(pk):
        mm = _MEM.search(pk["text"])
        return bool(mm) and (pk["text"].split()[0], _mem_shape(mm.group(1))) in shapes

    allkeys = dict(pool)
    found, missing, removed = [], [], []
    unlinked = {}
    for t, txt, caller, phase in p.get("unlinked") or []:
        unlinked.setdefault(t, (txt, caller, phase))
    rejoined = {}
    for t, txt, caller, phase in p.get("unlinked") or []:
        m = re.match(r"mov (\S+) <- (\[[^\]]*\])", txt)
        if phase == "rejoin" and m:
            k = ("mov", m.group(1), _mem_shape(m.group(2)[1:-1]))
            rejoined[k] = rejoined.get(k, 0) + 1
    for what, key, pk in expected_keys(p):
        if pool.get(key):
            pool[key] -= 1
            found.append((what, key))
        elif what.startswith("^") and rejoined.get(key):
            rejoined[key] -= 1
            removed.append((what, key, "rejoined after the schedule (sub_1073E113)"))
        elif what.startswith("t") and pk["tuple"] in unlinked:
            txt, caller, phase = unlinked[pk["tuple"]]
            removed.append((what, key, "removed by the pass calling from %#x (%s)" % (caller, txt)))
        elif what.startswith("t") and pk.get("late") and pk["late"] != pk.get("after"):
            removed.append((what, key, "rewritten after regasg: %s" % pk["late"]))
        elif what.startswith("^") and kept_memory(pk):
            removed.append((what, key, "undone: the code keeps the memory operand (%s)" % pk["text"]))
        else:
            # another register at the same load would contradict the trace; none at all is a later rewrite the
            # line-up doesn't follow (a load merged with an equal one, a copy turned into x87 moves)
            other = sorted(k[1] for k in allkeys if k[0] == key[0] and k[2] == key[2] and k[1] != key[1])
            same = allkeys.get(key, 0)
            # a load forwarded from the register an earlier instruction left the value in (`mov eax, edx`)
            pk["forwarded"] = allkeys.get(("mov", key[1], None), 0) > 0
            pk["contradicted"] = bool(other) and not same and key[2] not in ("stack", "abs", None) and                 not pk["forwarded"]
            missing.append((what, key, pk))
    return found, missing, removed


def allkeys_has(ins, key):
    for _, mn, ops in ins:
        k = _key_from_asm(mn, ops.replace("dword ptr ", "").replace("byte ptr ", "").replace("word ptr ", ""),
                          ("esp",))
        if k == key:
            return True
    return False


def validate(addrs, verbose=False):
    import io
    import c2trace
    import c2regs
    import ctxscan
    import decomp
    import vc6
    by_unit = {}
    for a in addrs:
        unit, _, entry = ctxscan.find_entry(a)
        if unit is None:
            print("0x%X: no annotation" % a)
            continue
        by_unit.setdefault(unit, []).append((a, entry))
    totals = {"picks": 0, "model": 0, "split": 0, "split_model": 0, "expected": 0, "found": 0, "functions": 0}
    failures = []
    for unit, items in sorted(by_unit.items()):
        names = {}
        for a, entry in items:
            names[entry.name if hasattr(entry, "name") else None] = a
        objpath = c2trace.OUT / (unit.replace("/", "_") + ".validate.obj")
        cmd = c2trace.build_command(unit, obj=objpath)
        out = io.StringIO()
        raws = {}
        for a, entry in items:
            raws[a] = getattr(entry, "symbol", None) or getattr(entry, "decorated", None)
        tracer = c2trace.InlineTracer(lambda raw, n: True, {"temps"}, out=out)
        tracer = extend(tracer, {"temps"})
        if objpath.exists():
            objpath.unlink()
        dbg = c2trace.c2dbg.Debugger(cmd, env=vc6.env(), cwd=str(objpath.parent))
        dbg.on_module("c2.dll", lambda base: tracer.install(dbg, base))
        dbg.run()
        obj = objpath.read_bytes()
        import coff
        c = coff.Coff(obj)
        for a, entry in items:
            sym, _ = decomp.find_symbol(c, entry)
            fc = c2regs.function_code(obj, entry)
            if sym is None or fc is None:
                print("0x%X: not in the object" % a)
                continue
            raw = sym.name
            passes = [p for p in tracer.temps if p.get("raw") == raw]
            if not passes:
                print("0x%X %s: no regasg pass traced" % (a, raw))
                continue
            p = passes[-1]
            code, _, _ = fc
            ins = decomp.disasm(code, a)
            found, missing, removed = line_up(p, ins)
            nm = sum(1 for pk in p["picks"] if pk.get("agrees"))
            sp = [pk for pk in p.get("split") or []]
            ns = sum(1 for pk in sp if pk.get("agrees"))
            totals["functions"] += 1
            totals["picks"] += len(p["picks"])
            totals["model"] += nm
            totals["split"] += len(sp)
            totals["split_model"] += ns
            totals["expected"] += len(found) + len(missing)
            totals["found"] += len(found)
            totals["removed"] = totals.get("removed", 0) + len(removed)
            print("0x%X %-50s picks %3d (model %3d)  split picks %3d (model %3d)  lined up %d/%d (%d removed later)" % (
                a, p["fn"][:50], len(p["picks"]), nm, len(sp), ns, len(found), len(found) + len(missing),
                len(removed)))
            if verbose:
                for what, key, why in removed:
                    print("    removed: %s %s: %s" % (what, key, why))
            for pk in p["picks"]:
                if not pk.get("agrees"):
                    failures.append((a, "pick t%d: %s" % (pk["temp"], pk.get("predicted"))))
                    print("    model: pick t%d took %s, predicted %s" % (pk["temp"], REG_NAMES.get(pk.get("reg")),
                                                                         pk.get("predicted")))
            for pk in sp:
                if not pk.get("agrees"):
                    failures.append((a, "split %s" % (pk.get("predicted"),)))
                    print("    model: split pick took %s, predicted %s  (%s)" % (
                        REG_NAMES.get(pk.get("reg")), pk.get("predicted"), pk["text"]))
            for what, key, pk in missing:
                print("    not in the code%s: %s %s  (%s)" % (
                    " (CONTRADICTED: that load has another register)" if pk.get("contradicted") else
                    " (the register is written by a copy: a load forwarded later)" if pk.get("forwarded") else
                    " (the same load is there, used up by another pick)" if allkeys_has(ins, key) else "",
                    what, key, pk.get("after") or pk.get("text")))
                totals["contradicted"] = totals.get("contradicted", 0) + bool(pk.get("contradicted"))
            if verbose > 1:
                print(out.getvalue())
    print("")
    print("functions %d; regasg picks %d, the model agrees on %d; split picks %d, the model agrees on %d; "
          "instructions lined up %d/%d, %d more removed by a later pass; contradicted %d" % (
              totals["functions"], totals["picks"], totals["model"], totals["split"], totals["split_model"],
              totals["found"], totals["expected"], totals.get("removed", 0), totals.get("contradicted", 0)))
    return totals, failures


def cursors_giving(pk, table, want, split):
    """The cursor positions from which the pick, with everything else as traced, gives register want."""
    out = []
    n = pk.get("length", len(table) + 1) if split else len(table)
    for c in range(n):
        if split:
            _, r, _ = predict_split(dict(pk, table=table, cursor=c))
        else:
            model = {"pref": pk.get("pref"), "busy": {k: 1 for k in pk["busy"]}, "conf": pk["conf"],
                     "table": table, "cursor": c, "rotate": True}
            _, r, _ = predict(model)
        if r == want:
            out.append(c)
    return out


def _norm(ins):
    return [(m, o.replace("dword ptr ", "").replace("byte ptr ", "").replace("word ptr ", "")) for _, m, o in ins]


REG32 = re.compile(r"\b(e[a-d]x|e[sd]i|ebp|[a-d][lh]|[a-d]x|[sd]i|bp)\b")
_JUMP = re.compile(r"^(j[a-z]+|loop[a-z]*)$")
_TARGET = re.compile(r"^0x[0-9a-f]+$")
_SAVED = ("ebx", "esi", "edi", "ebp")


def _imm(s):
    try:
        return int(s.strip(), 0)
    except ValueError:
        return None


def stack_depths(ins):
    """[depth]: the bytes below the entry esp before each instruction of a disassembly [(address, mnemonic, operands)],
    read linearly. A push adds 4, a pop takes 4, `sub/add esp, N` add and take N. The pushes a call's callee pops (no
    `add esp, N` right after the call) are taken back at the call: the pushes since the last call, less the saves of
    callee-saved registers made before the first call while still unwritten, and the prologue's pushes (the leading
    run of pushes, `mov ebp, esp` and `sub esp, N`). After a `jmp` or `ret` the next
    instruction takes the depth a branch to it carried, else the depth after the prologue."""
    depths = []
    d = pending = 0
    at = {}
    body = None
    called = False
    written = set()
    ended = False
    for k, (a, m, o) in enumerate(ins):
        if ended:
            d = at.get(a, body if body is not None else d)
        depths.append(d)
        ended = False
        ops = [p.strip() for p in o.split(",")] if o else []
        if body is None and not (m == "push" or (m == "mov" and o == "ebp, esp") or
                                 (m == "sub" and ops and ops[0] == "esp")):
            body = d
        if m == "push":
            d += 4
            r = ops[0] if ops else ""
            if body is not None and not (not called and r in _SAVED and r not in written):
                pending += 4
        elif m == "pop":
            d -= 4
        elif m in ("sub", "add") and len(ops) == 2 and ops[0] == "esp" and _imm(ops[1]) is not None:
            n = _imm(ops[1])
            d += n if m == "sub" else -n
            if m == "add":
                pending = max(0, pending - n)
        elif m == "call":
            nxt = ins[k + 1] if k + 1 < len(ins) else None
            if not (nxt and nxt[1] == "add" and nxt[2].startswith("esp,")):
                d -= pending
            pending = 0
            called = True
        elif m == "ret":
            ended = True
        if ops and m not in ("push", "cmp", "test", "call") and not m.startswith("j"):
            written.add(_full(ops[0]))
        if _JUMP.match(m) and _TARGET.match(o or ""):
            at.setdefault(int(o, 16), d)
            if m == "jmp":
                ended = True
    return depths


def _stack_slot(inner, depth, frame_regs):
    """A frame slot's identity: ('stack', offset from the entry esp) for `[esp + X]`, ('stack', 'ebp', X) under a
    frame pointer; None for any other operand."""
    t = inner.replace(" ", "")
    m = re.fullmatch(r"esp(?:\+(0x[0-9a-f]+|\d+))?", t)
    if m:
        return ("stack", (int(m.group(1), 0) if m.group(1) else 0) - depth)
    if "ebp" in frame_regs:
        m = re.fullmatch(r"ebp([+-])(0x[0-9a-f]+|\d+)", t)
        if m:
            return ("stack", "ebp", int(m.group(2), 0) * (1 if m.group(1) == "+" else -1))
    return None


def asm_keys(ins):
    """[(key, slot)] per instruction: the key `_key_from_asm` gives (a frame slot's shape 'stack'), and the slot's
    identity with the stack depth taken out."""
    frame_regs = ("esp",)
    if len(ins) > 2 and ins[0][1] == "push" and ins[0][2] == "ebp" and ins[1][1] == "mov" and ins[1][2] == "ebp, esp":
        frame_regs = ("esp", "ebp")
    depths = stack_depths(ins)
    out = []
    for (a, m, o), d in zip(ins, depths):
        o2 = o.replace("dword ptr ", "").replace("byte ptr ", "").replace("word ptr ", "")
        k = _key_from_asm(m, o2, frame_regs)
        mm = _MEM.search(o2)
        out.append((k, _stack_slot(mm.group(1), d, frame_regs) if mm else None))
    return out


def _local_of(pk, what):
    """The named local a pick's memory operand reads (None for any other operand)."""
    txt = (pk.get("after") or pk.get("text") or "") if what.startswith("t") else (pk.get("split") or "")
    m = _MEM.search(txt.split("<-")[-1] if "<-" in txt else txt)
    if m and _mem_shape(m.group(1)) == "stack":
        return m.group(1)
    return None


def _lcs(exp, keys, taken, slot_of_name):
    """A monotone assignment of expected entries [(what, key, pk)] to instructions: the longest common subsequence
    under `key == asm key`, a named frame slot also matching only its learnt offset. {entry index: instruction}."""
    n, m = len(exp), len(keys)
    if not n or not m:
        return {}

    def ok(e, j):
        if j in taken:
            return False
        what, key, pk = exp[e]
        k, slot = keys[j]
        if k is None or key is None or k[0] != key[0] or k[1] != key[1]:
            return False
        if key[2] == "stack":
            if k[2] != "stack":
                return False
            want = slot_of_name.get(_local_of(pk, what))
            return want is None or want == slot
        return k[2] == key[2]

    # dynamic programming over (entry, instruction), rows kept as lists of ints
    L = [[0] * (m + 1) for _ in range(n + 1)]
    for e in range(n - 1, -1, -1):
        row, nxt = L[e], L[e + 1]
        for j in range(m - 1, -1, -1):
            if ok(e, j):
                row[j] = nxt[j + 1] + 1
            else:
                row[j] = row[j + 1] if row[j + 1] >= nxt[j] else nxt[j]
    out = {}
    e = j = 0
    while e < n and j < m:
        if ok(e, j) and L[e][j] == L[e + 1][j + 1] + 1:
            out[e] = j
            e += 1
            j += 1
        elif L[e + 1][j] >= L[e][j + 1]:
            e += 1
        else:
            j += 1
    return out


def assign_picks(p, ins):
    """{instruction index: (what, pk)}: each traced pick lined up with the compiled instruction it left, by position:
    the regasg picks in tuple order, then the split picks (blocks in order, each walked backwards) on the instructions
    left. A frame slot is told apart by its offset from the entry esp (the stack depth taken out), and a named local's
    offset is learnt from a first pass, so two loads of one `[esp + X]` at different depths are different slots."""
    keys = asm_keys(ins)
    allexp = expected_keys(p)
    reg = sorted([x for x in allexp if x[0].startswith("t")], key=lambda x: x[2]["n"])
    spl = [x for x in allexp if x[0].startswith("^")]
    order = {id(pk): k for k, pk in enumerate(p.get("split") or [])}
    spl.sort(key=lambda x: (x[2]["block"], -order.get(id(x[2]), 0)))
    result = {}
    slot_of_name = {}
    for rnd in (0, 1):
        result = {}
        taken = set()
        for exp in (reg, spl):
            got = _lcs(exp, keys, taken, slot_of_name)
            for e, j in got.items():
                taken.add(j)
                result[j] = exp[e][:1] + exp[e][2:]
        if rnd == 0:
            votes = {}
            for j, (what, pk) in result.items():
                name = _local_of(pk, what)
                if name and keys[j][1]:
                    votes.setdefault(name, {}).setdefault(keys[j][1], 0)
                    votes[name][keys[j][1]] += 1
            slot_of_name = {n: max(v.items(), key=lambda x: x[1])[0] for n, v in votes.items()}
    return result


def classify_block(tag, A, B):
    """The kind of a structure difference between two aligned stretches of normalised instructions [(m, o)]."""
    if tag == "insert":
        return "an instruction more in retail" if len(B) == 1 else "%d instructions more in retail" % len(B)
    if tag == "delete":
        return "an instruction more in ours" if len(A) == 1 else "%d instructions more in ours" % len(A)
    fa = any(m.startswith("f") for m, _ in A)
    fb = any(m.startswith("f") for m, _ in B)
    ma = any(m == "mov" and "[" in o for m, o in A)
    mb = any(m == "mov" and "[" in o for m, o in B)
    if fa != fb and (ma or mb):
        return "float copy (x87 on one side, integer moves on the other)"
    na = sorted(REG32.sub("R", "%s %s" % x) for x in A)
    nb = sorted(REG32.sub("R", "%s %s" % x) for x in B)
    if na == nb:
        return "order (the same instructions in another order)"
    if len(A) != len(B):
        return "instructions more or fewer (%d in ours, %d in retail)" % (len(A), len(B))
    if all(a[0] == b[0] for a, b in zip(A, B)) and             sorted(x for _, o in A for x in o.split(", ")) == sorted(x for _, o in B for x in o.split(", ")):
        return "operand order (the same operands, swapped within or between instructions: x87 or a commutative "             "operation's operand order)"
    if all(a[0] == b[0] for a, b in zip(A, B)):
        def frame(o):
            return re.sub(r"\[(esp|ebp)( [+-] (0x[0-9a-f]+|\d+))?\]", "[F]", REG32.sub("R", o))
        if all(frame(a[1]) == frame(b[1]) for a, b in zip(A, B)):
            return "frame slot (a local at another offset: the frame layout)"
        if any("st(" in o for _, o in A + B):
            return "x87 operand order (st(i) against a memory operand)"
        return "other operands"
    return "other instructions"


def _align_text(ins):
    """The text the alignment compares: registers as R, a branch's target as L."""
    out = []
    for m, o in ins:
        if _JUMP.match(m) and _TARGET.match(o or ""):
            o = "L"
        out.append(REG32.sub("R", m + " " + o))
    return out


def _rot_prev(c):
    return (c + 2) % 3 if c < 3 else 2


def _rot_next(c):
    return (c + 1) % 3 if c < 3 else 0


def lag_check(picks, retail_reg, table, first):
    """Retail's later rotation picks against ours, from the first pick that differs: for each pick after it (lined up,
    rotation path), whether retail's register is ours (same), the one a cursor one step back gives (lag) or one step
    on (lead). A pick that took retail's register without moving the cursor (a preference, or a value that isn't a
    temporary in retail) leaves every later pick lagging by one; one rotation pick fewer before it makes it lag too,
    one more makes everything lead. {'same','lag','lead','other': [pick numbers]}, and how the first pick fits."""
    rv = {v: k for k, v in REG_NAMES.items()}
    out = {"same": [], "lag": [], "lead": [], "other": []}
    fp = first
    want = rv.get(retail_reg.get(fp["n"]))

    def give(pk, c):
        model = {"pref": pk.get("pref"), "busy": {k: 1 for k in pk["busy"]}, "conf": pk["conf"],
                 "table": table, "cursor": c, "rotate": True}
        return predict(model)[1]

    firstfit = predict({"pref": 0, "busy": {k: 1 for k in fp["busy"]}, "conf": fp["conf"], "table": table,
                        "cursor": fp["cursor"], "rotate": False})[1]
    fits = []
    if want is not None:
        if want == firstfit:
            fits.append("without rotating (first fit, the cursor left in place: a preference, or not a temporary)")
        if give(fp, _rot_prev(fp["cursor"])) == want:
            fits.append("one rotation pick fewer before it (cursor one step back)")
        if give(fp, _rot_next(fp["cursor"])) == want:
            fits.append("one rotation pick more before it (cursor one step on)")
    for pk in picks:
        if pk["n"] <= fp["n"] or pk["n"] not in retail_reg or pk.get("path") != "rotation":
            continue
        r = rv.get(retail_reg[pk["n"]])
        if r == pk.get("reg"):
            out["same"].append(pk["n"])
        elif r == give(pk, _rot_prev(pk["cursor"])):
            out["lag"].append(pk["n"])
        elif r == give(pk, _rot_next(pk["cursor"])):
            out["lead"].append(pk["n"])
        else:
            out["other"].append(pk["n"])
    return out, fits


def lag_verdict(lag, fits):
    later = sum(len(v) for v in lag.values())
    if not later:
        tail = "no later rotation pick lined up"
    elif len(lag["lag"]) == later:
        tail = "all %d later rotation picks lag ours by one cursor step" % later
    elif len(lag["lead"]) == later:
        tail = "all %d later rotation picks lead ours by one cursor step" % later
    elif len(lag["same"]) == later:
        tail = "the %d later rotation picks agree with ours" % later
    else:
        tail = "later rotation picks: %s" % ", ".join("%d %s" % (len(v), k) for k, v in lag.items() if v)
    return "retail's register fits %s; %s" % (" or ".join(fits) or "no cursor step", tail)


def compare(a_ins, b_ins, a_addr, b_addr):
    """Ours and retail's instructions lined up: (opcodes, map ours index -> retail index for the equal stretches,
    the earliest difference {kind, i, j, ours, retail}, register differences [(i, j)])."""
    import difflib
    sm = difflib.SequenceMatcher(None, _align_text(a_ins), _align_text(b_ins), autojunk=False)
    ops = sm.get_opcodes()
    amap = {}
    for tag, i1, i2, j1, j2 in ops:
        if tag == "equal":
            for k in range(i2 - i1):
                amap[i1 + k] = j1 + k
    a_index = {x: k for k, x in enumerate(a_addr)}
    b_index = {x: k for k, x in enumerate(b_addr)}
    diffs = []    # (i, j, kind, ours text, retail text)
    regs = []
    for tag, i1, i2, j1, j2 in ops:
        if tag != "equal":
            kind = classify_block(tag, a_ins[i1:i2], b_ins[j1:j2])
            # an instruction more on one side that the other has a few places away moved: an order difference
            near = 8
            if tag == "insert":
                win = [REG32.sub("R", "%s %s" % x) for x in a_ins[max(0, i1 - near):i1 + near]]
                if all(REG32.sub("R", "%s %s" % x) in win for x in b_ins[j1:j2]):
                    kind = "order (an instruction moved: retail has it %s)" % (
                        "earlier" if any(REG32.sub("R", "%s %s" % x) in win[i1 - max(0, i1 - near):] for x in b_ins[j1:j2])
                        else "later")
            elif tag == "delete":
                win = [REG32.sub("R", "%s %s" % x) for x in b_ins[max(0, j1 - near):j1 + near]]
                if all(REG32.sub("R", "%s %s" % x) in win for x in a_ins[i1:i2]):
                    kind = "order (an instruction moved: ours has it %s)" % (
                        "earlier" if any(REG32.sub("R", "%s %s" % x) in win[j1 - max(0, j1 - near):] for x in a_ins[i1:i2])
                        else "later")
            diffs.append((i1, j1, kind,
                          "; ".join("%s %s" % x for x in a_ins[i1:min(i2, i1 + 3)]),
                          "; ".join("%s %s" % x for x in b_ins[j1:min(j2, j1 + 3)])))
            continue
        for k in range(i2 - i1):
            a, b = a_ins[i1 + k], b_ins[j1 + k]
            if _JUMP.match(a[0]) and _TARGET.match(a[1]) and _TARGET.match(b[1]):
                ta, tb = a_index.get(int(a[1], 16)), b_index.get(int(b[1], 16))
                if ta is not None and tb is not None and ta in amap and amap[ta] != tb:
                    diffs.append((i1 + k, j1 + k, "branch target (a branch reaches another instruction)",
                                  "%s %s" % a, "%s %s" % b))
                continue
            if a != b:
                regs.append((i1 + k, j1 + k))
                if sorted(REG32.findall(a[1])) == sorted(REG32.findall(b[1])):
                    kind = "operand order only (the same registers)"
                else:
                    kind = "register"
                diffs.append((i1 + k, j1 + k, kind, "%s %s" % a, "%s %s" % b))
    diffs.sort(key=lambda x: (x[0], x[1]))
    early = None
    if diffs:
        i, j, kind, ta, tb = diffs[0]
        early = {"i": i, "j": j, "kind": kind, "ours": ta, "retail": tb}
    return ops, amap, early, regs


def diverge(addr, quiet=False):
    """Our compile traced, lined up with retail: the earliest difference of any kind (an instruction more or fewer,
    an order, a float copy, a branch target, operands swapped, a register), then the first instruction that differs
    only in its registers with the pick (regasg or split) that gave ours its register, the cursor positions that
    would give retail's, and the lag check of the later rotation picks."""
    import io
    import c2trace
    import c2regs
    import ctxscan
    import decomp
    import pe
    import vc6
    import coff
    say = (lambda *a: None) if quiet else print
    unit, _, entry = ctxscan.find_entry(addr)
    objpath = c2trace.OUT / (unit.replace("/", "_") + ".diverge.obj")
    cmd = c2trace.build_command(unit, obj=objpath)
    out = io.StringIO()

    def match(raw, name):
        return (entry.name or "") in name

    tracer = c2trace.InlineTracer(match, {"temps"}, out=out)
    tracer = extend(tracer, {"temps"})
    if objpath.exists():
        objpath.unlink()
    dbg = c2trace.c2dbg.Debugger(cmd, env=vc6.env(), cwd=str(objpath.parent))
    dbg.on_module("c2.dll", lambda base: tracer.install(dbg, base))
    dbg.run()
    obj = objpath.read_bytes()
    c = coff.Coff(obj)
    sym, _ = decomp.find_symbol(c, entry)
    import trial
    code, relocs, start = c2regs.function_code(obj, entry)
    passes = [p for p in tracer.temps if p.get("raw") == sym.name]
    res = {"addr": addr, "fn": None, "first": None, "earliest": None, "verdict": None}
    if not passes:
        say("no regasg pass traced for %s" % sym.name)
        return res
    p = passes[-1]
    res["fn"] = p["fn"]
    img = pe.Image(decomp.target_image())
    ours, theirs = trial.masked(code, relocs, start, img.read(addr, len(code)) or b"")
    a_raw = decomp.disasm(ours, addr)
    b_raw = decomp.disasm(theirs, addr)
    a_ins, b_ins = _norm(a_raw), _norm(b_raw)
    ops, amap, early, regs = compare(a_ins, b_ins, [x[0] for x in a_raw], [x[0] for x in b_raw])
    res["earliest"] = early
    table = p["table"] or []
    tbl = table + [0]
    owner = assign_picks(p, a_raw)
    say("%s: %d regasg picks, %d split picks" % (p["fn"], len(p["picks"]), len(p.get("split") or [])))
    if early is None:
        say("  no difference in the lined-up code")
        return res
    say("  earliest difference: %s, at ours +%d / retail +%d: ours [%s] retail [%s]" % (
        early["kind"], early["i"], early["j"], early["ours"], early["retail"]))
    if not regs:
        say("  no register differs in the lined-up code")
        return res
    # retail's register at each lined-up regasg pick
    retail_reg = {}
    for j_ours, (what, pk) in owner.items():
        if what.startswith("t") and j_ours in amap:
            kb = _key_from_asm(b_ins[amap[j_ours]][0], b_ins[amap[j_ours]][1], ("esp",))
            if kb:
                retail_reg[pk["n"]] = kb[1]
    shown = 0
    for i, j in regs:
        a, b = a_ins[i], b_ins[j]
        shown += 1
        if shown > 6:
            break
        first = res["first"] is None
        if first:
            kind = "no temporary pick gave it"
            if sorted(REG32.findall(a[1])) == sorted(REG32.findall(b[1])):
                kind = "operand order only (same registers)"
            res["first"] = {"ours": "%s %s" % a, "retail": "%s %s" % b, "kind": kind, "detail": "", "i": i, "j": j,
                            "after_structure": early["i"] < i or early["j"] < j}
            say("  first register difference%s:" % (
                " (after the earliest difference: possibly its consequence)" if res["first"]["after_structure"]
                else ""))
        say("  ours +%d  %-8s %-34s retail  %-8s %s" % (i, a[0], a[1], b[0], b[1]))
        if i not in owner:
            continue
        what, pk = owner[i]
        split = what.startswith("^")
        kb = _key_from_asm(b[0], b[1], ("esp",))
        rv = {v: k2 for k2, v in REG_NAMES.items()}
        wantr = rv.get(kb[1]) if kb else None
        wantr = FULL.get(wantr, wantr)
        cs = cursors_giving(pk, table, wantr, split) if wantr else []
        if first and res["first"]["kind"] == "no temporary pick gave it":
            res["first"]["kind"] = "split pick (round %s)" % pk.get("round") if split else \
                "regasg pick (%s)" % pk.get("path")
            res["first"]["detail"] = "%s; retail's %s from cursor %s" % (
                what, kb[1] if kb else "?", ",".join(REG_NAMES.get(tbl[x], "end") for x in cs) or "none")
        if split:
            say("    = split pick %s (block %d, round %s, cursor %s): live [%s]; retail's %s comes from cursor %s" % (
                what, pk["block"], pk.get("round"), REG_NAMES.get(tbl[pk["cursor"]] if pk["cursor"] < len(tbl) else 0),
                " ".join(REG_NAMES[r] for r in sorted(pk["live"])), kb[1],
                " or ".join(REG_NAMES.get(tbl[x], "end") for x in cs) or "none"))
        else:
            say("    = regasg pick %s #%d (%s, cursor %s, pref %s): busy [%s] conflicts [%s]; retail's %s comes from "
                "cursor %s" % (what, pk["n"], pk.get("path"), REG_NAMES.get(tbl[pk["cursor"]]),
                               REG_NAMES.get(pk.get("pref")) if pk.get("pref") else "-",
                               " ".join(REG_NAMES[r] for r in sorted(pk["busy"])),
                               " ".join(REG_NAMES[r] for r, v in sorted(pk["conf"].items()) if v), kb[1],
                               " or ".join(REG_NAMES.get(tbl[x]) for x in cs) or "none (not a rotation pick)"))
            if first and pk.get("path") == "rotation" and kb:
                lag, fits = lag_check(p["picks"], retail_reg, table, pk)
                res["verdict"] = lag_verdict(lag, fits)
                res["lag"] = lag
                say("    lag check: %s" % res["verdict"])
                for k in ("same", "lag", "lead", "other"):
                    if lag[k]:
                        say("      %-5s %s" % (k, " ".join("#%d" % n for n in lag[k])))
    return res


def census(addrs, json_path=None):
    rows = []
    for a in addrs:
        try:
            r = diverge(a)
        except Exception as e:   # one function's failure doesn't stop the census
            print("0x%X: %s" % (a, e))
            continue
        rows.append(r)
    print("")
    print("census: the earliest difference against retail, then the first register difference and what gave ours "
          "its register")
    for r in rows:
        e, f = r.get("earliest"), r.get("first")
        print("  0x%X %-40s earliest: %s" % (r["addr"], (r["fn"] or "")[:40], _short(e["kind"]) if e else "none"))
        if f:
            print("  %-49s first register: %s%s; ours %s, retail %s %s" % (
                "", f["kind"], " (after the earliest)" if f.get("after_structure") else "", f["ours"][:30],
                f["retail"][:30], f["detail"]))
        if r.get("verdict"):
            print("  %-49s lag check: %s" % ("", r["verdict"]))
    kinds = {}
    for r in rows:
        e = r.get("earliest")
        k = _short(e["kind"]) if e else "none"
        if k == "register":
            f = r.get("first") or {}
            k = "register: " + (f.get("kind") or "?").split(" (")[0]
        kinds[k] = kinds.get(k, 0) + 1
    print("")
    print("by the earliest difference's kind:")
    for k, n in sorted(kinds.items(), key=lambda x: -x[1]):
        print("  %3d  %s" % (n, k))
    lagged = [r for r in rows if r.get("lag") and r["lag"]["lag"] and not (r["lag"]["same"] or r["lag"]["lead"] or
                                                                           r["lag"]["other"])]
    if lagged:
        print("")
        print("every later rotation pick lags by one (the first differing pick fits taking retail's register without "
              "rotating): %s" % " ".join("0x%X" % r["addr"] for r in lagged))
    if json_path:
        import json
        Path(json_path).write_text(json.dumps(rows, indent=1, default=str), encoding="utf-8")


def _short(kind):
    k = kind.split(" (")[0]
    if k.endswith("more in retail") or k.endswith("more in ours"):
        return "an instruction more or fewer"
    if k.startswith("instructions more or fewer"):
        return "an instruction more or fewer"
    return k


def main(argv=None):
    import argparse
    ap = argparse.ArgumentParser(description="c2trace --temps validation: the model of each pick and the trace "
                                             "lined up with the compiled code")
    ap.add_argument("cmd", choices=["validate", "diverge", "census"])
    ap.add_argument("addrs", nargs="+")
    ap.add_argument("-v", action="count", default=0)
    ap.add_argument("--json", help="census: write each function's row (earliest difference, first register "
                                   "difference, lag check) to this file")
    a = ap.parse_args(argv)
    if a.cmd == "census":
        census([int(x, 16) for x in a.addrs], a.json)
        return 0
    if a.cmd == "diverge":
        for x in a.addrs:
            diverge(int(x, 16))
        return 0
    validate([int(x, 16) for x in a.addrs], a.v)
    return 0


if __name__ == "__main__":
    sys.exit(main())
