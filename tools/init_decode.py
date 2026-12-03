# -*- coding: utf-8 -*-
"""A CONSERVATIVE-STOP DECODER FOR INITIALIZER BODIES. (t1151)

WHY THIS EXISTS
---------------
Every scanner in this vein -- `init_size_tiling.span_of`, its `store_kind`, the literal
collectors in half a dozen tick scripts -- walks the body LOOKING FOR OPCODE BYTES and steps
past what it recognises.  That is not a decode, and it desynchronises on the first immediate or
displacement that happens to contain an opcode byte.

⛔⛔ MEASURED AT t1151, in the body at 0x0045b8c0:

    +0f  e8 5c 68 04 00      call rel32
              ^^ the displacement's second byte

A byte-scanner reads `68 04 00 ...` as `push imm32`, consumes five bytes from the WRONG offset,
and every instruction after it is misread.  In that body it swallowed the `mov ecx,6` that sets
up a `rep movsd`, so the written region measured 53.8% covered when it is 100%.
⭐ And the same artifact had already been PRINTED IN A PASSING CONTROL at t1150 -- "pushed
literals ['0x553888', '0x78680004', '0x53e178', '0x6b90004']" -- where two of the four are not
addresses at all.  A control can print its own evidence of being broken and still say PASS.

THE RULE THIS FOLLOWS
---------------------
⭐⭐ **DECODE FROM THE ENTRY POINT, AND STOP AT THE FIRST THING YOU CANNOT DECODE.**  Never
guess a length, never resynchronise.  A walker that stops early MEASURES LESS; a walker that
resynchronises FABRICATES.  `decode()` returns the instructions it is sure of plus the offset it
stopped at, so a caller can see the coverage instead of assuming it.

  python tools/init_decode.py --control
"""
import argparse
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import init_body_extent as E

DATA_LO, DATA_HI = 0x0053d000, 0x00703b98
MODRM_MEM32 = (0x05, 0x0D, 0x15, 0x1D, 0x25, 0x2D, 0x35, 0x3D)


def out(s):
    sys.stdout.buffer.write((s + '\n').encode('utf-8', 'replace'))


def modrm_len(d, i):
    """bytes consumed by the modrm byte at d[i] plus its SIB and displacement, or None.

    ⭐ t1151: written as a real ModRM computation rather than another special case -- the three
    forms that stopped the first version (`mov [esp+d8],imm32`, `lea ecx,[esp+d32]`,
    `fst [esp+d8]`) are all just SIB-with-displacement, and enumerating them one at a time is
    how a decoder turns back into a byte-scanner."""
    if i >= len(d):
        return None
    m = d[i]
    mod, rm = m >> 6, m & 7
    n = 1
    if mod != 3 and rm == 4:                 # SIB present
        n += 1
    if mod == 0:
        if rm == 5:
            n += 4                           # disp32 (absolute)
        elif rm == 4 and i + 1 < len(d) and (d[i + 1] & 7) == 5:
            n += 4                           # SIB with no base -> disp32
    elif mod == 1:
        n += 1
    elif mod == 2:
        n += 4
    return n if i + n <= len(d) else None


def _mem_abs(d, i):
    """the absolute address if the modrm at d[i] is the disp32-only form, else None."""
    return struct.unpack_from('<I', d, i + 1)[0] if d[i] & 0xC7 == 0x05 else None


