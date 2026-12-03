#!/usr/bin/env python
"""Rank every LIVE compiland by unclaimed oracle symbols, and total the residue.

Built at t964 after a session crash destroyed the ad-hoc picker the class-recon loop
had been running from a scratchpad.  That is the whole reason this is a tool and not
a snippet: the residue figure is the loop's primary instrument and it must survive.

THE JOIN IS compiland_set.py's, NOT A REIMPLEMENTATION.  This module execs that file
and reuses its tables (by_bare / by_fullname / KNOWN_NON_WORK / CODEGEN_FOLDED_THUNK /
ALIASES / PS2_ONLY_COMPILANDS) and its two thunk demanglers, then applies the identical
disposition cascade per entry.  If the two ever disagree, compiland_set.py is right.

CONTROL: `--control N` re-derives the residue with the t963 platform exclusions switched
OFF and asserts it equals N.  A picker that cannot reproduce a known number is not
measuring the same thing the ledger is -- and this one earned its keep, failing at 368
against the pre-crash figure of 224 and forcing the screen below to be found.

THE OLD METRIC IS RECOVERED (t965).  `--control 224` passes against the pre-t964 tool
state, `tools/compiland_set.py.preedit-t964`, once the is_work screen is applied.  The
live number is NOT 224 and should not be compared to it: t963/t964/t965 have since
dispositioned entries the old picker was still counting.  Baseline at the end of t965:
167 residue across 51 live TUs (raw, screen off: 301 / 60).

Usage:
    python tools/pick_residue.py                 # ranked live TUs + residue total
    python tools/pick_residue.py --top 20
    python tools/pick_residue.py --control 224   # validate against a known residue
    python tools/pick_residue.py --kinds         # break the residue down by LR2.MAP kind tag
"""

import argparse
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))

# t963 -- PS2-only compilands identified INDIVIDUALLY, each with its own measured argument
# recorded on status.json row 0x00480ed0.  Kept here rather than folded into
# compiland_set.py's PS2_ONLY_COMPILANDS so that --control can switch them off and
# reproduce the pre-t963 residue.  A blanket "not a .cpp" rule would be WRONG: audiodec.c,
# videodec.c, vibuf.c, vobuf.c, readbuf.c and strfile.c are real C sources with real classes
# and were each judged separately (they already sit in the tool's own table).
# t965 -- THE `is_work` SCREEN, RECOVERED. The pre-crash picker's residue figure was
# reproduced exactly: applying this cut to the pre-t963 tool state gives 224, the number
# the loop last recorded at t962. An 8-byte PS2 body is a trivial stub (`return K`, an
# empty override) that folds onto a shared PC stub, and several ledger notes refer to the
# old predicate filtering exactly these -- "an eight-byte stub the residue predicate
# filters as non-work". 134 of the current unclaimed entries are exactly 8 bytes.
# ⛔⛔ t1154 -- THE CUT IS A PROXY FOR "STUB", AND IT SPLITS HOMOGENEOUS CLASSES DOWN THE MIDDLE.
# cNetworkManager has 34 .text symbols in LR2.MAP and EVERY ONE IS A STUB: 30 of size 8 (jr ra +
# a delay slot returning void, 0 or 1) and 4 of size 0xc, which are 0xc only because they zero one
# out-parameter before returning -- ONE extra instruction. This screen dropped the 30 and kept the
# 4, so a fully-stubbed class surfaced as four residue entries for many ticks.
# ⭐ THE CUT IS STILL RIGHT: size is the only cheap signal and 8 bytes really is a stub. What is
# wrong is reading a SURVIVING entry as evidence that it differs from its excluded siblings.
# ⭐⭐ SO WHEN AN ENTRY LOOKS ODDLY SMALL, CENSUS ITS WHOLE CLASS BEFORE WORKING IT -- the question
# is not "what is this function" but "is this function different from the ones already excluded".
IS_WORK_MIN_SIZE = 8

