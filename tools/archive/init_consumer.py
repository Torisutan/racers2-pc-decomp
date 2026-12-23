#!/usr/bin/env python
"""The CONSUMER signal for dynamic initializers, built once as an index and MEASURED.

WHY (t1055). Of the three attribution signals the initializer vein uses, two were just measured and
found wanting: the agreeing SANDWICH speaks for 23 of 858 unrowed initializers and is right 55% of
the time where it can be scored, and the `__sinit_` fallback cannot scale (48 oracle compilands carry
one against 952 PC initializers). Only the CONSUMER signal is independent of link-order layout:

    an initializer WRITES a destination; whoever READS that destination is in the owning TU.

HOW
  1. read the initializer body and take every dword operand that lands in .data/.bss - those are the
     destinations (the `c7 05 <dst> <imm>`, `a3 <dst>`, `d9 1d <dst>`, `mov ecx,<recv>` forms all put
     the address in the instruction stream, so no decoder is needed to FIND them);
  2. index every dword value appearing anywhere in .text ONCE, so lookups are O(1) instead of a
     1.2 MB scan per destination;
  3. for each destination, keep the references that fall INSIDE a rowed function's extent and read
     off that row's `src`. A unanimous set is the prediction.

⛔⛔⛔ READ `both`, NOT `unan` -- AND THE LISTING USED TO SHOW NEITHER (t1268)
------------------------------------------------------------------------------
`listed.append(...)` sat under `if pred == ap_`, so it collected only the TWO-SIGNAL survivors while
every heading that printed it said "unanimous".  The summary reported `unan = 3` and the listing
showed 0 rows: **A COUNT THE TOOL NEVER SHOWED.**  Fixed -- `listed` is the UNANIMOUS set now, with
the two-signal verdict riding along as a 4th field.

⭐⭐⭐ AND THEN THE THREE IT REVEALED ALL FAILED CORROBORATION, WHICH IS WHAT `both = 0`
HAD BEEN SAYING ALL ALONG.  Checked against the INDEPENDENT TU-marker lever (the shared-header 2*PI
rule: every body between two markers belongs to the compiland the LOWER one opens):

    0x005027e0, 0x00502820   consumer says Visualization Objects.cpp
                             marker 0x00501dc0 and BOTH rowed neighbours say
                             Visualization Objects INTERNAL.cpp -- a DIFFERENT oracle compiland
    0x004f4970               consumer says Splines.cpp
                             neighbours below are Network.cpp, the marker above is
                             scInterface Implementation.cpp; the marker below is 0xbae0 away

⚠ So the one-signal shortlist is not a work queue.  `unan` counts predictions; `both` counts
predictions that survived a second, independent signal, and for the UNROWED set it has been **0**
under every key since t1061.  **The looser number was never the one to mine.**

⚠ NOTE THE NAME PAIR: `Visualization Objects.cpp` and `Visualization Objects Internal.cpp` are
BOTH real compilands, the third such near-miss pair after `Lighting.cpp`/`PS2 Lighting.cpp` (t1235)
and `File Support.cpp`/`File Support Generic.cpp` (t1265).  A consumer signal that lands on one of a
near-miss pair is exactly where corroboration earns its keep.

⚠ WHAT IT CANNOT DO. A destination nothing else reads gives no signal at all (the vein memory records
exactly such a case - a 2*PI constant whose only mention is its own `fstp`). And an operand scan is
not a decode: a dword that merely LOOKS like a data address will be indexed too, which is why the
tool reports the reference count beside every prediction rather than a bare verdict.

CONTROL, both directions, run before any verdict: the same prediction is scored against the
initializers that ARE rowed and carry a `src`, and a fabricated destination must return nothing.

⛔⛔ TWO DEFECTS FOUND AT t1140, AND THE FIRST IS THE BIG ONE
--------------------------------------------------------------
1. THE ATTRIBUTION KEY READ ONLY ONE OF THE TWO `owner` SPELLINGS.  A row owned by a class
   writes `cSpline (Splines.cpp)`; a row owned by the compiland writes the BARE `AI System.cpp`.
   The key regex required the parentheses, so **2001 of 4523 rows -- 46% of the ledger -- were
   invisible as consumers**, and every "UNANIMOUS" verdict was unanimity computed AFTER
   discarding the dissenters.  Caught on 0x006e4e20: cSpline::cSpline was counted and
   cAIQuad::cAIQuad was not, so the address reported a clean sweep for Splines.cpp.
   ⭐ FIXING IT RAISED COVERAGE **AND** ACCURACY AT ONCE -- scored control 405 -> 798, accuracy
   95% -> 99%, unrowed predictions 15 -> 18.  A real filter trades one for the other; only a
   DEFECT improves both, and that is the tell.
2. `>= 2 REFERENCES` (t1073) COUNTS REFERENCES, NOT CONSUMERS.  One function reading three
   adjacent floats of one Vector scores 3.  The new key `>= 2 DISTINCT CONSUMER FUNCTIONS`
   scores **45 of 45 = 100%** against 125/126 for the reference key -- and admits only TWO
   unrowed bodies image-wide, both banked at t1140.
   ⚠ 45 of 45 is 100% of forty-five, not an error rate.  Read the control SIZE.

⛔⛔ AND THE LIMIT THE ACCURACY NUMBER CANNOT SHOW YOU (t1141)
---------------------------------------------------------------
**THIS SIGNAL READS `owner` OFF OTHER LEDGER ROWS, SO IT INHERITS THEIR MISTAKES AND REPORTS
THEM AS EVIDENCE.**  At t1141 it predicted `Script Trigger.cpp` for the body at 0x0047e160.
The prediction was wrong, and not because the consumer set was thin -- the single host row was
one of NINE `cTriggerManager` rows whose `owner` was wrong (six EMPTY, two `Script Trigger.cpp`,
one `Skidmark.cpp` left over from a corrected name).  LR2.MAP puts every one of them in
`Script Trigger Manager.cpp`, and the body is that compiland's `FF_SOUND_INIT`.

⭐ **A SIGNAL THAT READS THE LEDGER CANNOT CORRECT THE LEDGER**, and its control cannot see the
error either: the control scores predictions against *the same rows*, so a wrongly-owned row
agrees with itself.  The measured 99% is the rate at which this tool reproduces the ledger, NOT
the rate at which it is right.  ⛔ Only an ORACLE-side check -- the compiland LR2.MAP gives the
symbol, a shared string literal, a size tiling, a cross-ABI value match -- can break that loop.
Use the consumer to SHORTLIST; never let it be the last word on a compiland.

Usage:
    python tools/init_consumer.py                 # coverage + accuracy verdict
    python tools/init_consumer.py --list --top 30 # unrowed initializers the consumer can attribute
    python tools/init_consumer.py --addr 0x...    # explain one initializer
"""
import argparse
import bisect
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
TVA, TRO, TLEN = 0x00401000, 0x1000, 0x12DA08
DLO, DHI, DVA, DRAW = 0x0053d004, 0x0053dee4, 0x0053d000, 0x13d000
DATA_LO, DATA_HI = 0x0053d000, 0x00703b98          # .data + .bss, above the initializer table
# t1102: DATA_HI was 0x00600000 -- a round number, not a measured one.  The PE's .data
# section is va 0x0053d000 with vsz 0x1c6b98, i.e. it ENDS at 0x00703b98, so the old cap hid
# the top ~1MB.  Every initializer writing above 0x00600000 reported 'dests (empty)' and
# 'consumers NONE', which kept it out of the --list TU ranking entirely.  Found at t1102 by a
# run whose four real bodies all wrote 0x006e66d0..0x006f9964 and showed no destinations.
SIZE = re.compile(r'^(?:0x)?([0-9A-Fa-f]{1,8})$')


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--list', action='store_true')
    ap.add_argument('--addr')
    ap.add_argument('--tu', help='with --list: print EVERY listed initializer whose predicted TU '
                                 'contains this substring, instead of the per-TU counts')
    ap.add_argument('--range', help='LO:HI - list EVERY table initializer whose body falls in this '
                                    'PC address range, rowed or not, with its destinations. The '
                                    'TILING check needs the whole neighbourhood, not only the '
                                    'entries one signal happens to like.')
    ap.add_argument('--dest', help='comma-separated .data/.bss addresses - print every .text site '
                                   'that references each, with the ROWED function that hosts it. '
                                   'This is the ROLE evidence: which function reads the object, and '
                                   'how many times, is what names it.')
    ap.add_argument('--addrs', help='comma-separated initializer body addresses - print the consumer '
                                    'verdict for each in one pass, so a family sweep does not pay '
                                    'the index build once per member')
    ap.add_argument('--misses', action='store_true',
                    help='list the CONTROL MISSES - rowed initializers whose unanimous consumer '
                         'prediction disagrees with the TU the row records. An accuracy number is '
                         'not a verdict; these are the cases that decide which side is wrong.')
    ap.add_argument('--top', type=int, default=30)
    args = ap.parse_args()

    pe = open(PE, 'rb').read()
    tx = pe[TRO:TRO + TLEN]
    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']
    rows = []
    for k, v in st.items():
        m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', k.split('#')[0])
        if not m:
            continue
        sm = SIZE.match((v.get('pc_size') or '').strip())
        rows.append((int(m.group(1), 16), int(sm.group(1), 16) if sm else 0, v))
    rows.sort(key=lambda r: r[0])
    starts = [r[0] for r in rows]
    at = {}
    for a, s, v in rows:
        at.setdefault(a, v)

    # ---- THE ATTRIBUTION KEY (fixed t1061).
    # It used to be the row's `src`. That silently DISCARDS every row that is rowed and
    # oracle-NAMED but not yet written to a source file - `src` is empty on an IDENTIFIED row -
    # so an object read only by such rows reported "no consumer" when it plainly has one.
    # It cost a false claim in the t1060 log: cCarBuilderManager::Begin/Initialise/SetUpCameras/
    # GetDriverPos are all IDENTIFIED with src='' and they read four of that run's destinations.
    # The key is now the ORACLE COMPILAND, which every named row carries in `owner`, with `src`
    # mapped onto it. Both measurements are printed side by side: a key change moves the CONTROL
    # too, and a coverage gain bought with an accuracy loss is not an improvement.
    COMP = re.compile(r'\(([^()]*\.cpp)\)\s*$')
    # ⛔⛔ t1140: `owner` HAS TWO SPELLINGS AND THIS KEY ONLY READ ONE.  A row owned by a class
    # writes "cSpline (Splines.cpp)"; a row owned by the compiland directly writes the BARE
    # "AI System.cpp".  The parenthesised regex above matched 2316 rows and silently dropped
    # 2001 -- 46% of the ledger -- so every one of those was invisible as a consumer, and a
    # "UNANIMOUS" verdict was unanimity computed AFTER discarding the dissenters.  Measured on
    # 0x006e4e20: cSpline::cSpline (Splines.cpp) was counted, cAIQuad::cAIQuad (AI System.cpp)
    # was not, and the address reported a clean sweep for Splines.cpp.
    # header_constants.py has always read both forms (OWN_P and OWN_B); this tool did not.
    COMP_BARE = re.compile(r'^([^()]*\.cpp)\s*$')

    def owner_comp(v):
        o = (v.get('owner') or '').strip()
        m = COMP.search(o) or COMP_BARE.match(o)
        return m.group(1).strip() if m else None

    # src -> compiland, learned from the rows that carry BOTH. A lexical normaliser cannot do this
    # (the repo says CarBuilderManager.cpp where the oracle says Car Builder.cpp), so it is measured
    # from the ledger and its conflicts are reported rather than silently resolved by majority.
    pairs = {}
    for _a, _s, v in rows:
        s = (v.get('src') or '').strip()
        c = owner_comp(v)
        if s and c:
            pairs.setdefault(s, {})
            pairs[s][c] = pairs[s].get(c, 0) + 1
    src2comp, src_conflicts = {}, []
    for s, cc in pairs.items():
        best = max(cc.items(), key=lambda kv: kv[1])
        src2comp[s] = best[0]
        if len(cc) > 1:
            src_conflicts.append((s, sorted(cc.items(), key=lambda kv: -kv[1])))

    def host_row_at(a):
        j = bisect.bisect_right(starts, a) - 1
        if j < 0:
            return None
        r = rows[j]
        if a >= r[0] + max(r[1], 1):
            return None
        return r[2]

    def host_start(a):
        """⭐ t1140: the ADDRESS of the rowed function containing `a` -- the unit of a distinct
        consumer.  Counting references instead counts one function three times when it reads
        three fields of one struct."""
        j = bisect.bisect_right(starts, a) - 1
        if j < 0:
            return None
        r = rows[j]
        return None if a >= r[0] + max(r[1], 1) else r[0]

    def host_src(a):
        v = host_row_at(a)
        return None if v is None else ((v.get('src') or '').strip() or None)

    def row_key(v):
        """TU identity of a row: oracle compiland, else the compiland its src maps to."""
        if v is None:
            return None
        c = owner_comp(v)
        if c:
            return c
        s = (v.get('src') or '').strip()
        return src2comp.get(s) or (s or None)

    def host_key(a):
        return row_key(host_row_at(a))

    # ---- index every dword value in .text once
    idx = {}
    for i in range(len(tx) - 4):
        w = tx[i] | (tx[i + 1] << 8) | (tx[i + 2] << 16) | (tx[i + 3] << 24)
        if DATA_LO <= w < DATA_HI:
            idx.setdefault(w, []).append(TVA + i)
    out('indexed %d distinct .data/.bss addresses referenced from .text' % len(idx))
    assert not idx.get(0x005fffff), 'fabricated-destination control failed'

    ptrs = []
    for a in range(DLO, DHI, 4):
        w = struct.unpack_from('<I', pe, DRAW + (a - DVA))[0]
        if TVA <= w < TVA + TLEN:
            ptrs.append(w)
    # The CRT scaffolding stub comes in TWO shapes and both land the real body at w+0x10:
    #   e9 0b 00 00 00   jmp  w+5+0xb   (941 pointers)
    #   e8 0b 00 00 00   call w+5+0xb   (11 pointers) -- the call/atexit pair, MISSED until t1062.
    # Missing the second meant analysing the 16-byte stub instead of the constructor, and since a
    # stub contains no stores at all, whatever the dword scan found in it was necessarily a
    # STRADDLING FALSE POSITIVE -- 0x004515c0's "destination" 0x0056e900 is the tail of a CALL
    # displacement plus the head of the following JMP.
    bodies = []
    for w in ptrs:
        thunk = tx[w - TVA:w - TVA + 5] in (b'\xe9\x0b\x00\x00\x00', b'\xe8\x0b\x00\x00\x00')
        bodies.append((w, w + 0x10 if thunk else w))

    # ---- where a body may run to: the next initializer body, or the next rowed function.
    # (fixed t1062) The old bound was a flat 0x200 cap, which is not a fact about anything: the
    # array-construction initializer at 0x004677c0 is 0x322 bytes, so it reported LEN CAPPED and an
    # over-collected destination list. The real bound is the next SYMBOL, and the terminator can then
    # be VERIFIED rather than guessed -- a `ret` is the body's end only if everything between it and
    # the next symbol is alignment padding.
    _next = sorted(set([x for p in bodies for x in p] + [a for a, _s, _v in rows]))

    def _bound(b):
        j = bisect.bisect_right(_next, b)
        return min(_next[j] if j < len(_next) else TVA + TLEN, b + 0x1000)

    def bodylen(b, want_flag=False):
        """⚠ A FIXED WINDOW OVER-COLLECTS -- the first version read a flat 0x60 bytes, which drags in
        the NEXT initializer's operands and attributes its destinations to this one. Bodies end in
        `ret`; prefer the LAST `ret` followed only by padding (verified), else fall back to the first
        0xc3 (unverified -- 0xc3 also occurs as an operand byte)."""
        w = tx[b - TVA:_bound(b) - TVA]
        for p in range(len(w) - 1, -1, -1):
            if w[p] == 0xc3 and all(x in (0xcc, 0x90, 0x00) for x in w[p + 1:]):
                return (p + 1, True) if want_flag else p + 1
        p = w.find(b'\xc3')
        n = (p + 1) if p >= 0 else len(w)
        return (n, False) if want_flag else n

    def predict(b, blen=None, keyfn=None):
        """destinations of this initializer -> the TUs that READ them."""
        keyfn = keyfn or host_key
        blen = blen or bodylen(b)
        d = tx[b - TVA:b - TVA + blen]
        dests = set()
        for i in range(len(d) - 4):
            w = d[i] | (d[i + 1] << 8) | (d[i + 2] << 16) | (d[i + 3] << 24)
            if DATA_LO <= w < DATA_HI:
                dests.add(w)
        # ⛔ A `push imm32` OPERAND IS AN ARGUMENT, NEVER A DESTINATION (fixed t1073). Leaving them in
        # is not a harmless over-collection: a literal SHARED by many TUs gives every body that
        # pushes it the SAME consumer set, so the prediction stops depending on the body at all.
        # Measured on the 67 String24("noname") initializers -- every one of them reported the
        # identical SPLIT (Scripted Event List / Lego Car Bricks / Actor Factory), which are the
        # consumers of the pushed literal 0x0053df24 and of nothing else. A signal that returns the
        # same answer for 67 different bodies is not a weak signal, it is the wrong operand.
        for i in range(len(d) - 4):
            if d[i] == 0x68:
                dests.discard(d[i + 1] | (d[i + 2] << 8) | (d[i + 3] << 16) | (d[i + 4] << 24))
        # ⛔⛔ t1140: `refs` COUNTS REFERENCES, NOT INDEPENDENT CONSUMERS.  One function reading
        # three adjacent floats of one Vector scores 3, which reads like three votes and is one.
        # That is what the t1073 ">= 2 REFERENCES" key was actually requiring, so its 97% was
        # measured on a weaker filter than its name claims.  `hosts` carries the distinct HOST
        # FUNCTIONS per key so a caller can require two real consumers instead.
        srcs, refs, hosts = {}, 0, {}
        for dst in dests:
            for site in idx.get(dst, []):
                if b <= site < b + blen:
                    continue                       # the initializer's own operand
                s = keyfn(site)
                if s:
                    srcs[s] = srcs.get(s, 0) + 1
                    refs += 1
                    hosts.setdefault(s, set()).add(host_start(site))
        return dests, srcs, refs, hosts

    def host_row(a):
        j = bisect.bisect_right(starts, a) - 1
        if j < 0:
            return None, None
        r = rows[j]
        if a >= r[0] + max(r[1], 1):
            return None, None
        return r[0], r[2]

    if args.dest:
        for t in args.dest.split(','):
            dst = int(t.strip(), 16)
            sites = idx.get(dst, [])
            out('0x%08x  %d .text reference(s)' % (dst, len(sites)))
            for s in sites:
                ha, hr = host_row(s)
                if hr is None:
                    out('    0x%08x   (no rowed host)' % s)
                else:
                    out('    0x%08x   in 0x%08x %s'
                        % (s, ha, hr.get('ps2_name') or hr.get('name') or '?'))
        return 0

    if args.range:
        lo, hi = [int(x, 16) for x in args.range.split(':')]
        sel = sorted((b, w) for w, b in bodies if lo <= b <= hi)
        out('%d table initializers with a body in 0x%08x..0x%08x' % (len(sel), lo, hi))
        for b, w in sel:
            r = at.get(b) or at.get(w)
            dests, srcs, refs, hosts = predict(b)
            blen, ok = bodylen(b, want_flag=True)
            out('  0x%08x %-8s len=0x%-3x %s' % (
                b,
                'ROWED' if r is not None else 'unrowed',
                blen,
                '' if ok else
                '⚠ TERMINATOR UNVERIFIED - no ret followed only by padding before the next symbol; '
                'destinations may be OVER-COLLECTED'))
            out('      dests %s' % ', '.join('0x%08x' % x for x in sorted(dests)))
            out('      consumers %s' % (sorted(srcs.items(), key=lambda kv: -kv[1]) or 'NONE'))
            if r is not None:
                out('      row src=%s name=%s' % (r.get('src'), r.get('ps2_name') or r.get('name')))
        return 0

    if args.addrs:
        for t in args.addrs.split(','):
            b = int(t.strip(), 16)
            dests, srcs, refs, hosts = predict(b)
            top = sorted(srcs.items(), key=lambda kv: -kv[1])
            pred = top[0][0] if len(top) == 1 else None
            # ⭐ t1140: print DISTINCT CONSUMER FUNCTIONS beside the reference count.  The two
            # look alike and are not: `[('Splines.cpp', 3)]` was ONE function reading three
            # fields of one Vector.
            hh = ' '.join('%s=%d host(s)%s' % (k, len(hosts.get(k, ())),
                          '' if len(hosts.get(k, ())) != 1
                          else ' [0x%08x]' % list(hosts[k])[0]) for k, _n in top)
            out('0x%08x  %-30s refs %s | %s'
                % (b, pred or ('SPLIT' if top else 'NONE'), top, hh or '-'))
        return 0

    if args.addr:
        b = int(args.addr, 16)
        dests, srcs, refs, hosts = predict(b)
        out('initializer 0x%08x' % b)
        out('  destinations: %s' % ', '.join('0x%08x' % x for x in sorted(dests)))
        out('  consumer TUs: %s' % (sorted(srcs.items(), key=lambda kv: -kv[1]) or 'NONE'))
        return 0

    # the AFTER-side positional rule measured at t1055 (82% at 99% coverage) -- kept here so the
    # TWO-SIGNAL combination can be scored, which is the only number that decides bankability.
    body_addrs = set(x for p in bodies for x in p)

    def make_after(keyfn_row, need):
        anch = [(a, v) for a, _s, v in rows if need(v) and a not in body_addrs]
        st_ = [a for a, _v in anch]

        def after(b):
            j = bisect.bisect_left(st_, b)
            return keyfn_row(anch[j][1]) if j < len(anch) else None
        return after

    after_src = make_after(lambda v: (v.get('src') or '').strip(),
                           lambda v: (v.get('src') or '').strip())
    after_key = make_after(row_key, lambda v: row_key(v))

    def measure(keyfn, rec_of, after, min_refs=1, min_hosts=1):
        """⛔ `min_refs` EXISTS BECAUSE "UNANIMOUS" OVER ONE REFERENCE IS NOT UNANIMITY (t1073).
        The verdict is unanimous when exactly one TU appears, which is true whether twenty sites
        support it or one. All three control misses at t1073 had exactly ONE reference -- nothing
        disagreed because nothing else was there. Raising the floor is a real trade, so both
        thresholds are measured and printed rather than one being chosen silently."""
        """One full pass under ONE attribution key. Returns the numbers AND the shortlist, so the
        two keys can be printed side by side instead of one quietly replacing the other."""
        cov = unan = both = 0
        c_n = c_ok = c_unan = c_both = c_both_ok = 0
        listed = []
        for w, b in bodies:
            _d, srcs, refs, hosts = predict(b, keyfn=keyfn)
            top = sorted(srcs.items(), key=lambda kv: -kv[1])
            # ⭐ t1140: `min_hosts` counts DISTINCT CONSUMER FUNCTIONS.  `min_refs` counts
            # references, and one function reading three fields of one Vector satisfies
            # min_refs=2 on its own -- which is what the t1073 key was really asking.
            pred = top[0][0] if (len(top) == 1 and top[0][1] >= min_refs
                                 and len(hosts.get(top[0][0], ())) >= min_hosts) else None
            rowed_here = at.get(b) or at.get(w)
            ap_ = after(b)
            if rowed_here is not None:
                rec = rec_of(rowed_here)
                if rec:
                    c_n += 1
                    if pred:
                        c_unan += 1
                        if pred == rec:
                            c_ok += 1
                        if pred == ap_:
                            c_both += 1
                            if pred == rec:
                                c_both_ok += 1
                continue
            cov += 1
            if pred:
                unan += 1
                # ⛔⛔ t1268: THE APPEND USED TO SIT UNDER `if pred == ap_`, so `listed` held only
                # the TWO-SIGNAL survivors while every heading that printed it said "unanimous".
                # The summary reported unan=3 and the listing showed 0 -- A COUNT THE TOOL NEVER
                # SHOWED.  `listed` is now the UNANIMOUS set, which is what its readers claim, and
                # the two-signal flag rides along as the 4th field.
                listed.append((b, pred, refs, pred == ap_))
                if pred == ap_:
                    both += 1
        return dict(cov=cov, unan=unan, both=both, c_n=c_n, c_ok=c_ok, c_unan=c_unan,
                    c_both=c_both, c_both_ok=c_both_ok, listed=listed)

    old = measure(host_src, lambda v: (v.get('src') or '').strip(), after_src)
    new = measure(host_key, row_key, after_key)
    listed = new['listed']

    if args.misses:
        out('')
        out('CONTROL MISSES under the oracle-compiland key (rowed, unanimous, prediction != row):')
        for w, b in bodies:
            r = at.get(b) or at.get(w)
            if r is None:
                continue
            rec = row_key(r)
            if not rec:
                continue
            blen, ok = bodylen(b, want_flag=True)
            _d, srcs, _n, _h = predict(b, blen=blen, keyfn=host_key)
            top = sorted(srcs.items(), key=lambda kv: -kv[1])
            pred = top[0][0] if len(top) == 1 else None
            if pred and pred != rec:
                out('  0x%08x len=0x%-4x %s' % (b, blen, '' if ok else '(TERMINATOR UNVERIFIED)'))
                out('      row says   : %s   [%s]' % (rec, (r.get('ps2_name') or '?')[:60]))
                out('      consumer   : %s' % top)
                out('      dests      : %s' % ', '.join('0x%08x' % x for x in sorted(_d)))
        return 0

    def report(tag, m):
        out('')
        out('=== ATTRIBUTION KEY: %s' % tag)
        out('UNROWED initializers                       : %d' % m['cov'])
        out('  with a UNANIMOUS consumer TU             : %d  (%.0f%%)'
            % (m['unan'], 100.0 * m['unan'] / max(m['cov'], 1)))
        out('CONTROL -- the same prediction on the rowed initializers:')
        out('  scored (rowed, carrying a key)           : %d' % m['c_n'])
        out('  of those, consumer was UNANIMOUS         : %d' % m['c_unan'])
        out('  and MATCHED the recorded TU              : %d  (%.0f%% of unanimous)'
            % (m['c_ok'], 100.0 * m['c_ok'] / max(m['c_unan'], 1)))
        out('TWO-SIGNAL (consumer unanimous AND the t1055 AFTER-side rule agreeing):')
        out('  unrowed where both agree                 : %d' % m['both'])
        out('  control: both agreed / and RIGHT         : %d / %d' % (m['c_both'], m['c_both_ok']))

    new2 = measure(host_key, row_key, after_key, min_refs=2)
    new3 = measure(host_key, row_key, after_key, min_hosts=2)
    report('src  (LEGACY - blind to every IDENTIFIED row, which has src="")', old)
    report('oracle compiland  (CURRENT, t1061)', new)
    report('oracle compiland, requiring >= 2 REFERENCES (t1073)', new2)
    report('oracle compiland, requiring >= 2 DISTINCT CONSUMER FUNCTIONS (t1140)', new3)
    out('')
    out('  %d src path(s) map to a compiland; %d had MORE THAN ONE owner compiland%s'
        % (len(src2comp), len(src_conflicts),
           (' -- ' + '; '.join('%s %s' % (s, c) for s, c in src_conflicts[:4]))
           if src_conflicts else ''))
    out('  ⚠ READ THE CONTROL SIZE, NOT ONLY THE PERCENTAGE: a rate over a handful of cases is not '
        'an error rate. A coverage gain bought with an accuracy loss is not an improvement.')
    # ⭐ t1140: the strict key's surviving UNROWED predictions, printed by name -- 2 entries is a
    # shortlist a tick can actually read, and an unread shortlist is not evidence.
    out('')
    out('  UNROWED bodies surviving >= 2 DISTINCT CONSUMER FUNCTIONS (%d):' % len(new3['listed']))
    for b, tu, refs, two in sorted(new3['listed']):
        _d, _s, _r, hh = predict(b)
        out('     0x%08x  %-30s refs %d  two-signal=%s  hosts %s'
            % (b, tu, refs, two, sorted('0x%08x' % x for x in hh.get(tu, ()) if x)))

    if args.list:
        out('')
        per = {}
        for b, tu, refs, two in listed:
            per.setdefault(tu, []).append((b, refs, two))
        if args.tu:
            hits = [(tu, items) for tu, items in per.items() if args.tu in tu]
            out('  listed initializers for TU substring %r (%d TU(s)):' % (args.tu, len(hits)))
            for tu, items in sorted(hits):
                out('     %s  (%d)' % (tu, len(items)))
                for b, refs, two in sorted(items):
                    dests, srcs, _r, _h = predict(b)
                    out('        0x%08x  len=0x%02x  two-signal=%s  dests=%s  refs=%s'
                        % (b, bodylen(b), two,
                           ','.join('0x%08x' % x for x in sorted(dests)),
                           sorted(srcs.items(), key=lambda kv: -kv[1])))
            return 0
        out('  unrowed initializers with a unanimous consumer, by TU (top %d):' % args.top)
        for tu, items in sorted(per.items(), key=lambda kv: -len(kv[1]))[:args.top]:
            out('     %-44s %3d   e.g. 0x%08x (%d refs)'
                % (tu[:44], len(items), items[0][0], items[0][1]))
    return 0


if __name__ == '__main__':
    sys.exit(main())
