# -*- coding: utf-8 -*-
"""Did the gate actually RUN?  (t1279)

⛔⛔⛔ A GATE THAT DID NOT RUN IS NOT A GATE THAT PASSED, AND IT REPORTS EXIT 0.

t1278 launched `python tools/audit_bytematch.py --dir src/localisation ... | tail -10` from a shell
whose working directory a `cd` in an earlier command had moved into `src/localisation`.  The tool
path resolved to `src/localisation/tools/audit_bytematch.py`, python died with
`can't open file`, and the task still reported **completed (exit code 0)** -- because a pipeline's
exit status is the LAST element's, and `tail` succeeded.  The error text went to stdout and passed
through `tail` looking like ordinary output.

⚠ EVERY gate this loop runs is shaped `<tool> | tail -N`, so every one of them can report success
while doing nothing.  The habit that catches it is reading the sweep's OUTPUT for its BYTE-OK /
GATE: line rather than its exit status -- and a habit that lives only in a log entry is the thing
this loop keeps re-learning.  So it is a tool.

⚠ THE AUDITOR CAN COUNT ITSELF.  A captured output file is written WHILE the scan runs, so a run
launched into the same directory may see one extra, partially-written, gate-shaped file.  t1279 saw
33 where a recount a moment later saw 32 with identical sets.  **Re-run once and compare the SETS,
not the counts, before believing a one-file difference.**

Usage:
    python tools/gate_ran.py --dir <task-output-dir>      # audit a session's task outputs
    python tools/gate_ran.py --control                    # synthetic controls, no I/O
"""
import argparse
import glob
import os
import time
import sys

GATE_MARKS = ('audit_bytematch', 'BYTE-OK', 'GATE:')
FAIL_MARKS = ("can't open file", 'No such file or directory', 'ModuleNotFoundError')


def gate_verdict_present(text):
    """'RAN' | 'NO VERDICT' | None for one captured command output.

    None      -- this output is not a gate invocation at all, so it is not this tool's business.
    'RAN'     -- it carries a `GATE:` verdict line, which only audit_bytematch's own summary emits.
    'NO VERDICT' -- it LOOKS like a gate (it names the tool, or printed a BYTE-OK line) but produced
                 no verdict: the sweep never started, died early, or was truncated.  ⛔ That is
                 UNVERIFIED, exactly like a SLICE or NOLABEL row -- not clean.

    ⚠ Deliberately does NOT read the exit status, because the exit status is what lied.  Pure.
    """
    if text is None or not text.strip():
        # ⛔⛔ EMPTY IS ITS OWN ANSWER, NOT "not a gate" (t1282).  t1281 read a gate's output file
        # while the sweep was still writing it, saw zero bytes, and briefly took that for "produced
        # nothing" -- and the FIRST version of this tool returned None here, so the very check
        # written to catch a gate that did not run would have dropped it.  ⚠ "Still running" and
        # "produced nothing" are the SAME BYTES; content alone cannot separate them, so the honest
        # class is UNKNOWN and the caller must settle it (with --expect, or by waiting).
        return 'EMPTY'
    looks = any(m in text for m in GATE_MARKS)
    if not looks:
        return None
    return 'RAN' if 'GATE:' in text else 'NO VERDICT'


