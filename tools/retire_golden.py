# -*- coding: utf-8 -*-
"""retire_golden.py - take a golden out of the byte gate when evidence says its bytes can no longer be
emitted by the row's compiland yet, and put it back later. Owner decision 2026-12-20.

WHY. The gate (audit_bytematch) re-checks EVERY .match file in every goldens/ directory, whatever the
row's ledger state. That is right for a DONE row, and wrong for one that was correctly DEMOTED because
the evidence moved: e.g. a header-inline COMDAT copy (Vector::Dot 0x00431ef0) that its .obj only emits
once its sole out-of-line caller is written. Demoting such a row leaves the golden failing NOLABEL, and
the only alternatives were deleting the golden by hand (forbidden) or blocking the evidence-backed change.

WHAT. `retire` moves the golden (and its .bytes sidecar, if any) to <dir>/goldens/_retired/, keeps the
row's `golden` field unchanged, and records the move in docs/evidence/_audit/retired_goldens.json with
the reason. The file is kept byte-for-byte: it is the pin the row must meet again. `restore` moves it
back and drops the entry. Nothing is deleted.

GUARDS (why this is not an escape hatch):
  * The row must NOT be DONE or REIMPLEMENTED. Demoting is a separate ledger-set step, and needs owner OK.
  * The calling agent must hold the row's address claim.
  * A reason is required and is printed by the gate for every retired golden.
  * audit_bytematch FAILS (RETIRED-DONE) if any registry entry's row is DONE/REIMPLEMENTED, so a row
    cannot be promoted while its golden is out of the gate. ledger-set DONE also refuses on its own,
    because the row's golden path no longer exists until `restore`.

Usage:
    python tools/retire_golden.py retire  --pc 0x00431ef0 --agent doedel --reason "..."
    python tools/retire_golden.py restore --pc 0x00431ef0 --agent doedel
    python tools/retire_golden.py list
"""
import argparse
import datetime
import json
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import safe_write as SW  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STATUS = os.path.join(ROOT, 'docs', 'evidence', '_audit', 'status.json')
REGISTRY = os.path.join(ROOT, 'docs', 'evidence', '_audit', 'retired_goldens.json')
GATED_STATES = ('DONE', 'REIMPLEMENTED')


def norm(p):
    return (p or '').replace('\\', '/').lower()


def load_registry():
    if not os.path.exists(REGISTRY):
        return {}
    return json.load(open(REGISTRY, encoding='utf-8'))


def save_registry(reg):
    if reg:
        SW.write_text_atomic(REGISTRY, json.dumps(dict(sorted(reg.items())), indent=1) + '\n')
    elif os.path.exists(REGISTRY):
        os.remove(REGISTRY)


def load_rows():
    rows = json.load(open(STATUS, encoding='utf-8')).get('functions', {})
    return {k.lower(): v for k, v in rows.items() if k.startswith('0x')}


def find_row(pc):
    want = int(pc, 16)
    for k, v in load_rows().items():
        if int(k, 16) == want:
            return k, v
    raise SystemExit('REFUSED: no ledger row at %s' % pc)


def holds_claim(pc, agent):
    out = subprocess.run([sys.executable, os.path.join(ROOT, 'tools', 'lr2.py'), 'claims'],
                         capture_output=True, text=True, cwd=ROOT).stdout
    want = int(pc, 16)
    for line in out.splitlines():
        parts = line.split()
        if len(parts) >= 2 and parts[0].lower().startswith('0x') and parts[1].split('/')[-1] == agent:
            try:
                if int(parts[0], 16) == want:
                    return True
            except ValueError:
                pass
    return False


def retired_path(golden):
    d, f = os.path.split(golden.replace('\\', '/'))
    return d + '/_retired/' + f


def move(src_rel, dst_rel):
    src, dst = os.path.join(ROOT, src_rel), os.path.join(ROOT, dst_rel)
    if os.path.exists(dst):
        raise SystemExit('REFUSED: %s already exists' % dst_rel)
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    os.replace(src, dst)
    for ext in ('.bytes',):
        if os.path.exists(src + ext):
            os.replace(src + ext, dst + ext)