def decode(d):
    """-> (list of (offset, mnemonic, operand...), offset_stopped_at)

    Only the forms these initializer bodies actually use.  Anything else stops the walk."""
    ins = []
    i = 0
    n = len(d)
    while i < n:
        b = d[i]
        if b == 0xC3:
            ins.append((i, 'ret', None, None)); return ins, i + 1
        if b == 0xC2 and i + 3 <= n:
            ins.append((i, 'ret', None, None)); return ins, i + 3
        if b in (0xE8, 0xE9) and i + 5 <= n:
            ins.append((i, 'call' if b == 0xE8 else 'jmp',
                        i + 5 + struct.unpack_from('<i', d, i + 1)[0], None)); i += 5; continue
        if b == 0x68 and i + 5 <= n:
            ins.append((i, 'push', struct.unpack_from('<I', d, i + 1)[0], None)); i += 5; continue
        if b == 0x6A and i + 2 <= n:
            ins.append((i, 'push', d[i + 1], None)); i += 2; continue
        if 0xB8 <= b <= 0xBF and i + 5 <= n:
            ins.append((i, 'mov_r_imm', b - 0xB8,
                        struct.unpack_from('<I', d, i + 1)[0])); i += 5; continue
        if b == 0xC7 and d[i + 1] == 0x05 and i + 10 <= n:
            ins.append((i, 'store32', struct.unpack_from('<I', d, i + 2)[0],
                        struct.unpack_from('<I', d, i + 6)[0])); i += 10; continue
        # ⭐ t1171: was `66 C7 05` ONLY -- the absolute form. That is precisely the special-casing
        # modrm_len's own docstring warns about, and it survived there for 20 ticks: the decoder
        # STOPPED at `66 c7 46 f8 00 00` (mov word ptr [esi-8],0) inside
        # cWeaponSlizer::cWeaponSlizer 0x0048b850, cutting the body off at +0x32 of 0x68 and
        # hiding a vptr store and two body stores from everything built on top of it.
        # The general form subsumes the old one exactly (mod=0,rm=5 -> ml=5, total 9 bytes).
        if b == 0x66 and i + 2 < n and d[i + 1] == 0xC7:
            ml = modrm_len(d, i + 2)
            if ml is not None and i + 2 + ml + 2 <= n:
                ins.append((i, 'store16', None,
                            struct.unpack_from('<H', d, i + 2 + ml)[0]))
                i += 2 + ml + 2
                continue
        if b == 0xC6 and d[i + 1] == 0x05 and i + 7 <= n:
            ins.append((i, 'store8', struct.unpack_from('<I', d, i + 2)[0],
                        d[i + 6])); i += 7; continue
        if b == 0xA1 and i + 5 <= n:
            ins.append((i, 'load32', struct.unpack_from('<I', d, i + 1)[0], None)); i += 5; continue
        if b == 0xA3 and i + 5 <= n:
            ins.append((i, 'store32', struct.unpack_from('<I', d, i + 1)[0], None)); i += 5; continue
        if b == 0x89 and d[i + 1] in MODRM_MEM32 and i + 6 <= n:
            ins.append((i, 'store32', struct.unpack_from('<I', d, i + 2)[0], None)); i += 6; continue
        if b == 0x8B and d[i + 1] in MODRM_MEM32 and i + 6 <= n:
            ins.append((i, 'load32', struct.unpack_from('<I', d, i + 2)[0], None)); i += 6; continue
        if b == 0xD9 and d[i + 1] == 0x1D and i + 6 <= n:
            ins.append((i, 'fstp32', struct.unpack_from('<I', d, i + 2)[0], None)); i += 6; continue
        if b == 0xD9 and d[i + 1] == 0x05 and i + 6 <= n:
            ins.append((i, 'fld32', struct.unpack_from('<I', d, i + 2)[0], None)); i += 6; continue
        if b == 0xD8 and d[i + 1] in MODRM_MEM32 and i + 6 <= n:
            ins.append((i, 'fop32', struct.unpack_from('<I', d, i + 2)[0], d[i + 1])); i += 6
            continue
        if b in (0xD9, 0xDC, 0xDD, 0xDE) and i + 2 <= n and d[i + 1] >= 0xC0:
            ins.append((i, 'fpu_reg', None, None)); i += 2; continue
        if b == 0xF3 and d[i + 1] == 0xA5:
            ins.append((i, 'rep_movsd', None, None)); i += 2; continue
        if b in (0x88, 0x8A) and d[i + 1] in MODRM_MEM32 and i + 6 <= n:
            ins.append((i, 'store8' if b == 0x88 else 'load8',
                        struct.unpack_from('<I', d, i + 2)[0], None)); i += 6; continue
        if b == 0x8D and i + 4 <= n and d[i + 1] in (0x4C, 0x44, 0x54, 0x5C, 0x6C, 0x74, 0x7C) \
                and d[i + 2] == 0x24:
            ins.append((i, 'lea', None, None)); i += 4; continue
        if b == 0x8D and i + 3 <= n and 0x40 <= d[i + 1] < 0x80:
            ins.append((i, 'lea', None, None)); i += 3; continue
        if b in (0x89, 0x8B) and i + 2 <= n and d[i + 1] >= 0xC0:
            ins.append((i, 'mov_rr', None, None)); i += 2; continue
        if b == 0x83 and i + 3 <= n and d[i + 1] >= 0xC0:
            ins.append((i, 'alu_imm8', None, None)); i += 3; continue
        if b == 0x81 and i + 6 <= n and d[i + 1] >= 0xC0:
            ins.append((i, 'alu_imm32', None, None)); i += 6; continue
        if b == 0x33 and i + 2 <= n and d[i + 1] >= 0xC0:
            ins.append((i, 'xor_rr', None, None)); i += 2; continue
        if 0x50 <= b <= 0x5F:
            ins.append((i, 'pushpop_r', None, None)); i += 1; continue
        if 0xB0 <= b <= 0xB7 and i + 2 <= n:
            ins.append((i, 'mov_r8_imm', b - 0xB0, d[i + 1])); i += 2; continue
        if 0x40 <= b <= 0x4F:
            ins.append((i, 'incdec_r', None, None)); i += 1; continue
        if b == 0xA2 and i + 5 <= n:                      # mov [imm32], al
            ins.append((i, 'store8', struct.unpack_from('<I', d, i + 1)[0], None))
            i += 5; continue
        if b == 0xA0 and i + 5 <= n:                      # mov al, [imm32]
            ins.append((i, 'load8', struct.unpack_from('<I', d, i + 1)[0], None))
            i += 5; continue
        # ⚠ t1152: control flow. A BACKWARD branch means the write set below is a LOWER BOUND --
        # a loop can store to addresses this straight-line walk never sees. `writes()` reports it.
        if 0x70 <= b <= 0x7F and i + 2 <= n:
            ins.append((i, 'jcc', i + 2 + struct.unpack_from('<b', d, i + 1)[0], None))
            i += 2; continue
        if b == 0xEB and i + 2 <= n:
            ins.append((i, 'jmp_s', i + 2 + struct.unpack_from('<b', d, i + 1)[0], None))
            i += 2; continue
        if b in (0x04, 0x0C, 0x14, 0x1C, 0x24, 0x2C, 0x34, 0x3C) and i + 2 <= n:
            ins.append((i, 'alu_al_imm8', None, None)); i += 2; continue   # <alu> al, imm8
        if b in (0x05, 0x0D, 0x15, 0x1D, 0x25, 0x2D, 0x35, 0x3D) and i + 5 <= n:
            ins.append((i, 'alu_eax_imm32', None, None)); i += 5; continue  # <alu> eax, imm32
        if b == 0x90:
            ins.append((i, 'nop', None, None)); i += 1; continue
        # ---- the general ModRM forms, computed rather than enumerated
        if b in (0x88, 0x89, 0x8A, 0x8B, 0x8D, 0x00, 0x01, 0x2B, 0x03, 0x33, 0x3B, 0x39, 0x85):
            k = modrm_len(d, i + 1)
            if k is not None:
                a = _mem_abs(d, i + 1)
                mn = ('store32' if b == 0x89 else 'load32' if b == 0x8B
                      else 'store8' if b == 0x88 else 'lea' if b == 0x8D else 'alu')
                ins.append((i, mn if a is not None else 'other', a, None)); i += 1 + k; continue
        if b == 0xC7:                                    # mov r/m32, imm32
            k = modrm_len(d, i + 1)
            if k is not None and i + 1 + k + 4 <= n:
                a = _mem_abs(d, i + 1)
                ins.append((i, 'store32' if a is not None else 'other', a,
                            struct.unpack_from('<I', d, i + 1 + k)[0])); i += 1 + k + 4; continue
        if b == 0xC6:                                    # mov r/m8, imm8
            k = modrm_len(d, i + 1)
            if k is not None and i + 1 + k + 1 <= n:
                a = _mem_abs(d, i + 1)
                ins.append((i, 'store8' if a is not None else 'other', a,
                            d[i + 1 + k])); i += 1 + k + 1; continue
        if b in (0xD8, 0xD9, 0xDA, 0xDB, 0xDC, 0xDD, 0xDE, 0xDF):
            k = modrm_len(d, i + 1)
            if k is not None:
                a = _mem_abs(d, i + 1)
                reg = (d[i + 1] >> 3) & 7
                mn = 'fstp32' if (b == 0xD9 and reg == 3 and a is not None) else (
                    'fld32' if (b == 0xD9 and reg == 0 and a is not None) else 'other')
                ins.append((i, mn, a, None)); i += 1 + k; continue
        # ---- the 0F-prefixed families. ⭐ t1155: added as FAMILIES after `call_targets` failed
        # its own control on an ordinary game function that starts `setne al`. The decoder was
        # tuned for initializer bodies; a helper that reads any function has to say so or grow.
        if b == 0x0F and i + 1 < n:
            b2 = d[i + 1]
            if 0x80 <= b2 <= 0x8F and i + 6 <= n:                 # jcc rel32
                ins.append((i, 'jcc', i + 6 + struct.unpack_from('<i', d, i + 2)[0], None))
                i += 6; continue
            # setcc / cmovcc / movzx / movsx / imul -- all modrm forms
            if (0x90 <= b2 <= 0x9F) or (0x40 <= b2 <= 0x4F) \
                    or b2 in (0xB6, 0xB7, 0xBE, 0xBF, 0xAF):
                k = modrm_len(d, i + 2)
                if k is not None:
                    a = _mem_abs(d, i + 2)
                    ins.append((i, 'other', a, None)); i += 2 + k; continue
            return ins, i
        # ⛔⛔ t1156: `0xF7` USED TO BE DECODED WITH NO IMMEDIATE. That is wrong for `/0` and `/1`
        # (`test r/m32, imm32`), which carry four more bytes -- so the walk consumed four bytes too
        # few and every instruction after it was misread. A conservative decoder is supposed to
        # STOP at what it cannot read; this one SILENTLY MIS-SIZED a form it thought it knew,
        # which is the exact failure it exists to prevent. The immediate is now sized from the
        # ModRM `reg` field for both 0xF6 and 0xF7.
        if b in (0x83, 0x81, 0x80, 0x6B, 0x69, 0xC0, 0xC1, 0xF6, 0xF7, 0xFF,
                 0xD0, 0xD1, 0xD2, 0xD3):
            k = modrm_len(d, i + 1)
            if k is not None:
                reg = (d[i + 1] >> 3) & 7
                if b in (0x83, 0x80, 0x6B, 0xC0, 0xC1):
                    extra = 1
                elif b == 0x81 or b == 0x69:
                    extra = 4
                elif b == 0xF6:
                    extra = 1 if reg in (0, 1) else 0
                elif b == 0xF7:
                    extra = 4 if reg in (0, 1) else 0
                else:
                    extra = 0
                if i + 1 + k + extra <= n:
                    ins.append((i, 'other', None, None)); i += 1 + k + extra; continue
        # ---- the primary ALU family: add/or/adc/sbb/and/sub/xor/cmp, 0x00..0x3B.
        # ⭐ t1156: added as ONE family keyed on the low three bits, not as the four separate
        # byte pairs that happened to be stopping the walk (23d1, 1bc0, 0bc1, ...). The same
        # discipline as the ModRM computation at t1151 and the 0F families at t1155.
        if b < 0x40 and (b & 7) < 6 and b not in (0x0F, 0x26, 0x2E, 0x36, 0x3E, 0x27, 0x2F,
                                                  0x37, 0x3F):
            lo = b & 7
            if lo < 4:
                k = modrm_len(d, i + 1)
                if k is not None:
                    a2 = _mem_abs(d, i + 1)
                    ins.append((i, 'other', a2, None)); i += 1 + k; continue
            elif lo == 4 and i + 2 <= n:
                ins.append((i, 'other', None, None)); i += 2; continue
            elif lo == 5 and i + 5 <= n:
                ins.append((i, 'other', None, None)); i += 5; continue
        if b in (0x84, 0x85, 0x86, 0x87, 0x38, 0x3A):     # test / xchg / cmp r/m,r
            k = modrm_len(d, i + 1)
            if k is not None:
                ins.append((i, 'other', _mem_abs(d, i + 1), None)); i += 1 + k; continue
        if b in (0x98, 0x99, 0x9C, 0x9D, 0xF8, 0xF9, 0xFC, 0xFD, 0xF5):
            ins.append((i, 'other', None, None)); i += 1; continue
        if b in (0xE3, 0xE0, 0xE1, 0xE2) and i + 2 <= n:  # jecxz / loop
            ins.append((i, 'jcc', i + 2 + struct.unpack_from('<b', d, i + 1)[0], None))
            i += 2; continue
        if b == 0xA8 and i + 2 <= n:                      # test al, imm8
            ins.append((i, 'other', None, None)); i += 2; continue
        if b == 0xA9 and i + 5 <= n:                      # test eax, imm32
            ins.append((i, 'other', None, None)); i += 5; continue
        if b == 0xF3 and i + 1 < n and d[i + 1] in (0xAA, 0xAB, 0xA4, 0xA6, 0xA7, 0xAE, 0xAF):
            ins.append((i, 'rep_str', None, None)); i += 2; continue
        if b == 0xF2 and i + 1 < n and d[i + 1] in (0xAA, 0xAB, 0xA4, 0xA5, 0xA6, 0xA7,
                                                    0xAE, 0xAF):
            ins.append((i, 'rep_str', None, None)); i += 2; continue
        if b == 0x66 and i + 1 < n:                       # 16-bit operand-size prefix
            b2 = d[i + 1]
            if b2 in (0x8B, 0x89, 0x0F, 0x39, 0x3B, 0x01, 0x03, 0x2B, 0x85, 0x31, 0x33):
                k = modrm_len(d, i + (3 if b2 == 0x0F else 2))
                if k is not None:
                    ins.append((i, 'other', None, None))
                    i += (3 if b2 == 0x0F else 2) + k
                    continue
        return ins, i                                   # ⛔ STOP. Never guess, never resync.
    return ins, n


