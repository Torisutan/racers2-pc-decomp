# -*- coding: utf-8 -*-
"""THE SHARED-HEADER CONSTANT FAMILY: owner knowable, name measured absent. (t1119/t1120)

WHAT THE FAMILY IS
------------------
Sixty-seven compilands include a header that defines a handful of file-scope `const float`s.
MSVC6 cannot fold a `const float` initialised from another `const float`, so each compiland
gets a PRIVATE copy plus a CRT dynamic-initializer body; EE-gcc folds them all away, so
LR2.MAP names none of them.  The shapes, all reached from the table at 0x0053d004:

    fld <PI> / fadd st,st / fstp <D> / ret          2*PI          (0xf bytes)
    fld <1.0f> / fdiv <K> / fstp <D> / ret          1.0f / K      (0x13 bytes)
    fld <0.8f> / fmul <3.0f> / fsub <0.8f> / ...    0.8f*3-0.8f   (0x19 bytes)

`MF_IntoRunBlend` is the one member the oracle DOES name (it is `1.0f/0.5f`, and it is `.sbss`
rather than folded) -- see tools/mf_intorunblend.py.  The rest have no names at all.

=> THE OWNER IS KNOWABLE AND THE NAME IS NOT.  A row for one of these records the VALUE and
   the COMPILAND, and invents nothing.

⛔ THE OWNER: run-internal attribution (t1112).  ITS CONTROL WAS 13 agree / 0 wrong AGAINST
FOURTEEN BODIES, and this docstring quoted that as settled for 27 ticks.  Re-controlled at full
scale by tools/audit_run_attribution.py (t1139): **49 agree / 2 REFUTED over the 51 runs holding
two or more independently-attributed rows -- about 96%, not 100%.**  The failure mode is named:
a one-body `.obj`, almost always a `cRegisterX` registration constructor, glued to a neighbour
by the 0x40 threshold.  28 runs hold such a ctor beside other bodies, carrying 45 rows whose
owner came from the rule.  The 952 table
bodies cluster into runs contiguous in `.text` to within 0x40 bytes, one `.obj` each, and a
run whose rowed rows all name one compiland names every body in it.  t1110-t1118 named the
`NoName` and `MF_IntoRunBlend` of all 67 compilands, which is what made the runs identifiable.

⛔ THE ABSENCE OF A NAME IS MEASURED, NOT ASSERTED
--------------------------------------------------
t1111-t1118 found NINETEEN rows claiming "no oracle symbol" for an object LR2.MAP names.  So
for a 4-byte float destination this tool requires the compiland to own NO free 4-byte dynamic
object (`.bss`/`.sbss`/`.rodata`, the sections ps2_object_section.py marks dynamic) that no
other row already accounts for.  Where a candidate exists, the body is NOT banked.

⛔ And an `owner` string is only a compiland if LR2.MAP names it.  One row's owner reads
"region unmapped; caller is Sound Engine.cpp" -- a note in a field tools now join on.

⛔⛔ WHAT "FREE" MEANS, AND THE TEN TICKS THIS TOOL GOT IT WRONG (t1137)
-----------------------------------------------------------------------
The free list above USED to test `name not in (ps2_name + evidence)`.  That counts a MENTION as
a CLAIM: t1121 (ps2_object_regclass.py) and t1122 (ps2_sinit_fpu.py) write candidate names into
`evidence` PRECISELY TO RECORD THAT THEY WERE ELIMINATED, so every eliminated object silently
vanished from the free list and a blocked compiland looked clean.

⭐ **A CLAIM LIVES IN `ps2_name` AND NOWHERE ELSE.**  t1127 found this and fixed it in
audit_measured_absence.py -- and NOT here, so this tool published an inflated BANKABLE for ten
ticks and three separate later ticks queued it as work.  Corrected at t1137 (BANKABLE 4 -> 3,
blocked 6 -> 7), together with t1127's other rule: `Name$n` beside a 1-byte `init$n+1` guard is
a FUNCTION-LOCAL static, initialised lazily on first call, never from the file-scope table.
⚠ A fix is not a fix until it has been re-run across every tool asking the same question.

⚠ t1127 also REWORDED 44 rows, and that rewording has now defeated a selector in THREE tools --
including this one's `--control`, which silently selected 116 of the 119 t1119 rows and still
said PASS.  A ROW'S PROSE IS AN INTERFACE.

⛔⛔ THE NAME "SHARED-HEADER CONSTANT" IS WRONG FOR HALF THE FAMILY (t1138)
--------------------------------------------------------------------------
The premise above -- "sixty-seven compilands include a header, each gets a private copy" -- was
never measured against the membership set it names.  It is now, by intersecting the family's
compilands with the trio owners:

    `1.0f/0.25`   62 of the 69 compilands carrying one ARE includers   -> header-specific
    `2*PI`       132 of the 194 compilands carrying one are NOT        -> NOT header-specific

⭐ So `2*PI` is a generic idiom (`const float TwoPi = Pi + Pi;` in any file), not this header's
constant.  **106 of the 222 banked rows sat in a non-includer compiland** and carried a
provenance sentence that cannot be true.  Corrected at t1138 -- by APPENDING a clause, never by
rewording, because rewording is what broke three tools after t1127.

⚠ What was wrong was only the STORY.  The value, the compiland (run-internal attribution) and
the measured absence of an oracle name were unaffected in all 106.  ⭐ A premise repeated in
every row of a family is not evidence; it is one claim copied 222 times, and it had never been
checked against the one set that could falsify it.

⭐ `--values` (t1138): eliminate a blocking candidate by READING ITS VALUE from the PS2 image.
`.rodata`/`.sdata`/`.data` are inside filesz and carry real bytes; `.bss`/`.sbss` are past it and
`Elf.rd()` FABRICATES zeros there, so the mode proves in-file status first and reports an `.sbss`
candidate as UNREADABLE rather than as 0.  ⛔ And a value match is NOT an identification when the
family itself emits that value 105 times -- see the m_ShockFireTime note the mode prints.

🏁 THE FAMILY WAS DRAINED AT t1137: 392 bodies, 313 with a compiland, 321 rowed, **BANKABLE 0**.
t1138 then unblocked three of the seven by value (CinematicCamera.cpp 0x0045b8a0, Weapon
CorkScrew.cpp 0x00483540 and 0x004835b0), leaving FOUR.
The remaining BLOCKED bodies each sit in a compiland owning a named, unclaimed 4-byte candidate
(CinematicCamera.cpp MAX_DISTANCE_TO_CAMERA; Material Animators.cpp NumShieldLinks /
NumTankTrackLinks; Weapon CorkScrew.cpp m_CorkBuildTime / m_CorkFireTime; Weapon Shockwave.cpp
m_ShockBuildTime / m_ShockFireTime).  ⭐ Unblocking one means MEASURING that candidate's
`__sinit_` value (ps2_sinit_fpu.py) and showing it is not 2*PI -- a separate tick, not this one.

⛔⛔ "DRAINED" IS A STATE, NOT AN ACHIEVEMENT -- BANKABLE WENT BACK UP AND WAS DRAINED AGAIN.
The t1137 line above says BANKABLE 0 and reads like a closed vein.  It is not: BANKABLE counts
bodies whose COMPILAND IS KNOWN, and every tick that rows a neighbour attributes more runs, so
the number RISES on its own.  t1209-t1211 rowed four bodies in two newly-found data-only TUs and
BANKABLE went 0 -> 7.  t1212 drained it again: **392 bodies, 315 with a compiland, 337 rowed,
BANKABLE 0, BLOCKED 5** (Material Animators.cpp 0x0045e020 + 0x0045e070, Script Trigger
Manager.cpp 0x0047e140, Weapon Shockwave.cpp 0x00489a90, Visualization Objects Internal.cpp
0x00501dc0).  **77 bodies still have NO compiland at all**, and each of those is a future
BANKABLE.  So: re-run this tool after any tick that rows an initializer; do not read a past
"BANKABLE 0" as "nothing to do here".

⛔⛔ t1213: THE `blocked` SCREEN ASKS A **SECTION** QUESTION AND READS THE ANSWER AS AN
**INITIALISATION** QUESTION.  `free4` flags a named 4-byte oracle object in `.bss`/`.sbss`/
`.rodata` as a rival for the destination.  But `.sbss` is UNINITIALISED storage: a mutable counter
lives there precisely BECAUSE nothing initialises it.  t1213 located all four rivals behind the
blocked bodies and not one could ever have been a load-time float store:
    NumShieldLinks      PC 0x00570c20  counter, inc'd in AddToShieldAnimator 0x0045e930   (7 refs)
    NumTankTrackLinks   PC 0x00570c2c  counter, inc'd in AddToTankTrackAnimator 0x0045edf0 (7 refs)
    cTriggerManager::m_pInstance  PC 0x00572d08  singleton pointer, written by `new`      (8 refs)
    cWeaponShockwave::m_ShockBuildTime / ::m_ShockFireTime  FOLDED INTO .rdata 0x00533aac /
        0x00533ab0 (3.0f / 4.0f), read by GetTotalWeaponEffectTime 0x00489b50 -- nothing dynamic
        can write .rdata at all.
BLOCKED 5 -> 1 at t1213; only 0x00501dc0 (Visualization Objects Internal.cpp) is left, and its
three rivals could not be located on the PC.  ⚠ Do NOT "fix" free4 by dropping .sbss: the screen
being over-eager is the safe direction.  Just expect a blocked body to be UNBLOCKABLE by reading.

✅ A CHEAP CORROBORATOR, MEASURED WITH ITS CONTROL (t1213).  A shared-header constant is a
compiler-private `const float` copy, so MSVC folds the VALUE into every use site and NOTHING READS
THE CELL.  Counting absolute .text references to the destination: of 229 already-rowed bodies,
**220 have exactly ONE** (their own initializer); 5 have 2, 3 have 3, 1 has 5.  The named globals
above have 7, 7 and 8.  ⚠ ~4% of the family breaks it, so it is a PRIOR, never load-bearing --
the ADDRESS argument is.

⭐⭐ t1212, THE METHOD FOR A BLOCKED BODY -- AND IT BEATS MEASURING THE PS2 VALUE.
`Accelerator$1646` (.sbss, 4 bytes, Platform Specific Accelerator.cpp) is filtered out here by the
t1127 function-local-static rule.  That is a CATEGORICAL filter, so t1212 went and measured the one
case it was protecting: `GetPlatformSpecificAccelerator()` at PC 0x004f5d60 reads its guard with
`mov cl,[0x006e4e80]`, stores the vptr with `mov dword [0x006e4e88],...` and returns
`mov eax,0x006e4e88`.  So init$1648 is at PC 0x006e4e80 and Accelerator$1646 at PC 0x006e4e88 --
and the 2*PI body writes 0x006e4e84, STRICTLY BETWEEN THEM.  ✅ **Read the candidate's PC ADDRESS
out of its consumer and compare it with the body's destination.**  That refutes a rival by
measurement instead of by category, and it needs no PS2 value at all.

  python tools/header_constants.py                 # census + what is bankable
  python tools/header_constants.py --control
"""
import argparse
import bisect
import collections
import json
import os
import re
import struct
import sys
import ledger_vendor as LV   # row-state + ledger key-spelling resolver (stdlib-only)

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PE = os.path.join(REPO, 'docs', 'reference', 'LR2', 'LEGO Racers 2.exe')
LEDGER = os.path.join(REPO, 'docs', 'evidence', '_audit', 'status.json')
MAP = os.path.join(REPO, 'docs', 'reference', 'LR2.MAP')

