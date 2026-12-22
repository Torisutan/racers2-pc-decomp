#!/usr/bin/env python3
"""derive_var_extents.py - place unpaired PS2 data variables at their PC address by reloc voting (built 2026-12-05).

WHY. audit_boundaries' SPLIT-VARIABLE check (glob_inside_var) needs a dev variable's PC start + extent. Until now
only the CONFIRMED PC<->PS2 global siblings supplied that (83 of ~2000 PS2 data symbols), so a member declared as
its own global inside any other variable was invisible (open item split-variables, plan phase A1).

HOW. The PS2 twin of a PC function touches the same globals at the same member offsets. For every PC<->PS2
function sibling pair (confirmed + legacy):
  PS2 side: a linear MIPS walk resolves absolute data addresses (`lui` + `addiu`/load/store, and loads/stores
            off a register that holds such an address -> symbol + member offset) against LR2.MAP data symbols
            (kind=data, size > 8; small .sdata/.sbss scalars cannot contain a split member);
  PC side:  every absolute data address the x86 body uses (mem operand without base register, immediates).
Each (PS2 symbol S, offset off) x (PC address a) of the SAME pair votes B = a - off for S. The true base collects
votes from many pairs and offsets; wrong combinations scatter. A base is accepted only with >= MIN_FUNCS distinct
supporting pairs, >= MIN_OFFS distinct offsets OR an off-0 vote, a clear margin over the runner-up, and no other
symbol winning the same base. Extent = PS2 size, capped at the next placed variable (ABI drift).

CONTROL (every run): the same derivation is scored against the CONFIRMED global siblings; if precision drops
below PREC_MIN the tool refuses to write (a blind or noisy voter would invent split variables).

OUTPUT: docs/evidence/_audit/var_extents.json  [{pc, extent, ps2, name, funcs, offs, examples}] -- read by
audit_boundaries.sibling_variables() next to the confirmed siblings (confirmed wins on a conflict).

  python tools/derive_var_extents.py            derive + control + write
  python tools/derive_var_extents.py --show N   print the N best placements
  python tools/derive_var_extents.py --stage    also enter new placements as sibling candidates (kind=global,
                                                method=reloc-vote) for sibling-verifier
"""
import argparse
import bisect
import collections
import json
import re
import os
import sqlite3
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
DB = os.path.join(ROOT, 'docs', 'evidence', '_db', 'lr2.sqlite')
OUT = os.path.join(ROOT, 'docs', 'evidence', '_audit', 'var_extents.json')
PC_EXE = os.path.join(ROOT, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
PS2_ELF = os.path.join(ROOT, 'docs', 'reference', 'LR2', 'SLES_504.43')

PC_DATA = (0x0052f000, 0x00700000)
MIN_SIZE = 9          # PS2 variables of 8 bytes or less cannot hold a separately declared member worth a check
MIN_FUNCS = 2
MIN_OFFS = 2
MARGIN = 2.0          # best support must be >= MARGIN x the runner-up's
PREC_MIN = 0.95
PS2_GP = 0x003A9170   # LR2.MAP: _gp (linker command file) -- small .sdata/.sbss globals are gp-relative
KEEP_ACROSS_CALL = {'s0', 's1', 's2', 's3', 's4', 's5', 's6', 's7', 'gp', 'sp', 'fp', 's8'}


def norm_name(n):
    """`cEventList::m_Keyword` / `g_zoomFuncs` / `ZoomFuncs` / `defaultAIName$1957` -> comparable key."""
    n = n.split('::')[-1].split('$')[0]
    for p in ('g_', 's_', 'm_'):
        if n.startswith(p):
            n = n[len(p):]
            break
    return n.replace('_', '').lower()


def sext16(v):
    v &= 0xffff
    return v - 0x10000 if v & 0x8000 else v


def ps2_refs(insns):
    """Absolute data addresses a MIPS body touches: [(addr, is_base)] -- is_base: the address itself was formed
    (lui+addiu / lui+mem), as opposed to base+disp through a register already holding a formed address."""
    import capstone
    from capstone import mips as M
    hi, adr, out = {}, {}, []
    for i in insns:
        mn = i.mnemonic
        ops = i.operands
        try:
            if mn == 'lui' and len(ops) == 2:
                r = i.reg_name(ops[0].reg)
                hi[r] = (ops[1].imm & 0xffff) << 16
                adr.pop(r, None)
                continue
            if mn in ('addiu', 'addi', 'daddiu') and len(ops) == 3 and ops[2].type == M.MIPS_OP_IMM:
                rt, rs = i.reg_name(ops[0].reg), i.reg_name(ops[1].reg)
                if rs in hi:
                    a = hi[rs] + sext16(ops[2].imm)
                    out.append((a, True))
                    hi.pop(rt, None)
                    adr[rt] = a
                    continue
                if rs == 'gp':
                    a = PS2_GP + sext16(ops[2].imm)
                    out.append((a, True))
                    hi.pop(rt, None)
                    adr[rt] = a
                    continue
                if rs in adr:
                    a = adr[rs] + sext16(ops[2].imm)
                    out.append((a, False))
                    hi.pop(rt, None)
                    adr[rt] = a
                    continue
            mem = [o for o in ops if o.type == M.MIPS_OP_MEM]
            if mem:
                b = i.reg_name(mem[0].mem.base)
                if b == 'gp':
                    out.append((PS2_GP + sext16(mem[0].mem.disp), True))
                elif b in hi:
                    out.append((hi[b] + sext16(mem[0].mem.disp), True))
                elif b in adr:
                    out.append((adr[b] + sext16(mem[0].mem.disp), False))
            if capstone.CS_GRP_CALL in i.groups:
                for d in (hi, adr):
                    for r in [r for r in d if r not in KEEP_ACROSS_CALL]:
                        d.pop(r)
                continue
            try:
                _, wr = i.regs_access()
            except capstone.CsError:
                wr = [o.reg for o in ops[:1] if o.type == M.MIPS_OP_REG] if not mem or mn.startswith('l') else []
            for w in wr:
                n = i.reg_name(w)
                hi.pop(n, None)
                adr.pop(n, None)
        except (capstone.CsError, AttributeError, IndexError):
            continue
    return out


def pc_refs(insns):
    import capstone
    from capstone import x86 as X
    out = set()
    for i in insns:
        try:
            for o in i.operands:
                if o.type == X.X86_OP_MEM and o.mem.base == 0:
                    v = o.mem.disp & 0xffffffff
                elif o.type == X.X86_OP_IMM:
                    v = o.imm & 0xffffffff
                else:
                    continue
                if PC_DATA[0] <= v < PC_DATA[1]:
                    out.add(v)
        except capstone.CsError:
            continue
    return out


def load_inputs(con):
    pairs = con.execute(
        "SELECT s.pc, s.ps2, f.size, p.size FROM sibling s "
        "JOIN fn f ON f.pc = s.pc JOIN ps2_symbol p ON p.addr = s.ps2 AND p.kind = 'func' "
        "WHERE s.kind = 'func' AND s.confidence IN ('confirmed', 'legacy') AND s.ps2 IS NOT NULL "
        "AND f.size > 0 AND p.size > 0").fetchall()
    # EVERY data symbol votes and is explained away (a 4-byte gp-relative static left out would have its PC
    # references credited to a neighbour -- control case cEventList::m_Keyword vs m_TimeStamp); only variables of
    # MIN_SIZE+ bytes are WRITTEN, since only those can hold a separately declared member.
    syms = con.execute("SELECT addr, size, name, section FROM ps2_symbol WHERE kind = 'data' AND size > 0 "
                       "AND section IN ('.bss', '.data', '.rodata', '.sbss', '.sdata') ORDER BY addr").fetchall()
    confirmed = {ps2: (pc, size) for pc, ps2, size in con.execute(
        "SELECT s.pc, s.ps2, p.size FROM sibling s JOIN ps2_symbol p ON p.addr = s.ps2 "
        "WHERE s.kind = 'global' AND s.confidence = 'confirmed' AND s.ps2 IS NOT NULL")}
    return sorted(set(pairs)), syms, confirmed


def load_control_vtables(con):
    """CONTROL ONLY: confirmed vtable siblings as extra (PS2 sym, size, name, section) + {ps2: (pc, size)}.
    A ctor forms its vtable's address on both sides (lui/addiu vs an immediate), so a vtable is a clean test of
    the base-placement vote. Never written as a variable (an MWCC vtable's size says nothing about the PC one)."""
    rows = con.execute("SELECT s.pc, s.ps2, p.size, p.name FROM sibling s JOIN ps2_symbol p ON p.addr = s.ps2 "
                       "WHERE s.kind = 'vtable' AND s.confidence = 'confirmed' AND p.size >= ?", (MIN_SIZE,)).fetchall()
    return [(ps2, size, name, '.rodata') for _pc, ps2, size, name in rows], {ps2: (pc, size) for pc, ps2, size, _ in rows}


class _Bin:
    """Dependency-free reader (no pefile / pyelftools): PE sections or ELF PT_LOAD segments -> capstone."""
    def __init__(self, raw, segs, md):
        self.raw, self.segs, self.md = raw, segs, md
        md.detail = True
        md.skipdata = True

    def disasm(self, va, size):
        for vaddr, off, n in self.segs:
            if vaddr <= va < vaddr + n:
                o = off + va - vaddr
                return [i for i in self.md.disasm(self.raw[o:o + min(size, vaddr + n - va)], va) if i.id != 0]
        return []


def binaries():
    import struct
    import capstone
    from ps2_calls import load_elf
    raw = open(PC_EXE, 'rb').read()
    pe = struct.unpack_from('<I', raw, 0x3c)[0]
    nsec, = struct.unpack_from('<H', raw, pe + 6)
    opt, = struct.unpack_from('<H', raw, pe + 20)
    base, = struct.unpack_from('<I', raw, pe + 24 + 28)
    segs = []
    for k in range(nsec):
        o = pe + 24 + opt + 40 * k
        _vs, rva, rawsz, rawptr = struct.unpack_from('<IIII', raw, o + 8)
        segs.append((base + rva, rawptr, rawsz))
    pc = _Bin(raw, segs, capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32))
    pc.sections = {}
    for k in range(nsec):
        o = pe + 24 + opt + 40 * k
        nm = raw[o:o + 8].rstrip(b'\0').decode('latin-1')
        vs, rva = struct.unpack_from('<II', raw, o + 8)
        pc.sections[nm] = (base + rva, base + rva + vs)
    eraw, esegs = load_elf(PS2_ELF)
    ps2 = _Bin(eraw, esegs, capstone.Cs(capstone.CS_ARCH_MIPS, capstone.CS_MODE_MIPS32 + capstone.CS_MODE_LITTLE_ENDIAN))
    return pc, ps2


