"""reloc_target_check.py - WHAT a byte-identical function's relocated operands point AT.

Ported 2026-11-30 from the Rayman 2 toolset (D:\\tools\\vc5match\\rdata_value_check.py + the identity map of
D:\\tools\\reloc_verify.py), adapted to LR2's VC6 pipeline (match_function_2's compiler, COFF parser and
retail reader; the SQLite index for rows).

THE GAP IT CLOSES. match_function_2's reloc verifier proves a DIR32 field by ARITHMETIC CONSISTENCY: the
same symbol at two offsets of one function must yield the OG's two imm32s (peer-in-function), or a callee
identity proves it. Neither says what the target CONTAINS. Measured on cKillBox::PointInBox (0x004b53a0):
3 `g_zero52f2f0` fields "VERIFIED-RELOC-ADDEND" by peer arithmetic and 6 more "length-verified only" -- so
`fcomp [__real@3f800000]` where the OG reads 0.0f, or every use of g_zero52f2f0 swapped for another float
global, still reports BYTE-OK. This tool checks the target itself:

  VALUE    target symbol DEFINED in our obj with initialized bytes (float/double literals `__real@...`,
           string literals `??_C@...`, static const tables, initialized .data): our bytes at
           symbol+addend must equal the OG bytes at the OG's imm32. Relocated dwords inside the referenced
           object (pointer tables) are masked. Result: VALUE-OK / VALUE-MISMATCH.
  IDENTITY target symbol EXTERNAL (or defined uninitialized): its address is claimed by the codebase --
           a declaration/definition line in include/ or src/ carrying a `0x00[45]xxxxx` comment, or an
           exact pc_global name in the index. OG imm32 - addend must equal the claim. Result:
           ID-CONFIRMED / ID-CONFLICT / UNKNOWN (no claim, or ambiguous claims).

Scope: rows in state DONE (byte-identical modulo relocations), resolved ADDRESS-FIRST: the TU is compiled
under each pinned (backend, flags) variant (verify_tu.variants_for), and the obj function whose bytes equal
the OG at [pc, pc+size) with relocation dwords masked IS the row's function -- no label mapping needed.
REL32 (calls) to our own functions are not re-checked here: match_function_2's callee identity covers them.

  LIBRARY  a call of the C runtime (no source, so no callee identity): crt_symbols.py says which library function stands at the
           retail target, proven against the SP5 LIBCMT.LIB and not from our calls. Result: LIB-OK / LIB-CONFLICT (another
           function than retail's, or a library function where retail calls something else, or the other way round) /
           LIB-UNVERIFIED (the target is not in that table: listed, not passed).

Positive control (every run, house rule "a check that cannot fail is masking with extra steps"): the first
VALUE-OK field is re-checked with one OG byte flipped and the first ID-CONFIRMED with the claim moved +4;
both must FAIL, else the run prints WEAK and exits 2. The first LIB-OK call is re-checked against a table moved by one entry.

  python tools/reloc_target_check.py --all [-j 6]              every DONE row (whole-tree: claim build first)
  python tools/reloc_target_check.py --src src/ai/AISystem.cpp  DONE rows of one TU
  python tools/reloc_target_check.py --pc 0x4b53a0 [--any-state] one row (IDENTIFIED rows need --any-state)
  --verbose prints every field; --json PATH writes the full report.
Exit: 0 clean, 1 VALUE-MISMATCH / ID-CONFLICT / LIB-CONFLICT found, 2 WEAK control / usage error.
"""
from __future__ import annotations

import argparse
import collections
import json
import os
import re
import sqlite3
import struct
import sys
from concurrent.futures import ProcessPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import crt_symbols as LIBC  # noqa: E402
import match_function_2 as M  # noqa: E402

