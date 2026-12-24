#!/usr/bin/env python3
"""accept_near.py - the ACCEPTED-MISMATCH ("near match") policy, enforced. User decision 27.11.2026:
some matching->mismatch is accepted, under a defined threshold.

A function that is NOT byte-identical may be accepted as **NEAR-OK** (ledger state REIMPLEMENTED,
match verdict NEAR-OK) only if, on the BEST of the 5 backends, ALL of these hold:

  T1  control flow identical      controlflow_similarity == 100 and composition CONTROL_FLOW == 0
  T2  same length                 |og_insns - ours_insns| <= 1
  T3  small residual              changed_insns <= max(3, ceil(12 % of og_insns))
  T4  no added/removed work       composition INSERT + DELETE <= 3 (with T2: net length +-1)
  T5  floor score                 skeleton_similarity >= 90  (reg-normalized is reported, not gated:
                                  a pure load REORDER scores equal on both)
  T6  same external effects       same number of CALLs and same number of reloc-masked operands (#)
                                  on both sides (no missing/extra call, global or constant-pool access), and every call of
                                  the C runtime goes to the function retail calls (reloc_target_check.py, LIBRARY)
  T7  clean source                the TU passes tools/audit_no_asm_raw.py for this function's file
                                  (no asm, no raw) - NEAR never excuses asm/raw
Calibrated 27.11.2026 on: Noise::PhaseEvaluate 2/24 load reorder (NEAR), vzTrianglePack::Build 5/43 lea vs\nmov+add reorder (NEAR), scTerrain::Intersect(OBox) 5/28 skel 82 wrong stack frame (REJECT).\nTypical NEAR: register-allocation swaps, load reordering with a pointer bias (`[eax+20]` vs `[eax+36]`),
instruction scheduling. Typical REJECT: a wrong stack frame (`sub esp,14h` vs `10h` -> every offset
shifts, T3 fails), a missing call (T6), a different loop shape (T1).

  python tools/accept_near.py --pc 0x47b1c0 --src src/waveforms/Waveforms.cpp --func "?PhaseEvaluate@cWaveFormNoise@@QAEMM@Z"
  ... --apply  -> match-record NEAR-OK (+ metrics) and, under the status lock, ledger-set REIMPLEMENTED.
Exit 0 = accepted (or would be), 1 = rejected (the failing checks are printed).
"""
import argparse, json, math, os, re, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PY = sys.executable
BACKENDS = ['base', 'sp5', 'pack', 'pack5', 'rtm']
LINE = re.compile(r'^[0-9a-f]{2,}\s+(.*?)\s*\|(\d+)$')


def run_mf2(src, func, og_va, og_size, backend, flags, extra, env=None):
    base = [PY, os.path.join(ROOT, 'tools', 'match_function_2.py'), '--src', src, '--func', func,
            '--og-va', og_va, '--og-size', og_size, '--backend', backend] + (['--flags', flags] if flags else []) + extra
    j = subprocess.run(base + ['--json'], capture_output=True, text=True, cwd=ROOT, env=env)
    try:
        js = json.loads(j.stdout[j.stdout.index('{'):])
    except (ValueError, json.JSONDecodeError):
        return None, None
    out = []
    for flag in ('--dump-og', '--dump-ours'):
        d = subprocess.run(base + [flag, '--brief'], capture_output=True, text=True, cwd=ROOT, env=env)
        out.append([LINE.match(l).group(1) for l in d.stdout.splitlines() if LINE.match(l)])
    # similarities come back as FRACTIONS (0..1) - normalise to percent once, here
    for k in ('skeleton_similarity', 'register_normalized_similarity', 'controlflow_similarity'):
        if js.get(k) is not None and js[k] <= 1.0:
            js[k] = round(js[k] * 100, 1)
    return js, (out[0], out[1])


def effects(lst):
    calls = sum(1 for t in lst if t.startswith('call'))
    masked = sum(1 for t in lst if '#' in t)
    return calls, masked