RO_PS2 = ('.rodata',)
SEC = {}


def sec_class_ps2(section):
    return 'ro' if section in RO_PS2 else 'rw'


def extract(pairs, syms):
    """Per sibling pair: (pid, PC absolute data refs, PS2 refs resolved to (symbol, offset)). Disassembly once.
    PC refs are tagged 'ro' (.rdata) / 'rw' (.data, incl. its bss tail): a PS2 .rodata variable can only live in
    PC .rdata and a .data/.bss one only in PC .data -- this drops the PC float/string constant references that
    have no PS2 counterpart (MIPS builds float immediates with lui)."""
    pc, ps2 = binaries()
    rd, dd = pc.sections.get('.rdata'), pc.sections.get('.data')

    def cls(a):
        if rd and rd[0] <= a < rd[1]:
            return 'ro'
        if dd and dd[0] <= a < dd[1]:
            return 'rw'
        return None

    starts = [s[0] for s in syms]
    out = []
    for pid, (pva, sva, psz, ssz) in enumerate(pairs):
        refs1 = {(a, cls(a)) for a in pc_refs(pc.disasm(pva, psz)) if cls(a)}
        if not refs1:
            continue
        refs2 = set()
        for a, _ in ps2_refs(ps2.disasm(sva, ssz)):
            k = bisect.bisect_right(starts, a) - 1
            if k >= 0 and syms[k][0] <= a < syms[k][0] + syms[k][1]:
                refs2.add((syms[k][0], a - syms[k][0]))
        if refs2:
            out.append((pid, pva, sva, refs1, refs2))
    return out


