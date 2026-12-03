#!/usr/bin/env python3
"""sib_propagate.py - deterministic PC<->PS2 sibling discovery by call-graph bijection. No LLM.

For every known pair (A_pc, A_ps2) (sibling confidence legacy|confirmed, both addresses known):
  the UNPAIRED direct callees of A on each side; if exactly one remains on BOTH sides -> vote (x, y).
  Same for UNPAIRED callers.
A proposal (x, y) is emitted only if it has >= --min-votes votes AND no competing proposal for x or
for y (conflicts are dropped, not resolved). Results enter the index as `candidate`, method=callgraph,
found_by=propagate - a sibling-verifier must still confirm them.

  python tools/sib_propagate.py --selftest        leave-one-out precision on the known pairs (no writes)
  python tools/sib_propagate.py --dry             print proposals
  python tools/sib_propagate.py --write           insert proposals as candidates
Call graphs: `python tools/lr2db.py derive-calls` (PS2 jal scan + PC dumpbin calls).
"""
import argparse, collections, os, sqlite3, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DB = os.path.join(ROOT, 'docs', 'evidence', '_db', 'lr2.sqlite')


def load(con):
    pairs = con.execute("SELECT pc, ps2 FROM sibling WHERE kind='func' AND ps2 IS NOT NULL "
                        "AND confidence IN ('legacy','confirmed')").fetchall()
    pc2ps, ps2pc = {}, {}
    multi_pc, multi_ps = set(), set()
    for pc, ps in pairs:
        if pc in pc2ps and pc2ps[pc] != ps:
            multi_pc.add(pc)
        if ps in ps2pc and ps2pc[ps] != pc:
            multi_ps.add(ps)
        pc2ps[pc], ps2pc[ps] = ps, pc
    g = {s: (collections.defaultdict(set), collections.defaultdict(set)) for s in ('pc', 'ps2')}
    for side, a, b in con.execute('SELECT side, caller, callee FROM call_edge'):
        if a != b:
            g[side][0][a].add(b)   # callees
            g[side][1][b].add(a)   # callers
    # Default: every ledger row counts as "explained" and is NOT re-proposed. --include-unnamed-rows
    # also proposes ledger rows without an attested PS2 name ('(PC-local helper ...)') - measured
    # 27.11.2026: that mode gave 4 confirmed / 23 refuted of 28 (mostly inline hosts). Use only as leads.
    rowed = {pc for (pc,) in con.execute('SELECT pc FROM fn')}
    rowed_named = {pc for (pc,) in con.execute("SELECT pc FROM sibling WHERE confidence!='refuted'")}
    refuted = set(con.execute("SELECT pc, ps2 FROM sibling WHERE confidence='refuted'").fetchall())
    # PS2 targets: game compilands only (no platform/lib owners: powf/stricmp-style mismatches)
    ps2_func = {a for (a,) in con.execute(
        "SELECT p.addr FROM ps2_symbol p LEFT JOIN compiland c ON c.cpp=p.owner WHERE p.kind='func' "
        "AND p.owner LIKE '%.cpp' AND COALESCE(c.status,'open') NOT IN ('platform','vendored')")}
    load.refuted = refuted
    load.rowed_named = rowed_named
    return pc2ps, ps2pc, multi_pc | {ps2pc[p] for p in multi_ps if p in ps2pc}, g, rowed, ps2_func