TLO, THI = 0x0053d004, 0x0053dee4
DYN = ('.bss', '.sbss', '.rodata')
TRIO = ('NoName', 'MF_IntoRunTime', 'MF_IntoRunBlend')
PI = 3.1415927410125732
LAY = re.compile(r'^\s*([0-9A-F]{8})\s+([0-9A-F]{8})\s+(\.\S+)\s+(.*?)\s*\(([^()]*?)\s*\)\s*$')
OWN_P = re.compile(r'\(([^()]*\.cpp)\)\s*$')
OWN_B = re.compile(r'^([^()]*\.cpp)\s*$')
EST = re.compile(r'ESTABLISHED t\d+ = ([^\]]+?)\]')


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def sections(pe):
    ph = struct.unpack_from('<I', pe, 0x3C)[0]
    n = struct.unpack_from('<H', pe, ph + 6)[0]
    osz = struct.unpack_from('<H', pe, ph + 20)[0]
    s = []
    for i in range(n):
        o = ph + 24 + osz + i * 40
        nm = pe[o:o + 8].rstrip(b'\x00').decode('latin-1')
        vsz, va, rsz, ro = struct.unpack_from('<IIII', pe, o + 8)
        s.append((nm, 0x00400000 + va, vsz, ro, rsz))
    return s


