"""Transitive .cpp closure of a header: every TU that must be re-gated after editing it.

Usage:  python tools/header_closure2.py [--strict-case] <Header.h> [<Header.h> ...]

Replaces the scratchpad `closure39x.py`, whose seed was HARDCODED to 'CharacterBuilder.h' and which
took no argv at all -- so every invocation with a header argument silently returned CharacterBuilder's
answer (found 2026-08-26, tick 40l, when it claimed Overlay.h reaches 2 dirs; it reaches 57).

CASE HANDLING. include/ is matched with WINDOWS FILESYSTEM SEMANTICS -- case-insensitive, resolved to
the ON-DISK name -- because that is what cl.exe does, so that is what a re-gate closure must do.
Until 2026-10-17 (hk-fix-header-closure2-case-sensitivity, hc2) this tool keyed its reverse index by
the SPELLING and looked up the seed exact-case, so `#include "Hud.h"` against the on-disk
`include/HUD.h` was dropped at BOTH levels -- identical to the defect hc1 fixed the same day in
header_closure.py. include/HUD.h is spelled "Hud.h" at all 11 of its include sites and at ZERO sites
with its on-disk case, so this tool could never see a single HUD edge: `HUD.h` reported a 0-TU
closure and any header whose only path to HUD.h runs through that spelling (BattleManager.h,
BonusGames.h) was under-counted too. An under-count here is dangerous because a tainted TU then
never gets re-gated. Every case-folded #include accepted is now REPORTED, so the fold is visible.
--strict-case restores the old case-SENSITIVE matching; it exists only as a negative control (it
still validates the SEED against the real directory, so a bad-case seed exits 2 in both modes).

AGREEMENT WITH tools/header_closure.py: for a SINGLE seed the two tools compute the same closure SET
(header_closure.py grows a tainted-header set then collects TUs that include one; this tool walks the
same include graph in reverse). They differ in one deliberate way -- this tool reports EACH seed
separately, header_closure.py reports the UNION of all its seeds -- so cross-check one header per
run, or union this tool's per-seed lists yourself. Both tools print the TU list so sets, not just
counts, can be compared.

Exit codes: 0 ok, 2 no args given / a seed that is not an on-disk header / include/ holds two names
differing only by case. A bad seed used to print "NOTHING INCLUDES IT" and exit 0, which is worse
than refusing.
"""
import os, re, sys, collections

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
INC_DIR = os.path.join(ROOT, 'include')
INCLUDE_PAT = re.compile(r'^[ \t]*#[ \t]*include[ \t]+"([^"]+)"', re.M)


def read(path):
    try:
        return open(path, 'rb').read().decode('latin-1')
    except Exception:
        return ''


def spellings(path):
    """The basenames this file #includes, in file order, exactly as written."""
    return [os.path.basename(h) for h in INCLUDE_PAT.findall(read(path))]


def disk_headers():
    return {f for f in os.listdir(INC_DIR) if f.endswith('.h')}


def fold_map(hdrs):
    """lower spelling -> the on-disk name. Returns (fold, ambiguous). Two on-disk names differing
    only by case would make every fold of that name ambiguous; on a case-insensitive volume that
    cannot happen, but the tool checks instead of assuming."""
    seen = {}
    for h in sorted(hdrs):
        seen.setdefault(h.lower(), []).append(h)
    amb = dict((k, v) for k, v in seen.items() if len(v) > 1)
    return dict((k, v[0]) for k, v in seen.items()), amb


def build_index(resolve, folded):
    """canonical on-disk header -> the repo-relative files that #include it (both src/ and include/)."""
    inc = collections.defaultdict(set)
    for base in ('src', 'include'):
        for root, _, files in os.walk(os.path.join(ROOT, base)):
            for f in files:
                if not f.endswith(('.cpp', '.h')):
                    continue
                full = os.path.join(root, f)
                rel = os.path.relpath(full, ROOT).replace(os.sep, '/')
                for sp in spellings(full):
                    canon = resolve(sp)
                    if canon is None:
                        continue          # not a header in include/ (angle includes never reach here)
                    if sp != canon:
                        folded.setdefault((canon, sp), set()).add(rel)
                    inc[canon].add(rel)
    return inc


def closure(inc, hdr):
    seen, done, frontier = set(), set(), [hdr]
    while frontier:
        h = frontier.pop()
        if h in done:
            continue
        done.add(h)
        for p in inc.get(h, ()):
            seen.add(p)
            if p.startswith('include/'):
                frontier.append(os.path.basename(p))
    cpps = sorted(p for p in seen if p.endswith('.cpp'))
    return cpps, sorted({os.path.dirname(p) for p in cpps})


def main(argv):
    strict = '--strict-case' in argv
    seeds_arg = [a for a in argv if not a.startswith('-')]
    if not seeds_arg:
        print(__doc__)
        return 2

    hdrs = disk_headers()
    fold, amb = fold_map(hdrs)
    if amb:
        print('ERROR: include/ holds names differing only by case: %s'
              % '; '.join('%s -> %s' % (k, '/'.join(v)) for k, v in sorted(amb.items())))
        print('A case-insensitive match would be ambiguous. Refusing rather than guessing.')
        return 2

    folded = {}

    def resolve(spelling):
        """The on-disk header this spelling names, or None if it is not one. Exact case wins first,
        so an exact spelling is never counted as a fold."""
        if spelling in hdrs:
            return spelling
        if strict:
            return None
        return fold.get(spelling.lower())

    # Resolve the seeds against the real directory names before anything else.
    seeds = []
    for s in seeds_arg:
        b = os.path.basename(s)
        canon = resolve(b)
        if canon is None:
            print('ERROR: %s is not a header in include/ (case-insensitive match failed too)' % b)
            print('include/ has %d headers. A wrong seed silently gives a 0-TU closure -- refusing.'
                  % len(hdrs))
            return 2
        if canon != b:
            folded.setdefault((canon, b), set()).add('seed')
        if canon not in seeds:
            seeds.append(canon)

    inc = build_index(resolve, folded)

    all_cpps = []
    for hdr in seeds:
        cpps, dirs = closure(inc, hdr)
        all_cpps.extend(cpps)
        print('%s -> %d cpp, %d DIRS' % (hdr, len(cpps), len(dirs)))
        for d in dirs:
            print('    ' + d)
        print('  TUSET %s: %s' % (hdr, ' '.join(cpps) if cpps else '(none)'))

    if strict:
        print('CASE MODE: STRICT -- case-SENSITIVE (legacy behaviour; negative control only)')
    else:
        print('CASE MODE: WINDOWS -- case-INSENSITIVE, every spelling resolved to its on-disk name')
    if folded:
        sites = sum(len(v) for v in folded.values())
        print('CASE-FOLDED INCLUDES ACCEPTED: %d spelling(s) over %d site(s)' % (len(folded), sites))
        for (canon, spelling), ss in sorted(folded.items()):
            print('  %s <- "#include \"%s\""  [%d site(s)]: %s'
                  % (canon, spelling, len(ss), ' '.join(sorted(ss))))
    else:
        print('CASE-FOLDED INCLUDES ACCEPTED: 0 (every #include spelling equals its on-disk name)')
    print('DISTINCT TUs across the %d seed(s) as run (per-seed above; header_closure.py unions seeds): %d'
          % (len(seeds), len(set(all_cpps))))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