def vote(work, placed):
    """placed: {ps2 sym: (pc base, pc extent)}. A pair's PS2 refs to a placed symbol, and its PC refs inside a
    placed PC extent, are EXPLAINED and cast no votes (evidence elimination)."""
    spans = sorted((b, b + e) for b, e in placed.values())
    lo = [s[0] for s in spans]

    def explained_pc(a):
        k = bisect.bisect_right(lo, a) - 1
        return k >= 0 and spans[k][0] <= a < spans[k][1]

    votes = collections.defaultdict(lambda: collections.defaultdict(lambda: [set(), set(), [], 0]))
    for pid, pva, sva, refs1, refs2 in work:
        r1 = [(a, c) for a, c in refs1 if not explained_pc(a)]
        open_syms = collections.defaultdict(set)
        for s_addr, off in refs2:
            if s_addr not in placed:
                open_syms[s_addr].add(off)
        for s_addr, offs in open_syms.items():
            want = SEC[s_addr]
            cand = [a for a, c in r1 if c == want or want == 'ro']   # PS2 .rodata may be PC .data (cAtomPhysics::PhysicsFPS)
            for off in offs:
                for a in cand:
                    b = a - off
                    v = votes[s_addr][b]
                    v[0].add(pid)
                    v[1].add(off)
                    if len(v[2]) < 3:
                        v[2].append('pc 0x%08x / ps2 0x%08x +0x%x' % (pva, sva, off))
            # SOLE RESIDUAL: this pair's only unplaced PS2 variable, and exactly one PC base explains EVERY one of
            # its offsets among the pair's unexplained same-section refs -> strong single-pair support
            if len(open_syms) == 1:
                cs = set(cand)
                bases = {a - o for o in offs for a in cand}
                full = [b for b in bases if all(b + o in cs for o in offs)]
                if len(full) == 1 and (len(offs) >= 2 or len(cand) == 1):
                    votes[s_addr][full[0]][3] += 1
    return votes