ROOT = M.ROOT
DB = os.path.join(ROOT, "docs", "evidence", "_db", "lr2.sqlite")
DIR32, REL32 = 0x6, 0x14
BAD = ("VALUE-MISMATCH", "ID-CONFLICT", "LIB-CONFLICT")
SCN_CODE, SCN_UNINIT = 0x20, 0x80
# OG image 0x401000..0x703fff, written `0x00......` or Ghidra-style `DAT_00......`
ADDR_RE = re.compile(r"(?:0x|DAT_)00([4-6][0-9a-fA-F]{5}|70[0-3][0-9a-fA-F]{3})\b")
IDENT_RE = re.compile(r"[A-Za-z_]\w*")
VTBL_SYM_RE = re.compile(r"^\?\?_7(\w+)@@6B@$")   # single-inheritance compiler vtable of class \1
VTBL_DECL_RES = [re.compile(p) for p in (r"^vt_(\w+)$", r"^(\w+?)_vt$", r"^(\w+?)_vtable$", r"^(\w+?)_vtbl$",
                                          r"^g_vtbl(\w+)$")]


# ---------------------------------------------------------------- rows / claims

def db_rows(where: str, args=()) -> list[dict]:
    con = sqlite3.connect(f"file:{DB}?mode=ro", uri=True)
    con.row_factory = sqlite3.Row
    rows = [dict(r) for r in con.execute(
        "select key, pc, size, state, src, backend, flags, ps2_name from fn where " + where, args)]
    con.close()
    return rows


def ident_of(sym: str) -> str | None:
    """Plain C++ identifier of a data symbol: `?name@@3MA` -> name, `?m@Cls@@2HA` -> m, `_name` -> name.
    A compiler vtable `??_7Cls@@6B@` maps to the synthetic key `??vt:Cls` (see build_claims)."""
    m = VTBL_SYM_RE.match(sym)
    if m:
        return "??vt:" + m.group(1)
    if sym.startswith("?") and not sym.startswith("??"):
        return sym[1:].split("@", 1)[0] or None
    if sym.startswith("_") and "@" not in sym:
        return sym[1:]
    return None


def build_claims() -> dict[str, set[int]]:
    """identifier -> addresses claimed for it by a declaration/definition line with an address comment.

    Only the identifier DECLARED on the line counts (the last identifier before `;`, `[` or `=` in the
    code part), and only the FIRST address in the comment (later ones are usually xrefs / 'see' notes)."""
    claims: dict[str, set[int]] = collections.defaultdict(set)
    decl = re.compile(r"^\s*(?:extern\s+|static\s+|const\s+|volatile\s+|unsigned\s+|signed\s+|struct\s+|"
                      r"class\s+)*[A-Za-z_][\w:<>]*[\s*&]+(?:[A-Za-z_][\w:]*::)?([A-Za-z_]\w*)\s*"
                      # 24.12.2026: the opening line of a table definition counts too: `T Name[] = {   // 0x00...`.
                      r"(?:\[[^\]]*\]\s*)*(?:(?:=[^;]*|\((.*)\))?\s*;|=\s*\{[^;]*$)")
    for base in ("include", "src"):
        for dp, _dn, fns in os.walk(os.path.join(ROOT, base)):
            for fn in fns:
                if not fn.endswith((".h", ".hpp", ".cpp", ".c")):
                    continue
                path = os.path.join(dp, fn)
                try:
                    text = open(path, encoding="latin-1").read()
                except OSError:
                    continue
                rel = os.path.relpath(path, ROOT).replace("\\", "/")
                for line in text.splitlines():
                    if "//" not in line:
                        continue
                    code, _sep, comment = line.partition("//")
                    m = decl.match(code)
                    a = ADDR_RE.search(comment)
                    if not (m and a):
                        continue
                    if m.group(2) is not None:
                        # 16.12.2026: direct-initialised object `static sInitCObject init(2, String24("NoName"));
                        # // 0x00578218` -- its claim was dropped by a blanket "no ( in the line" guard, so 19
                        # BYTE-OK rows reported UNKNOWN. Told apart from a function PROTOTYPE (whose comment is a
                        # code address) by its arguments: an object's are expressions (a literal, &x, a call),
                        # a prototype's parameters start with a type name.
                        args = [x.strip() for x in m.group(2).split(",")]
                        if not any(x[:1] in "0123456789-+\"'&." or "(" in x for x in args if x):
                            continue
                    elif "(" in code:
                        continue
                    # A file-scope `static` in a .cpp is local to its object: claim it per file, so the many
                    # same-named statics (`init`, `s_instance`, ...) of different TUs never collide into
                    # 'ambiguous'. id_check looks these up for STATIC-class symbols of that TU's object.
                    if fn.endswith((".cpp", ".c")) and re.match(r"static\s", code):
                        claims[f"{rel}::{m.group(1)}"].add(int(a.group(1), 16))
                    else:
                        claims[m.group(1)].add(int(a.group(1), 16))
    con = sqlite3.connect(f"file:{DB}?mode=ro", uri=True)
    for addr, name in con.execute("select addr, name from pc_global where name is not null and name != ''"):
        claims[name].add(addr)   # exact-name only; a name on two addresses becomes 'ambiguous' (UNKNOWN)
    con.close()
    # 30.11.2026: compiler-emitted vtables (`??_7Cls@@6B@`, from real virtual classes) carry no address
    # comment of their own; the class's address-commented vtable DECLARATION does (`vt_Cls`, `Cls_vt`,
    # `Cls_vtable`, `Cls_vtbl`, `g_vtblCls`). Different spellings claiming different addresses merge into one
    # multi-address set -> 'ambiguous' -> UNKNOWN, never a false confirm.
    for name, addrs in list(claims.items()):
        for rx in VTBL_DECL_RES:
            m = rx.match(name)
            if m:
                claims["??vt:" + m.group(1)] |= addrs
    return claims


