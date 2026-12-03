#!/usr/bin/env python
"""Read the retail PC image by VIRTUAL ADDRESS, with the controls baked in and NO bypass.

WHY THIS EXISTS (2026-10-20). The Ghidra bridge has been flaky all session, so agents keep writing
throwaway PE readers, and throwaway readers keep producing CONFIDENT WRONG NUMBERS that then get
written into queue notes and ledger fields and re-broadcast by the next dispatcher. Two distinct
mapping bugs were hit in one session by the same reader:

  1. ABSOLUTE vs RELATIVE. A section's VirtualAddress is RELATIVE (.text = 0x1000); the addresses
     callers pass are ABSOLUTE (0x00446790). Compare BASE+VirtualAddress <= v < ...
  2. SECTION-HEADER FIELD OFFSET. The dword quad is at name_end, i.e. sec + i*40 + 8, and is
     (VirtualSize, VirtualAddress, SizeOfRawData, PointerToRawData). Unpacking at +12 shifts every
     field: PointerToRawData silently reads PointerToRelocations, which is 0, giving an
     off-by-0x1000 reader. Because .text has PointerToRawData == VirtualAddress it can even look
     right on one lucky address before it starts returning ASCII where code should be.

So EVERY read here is gated: the three controls run first, every time, and if any control fails the
tool prints nothing else and exits 1. There is deliberately no --skip-controls flag; a gate with an
escape hatch is not a gate. If you need a number this tool refuses to give, fix the tool.

Controls (empirical, fixed to THIS file):
  C1  0x00446790 reads 81 ec b8 00 00 00   (a known function prologue)
  C2  E8 call sites to 0x0045a4e0 are EXACTLY 0x0045390e and 0x00459d7a, and nothing else
  C3  no call in .text targets 0x00deadbe (negative control)
"""
import argparse
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
RETAIL = os.path.join(ROOT, "docs", "reference", "LR2", "LEGO Racers 2.exe")
C1_ADDR, C1_BYTES = 0x00446790, bytes.fromhex("81ecb8000000")
C2_TARGET, C2_EXPECT = 0x0045A4E0, [0x0045390E, 0x00459D7A]
C3 = 0x00DEADBE