T963_PS2_ONLY = {
    'crt0.s':
        'PS2 C runtime startup stub. PROVEN, not inferred from the filename: the ELF '
        'e_entry is 0x00200008 and this compiland spans 0x00200000..0x002000B8, so the '
        'program entry point lies INSIDE it, at ENTRYPOINT/_start. Its 0xb8 body makes '
        'exactly three jals -- _InitSys 0x00246270, FlushCache 0x0023E820, main 0x002079E0 '
        '-- and contains syscall. The PC build has its own MSVC entry.',
    'gcc_wrapper.c':
        'GCC soft-float helpers _dpflt/_dpfle/_dpfgt -- toolchain output, not game code. '
        'MSVC emits nothing corresponding.',
    'PS2 Play Movie.c':
        'cPS2VideoInterface -- matches the established PS2-prefix platform convention.',
}


def load_compiland_set():
    """exec compiland_set.py and hand back its globals.

    It has no __main__ guard and iterates sys.argv[1:], so argv is stubbed to a single
    element -- with no compilands named it does its asserts and prints nothing.
    """
    path = os.path.join(HERE, 'compiland_set.py')
    src = open(path, 'rb').read().decode('latin-1')
    saved = sys.argv
    sys.argv = ['compiland_set']
    try:
        g = {'__name__': 'compiland_set_embedded', '__file__': path}
        exec(compile(src, path, 'exec'), g)
    finally:
        sys.argv = saved
    return g


ROW = re.compile(r'^\s+([0-9A-F]{8})\s+([0-9A-F]{8})\s+(\.\w+)\s+(.*?)\t\((.*?)\)\s*$')
# The kind tag lives in the LINK-ORDER tree, not the size table:
#   '   2] _InitSys (func,global) found in Libkernl.a initsys.o/'
KIND = re.compile(r'^\s*\d+\]\s+(.*?)\s+\((\w+),(\w+)\)\s+found in\s+(.*?)\s*$')


def text_rows(map_text):
    """Every .text entry of the PS2 size table, grouped by compiland."""
    per = {}
    for ln in map_text.splitlines():
        m = ROW.match(ln)
        if not m:
            continue
        addr, size, sect, name, owner = m.groups()
        if sect != '.text':
            continue
        per.setdefault(owner.strip(), []).append((addr, int(size, 16), name.strip()))
    return per


def kind_tags(map_text):
    """name -> set of kind tags ('func', 'multidef' ...).  Used only for reporting."""
    tags = {}
    for ln in map_text.splitlines():
        m = KIND.match(ln)
        if not m:
            continue
        name, _sym, kind, _owner = m.groups()
        tags.setdefault(name.strip(), set()).add(kind)
    return tags


