#!/usr/bin/env python3
"""Synthetic test for the byte-level verifier in match_function.py.

Builds a minimal i386 COFF obj + PE32 exe containing the same function and checks:
  1. PASS when bytes match modulo reloc sites + escaping branches
  2. FAIL when a masked-by-skeleton immediate differs (the case skeleton can't see)
  3. intra-function branch displacement diff -> FAIL (must NOT be masked)
"""
import struct, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import match_function as mf

# --- the function, offsets relative to func start (placed at section offset 0x10) ---
# 0x00: B8 78 56 34 12        mov  eax, 12345678h        (immediate - must match)
# 0x05: 8B 4D F8              mov  ecx, [ebp-8]          (disp8 - must match)
# 0x08: E8 xx xx xx xx        call _extern               (REL32 reloc -> masked)
# 0x0d: A1 xx xx xx xx        mov  eax, [_glob]          (DIR32 reloc -> masked)
# 0x12: 75 02                 jnz  +2 (target 0x16)      (intra-window rel8 - must match)
# 0x14: E8 xx xx xx xx        call _static_same_section  (NO reloc, target outside -> masked)
# 0x19: C3                    ret
FSIZE = 0x1A
FOFF  = 0x10   # function offset inside .text raw data

def func_bytes(imm=0x12345678, rel8=0x02, e8a=0, e8b=0x100, dir32=0):
    b = bytearray()
    b += b"\xB8" + struct.pack("<I", imm)
    b += b"\x8B\x4D\xF8"
    b += b"\xE8" + struct.pack("<i", e8a)          # reloc'd call: addend in obj, resolved in exe
    b += b"\xA1" + struct.pack("<I", dir32)        # reloc'd abs load
    b += b"\x75" + bytes([rel8])
    b += b"\xE8" + struct.pack("<i", e8b)          # non-reloc'd intra-section call, escapes window
    b += b"\xC3"
    assert len(b) == FSIZE
    return bytes(b)

def build_obj(path, fb):
    text = bytearray(b"\xCC" * FOFF + fb)          # pad, then function
    nsym = 2
    relocs = [
        (FOFF + 0x09, 0, mf.IMAGE_REL_I386_REL32),   # call _extern disp
        (FOFF + 0x0E, 0, mf.IMAGE_REL_I386_DIR32),   # mov eax,[_glob] addr
    ]
    reldata = b"".join(struct.pack("<IIH", *r) for r in relocs)
    hdrsz, secsz = 20, 40
    rawptr = hdrsz + secsz
    relptr = rawptr + len(text)
    symptr = relptr + len(reldata)
    hdr = struct.pack("<HHIIIHH", 0x14C, 1, 0, symptr, nsym, 0, 0)
    sec = struct.pack("<8sIIIIIIHHI", b".text", 0, 0, len(text), rawptr, relptr, 0, len(relocs), 0, 0x60000020)
    syms = struct.pack("<8sIhHBB", b"_extern", 0, 0, 0x20, 2, 0)          # undefined
    syms += struct.pack("<8sIhHBB", b"_MyFunc", FOFF, 1, 0x20, 2, 0)      # defined @ sec 1
    strtab = struct.pack("<I", 4)
    open(path, "wb").write(hdr + sec + bytes(text) + reldata + syms + strtab)

def build_exe(path, fb):
    # PE32: one .text section, ImageBase 0x400000, section RVA 0x1000, func at RVA 0x1000+FOFF
    dos = bytearray(64); dos[0:2] = b"MZ"; dos[0x3C:0x40] = struct.pack("<I", 64)
    pe = b"PE\0\0"
    coff = struct.pack("<HHIIIHH", 0x14C, 1, 0, 0, 0, 224, 0x102)
    opt = bytearray(224)
    opt[0:2] = struct.pack("<H", 0x10B)
    opt[28:32] = struct.pack("<I", 0x400000)       # ImageBase
    rawptr = 0x200
    text = bytearray(b"\xCC" * FOFF + fb)
    sec = struct.pack("<8sIIIIIIHHI", b".text", len(text), 0x1000, 0x200, rawptr, 0, 0, 0, 0, 0x60000020)
    img = bytearray(rawptr) 
    hdrs = bytes(dos) + pe + coff + bytes(opt) + sec
    img[:len(hdrs)] = hdrs
    img += text.ljust(0x200, b"\0")
    open(path, "wb").write(img)

