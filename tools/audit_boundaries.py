#!/usr/bin/env python3
"""audit_boundaries.py - compile-free boundary ratchet for functions AND globals (built 2026-12-04).

WHY. Split and merged functions are the classic failure of a decomp ledger: a row whose pc_size stops
short (a split) or runs into its neighbour (a merge) fabricates evidence for every later reader, and
only byte-DONE rows have their extent proven by the gate. The detectors below already existed as
one-off sweeps that nobody ran; this tool runs them together, adds the global-side checks, and
RATCHETS: every finding is recorded BY IDENTITY in docs/evidence/_audit/boundaries_baseline.json, and
any finding not in the baseline fails. (Identity, not counts: fixing one item must not hide a new one.)

FUNCTION checks (ledger = status.json rows with pc_addr + pc_size):
  fn_overlap        two rows whose extents intersect (fold aliases / marker rows excluded)
                    -- detector: audit_pc_extents.find_overlaps
  fn_no_terminator  a row whose extent does not end on ret / ret imm16 / jmp  (split or overrun)
                    -- detector: audit_extent_terminator.classify, gated on its DONE control
  fn_interior_call  a 16-ALIGNED direct-call target strictly INSIDE a non-vendored row (a merge:
                    one row swallowing a second function). Only REAL call sites count: the e8 must
                    start a `call` in the cached whole-exe listing (false e8 decodes are dropped).
  fn_uncovered      a direct-call target below the CRT/vendored cut that no row covers (missing body)
  fn_data_only      a body reached only through a .rdata/.data pointer that no row covers
                    (vtable-only methods; DirectShow-installed ones excluded as vendored)
                    -- detectors: audit_unrowed_entries.call_targets / data_only_bodies

GLOBAL checks (source = `// 0x00XXXXXX` address comments on declarations in include/ and src/,
data range >= 0x0052f000, vendored dirs skipped; class qualifiers dropped, so `cX::Foo` == `Foo`):
  glob_multiname    one address declared under 2+ different names (a split identity)
  glob_multiaddr    one name declared at 2+ different addresses (a merge, or a copy-paste address)
  glob_inside_item  a claimed address strictly INSIDE a sized Ghidra data item (pc_global):
                    a member declared as its own global, or a wrong Ghidra type -- read before acting

  python tools/audit_boundaries.py                  check vs baseline; exit 1 on any NEW finding
  python tools/audit_boundaries.py --list [CHECK]   print every current finding (optionally one check)
  python tools/audit_boundaries.py --write-baseline (re)write the baseline -- after a FIX, or with
                                                    a journal line when a new finding is accepted
  python tools/audit_boundaries.py --selftest       detector controls only (no binary/ledger needed)
"""
import argparse
import bisect
import collections
import contextlib
import io
import json
import os
import re
import sqlite3
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

BASE = os.path.join(REPO, 'docs', 'evidence', '_audit', 'boundaries_baseline.json')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
DB = os.path.join(REPO, 'docs', 'evidence', '_db', 'lr2.sqlite')

CHECKS = ('fn_overlap', 'fn_no_terminator', 'fn_interior_call', 'fn_uncovered', 'fn_data_only',
          'glob_multiname', 'glob_multiaddr', 'glob_inside_item')

# ---------------------------------------------------------------- global-side source scan
DATA_LO = 0x0052f000          # first byte past .text (0x00401000 + 0x12DA08, rounded up)
EXT = ('.c', '.cpp', '.h', '.hpp', '.inl')
VENDORED_DIR = re.compile(r'(^|/)(src/crt|src/vendor[^/]*)(/|$)|ogg|vorbis', re.I)
# The address must OPEN the comment (`int x; // 0x0057...`), so prose that merely mentions an
# address in a member's comment is not a claim.
ADDR_COMMENT = re.compile(r'//\s*(?:@\s*)?(?:0x)?0*([4-7][0-9A-Fa-f]{5})\b')
DECL = re.compile(r'^\s*(?:extern\s+|static\s+)?(?:(?:const|volatile|unsigned|signed|struct|class|enum)\s+)*'
                  r'[A-Za-z_][\w:<>,]*(?:\s*\*+\s*|\s+|\s*&\s*)\**\s*([A-Za-z_][\w:]*)\s*'
                  r'(?:\[[^\]]*\]\s*)*(?:=[^;]*)?;')