def analyse(ledger):
    pe = open(PE, 'rb').read()
    secs = sections(pe)

    def rd(va, k):
        for nm, base, vsz, ro, rsz in secs:
            if base <= va < base + max(vsz, rsz):
                off = ro + (va - base)
                r = pe[off:off + k]
                return r + b'\x00' * (k - len(r))
        return b'\x00' * k

    def f32(va):
        return struct.unpack('<f', rd(va, 4))[0]

    objs = collections.defaultdict(list)
    real = set()
    for line in open(MAP, encoding='latin-1'):
        m = LAY.match(line.rstrip('\n'))
        if not m:
            continue
        addr, size, sect, name, comp = m.groups()
        name, comp = name.strip(), comp.strip()
        real.add(comp)
        if sect in DYN and not name.startswith('@'):
            objs[comp].append((name, sect, int(addr, 16), int(size, 16)))
    canon = {c.lower(): c for c in real}

    def comp_of(o):
        m = OWN_P.search(o or '') or OWN_B.match(o or '')
        if not m:
            return None
        return canon.get(m.group(1).strip().lower())

    st = json.loads(open(ledger, 'rb').read().decode('latin-1'))['functions']
    rowmap, rowtext = {}, {}
    for k, v in st.items():
        try:
            a = int(k.split('#')[0], 16)
        except ValueError:
            continue
        nm = v.get('ps2_name') or ''
        c = comp_of(v.get('owner'))
        if not c:
            m = EST.search(nm)
            if m:
                c = canon.get(m.group(1).strip().lower())
        rowmap[a] = c
        rowtext[a] = nm + ' ' + (v.get('evidence') or '')
    raddr = sorted(rowmap)

    allb = []
    for a in range(TLO, THI, 4):
        w = struct.unpack('<I', rd(a, 4))[0]
        if not w:
            continue
        b = rd(w, 5)
        t = w + 5 + struct.unpack('<i', b[1:5])[0] if b[0] in (0xE8, 0xE9) else w
        allb.append((min(w, t), max(w, t), t))
    allb.sort()
    runs, cur = [], [allb[0]]
    for lo, hi, t in allb[1:]:
        if lo - cur[-1][1] <= 0x40:
            cur.append((lo, hi, t))
        else:
            runs.append(cur)
            cur = [(lo, hi, t)]
    runs.append(cur)

    # ⭐ t1137: the ONLY field that means "this row IS that object".
    claimed_strict = ' || '.join((v.get('ps2_name') or '') for v in st.values())
    text_by_comp = collections.defaultdict(list)
    for a in raddr:
        if rowmap.get(a):
            text_by_comp[rowmap[a]].append(rowtext[a])

    fam = []                       # (body, kind, value, dest, src, comp, rowed, free4)
    for r in runs:
        lo, hi = r[0][0], r[-1][1] + 0x20
        cs = set(rowmap[a] for a in raddr[bisect.bisect_left(raddr, lo):
                                          bisect.bisect_right(raddr, hi)] if rowmap.get(a))
        c = list(cs)[0] if len(cs) == 1 else None
        for _l, _h, t in r:
            d = rd(t, 24)
            kind = val = dest = src = None
            if d[0:2] == b'\xd9\x05' and d[6:8] == b'\xdc\xc0' and d[8:10] == b'\xd9\x1d':
                src = struct.unpack_from('<I', d, 2)[0]
                dest = struct.unpack_from('<I', d, 10)[0]
                if abs(f32(src) - PI) < 1e-6:
                    kind, val = '2*PI', 2 * PI
            elif (d[0:2] == b'\xd9\x05' and d[6] == 0xD8 and d[7] == 0x35
                  and d[12:14] == b'\xd9\x1d' and d[18] == 0xC3):
                src = struct.unpack_from('<I', d, 2)[0]
                k2 = struct.unpack_from('<I', d, 8)[0]
                dest = struct.unpack_from('<I', d, 14)[0]
                dv = f32(k2)
                if abs(f32(src) - 1.0) < 1e-9 and dv not in (0.5, 0.0):
                    kind, val, src = '1.0f/%g' % dv, 1.0 / dv, k2
            if not kind:
                continue
            # ⛔⛔ t1137: this used to test `o[0] not in (ps2_name + evidence)`, which counts a
            # MENTION as a CLAIM -- t1121 and t1122 write candidate names into evidence precisely
            # to record that they were ELIMINATED, so those objects vanished from the free list.
            # t1127 found and fixed that in audit_measured_absence.py and did NOT fix it here, so
            # this tool kept reporting an inflated BANKABLE for ten ticks.  A claim lives in
            # ps2_name and nowhere else.
            # ⭐ And `Name$n` beside a 1-byte `init$n+1` guard is a FUNCTION-LOCAL static (t1127):
            # initialised lazily on first call, never from the file-scope CRT table.
            gnums = set(o[0][5:] for o in objs.get(c, [])
                        if o[0].startswith('init$') and o[3] == 1) if c else set()

            def _local(nm):
                mm = re.search(r'\$(\d+)$', nm)
                return bool(mm) and any(g.isdigit() and 0 < int(g) - int(mm.group(1)) <= 2
                                        for g in gnums)

            free4 = [o[0] for o in objs.get(c, []) if c and o[0] not in TRIO and o[3] == 4
                     and o[0] not in claimed_strict and not _local(o[0])]
            fam.append((t, kind, val, dest, src, c, t in rowmap and rowmap[t] is not None
                        or LV.ledger_has(st, t), free4))
    return fam, st