# ---------------------------------------------------------------- obj helpers

def func_extents(coff: dict) -> list[tuple[int, int, int, str]]:
    """[(secnum, start, end, name)] for every function symbol (end = next function / section end)."""
    out = []
    for secnum, fl in coff["funcs_by_sec"].items():
        sec = coff["sections"][secnum - 1]
        size = sec["rawsize"]
        starts = sorted(set(v for v, _n in fl))
        for v, n in fl:
            nxt = next((s for s in starts if s > v), size)
            out.append((secnum, v, nxt, n))
    return out


def sec_chars(coff: dict, secnum: int) -> int:
    """Characteristics read from the section header itself. NOT coff["sections"][i]["chars"]: as of
    2026-11-30 match_function_2.coff_obj unpacks the header as '<9I', but NumberOfRelocations /
    NumberOfLinenumbers are two WORDs, so its 'chars' is the NEXT header's name bytes."""
    d = coff["data"]
    szopt = struct.unpack_from("<H", d, 16)[0]
    return struct.unpack_from("<I", d, 20 + szopt + 40 * (secnum - 1) + 36)[0]


def sec_bytes(coff: dict, secnum: int) -> bytes:
    s = coff["sections"][secnum - 1]
    if s["ptrraw"] == 0 or sec_chars(coff, secnum) & SCN_UNINIT:
        return b""
    return coff["data"][s["ptrraw"]:s["ptrraw"] + s["rawsize"]]


def masked_equal(ours: bytes, og: bytes, reloc_offs) -> bool:
    if len(ours) != len(og):
        return False
    a, b = bytearray(ours), bytearray(og)
    for o in reloc_offs:
        a[o:o + 4] = b[o:o + 4] = b"\0\0\0\0"
    return a == b