def pick(votes):
    win = {}
    for s_addr, cand in votes.items():
        ranked = sorted(cand.items(), key=lambda kv: (len(kv[1][0]), len(kv[1][1])), reverse=True)
        b, (funcs, offs, ex, solo) = ranked[0]
        second = len(ranked[1][1][0]) if len(ranked) > 1 else 0
        solo_other = any(v[3] for bb, v in ranked[1:])
        if solo and not solo_other:
            win[s_addr] = (b, len(funcs), sorted(offs), ex + ['sole-residual x%d' % solo])
            continue
        if len(funcs) < MIN_FUNCS or len(funcs) < MARGIN * second:
            continue
        if len(offs) < MIN_OFFS and 0 not in offs:
            continue
        win[s_addr] = (b, len(funcs), sorted(offs), ex)
    return win


def decide(work, syms, seeds):
    """Rounds of vote -> accept -> explain away, strongest first, until nothing new passes.
    seeds: {ps2 sym: (pc base, extent)} placed up front (the confirmed siblings in production)."""
    meta = {s[0]: s for s in syms}
    SEC.update({s[0]: sec_class_ps2(s[3]) for s in syms})
    placed = dict(seeds)
    found = {}
    while True:
        win = pick(vote(work, placed))
        taken = [(b, b + meta[s][1]) for s, (b, e) in ((s, placed[s]) for s in placed) if s in meta]
        new = 0
        for s_addr, (b, nf, offs, ex) in sorted(win.items(), key=lambda kv: -kv[1][1]):
            ext = meta[s_addr][1]
            if any(t0 <= b < t1 or b <= t0 < b + ext for t0, t1 in taken):
                continue                      # collides with a placed variable: leave it for a later round
            placed[s_addr] = (b, ext)
            taken.append((b, b + ext))
            found[s_addr] = (b, nf, offs, ex)
            new += 1
        if not new:
            break
    out = []
    for s_addr, (b, nf, offs, ex) in found.items():
        _, size, name, _sec = meta[s_addr]
        out.append({'pc': b, 'ps2': s_addr, 'name': name, 'ps2_size': size, 'funcs': nf,
                    'offs': ['0x%x' % o for o in offs[:12]], 'examples': ex})
    out.sort(key=lambda r: r['pc'])
    starts = sorted([r['pc'] for r in out] + [b for b, _ in seeds.values()])
    for r in out:                          # extent = PS2 size capped at the next placed variable (ABI drift)
        k = bisect.bisect_right(starts, r['pc'])
        nxt = starts[k] if k < len(starts) else r['pc'] + r['ps2_size']
        r['extent'] = min(r['ps2_size'], nxt - r['pc'])
    return out

