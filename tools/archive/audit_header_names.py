"""audit_header_names.py -- catch INVENTED function names declared in include/*.h.

THE BLIND SPOT THIS CLOSES (found at tick 215, confirmed again at tick 216):

An address that is DECLARED IN A HEADER but has NO status.json ROW is invisible to both of the
project's naming cross-checks at once:

  * the byte gate cannot see it -- a caller's golden masks call reloc operands, so a fabricated
    callee name is byte-identical to the right one;
  * the ps2_name oracle join cannot see it either -- that audit joins on ROWS, and there is no row.

So a name invented once in a header survives indefinitely and is then read by later ticks as if it
were oracle-attested. Two confirmed instances:

  t215  MenuItems.h      0x0041abf0  `cSlider::FindClosestNotch(float, void *out)`
                         -> oracle `cSlider::FindNearestNotchValue(float,float&)` @0x002a91d0
  t216  WeaponsManager.h 0x004905a0  `cWeaponsManager::GiveRacerRandomWeapon(cLegoRacer*)`
                         -> oracle `cWeaponsManager::WeaponBlackBoxAllocator(cLegoRacer*)` @0x002e1e40

THE CHECK IS ONE QUERY: does the declared identifier occur in LR2.MAP at all? A name that does not
is either an honest placeholder (Fn*/Helper*/vslot*/objSlot*, which claim nothing) or an unverified
naming claim that must be re-derived from the oracle before any body is written against it.

Usage:  python tools/audit_header_names.py [--all]
        --all also lists the oracle-attested declarations (normally only the suspects are printed).
Exit code is 0 always -- this is a REPORT, not a gate: some absent names are legitimately PC-only
and are expected to be caveated in the header rather than removed.
"""
import os
import re
import sys
import json
import struct

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
INC = os.path.join(ROOT, 'include')

# names that claim nothing about the oracle -- an honest placeholder is not a defect
PLACEHOLDER = re.compile(r'^(Fn|Helper|sub_|FUN_|Unk|Unknown|vslot|objSlot|slot|vt_)', re.I)
ADDR = re.compile(r'0x00([0-9a-fA-F]{6})\b')
DECL = re.compile(r'(~?\w+)\s*\(')
KEYWORD = {'if', 'for', 'while', 'switch', 'return', 'sizeof', 'catch'}
# the header admits, in the lines just above, that the name is not oracle-derived
CAVEAT = re.compile(r'inferred|PC-ONLY|PC ONLY|UNATTESTED|invented|no oracle|not named|guess|placeholder',
                    re.I)


