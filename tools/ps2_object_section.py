# -*- coding: utf-8 -*-
"""LR2.MAP's SECTION COLUMN SAYS WHICH OF A COMPILAND'S OBJECTS IS DYNAMICALLY INITIALISED. (t1110)

THE CLAIM
---------
An object the compiler can initialise at compile time goes in `.data`/`.sdata`; one that
needs code to fill it in goes in `.bss`/`.sbss` (no initialiser image at all) or, for a
`const` object with a constructor, in `.rodata`.  So the section column partitions a
compiland's objects into STATICALLY and DYNAMICALLY initialised ones -- and the PC's
dynamic-initializer table has one body per DYNAMIC object.

THE MEASUREMENT THAT SUPPORTS IT  (`--measure`, and the first half of `--control`)
---------------------------------------------------------------------------------
Of the ROWED PC dynamic initializers that carry an oracle object name joinable to an
LR2.MAP layout line, at t1110 there are 161 (of 199 such rows), and they land:

    .rodata 115    .bss 43    .sbss 3    .data 0    .sdata 0

while `.data` + `.sdata` hold **53.5%** of all 4607 LR2.MAP data objects.  Under the null
about 86 of the 161 would have been static; the observed count is zero.

  INSTRUMENT CONTROL: the compilands those rows belong to DO own `.data`/`.sdata`
  objects, so a hit was possible and the zero is not an artefact of looking in compilands
  that have none.

AND THE SHARED HEADER CONFIRMS IT AT N = 67 x 3, WITH NO EXCEPTION
------------------------------------------------------------------
Exactly three object names occur in 67 compilands each, and each is in ONE section in all
67:  `NoName` (.rodata), `MF_IntoRunTime` (.sdata), `MF_IntoRunBlend` (.sbss).  The two the
column calls DYNAMIC are exactly the two with a PC dynamic-initializer body; the one it
calls STATIC is exactly the one that is a plain pooled PC `.rdata` dword.  201 objects.

  USE IT AS A VALUE LEVER TOO: all 67 PS2 `MF_IntoRunTime` words read 0.5f, so it is a fixed
  header constant and `MF_IntoRunBlend` is 1.0f/0.5f = 2.0f everywhere.  Sweeping the 952 CRT
  table bodies for `fld K / fdiv M / fstp D / ret` finds 69 computing 1.0f/0.5f (69 distinct
  sources, 69 distinct destinations) against 3 computing 1.0f/1.0f -- which is how t1110's
  own first bank of a 1.0f/1.0f body as `MF_IntoRunBlend` was caught and withdrawn.

WHAT IT DOES NOT PROVE
----------------------
* It is a claim about WHICH objects need an initializer, never about which BODY is which.
  `.rodata` is the majority class and a compiland can have many `.rodata` objects.
* It cannot separate two objects that share a section.  Use it to SHRINK the candidate set,
  then decide inside it with the usual levers.
* The join is by NAME + compiland; 38 of 199 rowed initializer rows do not carry a
  joinable oracle name and are simply not measured.

  python tools/ps2_object_section.py --measure
  python tools/ps2_object_section.py --compiland "MagnaTrack.cpp"
  python tools/ps2_object_section.py --object MF_IntoRunBlend
  python tools/ps2_object_section.py --control
"""
import argparse
import collections
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
MAP = os.path.join(REPO, 'docs', 'reference', 'LR2.MAP')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')

STATIC_SECTIONS = ('.data', '.sdata')
DYNAMIC_SECTIONS = ('.bss', '.sbss', '.rodata')
CODE_SECTIONS = ('.text', '.init', '.ctor', '.dtor')

LAY = re.compile(r'^\s*([0-9A-F]{8})\s+([0-9A-F]{8})\s+(\.\S+)\s+(.*?)\s*\(([^()]*?)\s*\)\s*$')
NAME = re.compile(r'^([A-Za-z_][A-Za-z0-9_]*)\s*(?:=|\[)')
OWN_PAREN = re.compile(r'\(([^()]*\.cpp)\)\s*$')
OWN_BARE = re.compile(r'^([^()]*\.cpp)\s*$')


def owner_compiland(owner):
    """`owner` is written either "cClass (Some File.cpp)" or bare "Some File.cpp"."""
    m = OWN_PAREN.search(owner) or OWN_BARE.match(owner)
    return m.group(1).strip() if m else None


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def load_layout():
    """(name, compiland) -> [(section, addr, size)], plus a compiland -> entries index."""
    objs = collections.defaultdict(list)
    by_comp = collections.defaultdict(list)
    for line in open(MAP, encoding='latin-1'):
        m = LAY.match(line.rstrip('\n'))
        if not m:
            continue
        addr, size, sect, name, comp = m.groups()
        name, comp = name.strip(), comp.strip()
        rec = (sect, int(addr, 16), int(size, 16))
        objs[(name, comp)].append(rec)
        if sect not in CODE_SECTIONS:
            by_comp[comp].append((name,) + rec)
    return objs, by_comp


def joined_rows(objs, ledger):
    """Rowed PC dynamic initializers joined to an LR2.MAP object.  Yields (key, name, comp, sects)."""
    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    total = sum(1 for v in st.values()
                if 'load-time initializer' in (v.get('ps2_name') or ''))
    for k, v in sorted(st.items()):
        nm = v.get('ps2_name') or ''
        if 'load-time initializer' not in nm:
            continue
        m = NAME.match(nm)
        comp = owner_compiland(v.get('owner') or '')
        if not m or not comp:
            continue
        hit = objs.get((m.group(1), comp))
        if not hit:
            cands = [kk for kk in objs if kk[0] == m.group(1)]
            if len(cands) == 1:
                hit = objs[cands[0]]
        if not hit:
            continue
        yield k, m.group(1), comp, [s for s, _a, _n in hit], total


