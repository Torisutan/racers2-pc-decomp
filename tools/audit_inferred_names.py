#!/usr/bin/env python
"""Every `[inferred]` ledger name asserts a search failed. Run that search properly.

WHY (t1023, and it is the TENTH instance of the same error). A row marked
`[inferred: not in LR2.MAP]` is a CLAIM: "I looked for this in the oracle and it is not there."
At t1022 I made that claim about 0x004f5c40 and it was false - the name
`GetBitmapData__10cTGABitmapFii` is in LR2.MAP, just not in the ADDRESSED .text table. It sits in
the name-only section, which is exactly where a symbol PS2 inlined away leaves its name behind.

⛔ INLINING REMOVES THE ADDRESS, NOT THE NAME. Searching only the addressed table and concluding
"not in LR2.MAP" is searching half the map.

LR2.MAP has three shapes and only the first is demangled:
    ADDRESSED   "  00210B70 00000640 .text   cTGABitmap::LoadFile(const char*,int)\t(TGA Reader.cpp)"
    NAME-ONLY   "\t[.mwcats_]SaveFile__10cTGABitmapFPCc\t(TGA Reader.cpp )"
    DEP-TREE    "  7] LoadHeader__10cTGABitmapFPCc (func,multidef) found in TGA Reader.cpp"
So the ledger's DEMANGLED inferred name has to be re-mangled to be searched. That is what this does,
in EGCS/GNU-v2 form: `<method>__<len><Class><argcodes>`, with `__ct__`/`__dt__`/`__as__` for
constructor / destructor / operator=.

⚠ WHAT A MATCH IS AND IS NOT. A hit means the ORACLE HAS THAT CLASS::METHOD. It does NOT prove this
PC address is that method - the argument codes still have to agree with the measured arity (`ret N`:
`Fv`=>ret, `Fi`/`FPCc`=>ret 4, `Fii`=>ret 8) and the body still has to be read. The tool prints the
mangled suffix beside every hit so arity can be checked at a glance, and it never edits anything.

⛔⛔ t1189 -- THE LIMIT OF THIS TOOL, MEASURED, AND IT IS NOT A BUG IN THE SEARCH.
Three byte-DONE rows (0x004bd5f0, 0x004bd6d0, 0x004bd710) carried the invented names
`cParticleManager::InitialiseRenderCache / FreeRenderCache / ClearRenderCache`. They are
`cRenderCache::Initialise(int,int,int,int) / Shutdown() / Clear()`. This sweep had already covered
them and passed them, and it was RIGHT to: asked "is `cParticleManager::InitialiseRenderCache`
secretly attested?", the answer really is no.

⭐⭐ **A CHECK THAT TAKES YOUR OWN HYPOTHESIS AS ITS INPUT CAN ONLY CONFIRM OR DENY THAT
HYPOTHESIS - IT CANNOT FIND THE RIGHT ANSWER.** The search space it explores is seeded by the wrong
guess, and "not attested" is the COMFORTABLE answer that makes the marker look earned. This tool
validates the MARKER; it can never find the symbol the BODY actually is.

⭐ WHAT DOES WORK IS ADDRESS-DRIVEN, NOT NAME-DRIVEN: take the compiland that owns the row's ROWED
NEIGHBOURS and enumerate ITS unclaimed oracle symbols, then ask which one this body could be. At
0x004bd710 the neighbours were the six cRenderCache-derived cache methods rowed at t1188, so the
compiland was Renderer.cpp and `cRenderCache::Clear()` was sitting unclaimed in its own residue
list. `--candidates ADDR` prints exactly that set. It flags NOTHING and ranks NOTHING - it only
shows the candidate set a name-driven search structurally cannot reach.

Usage:
    python tools/audit_inferred_names.py                 # sweep every [inferred] row
    python tools/audit_inferred_names.py --check "cTGABitmap::GetBitmapData"    # one name (controls)
    python tools/audit_inferred_names.py --candidates 0x004bd710   # address-driven candidate set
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

ADDRESSED = re.compile(r'^\s+([0-9A-F]{8})\s+([0-9A-F]{8})\s+(\.\w+)\s+(.+?)\t\((.*?)\)\s*$', re.M)
NAMEONLY = re.compile(r'^\t(?:\.mwcats_)?([A-Za-z_$][\w$]*)\t\((.*?)\)\s*$', re.M)
DEPTREE = re.compile(r'^\s+\d+\]\s+([A-Za-z_$][\w$]*)\s+\((\w+),(\w+)\)\s+found in (.+?)\s*$', re.M)


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def split_name(n):
    """(class, method) from a ledger ps2_name, or (None, method) for a free function.

    ⛔ THE MARKER IS NOT ALWAYS A SUFFIX. The first version of this assumed
    `Class::Method [inferred]` and left 46 of 84 rows UNPARSED -- more than half the sweep, which
    would have made any verdict meaningless. Three shapes actually occur:
        `(cRenderer::FlushRenderStates [inferred] -- prose)`   leading paren
        `[inferred] cObjectList::PrepareFrameObjects()`        leading marker
        `IntSqrt(int) [inferred free helper; ...]`             free function, no class
    """
    s = n.strip()
    if s.startswith('('):
        s = s[1:]
    while True:
        s = s.lstrip()
        if s.startswith('['):
            j = s.find(']')
            if j < 0:
                break
            s = s[j + 1:]
            continue
        break
    s = s.strip()
    m = re.match(r'^([A-Za-z_]\w*)::(~?[A-Za-z_]\w*|operator\s*\S+)', s)
    if m:
        return m.group(1), m.group(2).strip()
    m = re.match(r'^([A-Za-z_]\w*)\s*\(', s)
    if m:
        return None, m.group(1)
    return None, None


def mangle_prefix(cls, meth):
    """EGCS/GNU-v2 prefix for Class::Method, WITHOUT the argument codes."""
    if cls is None:
        return '%s__F' % meth          # free function: Name__F<args>
    if meth == cls:
        base = '__ct__'
    elif meth == '~' + cls:
        base = '__dt__'
    elif meth == 'operator =':
        base = '__as__'
    elif meth.startswith('operator'):
        return None                      # other operators have their own codes; not handled
    else:
        base = meth + '__'
    return '%s%d%s' % (base, len(cls), cls)


def load():
    raw = open(MAP, 'rb').read().decode('latin-1', 'replace')
    addressed = {}
    for a, s, sec, nm, comp in ADDRESSED.findall(raw):
        addressed.setdefault(nm.strip(), []).append((a, sec, comp.strip()))
    mangled = {}
    for nm, comp in NAMEONLY.findall(raw):
        mangled.setdefault(nm, set()).add(comp.strip())
    for nm, _k1, _k2, comp in DEPTREE.findall(raw):
        mangled.setdefault(nm, set()).add(comp.strip())
    return addressed, mangled


def probe(addressed, mangled, cls, meth):
    """(addressed_hits, mangled_hits) for one Class::Method."""
    full = '%s::%s' % (cls, meth) if cls else meth
    ah = [(k, v) for k, v in addressed.items()
          if k == full or k.startswith(full + '(')]
    pre = mangle_prefix(cls, meth)
    mh = []
    if pre:
        mh = sorted((k, sorted(v)) for k, v in mangled.items() if k.startswith(pre))
    return ah, mh, pre


def candidates(addr, span=6):
    """The ADDRESS-DRIVEN question: which compiland do this row's NEIGHBOURS belong to, and what
    does it still have unclaimed?  (t1189)

    Deliberately flags nothing and ranks nothing -- t1186 measured what happens when a screen
    fires on almost everything. It answers one factual question a name-driven search cannot even
    pose: given where this body SITS, what could it be?
    """
    raw = open(MAP, 'rb').read().decode('latin-1')
    comp_of, size_of = {}, {}
    for a, sz, sec, nm, comp in ADDRESSED.findall(raw):
        if sec == '.text':
            comp_of[nm.strip()] = comp.strip()
            size_of[nm.strip()] = int(sz, 16)
    by_comp = {}
    for nm, comp in comp_of.items():
        by_comp.setdefault(comp, []).append(nm)

    fns = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']
    rows = []
    claimed = set()
    for k, v in fns.items():
        n = (v.get('ps2_name') or '').strip()
        if n:
            claimed.add(n)
            # ⛔ t1193: A LEDGER NAME CARRIES ANNOTATIONS AND THE ORACLE NAME DOES NOT.
            # `cReverbArea::~cReverbArea() [scalar deleting destructor]` claims the oracle symbol
            # `cReverbArea::~cReverbArea()`. Exact-matching invented 16 phantom "unclaimed"
            # destructors and set this tick chasing a disagreement with pick_residue, which
            # normalises and was right. Strip the trailing ` [...]` the way the picker does.
            base = n.split(' [')[0].strip()
            if base:
                claimed.add(base)
        h = k.split('#')[0]
        try:
            rows.append((int(h, 16), n))
        except ValueError:
            pass
    rows.sort()

    import bisect
    i = bisect.bisect_left(rows, (addr, ''))
    near = [r for r in rows[max(0, i - span):i + span] if r[1] and r[0] != addr]
    tally = {}
    for a, n in near:
        c = comp_of.get(n)
        if c:
            tally[c] = tally.get(c, 0) + 1
    # ⛔ t1192: a symbol already DISPOSITIONED is not a candidate. The first version of this mode
    # offered scColl::AddPlaneCollision and AddEdgeCollision at 0x0050dc20 -- both banked INLINED
    # in KNOWN_NON_WORK two ticks earlier. A verdict recorded in the tool is worthless if the next
    # tool does not read it.
    # ⚠ compiland_set runs module-level code that reads sys.argv, so importing it here made this
    # mode print a second, unrelated report. Neutralise argv across the import and restore it.
    dispositioned = set()
    _argv = sys.argv
    try:
        sys.argv = [_argv[0]]
        sys.path.insert(0, HERE)
        import compiland_set as _cs
        dispositioned = set(_cs.KNOWN_NON_WORK)
        claimed |= dispositioned
    except Exception as exc:
        out('  (!) could not load compiland_set: %s -- dispositioned symbols NOT excluded' % exc)
    finally:
        sys.argv = _argv

    out('ADDRESS-DRIVEN CANDIDATES for 0x%08x' % addr)
    if not tally:
        out('  no rowed neighbour resolves to an LR2.MAP compiland -- cannot ask the question here')
        return 1
    out('  neighbour compilands (%d rowed neighbours examined):' % len(near))
    for c, n in sorted(tally.items(), key=lambda kv: -kv[1]):
        out('     %-44s %d' % (c, n))
    top = max(tally, key=lambda c: tally[c])
    unc = sorted(n for n in by_comp.get(top, []) if n not in claimed)
    out('')
    out('  UNCLAIMED oracle symbols in %s: %d' % (top, len(unc)))
    for n in unc[:20]:
        out('     0x%-6x %s' % (size_of.get(n, 0), n[:78]))
    return 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--check', help='probe a single "Class::Method" (used for the controls)')
    ap.add_argument('--candidates', help='ADDRESS-DRIVEN: oracle symbols of the compiland that '
                                         'owns this row\'s rowed neighbours, unclaimed ones first')
    args = ap.parse_args()
    if args.candidates:
        return candidates(int(args.candidates, 16))

    addressed, mangled = load()
    out('LR2.MAP: %d addressed symbol names, %d mangled name-only/dep-tree symbols'
        % (len(addressed), len(mangled)))

    if args.check:
        cls, meth = args.check.split('::', 1)
        ah, mh, pre = probe(addressed, mangled, cls, meth)
        out('probe %s  (mangled prefix %s)' % (args.check, pre))
        out('   ADDRESSED hits: %s' % (ah if ah else 'none'))
        out('   MANGLED   hits: %s' % (mh if mh else 'none'))
        return 0

    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']
    rows = []
    for k, v in st.items():
        n = (v.get('ps2_name') or '')
        if 'inferred' not in n.lower():
            continue
        base = n.strip()
        cls, meth = split_name(base)
        if meth is None:
            rows.append((k, base, None, None, 'UNPARSED'))
            continue
        rows.append((k, base, cls, meth, None))

    out('\n%d rows carry an [inferred] name\n' % len(rows))
    found, clean, unparsed = [], [], []
    for k, base, cls, meth, bad in sorted(rows):
        if bad:
            unparsed.append((k, base))
            continue
        ah, mh, pre = probe(addressed, mangled, cls, meth)
        if ah or mh:
            found.append((k, base, ah, mh))
        else:
            clean.append((k, base))

    out('=== %d ROWS WHOSE NAME *IS* IN LR2.MAP -- the inferred marker is FALSE ===' % len(found))
    for k, base, ah, mh in found:
        out('  %s  %s' % (k, base))
        for nm, hits in ah:
            out('        ADDRESSED  %-52s %s' % (nm[:52], hits[0]))
        for nm, comps in mh:
            # t1215: the compiland list used to be truncated to 44 chars with no hint; a name can
            # be attested in a compiland that fell off the end.  Print the count.
            out('        mangled    %-52s %d compiland(s): %s'
                % (nm[:52], len(comps), ', '.join(comps)))
    out('\n=== %d rows: no oracle symbol for that Class::Method (marker STANDS) ===' % len(clean))
    for k, base in clean[:12]:
        out('  %s  %s' % (k, base))
    if len(clean) > 12:
        out('  ... and %d more' % (len(clean) - 12))
    if unparsed:
        out('\n=== %d rows the name parser could not split (report, never silently drop) ==='
            % len(unparsed))
        for k, base in unparsed:
            out('  %s  %s' % (k, base[:88]))
    return 0


if __name__ == '__main__':
    sys.exit(main())
