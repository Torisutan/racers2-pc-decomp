#!/usr/bin/env python
"""Which ROWED extents swallow a jump table -- i.e. which recorded pc_size ran past its own `ret`?

WHY (t993). t992 found that `0x004b86f0`'s extent had been read as 0x940 because the strict
terminator scan walked into the switch table emitted immediately after the function. The bogus
`ret 4` it read there was then used at t972 to REFUTE a correct identification, and that
refusal stood for twenty ticks. That failure is not special to one address: any function with a
switch is a candidate, and a wrong `pc_size` is worse on a ROWED row than on an unrowed one,
because it is quoted as fact and can corrupt a byte compare.

⛔⛔ AND THE FIRST CONCLUSION DRAWN FROM THIS TOOL WAS WRONG. t993 read its worst hit -
`0x00426c00`, recorded 0x134, Ghidra body_size 0x66 - and was about to "correct" it. The row's
own evidence says the size is 0x66 of code + 2 padding + **0xCC of jump tables** = 0x134
exactly, and the IDENTIFICATION RESTS ON THOSE TABLES: 44 + 7 entries matching the oracle's two
`.rodata` objects for that function. Shrinking it would have destroyed the evidence the row
stands on. **An audit tells you A and B disagree, never which is wrong.**

(MEASURED 2026-10-18: the restatement t993 then called for was later made -- that row's `pc_size`
is 0x66 today, and the two tables now sit just past its end. The lesson stands anyway.)

WHAT THE LEDGER ACTUALLY DOES (re-measured 2026-10-18 23:4x +02:00 by --convention AFTER the
detector fix below; controls PASS and the byte-arm control PASSes 18/18; 6,280 scannable rows;
ledger status.json 16,540,003 B mtime 2026-10-18 18:09:59 sha256 fb378fd41e2c1945...). Two
populations exist: rows whose extent CONTAINS its trailing table, and rows where the table starts
JUST AFTER. The split by state is the whole answer, because DONE rows are byte-matched against an
OG slice and gate-verified, so they are authoritative about the convention:

    contains a table : IDENTIFIED 2, VENDORED 1, every other state **0**
    table just after : IDENTIFIED 81, REIMPLEMENTED 27, DONE 21, DECOMPILED 1
    BYTE index table inside the extent : VENDORED 1, every other state 0
    BYTE index table just after        : none

(The pre-fix `after` line read IDENTIFIED 21, REIMPLEMENTED 8, DONE 5, DECOMPILED 1 = 35 rows; it
was UNDER-counted by exactly the 95 rows the unaligned probe could not see. The `contains` line did
not move at all, which is the proof that the fix is in the `after`/byte arms only.)

**Every gate-verified row EXCLUDES the trailing table; the extent ends at the terminator.** Zero
DONE rows contain one. The 2 IDENTIFIED "contains" rows are COMDAT extents that deliberately carry
their trailing switch tables (`0x0047d100`, `0x0047d420`); each must have its size restated
code-only before it can ever be byte-matched, and neither may be quoted as a plain function size.

THE `after` ARM USED TO BE ALIGNMENT-BLIND -- FIXED 2026-10-18, and the fix UNDER-COUNTS NO MORE.
`me._jump_table` strides at 4 FROM ITS ANCHOR, so anchoring it at the raw extent end only finds a
table that happens to sit exactly at `a + n`. MSVC aligns tables to 4 in the IMAGE, so a row whose
extent ends on an odd address kept its table at end+1..3 and was counted as `neither`: 95 rows
(60 IDENTIFIED / 19 REIMPLEMENTED / 16 DONE), two of them -- `0x004f30cc`, `0x004f350c`, rows
`0x004f3080` / `0x004f3100` -- were named in this file's own header and left unfixed. `after_table`
now anchors at `_align_up4(a + n)`. Rounding up is TIGHTER than testing all four byte offsets and
loses nothing (identical 130/21 census => strictness cost 0 rows), and it cannot inflate
`contains`: 0 rows moved INTO it.

ALL FOUR ARMS ARE STILL LOWER BOUNDS. A switch whose jump-table entries do not point into .text, or
a switch with no table at all, is invisible. The BYTE arms catch the MSVC case-index array (same
predicate as scan_islands' kind=lut: low bytes contiguous with the end of a dword table) and are
held to a 18/18 holdout against the resolved LUTs in the island registry -- but they find **no**
byte-index table inside `0x0047d8e0` (extent 0x0047d8e0..0x0047db5a) or `0x0047dee0`
(..0x0047e01a): both end in `c3` + `90` pad and hold no low-byte run >= LUT_MIN contiguous with a
dword table. Their ledger evidence asserts the COMDAT extent "INCLUDES that trailing table" and
that claim is UNPROVEN by the image -- do not quote either row as a measured contains-hit.

`contains` does NOT move when the pointer predicate is loosened (--run 3, --run 2 and dropping the
-0x40 text-end margin all give the same 2 IDENTIFIED rows), so a shrinking `contains` count means
sizes were RESTATED, never that a check got tightened. Measured since t993: 0x00426c00 0x134 ->
0x66, 0x00465240 0x170 -> 0x159, 0x0050b380 0xf4 -> 0xd1. Packets:
docs/evidence/_audit/evidence-jumptables-t993-docstring-drift-2026-10-19.md (the 95 rows, measured
pre-fix) and docs/evidence/_audit/evidence-jumptables-detector-fix-2026-10-19.md (the fix).

HISTORICAL (t993, measured on a 3,766-row ledger) -- SUPERSEDED, do NOT size a job from it:

    contains a table : IDENTIFIED 18, REIMPLEMENTED 5, DECOMPILED 1, DONE 0
    table just after : IDENTIFIED 14, REIMPLEMENTED 7,               DONE 6

⚠ EACH HIT STILL NEEDS READING. Do not bulk-edit on this tool's output.

Controls, both directions, asserted before any result is printed:
  * POSITIVE -- the known-bad span [0x004b86f0, +0x93b) from t992 MUST be flagged.
  * NEGATIVE -- the corrected extent [0x004b86f0, +0x80d) MUST NOT be, since the table starts
    just past its end. A detector that cannot tell those two apart is measuring nothing.

Usage:
    python tools/audit_jump_tables.py
    python tools/audit_jump_tables.py --run 6      # stricter: require a longer pointer run
    python tools/audit_jump_tables.py --emit       # (re)propose the .text data-island registry
    python tools/audit_jump_tables.py --verify-islands   # CHECK the registry vs the image (exit 1 = bad)

THE ISLAND REGISTRY IS EVIDENCE, NOT A GATE. --verify-islands is the only mode that can fail; it
gates NOTHING but itself, and no golden, byte verdict or match can read this registry to PASS.
"""
import argparse
import importlib.util
import io
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
SIZE = re.compile(r'^(?:0x)?([0-9A-Fa-f]{1,8})$')