def evaluate(js, lists):
    c = js['counts']; comp = js['composition']
    og, ours = c['og'], c['ours']
    ch = c.get('changed_insns', 0)
    lim = max(3, math.ceil(0.12 * og))
    e_og, e_ours = effects(lists[0]), effects(lists[1])
    checks = {
        'T1 control flow identical': js['controlflow_similarity'] >= 100 and comp.get('CONTROL_FLOW', 0) == 0,
        'T2 length |delta|<=1': abs(og - ours) <= 1,
        f'T3 changed<={lim}': ch <= lim,
        'T4 insert+delete<=3': comp.get('INSERT(ours)', 0) + comp.get('DELETE(og)', 0) <= 3,
        'T5 skeleton>=90': js['skeleton_similarity'] >= 90,
        'T6 same calls & reloc operands': e_og == e_ours,
    }
    return checks, {'skel': js['skeleton_similarity'], 'regnorm': js['register_normalized_similarity'],
                    'cf': js['controlflow_similarity'], 'og': og, 'ours': ours, 'changed': ch,
                    'calls/masked og': e_og, 'calls/masked ours': e_ours, 'composition': comp}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--pc', required=True); ap.add_argument('--src', required=True); ap.add_argument('--func', required=True)
    ap.add_argument('--og-size'); ap.add_argument('--flags'); ap.add_argument('--agent', default=os.environ.get('LR2_AGENT', 'main'))
    ap.add_argument('--backends', default=','.join(BACKENDS)); ap.add_argument('--apply', action='store_true')
    a = ap.parse_args()
    import sqlite3
    con = sqlite3.connect(os.path.join(ROOT, 'docs', 'evidence', '_db', 'lr2.sqlite'))
    pc = int(a.pc, 16)
    row = con.execute('SELECT size, state FROM fn WHERE pc=?', (pc,)).fetchone()
    if not row:
        raise SystemExit('no ledger row')
    if row[1] == 'DONE':
        raise SystemExit('already DONE (byte-identical) - nothing to accept')
    og_size = a.og_size or hex(row[0])
    # T7 clean source
    r = subprocess.run([PY, os.path.join(ROOT, 'tools', 'demote_asm_raw.py'), '--dry'], capture_output=True, text=True, cwd=ROOT)
    t7 = subprocess.run([PY, os.path.join(ROOT, 'tools', 'audit_no_asm_raw.py'), '--list', '--src', a.src],
                        capture_output=True, text=True, cwd=ROOT).stdout
    best = None
    for be in a.backends.split(','):
        js, lists = run_mf2(a.src, a.func, a.pc, og_size, be, a.flags, [])
        if not js:
            print(f'  {be:6} compile/compare failed')
            continue
        if js.get('pass'):
            print(f'  {be:6} BYTE-IDENTICAL -> use the normal DONE path (match-record BYTE-OK + ledger-set DONE)')
            return 0
        checks, m = evaluate(js, lists)
        ok = sum(checks.values())
        print(f'  {be:6} skel={m["skel"]:.1f} regnorm={m["regnorm"]:.1f} cf={m["cf"]:.1f} changed={m["changed"]}/{m["og"]} '
              f'pass {ok}/{len(checks)}')
        if best is None or ok > best[0] or (ok == best[0] and m['skel'] > best[3]['skel']):
            best = (ok, be, checks, m)
    if not best:
        raise SystemExit('no backend produced a comparison')
    ok, be, checks, m = best
    # T6, second half: the masked listing cannot show WHICH function a call goes to
    sys.path.insert(0, os.path.join(ROOT, 'tools'))
    import reloc_target_check as RT
    wrong, notes = RT.library_calls_in_order(a.src, a.func, be, a.flags or RT.M.DEFAULT_FLAGS, pc, int(og_size, 16))
    checks['T6 same C runtime functions'] = not wrong
    for l in wrong + ['unverified: ' + n for n in notes]:
        print('  ' + l)
    # T7: raw/asm lines inside THIS function are found by demote's scanner only for DONE rows; here we
    # require the whole file listing to carry no hit attributed near the function name
    fname = a.func.split('@')[0].lstrip('?')
    t7_hits = [l for l in t7.splitlines() if fname and fname in l]
    checks['T7 no asm/raw in function'] = not t7_hits
    print(f'BEST backend {be}:')
    for k, v in checks.items():
        print(f'  {"PASS" if v else "FAIL"}  {k}')
    accepted = all(checks.values())
    print('VERDICT:', 'NEAR-OK (accepted mismatch)' if accepted else 'REJECTED (stays open / floor)')
    if accepted and a.apply:
        reason = (f"NEAR-OK policy 27.11.2026: skel {m['skel']:.1f} regnorm {m['regnorm']:.1f} cf {m['cf']:.1f} "
                  f"changed {m['changed']}/{m['og']} comp {m['composition']}")
        lr2 = [PY, os.path.join(ROOT, 'tools', 'lr2.py')]
        subprocess.run(lr2 + ['match-record', '--pc', a.pc, '--verdict', 'NEAR-OK', '--src', a.src, '--backend', be,
                              '--skel', str(m['skel']), '--cf', str(m['cf']), '--tool', 'accept_near', '--reason', reason],
                       cwd=ROOT, check=True)
        c = subprocess.run(lr2 + ['claim', 'status', '--agent', a.agent, '--ttl', '5'], capture_output=True, text=True, cwd=ROOT)
        if 'CLAIMED' not in c.stdout:
            print('status lock busy - run ledger-set later:', c.stdout.strip())
            return 0
        try:
            subprocess.run(lr2 + ['ledger-set', a.pc, '--state', 'REIMPLEMENTED', '--src', a.src, '--backend', be,
                                  '--match', reason], cwd=ROOT, check=True)
            subprocess.run([PY, os.path.join(ROOT, 'tools', 'lr2db.py'), 'sync'], cwd=ROOT, check=True)
        finally:
            subprocess.run(lr2 + ['release', 'status', '--agent', a.agent], cwd=ROOT)
    return 0 if accepted else 1


if __name__ == '__main__':
    sys.exit(main())
