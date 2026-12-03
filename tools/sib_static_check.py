"""sib_static_check.py - verify PC<->PS2 GLOBAL siblings against their STATIC INITIALISERS. No LLM, read-only on
the binaries. Built 03.12.2026 after sibling #4405 (PC 0x58b140 <-> PS2Lights) was found wrong although
`confirmed`: PC gpRenderer is statically initialised to 0x58b140 and PS2 gpRenderer to gMDRenderer, so the two
objects pair with EACH OTHER -- a check no co-access vote can make.

For every global/vtable sibling (not refuted) the dwords both binaries carry at the pair's addresses are compared
slot by slot (PS2 symbol size, at most --max-slots dwords; PC side read from the raw PE, .bss reads as absent):
  CODE  both values are function starts         -> the two functions must be a func sibling pair
  DATA  both point into named data              -> PC target - offset must pair with the PS2 symbol (same offset)
  TEXT  both point at printable C strings       -> the strings must be equal
Per slot: OK (agrees with the index), CONFLICT (one side is already paired -- legacy/confirmed/candidate -- with
someone else, or the strings differ), NEW (neither side paired yet: a lead), or skipped (zero / mixed / unreadable).
NEW pairs are folded back in and the scan repeats until nothing new appears (a pointer chain pairs transitively).

  python tools/sib_static_check.py                 report (OK / CONFLICT / NEW per pair; summary)
  python tools/sib_static_check.py --write         also insert NEW pairs as `candidate` (method=const,
                                                   found_by=static_ptr); a sibling-verifier must still confirm
  python tools/sib_static_check.py --pair 4405     one sibling id, verbose
Exit 1 when any CONFLICT touches a `confirmed` or `legacy` row (the index contradicts the binaries).
"""
from __future__ import annotations

import argparse
import bisect
import os
import sqlite3
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DB = os.path.join(ROOT, 'docs', 'evidence', '_db', 'lr2.sqlite')
sys.path.insert(0, HERE)
import glob_pair as G   # noqa: E402  (Elf / pe_sections; same readers as the discovery tool)


class Pe:
    def __init__(self, path):
        self.d = open(path, 'rb').read()
        self.secs = G.pe_sections(path)        # (name, lo, hi, roff, rsz)

    def word(self, va):
        for name, lo, hi, roff, rsz in self.secs:
            if lo <= va and va + 4 <= lo + rsz:
                return struct.unpack_from('<I', self.d, roff + va - lo)[0]
        return None                            # .bss / out of image

    def cstr(self, va, n=96):
        for name, lo, hi, roff, rsz in self.secs:
            if lo <= va < lo + rsz:
                o = roff + va - lo
                return _cstr(self.d[o:o + n])
        return None


def _cstr(b):
    end = b.find(b'\0')
    if end < 2:
        return None
    s = b[:end]
    return s.decode('latin-1') if all(32 <= c < 127 or c in (9, 10, 13) for c in s) else None