def has_backward_branch(ins):
    """⚠ t1152: a backward jcc/jmp means a LOOP, so a straight-line write set is a LOWER BOUND."""
    return any(m in ('jcc', 'jmp_s') and a is not None and a <= off
               for off, m, a, _v in ins)


def writes(d):
    """the exact SET of .data bytes the decoded prefix writes (a set, never [min,max]).

    ⚠ Use `writes_ex` when it matters whether the set is complete: a body containing a backward
    branch writes in a loop, and this walk sees only the straight-line stores."""
    ins, stop = decode(d)
    seen = set()
    regs = {}
    pend = None
    for off, m, a, v in ins:
        if m == 'mov_r_imm':
            regs[a] = v
            continue
        if m in ('store32', 'fstp32') and a is not None and DATA_LO <= a < DATA_HI:
            seen.update(range(a, a + 4))
        elif m == 'store16' and DATA_LO <= a < DATA_HI:
            seen.update(range(a, a + 2))
        elif m == 'store8' and a is not None and DATA_LO <= a < DATA_HI:
            seen.add(a)
        elif m == 'rep_movsd':
            dst, cnt = regs.get(7), regs.get(1)          # edi, ecx
            if dst and cnt and DATA_LO <= dst < DATA_HI:
                seen.update(range(dst, dst + 4 * cnt))
    return seen, stop


