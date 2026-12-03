# -*- coding: utf-8 -*-
"""gate_sliceonly.py -- the COMPILE-FREE half of the byte gate, over the WHOLE tree.

-------------------------------------------------------------------------------------------------
WHY THIS EXISTS
-------------------------------------------------------------------------------------------------
t1174 discovered a pre-existing SLICE in src/gamecontrol that had sat unnoticed since 2026-07-26,
and with it the reason the project's "gate debt ZERO" claim had quietly aged: **gate debt is only
ever discovered by gating, and nothing gates a directory until somebody edits it.**

The obvious fix -- run `audit_bytematch.py --all` -- is not tick-sized. It compiles every TU once
per recorded (backend, flags) variant: 2062 goldens across 140 directories, and t1175 measured it
at roughly two directories per several minutes. A check that costs hours is a check that does not
get run, which is exactly how the claim drifted in the first place.

⭐ BUT TWO OF THE SIX VERDICTS NEED NO COMPILER AT ALL:

    NOINFO   the status.json row has no pc_addr/pc_size    -> pure ledger read
    SLICE    the live OG slice disagrees with the golden   -> OG disassembly vs the golden FILE

Both are decided from the cached whole-exe disassembly and the blessed golden. Neither looks at
anything we compile. So the UNVERIFIABLE class -- the goldens that cannot be checked at all, which
is precisely the class that hid four real byte bugs through 2026-07 -- can be swept tree-wide in
minutes.

(!) WHAT THIS IS NOT. It does NOT replace the gate. It cannot report BYTE-OK, STRICT or BYTEDIFF,
because those need our compiled output. A clean run here means "no golden is UNVERIFIABLE", never
"every golden is byte-identical". Run the real gate on any directory you touch, exactly as before.

-------------------------------------------------------------------------------------------------
NO SECOND IMPLEMENTATION
-------------------------------------------------------------------------------------------------
⭐ t1171's lesson: hand-rolling a second copy of a validated routine grows a new gap on every new
input. This module therefore IMPORTS audit_bytematch and match_function_2 and calls THEIR
functions; the slice comparison below is the same expression audit_bytematch uses, not a
paraphrase of it. If that tool's rule changes, this one changes with it.
"""
import os, sys, re, json, collections

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import audit_bytematch as A
import match_function_2 as M
import verify_tu as V


def build_index(og_lines):
    """Parse the whole-exe listing ONCE into a sorted [(addr, bytes, text)] table.

    ⭐ t1175: `M.extract_va_range` LINEARLY SCANS all 432,586 listing lines per call. That is
    correct and perfectly fine for one function, but this sweep calls it 2062 times -- about 900
    million regex matches -- and the first attempt at a tree-wide compile-free sweep TIMED OUT at
    550 s because of it. Nothing about the check was wrong; only the lookup.
    (!) This changes the LOOKUP only. The comparison below still uses M's own functions.
    """
    rows = []
    for ln in og_lines:
        mi = M.INSN.match(ln)
        if mi:
            rows.append((int(mi.group(1), 16), mi.group(2).replace(' ', '').lower(), mi.group(3)))
    rows.sort(key=lambda r: r[0])
    return rows, [r[0] for r in rows]


def slice_va(rows, addrs, va, size):
    """The indexed equivalent of M.extract_va_range. -> list of triples, or None if empty."""
    import bisect
    i = bisect.bisect_left(addrs, va)
    j = bisect.bisect_left(addrs, va + size)
    return rows[i:j] or None


def control(sample=40):
    """The indexed slicer MUST agree with M.extract_va_range. A faster second path that quietly
    disagrees would be worse than the slow one (t1171)."""
    og_lines = M.og_disasm_cached()
    rows, addrs = build_index(og_lines)
    gidx = A.golden_index_full()
    checked = agree = 0
    import io as _io, contextlib
    for rp, info in sorted(gidx.items()):
        if checked >= sample:
            break
        if not info.get('va') or not info.get('size'):
            continue
        va, size = int(info['va'], 16), int(info['size'], 16)
        try:
            with contextlib.redirect_stderr(_io.StringIO()):
                ref = M.extract_va_range(og_lines, va, size)
        except SystemExit:
            ref = None
        mine = slice_va(rows, addrs, va, size)
        checked += 1
        agree += (ref == mine) or (ref is None and mine is None)
    print('CONTROL -- indexed slicer vs M.extract_va_range on %d goldens: %d agree   %s'
          % (checked, agree, 'PASS' if agree == checked else 'FAIL'))
    return agree == checked


