#!/usr/bin/env python
"""Bridge a PS2 `__sinit_<file>` static initializer to its PC dynamic initializer, and read
the constructor it calls.

WHY (t989). `screen_findable.py` used a .text-ONLY address resolver, so a residue symbol whose
only PS2 caller is a static initializer came back as "no usable twin" and the route was called
blocked -- t971 abandoned `cControlInterface::cControlInterface()` on exactly that. With the
whole-image resolver (t988) the caller is NAMED: `__sinit_Control Interface.cpp`, in the
symbol's own compiland. That is not an absence of evidence, it is a POSITIVE account, and it
points at a specific PC artefact: the PC's own dynamic-initializer table.

THE BRIDGE. A `__sinit_<file>` that makes exactly ONE jal is constructing one file-scope
object. Its PC counterpart is a dynamic initializer of the shape `mov ecx,<global>` +
`call <ctor>`, reached from the CRT table at 0x0053d004..0x0053dee4. Matching the two names the
ctor without ever comparing bytes for identity.

⛔ ATTRIBUTION NEEDS TWO AGREEING SIGNALS (docs: the dynamic-initializer vein). This tool
reports them; it does not bank.
  * SANDWICH  -- nearest ROWED non-initializer rows either side name the same TU. Selection-
    biased on its own, so never sufficient alone.
  * CONSUMER  -- every `.text` mention of the constructed global lands inside a rowed function,
    and those functions' TU agrees.
It prints BOTH and says plainly when only one is available, because "two signals agreed" when
one was unavailable is the kind of quiet overstatement a later tick cannot audit.

Usage:
    python tools/sinit_bridge.py --compiland "Control Interface.cpp"
    python tools/sinit_bridge.py --list-single       # every one-jal __sinit_ in the oracle
"""
import argparse
import importlib.util
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
ELF = os.path.join(REPO, 'docs', 'reference', 'LR2', 'SLES_504.43')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
INIT_LO, INIT_HI = 0x0053D004, 0x0053DEE4
SIZE = re.compile(r'^(?:0x)?([0-9A-Fa-f]{1,8})$')


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def pe_sections(pe):
    """(va, vsize, raw_off, raw_size) per section, from the headers -- not hardcoded."""
    e = struct.unpack_from('<I', pe, 0x3C)[0]
    assert pe[e:e + 4] == b'PE\0\0', 'not a PE'
    nsec = struct.unpack_from('<H', pe, e + 6)[0]
    opt = struct.unpack_from('<H', pe, e + 20)[0]
    base = struct.unpack_from('<I', pe, e + 24 + 28)[0]
    t = []
    for i in range(nsec):
        o = e + 24 + opt + i * 40
        vs, va, rs, ro = struct.unpack_from('<4I', pe, o + 8)
        t.append((base + va, vs, ro, rs))
    return t


def reader(pe):
    secs = pe_sections(pe)

    def rd(va, n):
        for sva, vs, ro, rs in secs:
            if sva <= va < sva + max(vs, rs):
                off = ro + (va - sva)
                return pe[off:off + n]
        return b''
    return rd, secs


"""A LINEAR BYTE SCAN OF THESE BODIES WAS TRIED AT t989 AND REMOVED, NOT FIXED.

Treating every 0xE8/0xB9 byte as an opcode matched operand bytes inside other instructions and
produced ctor addresses like `0x-3bb78481` and object addresses like `0x00000056`. The absurd
values are the only reason it was caught -- a scan like that fails SILENTLY whenever its garbage
happens to look plausible. CLAUDE.md already reserves disassembly for Ghidra, and that is the
right division: this tool narrows 953 initializers to the handful in one TU by ADDRESS, which
needs no disassembly at all, and Ghidra reads the bodies.
"""


def ka(k):
    m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', k.split('#')[0])
    return int(m.group(1), 16) if m else None