def elf_cstr(elf, va, n=96):
    for s, off, fsz, _ in elf.segs:
        if s <= va < s + fsz:
            return _cstr(elf.d[off + va - s: off + va - s + n])
    return None


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--write', action='store_true')
    ap.add_argument('--pair', type=int, help='one sibling id, verbose')
    ap.add_argument('--max-slots', type=int, default=64)
    ap.add_argument('-n', type=int, default=40, help='max lines per section')
    a = ap.parse_args()

    import match_function_2 as M
    con = sqlite3.connect(DB)
    pe, elf = Pe(M.OG_EXE), G.Elf(G.ELF)

    pc_funcs = {r[0] for r in con.execute('SELECT addr FROM pc_func')}
    ps2_funcs = {r[0] for r in con.execute("SELECT addr FROM ps2_symbol WHERE kind='func'")}
    dsyms = con.execute("SELECT addr, size, name FROM ps2_symbol WHERE kind IN ('data','vtable','rtti') "
                        "AND size>0 ORDER BY addr").fetchall()
    dstart = [r[0] for r in dsyms]

    def ps2_data(addr):
        k = bisect.bisect_right(dstart, addr) - 1
        if k >= 0 and dsyms[k][0] <= addr < dsyms[k][0] + dsyms[k][1]:
            return dsyms[k]
        return None

    pc_data = lambda v: any(lo <= v < hi for name, lo, hi, _, _ in pe.secs if name != '.text')

    # index: (kind-group, pc) -> {(ps2, conf, id)}, (kind-group, ps2) -> {(pc, conf, id)}
    rows = con.execute("SELECT id, kind, pc, ps2, ps2_name, confidence FROM sibling "
                       "WHERE confidence != 'refuted' AND ps2 IS NOT NULL").fetchall()
    grp = lambda k: 'func' if k == 'func' else 'data'
    by_pc, by_ps2 = {}, {}

    def add_index(kind, pc, ps2, conf, sid):
        by_pc.setdefault((grp(kind), pc), set()).add((ps2, conf, sid))
        by_ps2.setdefault((grp(kind), ps2), set()).add((pc, conf, sid))

    for sid, kind, pc, ps2, nm, conf in rows:
        add_index(kind, pc, ps2, conf, sid)

    def judge(g, x, y):
        """OK / CONFLICT(detail) / NEW for the implied pair (x pc, y ps2) of group g."""
        px, py = by_pc.get((g, x), set()), by_ps2.get((g, y), set())
        if any(p == y for p, _, _ in px):
            return 'OK', ''
        if g == 'func' and px and not py:
            # ICF/COMDAT folding: ONE PC body legitimately stands in for several PS2 functions (shared stubs such
            # as 0x4038d0, folded dtors). Only the PS2 side being taken by a DIFFERENT PC body contradicts.
            return 'FOLD', ''
        if px or py:
            d = []
            if px:
                d.append('pc already ' + ','.join(f'#{s}:{c}->{p:#x}' for p, c, s in sorted(px)[:2]))
            if py:
                d.append('ps2 already ' + ','.join(f'#{s}:{c}<-{p:#x}' for p, c, s in sorted(py)[:2]))
            return 'CONFLICT', '; '.join(d)
        return 'NEW', ''

    sizes = {r[0]: r[1] for r in con.execute('SELECT addr, size FROM ps2_symbol')}
    ps2_kind = {r[0]: r[1] for r in con.execute('SELECT addr, kind FROM ps2_symbol')}
    hub = {}   # PC func -> {PS2 funcs it stands for in some slot}: >1 = ICF fold hub, never a 1:1 sibling
    targets = [r for r in rows if r[1] in ('global', 'vtable')]
    if a.pair:
        targets = [r for r in targets if r[0] == a.pair]
    seen_new, new_rows, results = set(), [], {}
    queue = list(targets)
    while queue:
        nxt = []
        for sid, kind, pc, ps2, nm, conf in queue:
            # CodeWarrior vtables carry an 8-byte header (offset-to-top, rtti) before slot 0; MSVC points at slot 0.
            # Decided by the PS2 SYMBOL kind, not the sibling kind (some vtables were entered as kind=global).
            is_vt = ps2_kind.get(ps2) == 'vtable'
            hdr = 8 if is_vt else 0
            n = max(1, min(a.max_slots, ((sizes.get(ps2) or 4) - hdr) // 4))
            out = results.setdefault(sid, {'kind': kind, 'pc': pc, 'ps2': ps2, 'nm': nm, 'conf': conf,
                                           'OK': 0, 'CONFLICT': [], 'NEW': 0, 'TEXT': 0, 'BENIGN': []})
            for i in range(n):
                vp, vs = pe.word(pc + 4 * i), elf.word(ps2 + hdr + 4 * i)
                if not vp or not vs:
                    continue
                if vp in pc_funcs and vs in ps2_funcs:
                    g, x, y = 'func', vp, vs
                elif pc_data(vp) and ps2_data(vs):
                    sp, ss = pe.cstr(vp), elf_cstr(elf, vs)
                    if sp is not None and ss is not None:
                        if sp == ss:
                            out['TEXT'] += 1
                        else:
                            out['CONFLICT'].append(f'slot {i}: strings differ {sp[:24]!r} vs {ss[:24]!r}')
                        continue
                    sym = ps2_data(vs)
                    g, x, y = 'data', vp - (vs - sym[0]), sym[0]
                else:
                    continue
                if g == 'func':
                    hub.setdefault(x, set()).add(y)
                v, d = judge(g, x, y)
                if v == 'FOLD':
                    continue
                if v == 'CONFLICT':
                    py = by_ps2.get((g, y), set())
                    if g == 'func' and is_vt and i == 0 and any(abs(p - x) <= 0x40 for p, _, _ in py):
                        # MSVC slot 0 = the scalar-deleting wrapper (??_G), emitted next to the real dtor the
                        # index pairs with PS2 __dt: same destructor, two PC bodies.
                        out['BENIGN'].append(f'slot 0: dtor wrapper {x:#x} beside paired dtor')
                        continue
                    if g == 'data' and any(0 <= vp - p < 0x10000 for p, _, _ in py):
                        # pointer to a MEMBER of an already-paired object: PC and PS2 layouts differ (ABI), so the
                        # member offset differs; the object pairing itself is consistent.
                        out['BENIGN'].append(f'slot {i}: member of paired object at a different PC offset')
                        continue
                if v == 'OK':
                    out['OK'] += 1
                elif v == 'CONFLICT':
                    out['CONFLICT'].append(f'slot {i}: {g} {x:#x}<->{y:#x}: {d}')
                else:
                    out['NEW'] += 1
                    if (g, x, y) not in seen_new:
                        seen_new.add((g, x, y))
                        kind2 = 'func' if g == 'func' else 'global'
                        nm2 = (ps2_data(y) or (0, 0, None))[2] if g == 'data' else \
                            con.execute('SELECT name FROM ps2_symbol WHERE addr=? AND kind=?', (y, 'func')).fetchone()
                        nm2 = nm2[0] if isinstance(nm2, tuple) else nm2
                        ev = f'static init: slot {i} of #{sid} ({nm}) holds PC {vp:#x} / PS2 {vs:#x}'
                        new_rows.append((kind2, x, y, nm2, ev))
                        fake = -len(new_rows)
                        add_index(kind2, x, y, 'new', fake)
                        if kind2 == 'global':
                            nxt.append((fake, kind2, x, y, nm2, 'new'))
        queue = nxt

    # drop leads whose PC body is a fold hub (stands for several PS2 functions across the scanned tables)
    hubs = {x for x, ys in hub.items() if len(ys) > 1}
    dropped = [r for r in new_rows if r[0] == 'func' and r[1] in hubs]
    new_rows = [r for r in new_rows if not (r[0] == 'func' and r[1] in hubs)]
    if dropped:
        print(f'fold hubs: {len(hubs)} PC bodies stand for >1 PS2 function; {len(dropped)} 1:1 leads on them dropped')
    ok = sum(1 for r in results.values() if r['OK'] or r['TEXT'])
    bad = [(sid, r) for sid, r in results.items() if r['CONFLICT']]
    hard = [(sid, r) for sid, r in bad if r['conf'] in ('confirmed', 'legacy')]
    print(f'pairs scanned {len(results)}  with static agreement {ok}  with conflicts {len(bad)} '
          f'(on confirmed/legacy: {len(hard)})  benign layout/dtor notes '
          f'{sum(len(r["BENIGN"]) for r in results.values())}  new leads {len(new_rows)}')
    # VALUE layer for pairs no pointer slot could judge: compare the raw initialised bytes (<= 64, both sides
    # file-backed, not all zero). Equal = independent support; different = SOFT note only (PC and PAL constants
    # may legitimately differ, e.g. a frame rate), never a conflict.
    for sid, r in results.items():
        if r['OK'] or r['TEXT'] or r['BENIGN'] or r['CONFLICT'] or r['NEW'] or r['kind'] != 'global':
            continue
        n = min(64, sizes.get(r['ps2']) or 4)
        bp = [pe.word(r['pc'] + 4 * i) for i in range(max(1, n // 4))]
        bs = [elf.word(r['ps2'] + 4 * i) for i in range(max(1, n // 4))]
        if None in bp or None in bs or not any(bs):
            r['VALUE'] = 'bss'
        else:
            r['VALUE'] = 'equal' if bp == bs else f'differs pc {bp[0]:#010x} ps2 {bs[0]:#010x}'
    cg = [(sid, r) for sid, r in results.items() if r['kind'] == 'global' and r['conf'] == 'confirmed']
    veq = [sid for sid, r in cg if r.get('VALUE') == 'equal']
    vdiff = [(sid, r) for sid, r in cg if str(r.get('VALUE', '')).startswith('differs')]
    print(f'confirmed globals, VALUE layer: equal {len(veq)}  differ {len(vdiff)}  bss/zero (unjudgeable) '
          f'{sum(1 for _, r in cg if r.get("VALUE") == "bss")}')
    for sid, r in vdiff[:a.n]:
        print(f"  VALUE-DIFF #{sid} pc {r['pc']:#x} <-> ps2 {r['ps2']:#x} {str(r['nm'])[:36]}: {r['VALUE']}")
    cg_ok = [sid for sid, r in cg if (r['OK'] or r['TEXT'] or r['BENIGN']) and not r['CONFLICT']]
    cg_none = [(sid, r) for sid, r in cg if not (r['OK'] or r['TEXT'] or r['BENIGN'] or r['CONFLICT'])]
    print(f'confirmed globals: {len(cg)}  backed by static init {len(cg_ok)}  contradicted '
          f'{sum(1 for _, r in cg if r["CONFLICT"])}  no static evidence either way {len(cg_none)} '
          f'(.bss / non-pointer data: co-access is their only support)')
    mis = [(sid, r) for sid, r in results.items() if r['kind'] != 'vtable' and ps2_kind.get(r['ps2']) == 'vtable']
    for sid, r in mis:
        print(f"  MISKIND #{sid} kind={r['kind']} but PS2 {r['ps2']:#x} {r['nm']} is a vtable symbol")
    for sid, r in sorted(bad, key=lambda t: t[1]['conf'] != 'confirmed')[:a.n]:
        print(f"  CONFLICT #{sid} {r['conf']:9} {r['kind']:6} pc {r['pc']:#x} <-> ps2 {r['ps2']:#x} {str(r['nm'])[:32]}"
              f"  (agree {r['OK']}+{r['TEXT']}txt)")
        for c in r['CONFLICT'][:3]:
            print('      ' + c)
    if a.pair:
        for sid, r in results.items():
            print(f"  #{sid}: OK {r['OK']} TEXT {r['TEXT']} NEW {r['NEW']} CONFLICT {len(r['CONFLICT'])}")
    for kind, x, y, nm, ev in new_rows[:a.n]:
        print(f'  NEW {kind:6} pc {x:#x} <-> ps2 {y:#x} {str(nm)[:40]}  [{ev}]')
    if a.write and new_rows:
        ins = 0
        with con:
            for kind, x, y, nm, ev in new_rows:
                own = con.execute('SELECT owner FROM ps2_symbol WHERE addr=?', (y,)).fetchone()
                cur = con.execute("INSERT OR IGNORE INTO sibling(kind,pc,ps2,ps2_name,owner,method,confidence,evidence,"
                                  "found_by) VALUES(?,?,?,?,?,'const','candidate',?,'static_ptr')",
                                  (kind, x, y, nm, own[0] if own else None, ev[:300]))
                ins += cur.rowcount
        print(f'inserted {ins} candidates')
    return 1 if hard else 0


if __name__ == '__main__':
    sys.exit(main())
