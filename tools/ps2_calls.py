#!/usr/bin/env python
"""ps2_calls.py -- list the direct calls a PS2 function makes, resolved against LR2.MAP.

WHY THIS EXISTS
---------------
When two logically-distinct PC functions ICF-FOLD onto one address, the PC binary can no
longer tell you which one a caller meant -- and the static matcher cannot either, because
picking the wrong one is byte-neutral. On PS2 the same two functions live at DIFFERENT
addresses, so the PS2 twin's call target IS the evidence.

Ghidra is NOT usable for this: large parts of SLES_504.43 are undisassembled, so
`inspect references_to` returns nothing over these regions. This reads the ELF directly.

HOW
---
Map vaddr -> file offset via the PT_LOAD program headers, then decode each word in the
function's range. MIPS: J = opcode 2, JAL = opcode 3; target = (word & 0x03ffffff) << 2
kept in the caller's 256 MB region. Targets are named from tools/ps2_symbols.json (LR2.MAP).

NOTE ON SIZE: pass the function's real size (ps2_query reports it). Scanning past the end
walks into the NEXT function and its calls will be reported as if they were this one's --
that is the one way to misread this tool.

USAGE
  python tools/ps2_calls.py 0x002946C0 80
  python tools/ps2_calls.py --class cAwardDisplay --method ShutDownObject
  python tools/ps2_calls.py --class cThePits --method ShutDownObject --only 0x00303170,0x00303760
"""
import argparse, json, os, re, struct, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ELF = os.path.join(ROOT, "docs", "reference", "LR2", "SLES_504.43")
SYMS = os.path.join(ROOT, "tools", "ps2_symbols.json")


def load_elf(path):
    raw = open(path, "rb").read()
    if raw[:4] != b"\x7fELF":
        sys.exit("not an ELF: " + path)
    phoff, = struct.unpack_from("<I", raw, 0x1c)
    phentsize, phnum = struct.unpack_from("<HH", raw, 0x2a)
    segs = []
    for i in range(phnum):
        o = phoff + i * phentsize
        p_type, p_offset, p_vaddr, _p_paddr, p_filesz = struct.unpack_from("<IIIII", raw, o)
        if p_type == 1:  # PT_LOAD
            segs.append((p_vaddr, p_offset, p_filesz))
    return raw, segs


def va2off(segs, va):
    for vaddr, off, size in segs:
        if vaddr <= va < vaddr + size:
            return off + (va - vaddr)
    return None


def load_syms():
    byaddr = {}
    if not os.path.exists(SYMS):
        return byaddr

    def walk(o):
        if isinstance(o, dict):
            a = o.get("addr", o.get("address"))
            n = o.get("name", o.get("symbol"))
            if a is not None and n:
                try:
                    byaddr[int(a, 0) if isinstance(a, str) else int(a)] = n
                except Exception:
                    pass
            for v in o.values():
                walk(v)
        elif isinstance(o, list):
            for v in o:
                walk(v)

    walk(json.load(open(SYMS, encoding="utf-8")))
    return byaddr


def lookup(cls, method):
    """Resolve <class>::<method> to (addr, size) via ps2_query's own map output."""
    import subprocess
    out = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "ps2_query.py"), "class", cls],
                         capture_output=True, text=True).stdout
    for line in out.splitlines():
        m = re.match(r"\s*([0-9A-Fa-f]{8})\s+(\d+)\s+(\S.*?)\s+\(", line)
        if m and ("::" + method) in m.group(3):
            return int(m.group(1), 16), int(m.group(2))
    return None, None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("addr", nargs="?", help="PS2 virtual address, e.g. 0x002946C0")
    ap.add_argument("size", nargs="?", type=lambda s: int(s, 0), help="function size in BYTES")
    ap.add_argument("--class", dest="cls", help="resolve addr/size from LR2.MAP instead")
    ap.add_argument("--method", help="method name to pair with --class")
    ap.add_argument("--only", help="comma-separated targets; print a one-line verdict for these")
    a = ap.parse_args()

    if a.cls:
        if not a.method:
            sys.exit("--class needs --method")
        va, size = lookup(a.cls, a.method)
        if va is None:
            sys.exit("not in LR2.MAP: %s::%s" % (a.cls, a.method))
        label = "%s::%s" % (a.cls, a.method)
    else:
        if not a.addr or a.size is None:
            sys.exit("give ADDR SIZE, or --class C --method M")
        va, size, label = int(a.addr, 0), a.size, a.addr

    raw, segs = load_elf(ELF)
    byaddr = load_syms()
    off = va2off(segs, va)
    if off is None:
        sys.exit("vaddr 0x%08x is in no PT_LOAD segment" % va)

    only = set(int(x, 0) for x in a.only.split(",")) if a.only else set()
    hits = []
    for i in range(0, size, 4):
        w, = struct.unpack_from("<I", raw, off + i)
        op = w >> 26
        if op in (2, 3):
            tgt = ((va + i) & 0xF0000000) | ((w & 0x03FFFFFF) << 2)
            hits.append(("JAL" if op == 3 else "J  ", tgt, byaddr.get(tgt, "?")))

    print("%s  @0x%08x  %d bytes" % (label, va, size))
    if only:
        pick = [h for h in hits if h[1] in only]
        print("  VERDICT: " + (", ".join("0x%08x %s" % (t, n) for _k, t, n in pick)
                               if pick else "none of the requested targets is called"))
    for k, t, n in hits:
        print("  %s 0x%08x  %s" % (k, t, n))
    if not hits:
        print("  (no direct J/JAL in range)")


if __name__ == "__main__":
    main()