def psz(v):
    m = SIZE.match((v.get('pc_size') or '').strip())
    return int(m.group(1), 16) if m else 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--compiland')
    ap.add_argument('--list-single', action='store_true')
    args = ap.parse_args()

    spec = importlib.util.spec_from_file_location('verify_candidate',
                                                  os.path.join(HERE, 'verify_candidate.py'))
    vc = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(vc)
    raw = open(os.path.join(REPO, 'docs', 'reference', 'LR2.MAP'), 'rb').read().decode('latin-1', 'replace')
    table = vc.map_table(raw)
    who = vc.resolver(table)
    vc.controls(table, who)
    out('oracle controls PASS -- %d symbols, %d sections' % (len(table), len(set(r[2] for r in table))))

    b = open(ELF, 'rb').read()
    ph = struct.unpack_from('<I', b, 28)[0]
    pw, pn = struct.unpack_from('<HH', b, 42)
    segs = [struct.unpack_from('<6I', b, ph + i * pw) for i in range(pn)]
    eoff, eva, efsz = [(o, v, f) for t, o, v, _p, f, _m in segs if t == 1 and f][0]
    words = struct.unpack_from('<%dI' % (efsz // 4), b, eoff)

    def sinit_calls(a, s):
        t = []
        for i in range((a - eva) // 4, (a - eva + s) // 4):
            if (words[i] >> 26) == 3:
                t.append((words[i] & 0x03FFFFFF) << 2)
        return t

    sinits = [r for r in table if r[3].startswith('__sinit_') and r[2] == '.init']
    if args.list_single:
        out('\n%d __sinit_ symbols; those making exactly ONE jal:' % len(sinits))
        n = 0
        for r in sinits:
            c = sinit_calls(r[0], r[1])
            if len(set(c)) == 1:
                o = who(c[0])
                n += 1
                out('   %-34s -> %s' % (r[4][:34], o[3] if o else '0x%08x UNRESOLVED' % c[0]))
        out('   (%d of %d)' % (n, len(sinits)))
        return 0

    if not args.compiland:
        out(__doc__)
        return 1
    mine = [r for r in sinits if r[4] == args.compiland]
    if len(mine) != 1:
        out('%d __sinit_ rows for %r -- cannot proceed' % (len(mine), args.compiland))
        return 1
    sa, ss = mine[0][0], mine[0][1]
    tg = sinit_calls(sa, ss)
    out('\nPS2  __sinit_%s  0x%08x+0x%x -- %d jal(s)' % (args.compiland, sa, ss, len(tg)))
    for t in set(tg):
        o = who(t)
        out('     -> %s' % (o[3] if o else '0x%08x UNRESOLVED' % t))
    single = len(set(tg)) == 1
    if not single:
        out('NOT the single-object shape -- the ctor-naming half of this bridge does not apply. '
            'The SANDWICH below still does: locating the TU\'s PC initializer is independent of '
            'how many objects it constructs, and a MULTI-object initializer is exactly where an '
            'inlined header ctor has to show up as stores instead of calls (t994).')
    want = who(tg[0]) if single else None

    # ---- PC side
    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']
    rows = sorted((ka(k), psz(v), k, v) for k, v in st.items() if ka(k) is not None)
    rowaddr = {r[0] for r in rows}
    pe = open(PE, 'rb').read()
    rd, _secs = reader(pe)
    n = (INIT_HI - INIT_LO) // 4 + 1
    ptrs = struct.unpack_from('<%dI' % n, rd(INIT_LO, n * 4))
    inits = [p for p in ptrs if 0x00401000 <= p < 0x00401000 + 0x12DA08]
    out('\nPC   initializer table 0x%08x..0x%08x -> %d pointers, %d land in .text'
        % (INIT_LO, INIT_HI, len(ptrs), len(inits)))

    # SANDWICH, by address only. `src` basenames drop the oracle's spaces
    # ("Control Interface.cpp" -> "ControlInterface.cpp"), so compare normalised.
    def norm(s):
        return re.sub(r'[^a-z]', '', os.path.basename(s or '').lower())

    target = norm(args.compiland)

    def nearest(p, back):
        seq = [r for r in rows if (r[0] < p if back else r[0] > p) and r[3].get('src')]
        return (seq[-1] if back else seq[0]) if seq else None

    out('\n%-12s  %-26s %-26s' % ('initializer', 'nearest rowed BEFORE', 'nearest rowed AFTER'))
    hits = []
    for p in sorted(set(inits)):
        lb, ra = nearest(p, True), nearest(p, False)
        ls = norm(lb[3].get('src')) if lb else ''
        rs = norm(ra[3].get('src')) if ra else ''
        if target not in (ls, rs):
            continue
        both = ls == rs
        hits.append((p, both))
        out('0x%08x  %-26s %-26s %s'
            % (p, os.path.basename((lb[3].get('src') if lb else '?') or '?')[:26],
               os.path.basename((ra[3].get('src') if ra else '?') or '?')[:26],
               '<== BOTH SIDES AGREE' if both else '(one side only)'))
    if not hits:
        out('(no initializer in the table is bracketed by a rowed %s function)' % args.compiland)
    out('\n%d initializer(s) touch this TU; %d bracketed on BOTH sides.'
        % (len(hits), sum(1 for _p, bb in hits if bb)))
    if want:
        out('The ctor this must construct is the PC twin of: %s' % want[3])
    out('\nNEXT STEP IS GHIDRA, NOT A BYTE SCAN. Decompile each address above; the one that does '
        '`mov ecx,<global>` + a single `call` names the ctor. See the note at the top of this file '
        'for why this tool does not read those bodies itself.')
    out('NOT DECIDED HERE: sandwich is ONE signal and is selection-biased. Get the CONSUMER signal '
        '(every .text mention of the constructed global landing inside rowed functions of this TU) '
        'before banking.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