def drop_identical_copy(retired_rel, live_rel):
    """fetch_repos.py rebuilds the live golden when another checkout re-promotes the row, but the registry entry and
    the _retired copy stay (owner OK 22.12.2026). When every live file equals its retired one, drop the retired
    duplicate and return True. Any difference or missing sidecar: False, and move() refuses."""
    pairs = []
    for ext in ('', '.bytes'):
        old, live = (os.path.join(ROOT, r) + ext for r in (retired_rel, live_rel))
        if ext and not os.path.exists(old) and not os.path.exists(live):
            continue
        if not (os.path.exists(old) and os.path.exists(live)):
            return False
        with open(old, 'rb') as f, open(live, 'rb') as g:
            if f.read() != g.read():
                return False
        pairs.append(old)
    for old in pairs:
        os.remove(old)
    return True


def cmd_retire(a):
    key, row = find_row(a.pc)
    state = row.get('state')
    if state in GATED_STATES:
        raise SystemExit('REFUSED: row %s is %s -- demote it first (ledger-set --state IDENTIFIED, '
                         'owner OK), then retire its golden' % (key, state))
    golden = row.get('golden')
    if not golden:
        raise SystemExit('REFUSED: row %s has no golden' % key)
    if not os.path.isfile(os.path.join(ROOT, golden)):
        raise SystemExit('REFUSED: golden %s is not on disk' % golden)
    if not a.reason or len(a.reason.strip()) < 20:
        raise SystemExit('REFUSED: give the evidence in --reason (at least a sentence)')
    if not holds_claim(a.pc, a.agent):
        raise SystemExit('REFUSED: %s does not hold the claim on %s' % (a.agent, a.pc))
    reg = load_registry()
    k = norm(golden)
    if k in reg:
        raise SystemExit('REFUSED: %s is already retired' % golden)
    dst = retired_path(golden)
    move(golden, dst)
    reg[k] = {'pc': key, 'golden': golden.replace('\\', '/'), 'retired_to': dst,
              'state_at_retire': state, 'reason': a.reason.strip(), 'agent': a.agent,
              'date': datetime.date.today().isoformat()}
    save_registry(reg)
    print('RETIRED %s -> %s' % (golden, dst))


def cmd_restore(a):
    key, row = find_row(a.pc)
    if not holds_claim(a.pc, a.agent):
        raise SystemExit('REFUSED: %s does not hold the claim on %s' % (a.agent, a.pc))
    reg = load_registry()
    k = norm(row.get('golden'))
    if k not in reg:
        raise SystemExit('REFUSED: %s has no retired golden' % key)
    e = reg.pop(k)
    if not drop_identical_copy(e['retired_to'], e['golden']):
        move(e['retired_to'], e['golden'])
    save_registry(reg)
    print('RESTORED %s (the gate checks it again; re-promote via match-record BYTE-OK + ledger-set DONE)'
          % e['golden'])


def cmd_list(_a):
    reg = load_registry()
    rows = load_rows()
    for k, e in sorted(reg.items()):
        st = (rows.get(e['pc'].lower()) or {}).get('state')
        print('%s  %-12s %s  [%s %s]  %s' % (e['pc'], st, e['golden'], e['agent'], e['date'], e['reason']))
    print('%d retired golden(s)' % len(reg))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sub = ap.add_subparsers(dest='cmd', required=True)
    r = sub.add_parser('retire')
    r.add_argument('--pc', required=True)
    r.add_argument('--agent', required=True)
    r.add_argument('--reason', required=True)
    s = sub.add_parser('restore')
    s.add_argument('--pc', required=True)
    s.add_argument('--agent', required=True)
    sub.add_parser('list')
    a = ap.parse_args()
    {'retire': cmd_retire, 'restore': cmd_restore, 'list': cmd_list}[a.cmd](a)
    return 0


if __name__ == '__main__':
    sys.exit(main())
