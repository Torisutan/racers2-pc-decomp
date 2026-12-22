"""Read initialised data constants straight out of `LEGO Racers 2.exe` by virtual address.

Bucket C is full of pool constants (floats, ints, string pointers) that are DECLARED across the tree but never
DEFINED, so each one is an unresolved external. Their values are not guesswork -- they sit in the OG image.
This maps VA -> file offset through the PE section table and unpacks the bytes, so a definition can be written
from evidence instead of from a comment that may or may not exist.

  python tools/read_data_consts.py --float 0x0052fae0 0x00532084
  python tools/read_data_consts.py --json <file with {name: "0xVA"}> --float

Only reads. Prints `name value` pairs; feed them to whatever writes the definitions.
"""
import argparse, json, os, struct, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.environ.get("LR2_EXE") or os.path.join(ROOT, "docs", "reference", "LR2", "LEGO Racers 2.exe")


def load_sections(buf):
    """Return (image_base, [(va_start, va_end, file_off, raw_end_va)]) from the PE headers.

    `va_end` is the VIRTUAL end (max(vsize, rawsize)); `raw_end_va` is where the section's
    INITIALISED bytes stop. The two differ hugely here -- .data spans 0x0053d000-0x00703b98
    virtually but is raw-backed only to 0x00554000 -- and conflating them is what made read()
    return the NEXT section's file bytes for any .bss-like address (fixed 2026-07-30, iter 36).
    """
    pe = struct.unpack_from("<I", buf, 0x3C)[0]
    if buf[pe:pe + 4] != b"PE\0\0":
        raise SystemExit("not a PE image: %s" % EXE)
    nsec = struct.unpack_from("<H", buf, pe + 6)[0]
    opt_size = struct.unpack_from("<H", buf, pe + 20)[0]
    base = struct.unpack_from("<I", buf, pe + 24 + 28)[0]      # OptionalHeader.ImageBase (PE32)
    secs, off = [], pe + 24 + opt_size
    for i in range(nsec):
        s = off + i * 40
        vsize, vaddr, rawsize, rawptr = struct.unpack_from("<IIII", buf, s + 8)
        secs.append((base + vaddr, base + vaddr + max(vsize, rawsize), rawptr,
                     base + vaddr + rawsize))
    return base, secs


def read(buf, secs, va, n):
    """Bytes at a VA, or None when the VA is past the section's RAW data.

    That case is not an error: a section's virtual size can exceed its raw size, and the tail is
    uninitialised (.bss-like). Such a global has NO value stored in the image -- it is zero at load and
    written at runtime. Returning None lets the caller say UNINIT instead of inventing a constant from
    whatever bytes happen to follow, which is exactly the kind of fabricated evidence to avoid."""
    for lo, hi, rawptr, raw_end in secs:
        if lo <= va < hi:
            # THE BOUND IS raw_end, NOT hi. Until 2026-07-30 (iter 36) this tested only whether the
            # slice ran off the end of the FILE, so any .bss-like VA -- everything in .data above
            # 0x00554000 here -- silently returned the NEXT section's bytes as if they were a stored
            # value. It reported 0x00554460 (zero at load) as 0xbff0f0f0, and a 14-entry zeroed table
            # at 0x0056d998 as fourteen copies of the string "None". That is precisely the fabricated
            # evidence this docstring promises not to produce; the promise was never implemented.
            if va + n > raw_end:
                return None
            off = rawptr + (va - lo)
            chunk = buf[off:off + n]
            return chunk if len(chunk) == n else None
    raise SystemExit("VA 0x%08x is not inside any section" % va)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("addrs", nargs="*")
    ap.add_argument("--json", help="file holding {name: '0xVA'}")
    ap.add_argument("--float", action="store_true")
    ap.add_argument("--int", action="store_true")
    a = ap.parse_args()

    with open(EXE, "rb") as f:
        buf = f.read()
    base, secs = load_sections(buf)

    items = []
    if a.json:
        items += sorted(json.load(open(a.json)).items())
    items += [(x, x) for x in a.addrs]

    for name, va in items:
        v = int(va, 16)
        raw = read(buf, secs, v, 4)
        if raw is None:
            print("%-30s 0x%08x  UNINIT   (past raw data -- zero at load, written at runtime)" % (name, v))
            continue
        if a.int:
            print("%-30s 0x%08x  %d" % (name, v, struct.unpack("<i", raw)[0]))
        else:
            f32 = struct.unpack("<f", raw)[0]
            print("%-30s 0x%08x  %.9gf   (bits 0x%08x)" % (name, v, f32, struct.unpack("<I", raw)[0]))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