def switch_tables_equal(coff: dict, secnum: int, st: int, en: int, pc: int, size: int) -> bool:
    """True if all that the obj function [st, en) holds behind its first `size` bytes is the switch data of those
    bytes, and retail holds the same behind pc + size (the row's size may cover the code only).

    A table starts only where the code's own dispatch (`jmp [r*4+T]`, `mov r8/movzx r32, byte ptr [r+T]`) points
    with a DIR32 field, and retail's field must point to the same place. Before the first table only the compiler's
    alignment filler may stand, behind the last only padding up to the next 16 bytes. Every jump table dword must be
    a DIR32 field into the code whose target, relative to the function, is retail's; every index byte must be
    retail's and select an existing entry. (jumptable.py applies the same rule to disassembled lines.)"""
    from verify_tu import TABLE_FILLER
    sec, body = coff["sections"][secnum - 1], sec_bytes(coff, secnum)[st:en]
    og = M.retail_read(pc, len(body) + 16)
    if og is None or len(og) != len(body) + 16:
        return False
    target = {}
    for r, si, t in sec["relocs"]:
        if st <= r <= en - 4 and t == DIR32 and coff["symbols"][si]["secnum"] == secnum:
            target[r - st] = coff["symbols"][si]["value"] + struct.unpack_from("<I", body, r - st)[0] - st

    def same(off):
        return target[off] == struct.unpack_from("<I", og, off)[0] - pc

    tables = {}
    for off, to in target.items():
        if off + 4 > size or to < size:
            continue
        op = body[max(off - 3, 0):off]
        if op[:2] == b"\xff\x24" and op[2] & 0xC7 == 0x85:
            kind = "dd"
        elif (op[-2:-1] == b"\x8a" or op[:2] == b"\x0f\xb6") and op[-1] & 0xC0 == 0x80 and op[-1] & 7 != 4:
            kind = "db"
        else:
            return False                          # something else reads behind the code: not understood
        if not same(off) or tables.setdefault(to, kind) != kind:
            return False
    if not tables:
        return False
    starts = sorted(tables)
    filler = body[size:starts[0]]
    if starts[0] >= len(body) or filler != og[size:starts[0]] or (filler and filler not in TABLE_FILLER):
        return False
    entries, index = 0, b""
    for k, start in enumerate(starts):
        end = off = starts[k + 1] if k + 1 < len(starts) else len(body)
        if tables[start] == "dd":
            off = start
            while off < end and off in target:
                if not (0 <= target[off] < size and same(off)):
                    return False
                off += 4
            if off == start or (pc + start) % 4:
                return False
            entries += (off - start) // 4
        else:
            while off > start and body[off - 1] in (0x90, 0xCC):
                off -= 1
            if off == start or body[start:off] != og[start:off]:
                return False
            index += body[start:off]
        if off != end and k + 1 < len(starts):
            return False
    if any(b >= entries for b in index):
        return False
    pad = body[off:] + og[off:off + -(pc + off) % 16]
    after = struct.unpack_from("<I", og, off)[0] - pc
    return all(b in (0x90, 0xCC) for b in pad) and not 0 <= after < size      # retail's table ends here as well


def resolve(coff: dict, pc: int, size: int):
    """Obj functions whose bytes == OG[pc, pc+size) with relocation dwords masked (trailing 0x90/0xCC
    of the OG span tolerated; behind it in the obj only padding or the function's own switch tables, see
    switch_tables_equal). Returns [(secnum, start, end, name)]."""
    og = M.retail_read(pc, size)
    if og is None:
        return []
    hits = []
    for secnum, st, en, name in func_extents(coff):
        body = sec_bytes(coff, secnum)[st:en]
        if len(body) > size:                      # the obj carries the same 0x90 alignment pad
            if (any(b not in (0x90, 0xCC) for b in body[size:])
                    and not switch_tables_equal(coff, secnum, st, en, pc, size)):
                continue
            body, en = body[:size], st + size
        n = en - st
        if n == 0 or any(b not in (0x90, 0xCC) for b in og[n:]):
            continue
        sec = coff["sections"][secnum - 1]
        offs = [r - st for r, _si, t in sec["relocs"] if st <= r < en and t in (DIR32, REL32, 0x7)]
        if masked_equal(body, og[:n], offs):
            hits.append((secnum, st, en, name))
    return hits


def object_extent(coff: dict, secnum: int, value: int) -> int:
    """End offset of the data object starting at `value` in section `secnum` (next symbol / section end)."""
    sec = coff["sections"][secnum - 1]
    nxt = [s["value"] for s in coff["symbols"]
           if s["secnum"] == secnum and s["value"] > value and s["sclass"] in (2, 3)]
    return min(nxt) if nxt else sec["rawsize"]


# ---------------------------------------------------------------- the check

def library_call(name: str, og_to: int, lib) -> dict | None:
    """Verdict on a call or jump to `name` whose retail target is og_to; None when neither side is the C runtime."""
    tab, public, own = lib
    there = tab.get(og_to, set())
    if name in there:
        return dict(status="LIB-OK")
    if there:
        return dict(status="LIB-CONFLICT", why=f"retail calls {'/'.join(sorted(there))} 0x{og_to:08x} here")
    if name not in public:
        return None
    if LIBC.REPLACEABLE.get(name) and own.get(og_to) == LIBC.REPLACEABLE[name]:
        return dict(status="LIB-OK", why="the game's own, by its ledger row")
    at = [a for a, names in tab.items() if name in names]
    if at:
        return dict(status="LIB-CONFLICT", why=f"{name} stands at 0x{at[0]:08x}, retail calls 0x{og_to:08x} here")
    return dict(status="LIB-UNVERIFIED", why=f"no proven library address for {name}, retail calls 0x{og_to:08x}")


