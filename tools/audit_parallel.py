#!/usr/bin/env python3
"""audit_parallel.py - the byte-accuracy GATE (audit_bytematch.py --all) sharded over N processes.

audit_bytematch --all == every src/** dir with goldens, one dir per unit. This wrapper splits those dirs
into N shards balanced by golden count, runs `audit_bytematch.py --quiet --dir ... --dir ...` per shard
in parallel (each process has its own build dir via LR2_AGENT, toolchain staging is locked), then merges:
  * verdict counts summed (BYTE-OK STRICT BYTEDIFF ... EXEMPT)
  * every finding line (non-BYTE-OK verdicts) collected
  * GATE PASS iff every shard printed GATE: PASS and goldens were examined.
Caveat: match_function_2's callee-identity index only knows objects built IN the same process, so a
shard can leave a few more reloc operands as counted residuals. Verdicts must still be identical -
`--compare <single-threaded audit log>` checks that (run once whenever audit_bytematch changes).

  python tools/audit_parallel.py [-j 7] [--out scratch/baseline/audit_parallel_<date>.txt] [--compare FILE]
Takes and releases the `build` claim itself (agent auditor-par). Exit 0 = GATE PASS (and compare equal).
"""
import argparse, collections, datetime, json, os, re, subprocess, sys, time, uuid

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
COUNT_RE = re.compile(r'^BYTE-OK\s+\d+\s')
PAIR_RE = re.compile(r'([A-Z][A-Z-]+)\s+(\d+)')
TIME_RE = re.compile(r'^UNIT-TIME\s+([\d.]+)\s+(\S.*)$', re.M)
UNIT_TIMES = os.path.join(ROOT, 'scratch', 'baseline', 'unit_times.json')   # {dir: seconds} of the last sweep
FIND_RE = re.compile(r'^\s{1,4}([A-Z][A-Z-]+)\s+(\S+\.match)\b')


def golden_dirs():
    import audit_bytematch as AB
    return AB.all_golden_dirs()


def weight(d):
    g = os.path.join(d, 'goldens')
    n = len(os.listdir(g)) if os.path.isdir(g) else 0
    c = len([f for f in os.listdir(d) if f.endswith(('.cpp', '.c'))]) if os.path.isdir(d) else 0
    return n + 3 * c                     # compile cost per TU + compare cost per golden


def unit_key(d):
    return os.path.relpath(d, ROOT).replace('\\', '/').lower()


def parse(text):
    counts, finds, gate = collections.Counter(), [], None
    for ln in text.splitlines():
        if COUNT_RE.match(ln):
            for k, v in PAIR_RE.findall(ln):
                counts[k] += int(v)
        m = FIND_RE.match(ln)
        if m and m.group(1) != 'BYTE-OK':
            finds.append((m.group(1), m.group(2).lower(), ln.rstrip()))
        if ln.startswith('GATE:'):
            gate = ln.split(' - ')[0]
    return counts, finds, gate


