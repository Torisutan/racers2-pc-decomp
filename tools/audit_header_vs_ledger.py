"""audit_header_vs_ledger.py -- find header declarations whose NAME contradicts the row's ps2_name.

THE BLIND SPOT THIS CLOSES (flagged t223, written t228):

`tools/audit_header_names.py` only examines addresses that have NO status.json row -- that is its whole
premise. So it is structurally unable to see the opposite defect: an address that IS rowed, with a
correct oracle `ps2_name`, while the header declares it under a DIFFERENT name.

Found by hand at t223: `include/PartitionerStatic.h` declared 0x00508500 as `GetCell` while its row had
carried `scPartitionerStatic::GetVoxel` -- the oracle name -- for as long as the row existed. The header
had been contradicting the ledger in plain sight, and no gate or sweep could see it:

  * the byte gate cannot -- call reloc operands are masked, so a caller compiles identically either way;
  * the ps2_name join cannot -- it compares rows to the ORACLE, never to the headers;
  * audit_header_names cannot -- the address is rowed, so it is out of scope by construction.

THE CHECK: for every `0x00XXXXXX` that appears on a declaration line in include/*.h AND has a row,
compare the declared identifier against the row's ps2_name. Report any disagreement.

A disagreement is not automatically a defect -- a header may legitimately use a shorter spelling, and
ctors/dtors never match textually. Those are filtered. What is left is worth reading.

Usage:  python tools/audit_header_vs_ledger.py [--all]
Exit code is always 0 -- this is a REPORT, not a gate.
"""
import os
import re
import sys
import json

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
INC = os.path.join(ROOT, 'include')

# t234: the tree writes a code address THREE ways and this regex used to accept only the first:
#     0x0044a160   (8 hex digits)      0x44a160   (6 digits, no leading 00)      FUN_0044a160
# `LegoRacer.h` alone uses the 6-digit form 28 times against 11 of the 8-digit form, so the old
# `0x00[0-9a-f]{6}` was blind to the MAJORITY spelling in some headers. That was harmless while the
# only binding path required the address on the declaration line -- the decl was simply skipped.
# It became actively harmful when t233 added the comment-above path: a decl whose own address was
# unreadable fell through and inherited an unrelated address from the prose above it (a neighbouring
# landmark, a CALL SITE, even one the comment explicitly disclaimed), manufacturing three false
# "contradictions". Widening the address reader is what actually fixes those.
ADDR = re.compile(r'(?:0x0*|FUN_0*)([0-9a-fA-F]{5,8})\b')
TEXT_LO, TEXT_HI = 0x00400000, 0x00600000     # this binary's code span; rejects sizes/offsets


def addrs_in(text):
    """Every plausible CODE address in `text`, in order, as ints."""
    out = []
    for m in ADDR.finditer(text):
        try:
            a = int(m.group(1), 16)
        except ValueError:
            continue
        if TEXT_LO <= a < TEXT_HI:
            out.append(a)
    return out
DECL = re.compile(r'(~?\w+)\s*\(')
KEYWORD = {'if', 'for', 'while', 'switch', 'return', 'sizeof', 'catch'}
PLACEHOLDER = re.compile(r'^(Fn|Helper|sub_|FUN_|Unk|Unknown|vslot|objSlot|slot|vt_)', re.I)


# Established project spellings that intentionally differ from the oracle's, plus rows whose
# ps2_name is prose rather than a name. These are conventions, not defects.
CONV_NAMES = {'RealDtor', 'ScalarDeletingDtor', 'SubDtor', 'new', 'delete'}
CONV_ROW = re.compile(r'ICF|inferred|name is OURS|FOLD|fold|scalar deleting|operator new|operator delete|'
                      r'teardown|~|'
                      # t233: rows for COMPILER-EMITTED helpers record PROSE, not a symbol
                      # ("MSVC6 vector constructor iterator [toolchain-emitted; no game-source
                      # original]"). The oracle having no name is the CORRECT answer there
                      # [[compiler-emitted-helpers]], so a name-vs-prose diff is not a defect.
                      # Narrow on purpose -- this must not swallow ordinary name disagreements.
                      r'toolchain-emitted|no game-source original', re.I)


def benign(name, ps2):
    if name in CONV_NAMES:
        return True
    if ps2.lstrip().startswith('('):        # row records prose, not a symbol
        return True
    return bool(CONV_ROW.search(ps2))


