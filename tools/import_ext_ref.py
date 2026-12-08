"""import_ext_ref.py - record an external decomp's matched functions as REFERENCE pointers in the ledger.

Use: python tools/import_ext_ref.py <path-to-clone> [--source NAME] [--states IDENTIFIED] [--apply]
     then: python tools/lr2db.py sync

Reads reccmp-style annotations (`// FUNCTION: LEGORACERS2 0xADDR`) from a clone of an external project
(today: Shank-Mods/racers2, LGPL-3.0) and writes one `ext_ref` field per ledger row whose state is in
--states. Field value: "<source>@<commit> FUNCTION <file>:<line> <signature>".

REFERENCE ONLY. The external code uses hand vptr stores, __fastcall dispatch tables, hand deleting dtors
and DecompThiscall - none of it is dev-form (AGENTS.md Rule 0) and it is LGPL-3.0. Read it for layout and
behaviour, then write the real-class form and prove it with match_function_2.py. Never copy it in.

Re-runnable: existing `ext_ref` fields from the same --source are replaced; rows no longer matched lose
theirs. Without --apply it only prints counts.
"""
import argparse, json, os, re, sqlite3, subprocess, sys
from collections import Counter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DB = os.path.join(ROOT, 'docs', 'evidence', '_db', 'lr2.sqlite')
ANN = re.compile(r'^\s*//\s*FUNCTION:\s*LEGORACERS2\s+(0x[0-9a-fA-F]+)')
TAG = re.compile(r'//\s*[A-Z_]+:\s*LEGORACERS2')  # any reccmp annotation (FUNCTION/STUB/GLOBAL/LIBRARY...)
FIELD = 'ext_ref'


def scan(clone):
    src_root = os.path.join(clone, 'LEGO Racers 2')
    out = {}
    for d, _, files in os.walk(src_root):
        for f in files:
            if not f.endswith(('.cpp', '.c', '.h')):
                continue
            p = os.path.join(d, f)
            with open(p, encoding='utf-8', errors='replace') as fh:
                lines = fh.read().splitlines()
            for i, ln in enumerate(lines):
                m = ANN.match(ln)
                if not m:
                    continue
                sig, note = '', ''
                for nxt in lines[i + 1:i + 10]:  # first code line = the definition; else the first plain comment
                    s = nxt.strip()
                    if not s:
                        continue
                    if s.startswith('//'):
                        if TAG.match(s):
                            if note:  # next function's annotation block: stop
                                break
                            continue
                        note = note or s[2:].strip()
                        continue
                    sig = s.rstrip('{').strip()
                    break
                sig = (sig or note)[:160]
                rel = os.path.relpath(p, clone).replace(os.sep, '/')
                out.setdefault(int(m.group(1), 16), (rel, i + 2, sig))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('clone')
    ap.add_argument('--source', default='Shank-Mods/racers2')
    ap.add_argument('--states', default='IDENTIFIED', help='comma list of ledger states to annotate')
    ap.add_argument('--apply', action='store_true')
    a = ap.parse_args()

    commit = subprocess.run(['git', '-C', a.clone, 'rev-parse', '--short=8', 'HEAD'],
                            capture_output=True, text=True).stdout.strip() or 'unknown'
    found = scan(a.clone)
    states = set(a.states.split(','))
    con = sqlite3.connect(DB, timeout=30)
    con.execute('PRAGMA busy_timeout=30000')
    rows = {pc: (key, st, json.loads(order)) for key, pc, st, order in
            con.execute('SELECT key, pc, state, field_order FROM fn WHERE pc IS NOT NULL')}

    by_state = Counter(rows[pc][1] if pc in rows else 'NOT-IN-LEDGER' for pc in found)
    print(f'{a.source}@{commit}: {len(found)} FUNCTION annotations; our state: {dict(by_state)}')
    missing = sorted(pc for pc in found if pc not in rows)
    if missing:
        print(f'not in our ledger ({len(missing)}):', ' '.join(f'0x{pc:08x}' for pc in missing))
    targets = {pc: v for pc, v in found.items() if pc in rows and rows[pc][1] in states}
    print(f'targets ({",".join(sorted(states))}): {len(targets)}')
    if not a.apply:
        print('dry run; pass --apply to write')
        return 0

    prefix = json.dumps(a.source + '@')[:-1]  # JSON-encoded string prefix, without the closing quote
    with con:
        stale = con.execute('SELECT key FROM fn_field WHERE field=? AND json LIKE ?', (FIELD, prefix + '%')).fetchall()
        con.execute('DELETE FROM fn_field WHERE field=? AND json LIKE ?', (FIELD, prefix + '%'))
        n = 0
        for pc, (rel, line, sig) in sorted(targets.items()):
            key, _, order = rows[pc]
            if FIELD not in order:
                order.append(FIELD)
                con.execute('UPDATE fn SET field_order=? WHERE key=?', (json.dumps(order), key))
            val = f'{a.source}@{commit} FUNCTION {rel}:{line} {sig} (reference only, LGPL-3.0, not dev-form)'
            con.execute('INSERT OR REPLACE INTO fn_field VALUES(?,?,?)', (key, FIELD, json.dumps(val, ensure_ascii=False)))
            n += 1
        live = {rows[pc][0] for pc in targets}
        for (key,) in stale:  # drop the field name from field_order where the ref went away
            if key in live:
                continue
            (order,) = con.execute('SELECT field_order FROM fn WHERE key=?', (key,)).fetchone()
            order = [f for f in json.loads(order) if f != FIELD]
            con.execute('UPDATE fn SET field_order=? WHERE key=?', (json.dumps(order), key))
        con.execute("INSERT OR REPLACE INTO db_info VALUES('db_dirty','1')")
    print(f'wrote {FIELD} on {n} rows (removed {len(stale)} old); run: python tools/lr2db.py sync')
    return 0


if __name__ == '__main__':
    sys.exit(main())