def control_breakdown(placed, confirmed, vt):
    """{group: [hit, judged]} by kind (variable/vtable), written size class and acceptance rule."""
    g = collections.defaultdict(lambda: [0, 0])
    for r in placed:
        if r['ps2'] not in confirmed:
            continue
        ok = r['pc'] == confirmed[r['ps2']][0]
        rule = 'sole' if any(str(e).startswith('sole-residual') for e in r['examples']) else 'vote'
        kind = 'vtable' if r['ps2'] in vt else ('var>=%d' % MIN_SIZE if r['ps2_size'] >= MIN_SIZE else 'var<%d' % MIN_SIZE)
        for key in (kind + '/' + rule, kind):
            g[key][0] += ok
            g[key][1] += 1
    return dict(g)


def control(placed, confirmed):
    """precision/recall of the placements against the CONFIRMED global siblings."""
    by_ps2 = {r['ps2']: r['pc'] for r in placed}
    hit = [s for s in confirmed if s in by_ps2 and by_ps2[s] == confirmed[s][0]]
    wrong = [s for s in confirmed if s in by_ps2 and by_ps2[s] != confirmed[s][0]]
    judged = len(hit) + len(wrong)
    return (len(hit) / judged if judged else 0.0), judged, len(confirmed), wrong


PTMF_TYPEDEF = re.compile(r'typedef\s+[^;()]*\(\s*\w+\s*::\s*\*\s*(\w+)\s*\)\s*\(')
PTMF_PS2, PTMF_PC = 12, 4


def ptmf_arrays(texts):
    """Normalized names of the arrays our source declares with a member-function-pointer element type. Such an
    element is 12 bytes on the PS2 and 4 on the PC (single inheritance), so the LR2.MAP size is not the PC size.
    Proof: ZoomFuncs, LR2.MAP 108 bytes = 9 * 12; PC 0x00532530 holds nine code pointers, and 0x00532554 is a float."""
    types = {m for x in texts for m in PTMF_TYPEDEF.findall(x)}
    if not types:
        return set()
    decl = re.compile(r'^\s*(?:extern\s+|static\s+)?(?:const\s+)?(?:%s)\s+(?:\w+::)?(\w+)\s*\[' % '|'.join(sorted(types)), re.M)
    return {norm_name(n) for x in texts for n in decl.findall(x)}