def claim(agent, ttl=120, timeout=300):
    deadline = time.monotonic() + timeout
    while True:
        r = subprocess.run([sys.executable, os.path.join(ROOT, 'tools', 'lr2.py'), 'claim', 'build', '--agent', agent,
                            '--ttl', str(ttl), '--purpose', 'audit_parallel'], capture_output=True, text=True, cwd=ROOT)
        msg = r.stdout.strip()
        if 'CLAIMED' in msg:
            return True, msg
        if not msg.startswith('BUSY ') or time.monotonic() >= deadline:
            return False, msg
        time.sleep(min(1.0, max(0.0, deadline - time.monotonic())))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('-j', type=int, default=max(1, (os.cpu_count() or 4) - 1))
    ap.add_argument('--out')
    ap.add_argument('--compare', help='single-threaded audit_bytematch --all --quiet log to compare against')
    ap.add_argument('--agent', help='build-claim owner (defaults to a unique invocation id)')
    ap.add_argument('--claim-timeout', type=int, default=300,
                    help='seconds to wait for another build owner before failing (default: 300)')
    ap.add_argument('--no-claim', action='store_true', help='caller already holds the build claim (e.g. a spine run)')
    ap.add_argument('--no-targets', action='store_true',
                    help='skip the reloc TARGET stage (tools/reloc_target_check.py --all): what relocated operands '
                         'of byte-DONE rows point AT (literal values, address-claimed globals)')
    ap.add_argument('--no-boundaries', action='store_true',
                    help='skip the boundary stage (tools/audit_boundaries.py): split/merged/overlapping/unowned '
                         'functions and split/merged globals, ratcheted against boundaries_baseline.json')
    a = ap.parse_args()
    if not a.agent:
        a.agent = f'auditor-par-{os.getpid()}-{uuid.uuid4().hex[:8]}'
    if not a.no_claim:
        ok, msg = claim(a.agent, timeout=a.claim_timeout)
        if not ok:
            print('BUSY:', msg); return 3
    t0 = time.time()
    targets = None
    bounds = None
    import gate_state
    gated = gate_state.snapshot()                        # what this run checks, by content (publish gate)
    try:
        try:
            times = json.load(open(UNIT_TIMES, encoding='utf-8'))
        except (OSError, ValueError):
            times = {}
        every = golden_dirs()
        known = [d for d in every if unit_key(d) in times]
        # seconds measured by the last sweep; a dir without one is scaled from its static weight
        rate = sum(times[unit_key(d)] for d in known) / max(1, sum(weight(d) for d in known)) if known else 1.0
        cost = {d: times.get(unit_key(d), weight(d) * rate) for d in every}
        dirs = sorted(every, key=cost.get, reverse=True)
        shards = [[] for _ in range(a.j)]
        load = [0] * a.j
        for d in dirs:                                   # greedy balance, heaviest first
            i = load.index(min(load)); shards[i].append(d); load[i] += cost[d]
        os.makedirs(os.path.join(ROOT, 'scratch', 'baseline'), exist_ok=True)
        procs = []
        for i, sh in enumerate(shards):
            if not sh:
                continue
            log = os.path.join(ROOT, 'scratch', 'baseline', f'audit_{a.agent}_shard{i}.log')
            cmd = [sys.executable, os.path.join(ROOT, 'tools', 'audit_bytematch.py'), '--quiet']
            for d in sh:
                cmd += ['--dir', d]
            env = dict(os.environ, LR2_AGENT=f'{a.agent}-{i}')
            f = open(log, 'w', encoding='utf-8')
            procs.append((i, subprocess.Popen(cmd, stdout=f, stderr=subprocess.STDOUT, cwd=ROOT, env=env), f, log, len(sh)))
        print(f'{len(procs)} shards over {len(dirs)} dirs (j={a.j})', flush=True)
        total, finds, gates = collections.Counter(), [], []
        for i, p, f, log, nd in procs:
            rc = p.wait(); f.close()
            text = open(log, encoding='utf-8', errors='replace').read()
            c, fd, g = parse(text)
            times.update({unit_key(d): float(sec) for sec, d in TIME_RE.findall(text)})
            total.update(c); finds += fd; gates.append((i, g, rc, nd))
            print(f'  shard {i}: {nd} dirs, rc={rc}, {g}, BYTE-OK {c.get("BYTE-OK", 0)}', flush=True)
        with open(UNIT_TIMES, 'w', encoding='utf-8') as tf:
            json.dump(times, tf, indent=0, sort_keys=True)
        # Stage 2 (2026-11-30): reloc TARGET check, still under the build claim. Byte-identical code can
        # point at the wrong constant / global (masked reloc); this stage fails the gate on VALUE-MISMATCH,
        # ID-CONFLICT, or a WEAK positive control. Its lines never match COUNT_RE/FIND_RE (no --compare effect).
        targets = None
        if not a.no_targets:
            tjson = os.path.join(ROOT, 'scratch', 'baseline', f'reloc_targets_{datetime.date.today()}.json')
            tr = subprocess.run([sys.executable, os.path.join(ROOT, 'tools', 'reloc_target_check.py'), '--all',
                                 '-j', str(a.j), '--json', tjson], capture_output=True, text=True, cwd=ROOT,
                                env=dict(os.environ, LR2_AGENT=f'{a.agent}-targets'), errors='replace')
            tout = (tr.stdout or '') + (tr.stderr or '')
            targets = (tr.returncode, [l for l in tout.splitlines()
                                       if l.startswith(('FIELDS', 'ROWS', 'CONTROL', 'RESULT', 'src'))
                                       or 'VALUE-MISMATCH' in l or 'ID-CONFLICT' in l])
            print(f'  targets: rc={tr.returncode} ' + next((l for l in targets[1] if l.startswith('RESULT')), '?'),
                  flush=True)
        # Stage 3 (2026-12-04): BOUNDARIES. Compile-free (~2 s). A byte-identical tree can still carry a row whose
        # extent is split/merged/overlapping, a function body no row owns, or one global under two names; the
        # gate fails on any finding NEW vs docs/evidence/_audit/boundaries_baseline.json. Its lines start with
        # BOUNDARIES / NEW and never match COUNT_RE/FIND_RE (no --compare effect).
        if not a.no_boundaries:
            br = subprocess.run([sys.executable, os.path.join(ROOT, 'tools', 'audit_boundaries.py')],
                                capture_output=True, text=True, cwd=ROOT, errors='replace')
            bout = (br.stdout or '') + (br.stderr or '')
            bounds = (br.returncode, [l.strip() for l in bout.splitlines()
                                      if l.startswith(('BOUNDARIES', '  NEW', '  fixed', 'audit_boundaries'))])
            print(f'  boundaries: rc={br.returncode} ' + (bounds[1][-1] if bounds[1] else '?'), flush=True)
        # Stage 4 (2026-12-24): the size and offset checks of the headers. They are empty in the builds compared with
        # retail (their declarations move VC6's symbol numbers), so they are compiled here. It cannot be skipped.
        hr = subprocess.run([sys.executable, os.path.join(ROOT, 'tools', 'header_checks.py'), '--jobs', str(a.j)],
                            capture_output=True, text=True, cwd=ROOT, errors='replace')
        hout = [l for l in ((hr.stdout or '') + (hr.stderr or '')).splitlines() if l.strip()]
        hchecks = (hr.returncode, hout[-40:] or ['HEADER CHECKS: no output'])
        print(f'  header checks: rc={hr.returncode} ' + hchecks[1][-1], flush=True)
    finally:
        if not a.no_claim:
            subprocess.run([sys.executable, os.path.join(ROOT, 'tools', 'lr2.py'), 'release', 'build', '--agent', a.agent],
                           capture_output=True, cwd=ROOT)
    order = ['BYTE-OK', 'STRICT', 'BYTEDIFF', 'TARGET-SHORT', 'TARGET-LONG', 'SLICE', 'NOLABEL', 'NOINFO',
             'ZEROFN', 'RELOC-FAIL', 'UNOWNED', 'UNVERIF', 'EXEMPT']
    summary = '   '.join(f'{k} {total.get(k, 0)}' for k in order)
    passed = all(g and g.startswith('GATE: PASS') for _, g, _, _ in gates) and total.get('BYTE-OK', 0) > 0
    lines = [l for _, _, l in sorted(finds)]
    if targets is not None:
        lines += ['', 'RELOC TARGETS (tools/reloc_target_check.py --all):'] + ['  ' + l for l in targets[1]]
        passed = passed and targets[0] == 0
    if bounds is not None:
        lines += ['', 'BOUNDARIES (tools/audit_boundaries.py):'] + ['  ' + l for l in bounds[1]]
        passed = passed and bounds[0] == 0
    lines += ['', 'HEADER CHECKS (tools/header_checks.py):'] + ['  ' + l for l in hchecks[1]]
    passed = passed and hchecks[0] == 0
    out = '\n'.join(lines + ['', summary, 'GATE: PASS (parallel)' if passed else 'GATE: FAIL (parallel)',
                             f'wall time {time.time() - t0:.0f} s, {len(procs)} shards'])
    print(out)
    path = a.out or os.path.join(ROOT, 'scratch', 'baseline', f'audit_parallel_{datetime.date.today()}.txt')
    open(path, 'w', encoding='utf-8').write(out + '\n')
    rc = 0 if passed else 1
    if not (a.no_targets or a.no_boundaries):            # a partial run says nothing about publishing
        gate_state.record(gated, passed)
    try:
        import journal
        tgt = (' | targets ' + ('CLEAN' if targets[0] == 0 else f'{targets[0]} finding(s)')) if targets is not None else ''
        tgt += (' | boundaries ' + ('CLEAN' if bounds[0] == 0 else 'NEW finding(s)')) if bounds is not None else ''
        journal.add('gate', f"full gate {'PASS' if passed else 'FAIL'}: BYTE-OK {total.get('BYTE-OK', 0)}, "
                    f"findings {len(finds)}{tgt} -> {os.path.relpath(path, ROOT).replace(os.sep, '/')}")
    except Exception as e:
        print(f'journal: {e}')
    if a.compare:
        base = open(a.compare, encoding='utf-8', errors='replace').read()
        bc, bf, _ = parse(base)
        same_counts = all(bc.get(k, 0) == total.get(k, 0) for k in order)
        bset = {(v, g) for v, g, _ in bf}
        pset = {(v, g) for v, g, _ in finds}
        print('\nCOMPARE vs', os.path.relpath(a.compare, ROOT))
        for k in order:
            if bc.get(k, 0) != total.get(k, 0):
                print(f'  COUNT {k}: single {bc.get(k, 0)} vs parallel {total.get(k, 0)}')
        for v, g in sorted(bset - pset):
            print(f'  ONLY-SINGLE   {v} {g}')
        for v, g in sorted(pset - bset):
            print(f'  ONLY-PARALLEL {v} {g}')
        eq = same_counts and bset == pset
        print('EQUIVALENT' if eq else 'NOT EQUIVALENT')
        rc = rc or (0 if eq else 4)
    return rc


if __name__ == '__main__':
    sys.exit(main())