def includers():
    """The 67 compilands owning the whole trio -- i.e. the ones that DO include the header."""
    byname = collections.defaultdict(set)
    for line in open(MAP, encoding='latin-1'):
        m = LAY.match(line.rstrip('\n'))
        if m and m.group(3) not in ('.text', '.init', '.ctor', '.dtor'):
            byname[m.group(4).strip()].add(m.group(5).strip())
    return byname['NoName'] & byname['MF_IntoRunTime'] & byname['MF_IntoRunBlend']


def values(fam, st):
    """⭐ t1138: eliminate a blocking candidate by READING ITS VALUE out of the PS2 image.

    ⛔ ps2_sinit_fpu.Elf.rd() returns zeros when the address is past the segment filesz, so
    in-file status is proved FIRST and a `.bss`/`.sbss` candidate is reported UNREADABLE rather
    than as a zero.
    """
    sys.path.insert(0, HERE)
    import ps2_sinit_fpu as S
    elf = S.Elf()
    _sinit, objs = S.layout()          # objs[compiland] = [(name, section, addr, size), ...]

    def infile(a):
        return any(va <= a < va + fs for va, _o, fs, _m in elf.segs)

    blocked = [f for f in fam if f[5] and not LV.ledger_has(st, f[0]) and f[7]]
    out('blocked bodies, and the VALUE of each blocking candidate (t1138): %d' % len(blocked))
    for t, kind, val, dest, src, comp, _r, free4 in sorted(blocked):
        out('  body 0x%08x %-11s -> %-11.9g  %s' % (t, kind, val, comp))
        for nm in free4:
            rec = [o for o in objs.get(comp, []) if o[0] == nm][0]
            a, sec = rec[2], rec[1]
            if not infile(a):
                out('     %-42s %-8s 0x%08x  UNREADABLE (past filesz: no image content)'
                    % (nm, sec, a))
                continue
            rw = struct.unpack('<I', elf.rd(a, 4))[0]
            fv = struct.unpack('<f', struct.pack('<I', rw))[0]
            same = abs(fv - val) < 1e-6
            out('     %-42s %-8s 0x%08x  0x%08x = %-11.9g %s'
                % (nm, sec, a, rw, fv,
                   'MATCHES the body -- NOT eliminated' if same else 'differs -> ELIMINATED'))
    out('')
    out('⛔ A VALUE MATCH IS NOT AN IDENTIFICATION WHEN THE FAMILY ITSELF EMITS THAT VALUE.')
    out('   cWeaponShockwave::m_ShockFireTime reads 4.0f and the body emits 1.0f/0.25 = 4.0f,')
    out('   but 105 of 392 family bodies emit exactly 4.0f, and the sibling Weapon CorkScrew.cpp')
    out('   has the SAME 4.0f body with both its own constants (4.5f, 0.0f) eliminated by value.')
    out('   So the 4.0f is the constant every includer gets, and the match is a coincidence.')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--values', action='store_true')
    ap.add_argument('--ledger', default=LEDGER)
    args = ap.parse_args()
    fam, st = analyse(args.ledger)

    if args.values:
        values(fam, st)
        return 0

    hist = collections.Counter(f[1] for f in fam)
    out('shared-header constant bodies found in the CRT table: %d' % len(fam))
    for k, n in hist.most_common(8):
        out('   %-14s %4d' % (k, n))
    known = [f for f in fam if f[5]]
    rowed = [f for f in fam if LV.ledger_has(st, f[0])]
    out('  with a compiland (run-internal attribution) : %d' % len(known))
    out('  already rowed                               : %d' % len(rowed))
    bankable = [f for f in known if not LV.ledger_has(st, f[0]) and not f[7]]
    blocked = [f for f in known if not LV.ledger_has(st, f[0]) and f[7]]
    out('  BANKABLE (compiland known, no free 4-byte oracle object): %d' % len(bankable))
    out('  blocked -- the compiland HAS a free 4-byte candidate    : %d' % len(blocked))
    by = collections.Counter(f[1] for f in bankable)
    for k, n in by.most_common():
        out('       %-14s %4d' % (k, n))
    # ⛔⛔ t1214: this line used to print `f[7][:3]` -- a DISPLAY CAP on the rival list.  The one
    # body still blocked has FIFTEEN free candidates and the report showed three, so t1213 wrote an
    # incomplete rival set into its log.  A listing is not a population: print them ALL, with the
    # count, and never make a caller infer the set from the display.
    for f in blocked[:6]:
        out('       blocked 0x%08x %-12s %-26s %d candidate(s): %s'
            % (f[0], f[1], f[5], len(f[7]), ', '.join(f[7])))

    # ⛔ t1138: is each shape actually the SHARED HEADER's constant?  Measure, do not repeat.
    inc = includers()
    out('')
    out('  is the shape header-specific? (includer = owns the whole trio; %d compilands)'
        % len(inc))
    for kind in ('2*PI', '1.0f/0.25'):
        cs = set(f[5] for f in fam if f[1] == kind and f[5])
        n = len([c for c in cs if c in inc])
        out('    %-11s carried by %3d compilands, %3d of them includers (%3d NOT)  %s'
            % (kind, len(cs), n, len(cs) - n,
               'HEADER-SPECIFIC' if n > 2 * (len(cs) - n) else 'NOT header-specific'))

    if args.control:
        out('')
        out('CONTROLS (t1120)')
        p1 = len(fam) > 250 and hist['2*PI'] > 100
        out('  family census finds >250 bodies, >100 of them 2*PI        %s'
            % ('PASS' if p1 else 'FAIL'))
        # every body already rowed by t1119 must still measure as bankable-shaped
        # ⚠ t1137: t1127 reworded 44 rows from `MEASURED t1119` to
        # `MEASURED, RE-MEASURED t1127; first t1119`, so a selector keyed on the old spelling
        # silently loses them -- the count fell 119 -> 116 and the control failed for the wrong
        # reason.  THIRD tool this rewording has broken (audit_measured_absence twice, then here).
        t1119 = [f for f in fam if LV.ledger_has(st, f[0])
                 and re.search(r'MEASURED t1119|first t1119',
                               LV.ledger_get(st, f[0], {}).get('ps2_name') or '')]
        # ⚠ t1137: this used to assert those rows have NO free candidate.  t1127 changed what
        # they claim -- from "the compiland owns none" to "it owns N, and here is why each is not
        # this object" -- so the invariant is now that every free candidate is NAMED IN THAT ROW'S
        # OWN EVIDENCE.  An audit must be updated when the claim it checks changes shape; that was
        # t1127's own lesson, and this tool is a second place it had to be applied.
        unhandled = []
        for f in t1119:
            ev = LV.ledger_get(st, f[0], {}).get('evidence') or ''
            unhandled += [n for n in f[7] if n not in ev]
        p2 = len(t1119) == 119 and all(f[1] == '2*PI' for f in t1119) and not unhandled
        out('  the 119 rows t1119 banked: all 2*PI, every free candidate named  %s  (%d, '
            'unhandled %d)' % ('PASS' if p2 else 'FAIL', len(t1119), len(unhandled)))
        # negative: MF_IntoRunBlend (1.0f/0.5f) must NOT be in this family -- it HAS a name
        p3 = not any(f[1] == '1.0f/0.5' for f in fam)
        out('  negative: 1.0f/0.5f (MF_IntoRunBlend) excluded            %s'
            % ('PASS' if p3 else 'FAIL'))
        # negative: no bankable body may sit in a compiland with a free 4-byte object
        p4 = all(not f[7] for f in bankable)
        out('  negative: no bankable body has a free 4-byte candidate    %s'
            % ('PASS' if p4 else 'FAIL'))
        # ⭐ t1138: the PREMISE is a claim too, and it splits the two shapes in OPPOSITE
        # directions -- which is what makes it a control rather than a restatement.
        c25 = set(f[5] for f in fam if f[1] == '1.0f/0.25' and f[5])
        cpi = set(f[5] for f in fam if f[1] == '2*PI' and f[5])
        i25 = len([c for c in c25 if c in inc])
        ipi = len([c for c in cpi if c in inc])
        p5 = i25 > 2 * (len(c25) - i25) and ipi < (len(cpi) - ipi)
        out('  premise: 1.0f/0.25 IS header-specific (%d/%d) and 2*PI is NOT (%d/%d)  %s'
            % (i25, len(c25), ipi, len(cpi), 'PASS' if p5 else 'FAIL'))
        # negative: the trio itself must be owned by exactly 67 compilands, or `inc` is wrong
        p6 = len(inc) == 67
        out('  negative: the trio defines exactly 67 includers           %s'
            % ('PASS' if p6 else 'FAIL'))
        return 0 if (p1 and p2 and p3 and p4 and p5 and p6) else 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