def audit(dirpath):
    """[(filename, verdict, first_line)] for every *.output under dirpath, oldest first."""
    out = []
    for f in sorted(glob.glob(os.path.join(dirpath, '*.output')), key=os.path.getmtime):
        try:
            t = open(f, 'rb').read().decode('utf-8', 'replace')
        except IOError:
            continue
        v = gate_verdict_present(t)
        if v is None:
            continue
        first = ''
        for line in t.splitlines():
            if line.strip():
                first = line.strip()[:70]
                break
        if v == 'EMPTY':
            age = time.time() - os.path.getmtime(f)
            first = 'empty; last written %.0fs ago (a fresh one is probably STILL RUNNING)' % age
        out.append((os.path.basename(f), v, first))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--dir', help='directory of captured task output files')
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--expect', type=int, default=None,
                    help='how many gate verdicts the caller launched; fewer is a failure')
    args = ap.parse_args()

    if args.control:
        ok = True
        # catches: the live t1278 case -- the sweep never started, and exit code 0 hid it.
        c1 = gate_verdict_present("python.exe: can't open file "
                                  "'...\\src\\localisation\\tools\\audit_bytematch.py'") == 'NO VERDICT'
        print('  POSITIVE: a missing-script error IS a gate that did not run   %s'
              % ('PASS' if c1 else 'FAIL'))
        # catches: a real pass being reported as a failure.
        c2 = gate_verdict_present('  == src/x  (1 src, 8 fns)\nBYTE-OK 7\nGATE: PASS') == 'RAN'
        print('  NEGATIVE: a real sweep with a verdict line is RAN            %s'
              % ('PASS' if c2 else 'FAIL'))
        # catches: a sweep KILLED after printing counts but before its verdict -- BYTE-OK alone is
        # not a verdict, and reading only the counts would call this clean.
        c3 = gate_verdict_present('  == src/x  (1 src, 8 fns)\nBYTE-OK 7   STRICT 0') == 'NO VERDICT'
        print('  POSITIVE: BYTE-OK without a GATE: line is NOT a verdict      %s'
              % ('PASS' if c3 else 'FAIL'))
        # catches: claiming jurisdiction over every command the session ever ran.
        # ⚠ THIS CONTROL ONCE PINNED THE DEFECT: until t1282 it also asserted that '' returns None,
        # which is exactly the hole t1281 fell into.  A control that encodes the bug must be
        # CORRECTED when the bug is fixed -- not deleted, and not left to fail.  Narrowed to
        # NON-EMPTY non-gate text, which is the property actually worth pinning.
        c4 = gate_verdict_present('status.json 1 -> 2 bytes; 4 rows repointed') is None
        print('  NEGATIVE: a non-gate output is not this tool\'s business      %s'
              % ('PASS' if c4 else 'FAIL'))
        # catches: THE HOLE t1281 WALKED INTO -- an empty output dropped as 'not a gate', so the
        # one check guarding every PASS claim would not have reported the gate it was written for.
        c5 = (gate_verdict_present('') == 'EMPTY'
              and gate_verdict_present(' \t\r\n ') == 'EMPTY')
        print('  POSITIVE: an EMPTY output is its own class, not "not a gate"  %s'
              % ('PASS' if c5 else 'FAIL'))
        # catches: folding EMPTY into NO VERDICT, which would call a running sweep a failure.
        c6 = gate_verdict_present('') != 'NO VERDICT'
        print('  NEGATIVE: EMPTY is not the same verdict as NO VERDICT        %s'
              % ('PASS' if c6 else 'FAIL'))
        ok = c1 and c2 and c3 and c4 and c5 and c6
        print('CONTROLS: %d/6 PASS' % sum([c1, c2, c3, c4, c5, c6]))
        return 0 if ok else 1

    if not args.dir:
        ap.error('--dir is required unless --control')
    rows = audit(args.dir)
    ran = [r for r in rows if r[1] == 'RAN']
    bad = [r for r in rows if r[1] == 'NO VERDICT']
    empty = [r for r in rows if r[1] == 'EMPTY']
    print('gate-shaped outputs: %d   RAN: %d   NO VERDICT: %d   EMPTY/UNKNOWN: %d'
          % (len(rows), len(ran), len(bad), len(empty)))
    for f, v, first in bad:
        print('   NO VERDICT  %-18s %s' % (f, first))
    for f, v, first in empty:
        print('   EMPTY       %-18s %s' % (f, first))
    if not bad and not empty:
        print('   every gate-shaped output carries a verdict.')
    print('')
    if args.expect is not None:
        print('EXPECTED at least %d verdicts, saw %d.' % (args.expect, len(ran)))
        if len(ran) < args.expect:
            print('! FEWER VERDICTS THAN GATES LAUNCHED -- one did not run, or has not finished.')
            return 1
    print('! a gate with NO VERDICT is UNVERIFIED, not clean -- re-run it before quoting a PASS.')
    print('! an EMPTY output is UNKNOWN: still running and produced nothing are the SAME BYTES.')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