def load_text():
    d = open(os.path.join(ROOT, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe'), 'rb').read()
    pe = struct.unpack_from('<I', d, 0x3c)[0]
    ns = struct.unpack_from('<H', d, pe + 6)[0]
    osz = struct.unpack_from('<H', d, pe + 20)[0]
    base = struct.unpack_from('<I', d, pe + 24 + 28)[0]
    p = pe + 24 + osz
    for _ in range(ns):
        nm = d[p:p + 8].rstrip(b'\0').decode()
        vsz, va, rsz, ptr = struct.unpack_from('<IIII', d, p + 8)
        if nm == '.text':
            return d[ptr:ptr + rsz], va + base
        p += 40
    raise SystemExit('no .text section')


def main():
    show_all = '--all' in sys.argv
    MAP = open(os.path.join(ROOT, 'docs', 'reference', 'LR2.MAP'), 'rb').read().decode('latin-1')
    raw = open(os.path.join(ROOT, 'docs', 'evidence', '_audit', 'status.json'), 'rb').read().decode('latin-1')
    F = json.loads(raw)['functions']
    keys = set()
    for a in F:
        try:
            keys.add(int(a.split('#')[0], 16))
        except ValueError:
            pass
    TB, TV = load_text()

    rows = []
    for fn in sorted(os.listdir(INC)):
        if not fn.lower().endswith('.h'):
            continue
        lines = open(os.path.join(INC, fn), 'rb').read().decode('latin-1').splitlines()
        cls = None
        for ln, line in enumerate(lines, 1):
            # Only a real definition/forward-decl opens a class. Anchoring on the keyword alone
            # matched RETURN TYPES too (`struct Vector GetPmin() const;` set cls to Vector and then
            # blamed Vector for a free function two lines later).
            m = re.match(r'\s*(?:struct|class)\s+(\w+)\s*(?::|\{|;|$)', line)
            if m:
                cls = m.group(1)
            s = line.strip()
            if s.startswith('//') or ';' not in s:
                continue
            for am in ADDR.finditer(line):
                a = int(am.group(1), 16)
                if not (0x401000 <= a < 0x530000) or a in keys:
                    continue
                if not (TV + 4 <= a < TV + len(TB) - 8):
                    continue
                # a REAL function start: preceded by padding or by a terminator
                if not (TB[a - TV - 1] in (0x90, 0xc3, 0xcc) or TB[a - TV - 3] == 0xc2):
                    continue
                dm = DECL.search(s.split('//')[0])
                if not dm or dm.group(1) in KEYWORD:
                    continue
                ctx = '\n'.join(lines[max(0, ln - 9):ln])
                rows.append((fn, ln, cls, dm.group(1), a, bool(CAVEAT.search(ctx))))

    # CLASS-SCOPED attestation. A bare `name in MAP` is a substring test over a 20k-line file and
    # matches a DIFFERENT class's method: at t223 the invented `scPartitionerStatic::Insert` passed
    # because scList32::InsertItem exists elsewhere. When we know the enclosing class, require the
    # mangled form `Name__<len><Class>` (optionally with the const marker before F).
    def attested_in_class(name, cls):
        return re.search(r'\b' + re.escape(name) + r'__\d+' + re.escape(cls) + r'C?F', MAP) is not None

    attested, placeholder, suspect, unscoped = [], [], [], []
    for r in rows:
        fn, ln, cls, name, a, caveated = r
        if PLACEHOLDER.match(name):
            placeholder.append(r)
        elif cls and name.lstrip('~') == cls:
            attested.append(r)          # ctor/dtor: oracle spells these __ct/__dt
        elif cls:
            (attested if attested_in_class(name, cls) else suspect).append(r)
        elif name in MAP:
            # free function: no class to scope by, so the weak test is all there is. Reported
            # separately so its weakness is visible rather than hidden inside the attested count.
            unscoped.append(r)
        else:
            suspect.append(r)

    print('header-declared + UNROWED + real function start : %d' % len(rows))
    print('  CLASS-SCOPED attested (Name__<len><Class>)    : %d' % len(attested))
    print('  free fn, unscoped substring match only (weak) : %d' % len(unscoped))
    print('  honest placeholder (claims nothing)           : %d' % len(placeholder))
    print('  NOT ATTESTED FOR ITS CLASS                    : %d' % len(suspect))
    print()
    if not suspect:
        print('No unverified naming claims. (Re-run after adding any header declaration.)')
    for fn, ln, cls, name, a, caveated in sorted(suspect, key=lambda r: (r[0], r[1])):
        nmeth = len(set(re.findall(r'(\w+)__\d+' + re.escape(cls or '@'), MAP))) if cls else 0
        print('  0x%08x  %-28s %-24s %-32s %s  (oracle has %d %s methods)'
              % (a, fn + ':' + str(ln), cls or '?', name,
                 'caveated' if caveated else '*** BARE CLAIM ***', nmeth, cls or '?'))
    if show_all:
        print()
        print('--- oracle-attested declarations ---')
        for fn, ln, cls, name, a, _ in sorted(attested, key=lambda r: (r[0], r[1])):
            print('  0x%08x  %-28s %s::%s' % (a, fn + ':' + str(ln), cls or '?', name))
    return 0


if __name__ == '__main__':
    sys.exit(main())