# ---------------------------------------------------------------- in-.text DATA ISLANDS
# WHY THE SCAN LIVES HERE AND NOT IN measure_extent._jump_table: that detector is dword-aligned to
# the anchor it is handed (tools/measure_extent.py:115 `for i in range(0, span - 3, 4)`) and this
# file's own --convention probe covers only [pc_addr+pc_size, +0x20). A table that starts UNALIGNED
# to its owner's end is therefore invisible to both -- measured: 0x004f30cc and 0x004f350c are missed.
# The scan below is alignment-independent: it sweeps the HOLES between rowed spans at all four byte
# alignments. Design + measurements: docs/evidence/_audit/text-data-islands-2026-10-18.md.
#
# THE REGISTRY IS EVIDENCE, NEVER A GATE. It can make island bytes UNCLAIMABLE (a staged row that
# swallows one FAILs in check_staged_sizes) and it can stop a hole printing as unexplained in
# gap_map, and it can NEVER make a golden, a byte verdict or a match PASS. That direction is
# structural: consumers only ever ADD island ranges to a rejection list (see
# check_staged_sizes.ISLAND_STATE) and --verify-islands asserts it (ISLAND INVARIANT block).
ISLANDS = os.path.join(REPO, 'docs', 'evidence', '_audit', 'text_data_islands.json')
MIN_HOLE = 8          # a smaller hole is alignment padding, not a candidate
MIN_RUN = 3           # islands1 predicate: >= 3 consecutive .text-pointing dwords
LUT_MIN = 6           # >= 6 consecutive low bytes (<= LUT_MAX_BYTE) after a table
LUT_MAX_BYTE = 0x40
ISLAND_KINDS = ('jump_table', 'lut', 'pad')
ISLAND_RESOLVED = ('measured', 'verified')       # entries whose EXTENT is recorded
ISLAND_UNRESOLVED = 'unresolved'                 # extent unknown -- a marker, claims nothing



def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def _load_me():
    spec = importlib.util.spec_from_file_location('measure_extent',
                                                  os.path.join(HERE, 'measure_extent.py'))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def _addr_key(k):
    m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', str(k).split('#')[0])
    return int(m.group(1), 16) if m else None


def _dword(pe, me, va):
    o = me.TRO + (va - me.TVA)
    return int.from_bytes(pe[o:o + 4], 'little')


def _is_ptr(pe, me, va, lo, hi):
    return lo <= va and va + 4 <= hi and lo <= _dword(pe, me, va) < hi


def _ptr_run_len(pe, me, p, he, lo, hi):
    """How many stride-4 dwords starting at p all resolve to VAs inside .text (capped at he)."""
    n = 0
    while p + 4 <= he and lo <= _dword(pe, me, p) < hi:
        n += 4
        p += 4
    return n // 4


def _merge(iv):
    m = sorted([list(t) for t in iv if t[1] > t[0]])
    out = []
    for lo, hi in m:
        if out and lo <= out[-1][1]:
            out[-1][1] = max(out[-1][1], hi)
        else:
            out.append([lo, hi])
    return out


def island_rows(st, me):
    """[(start, end, key)] for every plain-address row with a parseable pc_size, clipped to .text."""
    lo, hi = me.TVA, me.TVA + me.TLEN
    out = []
    for k, v in st.items():
        a = _addr_key(k)
        m = SIZE.match(str(v.get('pc_size') or '').strip())
        if a is None or not m:
            continue
        n = int(m.group(1), 16)
        s, e = max(a, lo), min(a + n, hi)
        if n > 0 and e > s:
            out.append((s, e, k))
    out.sort()
    return out


def island_holes(rows, me, min_hole=MIN_HOLE):
    """Unrowed runs inside .text, >= min_hole bytes. An island must live ENTIRELY inside one."""
    lo, hi = me.TVA, me.TVA + me.TLEN
    holes, cur = [], lo
    for s, e, k in rows:
        if s > cur:
            holes.append((cur, min(s, hi)))
        cur = max(cur, e)
        if cur >= hi:
            break
    if cur < hi:
        holes.append((cur, hi))
    return [h for h in holes if h[1] - h[0] >= min_hole]