def writes_ex(d):
    """-> (set, stop_offset, looped).  `looped` True means the set is a LOWER BOUND."""
    ins, _stop = decode(d)
    s, stop = writes(d)
    return s, stop, has_backward_branch(ins)


def call_targets(img, addr, size):
    """⭐ t1155: the DECODED call targets of one function, absolute.

    This exists so an ad-hoc probe has a one-liner to reach for instead of scanning for `0xE8`.
    ⛔⛔ t1155 measured why that matters, four ticks after this module was written to stop byte
    scanning: a probe that scanned `.text` for `0xE8` reported ~40 "operator new call sites"
    around 0x0052b800 allocating 0x1064 bytes, all attributed to `GetBezierPoint`. None is a
    call. They are `0xE8` bytes in the data at the tail of `.text`, and the attribution came
    from a `bisect` that picked the nearest preceding row WITHOUT CHECKING ITS EXTENT -- the
    function it named ends at 0x0050d990, **0x1e000 bytes earlier**.
    ⭐ The tool existed; the habit did not follow it. Two guards, both one line: decode instead
    of scanning, and bound a host lookup by the row's size.

    ⛔⛔ t1185 -- KNOW WHAT THIS RETURNS BEFORE YOU BELIEVE A SHORT ANSWER. `decode` RETURNS at
    the first `ret` (0xC3/0xC2), because it was built for initializer bodies, which are
    single-exit by construction. So for a MULTI-EXIT function this reports only the calls in the
    FIRST run of instructions, and it reports them with no sign that it stopped early.
    On scTriangle::Intersect(const scSphere&,float,scColl&) const (0x0050b4a0, 0x462) it returned
    ONE callee; the function makes FOUR calls, and the three it missed all sit past an early
    `ret 0xc` at +0x15a. That near-manufactured a contradiction: the missing edges made a
    correctly rowed function look like it called nothing.
    ⭐ USE `call_targets_full` FOR ANY BODY YOU HAVE NOT PROVED SINGLE-EXIT -- cheaply proved by
    `terminator_kind` only telling you about the END, NOT about early returns. This function stays
    as it is because 81 rowed initializer bodies depend on its decode-not-scan behaviour.
    """
    ins, _stop = decode(img.rd(addr, size))
    return [addr + a for _o, m, a, _v in ins if m == 'call' and a is not None]