class PE(object):
    def __init__(self, path=RETAIL):
        self.path = path
        self.b = open(path, "rb").read()
        e = struct.unpack_from("<I", self.b, 0x3C)[0]
        if self.b[e:e + 4] != b"PE\0\0":
            raise SystemExit("not a PE: bad signature at %x" % e)
        nsec = struct.unpack_from("<H", self.b, e + 6)[0]
        sizeofopt = struct.unpack_from("<H", self.b, e + 20)[0]
        sec = e + 24 + sizeofopt
        # ImageBase depends on the optional-header format: PE32 (magic 0x10B) keeps a DWORD at
        # +0x1C, PE32+ (0x20B) a QWORD at +0x18. Reading a fixed +0x34 lands in the data
        # directories, gives a garbage base, and then reports every real VA as unmapped.
        magic = struct.unpack_from("<H", self.b, e + 24)[0]
        if magic == 0x10B:
            self.image_base = struct.unpack_from("<I", self.b, e + 24 + 0x1C)[0]
        elif magic == 0x20B:
            self.image_base = struct.unpack_from("<Q", self.b, e + 24 + 0x18)[0]
        else:
            raise SystemExit("unknown optional-header magic 0x%x" % magic)
        self.secs = []
        for i in range(nsec):
            o = sec + i * 40
            name = self.b[o:o + 8].rstrip(b"\0").decode("ascii", "replace")
            # name is 8 bytes, so the quad starts at o + 8. NOT o + 12.
            vsize, vaddr, rawsize, ptrraw = struct.unpack_from("<IIII", self.b, o + 8)
            self.secs.append(dict(name=name, vaddr=vaddr, vsize=vsize,
                                  rawsize=rawsize, ptrraw=ptrraw))

    def va2off(self, v):
        """Map a VA to a FILE offset, but ONLY for bytes the file actually stores.

        THE BUG THIS CLOSES (found by agent adj418280 on 2026-10-20, and it was a bad one): the range
        test used max(vsize, rawsize). .data here has vsize 0x1c6b98 but rawsize only 0x17000 -- the
        difference is .bss, which the file does not store at all. A VA past rawsize therefore mapped to
        ptrraw + (a large delta), which lands in the NEXT section's file bytes. So `--dword 0x005544a8`
        printed 0x70707870 -- the ASCII "pxpp" out of .rsrc -- as if it were the value of a global.
        Every global at VA >= 0x00554000 in this image is .bss, which is most of the g_* externs the
        reconstructors name. A tool that prints confident garbage for exactly the addresses people look
        up is worse than one that refuses.
        """
        for s in self.secs:
            lo = self.image_base + s["vaddr"]
            backed = min(s["rawsize"], s["vsize"]) if s["vsize"] else s["rawsize"]
            if lo <= v < lo + backed:
                return s["ptrraw"] + (v - lo), s["name"]
        return None, None

    def bss_section(self, v):
        """The section whose UNINITIALIZED range contains v, else None. These bytes do not exist in the
        file; they are zero-initialised when the image loads, so there is no stored value to read."""
        for s in self.secs:
            lo = self.image_base + s["vaddr"]
            backed = min(s["rawsize"], s["vsize"]) if s["vsize"] else s["rawsize"]
            if lo + backed <= v < lo + max(s["vsize"], s["rawsize"]):
                return s["name"]
        return None

    def read(self, v, n, bss_zero=False):
        off, _ = self.va2off(v)
        if off is None:
            s = self.bss_section(v)
            if s is not None and bss_zero:
                print("  NOTE: 0x%08x..0x%08x is UNINITIALIZED .bss in section %s -- returning zeros "
                      "because --bss-zero was passed. These are RUNTIME zeros, NOT stored constants. "
                      "Finding 0x00000000 here proves nothing about the source; it means no initialiser "
                      "was emitted, so an extern is mandatory." % (v, v + n - 1, s))
                return bytes(n)
            if s is not None:
                raise SystemExit(
                    "VA 0x%08x is UNINITIALIZED .bss in %s -- the file stores NO bytes there, so there "
                    "is no value to read. Refusing rather than returning another section's bytes. Pass "
                    "--bss-zero if you want labelled runtime zeros instead." % (v, s))
            raise SystemExit("VA 0x%08x is not mapped in any section" % v)
        chunk = self.b[off:off + n]
        if len(chunk) != n:
            raise SystemExit("short read at 0x%08x (%d of %d bytes)" % (v, len(chunk), n))
        return chunk

    def text(self):
        for s in self.secs:
            if s["name"] == ".text":
                lo = self.image_base + s["vaddr"]
                return lo, lo + s["vsize"]
        raise SystemExit("no .text")

    def dword(self, v, bss_zero=False):
        return struct.unpack_from("<I", self.read(v, 4, bss_zero))[0]


def call_sites(pe, tgt_lo, tgt_hi, site_lo=None, site_hi=None):
    """E8 call SITES whose rel32 TARGET lands in [tgt_lo, tgt_hi). This is a CALLEE query -- "who
    calls into this range" -- so the SITE scan covers all of .text by default. Pass site_lo/site_hi
    only when you really mean to restrict where calls may be FOUND.

    THE BUG THIS CLOSES (queue item hk-pe-read-call-sites-iterates-site-range-not-callees, found
    by kelvin-ix on 0x004be050, reproduced by bardeen-ix 2026-10-21): the old loop bounded the SITE
    scan by the same [lo,hi) it used to filter TARGETS. Since callers live OUTSIDE the callee, a
    one-address query call_sites(pe, T, T+1) -- the form a caller naturally writes for "who calls
    T" -- was range(T, T-3), the empty range, and answered 0 for a body with 6 verified callers.
    A silent zero is worse than a refusal, so the two ranges are now separate arguments.

    Indirect calls are NOT findable this way -- a byte scan cannot tell FF D0 (call *reg) from the
    same bytes inside a disp32 -- and this function does not pretend otherwise. Use --body
    (capstone) for indirect calls, and verify any published caller count with a SEEDED decode of
    each owning body: a whole-of-.text LINEAR sweep desyncs and also reports 0.
    """
    tlo, thi = pe.text()
    slo = tlo if site_lo is None else site_lo
    shi = thi if site_hi is None else site_hi
    out = []
    b = pe.b
    # Linear file-offset arithmetic across the whole scan is only valid if every scanned address is
    # file-backed in ONE section. Verified once up front instead of per address: a per-address
    # va2off was the old cost, and a silent fallback would reintroduce exactly the cross-section
    # mis-read this tool was written to refuse.
    start_off, s_name = pe.va2off(slo)
    end_off, e_name = pe.va2off(shi - 5)
    if start_off is None:
        raise SystemExit("site range start 0x%08x is not file-backed -- refusing to scan" % slo)
    if end_off is None:
        raise SystemExit("site range end 0x%08x is not file-backed -- refusing to scan" % (shi - 5))
    if s_name != e_name:
        raise SystemExit("site range 0x%08x..0x%08x straddles sections %s and %s -- linear offset "
                         "arithmetic would be wrong, refusing" % (slo, shi - 1, s_name, e_name))
    base = slo - start_off
    for v in range(slo, shi - 4):
        o = v - base
        if b[o] != 0xE8:
            continue
        rel = struct.unpack_from("<i", b, o + 1)[0]
        tgt = v + 5 + rel
        if tgt_lo <= tgt < tgt_hi:
            out.append((v, tgt))
    return out


