#!/usr/bin/env python3
"""VA-aligned byte comparator for two Win32 PE images (byte-match track).

Maps each PE's section bytes to their virtual addresses and compares the two images
byte-for-byte over a chosen VA range (default: the original's first code section).
Reports overall match %, and the largest diverging runs (with the owning function name
when a name map is available).

Usage:
  python tools/compare_exe.py [--ours build\\LR2.exe]
                              [--orig "docs\\reference\\LR2\\LEGO Racers 2.exe"]
                              [--lo 0x401000] [--hi 0x4f0000] [--top 25] [--minrun 1]

If --lo/--hi are omitted, the original's first executable (code) section range is used.
An optional address->name map at tools/_func_names.txt (one "0xVA name" per line) annotates
the diverging runs; absent that file, names are simply omitted.
"""
import os, struct, argparse

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_ORIG = os.path.join(ROOT, "docs", "reference", "LR2", "LEGO Racers 2.exe")

# PE section characteristic flag: contains executable code.
IMAGE_SCN_CNT_CODE = 0x20
IMAGE_SCN_MEM_EXECUTE = 0x20000000


def load_pe(path):
    """Return (image_base, [(name, va, vsize, characteristics, raw_bytes)]) for a PE file."""
    with open(path, "rb") as f:
        b = f.read()
    lfa = struct.unpack_from("<I", b, 0x3C)[0]
    nsec = struct.unpack_from("<H", b, lfa + 6)[0]
    optsz = struct.unpack_from("<H", b, lfa + 0x14)[0]
    imgbase = struct.unpack_from("<I", b, lfa + 0x34)[0]
    so = lfa + 0x18 + optsz
    secs = []
    for i in range(nsec):
        o = so + i * 0x28
        name = b[o:o + 8].split(b"\0", 1)[0].decode("ascii", "replace")
        vsz, va, rsz, rptr = struct.unpack_from("<IIII", b, o + 8)
        chars = struct.unpack_from("<I", b, o + 0x24)[0]
        raw = b[rptr:rptr + rsz]
        secs.append((name, imgbase + va, vsz if vsz else rsz, chars, raw))
    return imgbase, secs


def code_section_range(secs):
    """VA range [lo,hi) of the first executable/code section."""
    for name, va, vsz, chars, raw in secs:
        if (chars & IMAGE_SCN_MEM_EXECUTE) or (chars & IMAGE_SCN_CNT_CODE) or name == ".text":
            return va, va + vsz
    raise SystemExit("no code section found; pass --lo/--hi explicitly")


def va_map(secs, lo, hi):
    """Flat byte array for [lo,hi) assembled from section raw data (0 where unmapped), + 'present' mask."""
    n = hi - lo
    out = bytearray(n)
    present = bytearray(n)
    for name, va, vsz, chars, raw in secs:
        seg_lo, seg_hi = va, va + len(raw)
        a, c = max(lo, seg_lo), min(hi, seg_hi)
        if a >= c:
            continue
        for i in range(a, c):
            out[i - lo] = raw[i - va]
            present[i - lo] = 1
    return out, present


def load_func_names():
    """Map VA -> function name from tools/_func_names.txt if present (addr<space>name)."""
    names = {}
    p = os.path.join(ROOT, "tools", "_func_names.txt")
    if not os.path.exists(p):
        return names
    for line in open(p, encoding="utf-8", errors="replace"):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        parts = line.replace(",", " ").split()
        try:
            addr = int(parts[0], 16)
        except ValueError:
            continue
        if len(parts) > 1:
            names[addr] = parts[1]
    return names


def name_for(va, names):
    if not names:
        return ""
    best = None
    for a in names:
        if a <= va and (best is None or a > best):
            best = a
    return f"{names[best]}+0x{va-best:x}" if best is not None else ""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ours", default=os.path.join(ROOT, "build", "LR2.exe"))
    ap.add_argument("--orig", default=DEFAULT_ORIG)
    ap.add_argument("--lo", default=None, help="hex VA low bound (default: orig's code section)")
    ap.add_argument("--hi", default=None, help="hex VA high bound (default: orig's code section)")
    ap.add_argument("--top", type=int, default=25)
    ap.add_argument("--minrun", type=int, default=1)
    a = ap.parse_args()

    _, osec = load_pe(a.orig)
    _, msec = load_pe(a.ours)
    if a.lo and a.hi:
        lo, hi = int(a.lo, 16), int(a.hi, 16)
    else:
        lo, hi = code_section_range(osec)
    ob, op = va_map(osec, lo, hi)
    mb, mp = va_map(msec, lo, hi)
    names = load_func_names()

    same = both = 0
    runs = []  # (start_va, length)
    run_lo = None
    for i in range(hi - lo):
        if not (op[i] and mp[i]):
            if run_lo is not None:
                runs.append((lo + run_lo, i - run_lo)); run_lo = None
            continue
        both += 1
        if ob[i] == mb[i]:
            same += 1
            if run_lo is not None:
                runs.append((lo + run_lo, i - run_lo)); run_lo = None
        else:
            if run_lo is None:
                run_lo = i
    if run_lo is not None:
        runs.append((lo + run_lo, (hi - lo) - run_lo))

    diff_bytes = sum(r[1] for r in runs)
    pct = (100.0 * same / both) if both else 0.0
    print(f"range 0x{lo:x}..0x{hi:x}  comparable={both} bytes  match={same} ({pct:.2f}%)  diff={diff_bytes}")
    print(f"diverging runs: {len(runs)} (showing top {a.top} by size, minrun={a.minrun})")
    for va, ln in sorted([r for r in runs if r[1] >= a.minrun], key=lambda r: -r[1])[:a.top]:
        print(f"  0x{va:x}  len={ln:<5} {name_for(va, names)}")


if __name__ == "__main__":
    main()
