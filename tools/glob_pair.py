#!/usr/bin/env python3
"""glob_pair.py - deterministic PC<->PS2 GLOBAL / VTABLE sibling discovery. No LLM. Read-only on binaries.

Signals (all derived from the binaries + already-paired functions):
  VTABLE  PS2 vtable slots (ELF bytes at the LR2.MAP .vtables symbol, +8 header) map through function
          siblings to PC functions; a PC .rdata pointer run containing those PC functions in the same
          slot order is the PC vtable. Strong (slot-order agreement), scored by #agreeing slots.
  ACCESS  For every paired function (legacy/confirmed, both addresses): the data symbols it touches.
          PS2: MIPS lui+lo pairs and gp-relative (gp from LR2.MAP `_gp`) resolved to the CONTAINING
          ps2 data symbol. PC: absolute operands in the cached dumpbin disasm inside data sections.
          Co-access votes, weighted 1/(|G_pc|*|G_ps2|) per function; accepted only as MUTUAL best match,
          score >= --min-score and support from >= --min-funcs distinct functions.
Writes `candidate` siblings (kind=vtable|global, method=vtable|callgraph, found_by=glob_pair).

  python tools/glob_pair.py --dry [-n 40]       show proposals
  python tools/glob_pair.py --write             insert candidates
  python tools/glob_pair.py --check             agreement with the few ground-truth PC names (__vt__X)
"""
import argparse, bisect, collections, os, re, sqlite3, struct, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DB = os.path.join(ROOT, 'docs', 'evidence', '_db', 'lr2.sqlite')
ELF = os.path.join(ROOT, 'docs', 'reference', 'LR2', 'SLES_504.43')
MAP = os.path.join(ROOT, 'docs', 'reference', 'LR2.MAP')
sys.path.insert(0, os.path.join(ROOT, 'tools'))


# ------------------------------------------------------------------ PS2 ELF
class Elf:
    def __init__(self, path):
        self.d = open(path, 'rb').read()
        phoff, = struct.unpack_from('<I', self.d, 0x1c)
        phes, phn = struct.unpack_from('<HH', self.d, 0x2a)
        self.segs = []
        for i in range(phn):
            t, off, va, _, fsz, msz, fl, _ = struct.unpack_from('<8I', self.d, phoff + i * phes)
            if t == 1:
                self.segs.append((va, off, fsz, fl))

    def word(self, va):
        for s, off, fsz, _ in self.segs:
            if s <= va < s + fsz - 3:
                return struct.unpack_from('<I', self.d, off + va - s)[0]
        return None

    def text(self):
        for s, off, fsz, fl in self.segs:
            if fl & 1:
                yield s, off, fsz


def gp_value():
    for line in open(MAP, encoding='latin-1'):
        m = re.match(r'^#>([0-9A-F]{8})\s+_gp\b', line.strip())
        if m:
            return int(m[1], 16)
    raise SystemExit('_gp not found in LR2.MAP')


def sext16(v):
    return v - 0x10000 if v & 0x8000 else v


LO_OPS = {0x09: 'addiu', 0x20: 'lb', 0x21: 'lh', 0x23: 'lw', 0x24: 'lbu', 0x25: 'lhu', 0x28: 'sb', 0x29: 'sh',
          0x2b: 'sw', 0x31: 'lwc1', 0x39: 'swc1', 0x37: 'ld', 0x3f: 'sd', 0x1e: 'lq', 0x1f: 'sq', 0x0d: 'ori'}