def library_tables():
    """(address -> library names, every library name, the rows of ours that replace a library function)"""
    tab, public, _notes = LIBC.table()
    own = {r["pc"]: r["ps2_name"] for r in db_rows("state='DONE' and src is not null and src != ''")
           if r["ps2_name"] in LIBC.REPLACEABLE.values()}
    return tab, public, own


def library_calls_in_order(src: str, func: str, backend: str, flags: str, pc: int, size: int):
    """For a function that is not byte-identical (accept_near.py, T6): its n-th call against retail's n-th call.
    Returns (conflicts, notes); a different number of calls is a conflict, because then nothing can be compared."""
    coff = M.coff_obj(open(M.compile_obj(os.path.join(ROOT, src), backend, flags, []), "rb").read())
    hit = next((x for x in func_extents(coff) if x[3] == func), None)
    if hit is None:
        return [f"{func} is not in the object"], []
    secnum, st, en, _name = hit
    code = sec_bytes(coff, secnum)
    ours = [coff["symbols"][k]["name"] for r, k, t in sorted(coff["sections"][secnum - 1]["relocs"])
            if st < r < en and t == REL32 and code[r - 1] == 0xE8]
    retail = []
    for line in M.og_disasm_cached():
        m = re.match(r"\s*([0-9A-F]{8}): E8 .*\bcall\s+([0-9A-F]{8})\b", line)
        if m and pc <= int(m[1], 16) < pc + size:
            retail.append(int(m[2], 16))
    if len(ours) != len(retail):
        return [f"{len(ours)} direct calls, retail {len(retail)}"], []
    lib = library_tables()
    bad, notes = [], []
    for i, (name, to) in enumerate(zip(ours, retail)):
        v = library_call(name, to, lib)
        if v and v["status"] == "LIB-CONFLICT":
            bad.append(f"call {i + 1}: {name}: {v['why']}")
        elif v and v["status"] == "LIB-UNVERIFIED":
            notes.append(f"call {i + 1}: {v['why']}")
    return bad, notes