def call_targets_full(img, addr, size, lo=0x00401000, hi=0x0052EA08):
    """Every `call rel32` target in [addr, addr+size) -- MULTI-EXIT SAFE. t1185.

    ⚠ THIS IS A SCAN, NOT A DECODE, and the distinction is the whole reason `call_targets`
    exists (see its docstring and the t1155 phantom-call-site incident). It is sound HERE and
    unsound there because of one difference: the range is a single function's KNOWN EXTENT
    rather than open `.text`, so a byte that merely looks like `0xE8` has to also carry a
    displacement landing inside `.text` to survive, and any survivor is attributable to THIS row
    by construction rather than by a nearest-row guess.
    ⛔ It can still over-report: an `0xE8` inside an immediate or a displacement whose following
    four bytes happen to point into `.text` is a false hit. So it is a SUPERSET, and the honest
    contract is: use it to find edges `call_targets` MISSED, then read the hits you rely on.
    ⭐ THE BUILT-IN CONTROL: its result must contain everything `call_targets` decoded. If it
    ever does not, the scan is broken, and that is asserted here rather than left to a caller.
    """
    b = img.rd(addr, size)
    outs = []
    for i in range(0, max(0, len(b) - 4)):
        if b[i] != 0xE8:
            continue
        t = addr + i + 5 + struct.unpack_from('<i', b, i + 1)[0]
        if lo <= t < hi and t not in outs:
            outs.append(t)
    for t in call_targets(img, addr, size):
        assert t in outs, 'call_targets_full LOST a decoded target 0x%08x in 0x%08x' % (t, addr)
    return sorted(outs)