def ps2_access(elf, funcs, gp):
    """funcs: {addr: size}. Returns {func: set(abs data addr)} via lui/lo tracking + gp-relative."""
    out = collections.defaultdict(set)
    for fa, sz in funcs.items():
        lui = {}
        for va in range(fa, fa + sz, 4):
            w = elf.word(va)
            if w is None:
                break
            op, rs, rt, imm = w >> 26, (w >> 21) & 31, (w >> 16) & 31, w & 0xffff
            if op == 0x0f:                       # lui rt, imm
                lui[rt] = imm << 16
                continue
            if op in LO_OPS:
                if rs == 28:                     # gp-relative
                    out[fa].add((gp + sext16(imm)) & 0xffffffff)
                elif rs in lui:
                    a = (lui[rs] + (imm if op == 0x0d else sext16(imm))) & 0xffffffff
                    out[fa].add(a)
                    if op in (0x09, 0x0d) and rt == rs:
                        lui.pop(rs, None)
            if op == 0 and (w & 0x3f) in (8, 9):  # jr/jalr: block end-ish, keep (delay slot uses)
                pass
            if op in (2, 3):                     # j/jal clobber caller-saved temps after delay slot
                for r in list(lui):
                    if r in range(1, 16) or r in (24, 25):
                        lui.pop(r, None)
    return out


# ------------------------------------------------------------------ PC
def pe_sections(path):
    d = open(path, 'rb').read(4096)
    pe, = struct.unpack_from('<I', d, 0x3c)
    nsec, = struct.unpack_from('<H', d, pe + 6)
    optsz, = struct.unpack_from('<H', d, pe + 20)
    base, = struct.unpack_from('<I', d, pe + 24 + 28)
    secs = []
    for i in range(nsec):
        o = pe + 24 + optsz + i * 40
        name = d[o:o + 8].rstrip(b'\0').decode('latin-1')
        vsz, va, rsz, roff = struct.unpack_from('<IIII', d, o + 8)
        secs.append((name, base + va, base + va + max(vsz, rsz), roff, rsz))
    return secs