def _named_starts(pe, me, rows, prev_keys, s, nb):
    """Addresses inside the candidate that the ADJACENT row's own code spells out as a dword.

    MSVC 6 emits a switch as `jmp dword ptr [reg*4 + 0x<_table_>]`, so the table's VA is a literal
    displacement inside the owner's body. That is an attestation, not an inference: it settles both
    where the table really starts (a maximal pointer run can swallow one preceding code dword --
    measured: 0x00408680 / 0x004806c8 / 0x004c3414 each lead with a 0x00498xxx value that is a code
    address, not an entry) and which row it belongs to. Returns the sorted distinct list; the caller
    only trusts it when there is EXACTLY ONE, otherwise the entry stays unresolved. The caller
    trims AT MOST ONE dword (0-3 bytes of MSVC 6 alignment pad means the swallowed unit is exactly
    one dword; a name deeper inside the run means the run holds more than one table, which is a
    different question and must not be trimmed away).
    """
    named = set()
    for a, b, k in rows:
        if k not in prev_keys:
            continue
        bs = pe[me.TRO + (a - me.TVA): me.TRO + (b - me.TVA)]
        for i in range(len(bs) - 3):
            w = int.from_bytes(bs[i:i + 4], 'little')
            if s <= w < s + nb and (w - s) % 4 == 0:
                named.add(w)
    return sorted(named)


def _hole_before(rows, me, s):
    """(hole start, keys of the rows that END there) for the unrowed hole containing `s` -- the
    same `hs` / `prev` pair scan_islands attests against, rebuilt here so the checker is not
    trusting the evidence string the emitter wrote for itself."""
    merged = _merge([(a, b) for a, b, _k in rows])
    hs = me.TVA
    for a, b in merged:
        if b <= s:
            hs = b
        else:
            break
    return hs, [k for a, b, k in rows if b == hs]


def attested_base(pe, me, rows, hs, s, nb, prev_keys=None):
    """(true table base, how it was attested) when the image itself spells a base exactly ONE dword
    past the scanned run's start, else (None, None).

    WHY A RUN CAN LEAD WITH A FAKE SLOT, measured 2026-10-18 on 0x00408680 0x004a4c3c 0x004b13bc
    0x004b2148 0x004c3414 and the earlier 0x004806c8: the four bytes before the table are the
    owner's terminator -- `c3` ret, or the tail byte of the last instruction (`00`) -- then
    `8d 49 00` = `lea ecx,[ecx+0]`, MSVC 6's 4-byte alignment pad. Little-endian that dword reads
    0x00498dc3 / 0x00498d00: a bona fide .text address, so `_ptr_run_len` structurally cannot tell
    it from a slot and the maximal run walks over it. Only the DISPATCH says which is which:
      (a) a dword literal inside the row(s) that END at the hole start -- the classic in-rowed-owner
          `jmp [reg*4 + disp32]` (this is the route that already trimmed 0x004806c8);
      (b) the `ff 24 <sib> disp32` instruction in the HOLE's own bytes before the run. Route (b) is
          the one that was missing: for these five the dispatch sits at 0x004082c5 / 0x004a4c03 /
          0x004b1176 / 0x004b20b9 / 0x004c33fa and four of those five are INSIDE the hole, because
          the owning function is itself UNROWED -- which is exactly why the hole exists. Scanning
          only rowed bodies could therefore never attest them, and the phantom slot stood.
    A base named DEEPER than one dword is deliberately not trimmed: that means the run spans more
    than one table (measured: 0x00422428 is 123 slots whose second table base 0x004225cc is named
    105 slots in), which is a different question and needs a row, not a trim.
    """
    if prev_keys is None:
        prev_keys = [k for a, b, k in rows if b == hs]
    named = _named_starts(pe, me, rows, prev_keys, s, nb)
    if len(named) == 1 and s < named[0] <= s + 4:
        return named[0], 'row before the hole %s spells it as a dword literal' % (','.join(prev_keys) or '(none)')
    bs = pe[me.TRO + (hs - me.TVA): me.TRO + (s - me.TVA)]
    for i in range(len(bs) - 6):
        if bs[i] == 0xff and bs[i + 1] == 0x24 and (bs[i + 2] & 0xC7) == 0x85:
            w = int.from_bytes(bs[i + 3:i + 7], 'little')
            if s < w <= s + 4:      # jmp [reg*4 + disp32]: the disp32 IS slot 0 of the table
                return w, 'the switch dispatch ff 24 %02x at 0x%08x names it' % (bs[i + 2], hs + i)
    return None, None


def _owner_of(pe, me, rows, start, nbytes):
    """The single rowed extent that contains EVERY pointer target, else why it is undecided."""
    keys = []
    for p in range(start, start + nbytes, 4):
        w = _dword(pe, me, p)
        hit = [k for s, e, k in rows if s <= w < e]
        if not hit:
            return None, ('target 0x%08x is covered by NO rowed extent -- either this is not a '
                          'switch table or the ledger is missing a row for the target (measured '
                          '2026-10-18 at 0x00406613, which Ghidra shows is the first byte of a '
                          'function right after a `ret 4`: real code, no row). Needs a Ghidra '
                          'read; do NOT infer an extent here.' % w)
        keys.append(hit[0])
    uniq = sorted(set(keys))
    if len(uniq) == 1:
        return uniq[0], None
    return None, 'targets straddle %d rowed extents (%s)' % (
        len(uniq), ' '.join('#' + x for x in uniq[:3]))


