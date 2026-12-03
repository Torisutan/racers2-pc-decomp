#!/usr/bin/env python
"""Mechanize "join name -> class -> ADDRESS": does every row's ps2_name agree with LR2.MAP's
ADDRESSED table, and does the row's ps2_addr point at the right PS2 function?

WHY (t1081). t1078 found a byte-DONE row named `cQuadRing::cQuadRing()` whose body is
`cQuadRing::Render()`. The name was real and the class was right; only the ADDRESS was wrong, and
nothing checked it. t1080 turned that into a screen:

    does the row's oracle name have an addressed .text entry in LR2.MAP?
      NO  (name-only => the PS2 inlined it)   -> an EMPTY ps2_addr is CORRECT, not a gap
      YES, but ps2_addr is empty or differs   -> RED FLAG

LR2.MAP's addressed table carries DEMANGLED names ("cStartLightsManager::Render()"), so a row's
ps2_name joins to it directly -- no mangling needed.

VERDICTS
  ok-match      addressed in the oracle, and the row's ps2_addr equals that address
  MISMATCH      addressed, row has a ps2_addr, and it points somewhere else        <- real defect
  UNJOINED      addressed, but the row records no ps2_addr                         <- t1078's shape
  ok-nameonly   the oracle has the name but no address (inlined on PS2); row has no ps2_addr
  odd-nameonly  name-only in the oracle, yet the row carries a ps2_addr anyway
  (rows whose ps2_name is prose, [inferred], or absent from the oracle are out of scope and counted)

⚠ UNJOINED IS NOT AUTOMATICALLY A DEFECT. A row can be correctly named and simply never have had its
ps2_addr filled in; t1069's note on mass-filling says an address derived from a name agrees with the
name by construction and would look measured. So UNJOINED is a WORKLIST, and MISMATCH is the alarm.

CONTROLS, both directions:
  * t1078's corrected row 0x004787e0 must now be ok-match against PS2 0x0035c7f0.
  * t1080's two rows (0x00410040, 0x0045f900) must be ok-nameonly.
  * a fabricated name must resolve to nothing.

Usage: python tools/audit_name_address_join.py [--list VERDICT]
"""
import argparse
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
MAP = os.path.join(REPO, 'docs', 'reference', 'LR2.MAP')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
ADDR_LINE = re.compile(r'^\s*([0-9A-F]{8})\s+([0-9A-F]{8})\s+\.text\s+(.*?)\t')


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--list', dest='want')
    args = ap.parse_args()

    addressed = {}
    nameonly = set()
    text = open(MAP, 'rb').read().decode('latin-1')
    for line in text.splitlines():
        m = ADDR_LINE.match(line)
        if m:
            addressed.setdefault(m.group(3).strip(), []).append(int(m.group(1), 16))
    # ⛔ NAME-ONLY SYMBOLS IN LR2.MAP ARE MANGLED, NOT DEMANGLED. The first version scanned for
    # demangled `Class::Method(...)` anywhere in the file, which only ever matches the ADDRESSED
    # table -- so ok-nameonly came back 0 and both t1080 controls failed as `not-in-oracle`. The
    # EGCS form is `<method>__<len><Class>` (and `__ct__`/`__dt__` for ctor/dtor), which is what
    # tools/audit_inferred_names.py probes; the length prefix is also the identifier boundary that
    # stops `cRegisterSpotLight` matching inside `cRegisterSpotLightLinker` (t1069).
    mangled = set(re.findall(r'([A-Za-z_]\w*__\d+[A-Za-z_]\w*)', text))
    mangled |= set(re.findall(r'(__ct__\d+[A-Za-z_]\w*|__dt__\d+[A-Za-z_]\w*)', text))

    def oracle_knows(cls, meth):
        if meth == cls:
            pre = '__ct__%d%s' % (len(cls), cls)
        elif meth == '~' + cls:
            pre = '__dt__%d%s' % (len(cls), cls)
        else:
            pre = '%s__%d%s' % (meth, len(cls), cls)
        return any(x.startswith(pre) for x in mangled)

    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']
    verdicts = {}
    for k, v in st.items():
        nm = (v.get('ps2_name') or '').strip()
        if not nm or '[' in nm or '::' not in nm:
            verdicts.setdefault('out-of-scope', []).append((k, nm, None))
            continue
        raw = (v.get('ps2_addr') or '').strip()
        try:
            pa = int(raw, 16) if raw else None
        except ValueError:
            pa = None
        if nm in addressed:
            slots = addressed[nm]
            if pa is None:
                verdicts.setdefault('UNJOINED', []).append((k, nm, slots))
            elif pa in slots:
                verdicts.setdefault('ok-match', []).append((k, nm, slots))
            else:
                verdicts.setdefault('MISMATCH', []).append((k, nm, slots))
        elif oracle_knows(nm.split('::')[0], nm.split('::')[1].split('(')[0]):
            verdicts.setdefault('ok-nameonly' if pa is None else 'odd-nameonly',
                                []).append((k, nm, None))
        else:
            verdicts.setdefault('not-in-oracle', []).append((k, nm, None))

    out('ledger rows: %d' % len(st))
    for key in ('ok-match', 'ok-nameonly', 'UNJOINED', 'MISMATCH', 'odd-nameonly',
                'not-in-oracle', 'out-of-scope'):
        out('  %-14s %d' % (key, len(verdicts.get(key, []))))

    for k, nm, slots in sorted(verdicts.get('MISMATCH', [])):
        row = st[k]
        out('  MISMATCH %s  row says ps2_addr=%s  oracle has %s'
            % (k, row.get('ps2_addr'), ', '.join('0x%08x' % s for s in slots)))
        out('           %s' % nm[:92])

    out('')
    out('CONTROLS')
    def verdict_of(key):
        for vk, items in verdicts.items():
            for k, _n, _s in items:
                if k == key:
                    return vk
        return '(absent)'
    c1 = verdict_of('0x004787e0')
    out('  t1078 corrected row 0x004787e0 : %-12s %s'
        % (c1, 'PASS' if c1 == 'ok-match' else '*** FAIL ***'))
    for key in ('0x00410040', '0x0045f900'):
        vv = verdict_of(key)
        out('  t1080 row %s          : %-12s %s'
            % (key, vv, 'PASS' if vv == 'ok-nameonly' else '*** FAIL ***'))
    out('  fabricated name resolves       : %s  %s'
        % ('zzNoSuchClass::zzNoSuchMethod()' in addressed,
           'PASS' if 'zzNoSuchClass::zzNoSuchMethod()' not in addressed else '*** FAIL ***'))

    if args.want:
        out('')
        for k, nm, slots in sorted(verdicts.get(args.want, []))[:60]:
            out('  %s  %-64s %s' % (k, nm[:64],
                                    ', '.join('0x%08x' % s for s in slots) if slots else ''))
    return 0


if __name__ == '__main__':
    sys.exit(main())