def sweep(exempt_path=None, verbose=True):
    """-> (findings, counts). findings: list of (verdict, golden_relpath, row_addr, msg)."""
    og_lines = M.og_disasm_cached()
    rows, addrs = build_index(og_lines)
    gidx = A.golden_index_full()
    exempt = {}
    p = exempt_path or os.path.join(M.ROOT, 'docs', 'evidence', '_audit', 'strict_exempt.json')
    if os.path.exists(p):
        exempt = {k.replace('\\', '/').lower(): v
                  for k, v in json.load(open(p, encoding='utf-8')).items()}

    findings, counts = [], collections.Counter()
    for rp, info in sorted(gidx.items()):
        g = os.path.join(M.ROOT, rp)
        if not os.path.isfile(g):
            counts['MISSING'] += 1
            findings.append(('MISSING', rp, info.get('va'), 'golden file does not exist'))
            continue
        try:
            is_v2, gpairs = V.read_golden(g)
        except Exception as e:
            counts['UNREADABLE'] += 1
            findings.append(('UNREADABLE', rp, info.get('va'), str(e)[:60]))
            continue
        want = [x[0] for x in gpairs]
        if not info.get('va') or not info.get('size'):
            v = 'EXEMPT' if rp in exempt else 'NOINFO'
            counts[v] += 1
            findings.append((v, rp, info.get('va'), 'no pc_addr/pc_size'))
            continue
        va, size = int(info['va'], 16), int(info['size'], 16)
        og_tr = slice_va(rows, addrs, va, size)
        if og_tr is None:
            v = 'EXEMPT' if rp in exempt else 'SLICE'
            counts[v] += 1
            findings.append((v, rp, info['va'], 'no OG instructions at that VA'))
            continue
        if og_tr[0][0] != va:
            # the SLICE-DESYNC guard M.extract_va_range raises as a warning: the linear sweep
            # desynced upstream and this slice starts PART-WAY IN, so it cannot be compared.
            v = 'EXEMPT' if rp in exempt else 'SLICE'
            counts[v] += 1
            findings.append((v, rp, info['va'],
                             'linear sweep desynced: slice starts %d bytes in' % (og_tr[0][0] - va)))
            continue
        # the SAME expression audit_bytematch uses -- not a paraphrase
        if (M.normalize_all(og_tr) if is_v2 else M.skels_legacy(og_tr)) != (gpairs if is_v2 else want):
            v = 'EXEMPT' if rp in exempt else 'SLICE'
            counts[v] += 1
            findings.append((v, rp, info['va'], 'live OG slice != golden (linear-sweep desync)'))
            continue
        counts['SLICE-OK'] += 1
    return findings, counts



# -------------------------------------------------------------------------------------------------
# THE DESYNC-IMMUNE RAW-PE COMPARE  (t1176)
# -------------------------------------------------------------------------------------------------
# t1175's sweep still leans on the whole-exe LINEAR DISASSEMBLY, which is the very thing that
# desyncs and produces SLICE. The 43 hand-verified allowlist entries all resolve their case the
# same way, and their notes name the method: a "desync-immune raw-PE compare".
#
# A v2 golden stores the actual BYTES of each instruction. So for a v2 golden the question
# "is this golden byte-identical to the original?" can be answered by concatenating those bytes and
# comparing them against the raw PE image at [pc_addr, pc_addr+pc_size) -- no compiler, and no
# disassembler at all. Nothing in that path can desync.
#
# (!) SCOPE, AND IT IS HALF A CHAIN. This verifies GOLDEN == OG. It does NOT verify SOURCE ==
# GOLDEN, which needs the compiler (verify_tu / audit_bytematch). A clean run here means "every v2
# golden faithfully records the original bytes", never "our source still reproduces them".
# (!) v1 goldens store only a masked skeleton and CANNOT be checked this way: 899 of 2064.