def scan_global_claims(files):
    """files: iterable of (relpath, text). -> {addr: {name: [relpath:line, ...]}}"""
    claims = collections.defaultdict(lambda: collections.defaultdict(list))
    for rel, text in files:
        for i, line in enumerate(text.split('\n'), 1):
            if '//' not in line:
                continue
            code, com = line.split('//', 1)
            m = ADDR_COMMENT.match('//' + com)
            if not m:
                continue
            a = int(m.group(1), 16)
            if a < DATA_LO or '(' in code:
                continue
            d = DECL.match(code)
            if d:
                claims[a][d.group(1).split('::')[-1]].append('%s:%d' % (rel, i))
    return claims


def tree_files():
    for top in ('include', 'src'):
        for dp, dn, fn in os.walk(os.path.join(REPO, top)):
            dn[:] = [x for x in dn if x not in ('goldens', '__pycache__')]
            for f in fn:
                if not f.lower().endswith(EXT):
                    continue
                p = os.path.join(dp, f)
                rel = os.path.relpath(p, REPO).replace('\\', '/')
                if VENDORED_DIR.search(rel):
                    continue
                try:
                    yield rel, open(p, encoding='utf-8', errors='replace').read()
                except OSError:
                    pass


def global_findings(claims, items):
    """claims from scan_global_claims; items: sorted [(addr, size, type, name)] of sized data."""
    out = {'glob_multiname': {}, 'glob_multiaddr': {}, 'glob_inside_item': {}}
    by_name = collections.defaultdict(set)
    for a, names in claims.items():
        for n in names:
            by_name[n].add(a)
        if len(names) > 1:
            out['glob_multiname']['0x%08x' % a] = ', '.join(
                '%s (%s)' % (n, names[n][0]) for n in sorted(names))
    for n, addrs in by_name.items():
        if len(addrs) > 1:
            out['glob_multiaddr'][n] = ', '.join(
                '0x%08x (%s)' % (a, claims[a][n][0]) for a in sorted(addrs))
    starts = [x[0] for x in items]
    for a, names in claims.items():
        i = bisect.bisect_right(starts, a) - 1
        if i >= 0 and items[i][0] < a < items[i][0] + items[i][1]:
            it = items[i]
            out['glob_inside_item']['0x%08x' % a] = '%s inside 0x%08x+0x%x %s %s' % (
                '/'.join(sorted(names)), it[0], it[1], it[2], it[3])
    return out


# ---------------------------------------------------------------- function side
def function_findings(st, pe):
    import audit_pc_extents as PX
    import audit_extent_terminator as TX
    import audit_unrowed_entries as UX
    import ledger_vendor as LV

    out = {k: {} for k in CHECKS if k.startswith('fn_')}
    rows = []
    for k, v in st.items():
        a, s = PX.key_addr(k), PX.parse_hex(v.get('pc_size'))
        if a is None or not s:
            continue
        rows.append((a, s, k, v))
    rows.sort(key=lambda r: (r[0], r[1], r[2]))

    for x, y in PX.find_overlaps(rows):
        if PX.key_addr(x[2]) == PX.key_addr(y[2]):
            continue
        if PX.MARKER.search(x[3].get('ps2_name') or '') or PX.MARKER.search(y[3].get('ps2_name') or ''):
            continue
        out['fn_overlap']['%s|%s' % (x[2], y[2])] = '0x%08x+0x%x runs 0x%x into 0x%08x' % (
            x[0], x[1], x[0] + x[1] - y[0], y[0])

    ctl = [r for r in rows if r[3].get('state') == 'DONE']
    ok = sum(1 for r in ctl if TX.classify(pe, r[0], r[1]) not in (None, 'OUT-OF-TEXT'))
    if ctl and ok * 100.0 / len(ctl) < 97.0:
        raise SystemExit('audit_boundaries: terminator model fails its DONE control (%d/%d) -- '
                         'fix audit_extent_terminator, the findings would be noise' % (ok, len(ctl)))
    for a, s, k, v in rows:
        if v.get('state') in ('DONE', LV.VENDORED):
            continue                       # DONE: extent proven by the gate; VENDORED: aggregate rows (CRT, SDK data)
        if TX.classify(pe, a, s) in (None, 'OUT-OF-TEXT'):
            out['fn_no_terminator'][k] = '[%s] size 0x%x %s' % (
                v.get('state'), s, (v.get('ps2_name') or '')[:60])

    starts = {r[0]: r[1] for r in rows}
    srt = sorted(starts)
    meta = {r[0]: r for r in rows}

    def covering(t):
        i = bisect.bisect_right(srt, t) - 1
        if i >= 0 and srt[i] <= t < srt[i] + max(starts[srt[i]], 1):
            return meta[srt[i]]
        return None

    with contextlib.redirect_stdout(io.StringIO()):     # the helpers narrate; we only want sets
        targets = UX.call_targets(pe)
    # REAL CALL SITES ONLY. call_targets() is a linear 0xE8 byte walk, so an `e8` inside another
    # instruction (`8b e8` = mov ebp,eax; a `c7 45 e8 ..` ModRM byte; an absolute address) yields a
    # phantom target. A site counts only if the cached whole-exe linear-sweep listing starts a `call`
    # instruction there. Calibrated 2026-12-04 on the t1318 hand-read set: the six FALSE interior hits
    # (0x436650 0x43bb30 0x446eb0 0x48e710 0x48e7e0 0x4cc6e0) are all rejected, the REAL 0x44ec20 kept.
    real = real_call_sites()
    at_start = [t for t in targets if t in starts]
    kept = sum(1 for t in at_start if any(s in real for s in targets[t]))
    if at_start and kept * 100.0 / len(at_start) < 99.0:
        raise SystemExit('audit_boundaries: call-site filter fails its control (%d/%d targets at a rowed '
                         'start keep a real call site) -- the listing is stale or desynced' % (kept, len(at_start)))
    targets = {t: [s for s in v if s in real] for t, v in targets.items()}
    targets = {t: v for t, v in targets.items() if v}
    with contextlib.redirect_stdout(io.StringIO()):
        vend_audio = UX.vendored_audio(targets, starts)
        bodies, thunk_t = UX.data_only_bodies(pe, targets, starts)
        ds = UX.directshow_blind(pe, targets, starts, {r[0]: (r[3].get('ps2_name') or '') for r in rows})
    for t in sorted(targets):
        if t in starts or t >= UX.CRT:
            continue
        cov = covering(t)
        if cov:
            if cov[3].get('state') == LV.VENDORED or t % 16:
                continue
            out['fn_interior_call']['0x%08x' % t] = 'x%d inside %s +0x%x [%s] %s' % (
                len(targets[t]), cov[2], cov[1], cov[3].get('state'), (cov[3].get('ps2_name') or '')[:50])
        elif t not in vend_audio:
            out['fn_uncovered']['0x%08x' % t] = 'x%d direct call(s), first from 0x%08x' % (
                len(targets[t]), targets[t][0])
    for t in sorted(set(bodies) | set(thunk_t)):
        if t in ds:
            continue
        out['fn_data_only']['0x%08x' % t] = 'data pointer only' if t in bodies else 'behind an e9 thunk'
    return out