def pc_size(r, ptmf):
    """LR2.MAP size, converted to the PC element size for member-function-pointer arrays."""
    if norm_name(r['name']) in ptmf and r['ps2_size'] % PTMF_PS2 == 0:
        return r['ps2_size'] // PTMF_PS2 * PTMF_PC
    return r['ps2_size']


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--show', type=int, default=0)
    ap.add_argument('--stage', action='store_true')
    a = ap.parse_args()
    con = sqlite3.connect(DB)
    pairs, syms, confirmed = load_inputs(con)
    vt_syms, vt_conf = load_control_vtables(con)
    csyms = sorted(syms + vt_syms)
    # CONTROL: derive with NO seeds over variables + confirmed vtables, score against every confirmed sibling
    # (the method, measured honestly; nothing it places here is written)
    allconf = {**confirmed, **vt_conf}
    cplaced = decide(extract(pairs, csyms), csyms, {})
    prec, judged, ncon, wrong = control(cplaced, allconf)
    bd = control_breakdown(cplaced, allconf, vt_conf)
    print('CONTROL by group: ' + '  '.join('%s %d/%d' % (k, v[0], v[1]) for k, v in sorted(bd.items())))
    work = extract(pairs, syms)
    print('pairs %d  ps2 data symbols %d (written: >=%dB)  | CONTROL vs confirmed siblings: %d/%d judged, '
          'precision %.1f%%' % (len(pairs), len(syms), MIN_SIZE, judged, ncon, prec * 100))
    for s in wrong:
        r = next(r for r in cplaced if r['ps2'] == s)
        print('  CONTROL MISS %s (%s): derived 0x%08x, confirmed 0x%08x  %s' % (
            r['name'], 'vtable' if s in vt_conf else 'variable', r['pc'], allconf[s][0], r['examples'][-1]))
    vh, vj = (sum(v[i] for k, v in bd.items() if k in ('var<%d' % MIN_SIZE, 'var>=%d' % MIN_SIZE)) for i in (0, 1))
    if judged < 30 or prec < PREC_MIN or not vj or vh < PREC_MIN * vj:
        print('REFUSED: the control is too weak or too noisy -- nothing written')
        return 1
    # Source declarations carrying a PS2 name (normalized, unique on both sides) -- independent evidence used
    # as SEEDS in production and as a NAME CONTROL on what is written.
    import audit_boundaries as AB
    claims = AB.scan_global_claims(AB.tree_files())
    src_at = collections.defaultdict(set)
    for ad, names in claims.items():
        for n in names:
            src_at[norm_name(n)].add(ad)
    ps2_by = collections.defaultdict(list)
    for s in syms:
        ps2_by[norm_name(s[2])].append(s)
    src_seeds = {}
    for k, ss in ps2_by.items():
        if len(ss) == 1 and len(src_at.get(k, ())) == 1 and ss[0][0] not in confirmed:
            src_seeds[ss[0][0]] = (next(iter(src_at[k])), max(ss[0][1], 1))
    # PRODUCTION: confirmed siblings + same-name source declarations are seeds; their references are explained up
    # front, so nothing they own can be credited to a neighbour
    seeds = dict(src_seeds)
    seeds.update({s: (pc, max(size, 1)) for s, (pc, size) in confirmed.items()})
    keep, dropped = [], []
    for r in decide(work, syms, seeds):
        if r['ps2_size'] < MIN_SIZE:
            continue
        where = src_at.get(norm_name(r['name']), set())
        if where and r['pc'] not in where:       # a same-named source declaration elsewhere: never write it
            dropped.append('%s derived 0x%08x, source declares it at %s' % (
                r['name'], r['pc'], ','.join('0x%08x' % x for x in sorted(where))))
            continue
        keep.append(r)
    # the seeded source-named variables are written too (their extents are what the split check needs)
    meta = {s[0]: s for s in syms}
    for s, (pc_, _z) in src_seeds.items():
        if meta[s][1] >= MIN_SIZE:
            keep.append({'pc': pc_, 'ps2': s, 'name': meta[s][2], 'ps2_size': meta[s][1], 'funcs': 0, 'offs': [],
                         'examples': ['source declaration with the PS2 name']})
    keep.sort(key=lambda r: r['pc'])
    # extent capped at the next PLACED variable only -- never at the next source declaration: that one may be
    # exactly the split member this extent exists to catch
    starts = sorted({r['pc'] for r in keep} | {pc for pc, _ in confirmed.values()} | {b for b, _ in seeds.values()})
    ptmf = ptmf_arrays([text for _, text in AB.tree_files()])
    for r in keep:
        size = pc_size(r, ptmf)
        k = bisect.bisect_right(starts, r['pc'])
        nxt = starts[k] if k < len(starts) else r['pc'] + size
        r['extent'] = min(size, nxt - r['pc'])
    agree = sum(1 for r in keep if r['funcs'] and norm_name(r['name']) in {norm_name(n) for n in claims.get(r['pc'], {})})
    print('NAME CONTROL: %d voted placements agree with a same-named source declaration, %d contradicted -> dropped'
          % (agree, len(dropped)))
    for d in dropped:
        print('  DROPPED ' + d)
    print('seeds: %d confirmed siblings + %d same-name source declarations' % (len(confirmed), len(src_seeds)))
    for r in keep[:a.show] if a.show else []:
        print('  0x%08x +%#x  %-34s funcs %d offs %s' % (r['pc'], r['extent'], r['name'], r['funcs'],
                                                         ','.join(r['offs'][:6])))
    with open(OUT, 'w', encoding='utf-8', newline='\n') as f:
        json.dump({'tool': 'derive_var_extents', 'control_precision': round(prec, 4), 'control_judged': judged,
                   'variables': keep}, f, indent=1)
        f.write('\n')
    print('written %s: %d derived variable(s) (confirmed siblings excluded)' % (os.path.relpath(OUT, ROOT), len(keep)))
    if a.stage:
        n = 0
        for r in keep:
            if con.execute("SELECT 1 FROM sibling WHERE kind='global' AND (pc=? OR ps2=?)", (r['pc'], r['ps2'])).fetchone():
                continue
            ev = 'reloc-vote: %d function pairs, offsets %s; e.g. %s' % (r['funcs'], ','.join(r['offs'][:6]),
                                                                        '; '.join(r['examples'][:2]))
            os.system('"%s" "%s" sib-add --pc 0x%x --ps2 0x%x --method reloc-vote --evidence "%s" --agent '
                      'derive_var_extents' % (sys.executable, os.path.join(HERE, 'lr2.py'), r['pc'], r['ps2'], ev))
            n += 1
        print('staged %d sibling candidate(s) for sibling-verifier' % n)
    return 0


if __name__ == '__main__':
    sys.exit(main())