def check_fields(coff: dict, hit, pc: int, claims: dict, flip_og: bool = False, move_claim: int = 0,
                 src: str | None = None, lib=None):
    """Per DIR32 field, and per call of the C runtime (REL32), of one resolved function: dict(kind, status, ...)."""
    secnum, st, en, _name = hit
    sec = coff["sections"][secnum - 1]
    code = sec_bytes(coff, secnum)
    out = []

    def id_check(f, name, addend, og_imm, sclass=None):
        """Identity: the OG operand (minus addend) must be the ONE address claimed for this symbol.
        A STATIC-class symbol (file-scope `static` of this TU) is looked up in this TU's claims first."""
        ident = ident_of(name)
        cl = set()
        if sclass == 3 and src and ident:
            cl = claims.get(f"{src}::{ident}", set())
        cl = cl or claims.get(ident or "", set())
        base = (og_imm - addend) & 0xFFFFFFFF
        f["og_base"] = base
        if not cl:
            f.update(status="UNKNOWN", why="no address claim for " + (ident or name))
        elif len(cl) > 1:
            f.update(status="UNKNOWN", why="ambiguous claims " + ",".join(f"0x{c:x}" for c in sorted(cl)))
        else:
            c = next(iter(cl)) + move_claim
            f["claim"] = c
            f.pop("why", None)
            f["status"] = "ID-CONFIRMED" if c == base else "ID-CONFLICT"
            if f["status"] == "ID-CONFLICT":
                f["why"] = f"{ident} claimed 0x{c:08x}, OG operand points at 0x{base:08x}"

    for rva, symidx, rtype in sec["relocs"]:
        if not (st <= rva < en):
            continue
        if rtype == REL32 and lib:
            sym, off = coff["symbols"][symidx], rva - st
            og = M.retail_read(pc + off, 4)
            if og is not None:
                to = (pc + off + 4 + struct.unpack("<i", og)[0] - struct.unpack_from("<i", code, rva)[0]) & 0xFFFFFFFF
                verdict = library_call(sym["name"], to, lib)
                if verdict:
                    out.append(dict(off=off, sym=sym["name"], og_to=to, **verdict))
            continue
        if rtype != DIR32:
            continue
        sym = coff["symbols"][symidx]
        name, off = sym["name"], rva - st
        addend = struct.unpack_from("<I", code, rva)[0]
        og = M.retail_read(pc + off, 4)
        if og is None:
            out.append(dict(off=off, sym=name, status="UNKNOWN", why="OG dword unreadable"))
            continue
        og_imm = struct.unpack("<I", og)[0]
        f = dict(off=off, sym=name, addend=addend, og_imm=og_imm)
        tsec = coff["sections"][sym["secnum"] - 1] if 0 < sym["secnum"] <= len(coff["sections"]) else None
        tch = sec_chars(coff, sym["secnum"]) if tsec is not None else 0
        if tsec is not None and tch & SCN_CODE:
            f.update(status="SKIP", why="code target (jump table / fn pointer): match_function_2 covers")
        elif tsec is not None and not (tch & SCN_UNINIT) and tsec["ptrraw"]:
            data = sec_bytes(coff, sym["secnum"])
            start = sym["value"] + addend
            if name.startswith("__real@"):
                # VC6: `__real@4@<80-bit extended hex>` / `__real@8@...` (size = the digit);
                # Processor Pack: `__real@3e4ccccd` / `__real@3fe0000000000000` (size = hex length / 2)
                mr = re.match(r"__real@([48])@", name)
                n = int(mr.group(1)) if mr else len(name[7:]) // 2
            elif name.startswith("??_C@"):
                z = data.find(b"\0", start)
                n = (z - start + 1) if z >= 0 else 0
            else:
                n = min(object_extent(coff, sym["secnum"], sym["value"]) - start, 256)
            ours = data[start:start + n] if n > 0 else b""
            theirs = M.retail_read(og_imm, n) if n > 0 else None
            if not ours or theirs is None or len(theirs) != n:
                f.update(status="UNKNOWN", why=f"value unreadable (n={n})")
            else:
                rel_in = [r - start for r, _s, _t in tsec["relocs"] if start <= r < start + n]
                rel_in = [o for o in rel_in if o + 4 <= n]
                masked = {o + k for o in rel_in for k in range(4)}
                free = [k for k in range(n) if k not in masked]
                f["n"] = n
                if flip_og and free:
                    k = free[0]
                    theirs = theirs[:k] + bytes([theirs[k] ^ 0xFF]) + theirs[k + 1:]
                if not free:
                    # every byte of the referenced object is a relocated pointer (vtable / pointer table):
                    # nothing literal to compare, and a VALUE-OK here would be masking with extra steps
                    f.update(status="UNKNOWN", why="pointer-only data object (all bytes relocated)")
                    # a compiler vtable we DEFINE (COMDAT ??_7Cls@@6B@) has no literal bytes, but its class's
                    # address-commented vtable declaration says WHERE it must be: check the identity instead
                    if (ident_of(name) or "").startswith("??vt:") and claims.get(ident_of(name)):
                        id_check(f, name, addend, og_imm)
                elif masked_equal(ours, theirs, rel_in):
                    f["status"] = "VALUE-OK"
                else:
                    f.update(status="VALUE-MISMATCH", ours=ours[:32].hex(), og=theirs[:32].hex())
                    if n in (4, 8) and name.startswith("__real@"):
                        fmt = "<f" if n == 4 else "<d"
                        f["why"] = f"ours {struct.unpack(fmt, ours)[0]!r} vs OG {struct.unpack(fmt, theirs)[0]!r}"
        else:
            id_check(f, name, addend, og_imm, sym["sclass"])
        out.append(f)
    return out