def main():
    show_all = '--all' in sys.argv
    raw = open(os.path.join(ROOT, 'docs', 'evidence', '_audit', 'status.json'), 'rb').read().decode('latin-1')
    F = json.loads(raw)['functions']

    # rows keyed by int address (keys may carry a '#suffix' for ICF folds)
    byaddr = {}
    for a, r in F.items():
        try:
            byaddr[int(a.split('#')[0], 16)] = r
        except ValueError:
            pass

    agree = disagree = unrowed = skipped = conv = 0
    above = 0          # decls whose address came from the comment block above (t232 blind spot)
    rows = []
    for fn in sorted(os.listdir(INC)):
        if not fn.lower().endswith('.h'):
            continue
        lines = open(os.path.join(INC, fn), 'rb').read().decode('latin-1').splitlines()
        cls = None
        block = []     # contiguous comment lines immediately above the current line
        for ln, line in enumerate(lines, 1):
            m = re.match(r'\s*(?:struct|class)\s+(\w+)\s*(?::|\{|;|$)', line)
            if m:
                cls = m.group(1)
            s = line.strip()
            if s.startswith('//'):
                block.append(s)
                continue
            if ';' not in s:
                block = []
                continue

            def judge(a, tag_suffix=''):
                """Compare the row at address `a` against the identifier declared on this line."""
                nonlocal agree, disagree, conv, skipped, unrowed
                r = byaddr.get(a)
                if r is None:
                    unrowed += 1
                    return
                dm = DECL.search(s.split('//')[0])
                if not dm or dm.group(1) in KEYWORD:
                    return
                name = dm.group(1)
                ps2 = r.get('ps2_name') or ''
                if not ps2 or PLACEHOLDER.match(name):
                    skipped += 1
                    return
                # the row spells it Class::Method(args) -- take the method part
                meth = ps2.split('(')[0].split('::')[-1].strip()
                if cls and name.lstrip('~') == cls:
                    skipped += 1          # ctor/dtor: never matches textually
                    return
                if name == meth or ('~' + name) == meth or name == meth.lstrip('~'):
                    agree += 1
                    if show_all:
                        rows.append(('ok' + tag_suffix, a, fn, ln, cls, name, ps2))
                elif benign(name, ps2):
                    # A raw name-vs-name diff is ~160 rows and almost all of it is convention.
                    # An unfiltered report that noisy does not get read, so the known-benign classes
                    # are separated out rather than left to drown the real hits.
                    conv += 1
                    if show_all:
                        rows.append(('conv' + tag_suffix, a, fn, ln, cls, name, ps2))
                else:
                    disagree += 1
                    rows.append(('DIFF' + tag_suffix, a, fn, ln, cls, name, ps2))

            on_line = addrs_in(line)
            if on_line:
                for a in on_line:
                    judge(a)
            else:
                # THE t232 BLIND SPOT: the address sits in the comment block ABOVE the declaration,
                # not on it -- e.g. LegoCar.h's `void BuildBrickArray(...)` under `// 0x00445240 ...`.
                # Nothing bound the address to the name, so a real defect was invisible; fixing it
                # moved the DIFF count 50 -> 50, which is how the gap was proved.
                #
                # Bind the FIRST address in the block: by project convention the comment opens with
                # the function's own address and any later ones are callers/callees/neighbours.
                # Direction matters -- a comment binds DOWNWARD to the decl it introduces. Binding
                # upward is what produced t231's false positive (an address after a `;` glued to the
                # PREVIOUS decl), so the two paths must never be symmetric.
                hit = None
                for c in block:
                    got = addrs_in(c)
                    if got:
                        hit = got[0]
                        break
                # t234 guard: a comment that DISCLAIMS its own address must not bind. The
                # cBonusPickup block says "0x00496120/0x00496130 ... are ICF folds of generic
                # accessors -- NOT ATTRIBUTED HERE" and the binder attributed it anyway.
                if any(re.search(r'not attributed|not attributed here|see the \.cpp|see \.cpp note',
                                 c, re.I) for c in block):
                    hit = None
                if hit is not None:
                    above += 1
                    judge(hit, '^')
            block = []

    print('header decls with an address AND a status.json row:')
    print('  name AGREES with the row ps2_name : %d' % agree)
    print('  name DISAGREES (real, actionable) : %d' % disagree)
    print('  differs by CONVENTION only        : %d' % conv)
    print('  skipped (ctor/dtor/placeholder)   : %d' % skipped)
    print('  address had no row (out of scope) : %d' % unrowed)
    print('  (of the above, %d decls took their address from the comment block ABOVE -- '
          'tagged ^; INVISIBLE before t233)' % above)
    # ---- CLASSIFY THE DISAGREEMENTS (t1077).
    # The memory recorded this audit CLOSED at t240 -- "48 DIFF, ALL benign, do not reopen on the raw
    # count". The count is now 62 (1893 agree, up from 1736), so that verdict no longer covers every
    # case and a bare number cannot say which. The classes below were each judged at t1077:
    #   CROSS-CLASS   the header declares the address under a DIFFERENT class -- a TU-LOCAL VIEW of
    #                 another class's function. Established benign at t240.
    #   @88@ THUNK    an MI adjustor thunk; the header names the target method, the row names the
    #                 thunk. Benign by construction.
    #   SAME-CLASS    same class, different method name. THESE ARE REAL.
    #                 ⛔ t1077 CLAIMED "the HEADER is the stale side in every case", checked by
    #                 confirming each ROW name is oracle-attested. t1078 REFUTED THAT on the very
    #                 first one it opened: 0x004787e0's row said cQuadRing::cQuadRing() while the
    #                 body is cQuadRing::Render() -- the ROW was stale and the header's [INFERRED]
    #                 marker was the honest side. Oracle-attested is not the same as attested AT THIS
    #                 ADDRESS; t1077 joined name -> class but never name -> class -> ADDRESS.
    #                 So: each of these is a REAL disagreement and WHICH SIDE IS WRONG MUST BE READ
    #                 PER CASE, from the body. Seven are bare address-embedded
    #                 placeholders (SetString0045f900, Init4712c0, Init4730e0, Combine507a80, ...).
    #                 The one near-miss is ShutDown at 0x00478d00: cEffectScreenFades really does
    #                 have a Shutdown -- spelled with a lowercase d, and living at another address.
    #                 They are not auto-fixed: `Construct` appears in 13 source files and `Draw` in 4
    #                 as other classes' methods, so a text rename would corrupt unrelated code. Each
    #                 needs per-class scoping, and three of the eight carry goldens and so owe a gate.
    #   FREE-FN       neither side carries a class; mostly spelling (FatalError vs Fatal).
    def _cls(cls, name, ps2):
        if '@88@' in ps2:
            return '@88@ thunk'
        if cls and '::' in ps2 and not ps2.startswith(cls + '::'):
            return 'cross-class'
        if cls and ps2.startswith(cls + '::'):
            return 'SAME-CLASS (actionable)'
        return 'free-fn / other'

    buckets = {}
    detail = {}
    for tag, a, fn, ln, cls, name, ps2 in rows:
        if tag.startswith('DIFF'):
            k = _cls(cls, name, ps2)
            buckets.setdefault(k, []).append(a)
            detail.setdefault(k, []).append((a, fn, ln, cls, name, ps2))
    print('  DISAGREEMENTS BY CLASS (t1077 -- supersedes the stale "48, all benign"):')
    for k in sorted(buckets, key=lambda x: -len(buckets[x])):
        print('     %-24s %d' % (k, len(buckets[k])))
    act = len(buckets.get('SAME-CLASS (actionable)', []))
    print('     -> genuinely actionable: %d -- READ THE BODY PER CASE; t1078 found one where the'
          ' ROW was the stale side, not the header' % act)
    # ⚠ LISTED FROM STRUCTURED DATA, NOT RE-PARSED FROM THE TABLE ABOVE. At t1077 I first classified
    # these by regexing the printed rows and got 8; seven lines did not match the column widths and
    # were silently dropped. The real count is 12, and the four the regex lost were exactly the ones
    # whose names are long enough to run into the next column.
    for a, fn, ln, cls, name, ps2 in sorted(detail.get('SAME-CLASS (actionable)', [])):
        print('        0x%08x  %-26s header=%-26s row=%s' % (a, fn + ':' + str(ln), name, ps2))

    print()
    if not disagree:
        print('No header/ledger name disagreements.')
    for tag, a, fn, ln, cls, name, ps2 in rows:
        # startswith, NOT ==: the t233 comment-above path tags its hits 'DIFF^', and an exact
        # comparison counted those 6 while silently refusing to print them.
        if tag.startswith('DIFF') or show_all:
            print('  %-4s 0x%08x  %-28s %-22s header=%-26s row=%s'
                  % (tag, a, fn + ':' + str(ln), cls or '?', name, ps2))
    return 0


if __name__ == '__main__':
    sys.exit(main())
