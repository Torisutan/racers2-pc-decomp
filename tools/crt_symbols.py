"""crt_symbols.py - which C runtime function stands at which address of the retail exe.

The table is proven against the SP5 LIBCMT.LIB (docs/ai/third-party.md) and never against our own calls:
  bytes  a library function (relocated dwords masked, at least MIN_FIXED fixed bytes) fits the exe's code at exactly one address,
         and no library function with other names has the same masked bytes
  call   a proven function's own relocation names the function it calls; the exe's rel32 there gives that function's address
         (repeated until nothing new comes; the callee's own bytes must fit there too)
  place  a section of a library object is linked in one piece: its other public functions stand at their own offset from a proven one
         (their bytes must fit there too)
  old    OLDNAMES.LIB of the same SP5 folder says which function an old name stands for (strupr -> _strupr)
Two proofs that disagree about a name or an address drop that name and are listed. Aliases (several public names for one place in the
library) all belong to the address.

  python tools/crt_symbols.py [--list] [--name _strchr] [--at 0x4fd2a0]
Exit: 0, or 1 when the library or the exe is missing.
"""
from __future__ import annotations

import argparse
import collections
import functools
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import match_function_2 as M  # noqa: E402

# A program may define these itself; ours does (Memory.cpp). Such a call is right when that row of the ledger stands at the target.
REPLACEABLE = {"??2@YAPAXI@Z": "operator new(unsigned int)", "??3@YAXPAX@Z": "operator delete(void*)"}
LIB = os.path.join(M.ROOT, "docs", "reference", "msvc600_sp5-master", "VC98", "Lib", "LIBCMT.LIB")
MIN_FIXED = 12
DIR32, REL32 = 0x6, 0x14


def members(path: str):
    """The COFF objects of an archive, as bytes."""
    data = open(path, "rb").read()
    if data[:8] != b"!<arch>\n":
        raise ValueError(f"{path} is not an archive")
    off = 8
    while off + 60 <= len(data):
        name, size = data[off:off + 16].rstrip(), int(data[off + 48:off + 58])
        body = data[off + 60:off + 60 + size]
        if name not in (b"/", b"//"):
            yield body
        off += 60 + size + (size & 1)


def old_names():
    """{old name: the function it stands for}: the weak externals of OLDNAMES.LIB."""
    out = {}
    for body in members(os.path.join(os.path.dirname(LIB), "OLDNAMES.LIB")):
        ptr, count = struct.unpack_from("<II", body, 8)
        names, i = {}, 0
        weak = []
        while i < count:
            rec = body[ptr + 18 * i:ptr + 18 * i + 18]
            if rec[:4] == bytes(4):
                at = ptr + 18 * count + struct.unpack_from("<I", rec, 4)[0]
                names[i] = body[at:body.index(b"\0", at)].decode("latin1")
            else:
                names[i] = rec[:8].rstrip(b"\0").decode("latin1")
            if rec[16] == 105 and rec[17]:
                weak.append((i, struct.unpack_from("<I", body, ptr + 18 * (i + 1))[0]))
            i += 1 + rec[17]
        out.update((names[a], names[b]) for a, b in weak if b in names)
    return out


def functions(coff: dict):
    """(public names, bytes, {offset: (symbol, type)}, section, offset) of every place in the code that has a public name."""
    for sec in coff["sections"]:
        if not sec["chars"] & 0x20 or not sec["ptrraw"]:
            continue
        code = coff["data"][sec["ptrraw"]:sec["ptrraw"] + sec["rawsize"]]
        at = collections.defaultdict(list)
        for s in coff["symbols"]:
            if s and s["secnum"] == sec["idx"] and s["sclass"] == 2:
                at[s["value"]].append(s["name"])
        starts = sorted(at)
        for i, st in enumerate(starts):
            en = starts[i + 1] if i + 1 < len(starts) else len(code)
            rel = {r - st: (coff["symbols"][k]["name"], t) for r, k, t in sec["relocs"] if st <= r < en}
            yield tuple(sorted(at[st])), code[st:en], rel, sec["idx"], st


