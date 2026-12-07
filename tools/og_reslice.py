"""Re-decode ONE OG function from its exact start address, immune to linear-sweep desync.

WHY: match_function_2 slices the OG out of a LINEAR-SWEEP dumpbin listing of the whole exe. Where that
sweep desynced upstream (a jump table or data decoded as code just before the function), no decoded
instruction starts at the function's address, and the slice begins part-way into it -- the matcher then
prints "WARNING: OG SLICE DESYNC" and scores correct code as a mismatch (cCarBuilderManager::End
0x00468e30, cWeaponIcespikes::Render 0x004864c0). VC6's dumpbin ignores /RANGE, so this tool wraps the
exact OG bytes [va, va+size) in a minimal i386 COFF object, disassembles THAT with the same dumpbin the
matcher uses (identical text format), rebases the address column to va, and writes a listing that
`match_function_2.py --og-lst` consumes unchanged.

    python tools/og_reslice.py 0x004864c0 0x4a scratch/og_lst/004864c0.lst
    python tools/match_function_2.py --src F --func L --og-va 0x004864c0 --og-size 0x4a --og-lst scratch/og_lst/004864c0.lst

Only the instruction DECODE changes; the bytes are read straight from the PE (retail_read). Branch and
call targets inside the text are relative to the synthetic section, which the strict skeleton masks
(`jmp #`) exactly as it masks the exe listing's absolute targets. Validate after any change by running a
NON-desynced function both ways (cached slice vs --og-lst) and checking the verdict and score agree.
"""
import os
import struct
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import match_function_2 as M


def coff_with_text(code: bytes) -> bytes:
    """Minimal i386 COFF: one .text section holding `code`, one external symbol `_og` at offset 0."""
    nsec, symcount = 1, 1
    hdr_size, sec_size = 20, 40
    raw_ptr = hdr_size + sec_size
    sym_ptr = raw_ptr + len(code)
    hdr = struct.pack("<HHIIIHH", 0x14C, nsec, 0, sym_ptr, symcount, 0, 0)
    chars = 0x60000020 | 0x00100000          # CODE | EXECUTE | READ, ALIGN_1BYTES
    sec = struct.pack("<8sIIIIIIHHI", b".text", 0, 0, len(code), raw_ptr, 0, 0, 0, 0, chars)
    sym = struct.pack("<8sIhHBB", b"_og", 0, 1, 0x20, 2, 0)   # value 0, section 1, function, EXTERNAL
    strtab = struct.pack("<I", 4)
    return hdr + sec + code + sym + strtab


def reslice(va: int, size: int) -> list[str]:
    code = M.retail_read(va, size)
    if code is None or len(code) != size:
        M.fail(f"cannot read OG bytes 0x{va:x}+0x{size:x} from the PE")
    fd, path = tempfile.mkstemp(suffix=".obj")
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(coff_with_text(code))
        lines = M.disasm(path)
    finally:
        os.unlink(path)
    out = []
    for ln in lines:
        mi = M.INSN.match(ln)
        if not mi:
            continue
        off = int(mi.group(1), 16)
        a, b = mi.span(1)
        out.append(ln[:a] + f"{va + off:08X}" + ln[b:])
    if not out or M.INSN.match(out[0]).group(1).upper() != f"{va:08X}":
        M.fail("re-decode did not start at va")
    return out


def main():
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    va, size, dest = int(sys.argv[1], 16), int(sys.argv[2], 16), sys.argv[3]
    out = reslice(va, size)
    os.makedirs(os.path.dirname(os.path.abspath(dest)), exist_ok=True)
    open(dest, "w", encoding="utf-8").write("\n".join(out) + "\n")
    print(f"{len(out)} instructions 0x{va:08x}..0x{va + size:08x} -> {dest}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