def run_case(name, obj_fb, exe_fb, expect_pass, expect_first=None):
    build_obj("t.obj", obj_fb)
    build_exe("t.exe", exe_fb)
    mf.OG_EXE = os.path.abspath("t.exe")
    og = mf.exe_bytes(0x400000 + 0x1000 + FOFF, FSIZE)
    dis = [
        "_MyFunc:",
        "  00000010: B8 78 56 34 12     mov eax,12345678h",
        "  00000015: 8B 4D F8           mov ecx,dword ptr [ebp-8]",
        "  00000018: E8 00 00 00 00     call _extern",
        "  0000001D: A1 00 00 00 00     mov eax,dword ptr [_glob]",
        "  00000022: 75 02              jnz $L1",
        "  00000024: E8 00 01 00 00     call _stat",
        "  00000029: C3                 ret",
    ]
    res = mf.byte_verify("t.obj", "_MyFunc", og, dis)
    ok = (res["pass"] == expect_pass)
    if expect_first is not None and res["diffs"]:
        ok = ok and res["diffs"][0][0] == expect_first
    status = "OK " if ok else "BAD"
    print(f"[{status}] {name}: pass={res['pass']} masked={res['masked']} "
          f"diffs={[(hex(d[0]), f'{d[1]:02x}', f'{d[2]:02x}') for d in res['diffs'][:4]]}")
    if not ok:
        for d in res["diffs"]:
            print("   ", hex(d[0]), d[3])
    return ok

base = func_bytes()
allok = True
# 1: identical except reloc sites + escaping call differ (obj addends vs resolved) -> PASS
exe1 = func_bytes(e8a=-0x1234, dir32=0x405000, e8b=-0x800)
allok &= run_case("reloc+escape masked", base, exe1, True)
# 2: immediate differs (skeleton-invisible) -> FAIL at +0x01
exe2 = func_bytes(imm=0x12345679, e8a=-0x1234, dir32=0x405000, e8b=-0x800)
allok &= run_case("immediate diff caught", base, exe2, False, expect_first=0x01)
# 3: intra-window rel8 branch distance differs -> FAIL at +0x13 (NOT masked)
exe3 = func_bytes(rel8=0x04, e8a=-0x1234, dir32=0x405000, e8b=-0x800)
allok &= run_case("intra-function branch diff caught", base, exe3, False, expect_first=0x13)
# 4: masked count sanity: 2 relocs *4 + escaping rel32 *4 = 12
build_obj("t.obj", base); build_exe("t.exe", exe1)
og = mf.exe_bytes(0x400000 + 0x1000 + FOFF, FSIZE)
res = mf.byte_verify("t.obj", "_MyFunc", og, [
    "_MyFunc:",
    "  00000010: B8 78 56 34 12     mov eax,12345678h",
    "  00000015: 8B 4D F8           mov ecx,dword ptr [ebp-8]",
    "  00000018: E8 00 00 00 00     call _extern",
    "  0000001D: A1 00 00 00 00     mov eax,dword ptr [_glob]",
    "  00000022: 75 02              jnz $L1",
    "  00000024: E8 00 01 00 00     call _stat",
    "  00000029: C3                 ret",
])
print(f"[{'OK ' if res['masked'] == 12 else 'BAD'}] mask size = {res['masked']} (expect 12)")
allok &= res["masked"] == 12
print("ALL OK" if allok else "FAILURES")
sys.exit(0 if allok else 1)