def disposition(g, addr, size, name):
    """Mirror of compiland_set.py's per-entry cascade.  Returns None if disposed of,
    or a short reason string if the entry is UNROWED (i.e. live residue)."""
    by_bare = g['by_bare']
    by_fullname = g['by_fullname']

    dm = g['demangle_dtor_thunk'](name)
    if dm and dm in by_fullname:
        return None
    dmb = g['demangle_method_thunk'](name)
    if dmb and dmb in by_fullname:
        return None

    bare = re.sub(r'\s+\[.*$', '', name.split('(')[0].strip())
    bare = g['ALIASES'].get(bare, bare)
    hits = by_bare.get(bare, [])
    full = re.sub(r'\s+\[.*$', '', name).strip()

    if not hits:
        for key in (full, bare):
            if key in g['KNOWN_NON_WORK']:
                return None
            if key in g['CODEGEN_FOLDED_THUNK']:
                return None
        return 'unrowed'

    # t426 -- the bare join collides across OVERLOADS.  The PS2 address is ground truth:
    # if every hit carries a parseable ps2_addr and none is this entry's, the bare name is
    # rowed but at a DIFFERENT function.  When no hit carries an address the check cannot
    # run and the name match stands (402 entries measured in that state, all benign).
    known = []
    for _a, v in hits:
        try:
            known.append(int((v.get('ps2_addr') or '').strip(), 16))
        except ValueError:
            pass
    if known and int(addr, 16) not in known:
        # t1051 -- mirrors the same fix in compiland_set.py. Reaching here means the BARE name is
        # rowed at a different overload, and until t1051 that made the entry permanently
        # un-excludable: neither table was consulted on this path. Only the FULL signature is
        # honoured here, because the bare key is ambiguous by construction on this branch.
        if full in g['KNOWN_NON_WORK'] or full in g['CODEGEN_FOLDED_THUNK']:
            return None
        return 'overload-collision'
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--top', type=int, default=25, help='live TUs to list (0 = all)')
    ap.add_argument('--control', type=int, default=None,
                    help='assert the residue WITHOUT the t963 exclusions equals this')
    ap.add_argument('--kinds', action='store_true',
                    help='break the residue down by LR2.MAP kind tag')
    ap.add_argument('--all-entries', action='store_true',
                    help='print every residue entry, not just the per-TU counts')
    ap.add_argument('--no-is-work', action='store_true',
                    help='count the 8-byte trivial stubs too (raw unclaimed, not residue)')
    args = ap.parse_args()

    g = load_compiland_set()
    map_text = open(g['MAP'], 'rb').read().decode('latin-1', 'replace')
    per = text_rows(map_text)
    tags = kind_tags(map_text) if args.kinds else {}

    def residue(apply_t963):
        excluded = dict(g['PS2_ONLY_COMPILANDS'])
        if apply_t963:
            excluded.update(T963_PS2_ONLY)
        live = {}
        for comp, entries in per.items():
            if comp in excluded:
                continue
            miss = []
            for addr, size, name in entries:
                if size <= IS_WORK_MIN_SIZE and not args.no_is_work:
                    continue
                why = disposition(g, addr, size, name)
                if why:
                    miss.append((addr, size, name, why))
            if miss:
                live[comp] = miss
        return live

    if args.control is not None:
        base = residue(apply_t963=False)
        n = sum(len(v) for v in base.values())
        assert n == args.control, (
            'CONTROL FAILED: this picker reports %d residue entries without the t963 '
            'exclusions, against an expected %d.\n'
            'TWO CAUSES, and they are not the same thing:\n'
            '  (a) the expectation is STALE -- later ticks dispositioned entries, which is\n'
            '      normal. 224 is the t962 figure and only reproduces against the pre-t964\n'
            '      tool state, tools/compiland_set.py.preedit-t964. Current baseline: 172.\n'
            '  (b) the join has genuinely DRIFTED -- reconcile against compiland_set.py\n'
            '      BEFORE trusting any figure from this tool.'
            % (n, args.control))
        print('CONTROL OK: %d residue entries without the t963 exclusions, as recorded.' % n)

    live = residue(apply_t963=True)
    total = sum(len(v) for v in live.values())
    print('%d LIVE TUs carrying %d residue entries' % (len(live), total))
    print()

    ranked = sorted(live.items(), key=lambda kv: (len(kv[1]), kv[0]))
    shown = ranked if args.top == 0 else ranked[:args.top]
    for comp, miss in shown:
        print('%3d  %s' % (len(miss), comp))
        if args.all_entries or len(miss) <= 4:
            for addr, size, name, why in miss:
                extra = ''
                if args.kinds:
                    extra = '  [%s]' % ','.join(sorted(tags.get(name, {'NO-TAG'})))
                print('        %-58s ps2 %s size 0x%-5x %s%s'
                      % (name[:58], addr, size, why, extra))

    if args.kinds:
        import collections
        c = collections.Counter()
        for miss in live.values():
            for _addr, _size, name, _why in miss:
                t = tags.get(name)
                c['NO-TAG' if not t else ','.join(sorted(t))] += 1
        print()
        print('residue by kind tag:', dict(c))


if __name__ == '__main__':
    main()