def call_sites_in(pe, lo, hi):
    """Call SITES inside [lo,hi) whose target lands anywhere in .text. This is what a body summary
    needs: almost every call in a function LEAVES the function, so a helper that only accepts
    targets inside the same range reports 0 for a real 40-call body. `call_sites` above is the
    opposite question -- it is the CALLEE query, sites scanned across all of .text, targets filtered
    -- so it returns sites OUTSIDE [lo,hi). Do not confuse the two: this one is "what does this body
    call", that one is "who calls this body"."""
    tlo, thi = pe.text()
    out = []
    b = pe.b
    for v in range(lo, hi - 4):
        off, _ = pe.va2off(v)
        if b[off] == 0xE8:
            rel = struct.unpack_from("<i", b, off + 1)[0]
            tgt = v + 5 + rel
            if tlo <= tgt < thi:
                out.append((v, tgt))
    return out


def call_summary(pe, start, size):
    """Linear-decode one body and count calls. This, not the E8 byte scan, is the authority for any
    count that is going into the record. Returns None if capstone is unavailable, so callers must say
    'not measured' rather than fall back to the byte scan and quietly publish an over-count."""
    try:
        from capstone import Cs, CS_ARCH_X86, CS_MODE_32
    except ImportError:
        return None
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    off, _ = pe.va2off(start)
    raw = pe.b[off:off + size]
    insns = list(md.disasm(raw, start))
    s = dict(insn_count=len(insns), bytes_decoded=sum(i.size for i in insns), size=size,
             direct=0, indirect=0, ff2=0, ff3=0, via_reg=0, via_mem=0, via_disp32=0,
             ff15=0, ff25=0, ret_end=None)
    for ins in insns:
        if ins.mnemonic == "call":
            base = ins.address - start
            b0 = raw[base]
            b1 = raw[base + 1] if ins.size > 1 else 0
            if ins.op_str.startswith("0x"):
                s["direct"] += 1
            else:
                s["indirect"] += 1
                # FF /2 is a NEAR call, FF /3 a FAR call. Neither implies a register operand -- that
                # is modrm.mod, not the reg field -- so "FF /2" does NOT mean `call *reg`, and ff 15
                # (call [disp32], the IAT form) is itself FF /2. Classify by the OPERAND, and count
                # ff15/ff25 by their actual bytes.
                if b0 == 0xFF:
                    reg = b1 & 0x38
                    if reg == 0x10:
                        s["ff2"] += 1
                    elif reg == 0x18:
                        s["ff3"] += 1
                    if b1 == 0x15:
                        s["ff15"] += 1
                    elif b1 == 0x25:
                        s["ff25"] += 1
                o = ins.op_str
                if o.startswith("dword ptr [0x") or o.startswith("ptr [0x"):
                    s["via_disp32"] += 1
                elif "ptr [" in o or o.startswith("["):
                    s["via_mem"] += 1
                else:
                    s["via_reg"] += 1
        elif ins.mnemonic in ("ret", "retn"):
            s["ret_end"] = ins.address + ins.size - 1
    return s