def propose(pc2ps, ps2pc, g, rowed, ps2_func, skip=frozenset(), min_votes=1, allow_rowed=False):
    votes = collections.Counter()
    why = collections.defaultdict(list)
    for a_pc, a_ps in pc2ps.items():
        if a_pc in skip:
            continue
        for k, label in ((0, 'callee'), (1, 'caller')):
            u1 = {x for x in g['pc'][k].get(a_pc, ()) if x not in pc2ps and x % 16 == 0 and (allow_rowed or x not in rowed)}
            u2 = {y for y in g['ps2'][k].get(a_ps, ()) if y not in ps2pc and y in ps2_func}
            if len(u1) == 1 and len(u2) == 1:
                x, y = next(iter(u1)), next(iter(u2))
                votes[(x, y)] += 1
                why[(x, y)].append(f'{label} of {a_pc:#x}')
    by_x, by_y = collections.defaultdict(set), collections.defaultdict(set)
    for (x, y) in votes:
        by_x[x].add(y); by_y[y].add(x)
    out = []
    for (x, y), v in votes.items():
        if (x, y) in getattr(load, 'refuted', ()):
            continue
        if v >= min_votes and len(by_x[x]) == 1 and len(by_y[y]) == 1:
            out.append((x, y, v, why[(x, y)]))
    return sorted(out)


def selftest(con, min_votes):
    pc2ps, ps2pc, ambiguous, g, rowed, ps2_func = load(con)
    import random
    random.seed(1)
    keys = [k for k in pc2ps if k not in ambiguous]
    sample = random.sample(keys, min(600, len(keys)))
    ok = wrong = none = 0
    wrongs = []
    for x in sample:
        y = pc2ps[x]
        p2 = {k: v for k, v in pc2ps.items() if k != x}
        s2 = {v: k for k, v in p2.items()}
        props = propose(p2, s2, g, rowed - {x}, ps2_func, min_votes=min_votes)
        hit = [p for p in props if p[0] == x or p[1] == y]
        if not hit:
            none += 1
        elif any(p[0] == x and p[1] == y for p in hit):
            ok += 1
        else:
            wrong += 1
            wrongs.append((x, y, hit[:2]))
    prec = ok / max(1, ok + wrong)
    print(f'leave-one-out on {len(sample)} known pairs (min_votes={min_votes}): '
          f'correct={ok} wrong={wrong} no-proposal={none} -> precision {100 * prec:.1f} %, recall {100 * ok / len(sample):.1f} %')
    for x, y, h in wrongs[:8]:
        print(f'  WRONG: true {x:#x}<->{y:#x}  proposed {[(hex(a), hex(b), v) for a, b, v, _ in h]}')
    return prec


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--selftest', action='store_true')
    ap.add_argument('--dry', action='store_true')
    ap.add_argument('--write', action='store_true')
    ap.add_argument('--min-votes', type=int, default=2)
    ap.add_argument('--include-unnamed-rows', action='store_true', help='also propose ledger rows w/o PS2 name (low precision)')
    ap.add_argument('-n', type=int, default=40)
    a = ap.parse_args()
    con = sqlite3.connect(DB)
    if a.selftest:
        selftest(con, a.min_votes)
        return 0
    pc2ps, ps2pc, _, g, rowed, ps2_func = load(con)
    if a.include_unnamed_rows:
        rowed = load.rowed_named
    props = propose(pc2ps, ps2pc, g, rowed, ps2_func, min_votes=a.min_votes)
    names = dict(con.execute("SELECT addr, name FROM ps2_symbol WHERE kind='func'").fetchall())
    print(f'{len(props)} proposals (min_votes={a.min_votes})')
    for x, y, v, w in props[:a.n]:
        print(f'  pc {x:#010x} <-> ps2 {y:#010x} votes={v} {names.get(y, "?")[:70]}')
    if a.write:
        n = 0
        with con:
            for x, y, v, w in props:
                own = con.execute("SELECT owner FROM ps2_symbol WHERE addr=? AND kind='func'", (y,)).fetchone()
                ev = f'callgraph bijection, {v} vote(s): ' + '; '.join(w[:4])
                cur = con.execute("INSERT OR IGNORE INTO sibling(kind,pc,ps2,ps2_name,owner,method,confidence,"
                                  "evidence,found_by) VALUES('func',?,?,?,?,'callgraph','candidate',?,'propagate')",
                                  (x, y, names.get(y), own[0] if own else None, ev[:400]))
                n += cur.rowcount
        print(f'inserted {n} candidates')
    return 0


if __name__ == '__main__':
    sys.exit(main())
