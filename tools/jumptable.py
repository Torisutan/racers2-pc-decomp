"""Inline switch jump tables: render them as checkable DATA lines instead of junk instructions.

WHY (journal cinematic-jumptable-size, owner ruling 2026-12-18 "do the future proof version, evidence and
retail based"). MSVC6 places a `switch`'s jump table -- and, for a sparse switch, its byte index table --
directly after the function's code, inside the function's extent. Both disassemblers then decode those
bytes as instructions: the retail linear sweep prints absolute case addresses as junk, the obj prints the
UNRELOCATED entries (zeros + relocation records) as different junk. So a full-extent golden could never
match, and a code-only golden pins less than pc_size (TARGET-SHORT). Neither is a fact about the source.

WHAT THIS DOES. Given one function's instruction triples (addr, hex, text) plus a way to read its raw
bytes and resolve a pointer-sized field, it
  1. finds the dispatch instructions IN THE CODE (`jmp dword ptr [r*4+T]`, `mov/movzx r8, byte ptr
     [r+T]`) whose 32-bit displacement T resolves INSIDE the function's own extent -- the evidence that a
     table lives there (nothing is assumed from sizes or padding);
  2. cuts the triples at the lowest such table start (everything before it is code, compared as usual);
  3. re-renders each table from the RAW BYTES:
       jump table  -> one `dd 0<off>h` line per entry, <off> = the case label's offset from the function
                      start. Retail: the entry's absolute VA minus the function VA. Obj: the entry's
                      DIR32 relocation target (symbol value + stored addend) minus the function's offset.
                      The bytes field carries <off> little-endian on BOTH sides, so the strict skeleton
                      AND the byte layer check the same thing: the entry jumps to the same place in the
                      function. A retail entry pointing outside the code renders as `dd ?` and cannot
                      match.
       index table -> one `db 0<b>h` line per byte, bytes field = the raw byte (identical both sides).
The table lines carry true lengths (4 / 1) through normalize_all's address deltas, so a golden built from
them pins the full extent. No retail byte is written verbatim for an entry: what is pinned is the
function-relative target, which is exactly what the compiled object can prove.
"""
from __future__ import annotations

import re
import struct

# dispatch instructions that index a table by a 32-bit displacement. Text is dumpbin's.
_JMP_TABLE = re.compile(r"^jmp\s+dword ptr\s", re.I)
_BYTE_LOAD = re.compile(r"^(mov|movzx)\s+\w+,\s*byte ptr\s", re.I)
IMAGE_REL_I386_DIR32 = 0x0006


def _kind(text: str, length: int):
    t = text.strip()
    if length < 6:                       # a disp32 operand needs at least opcode+modrm+disp32
        return None
    if _JMP_TABLE.match(t) and "*4" in t:
        return "dd"
    if _BYTE_LOAD.match(t) and "[" in t:
        return "db"
    return None


def retile(triples: list, size: int, disp_target, entry_target, read_byte) -> list:
    """Core, side-agnostic. `triples` start at the function's first byte (rel 0 = triples[0][0]).

    disp_target(rel_field)  -> function-relative target of the disp32 at that offset, or None
    entry_target(rel_entry) -> function-relative target of the jump-table entry at that offset, or None
    read_byte(rel)          -> int byte at that offset
    Returns triples unchanged when no in-extent table is referenced."""
    if not triples:
        return triples
    base = triples[0][0]
    tables = {}
    for i, (addr, _hx, text) in enumerate(triples):
        rel = addr - base
        if tables and rel >= min(tables):
            break                                         # reached the data: stop reading "code"
        if i + 1 >= len(triples):
            break
        length = triples[i + 1][0] - addr
        kind = _kind(text, length)
        if not kind:
            continue
        t = disp_target(rel + length - 4)
        if t is None or not (0 < t < size) or t <= rel:
            continue
        tables.setdefault(t, kind)
    if not tables:
        return triples
    starts = sorted(tables)
    code_end = starts[0]
    # CONSERVATIVE: re-render only when the WHOLE tail [code_end, size) is provably tables. Every jump
    # entry must land on code before the first table, every index byte must select an existing entry of
    # a jump table, and no ragged bytes may remain. Anything else (a mid-body table with code after it,
    # a mis-detected displacement) leaves the triples exactly as before, so no existing verdict moves.
    rows, n_entries = [], 0
    for k, start in enumerate(starts):
        end = starts[k + 1] if k + 1 < len(starts) else size
        if tables[start] == "dd":
            if (end - start) % 4:
                return triples
            for off in range(start, end, 4):
                tgt = entry_target(off)
                if tgt is None or not (0 <= tgt < code_end):
                    return triples
                rows.append((base + off, struct.pack("<I", tgt).hex(), "dd 0%Xh" % tgt))
                n_entries += 1
        else:
            for off in range(start, end):
                rows.append((base + off, "%02x" % read_byte(off), "db 0%Xh" % read_byte(off)))
    if any(t[2].startswith("db") and int(t[1], 16) >= n_entries for t in rows):
        return triples
    return [tr for tr in triples if tr[0] - base < code_end] + rows


def is_table_line(triple) -> bool:
    """True for a `dd`/`db` line produced by retile() (dumpbin never prints these mnemonics for code)."""
    return triple[2].startswith(("dd ", "db "))


def retile_retail(triples: list, va: int, size: int, read) -> list:
    """Retail side. `read(va, n)` returns bytes from the retail image (match_function_2.retail_read)."""
    if not triples or triples[0][0] != va:
        return triples
    raw = read(va, size)
    if raw is None or len(raw) != size:
        return triples

    def dword(rel):
        return struct.unpack_from("<I", raw, rel)[0] if 0 <= rel and rel + 4 <= size else None

    def to_rel(v):
        return None if v is None else v - va

    return retile(triples, size, lambda r: to_rel(dword(r)), lambda r: to_rel(dword(r)), lambda r: raw[r])


def retile_obj(triples: list, coff: dict, label: str, size: int | None = None) -> list:
    """Obj side. `coff` = match_function_2.coff_obj(<obj bytes>), `label` the function's symbol name.
    `size` defaults to the rest of the function's section (each function is its own section under /Gy,
    and the table sits inside it)."""
    if not triples:
        return triples
    sym = next((s for s in coff["symbols"] if s["name"] == label and s["secnum"] > 0), None)
    if sym is None:
        return triples
    sec = coff["sections"][sym["secnum"] - 1]
    fstart = sym["value"]
    if triples[0][0] != fstart:
        return triples
    data = coff["data"][sec["ptrraw"]:sec["ptrraw"] + sec["rawsize"]]
    if size is None:
        size = len(data) - fstart
    size = min(size, len(data) - fstart)
    syms = coff["symbols"]
    rel_at = {rva: idx for rva, idx, typ in sec["relocs"] if typ == IMAGE_REL_I386_DIR32}

    def target(rel):
        rva = fstart + rel
        idx = rel_at.get(rva)
        if idx is None or idx >= len(syms) or rva + 4 > len(data):
            return None
        s = syms[idx]
        if s["secnum"] != sym["secnum"]:
            return None                                   # points into another section: not ours
        return s["value"] + struct.unpack_from("<I", data, rva)[0] - fstart

    return retile(triples, size, target, target, lambda r: data[fstart + r])