def pc_access(lines, funcs, data_ranges):
    starts = sorted(funcs)
    ends = {a: a + max(funcs[a] or 1, 1) for a in starts}
    addr_re = re.compile(r'\b([0-9A-F]{6,8})h\b')
    line_re = re.compile(r'^\s*([0-9A-F]{8}): ')
    inrange = lambda a: any(lo <= a < hi for lo, hi in data_ranges)
    out = collections.defaultdict(set)
    for ln in lines:
        m = line_re.match(ln)
        if not m:
            continue
        site = int(m[1], 16)
        k = bisect.bisect_right(starts, site) - 1
        if k < 0 or site >= ends[starts[k]]:
            continue
        ins = ln[m.end():]
        if ' call ' in ins or ' j' in ins[:30]:
            continue
        for h in addr_re.findall(ins):
            a = int(h, 16)
            if inrange(a):
                out[starts[k]].add(a)
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--dry', action='store_true'); ap.add_argument('--write', action='store_true')
    ap.add_argument('--check', action='store_true')
    ap.add_argument('--min-score', type=float, default=1.0)
    ap.add_argument('--min-funcs', type=int, default=2)
    ap.add_argument('-n', type=int, default=30)
    a = ap.parse_args()
    con = sqlite3.connect(DB)
    import match_function_2 as M
    elf, gp = Elf(ELF), gp_value()

    pairs = con.execute("SELECT pc, ps2 FROM sibling WHERE kind='func' AND ps2 IS NOT NULL "
                        "AND confidence IN ('legacy','confirmed')").fetchall()
    pc2ps = dict(pairs)
    ps2pc = {}
    for pc, ps in pairs:
        ps2pc.setdefault(ps, pc)

    # PS2 data symbols (interval index)
    dsyms = con.execute("SELECT addr, size, name, kind, section, owner FROM ps2_symbol WHERE kind IN "
                        "('data','vtable','rtti','literal') AND size>0 ORDER BY addr").fetchall()
    dstart = [r[0] for r in dsyms]

    def ps2_sym(addr):
        k = bisect.bisect_right(dstart, addr) - 1
        if k >= 0 and dsyms[k][0] <= addr < dsyms[k][0] + dsyms[k][1]:
            return dsyms[k]
        return None

    proposals = []   # (kind, pc, ps2, score, nfuncs, evidence)

    # ---------------- VTABLES
    secs = pe_sections(M.OG_EXE)
    exe = open(M.OG_EXE, 'rb').read()
    pcf = {r[0] for r in con.execute('SELECT addr FROM pc_func')}
    rdata = [s for s in secs if s[0] in ('.rdata', '.data')]
    # PC pointer runs: maximal runs of dwords that are PC function starts
    runs = []
    for name, lo, hi, roff, rsz in rdata:
        cur = []
        for off in range(0, rsz - 3, 4):
            v, = struct.unpack_from('<I', exe, roff + off)
            if v in pcf:
                cur.append((lo + off, v))
            else:
                if len(cur) >= 2:
                    runs.append(cur)
                cur = []
        if len(cur) >= 2:
            runs.append(cur)
    slot_index = collections.defaultdict(list)   # pc func -> [(run#, slot#)]
    for ri, run in enumerate(runs):
        for si, (_, v) in enumerate(run):
            slot_index[v].append((ri, si))
    for vaddr, vsz, vname, _, _, owner in [r for r in dsyms if r[3] == 'vtable']:
        slots = [elf.word(vaddr + 8 + 4 * i) for i in range((vsz - 8) // 4)]
        votes = collections.Counter()
        known = 0
        for i, s in enumerate(slots):
            pc = ps2pc.get(s)
            if pc is None:
                continue
            known += 1
            for ri, si in slot_index.get(pc, ()):
                votes[(ri, si - i)] += 1            # same base offset => same vtable
        if not votes:
            continue
        (ri, base), v = votes.most_common(1)[0]
        second = votes.most_common(2)[1][1] if len(votes) > 1 else 0
        if v >= 2 and v > second and base >= 0:
            pc_vt = runs[ri][base][0] if base < len(runs[ri]) else None
            if pc_vt:
                proposals.append(('vtable', pc_vt, vaddr, float(v), known,
                                  f'{v}/{known} paired slots agree in order (PC run of {len(runs[ri])}); {vname}'))

    # ---------------- ACCESS (data globals)
    ps2_funcs = {ps: sz for ps, sz in con.execute("SELECT addr, size FROM ps2_symbol WHERE kind='func' AND size>0")
                 if ps in ps2pc}
    pacc = ps2_access(elf, ps2_funcs, gp)
    data_ranges = [(lo, hi) for name, lo, hi, _, _ in secs if name in ('.rdata', '.data', '.bss', '.idata') or
                   name.startswith('.data')]
    pcfuncs = {pc: sz for pc, sz in con.execute('SELECT addr, size FROM pc_func') if pc in pc2ps}
    cacc = pc_access(M.og_disasm_cached(), pcfuncs, data_ranges)
    score = collections.defaultdict(float)
    support = collections.defaultdict(set)
    for pc, ps in pairs:
        g1 = {x for x in cacc.get(pc, ())}
        # PS2 accesses keep their OFFSET inside the containing symbol: a field of a global object is
        # addressed absolutely on both sides (sym+off). The PC candidate BASE is then x - off.
        # (27.11.2026: without this, gTheGameManager paired with a member at +0x78 instead of the object.)
        g2 = set()
        for y in pacc.get(ps, ()):
            s = ps2_sym(y)
            if s and s[3] in ('data', 'vtable', 'rtti'):   # named data only; literals are pooled differently
                g2.add((s[0], y - s[0]))
        if not g1 or not g2 or len(g1) * len(g2) > 400:
            continue
        w = 1.0 / (len(g1) * len(g2))
        for x in g1:
            for y, off in g2:
                if x - off < 0x400000:
                    continue
                score[(x - off, y)] += w
                support[(x - off, y)].add(pc)
    best_x, best_y = {}, {}
    for (x, y), s in score.items():
        if s > best_x.get(x, (0, None))[0]:
            best_x[x] = (s, y)
        if s > best_y.get(y, (0, None))[0]:
            best_y[y] = (s, x)
    vt_ps2 = {p[2] for p in proposals}
    for (x, y), s in score.items():
        if best_x[x][1] == y and best_y[y][1] == x and s >= a.min_score and len(support[(x, y)]) >= a.min_funcs \
                and y not in vt_ps2:
            proposals.append(('global', x, y, round(s, 2), len(support[(x, y)]),
                              f'co-access score {s:.2f} over {len(support[(x, y)])} paired fns, e.g. '
                              + ','.join(f'{f:#x}' for f in sorted(support[(x, y)])[:3])))

    names = {r[0]: r[2] for r in dsyms}
    owners = {r[0]: r[5] for r in dsyms}
    print(f'{sum(p[0] == "vtable" for p in proposals)} vtable + {sum(p[0] == "global" for p in proposals)} global proposals')
    if a.check:
        gt = dict(con.execute("SELECT addr, name FROM pc_global WHERE name LIKE '__vt__%'").fetchall())
        for kind, x, y, s, n, ev in proposals:
            if x in gt:
                print(f'  CHECK {gt[x]} @ {x:#x} -> {names.get(y)}  {"OK" if gt[x][6:] + "::__vt" == names.get(y) else "MISMATCH"}')
    for kind, x, y, s, n, ev in sorted(proposals, key=lambda p: -p[3])[:a.n]:
        print(f'  {kind:6} pc {x:#010x} <-> ps2 {y:#010x} score={s:<6} n={n:<3} {str(names.get(y))[:50]} | {owners.get(y)}')
    # 03.12.2026: re-runnable as an auto_pipeline stage. A proposal whose exact triple already exists (any
    # confidence -- refuted triples must never come back) is skipped by the unique index; one that CONTRADICTS
    # an established pairing (pc or ps2 already legacy/confirmed with a DIFFERENT partner, same kind) is not
    # inserted but reported, so the verifier queue only ever receives genuinely new leads.
    # The kind comes from the PS2 SYMBOL (a .vtables entry found by co-access is still a vtable), and global and
    # vtable rows are one namespace for the duplicate/contradiction test -- otherwise a row re-kinded by hand
    # (sib_static_check MISKIND) comes straight back under the old kind.
    vt_syms = {r[0] for r in dsyms if r[3] == 'vtable'}
    proposals = [('vtable' if p[2] in vt_syms else p[0],) + tuple(p[1:]) for p in proposals]
    g = lambda k: 'func' if k == 'func' else 'data'
    have = {(g(k), pc, ps) for k, pc, ps in con.execute("SELECT kind, pc, ps2 FROM sibling")}
    est_pc, est_ps2 = {}, {}
    for kind, pc, ps in con.execute("SELECT kind, pc, ps2 FROM sibling WHERE confidence IN ('legacy','confirmed')"):
        est_pc.setdefault((g(kind), pc), ps)
        est_ps2.setdefault((g(kind), ps), pc)
    new = [p for p in proposals if (g(p[0]), p[1], p[2]) not in have]
    conflicts = [p for p in new if est_pc.get((g(p[0]), p[1]), p[2]) != p[2] or est_ps2.get((g(p[0]), p[2]), p[1]) != p[1]]
    print(f'new (not yet in the index): {len(new)}; of those contradicting an established pairing: {len(conflicts)}')
    for kind, x, y, s, n, ev in conflicts[:a.n]:
        print(f'  CONFLICT {kind:6} pc {x:#010x} <-> ps2 {y:#010x} {str(names.get(y))[:40]} '
              f'(established: pc->{est_pc.get((kind, x))}, ps2->{est_ps2.get((kind, y))})')
    if a.write:
        ins = 0
        conflict_set = {(p[0], p[1], p[2]) for p in conflicts}
        with con:
            for kind, x, y, s, n, ev in new:
                if (kind, x, y) in conflict_set:
                    continue
                cur = con.execute("INSERT OR IGNORE INTO sibling(kind,pc,ps2,ps2_name,owner,method,confidence,evidence,"
                                  "found_by) VALUES(?,?,?,?,?,?, 'candidate', ?, 'glob_pair')",
                                  (kind, x, y, names.get(y), owners.get(y), 'vtable' if kind == 'vtable' else 'callgraph',
                                   ev[:400]))
                ins += cur.rowcount
        print(f'inserted {ins} candidates')


if __name__ == '__main__':
    main()