def host_of(rows_sorted, sizes, a):
    """the rowed function CONTAINING `a`, or None -- never merely the nearest one."""
    import bisect as _b
    j = _b.bisect_right(rows_sorted, a) - 1
    if j < 0:
        return None
    base = rows_sorted[j]
    return base if a < base + max(sizes.get(base, 0), 1) else None


def terminator_kind(img, addr, size):
    """How does the body [addr, addr+size) END? -> one of:

        'ret' | 'ret imm16' | 'jmp rel32' | 'jmp rel8' | 'jump-table' | 'DATA?' | 'other:XX'

    ⭐⭐ t1172: THIS TEST HAS NOW BEEN HAND-WRITTEN THREE TIMES -- t1163 (measuring the bodies a
    wrong extent had swallowed), t1165 (telling a real entry from a false decode), t1172 (checking
    whether the t1171 decoder bug had corrupted any recorded extent) -- and EVERY version had a
    DIFFERENT gap. The t1172 version flagged two rows as suspect and BOTH were its own blind spots:

      0x004b3bb0 cTextString::CatText          ends on `eb 9b` = JMP REL8 backward into its own
                                               body -- a loop tail placed after the return path.
                                               The test only knew `e9` (jmp rel32).
      0x004cb780 cTerrain2::GetSurfacePropsCoverage
                                               ends with an EMBEDDED JUMP TABLE: four dwords, all
                                               pointing inside the body, after `8d 49 00`
                                               alignment padding. The test assumed the last byte
                                               is an instruction.

    ⛔ So its whole negative bucket was manufactured by the instrument. Rewriting it per tick is
    how that keeps happening; it lives here now, with controls.

    (!) A 'jump-table' or 'DATA?' answer is NOT a defect -- a switch table legitimately belongs to
    the function that uses it. This reports the SHAPE of the ending, not a verdict on the extent.
    """
    if size <= 0:
        return 'other:--'
    end = addr + size
    d = img.rd(addr, size)

    # trailing dwords that all point back inside the body == an embedded jump table
    n = 0
    while n + 4 <= len(d):
        v = struct.unpack_from('<I', d, len(d) - 4 - n)[0]
        if not (addr <= v < end):
            break
        n += 4
    if n >= 8:
        return 'jump-table'

    # ⛔⛔ t1179: WALKING BACK OVER 0x90/0xCC ONLY IS NOT ENOUGH. MSVC also pads with MULTI-BYTE
    # NOPs -- `8b ff` (mov edi,edi) and `8d 49 00` (lea ecx,[ecx+0]) -- and a body padded with
    # those reported `other:ff` / `other:00`, i.e. "I cannot name this ending".
    # That produced a PHANTOM CLASS: t1178 corrected 10 jump-table extents and left 10 alone as
    # "needs a read", then praised the split as proof the bracket could discriminate. It could
    # not: all 20 were the same shape and the other 10 were simply padded this way. Worse, t1172's
    # own note on 0x004cb780 had already IDENTIFIED `8d 49 00` in prose as "the classic 3-byte
    # alignment pad" -- the fact was known and never taught to the tool.
    i = len(d) - 1
    while i > 0:
        if d[i] in (0x90, 0xCC):
            i -= 1
        elif i >= 1 and d[i - 1] == 0x8B and d[i] == 0xFF:          # mov edi,edi
            i -= 2
        elif i >= 2 and d[i - 2] == 0x8D and d[i - 1] == 0x49 and d[i] == 0x00:   # lea ecx,[ecx+0]
            i -= 3
        else:
            break
    b = d[i]
    if b == 0xC3:
        return 'ret'
    if i >= 2 and d[i - 2] == 0xC2:
        return 'ret imm16'
    if i >= 4 and d[i - 4] == 0xE9:
        return 'jmp rel32'
    if i >= 1 and d[i - 1] == 0xEB:
        return 'jmp rel8'
    # ⭐ t1173: `ff /4` = JMP r/m32 -- a TAIL CALL, overwhelmingly through a vtable slot
    # (`ff 60 08` = jmp [eax+8], `ff 62 60` = jmp [edx+0x60]). Ten of the twenty-one endings this
    # helper could not name at t1172 are this, and most are byte-DONE with goldens, so their
    # extents were already gate-verified: the gap was entirely in the test.
    for back in (2, 3, 6):                      # ff /4 with no disp, disp8, disp32
        j = i - back
        if j >= 0 and d[j] == 0xFF and ((d[j + 1] >> 3) & 7) in (4, 5):
            return 'jmp r/m32'
    return 'other:%02x' % b