def pattern(code: bytes, rel: dict):
    out, k = [], 0
    while k < len(code):
        if k in rel:
            out.append(b"[\\s\\S]{%d}" % min(4, len(code) - k))
            k += 4
        else:
            out.append(re.escape(code[k:k + 1]))
            k += 1
    return re.compile(b"".join(out))


@functools.lru_cache(maxsize=None)
def table():
    """({address: {names}}, {every public code name of the library}, [notes])"""
    base, _size, text = M.retail_section(".text")
    funcs, public = [], set()
    pieces = collections.defaultdict(list)            # (object, section) -> its functions
    for i, body in enumerate(b for b in members(LIB) if b[:2] == b"\x4c\x01"):
        for names, code, rel, sec, st in functions(M.coff_obj(body)):
            public.update(names)
            funcs.append((names, code, rel, pattern(code, rel), (i, sec), st))
            pieces[i, sec].append(funcs[-1])
    same = collections.defaultdict(set)
    for names, _c, _r, pat, _k, _o in funcs:
        same[pat].update(names)
    body_of = {n: f for f in funcs for n in f[0]}
    proof = collections.defaultdict(set)              # name -> addresses
    todo = []
    for f in funcs:
        names, code, rel, pat, _k, _o = f
        if len(code) - 4 * len(rel) < MIN_FIXED or same[pat] != set(names):
            continue
        hits = [m.start() for m in re.finditer(b"(?=" + pat.pattern + b")", text)]
        if len(hits) == 1:
            for n in names:
                proof[n].add(base + hits[0])
            todo.append((f, base + hits[0]))
    done, notes = set(), []
    while todo:
        (names, code, rel, _p, key, st), va = todo.pop()
        if (names, va) in done:
            continue
        done.add((names, va))
        for g in pieces[key]:
            to = va - st + g[5]
            if not g[3].match(text, to - base):
                notes.append(f"{'/'.join(g[0])}: its bytes do not fit 0x{to:08x}, next to {'/'.join(names)}")
            elif to not in proof[g[0][0]]:
                for n in g[0]:
                    proof[n].add(to)
                todo.append((g, to))
        for o, (sym, t) in rel.items():
            if t != REL32 or sym not in body_of or o + 4 > len(code):
                continue
            to = (va + o + 4 + struct.unpack_from("<i", code, o)[0]
                  + struct.unpack_from("<i", text, va - base + o)[0]) & 0xFFFFFFFF
            g = body_of[sym]
            if not base <= to < base + len(text) or not g[3].match(text, to - base):
                notes.append(f"{sym}: called at 0x{va + o:08x}, but its bytes do not fit 0x{to:08x}")
                continue
            if to not in proof[sym]:
                for n in g[0]:
                    proof[n].add(to)
                todo.append((g, to))
    out = collections.defaultdict(set)
    for n, where in proof.items():
        if len(where) == 1:
            out[next(iter(where))].add(n)
        elif where:
            notes.append(f"{n}: more than one address, dropped: " + ", ".join(f"0x{a:08x}" for a in sorted(where)))
    for old, new in old_names().items():
        if new in public:
            public.add(old)
            for names in out.values():
                if new in names:
                    names.add(old)
    return dict(out), public, notes


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--name")
    ap.add_argument("--at")
    a = ap.parse_args()
    if not os.path.isfile(LIB):
        print("missing: " + LIB)
        return 1
    tab, public, notes = table()
    for va, names in sorted(tab.items()):
        if a.list or a.name in names or (a.at and int(a.at, 16) == va):
            print(f"0x{va:08x} " + " ".join(sorted(names)))
    for n in notes:
        print("  note: " + n)
    print(f"{len(tab)} addresses proven, {len(public)} public code names in the library")
    return 0


if __name__ == "__main__":
    sys.exit(main())