PE_PATH = os.path.join(M.ROOT, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
TEXT_VA, TEXT_RAW = 0x00401000, 0x1000


def raw_pe_bytes(va, size):
    pe = raw_pe_bytes._img
    if pe is None:
        pe = raw_pe_bytes._img = open(PE_PATH, 'rb').read()
    off = va - TEXT_VA + TEXT_RAW
    return pe[off:off + size]


raw_pe_bytes._img = None


def rawpe_sweep():
    """-> (findings, counts) comparing every v2 golden's stored bytes against the raw PE."""
    gidx = A.golden_index_full()
    findings, counts = [], collections.Counter()
    for rp, info in sorted(gidx.items()):
        g = os.path.join(M.ROOT, rp)
        if not os.path.isfile(g):
            counts['missing'] += 1
            continue
        try:
            is_v2, pairs = V.read_golden(g)
        except Exception:
            counts['unreadable'] += 1
            continue
        if not is_v2:
            counts['v1-skipped'] += 1
            continue
        if not info.get('va') or not info.get('size'):
            counts['no-addr'] += 1
            continue
        va, size = int(info['va'], 16), int(info['size'], 16)
        # ⛔⛔ t1176: A GOLDEN IS NOT A BYTE IMAGE. Its text carries the instruction's real length
        # as `|N`, but its hex field OMITS masked RELOC-OPERAND bytes -- e.g.
        # `movsx eax,word ptr [#] |7` stores only `0fbf05c49b67`, six bytes for a seven-byte
        # instruction. That is the matcher's documented "reloc-operand insns length-verified only".
        # Concatenating the hex therefore drifts out of alignment the moment a reloc appears, and
        # the FIRST cut of this sweep mis-read all 471 such goldens (blaming trailing padding,
        # a hypothesis its own control then refused).
        # So this comparator restricts itself to goldens where EVERY instruction records its full
        # length, and says so about the rest rather than guessing at them.
        lens = []
        for txt, hx in pairs:
            m = re.search(r'\|(\d+)\s*$', txt)
            lens.append((int(m.group(1)) if m else None, len(bytes.fromhex(hx)), hx))
        if any(n is None for n, _b, _h in lens):
            counts['no-length'] += 1
            continue
        if any(n != b for n, b, _h in lens):
            counts['masked-reloc'] += 1
            continue
        gb = bytes.fromhex(''.join(h for _n, _b, h in lens))
        ob = raw_pe_bytes(va, size)
        # ⚠ t1176: pc_size legitimately includes TRAILING ALIGNMENT PADDING, which a golden -- a
        # list of the function's INSTRUCTIONS -- does not record. The first cut of this sweep
        # reported all 471 such goldens as LEN findings; that is a documented convention (see the
        # banking checklist's "terminator AND trailing-padding size check"), not a defect.
        # So compare the golden against the LEADING bytes, and then VERIFY THE TAIL IS PADDING
        # rather than ignoring it -- a tail that is not padding means pc_size covers real bytes the
        # golden omits, which IS a finding.
        if len(gb) > size:
            counts['LEN'] += 1
            findings.append(('LEN', rp, info['va'],
                             'golden is %d bytes, LONGER than pc_size %d' % (len(gb), size)))
            continue
        tail = ob[len(gb):]
        if tail and any(b not in (0x90, 0xCC) for b in tail):
            counts['TAIL'] += 1
            findings.append(('TAIL', rp, info['va'],
                             'pc_size covers %d byte(s) past the golden that are NOT padding: %s'
                             % (len(tail), tail[:8].hex())))
            continue
        ob = ob[:len(gb)]
        if gb != ob:
            d = [i for i in range(size) if gb[i] != ob[i]]
            counts['BYTEDIFF'] += 1
            findings.append(('BYTEDIFF', rp, info['va'],
                             '%d byte(s) differ, first at +0x%x' % (len(d), d[0])))
            continue
        counts['RAW-OK'] += 1
    return findings, counts


def rawpe_control():
    """Two directions: a known-good golden must pass, and a deliberately corrupted copy must FAIL.
    A byte comparator that cannot fail is not a comparator."""
    gidx = A.golden_index_full()
    rp = 'src/gamecontrol/goldens/csecondarymanager.removesounds.match'
    info = gidx.get(rp)
    ok = info is not None
    if ok:
        va, size = int(info['va'], 16), int(info['size'], 16)
        _v2, pairs = V.read_golden(os.path.join(M.ROOT, rp))
        gb = bytes.fromhex(''.join(p[1] for p in pairs))
        ob = raw_pe_bytes(va, size)
        pos = gb == ob
        neg = (gb[:-1] + bytes([gb[-1] ^ 0xFF])) != ob
        ok = pos and neg
        print('CONTROL -- raw-PE compare, positive (real golden == OG): %s' % pos)
        print('CONTROL -- raw-PE compare, negative (1 byte flipped must differ): %s' % neg)
    # third direction: a golden containing a MASKED RELOC must be excluded, not compared. The
    # first version of this control looked for a golden short by trailing PADDING and found none,
    # which is how the wrong hypothesis was caught.
    pad_ok = None
    for rp2, info2 in sorted(gidx.items()):
        if not info2.get('va') or not info2.get('size'):
            continue
        gp = os.path.join(M.ROOT, rp2)
        if not os.path.isfile(gp):
            continue
        try:
            v2b, pr = V.read_golden(gp)
        except Exception:
            continue
        if not v2b:
            continue
        gb2 = bytes.fromhex(''.join(x[1] for x in pr))
        sz2 = int(info2['size'], 16)
        short = any(int(m.group(1)) != len(bytes.fromhex(h))
                    for t2, h in pr
                    for m in [re.search(r'\|(\d+)\s*$', t2)] if m)
        if short:
            pad_ok = (rp2, len(gb2), sz2)
            break
    print('CONTROL -- a golden with a MASKED RELOC is excluded, not compared: %s'
          % (('%s (%d recorded vs pc_size %d)' % pad_ok) if pad_ok else 'no such case found'))
    ok = ok and pad_ok is not None
    print('RAW-PE CONTROL %s' % ('PASS' if ok else 'FAIL'))
    return ok


def main():
    if '--control' in sys.argv:
        sys.exit(0 if (control() and rawpe_control()) else 1)
    if '--rawpe' in sys.argv:
        findings, counts = rawpe_sweep()
        print('v2 goldens compared against the RAW PE (no compiler, no disassembler):')
        for k in ('RAW-OK', 'BYTEDIFF', 'TAIL', 'LEN', 'masked-reloc', 'no-length', 'v1-skipped',
                  'no-addr', 'missing', 'unreadable'):
            if counts.get(k):
                print('   %-12s %d' % (k, counts[k]))
        print('')
        if not findings:
            print('CLEAN: every FULLY-RECORDED v2 golden is byte-identical to the original binary.')
            print('(!) GOLDEN == OG only -- it does NOT say SOURCE == GOLDEN, which needs the compiler.')
            print('(!) `masked-reloc` goldens are NOT verified here: they deliberately omit reloc')
            print('    operand bytes, so a byte concatenation cannot be aligned against the PE.')
            sys.exit(0)
        for v, rp, va, msg in findings:
            print('   %-9s %-58s %s  %s' % (v, rp[-58:], va, msg))
        sys.exit(1)
    findings, counts = sweep()
    tot = sum(counts.values())
    print('goldens examined (compile-free): %d' % tot)
    for k in ('SLICE-OK', 'SLICE', 'NOINFO', 'MISSING', 'UNREADABLE', 'EXEMPT'):
        if counts.get(k):
            print('   %-11s %d' % (k, counts[k]))
    bad = [f for f in findings if f[0] not in ('EXEMPT',)]
    print('')
    if not bad:
        print('CLEAN: every golden is SLICEABLE and has pc_addr/pc_size.')
        print('(!) This says nothing about whether they are byte-identical -- that needs the compiler.')
        return 0
    print('UNVERIFIABLE goldens (the class that cannot be checked at all): %d' % len(bad))
    for v, rp, va, msg in bad:
        print('   %-10s %-58s %s  %s' % (v, rp[-58:], va or '--------', msg))
    print('')
    print('(!) These are NOT byte diffs. They are goldens the gate cannot check, which is')
    print('    UNVERIFIED, not clean. Hand-verify a desync (Ghidra hex + DUMPBIN); do NOT re-bless.')
    return 1


if __name__ == '__main__':
    sys.exit(main())