def controls(pe):
    fails = []
    tlo, thi = pe.text()
    got = pe.read(C1_ADDR, len(C1_BYTES))
    if got != C1_BYTES:
        fails.append("C1 prologue at 0x%08x: got %s want %s"
                     % (C1_ADDR, got.hex(" "), C1_BYTES.hex(" ")))
    sites = [v for v, t in call_sites(pe, tlo, thi) if t == C2_TARGET]
    if sites != C2_EXPECT:
        fails.append("C2 call sites to 0x%08x: got %s want %s"
                     % (C2_TARGET, [hex(x) for x in sites], [hex(x) for x in C2_EXPECT]))
    neg = [v for v, t in call_sites(pe, tlo, thi) if t == C3]
    if neg:
        fails.append("C3 negative control 0x%08x hit at %s -- mapping is wrong"
                     % (C3, [hex(x) for x in neg]))
    # C4: a KNOWN .bss address must be detected as .bss and must NOT map to a file offset. Before this
    # fix it silently mapped into .rsrc and printed ASCII as if it were a global's value, which is the
    # exact failure -- a confident wrong number for an address people actually look up -- this whole
    # tool was written to prevent. 0x005544a8 is the witness adj418280 reported.
    BSS_WITNESS = 0x005544A8
    if pe.bss_section(BSS_WITNESS) is None:
        fails.append("C4 .bss witness 0x%08x is not detected as uninitialized -- the guard is blind"
                     % BSS_WITNESS)
    off, name = pe.va2off(BSS_WITNESS)
    if off is not None:
        fails.append("C4 .bss witness 0x%08x still maps to a file offset (%s in %s) -- it would read "
                     "another section's bytes" % (BSS_WITNESS, hex(off), name))
    # C5: and a file-backed read must still work, so C4 cannot pass by breaking reads entirely.
    if pe.dword(0x0052F404) != 0x3EFAE148:
        fails.append("C5 file-backed read at 0x0052f404 changed -- expected 0x3EFAE148, got %s"
                     % hex(pe.dword(0x0052F404)))
    return fails


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--exe", default=RETAIL)
    ap.add_argument("--dword", help="comma list of VAs to read as little-endian dwords")
    ap.add_argument("--bytes", nargs=2, metavar=("ADDR", "LEN"), help="raw hex at ADDR")
    ap.add_argument("--find-calls", metavar="TARGET", help="every E8 call site in .text to TARGET")
    ap.add_argument("--body", metavar="ADDR", help="summarise one function body")
    ap.add_argument("--size", type=lambda s: int(s, 16) if s.lower().startswith("0x") else int(s),
                    help="body size (hex or dec) for --body")
    ap.add_argument("--sections", action="store_true")
    ap.add_argument("--control", action="store_true", help="run the controls and exit")
    ap.add_argument("--bss-zero", action="store_true",
                    help="return LABELLED zeros for .bss reads instead of refusing")
    ap.add_argument("--selftest", action="store_true",
                      help="attested values for a whole body, not just the 3 mapping controls")
    args = ap.parse_args()

    pe = PE(args.exe)
    fails = controls(pe)
    if fails:
        print("CONTROLS: FAIL -- refusing to print any number. Fix the reader before touching the record.")
        for f in fails:
            print("  " + f)
        return 1
    print("CONTROLS: PASS (C1 prologue | C2 exactly 0x45390e + 0x459d7a | C3 zero deadbe hits | "
          "C4 .bss refused | C5 file-backed read intact)")
    if args.selftest:
        tlo, thi = pe.text()
        # These are MEASURED facts about the retail image, attested by the coordinator on 2026-10-20
        # by two independent paths (an E8 scan and a capstone linear sweep, which agree). They catch
        # a reader that maps correctly but counts wrongly -- the 3 mapping controls cannot see that.
        want = {
            "dword 0x0052f404": (pe.dword(0x0052F404), 0x3EFAE148),
            # Attested bodies. A and B are the two functions whose call structure was argued about in
            # the queue this session; B is the one where the raw byte scan over-reads, so it is the
            # control that keeps the over-count honest.
            "A 0x00483b20 insn_count": None, "A 0x00483b20 direct": None,
            "A 0x00483b20 indirect": None, "A 0x00483b20 via_mem": None,
            "A 0x00483b20 via_reg": None, "A 0x00483b20 ff15": None,
            "B 0x004ac130 insn_count": None, "B 0x004ac130 direct": None,
            "B 0x004ac130 indirect": None, "B 0x004ac130 via_mem": None,
            "B 0x004ac130 via_disp32": None, "B 0x004ac130 ff15": None,
        }
        sa = call_summary(pe, 0x00483B20, 0xA05)
        sb = call_summary(pe, 0x004AC130, 0xBC5)
        if sa is None or sb is None:
            print("SELFTEST FAIL: capstone unavailable, so the authority for call counts is gone")
            return 1
        want.update({
            "A 0x00483b20 insn_count": (sa["insn_count"], 679),
            "A 0x00483b20 direct": (sa["direct"], 40),
            "A 0x00483b20 indirect": (sa["indirect"], 27),
            "A 0x00483b20 via_mem": (sa["via_mem"], 27),
            "A 0x00483b20 via_reg": (sa["via_reg"], 0),
            "A 0x00483b20 ff15": (sa["ff15"], 0),
            "B 0x004ac130 insn_count": (sb["insn_count"], 880),
            "B 0x004ac130 direct": (sb["direct"], 41),
            "B 0x004ac130 indirect": (sb["indirect"], 36),
            "B 0x004ac130 via_mem": (sb["via_mem"], 33),
            "B 0x004ac130 via_disp32": (sb["via_disp32"], 3),
            "B 0x004ac130 ff15": (sb["ff15"], 3),
        })
        raw_b = len(call_sites_in(pe, 0x004AC130, 0x004AC130 + 0xBC5))
        if raw_b <= sb["direct"]:
            print("SELFTEST FAIL: the raw E8 scan on 0x004ac130 no longer over-counts (%d vs %d) -- "
                  "either the scan changed or the warning text is now stale"
                  % (raw_b, sb["direct"]))
            return 1
        # R1 -- callee-query regression (hk-pe-read-call-sites-iterates-site-range-not-callees).
        # 0x004be050 (cRenderer::LoadMaterial) has SIX verified direct callers, each confirmed by a
        # SEEDED capstone decode of its owning ledger row (packet: docs/evidence/_audit/
        # pe-read-call-sites-site-range-...-2026-10-21.md). A query shaped like "who calls T" must
        # return them. A zero here IS the bug signature: the old loop bounded the SITE scan by the
        # callee range, so range(T, T+1-4) was empty and the answer was a silent, plausible 0.
        R1_T = 0x004BE050
        R1_WANT = [0x0046B6E6, 0x0047A4C5, 0x004B5ACB, 0x004C8567, 0x004CA231, 0x004D193F]
        r1 = sorted(v for v, t in call_sites(pe, R1_T, R1_T + 1))
        if r1 != R1_WANT:
            print("SELFTEST FAIL R1: call_sites(pe, 0x%08x, +1) returned %d hits %s, want %d %s. A "
                  "zero answer here is the site-range-not-callee-range bug; if the caller set really "
                  "changed, re-verify each caller by a SEEDED body decode BEFORE editing this "
                  "expectation." % (R1_T, len(r1), [hex(x) for x in r1],
                                    len(R1_WANT), [hex(x) for x in R1_WANT]))
            return 1
        # R1b -- and it must agree with the whole-of-.text form the controls use, which proves the
        # range split changed nothing for the three pre-existing callers.
        r1b = sorted(v for v, t in call_sites(pe, tlo, thi) if t == R1_T)
        if r1b != R1_WANT:
            print("SELFTEST FAIL R1b: the whole-of-.text form disagrees with the one-address callee "
                  "query (%s vs %s) -- the two ranges are coupled again"
                  % ([hex(x) for x in r1b], [hex(x) for x in R1_WANT]))
            return 1
        # R1c -- negative control: the query must still be ABLE to say zero.
        if call_sites(pe, C3, C3 + 1):
            print("SELFTEST FAIL R1c: callee query hit 0x%08x -- mapping is wrong" % C3)
            return 1
        bad = [(k, hex(g), hex(w)) for k, (g, w) in want.items() if g != w]
        if bad:
            print("SELFTEST: FAIL")
            for k, g, w in bad:
                print("  %s: got %s want %s" % (k, g, w))
            return 1
        print("SELFTEST: PASS (R1 callee query on 0x004be050 = 6 callers %s, agreeing with the "
              "whole-of-.text form, and 0x00deadbe still 0; 0x0052f404 == 0x3EFAE148; 0x00483b20 = "
              "679 insns, 40 direct + 27 indirect, all [reg+disp], zero ff15; 0x004ac130 = 880 "
              "insns, 41 direct + 36 indirect, 33 [reg+disp] + 3 [disp32], ff15 = 3; and the raw "
              "E8 scan still over-counts B, so the warning on it is honest)"
              % ",".join(hex(x) for x in R1_WANT))
    if args.control or not any([args.dword, args.bytes, args.find_calls, args.body, args.sections]):
        return 0

    if args.sections:
        for s in pe.secs:
            print("  %-6s vaddr=%08x vsize=%x rawsize=%x ptrraw=%08x"
                  % (s["name"], s["vaddr"], s["vsize"], s["rawsize"], s["ptrraw"]))
        print("  image_base=%08x" % pe.image_base)

    if args.dword:
        for tok in [t.strip() for t in args.dword.split(",") if t.strip()]:
            v = int(tok, 16)
            d = pe.dword(v, args.bss_zero)
            print("  0x%08x  dword 0x%08X  %d  bytes %s"
                  % (v, d, d, struct.pack("<I", d).hex(" ")))

    if args.bytes:
        v = int(args.bytes[0], 16)
        n = int(args.bytes[1], 0)
        print("  0x%08x  %s" % (v, pe.read(v, n, args.bss_zero).hex(" ")))

    if args.find_calls:
        tgt = int(args.find_calls, 16)
        # CALLEE query: sites are scanned across all of .text, the target filter is this one address.
        # Provably the same set the old whole-of-.text-then-filter form produced (selftest R1b).
        hits = sorted(v for v, t in call_sites(pe, tgt, tgt + 1) if t == tgt)
        print("  E8 call sites to 0x%08x: %d" % (tgt, len(hits)))
        for v in hits:
            print("    from 0x%08x" % v)

    if args.body:
        if not args.size:
            raise SystemExit("--body needs --size")
        start = int(args.body, 16)
        size = args.size
        end = start + size - 1
        tlo, thi = pe.text()
        direct = call_sites_in(pe, start, start + size)
        print("  body 0x%08x .. 0x%08x inclusive (size 0x%x)" % (start, end, size))
        print("  [RAW BYTE SCAN, APPROXIMATE] E8-shaped byte patterns: %d (target inside this body %d, "
              "leaves the body %d)"
              % (len(direct), sum(1 for a, t in direct if start <= t <= end),
                 sum(1 for a, t in direct if not (start <= t <= end))))
        print("      ^ OVER-COUNTS. An E8 byte inside a disp32 or an immediate looks exactly like a "
              "call. At 0x004ac130 this said 43 where the linear decode gives 41. Publish the "
              "capstone number below, never this one.")
        s = call_summary(pe, start, size)
        if s is None:
            print("  capstone unavailable -- indirect counts NOT measured; do not guess them, and do "
                  "NOT fall back to the byte-scan number above")
            return 0
        print("  capstone linear sweep: %d instructions, %d of 0x%x bytes decoded (trailing %d)"
              % (s["insn_count"], s["bytes_decoded"], size, size - s["bytes_decoded"]))
        print("  calls: direct %d | indirect %d | of which FF /2 %d, FF /3 %d"
              % (s["direct"], s["indirect"], s["ff2"], s["ff3"]))
        print("  indirect OPERAND FORM (this is what matters): call *reg %d | call [reg+disp] %d | "
              "call [disp32] %d"
              % (s["via_reg"], s["via_mem"], s["via_disp32"]))
        print("  IAT FORMS BY BYTE: ff 15 = %d, ff 25 = %d. If both are zero the function has no "
              "call-through-import and IAT cannot block byte identity; if either is non-zero it CAN."
              % (s["ff15"], s["ff25"]))
        print("  TOTAL call sites (direct + indirect) = %d. Quote THIS number, and quote the split; "
              "a total without the split is how 66/67 stayed disputed for two agents."
              % (s["direct"] + s["indirect"]))
        if s["ret_end"] is not None:
            print("  last ret ends 0x%08x; row end 0x%08x  %s"
                  % (s["ret_end"], end, "EXACT" if s["ret_end"] == end else "MISMATCH"))

    return 0


if __name__ == "__main__":
    sys.exit(main())