def table_after(img, addr, size, limit):
    """Does a jump table for THIS body sit immediately AFTER [addr, addr+size)?

    -> (count, first_addr) or (0, None).

    ⭐⭐ t1173: three rowed extents END on a `ret` and are then followed, past a 2-3 byte alignment
    pad, by dwords that are all addresses INSIDE the body -- the function's own switch table,
    excluded from its extent. 21 other rows INCLUDE their table (terminator_kind == 'jump-table'),
    so the ledger's majority convention is to include it and those three are the outliers.
    `limit` is where the next rowed body starts: a table can only live in the gap before it.
    """
    end = addr + size
    pad = 0
    while pad < 16 and end + pad < limit:
        b0 = img.rd(end + pad, 1)[0]
        if b0 in (0x90, 0xCC, 0x00):
            pad += 1
        elif b0 == 0x8B and end + pad + 1 < limit and img.rd(end + pad + 1, 1)[0] == 0xFF:
            pad += 2                                                 # mov edi,edi (t1179)
        elif b0 == 0x8D and end + pad + 2 < limit and img.rd(end + pad + 1, 2) == bytes([0x49, 0x00]):
            pad += 3                                                 # lea ecx,[ecx+0] (t1179)
        else:
            break
    p = end + pad
    n = 0
    while p + 4 <= limit:
        v = struct.unpack('<I', img.rd(p, 4))[0]
        if not (addr <= v < end):
            break
        n += 1
        p += 4
    return (n, end + pad) if n >= 2 else (0, None)


