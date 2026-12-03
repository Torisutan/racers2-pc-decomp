#!/usr/bin/env python
"""Which residue entries are actually FINDABLE from the caller side, right now?

t971 and t972 each spent a tick on a target whose route turned out to be blocked - a caller
in `.init`, an unrowed twin, a gap holding more bodies than names. That is avoidable: the
same conditions can be screened over the WHOLE residue in one pass.

For every live is_work residue symbol this reports:
  * jal callers on PS2, and how many have a ROWED PC twin (0 usable twins = cannot look);
  * the INTERSECTION of those twins' unrowed PC callees, which is where the counterpart must
    be if it exists out of line.

A SINGLETON intersection is a candidate worth a tick. It is not an identification - the
generator only PROPOSES, and every candidate still needs arity, extent, ratio and callees read
before anything is claimed.

⛔⛔ AN EMPTY INTERSECTION IS *NOT* EVIDENCE OF INLINING - REFUTED BY MEASUREMENT AT t1050.
This file used to say it was, and 13 live residue symbols sit in that class. The counterexample
is Vector::Vector(float,float,float), PS2 0x00209A50: 55 jal sites, 14 rowed twins, EMPTY
intersection - and its PC body EXISTS, at 0x00404100, banked at t1049 off an 8-for-8 argument
alignment. Only 2 of those 14 twins call it. MSVC inlines a header inline at MOST sites and
leaves a call at a FEW, so the intersection measures the COMPILER'S INLINING APPETITE, not the
body's existence. EMPTY means CANNOT LOOK. Use --shared to see the distribution instead.

One pass over the PS2 image builds the whole jal-caller map, so this costs about the same as
screening a single symbol used to.

Usage:
    python tools/screen_findable.py            # ranked: singletons first
    python tools/screen_findable.py --all      # include blocked/empty ones
"""
import argparse
import importlib.util
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
ELF = os.path.join(REPO, 'docs', 'reference', 'LR2', 'SLES_504.43')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
TVA, TRO, TLEN = 0x00401000, 0x1000, 0x12DA08
SIZE = re.compile(r'^(?:0x)?([0-9A-Fa-f]{1,8})$')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--all', action='store_true')
    ap.add_argument('--top', type=int, default=40)
    ap.add_argument('--callers', help='list the named jal callers of this PS2 address')
    ap.add_argument('--callees', help='list the UNROWED PC callees of this rowed PC address')
    ap.add_argument('--shared', help='HISTOGRAM of callees shared by the PC twins of this PS2 '
                                     'address: an INLINED verdict needs a distribution, not an '
                                     'empty intersection')
    args = ap.parse_args()

    spec = importlib.util.spec_from_file_location('pick_residue', os.path.join(HERE, 'pick_residue.py'))
    pr = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(pr)
    g = pr.load_compiland_set()
    per = pr.text_rows(open(g['MAP'], 'rb').read().decode('latin-1', 'replace'))
    excluded = dict(g['PS2_ONLY_COMPILANDS'])
    excluded.update(pr.T963_PS2_ONLY)

    # WHOLE-IMAGE attribution (t989). The .text-only resolver below is kept ONLY as a control:
    # it returns None for a caller in .init/.ctor/.vutext, which silently threw away the fact
    # that t988's second call site was `__sinit_Splines.cpp` -- the static initializer of the
    # candidate's own compiland, i.e. evidence, not absence. Both are built and compared.
    vspec = importlib.util.spec_from_file_location('verify_candidate',
                                                   os.path.join(HERE, 'verify_candidate.py'))
    vc = importlib.util.module_from_spec(vspec)
    vspec.loader.exec_module(vc)
    table = vc.map_table(open(g['MAP'], 'rb').read().decode('latin-1', 'replace'))
    vc.controls(table, vc.resolver(table))
    who_img = vc.resolver(table)
    print('resolver controls PASS -- %d symbols across %d sections (.text-only would see %d)'
          % (len(table), len(set(r[2] for r in table)),
             len([r for r in table if r[2] == '.text'])))

    owner = sorted((int(a, 16), s, n, c) for c, e in per.items() for a, s, n in e)

    def who(x):
        """.text-only, range-checked. The CONTROL, not the instrument."""
        lo, hi, best = 0, len(owner) - 1, None
        while lo <= hi:
            m = (lo + hi) // 2
            if owner[m][0] <= x:
                best, lo = owner[m], m + 1
            else:
                hi = m - 1
        return best if best and best[0] <= x < best[0] + max(best[1], 4) else None

    # ---- ONE pass over the PS2 image: every jal target -> its call sites
    b = open(ELF, 'rb').read()
    ph = struct.unpack_from('<I', b, 28)[0]
    ps = struct.unpack_from('<H', b, 42)[0]
    pn = struct.unpack_from('<H', b, 44)[0]
    segs = [struct.unpack_from('<6I', b, ph + i * ps) for i in range(pn)]
    off, va, fsz = [(o, v, f) for t, o, v, _p, f, _m in segs if t == 1 and f][0]
    words = struct.unpack_from('<%dI' % (fsz // 4), b, off)
    callers = {}
    for i, w in enumerate(words):
        if (w >> 26) == 3:
            callers.setdefault((w & 0x03FFFFFF) << 2, []).append(va + i * 4)

    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']

    def ka(k):
        m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', k.split('#')[0])
        return int(m.group(1), 16) if m else None

    rowaddrs = set(a for a in (ka(k) for k in st) if a is not None)
    byname = {}
    for k, v in st.items():
        n = (v.get('ps2_name') or '').split(' [')[0].strip()
        if n:
            byname.setdefault(n, []).append((k, v))
    pe = open(PE, 'rb').read()
    cache = {}

    if args.callers:
        # LIST the jal callers of one PS2 address, named, with each caller's rowed PC twin.
        # The screen's summary line says "sites=10 twins=7 EMPTY -> inlined?", which PROPOSES
        # inlining; it does not show WHICH callers, so the positive PC-side account that an
        # INLINED verdict actually requires could not be written from it. This prints the list
        # so a twin can be opened and read.
        t = int(args.callers, 16)
        sites = callers.get(t, [])
        print('PS2 0x%08x -- %d jal call site(s)' % (t, len(sites)))
        seen = []
        for s in sites:
            # map_table rows are (addr, size, SECTION, SYMBOL, compiland) -- the name is [3].
            # Reading [2] printed ".text" for every caller, which the control caught only because
            # it also made every line look like a control mismatch.
            w = who_img(s)
            ctrl = who(s)
            nm, sec, comp = (w[3], w[2], w[4]) if w else (None, None, None)
            if nm and nm not in seen:
                seen.append(nm)
            agree = (ctrl is not None) == (w is not None and sec == '.text')
            print('   site 0x%08x  %-52s %-9s %s'
                  % (s, (nm or 'UNRESOLVED')[:52], sec or '', '' if agree else '[CONTROL DIFFERS]'))
        print('\n%d distinct caller(s); rowed PC twins:' % len(seen))
        for nm in seen:
            tw = byname.get(nm, [])
            if not tw:
                print('   %-58s NO ROWED TWIN' % nm[:58])
            for k, v in tw:
                print('   %-58s %s  %s  size %s'
                      % (nm[:58], k, v.get('state'), v.get('pc_size')))
        return 0

    total = {}

    def callees_mode(pcaddr):
        """The UNROWED PC callees of one rowed body, plus its total callee count.

        The sweep prints only the INTERSECTION across twins, so for a one-twin symbol it says
        "2 candidates" without saying which. An INLINED verdict needs the opposite reading: that
        NONE of the unrowed callees can be the missing function. That cannot be argued from a count.
        """
        hit = [(k, v) for k, v in st.items() if ka(k) == pcaddr]
        if not hit:
            print('0x%08x is not a rowed address' % pcaddr)
            return 1
        k, v = hit[0]
        un = unrowed_callees(k, v)
        print('%s  %s' % (k, (v.get('ps2_name') or '')[:70]))
        print('  size %s, %d distinct callees, %d of them UNROWED'
              % (v.get('pc_size'), total.get(k, 0), len(un)))
        for t in sorted(un):
            print('     UNROWED callee 0x%08x' % t)
        return 0

    # NOTE: dispatch happens AFTER unrowed_callees() is defined, below. Putting it here read fine
    # because the NEGATIVE control (unrowed address) returns before touching it; only the positive
    # control exposed the NameError.

    def unrowed_callees(k, v):
        """Unrowed .text callees of a rowed body. ALSO records the body's TOTAL callee count in
        `total`, because a SINGLETON is only as good as the twin that produced it (t1001).

        t1000 spent a tick on a singleton that came from cGameManager::InitialiseObject - 0xcaf
        bytes, 41 callees - and the one unrowed callee was an unrelated PC-only path builder. The
        singletons that turned out RIGHT came from twins making 7 callees (t995) and 1 (t988).
        So the count is reported beside every candidate and the ranking prefers a FOCUSED twin.
        Calibrated on three known outcomes only: treat it as an ordering, not a threshold.
        """
        if k in cache:
            return cache[k]
        a = ka(k)
        m = SIZE.match((v.get('pc_size') or '').strip())
        out = set()
        seen_all = set()
        if a is not None and m:
            n = int(m.group(1), 16)
            if TVA <= a and a + n <= TVA + TLEN:
                d = pe[TRO + (a - TVA):TRO + (a - TVA) + n]
                i = 0
                while i < len(d) - 4:
                    if d[i] == 0xE8:
                        t = a + i + 5 + struct.unpack_from('<i', d, i + 1)[0]
                        # Drop the statically-linked CRT: it lives above 0x00510000 and its
                        # entries are not 16-aligned. Without this, several symbols report a
                        # false SINGLETON whose only member is the CRT static-init registrar
                        # 0x519f5e - which t969 had already identified as exactly that.
                        if t >= 0x00510000 or t % 16:
                            i += 5
                            continue
                        if TVA <= t < TVA + TLEN:
                            seen_all.add(t)
                            if t not in rowaddrs:
                                out.add(t)
                        i += 5
                    else:
                        i += 1
        cache[k] = out
        total[k] = len(seen_all)
        return out

    def shared_mode(t):
        """Why the EMPTY verdict needs a DISTRIBUTION, not an intersection (t1050).

        `--all` reduces every symbol to one word. EMPTY reads as "inlined", but a single odd twin
        - a twin whose row is mis-sized, or one that really does route through a helper - empties
        the intersection on its own, and the word gives no way to tell that apart from a symbol
        that is genuinely inlined at all 101 sites. So print the HISTOGRAM: for each callee, how
        many of the twins call it.

        ⛔ THE OBVIOUS READING IS WRONG, AND THE CONTROL CAUGHT IT. I wrote this mode expecting
        "an out-of-line PC body must be called by EVERY twin, so top-share == n_twins finds it and
        a low top share proves inlining". Then I ran the POSITIVE CONTROL - PS2 0x00209A50,
        Vector::Vector(float,float,float), whose PC body is PROVEN to exist at 0x00404100 (t1049) -
        and the mode answered "NO PC BODY -- INLINED". Only 2 of its 14 twins call the body; the
        other 12 inlined it. MSVC inlines a header inline at MOST sites and leaves a call at a FEW.

        So share is EVIDENCE OF PRESENCE ONLY, never of absence:
            any UNROWED callee shared by >= 2 twins   -> a candidate worth reading
            a low top share                           -> SAYS NOTHING. Not inlining, not absence.
        Absence has to be established some other way - a whole-image scan for the body shape, or a
        twin read directly (the PS2 calls it out of line, the PC's twin has the copy open-coded).
        The ROWED histogram is the scanner's self-check: it must contain a shared callee, or the
        scan itself is broken and neither column may be read.
        """
        sites = callers.get(t, [])
        names = []
        for c in sites:
            o = who_img(c)
            if o and o[2] == '.text' and o[3] not in names:
                names.append(o[3])
        twins = []
        for nm in names:
            for k, v in byname.get(nm, []):
                if SIZE.match((v.get('pc_size') or '').strip()):
                    twins.append((nm, k, v))
        print('PS2 0x%08x -- %d jal site(s), %d distinct caller(s), %d rowed twin(s)'
              % (t, len(sites), len(names), len(twins)))
        if not twins:
            print('   NO USABLE TWIN -- this mode cannot answer')
            return 1
        un_share, rw_share = {}, {}
        for _nm, k, v in twins:
            a = ka(k)
            n = int(SIZE.match(v['pc_size'].strip()).group(1), 16)
            d = pe[TRO + (a - TVA):TRO + (a - TVA) + n]
            seen = set()
            i = 0
            while i < len(d) - 4:
                if d[i] == 0xE8:
                    x = a + i + 5 + struct.unpack_from('<i', d, i + 1)[0]
                    if TVA <= x < TVA + TLEN and x < 0x00510000 and x % 16 == 0:
                        seen.add(x)
                    i += 5
                else:
                    i += 1
            for x in seen:
                (rw_share if x in rowaddrs else un_share)[x] = \
                    (rw_share if x in rowaddrs else un_share).get(x, 0) + 1
        n = len(twins)
        top_un = sorted(un_share.items(), key=lambda kv: -kv[1])[:8]
        top_rw = sorted(rw_share.items(), key=lambda kv: -kv[1])[:8]
        print('\n   UNROWED callees by share (a real body scored only 2/14 at t1050 -- '
              'share finds candidates, it never proves absence):')
        for x, c in top_un:
            print('      0x%08x  %d/%d' % (x, c, n))
        if not top_un:
            print('      (none at all)')
        print('   ROWED callees by share  <- POSITIVE CONTROL, must not be empty:')
        for x, c in top_rw:
            nm = ''
            for k2, v2 in st.items():
                if ka(k2) == x:
                    nm = (v2.get('ps2_name') or '')[:44]
                    break
            print('      0x%08x  %d/%d  %s' % (x, c, n, nm))
        best_un = top_un[0][1] if top_un else 0
        best_rw = top_rw[0][1] if top_rw else 0
        shared = [x for x, c in top_un if c >= 2]
        print('\n   VERDICT: %s' % (
            'SCAN BROKEN -- no rowed callee is shared by even 2 twins, so neither column may be '
            'read' if best_rw < 2 else
            'CANDIDATE(S) %s -- shared by >=2 twins, read them'
            % ', '.join('0x%08x' % x for x in shared) if shared else
            'NO CANDIDATE from this route (top unrowed share %d/%d, rowed control %d/%d). '
            'THAT IS NOT AN INLINED VERDICT -- see the docstring; the t1049 body would score '
            '2/14 here.' % (best_un, n, best_rw, n)))
        return 0

    if args.shared:
        return shared_mode(int(args.shared, 16))

    if args.callees:
        return callees_mode(int(args.callees, 16))

    rows = []
    for comp, ents in per.items():
        if comp in excluded:
            continue
        for a, s, n in ents:
            if s <= 8 or not pr.disposition(g, a, s, n):
                continue
            sites = callers.get(int(a, 16), [])
            names, ctx, unres = [], [], 0
            for c in sites:
                o = who_img(c)
                # CONTROL, both directions: wherever the .text-only resolver DOES answer, the
                # whole-image one must give the same symbol. It may only ever answer MORE.
                t = who(c)
                assert t is None or (o is not None and o[3] == t[2]), \
                    'resolver disagreement at 0x%08x: %r vs %r' % (c, o and o[3], t and t[2])
                if o is None:
                    unres += 1
                elif o[2] == '.text':
                    if o[3] not in names:
                        names.append(o[3])
                elif (o[2], o[3], o[4]) not in ctx:
                    ctx.append((o[2], o[3], o[4]))
            sets, blocked, focus = [], [], []
            for nm in names:
                hit = [(k, v) for k, v in byname.get(nm, []) if SIZE.match((v.get('pc_size') or '').strip())]
                if hit:
                    sets.append(set().union(*[unrowed_callees(k, v) for k, v in hit]))
                    focus.append(min(total.get(k, 0) for k, _v in hit))
                else:
                    blocked.append(nm)
            inter = set.intersection(*sets) if sets else None
            rows.append((comp, a, s, n, len(sites), len(sets), len(blocked), inter, ctx, unres,
                         min(focus) if focus else 0))

    def rank(r):
        inter = r[7]
        if inter is None:
            return (3, 0)
        if len(inter) == 1:
            return (0, r[10], -r[5])       # most FOCUSED twin first (t1001)
        if not inter:
            return (1, -r[5])
        return (2, len(inter))

    rows.sort(key=rank)
    tally = {'singleton': 0, 'empty': 0, 'multi': 0, 'no usable twin': 0}
    for r in rows:
        inter = r[7]
        tally['no usable twin' if inter is None else
              'singleton' if len(inter) == 1 else
              'empty' if not inter else 'multi'] += 1
    print('live is_work residue symbols screened: %d' % len(rows))
    for k2 in ('singleton', 'empty', 'multi', 'no usable twin'):
        print('   %-16s %d' % (k2, tally[k2]))

    # ---- what the .text-only resolver was DISCARDING (t989)
    ctx_only = [r for r in rows if r[8] and not r[7]]          # non-.text callers, no .text route
    ctx_any = [r for r in rows if r[8]]
    secs = {}
    for r in ctx_any:
        for sec, sym, c2 in r[8]:
            secs[sec] = secs.get(sec, 0) + 1
    print('\nNON-.text CALL SITES (invisible to the .text-only resolver):')
    print('   symbols with at least one: %d ; with NO .text route at all: %d'
          % (len(ctx_any), len(ctx_only)))
    print('   by section: %s' % (sorted(secs.items(), key=lambda x: -x[1]) or 'none'))
    same = [r for r in ctx_only if any(c2 == r[0] for _sec, _sym, c2 in r[8])]
    print('   of those, caller is in the symbol OWN compiland: %d  <- a positive account, not a '
          'dead end' % len(same))
    for r in ctx_only[:args.top]:
        sys.stdout.buffer.write(
            ('     %-26s %-46s  %s\n'
             % (r[0][:26], r[3][:46],
                ', '.join('%s %s [%s]' % (sec, sym, c2) for sec, sym, c2 in r[8])[:90])
             ).encode('utf-8', 'replace'))
    print()
    shown = 0
    for comp, a, s, n, nsites, nusable, nblocked, inter, ctx, unres, focus in rows:
        if inter is None and not args.all:
            continue
        if shown >= args.top:
            break
        shown += 1
        lab = ('CANDIDATE %s [twin makes %d call(s)%s]'
               % (hex(sorted(inter)[0]), focus,
                  '' if focus <= 10 else ' -- WEAK, a broad caller makes a singleton cheap'))               if inter and len(inter) == 1 else \
              ('EMPTY -> CANNOT LOOK (t1050: NOT evidence of inlining)'
               if inter is not None and not inter else
               ('%d candidates' % len(inter)) if inter else 'no usable twin')
        sys.stdout.buffer.write(
            ('%-26s %-52s ps2 %s 0x%-5x sites=%-2d twins=%-2d blocked=%-2d  %s\n'
             % (comp[:26], n[:52], a, s, nsites, nusable, nblocked, lab)).encode('utf-8', 'replace'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