def check_src(job):
    """Worker: compile one TU under its variants, resolve its rows, check them. Returns (src, results)."""
    src, rows, claims, lib = job
    import verify_tu as VT
    objs = []
    for be, fl in VT.variants_for(os.path.join(ROOT, src)):
        try:
            p = M.compile_obj(os.path.join(ROOT, src), be, fl, [])
            objs.append(((be, fl), M.coff_obj(open(p, "rb").read())))
        except SystemExit as e:
            objs.append(((be, fl), None))
    res = []
    for r in rows:
        hits, variant = [], None
        # 16.12.2026: the row's OWN pinned (backend, flags) first. Stopping at the first variant with any hit
        # resolved cExplosionSmokingDebris::ctor (0x00473be0, pinned /Ob2) to the byte-identical
        # cExplosionRenderer ctor of the non-/Ob2 variant, where the debris ctor is not inlined and so is
        # no candidate at all -> a false ID-CONFLICT on ??_7cExplosionRenderer once that vtable got a claim.
        own = (r.get("backend"), r.get("flags"))
        for v, coff in sorted(objs, key=lambda o: tuple(o[0]) != own):
            if coff is None:
                continue
            hits = resolve(coff, r["pc"], r["size"] or 0)
            if hits:
                variant = (v, coff)
                break
        if not hits:
            res.append(dict(pc=r["pc"], key=r["key"], status="UNRESOLVED", fields=[]))
            continue
        coff = variant[1]
        runs = [(h, check_fields(coff, h, r["pc"], claims, src=src, lib=lib)) for h in hits]
        # byte-identical twins (registrar thunks, ICF-able accessors) differ only in WHAT they point
        # at: the candidate whose targets agree with the OG best is the row's function.
        # A candidate equal to the OG WITHOUT masking outranks every masked one: `mov eax, 30; ret`
        # (GetPhysicsFPS) explains the OG imm32 literally, while `mov eax, offset "NextGen Game"; ret`
        # only matches because its reloc dword is masked (2026-11-30: 11 `return <const>` getters in
        # LoadWorld.cpp were resolved to GetAppName and reported "value unreadable").
        og_cache = {}
        def exact(h):
            secnum, st, en, _n = h
            og = og_cache.setdefault(en - st, M.retail_read(r["pc"], en - st))
            return og is not None and bytes(sec_bytes(coff, secnum)[st:en]) == bytes(og)
        def rank(h, fs):
            c = collections.Counter(f["status"] for f in fs)
            unread = sum(1 for f in fs if f["status"] == "UNKNOWN" and "unreadable" in f.get("why", ""))
            return (not exact(h), c["VALUE-MISMATCH"], c["ID-CONFLICT"] + c["LIB-CONFLICT"], unread,
                    -(c["VALUE-OK"] + c["ID-CONFIRMED"] + c["LIB-OK"]))
        h, fs = min(runs, key=lambda x: rank(*x))
        res.append(dict(pc=r["pc"], key=r["key"], label=h[3], variant=list(variant[0]),
                        ambiguous=len(hits) > 1, status="CHECKED", fields=fs))
    return src, res