def runs_of(s):
    r, a, prev = [], None, None
    for x in sorted(s):
        if prev is None or x != prev + 1:
            if a is not None:
                r.append((a, prev + 1))
            a = x
        prev = x
    if a is not None:
        r.append((a, prev + 1))
    return r


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--control', action='store_true')
    ap.add_argument('--addr')
    args = ap.parse_args()
    img = E.Img()
    if args.addr:
        t = int(args.addr, 16)
        d = img.rd(t, 0x400)
        ins, stop = decode(d)
        for off, m, a, v in ins:
            out('  +%03x %-10s %s %s' % (off, m, ('0x%08x' % a) if a is not None else '',
                                         ('0x%x' % v) if v is not None else ''))
        out('  stopped at +0x%x' % stop)
        s, _ = writes(d)
        out('  writes %d bytes in %d run(s): %s'
            % (len(s), len(runs_of(s)),
               ['0x%08x..0x%08x(0x%x)' % (a, b, b - a) for a, b in runs_of(s)][:6]))
        return 0

    if args.control:
        out('CONTROLS (t1151)')
        # ⭐ THE CASE THAT EXPOSED THE BUG: a `call rel32` whose displacement contains 0x68.
        d = img.rd(0x0045b8c0, 0x51)
        ins, stop = decode(d)
        pushes = [a for _o, m, a, _v in ins if m == 'push']
        p1 = stop == 0x51 and pushes == [0x00553888, 0x0053e178]
        out('  0x0045b8c0 decodes fully and finds exactly TWO real pushes   %s  %s'
            % ('PASS' if p1 else 'FAIL', ['0x%08x' % x for x in pushes]))
        s, _ = writes(d)
        r = runs_of(s)
        p2 = len(r) == 1 and r[0] == (0x0056f950, 0x0056f984)
        out('  and its written region is ONE dense run of 0x34             %s  %s'
            % ('PASS' if p2 else 'FAIL',
               ['0x%08x..0x%08x' % (a, b) for a, b in r]))
        # ⛔ NEGATIVE: the byte-scanner's fake pushes must NOT appear
        p3 = 0x78680004 not in pushes and 0x06b90004 not in pushes
        out('  negative: the byte-scanner fakes 0x78680004 / 0x06b90004    %s'
            % ('PASS' if p3 else 'FAIL'))
        # ⛔ NEGATIVE: an undecodable byte must STOP the walk, not be skipped
        ins2, stop2 = decode(b'\x0f\x0b\xc3')
        p4 = stop2 == 0 and ins2 == []
        out('  negative: an unknown opcode stops the walk at once          %s'
            % ('PASS' if p4 else 'FAIL'))
        # ⭐ t1155: the two guards against the ad-hoc byte scan that produced ~40 phantom
        # "operator new" sites at 0x0052b800 attributed to a function ending at 0x0050d990.
        ct = call_targets(img, 0x0040a170, 0x59)
        p5 = 0x0042cef0 in ct and 0x0041c500 in ct and all(
            0x00401000 <= x < 0x0052f000 for x in ct)
        out('  call_targets decodes cGameManager::LoadEverPresentThings   %s  (%d targets)'
            % ('PASS' if p5 else 'FAIL', len(ct)))
        p6 = (host_of([0x0050d890], {0x0050d890: 0x100}, 0x0052b869) is None
              and host_of([0x0050d890], {0x0050d890: 0x100}, 0x0050d8a0) == 0x0050d890)
        out('  negative: host_of REFUSES an address past the row extent    %s'
            % ('PASS' if p6 else 'FAIL'))
        # ⭐⭐ t1172: terminator_kind. The two cases that its three ad-hoc predecessors got wrong
        # are the controls, plus two ordinary ones so the set is not all-exotic (t1163's lesson:
        # a control population disjoint from the failure mode proves nothing).
        want = {0x004b3bb0: ('jmp rel8', 0x10a),      # loop tail after the ret path
                0x004cb780: ('jump-table', 0x320),    # embedded switch table, ends in DATA
                0x0048b850: ('ret imm16', 0x68),
                0x00414b00: ('ret', 0x8c5),
                0x0040a3b0: ('jmp r/m32', 0x11),      # t1173: `ff 62 60` tail-call via a vtable
                0x004447d0: ('jmp r/m32', 0xb),       #        `ff 60 34`
                # t1179 MULTI-BYTE NOP PADDING -- one of each form. Without these the bodies
                # report other:00 / other:ff and invent a phantom "cannot name it" class.
                0x00430300: ('ret imm16', 0x47c),     # `8d 49 00` lea ecx,[ecx+0]
                0x004600a0: ('ret imm16', 0x7c)}      # `8b ff`    mov edi,edi
        got = {a: terminator_kind(img, a, sz) for a, (_k, sz) in want.items()}
        p7 = all(got[a] == k for a, (k, _sz) in want.items())
        out('  terminator_kind: rel8/table/ret imm16/ret/jmp r-m32 (x2)   %s'
            % ('PASS' if p7 else 'FAIL  %s'
               % ' '.join('%08x=%s' % (a, got[a]) for a in sorted(got))))
        # ⭐ t1173 table_after, BOTH directions: the three rows whose table sits outside their
        # extent must be found, and a row whose table is INSIDE must NOT be reported as having one
        # after it (otherwise the check would "find" a table everywhere and mean nothing).
        t_out = table_after(img, 0x0040a290, 0x108, 0x0040a3b0)
        t_in = table_after(img, 0x004cb780, 0x320, 0x004cbaa0)
        p8 = t_out[0] >= 2 and t_out[1] == 0x0040a398 and t_in[0] == 0
        out('  table_after: finds the EXCLUDED table, ignores an INCLUDED one  %s  (%d @%s / %d)'
            % ('PASS' if p8 else 'FAIL', t_out[0],
               ('0x%08x' % t_out[1]) if t_out[1] else '--', t_in[0]))
        # ⭐⭐ t1185 call_targets_full, BOTH directions. The positive is the body that exposed the
        # truncation -- a MULTI-EXIT function whose later calls `call_targets` cannot see; the two
        # named targets were confirmed as real instructions in the disassembler, not assumed. The
        # negative is a SINGLE-EXIT body in the SAME compiland where the two must AGREE, so a scan
        # that manufactured hits would fail here (t1163: a control drawn from a population that
        # cannot exhibit the failure proves nothing -- these two differ in exactly the one property
        # under test, early returns).
        ct_dec = call_targets(img, 0x0050b4a0, 0x462)
        ct_all = call_targets_full(img, 0x0050b4a0, 0x462)
        p9 = (len(ct_dec) == 1 and 0x0050b910 in ct_all and 0x0050ba00 in ct_all
              and 0x0050b910 not in ct_dec and len(ct_all) > len(ct_dec))
        out('  call_targets_full sees past an early ret (decode %d -> scan %d)  %s'
            % (len(ct_dec), len(ct_all), 'PASS' if p9 else 'FAIL'))
        d_dec = call_targets(img, 0x0050cad0, 0xc8)
        d_all = call_targets_full(img, 0x0050cad0, 0xc8)
        p10 = d_dec == [] and d_all == []
        out('  negative: on a single-exit body both agree, and on NOTHING   %s  (%d/%d)'
            % ('PASS' if p10 else 'FAIL', len(d_dec), len(d_all)))
        return 0 if (p1 and p2 and p3 and p4 and p5 and p6 and p7 and p8 and p9 and p10) else 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