def real_call_sites():
    """Addresses where the cached whole-exe dumpbin listing starts a `call` instruction."""
    import match_function_2 as M
    with contextlib.redirect_stdout(io.StringIO()):
        lines = M.og_disasm_cached()
    out = set()
    for ln in lines:
        m = M.INSN.match(ln)
        if m and m.group(3).startswith('call'):
            out.add(int(m.group(1), 16))
    return out


def sized_data_items():
    if not os.path.exists(DB):
        return []
    con = sqlite3.connect(DB)
    items = []
    for a, s, t, n in con.execute('SELECT addr, size, type, name FROM pc_global'):
        a = int(a, 16) if isinstance(a, str) else a
        if a is not None and s and s > 4 and DATA_LO <= a < 0x00700000:
            items.append((a, s, t or '', n or ''))
    return sorted(items)


def measure():
    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']
    pe = open(PE, 'rb').read()
    res = function_findings(st, pe)
    res.update(global_findings(scan_global_claims(tree_files()), sized_data_items()))
    return res


# ---------------------------------------------------------------- controls
def selftest():
    import audit_extent_terminator as TX
    # global split / merge / inside-item must fire, and plain claims must not
    files = [('a.h', 'extern int g_foo;   // 0x00579140\nstatic float k; // 0x0052fa14\n'
                     'int c::Bar;  // 0x00560000\n'),
             ('b.cpp', 'int PhysicsFPS;   // 0x00579140  the real name\nint k; // 0x0052fa18\n'
                       'void F(); // 0x00579140 a function, not a claim\n'
                       '    int capacity; // +0x08 member, not a claim\n'
                       '    int stride;   // read by the getter at 0x00579140 -- prose, not a claim\n'
                       'int Bar; // 0x00560000 same name via qualifier\n')]
    c = scan_global_claims(files)
    assert set(c[0x579140]) == {'g_foo', 'PhysicsFPS'}, c[0x579140]
    assert set(c[0x560000]) == {'Bar'}, 'class qualifier must be dropped'
    f = global_findings(c, [(0x0052fa10, 0x10, 'float[4]', 'tbl')])
    assert list(f['glob_multiname']) == ['0x00579140'], f['glob_multiname']
    assert set(f['glob_multiaddr']) == {'k'}, f['glob_multiaddr']
    assert set(f['glob_inside_item']) == {'0x0052fa14', '0x0052fa18'}, f['glob_inside_item']
    assert not global_findings(c, [(0x0052fa14, 4, 'float', 'k')])['glob_inside_item'], \
        'an item that STARTS at the claim is not "inside"'
    # terminator model: a ret-ending body passes, a body cut mid-instruction fails
    TVA, TRO = TX.TVA, TX.TRO
    pe = bytearray(TRO + 0x40)
    pe[TRO:TRO + 8] = b'\x55\x8b\xec\x33\xc0\x5d\xc3\x90'     # push ebp; mov ebp,esp; xor; pop; ret; nop
    assert TX.classify(bytes(pe), TVA, 8) == 'ret'
    assert TX.classify(bytes(pe), TVA, 4) is None, 'a split (extent ends mid-body) must be caught'
    # two-level switch tail (KeywordActor 0x0047d100 shape): ret, `8d 49 00` filler, a dword jump
    # table into the function, then a byte index table. The filler+ret must NOT be eaten as a 3rd entry.
    body = b'\x55\x8b\xec\x5d\xc3' + b'\x8d\x49\x00'
    tbl = (TVA + 1).to_bytes(4, 'little') + (TVA + 2).to_bytes(4, 'little')
    sw = body + tbl + bytes([0, 1, 1, 0, 1])
    pe2 = bytearray(TRO + 0x40)
    pe2[TRO:TRO + len(sw)] = sw
    assert TX.classify(bytes(pe2), TVA, len(sw)) == 'ret', 'switch byte index table must be stripped'
    pe2[TRO + len(sw) - 1] = 7                  # an index past the table is not an index table
    assert TX.classify(bytes(pe2), TVA, len(sw)) is None, 'a byte >= table size must not be stripped'
    # a call to CRT exit() ends a function (0x004f2740 shape: push 1; call 0x0051b1a2)
    a = 0x004f2988 - 2
    pe3 = bytearray(TRO + 0x10)
    rel = (0x0051B1A2 - (a + 7)).to_bytes(4, 'little', signed=True)
    pe3[TRO:TRO + 7] = b'\x6a\x01\xe8' + rel
    assert TX.classify(bytes(pe3[:TRO]) + b'\0' * (a - TVA) + bytes(pe3[TRO:TRO + 7]), a, 7) == 'call exit'
    # overlap detector (its own inline asserts run on import as well)
    import audit_pc_extents as PX
    assert len(PX.find_overlaps([(0x10, 0x20, 'A', {}), (0x20, 8, 'B', {})])) == 1
    print('selftest: PASS (global split/merge/inside, terminator, overlap controls)')
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--list', nargs='?', const='all', metavar='CHECK')
    ap.add_argument('--write-baseline', action='store_true')
    ap.add_argument('--selftest', action='store_true')
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    selftest_quiet = io.StringIO()
    with contextlib.redirect_stdout(selftest_quiet):
        selftest()                        # controls first, every run: a blind detector passes everything
    res = measure()
    base = json.load(open(BASE)) if os.path.exists(BASE) else {}

    def w(s):
        sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))

    new_total = 0
    w('BOUNDARIES: ' + '  '.join('%s %d' % (k, len(res[k])) for k in CHECKS))
    for k in CHECKS:
        old = set(base.get(k, {}))
        new = sorted(set(res[k]) - old)
        gone = sorted(old - set(res[k]))
        new_total += len(new)
        for i in new:
            w('  NEW  %-17s %s  %s' % (k, i, res[k][i]))
        if gone:
            w('  fixed %-16s %d (run --write-baseline to lock in)' % (k, len(gone)))
        if a.list in ('all', k):
            for i in sorted(res[k]):
                w('  %-17s %s  %s' % (k, i, res[k][i]))
    if a.write_baseline:
        os.makedirs(os.path.dirname(BASE), exist_ok=True)
        with open(BASE, 'w', encoding='utf-8', newline='\n') as f:
            json.dump({k: res[k] for k in CHECKS}, f, indent=1, sort_keys=True)
            f.write('\n')
        w('baseline written: ' + os.path.relpath(BASE, REPO))
        try:
            import journal
            journal.add('ratchet', 'boundaries baseline written: ' +
                        ' · '.join('%s %d' % (k, len(res[k])) for k in CHECKS))
        except Exception:
            pass
        return 0
    if new_total:
        w('BOUNDARIES FAIL: %d new finding(s) -- a row extent or a global identity regressed. '
          'Fix it; accept only with a journal line + --write-baseline.' % new_total)
        return 1
    w('BOUNDARIES PASS (no new split/merge/overlap findings)')
    return 0


if __name__ == '__main__':
    sys.exit(main())