def measure(objs, by_comp, ledger):
    hist = collections.Counter()
    comps = set()
    n = 0
    total = 0
    for k, name, comp, sects, total in joined_rows(objs, ledger):
        n += 1
        comps.add(comp)
        for s in sects:
            hist[s] += 1
    base = collections.Counter()
    for comp, entries in by_comp.items():
        for name, sect, a, sz in entries:
            base[sect] += 1
    tot = sum(base.values())
    stat = sum(base[s] for s in STATIC_SECTIONS)

    out('rowed PC dynamic initializers carrying "load-time initializer" : %d' % total)
    out('  joined to an LR2.MAP layout line                             : %d' % n)
    for s, c in hist.most_common():
        out('      %-9s %4d' % (s, c))
    out('  of those, in a STATICALLY-initialised section (.data/.sdata) : %d'
        % sum(hist[s] for s in STATIC_SECTIONS))
    out('BASE RATE over all %d LR2.MAP data objects: .data+.sdata = %d (%.1f%%)'
        % (tot, stat, 100.0 * stat / tot))
    out('  expected under the null if section were irrelevant           : %.0f of %d'
        % (n * stat / float(tot), n))
    # instrument control -- could a .data/.sdata hit have happened at all?
    possible = 0
    for comp in comps:
        possible += sum(1 for nm, sect, a, sz in by_comp.get(comp, []) if sect in STATIC_SECTIONS)
    out('INSTRUMENT CONTROL: the %d compilands behind those rows own %d .data/.sdata objects'
        % (len(comps), possible))
    return n, hist, possible


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--measure', action='store_true')
    ap.add_argument('--compiland')
    ap.add_argument('--object')
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--ledger', default=LEDGER)
    args = ap.parse_args()

    objs, by_comp = load_layout()

    if args.compiland:
        rows = sorted(by_comp.get(args.compiland, []), key=lambda r: r[2])
        if not rows:
            out('no LR2.MAP data objects for compiland %r' % args.compiland)
            return 1
        out('%s -- %d data objects' % (args.compiland, len(rows)))
        for name, sect, a, sz in rows:
            kind = ('DYNAMIC  (needs an initializer)' if sect in DYNAMIC_SECTIONS
                    else 'static   (no initializer)' if sect in STATIC_SECTIONS else '')
            out('  0x%08x %6s  %-9s %-34s %s' % (a, '0x%x' % sz, sect, name, kind))
        return 0

    if args.object:
        found = [(k, v) for k, v in objs.items() if k[0] == args.object]
        if not found:
            out('no LR2.MAP object called %r' % args.object)
            return 1
        for (name, comp), recs in found:
            for sect, a, sz in recs:
                kind = ('DYNAMIC' if sect in DYNAMIC_SECTIONS
                        else 'static' if sect in STATIC_SECTIONS else '?')
                out('%-30s %-26s %-9s 0x%08x 0x%-6x %s' % (name, comp, sect, a, sz, kind))
        return 0

    if args.control:
        n, hist, possible = measure(objs, by_comp, args.ledger)
        out('')
        out('CONTROLS (t1110)')
        p1 = n >= 100 and sum(hist[s] for s in STATIC_SECTIONS) == 0
        out('  positive: >=100 joined rows and NONE in .data/.sdata          %s'
            % ('PASS' if p1 else 'FAIL'))
        p2 = possible > 0
        out('  instrument: those compilands DO own .data/.sdata objects      %s'
            % ('PASS' if p2 else 'FAIL'))
        # negative: MagnaTrack.cpp's pair must split the way the rule says
        mt = dict(((nm, sect) for nm, sect, a, sz in by_comp.get('MagnaTrack.cpp', [])))
        p3 = mt.get('MF_IntoRunTime') in STATIC_SECTIONS and mt.get('MF_IntoRunBlend') in DYNAMIC_SECTIONS
        out('  negative: MF_IntoRunTime=%s (static) vs MF_IntoRunBlend=%s (dynamic)  %s'
            % (mt.get('MF_IntoRunTime'), mt.get('MF_IntoRunBlend'), 'PASS' if p3 else 'FAIL'))
        # the shared-header trio must be single-sectioned across all 67 compilands
        trio = {'NoName': '.rodata', 'MF_IntoRunTime': '.sdata', 'MF_IntoRunBlend': '.sbss'}
        p4 = True
        for nm, want in sorted(trio.items()):
            got = collections.Counter(s for (n, c), recs in objs.items() if n == nm
                                      for s, _a, _z in recs)
            ok = len(got) == 1 and got.get(want) == 67
            p4 = p4 and ok
            out('  trio: %-16s %-28s %s' % (nm, dict(got), 'PASS' if ok else 'FAIL'))
        out('  (on the PC the initializer at 0x0044caa0 READS a 0.5f and STORES 0x0056ecbc --')
        out('   the read side is the .sdata object MF_IntoRunTime, the stored side the .sbss one.')
        out('   t1110 first banked the WRONG body here, 0x0044cb60, which computes 1.0f/1.0f:')
        out('   only 3 such bodies exist image-wide, so it cannot be a 67-compiland object.)')
        return 0 if (p1 and p2 and p3 and p4) else 1

    measure(objs, by_comp, args.ledger)
    return 0


if __name__ == '__main__':
    sys.exit(main())