def controls(src: str, results: list, claims: dict, lib):
    """Sabotage the first VALUE-OK, the first ID-CONFIRMED and the first LIB-OK field; all must FAIL."""
    import verify_tu as VT
    need = {"VALUE-OK": None, "ID-CONFIRMED": None, "LIB-OK": None}
    for r in results:
        for f in r.get("fields", []):
            if f["status"] in need and need[f["status"]] is None and not (f["status"] == "LIB-OK" and f.get("why")):
                need[f["status"]] = (r, f)
    out = {}
    for kind, hit in need.items():
        if hit is None:
            out[kind] = "n/a"
            continue
        r, f = hit
        be, fl = r["variant"]
        coff = M.coff_obj(open(M.compile_obj(os.path.join(ROOT, src), be, fl, []), "rb").read())
        h = next(x for x in resolve(coff, r["pc"], db_rows("pc=?", (r["pc"],))[0]["size"]) if x[3] == r["label"])
        tab = lib[0]
        order = sorted(tab)
        moved = {a: tab[order[i - 1]] for i, a in enumerate(order)}
        fs = check_fields(coff, h, r["pc"], claims, lib=(moved, lib[1], {}) if kind == "LIB-OK" else lib, flip_og=(kind == "VALUE-OK"),
                          move_claim=4 if kind == "ID-CONFIRMED" else 0, src=src)
        g = next(x for x in fs if x["off"] == f["off"])
        out[kind] = "FAILS-AS-EXPECTED" if g["status"] in BAD else "WEAK"
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--all", action="store_true")
    g.add_argument("--src")
    g.add_argument("--pc")
    ap.add_argument("--any-state", action="store_true", help="--pc/--src: also non-DONE rows (must still byte-resolve)")
    ap.add_argument("-j", type=int, default=max(1, (os.cpu_count() or 2) - 1), help="processes (default: cores-1)")
    ap.add_argument("--verbose", action="store_true")
    ap.add_argument("--json")
    a = ap.parse_args()

    state = "1=1" if a.any_state else "state='DONE'"
    if a.all:
        rows = db_rows("state='DONE' and src is not null and src != ''")
    elif a.src:
        rows = db_rows(f"{state} and replace(src,'\\','/')=?", (a.src.replace("\\", "/"),))
    else:
        rows = db_rows(f"{state} and pc=?", (int(a.pc, 16),))
    rows = [r for r in rows if r["src"] and r["size"]]
    if not rows:
        print("no rows selected")
        return 2
    claims = build_claims()
    if not os.path.isfile(LIBC.LIB):
        print("missing: " + LIBC.LIB + " -- library calls cannot be checked")
        return 2
    lib = library_tables()
    by_src = collections.defaultdict(list)
    for r in rows:
        by_src[r["src"].replace("\\", "/")].append(r)
    jobs = [(s, rs, claims, lib) for s, rs in sorted(by_src.items())]
    results = {}
    if a.j > 1:
        with ProcessPoolExecutor(a.j) as ex:
            for s, res in ex.map(check_src, jobs):
                results[s] = res
    else:
        for job in jobs:
            s, res = check_src(job)
            results[s] = res

    cnt = collections.Counter()
    findings = []
    for s, res in sorted(results.items()):
        for r in res:
            cnt["rows-" + r["status"]] += 1
            cnt["rows-ambiguous"] += bool(r.get("ambiguous"))
            for f in r["fields"]:
                cnt[f["status"]] += 1
                line = (f"  {f['status']:<15} 0x{r['pc']:08x}+0x{f['off']:x} {f['sym'][:48]}"
                        + (f"  {f['why']}" if f.get("why") else "")
                        + (f"  ours={f['ours']} og={f['og']}" if f.get("ours") and not f.get("why") else ""))
                if f["status"] in BAD:
                    findings.append(f"{s}: {r['key']}\n{line}")
                elif a.verbose or f["status"] == "LIB-UNVERIFIED":
                    print(f"{s}: {r['key']}\n{line}")
            if r["status"] == "UNRESOLVED" and a.verbose:
                print(f"{s}: UNRESOLVED 0x{r['pc']:08x} {r['key']} (no obj function byte-equal modulo relocs)")
    # positive controls on the first TU offering each kind
    ctl = {"VALUE-OK": "n/a", "ID-CONFIRMED": "n/a", "LIB-OK": "n/a"}
    for s, res in sorted(results.items()):
        if all(v != "n/a" for v in ctl.values()):
            break
        c = controls(s, res, claims, lib)
        for k, v in c.items():
            if ctl[k] == "n/a" and v != "n/a":
                ctl[k] = v
    for line in findings:
        print(line)
    print("FIELDS :", " ".join(f"{k}={cnt[k]}" for k in
                              ("VALUE-OK", "VALUE-MISMATCH", "ID-CONFIRMED", "ID-CONFLICT", "UNKNOWN", "SKIP", "LIB-OK", "LIB-CONFLICT", "LIB-UNVERIFIED")))
    print("ROWS   :", " ".join(f"{k[5:]}={v}" for k, v in sorted(cnt.items()) if k.startswith("rows-")))
    print("CONTROL:", " ".join(f"{k}->{v}" for k, v in ctl.items()))
    if a.json:
        with open(a.json, "w", encoding="utf-8") as fh:
            json.dump(dict(counts=cnt, controls=ctl, results=results), fh, indent=1, default=str)
    if "WEAK" in ctl.values():
        print("RESULT: WEAK - a sabotaged field was not detected; the check proves nothing")
        return 2
    bad = sum(cnt[k] for k in BAD)
    print("RESULT:", "FINDINGS" if bad else "CLEAN", f"({bad})")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