def scan_islands(pe, me, rows, run=MIN_RUN, min_hole=MIN_HOLE, lut_min=LUT_MIN):
    """Alignment-independent hole sweep. PROPOSES candidates; it does not conclude.

    kind=jump_table : >= `run` consecutive stride-4 dwords that all point into .text.
    kind=lut        : >= `lut_min` consecutive bytes <= LUT_MAX_BYTE with at least one non-zero,
                      in the same hole and after a table (a switch's jump-table delta/flags array).
    status=unresolved is recorded -- NEVER a guessed extent -- when the targets do not sit wholly
    inside one row, or that row is not the row the table follows.
    """
    lo, hi = me.TVA, me.TVA + me.TLEN
    ends_at = {}
    for s, e, k in rows:
        ends_at.setdefault(e, []).append(k)
    entries = []
    for hs, he in island_holes(rows, me, min_hole):
        prev = ends_at.get(hs, [])
        cands = []
        for r in range(4):
            p = hs + ((r - hs) % 4)
            while p + 4 <= he:
                n = _ptr_run_len(pe, me, p, he, lo, hi)
                if n >= run:
                    cands.append((p, n * 4))
                    p += n * 4
                else:
                    p += 4
        cands.sort(key=lambda c: (-c[1], c[0]))
        taken = []
        for s, nb in cands:
            if any(s < u and t < s + nb for t, u in taken):
                continue
            taken.append((s, s + nb))
            cand = s                                  # the raw maximal pointer run, as scanned
            # Trim on ATTESTATION, then decide the owner. The old code gated the trim on the trimmed
            # run resolving an owner row, so it was a confidence vote on the LEDGER rather than a
            # measurement: precisely the islands whose owner/targets are unrowed kept a start 4
            # bytes early and a phantom slot 0 -- the five k=-1 entries in the 2026-10-18 registry.
            tb, how = attested_base(pe, me, rows, hs, s, nb, prev)
            if tb:
                s, nb = tb, s + nb - tb
            ev = '%d consecutive dwords point into .text; hole 0x%08x..0x%08x; row before hole: %s' % (
                nb // 4, hs, he, ','.join(prev) or '(none)')
            if s != cand:
                ev += ('; extent trimmed to 0x%08x: the run started 0x%08x and that leading dword is '
                       'the terminator + `lea ecx,[ecx+0]` alignment pad (0x%08x little-endian), not '
                       'a slot; %s' % (s, cand, _dword(pe, me, cand), how))
            owner, why = _owner_of(pe, me, rows, s, nb)
            adj = owner in prev
            if owner and adj:
                ev += '; every target lands in owner row'
                status, note = 'measured', ''
            else:
                status = ISLAND_UNRESOLVED
                note = why or ('targets land in row %s but the table does not follow it '
                               '(adjacent: %s)' % (owner, ','.join(prev) or '(none)'))
            e = {'start': '0x%08x' % s, 'bytes': nb, 'kind': 'jump_table',
                 'owner': owner or '', 'status': status, 'evidence': ev}
            if note:
                e['note'] = note
            entries.append(e)
        # LUT runs. STRICTLY contiguous with the END of a recorded table, inside the same hole:
        # a low-byte run anywhere else in a hole is indistinguishable from ordinary code bytes
        # (measured: scanning the whole hole proposes 139 candidates / 2,130 B, most of them in
        # holes with NO table at all, i.e. it was proposing to mark CODE unclaimable). Contiguity
        # is what makes the inference "MSVC emitted the switch's case-value array after the table".
        for t, u in sorted(taken):
            if u >= he:
                continue
            bs = pe[me.TRO + (u - me.TVA): me.TRO + (he - me.TVA)]
            j = 0
            while j < len(bs) and bs[j] <= LUT_MAX_BYTE:
                j += 1
            if j < lut_min or not any(bs[:j]):
                continue
            owner, why = _lut_owner(rows, entries, [(t, u)])
            e = {'start': '0x%08x' % u, 'bytes': j, 'kind': 'lut',
                 'owner': owner or '',
                 'status': ISLAND_UNRESOLVED if not owner else 'measured',
                 'evidence': '%d bytes all <= 0x%02x, non-zero, starting exactly at the end of the '
                             'table at 0x%08x in the same hole' % (j, LUT_MAX_BYTE, t)}
            if not owner:
                e['note'] = why
            entries.append(e)
    entries.sort(key=lambda e: int(e['start'], 16))
    return entries


def _lut_owner(rows, entries, taken):
    """A LUT inherits the owner of the table it follows, so it can never be more confident
    than the table next to it."""
    for s, u in sorted(taken):
        for e in entries:
            if e['kind'] == 'jump_table' and int(e['start'], 16) == s:
                if e['status'] in ISLAND_RESOLVED and e['owner']:
                    return e['owner'], ''
                return None, 'the table it follows is %s: %s' % (e['status'], e.get('note', ''))
    return None, 'no table in this hole'


def load_islands(path=ISLANDS, resolved_only=True):
    """[(start, end, entry)] for the registry. MISSING FILE -> ([], []) -- the registry is
    additive evidence, so its absence must be a no-op for every consumer, never an error.
    Entries with status=unresolved carry no trustworthy extent and are never returned unless
    resolved_only=False (in which case callers MUST treat them as markers, not bytes)."""
    if not os.path.exists(path):
        return [], []
    d = json.loads(open(path, 'rb').read().decode('utf-8-sig'))
    out = []
    for e in d.get('islands', []):
        try:
            s = int(str(e.get('start')), 16)
            n = int(e.get('bytes'))
        except (TypeError, ValueError):
            continue
        if n <= 0:
            continue
        if resolved_only and str(e.get('status', '')) not in ISLAND_RESOLVED:
            continue
        out.append((s, s + n, e))
    out.sort()
    return out, d


def verify_islands(pe, me, rows, entries):
    """The checker. Returns (ok, lines) -- every rule below has been OBSERVED to fire, so the
    check is not vacuous: a wrong start, a wrong length, a bogus kind, an invented owner, an
    island that swallows a row, or two islands that overlap all FAIL here."""
    lo, hi = me.TVA, me.TVA + me.TLEN
    bad = []
    seen = []
    for e in entries:
        tag = e.get('start', '?')
        try:
            s = int(str(e['start']), 16)
            n = int(e['bytes'])
        except (KeyError, TypeError, ValueError):
            bad.append('%s: start/bytes missing or unparsable' % tag)
            continue
        unres = str(e.get('status', '')) == ISLAND_UNRESOLVED
        if not isinstance(e.get('start'), str) or not re.match(r'^0x[0-9a-f]{8}$', str(e['start'])):
            bad.append('%s: start must be a lowercase 0x%08x string' % tag)
        if e.get('kind') not in ISLAND_KINDS:
            bad.append('%s: kind %r not in %s' % (tag, e.get('kind'), list(ISLAND_KINDS)))
        if str(e.get('status', '')) not in ISLAND_RESOLVED + (ISLAND_UNRESOLVED,):
            bad.append('%s: status %r not in %s' % (tag, e.get('status'),
                                                    list(ISLAND_RESOLVED) + [ISLAND_UNRESOLVED]))
        if not lo <= s or s + n > hi:
            bad.append('%s: span 0x%08x..0x%08x is outside .text 0x%08x..0x%08x'
                       % (tag, s, s + n, lo, hi))
            continue
        if n <= 0:
            bad.append('%s: bytes must be > 0' % tag)
            continue
        swallowed = [k for a, b, k in rows if a < s + n and s < b]
        if swallowed:
            bad.append('%s: 0x%08x..0x%08x SWALLOWS rowed extent %s -- an island must live in a '
                       'hole, otherwise the registry is claiming code bytes'
                       % (tag, s, s + n, swallowed[0]))
        for a, b, k2 in seen:
            if a < s + n and s < b:
                bad.append('%s: overlaps another island %s' % (tag, k2))
        seen.append((s, s + n, tag))
        owner = e.get('owner') or ''
        if owner and not any(k == owner for _s, _e, k in rows):
            bad.append('%s: owner %r is not a rowed ledger key' % (tag, owner))
        # UNTRIMMED-EXTENT RULE -- applies to UNRESOLVED entries too, which is the whole point: the
        # 5 k=-1 entries were unresolved, and every other extent rule sits below the `unres`
        # continue, so the old checker could not see this class at all. If the row before the hole
        # spells a table base exactly ONE dword past the recorded start, the recorded start is the
        # owner's code+pad dword and the extent is stale (measured 2026-10-18: 0x00408680
        # 0x004a4c3c 0x004b13bc 0x004b2148 0x004c3414). Fix it by re-emitting, never by hand.
        if e.get('kind') == 'jump_table' and n % 4 == 0:
            tb, _how = attested_base(pe, me, rows, _hole_before(rows, me, s)[0], s, n)
            if tb:
                bad.append('%s: UNTRIMMED by %d slot -- the row before the hole spells table base '
                           '0x%08x, so 0x%08x..0x%08x leads with the owner\'s code+alignment-pad and '
                           'not a slot. Re-run --emit; do not hand-edit.'
                           % (tag, (tb - s) // 4, tb, s, s + n))
        if unres:
            if not e.get('note'):
                bad.append('%s: status=unresolved must carry a note saying what is undecided' % tag)
            continue                                    # no extent claims to check
        if e.get('kind') == 'jump_table':
            if n % 4:
                bad.append('%s: a jump table is whole dwords, bytes=%d' % (tag, n))
                continue
            for p in range(s, s + n, 4):
                w = _dword(pe, me, p)
                if not (lo <= w < hi):
                    bad.append('%s: dword at 0x%08x is 0x%08x, NOT a .text address -- wrong start '
                               'or wrong length' % (tag, p, w))
                    break
            else:
                if not any(k == owner for _s, _e, k in rows):
                    bad.append('%s: no owner row' % tag)
                else:
                    o = [(a, b) for a, b, k in rows if k == owner][0]
                    bs = pe[me.TRO + (o[0] - me.TVA): me.TRO + (o[1] - me.TVA)]
                    if bs.find(s.to_bytes(4, 'little')) < 0:   # the ADDRESS, not the first entry
                        bad.append('%s: owner row %s (0x%08x..0x%08x) never spells the table address '
                                   '0x%08x as a dword -- MSVC emits `jmp [reg*4+disp]`, so a real '
                                   'table IS named by its owner. Wrong start, or wrong owner.'
                                   % (tag, owner, o[0], o[1], s))
                    outside = [p for p in range(s, s + n, 4)
                               if not (o[0] <= _dword(pe, me, p) < o[1])]
                    if outside:
                        bad.append('%s: %d target(s), first at 0x%08x -> 0x%08x, land OUTSIDE owner '
                                   'row 0x%08x..0x%08x (extent or owner is wrong)'
                                   % (tag, len(outside), outside[0], _dword(pe, me, outside[0]),
                                      o[0], o[1]))
        elif e.get('kind') == 'lut':
            if n < LUT_MIN:
                bad.append('%s: a LUT run must be >= %d bytes' % (tag, LUT_MIN))
            bs = pe[me.TRO + (s - me.TVA): me.TRO + (s + n - me.TVA)]
            over = [i for i, b in enumerate(bs) if b > LUT_MAX_BYTE]
            if over:
                bad.append('%s: byte %d (0x%08x) is 0x%02x > 0x%02x -- the run is too long'
                           % (tag, over[0], s + over[0], bs[over[0]], LUT_MAX_BYTE))
            if not any(bs):
                bad.append('%s: all-zero run is padding, not a LUT' % tag)
    return not bad, bad


def _align_up4(x):
    """Next multiple of 4 at or after x. MSVC emits switch tables 4-byte-ALIGNED IN THE IMAGE, so
    an extent that ends on an odd address (odd-length code + 1..3 pad) has its table at
    end+1..end+3, and `me._jump_table` dword-striding from the raw end walks straight past it.
    Measured 2026-10-18: that cost the --convention `after` arm 95 rows (60 IDENTIFIED /
    19 REIMPLEMENTED / 16 DONE). Rounding the anchor up is TIGHTER than trying all four byte
    offsets -- it only ever reads image-aligned dwords -- and loses nothing: all-four-offsets
    gives the identical census (130 after / 21 DONE under --run 4), so the strictness cost of
    choosing it is 0 rows.
    """
    return (x + 3) & ~3


def after_table(pe, me, a, n, run=4, window=0x20):
    """Alignment-INDEPENDENT 'table starts just after the extent' probe: same predicate as
    `me._jump_table`, anchored at the image-aligned address at or past the extent end.
    """
    return me._jump_table(pe, _align_up4(a + n), window, run=run)


def _byte_index_table(pe, me, lo, hi, run=4, lut_min=LUT_MIN):
    """Find an MSVC switch BYTE index table starting inside [lo, hi), or None.

    Same predicate as scan_islands' kind=lut (see the comment there): >= `lut_min` consecutive
    bytes all <= LUT_MAX_BYTE, at least one non-zero, beginning EXACTLY at the end of a dword
    pointer run of >= `run` slots. Contiguity is the whole predicate -- a low-byte run anywhere
    else is indistinguishable from ordinary code bytes (x86 is full of `00 00 00` + small
    opcodes), which is why scanning for low bytes alone proposes code, not tables.
    The owning dword table may start before `lo`; the BYTE table must start inside the window.
    """
    lo_t, hi_t = me.TVA, me.TVA + me.TLEN

    def lut_at(u):
        c = 0
        while u + c < hi and pe[me.TRO + (u + c - me.TVA)] <= LUT_MAX_BYTE:
            c += 1
        if c >= lut_min and any(pe[me.TRO + (u + k - me.TVA)] for k in range(c)):
            return u, c
        return None

    a4 = lo - (lo % 4)
    if a4 >= lo:                                # a table that ENDS at lo still owns the bytes after it
        p = a4 - 4
        while p >= lo_t and lo_t <= _dword(pe, me, p) < hi_t:
            p -= 4
        if a4 - p - 4 >= run * 4:
            r = lut_at(a4)
            if r:
                return r
    q = a4
    while q + 4 <= hi:
        n = _ptr_run_len(pe, me, q, hi, lo_t, hi_t)
        if n >= run:
            r = lut_at(q + 4 * n)
            if r and lo <= r[0] < hi:
                return r
            q += 4 * n
        else:
            q += 4
    return None


def byte_arm_control(pe, me, run, lut_min):
    """NON-VACUITY control for the byte arms: every RESOLVED kind=lut island in the registry is a
    hand-checked (owner, byte-table) pair, so the predicate must re-detect all of them at their
    recorded addresses. Returns (ok, total); total 0 means the control could not run.
    """
    if not os.path.exists(ISLANDS):
        return 0, 0
    ents = json.loads(open(ISLANDS, 'rb').read().decode('utf-8-sig')).get('islands') or []
    ok = total = 0
    for e in ents:
        if e.get('kind') != 'lut' or not e.get('owner') or str(e.get('status', '')) not in ISLAND_RESOLVED:
            continue
        s = int(e['start'], 16)
        total += 1
        r = _byte_index_table(pe, me, s, s + int(e['bytes']), run=run, lut_min=lut_min)
        if r and r[0] == s:
            ok += 1
    return ok, total


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--run', type=int, default=4)
    ap.add_argument('--show', type=int, default=40)
    ap.add_argument('--convention', action='store_true',
                    help='report the two populations by state -- which convention each row uses')
    ap.add_argument('--emit', nargs='?', const=ISLANDS, default=None, metavar='PATH',
                    help='alignment-independent hole scan; write the island registry JSON '
                         '(default %s). Overwrites, so it is opt-in.' % ISLANDS)
    ap.add_argument('--verify-islands', nargs='?', const=ISLANDS, default=None, metavar='PATH',
                    help='validate an island registry against the image + ledger; exit 1 on any '
                         'bad entry (missing file -> exit 1, it proves nothing)')
    ap.add_argument('--islands', default=ISLANDS, help='registry path used by --verify-islands '
                                                        'and reported by the summary')
    ap.add_argument('--min-hole', type=int, default=MIN_HOLE, help='smallest hole to scan')
    ap.add_argument('--lut-min', type=int, default=LUT_MIN, help='smallest low-byte LUT run')
    args = ap.parse_args()

    spec = importlib.util.spec_from_file_location('measure_extent',
                                                  os.path.join(HERE, 'measure_extent.py'))
    me = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(me)
    pe = open(PE, 'rb').read()

    pos = me._jump_table(pe, 0x004b86f0, 0x93b, run=args.run)
    neg = me._jump_table(pe, 0x004b86f0, 0x80d, run=args.run)
    assert pos, 'POSITIVE CONTROL FAILED: the known t992 overshoot span was not flagged'
    assert not neg, 'NEGATIVE CONTROL FAILED: the corrected 0x80d extent was flagged'
    out('controls PASS -- known-bad span flagged at 0x%08x (%d ptrs); corrected span clean'
        % (pos[0], pos[1]))

    st = json.loads(open(LEDGER, 'rb').read().decode('latin-1'))['functions']
    irows = island_rows(st, me)

    if args.verify_islands:
        path = args.verify_islands
        if not os.path.exists(path):
            out('NO REGISTRY at %s -- nothing to verify. That is a FAIL: a checker with no '
                'entries cannot fail, so it proves nothing.' % path)
            return 1
        reg = json.loads(open(path, 'rb').read().decode('utf-8-sig'))
        ents = reg.get('islands')
        if not isinstance(ents, list) or not ents:
            out('NO ISLANDS in %s -- VACUOUS: the check cannot fail.' % path)
            return 1
        ok, bad = verify_islands(pe, me, irows, ents)
        res = [e for e in ents if str(e.get('status', '')) in ISLAND_RESOLVED]
        unres = [e for e in ents if str(e.get('status', '')) == ISLAND_UNRESOLVED]
        out('verified %d entries (%d resolved / %d unresolved) from %s'
            % (len(ents), len(res), len(unres), path))
        out('resolved extent bytes: %d  (jump_table %d B / lut %d B)'
            % (sum(e['bytes'] for e in res),
               sum(e['bytes'] for e in res if e['kind'] == 'jump_table'),
               sum(e['bytes'] for e in res if e['kind'] == 'lut')))
        for m in bad:
            out('  BAD %s' % m)
        # ISLAND INVARIANT -- the "evidence, never a gate" proof, asserted here once so no
        # consumer has to be trusted with it: every RESOLVED island must sit in an UNROWED hole.
        # If an island ever overlapped a row, a consumer could rename a claim, which is the one
        # thing that could move a verdict. Overlap is reported above as SWALLOWS.
        merged = _merge([(a, b) for a, b, _k in irows])
        cover = 0
        for lo_, hi_ in ((int(e['start'], 16), int(e['start'], 16) + e['bytes']) for e in res):
            for a, b in merged:
                if min(hi_, b) > max(lo_, a):
                    cover += min(hi_, b) - max(lo_, a)
        out('resolved island bytes that land in a ROWED (not hole) region: %d -- must be 0' % cover)
        if ok and cover == 0:
            out('ISLANDS OK: every entry is in-image, in-hole, kind-consistent and owner-consistent.')
            out('NOT A GATE: this registry can only ever make bytes UNCLAIMABLE. Adding an entry '
                'cannot make a golden, a byte verdict or a match PASS.')
            return 0
        out('ISLANDS BAD: %d problem(s). Fix the registry; do NOT widen the checker.' % len(bad))
        return 1

    if args.emit:
        ents = scan_islands(pe, me, irows, run=args.run, min_hole=args.min_hole,
                            lut_min=args.lut_min)
        res = [e for e in ents if e['status'] in ISLAND_RESOLVED]
        out('scanned %d rowed extents / %d unrowed holes >= %d bytes'
            % (len(irows), len(island_holes(irows, me, args.min_hole)), args.min_hole))
        out('candidates: %d (%d B table) of which resolved %d (%d B), unresolved %d (%d B)'
            % (len(ents), sum(e['bytes'] for e in ents), len(res),
               sum(e['bytes'] for e in res), len(ents) - len(res),
               sum(e['bytes'] for e in ents) - sum(e['bytes'] for e in res)))
        out('kinds: %s' % sorted({k: sum(1 for e in ents if e['kind'] == k)
                                  for k in ISLAND_KINDS}.items()))
        doc = {'_README': (
            'In-.text DATA ISLANDS (jump tables, LUTs) -- a range REGISTRY, not ledger rows and '
            'NOT a gate. Design + measurements: docs/evidence/_audit/text-data-islands-2026-10-18.md. '
            'Each entry is a byte range inside an UNROWED .text hole: start (VA string), bytes, kind '
            '(jump_table|lut|pad), owner (the ledger row whose switch this table belongs to, empty if '
            'undecided), status (measured|verified = extent recorded and checkable; unresolved = a '
            'CANDIDATE MARKER ONLY, its extent is NOT trusted and consumers must ignore its bytes), '
            'evidence (what was measured), note (what is undecided). Consumers: tools/gap_map.py stops '
            'printing a recorded island as an unexplained hole; tools/check_staged_sizes.py refuses to '
            'stage a row that swallows one; tools/coverage_dashboard.py reports their bytes OUTSIDE the '
            'unowned pool. Regenerate candidates with tools/audit_jump_tables.py --emit, hand-check, '
            'then ALWAYS run tools/audit_jump_tables.py --verify-islands. Adding an entry can make '
            'bytes unclaimable; it can NEVER make a golden, a byte verdict or a match PASS.'),
            'generated': {'tool': 'tools/audit_jump_tables.py --emit',
                          'run': args.run, 'min_hole': args.min_hole, 'lut_min': args.lut_min,
                          'rows_scanned': len(irows), 'ledger': os.path.basename(LEDGER),
                          'image': os.path.basename(PE)},
            'islands': ents}
        with io.open(args.emit, 'w', encoding='utf-8', newline='\n') as f:
            f.write(json.dumps(doc, indent=1) + '\n')
        out('wrote %s -- PROPOSAL, spot-check before it is treated as record' % args.emit)
        return 0

    def ka(k):
        m = re.match(r'^(?:0x)?([0-9A-Fa-f]+)', k.split('#')[0])
        return int(m.group(1), 16) if m else None

    hits, scanned = [], 0
    for k, v in st.items():
        a = ka(k)
        m = SIZE.match((v.get('pc_size') or '').strip())
        if a is None or not m:
            continue
        n = int(m.group(1), 16)
        if not n or not (me.TVA <= a and a + n <= me.TVA + me.TLEN):
            continue
        scanned += 1
        jt = me._jump_table(pe, a, n, run=args.run)
        if jt:
            hits.append((a, n, jt, v))

    if args.convention:
        ok, total = byte_arm_control(pe, me, args.run, args.lut_min)
        if total:
            assert ok == total, ('BYTE-ARM CONTROL FAILED: only %d/%d registry LUTs re-detected'
                                 % (ok, total))
            out('byte-arm control PASS -- %d/%d resolved registry LUTs re-detected' % (ok, total))
        else:
            out('byte-arm control UNVERIFIABLE -- no resolved LUT in %s: the two BYTE arms below '
                'are unchecked and must not be quoted' % ISLANDS)
        inside, after, binside, bafter = {}, {}, {}, {}
        for k, v in st.items():
            a = ka(k)
            m = SIZE.match((v.get('pc_size') or '').strip())
            if a is None or not m:
                continue
            n = int(m.group(1), 16)
            if not n or not (me.TVA <= a and a + n <= me.TVA + me.TLEN - 0x40):
                continue
            s = v.get('state')
            if me._jump_table(pe, a, n, run=args.run):
                inside[s] = inside.get(s, 0) + 1
            elif after_table(pe, me, a, n, run=args.run):
                after[s] = after.get(s, 0) + 1
            elif _byte_index_table(pe, me, a, a + n, run=args.run, lut_min=args.lut_min):
                binside[s] = binside.get(s, 0) + 1
            elif _byte_index_table(pe, me, _align_up4(a + n), _align_up4(a + n) + 0x20,
                                   run=args.run, lut_min=args.lut_min):
                bafter[s] = bafter.get(s, 0) + 1
        out('\nCONVENTION, by state:')
        out('   extent CONTAINS its trailing table : %s' % sorted(inside.items(), key=lambda x: -x[1]))
        out('   table starts JUST AFTER the extent : %s' % sorted(after.items(), key=lambda x: -x[1]))
        out('   BYTE index table INSIDE the extent : %s' % sorted(binside.items(), key=lambda x: -x[1]))
        out('   BYTE index table JUST AFTER        : %s' % sorted(bafter.items(), key=lambda x: -x[1]))
        out('   DONE rows are gate-verified against an OG slice, so they are AUTHORITATIVE: '
            '%d exclude the table, %d include it.' % (after.get('DONE', 0), inside.get('DONE', 0)))
        out('   LOWER BOUND: all four arms need the table to be THERE -- a switch whose entries do '
            'not point into .text, or a switch with no table at all, is invisible to every arm.')
        return 0

    out('\nscanned %d rowed extents; %d contain a run of >= %d consecutive .text pointers'
        % (scanned, len(hits), args.run))
    by = {}
    for _a, _n, _jt, v in hits:
        by[v.get('state')] = by.get(v.get('state'), 0) + 1
    out('by state: %s' % (sorted(by.items(), key=lambda x: -x[1]) or 'none'))
    if by.get('DONE'):
        out('NOTE: a DONE row\'s size was validated by the byte matcher against the OG slice, so a '
            'DONE hit is far more likely a genuine in-body pointer array than an overshoot. Read '
            'those before doubting them.')

    out('')
    for a, n, jt, v in sorted(hits, key=lambda x: -x[2][1])[:args.show]:
        out('0x%08x +0x%-5x %-9s table@0x%08x x%-3d tail=0x%-4x  %-40s %s'
            % (a, n, v.get('state'), jt[0], jt[1], a + n - jt[0],
               (v.get('ps2_name') or '?')[:40], os.path.basename(v.get('src') or '')))
    out('\nNOT A VERDICT. Each hit needs its real terminator read in Ghidra. `tail` is how many '
        'bytes of the recorded extent sit at or past the suspected table start -- a large tail on '
        'an IDENTIFIED row is the t992 shape exactly.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
