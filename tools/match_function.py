#!/usr/bin/env python3
"""match_function.py - static OG-vs-ours instruction-skeleton matcher for the LEGO Racers 2
byte-match decomp (MSVC 6.0 / Processor Pack toolchain).

Pipeline:
  1. Compile a reconstructed source file to a .obj with the vendored VC6 toolchain
     (SP6 driver + optional Processor Pack back-end), using pinned flags.
  2. Disassemble our function out of the .obj with dumpbin /disasm.
  3. Disassemble the OG function out of `LEGO Racers 2.exe` over [--og-va, --og-va+--og-size)
     (cached), OR read a pre-saved listing via --og-lst.
  4. Normalize both to an instruction skeleton (addresses / displacements / immediates / symbols
     masked, jcc synonyms canonicalized, short/near dropped) and diff them.

The skeleton diff is the fast TRIAGE layer. It masks every numeric literal, so a skeleton
PASS does NOT prove a byte match: differing immediates (`push 10h` vs `push 20h`), stack
displacements (`[ebp-4]` vs `[ebp-8]`), branch targets and encoding forms are all invisible
to it. The authoritative verdict is `--bytes`: raw function bytes out of the COFF .obj vs
the byte slice of the exe, with only the *relocation sites* (from the obj's COFF reloc
table) and rel32/rel8 branches that escape the function window masked. That is the honest
"byte-identical modulo relocations" check; everything else must match bit-for-bit.

Examples:
  # Compare our func against the OG live, print the diff:
  python tools/match_function.py --src src/mem/mem.c --func _MEM_Alloc \\
      --og-va 0x004a41d0 --og-size 0x84
  # Bless the OG skeleton as the golden once the diff is clean:
  python tools/match_function.py --src src/mem/mem.c --func _MEM_Alloc \\
      --og-va 0x004a41d0 --og-size 0x84 --bless
  # Later regression check (no --og needed; uses the golden):
  python tools/match_function.py --src src/mem/mem.c --func _MEM_Alloc
  # Try the Processor Pack back-end instead of the SP6 base:
  python tools/match_function.py ... --backend pack
  # Sanity: dump the OG skeleton for a range without compiling anything:
  python tools/match_function.py --og-va 0x004a41d0 --og-size 0x84 --dump-og
  # AUTHORITATIVE byte-level verdict (skeleton still printed as diagnostics):
  python tools/match_function.py --src src/mem/mem.c --func _MEM_Alloc \\
      --og-va 0x004a41d0 --og-size 0x84 --bytes
  # --bless with --og-va also snapshots the OG byte window -> <func>.match.bytes,
  # so later regression runs can be byte-strict without the exe range flags:
  python tools/match_function.py --src src/mem/mem.c --func _MEM_Alloc --bytes
"""
from __future__ import annotations
import argparse, difflib, hashlib, json, os, re, shutil, struct, subprocess, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REF = os.path.join(ROOT, "docs", "reference")
RTM = os.path.join(REF, "msvc600-master")
RTM_BIN = os.path.join(RTM, "VC98", "Bin")
SP5 = os.path.join(REF, "msvc600_sp5-master")
SP5_BIN = os.path.join(SP5, "VC98", "Bin")
SP6 = os.path.join(REF, "msvc600_sp6-master")
SP6_BIN = os.path.join(SP6, "VC98", "Bin")
# Full self-consistent toolsets (front-end + c2 taken together). Others (pack/pack5) keep
# the SP6 front-end and swap only c2.dll.
FULL_TOOLSETS = {"rtm": RTM_BIN, "sp5": SP5_BIN}
SP6_INC = os.path.join(SP6, "VC98", "Include")
SP6_LIB = os.path.join(SP6, "VC98", "Lib")
MSPDB = os.path.join(SP6, "Common", "MSDev98", "Bin", "MSPDB60.DLL")
PACK = os.path.join(REF, "Vcpp")
PACK5 = os.path.join(REF, "vcpp5")
# Alternate C++ back-end code generators (c2.dll) to try per function. The Rich-header
# build each stamps (= the c2.dll file version) is what matters for matching:
#   sp5   -> SP5 VC98/Bin C2.DLL  (product 11, build 8966) — the OG's DOMINANT cohort (281 objs)
#   base  -> SP6 VC98/Bin C2.DLL  (product 11, build 9782)
#   pack  -> Vcpp/c2.dll          (product 49, build 8943) — OG's product-48/8943 cohort (2 objs)
#   pack5 -> vcpp5/c2.dll         (product 49, build 9044)
# Verified 2026-07-01 by decoding the OG Rich header and each backend's obj @comp.id.
BACKEND_DIRS = {"pack": PACK, "pack5": PACK5}
# Diagnostic MIXED toolsets: front-end from one cohort + c2 from another. Splits a floor's residual
# between the C1XX front-end (loop IR lowered already-rotated -> NOT source-fixable) and c2 (codegen
# -> source-shaping can win). "sp5fe-pack" = sp5 C1XX front-end + Processor-Pack c2: if it emits the
# flat loop, the rotation lives in sp5-c2; if it stays rotated, it's the sp5 front-end.
MIXED_TOOLSETS = {"sp5fe-pack": ("sp5", "pack")}
DX8 = os.path.join(REF, "dx8")
OG_EXE = os.path.join(REF, "LR2", "LEGO Racers 2.exe")
CACHE = os.path.join(tempfile.gettempdir(), "lr2_match")

# ---- concurrency-safe staging (2026-11-27, parallel-agent fix) ------------------------------------
# Before: toolchain_bin() re-copied CL.EXE/C1*.DLL/C2.DLL on EVERY call and every compile wrote to the
# SHARED <CACHE>/build/<basename>.obj, so two processes collided (Windows sharing violation on a running
# CL.EXE, or one process scoring the other's .obj). Now: files are staged only when they differ
# (size+mtime, copy2 preserves mtime), atomically, under a per-dir lock; and each process compiles into
# its own build dir: <CACHE>/build-<LR2_AGENT> if that env var is set, else build-p<pid> (auto-removed).
import atexit as _atexit, time as _time

def _dir_lock(d: str, timeout: float = 120.0):
    lk = os.path.join(d, ".stage.lock")
    t0 = _time.time()
    while True:
        try:
            os.mkdir(lk)
            return lk
        except FileExistsError:
            if _time.time() - t0 > timeout:   # stale lock (crashed stager): break it
                try:
                    os.rmdir(lk)
                except OSError:
                    pass
                t0 = _time.time()
            _time.sleep(0.05)


def _stage(src: str, dst: str) -> None:
    try:
        s, d = os.stat(src), os.stat(dst)
        if s.st_size == d.st_size and int(s.st_mtime) == int(d.st_mtime):
            return
    except FileNotFoundError:
        pass
    lk = _dir_lock(os.path.dirname(dst))
    try:
        try:
            s, d = os.stat(src), os.stat(dst)
            if s.st_size == d.st_size and int(s.st_mtime) == int(d.st_mtime):
                return
        except FileNotFoundError:
            pass
        tmp = f"{dst}.{os.getpid()}.tmp"
        shutil.copy2(src, tmp)
        os.replace(tmp, dst)
    finally:
        os.rmdir(lk)


_AGENT = os.environ.get("LR2_AGENT", "").strip()
BUILD_DIR = os.path.join(CACHE, "build-" + (re.sub(r"[^A-Za-z0-9_.-]", "_", _AGENT) if _AGENT
                                             else f"p{os.getpid()}"))
if not _AGENT:
    _atexit.register(lambda: shutil.rmtree(BUILD_DIR, ignore_errors=True))


# Default flags. The OG is optimized; /O2 is the starting point. Tune (e.g. /O1, /Oy-, /Gd/Gz)
# against real functions and pin the winners here or via --flags.
DEFAULT_FLAGS = "/nologo /c /O2 /Gd /Gy- /GF- /Zl"

REGS = set("""eax ebx ecx edx esi edi esp ebp ax bx cx dx si di sp bp al bl cl dl ah bh ch dh
eip eflags cr0 cr2 cr3 cr4 dr0 dr1 dr2 dr3 dr6 dr7 mm0 mm1 mm2 mm3 mm4 mm5 mm6 mm7
xmm0 xmm1 xmm2 xmm3 xmm4 xmm5 xmm6 xmm7 st""".split())
KEYWORDS = set("""byte word dword qword tbyte mmword xmmword ptr offset short near far
cs ds es fs gs ss st""".split())
JCC = {"je": "jz", "jz": "jz", "jne": "jnz", "jnz": "jnz",
       "jb": "jb", "jc": "jb", "jnae": "jb", "jae": "jae", "jnb": "jae", "jnc": "jae",
       "jbe": "jbe", "jna": "jbe", "ja": "ja", "jnbe": "ja",
       "jl": "jl", "jnge": "jl", "jge": "jge", "jnl": "jge",
       "jle": "jle", "jng": "jle", "jg": "jg", "jnle": "jg",
       "jp": "jp", "jpe": "jp", "jnp": "jnp", "jpo": "jnp"}

NUM = re.compile(r"(?<![\w.])[0-9][0-9a-fA-F]*h?\b")
IDENT = re.compile(r"[A-Za-z_@?$][\w@?$]*")
INSN = re.compile(r"^\s+([0-9A-Fa-f]{8}):\s+((?:[0-9A-Fa-f]{2} )+)\s*(\S.*?)\s*$")
# A dumpbin /disasm function label looks like:
#   ?Foo@Bar@@QAE...@Z (public: ... __thiscall Bar::Foo(...)):
# i.e. the (possibly mangled) symbol at column 0, an optional " (prototype)" descriptor,
# then a trailing colon. Capture just the symbol.
LABEL = re.compile(r"^([A-Za-z_@?$][\w@?$.]*)(?:\s+\(.*\))?:\s*$")


def fail(msg: str) -> "NoReturn":
    print(f"error: {msg}", file=sys.stderr)
    raise SystemExit(2)


def norm_insn(text: str) -> str:
    """Normalize one disassembled instruction to a skeleton line."""
    text = text.split(";", 1)[0].strip().lower()      # drop trailing comments
    if not text:
        return ""
    parts = text.split(None, 1)
    mnem = JCC.get(parts[0], parts[0])
    ops = parts[1] if len(parts) > 1 else ""
    # Strip default-segment overrides dumpbin prints for absolute addressing in the
    # linked exe (ds:/es:/cs:/ss:) but not for symbol relocations in an obj — same
    # bytes. Keep fs:/gs: (genuinely meaningful: TLS/PEB).
    ops = re.sub(r"\b(ds|es|cs|ss):", "", ops)
    # "offset X" (address-of, e.g. a null-pointer store the linked exe shows as bare 0 but
    # the obj annotates as `offset <sym>`) is an address/relocation, not logic. Same opcode
    # bytes; mask the keyword so obj vs exe rendering agree.
    ops = re.sub(r"\boffset\b", "", ops)
    ops = NUM.sub("#", ops)                            # addresses / disps / immediates
    ops = re.sub(r"\b(short|near|far)\b", "", ops)     # branch form is addressing, not logic
    ops = IDENT.sub(lambda m: m.group(0)
                    if m.group(0) in REGS or m.group(0) in KEYWORDS else "#", ops)
    # A mangled-symbol operand (e.g. `offset ??2@YAPAXI@Z`) contains embedded digits, so NUM
    # splits it into several adjacent `#` while a raw address (`0x549b2c`) yields one `#`.
    # Both are a single masked address reference — collapse adjacent `#` runs to one.
    ops = re.sub(r"#+", "#", ops)
    # A displacement printed as a PREFIX -- `disp[reg]` / `sym[reg]` -- is dumpbin's form for
    # an obj symbol-relocation or a based operand; the linked exe prints the resolved absolute
    # as the INFIX `[reg+disp]`. Same encoding, same bytes. After masking both the symbol and
    # the disp to `#`, fold `#[...]` into `[...+#]` so the two renderings compare equal. (This
    # is the real source of the `[eax+#]` vs `#[eax]` "cosmetic" diff -- it's a reloc-render
    # split, not operand ordering.) Run BEFORE the SIB rule so the two don't double-append.
    ops = re.sub(r"#\[([^\][]+)\]", r"[\1+#]", ops)
    # A scaled-index memory operand with no base register always encodes a disp32 (the SIB
    # no-base form), so `[reg*#]` (obj: a jump/call table at relocation offset 0, dumpbin omits
    # the `+0`) and `[reg*#+#]` (linked exe: the absolute table address) are the same bytes.
    # Canonicalize the bare form to the +disp form so switch jump tables compare equal.
    ops = re.sub(r"\[(\w+\*#)\]", r"[\1+#]", ops)
    ops = re.sub(r"\s+", " ", ops).strip()
    ops = re.sub(r"\s*,\s*", ",", ops)
    return f"{mnem} {ops}".strip()


def run(cmd: list[str], cwd: str | None = None, env: dict | None = None) -> subprocess.CompletedProcess:
    return subprocess.run(cmd, cwd=cwd, env=env, text=True, capture_output=True)


def toolchain_bin(backend: str) -> str:
    """Assemble (cached) a runnable toolchain dir for the chosen back-end and return its path."""
    if not os.path.isdir(SP6_BIN):
        fail(f"VC6 SP6 not found at {SP6_BIN}")
    dst = os.path.join(CACHE, f"tc_{backend}")
    os.makedirs(dst, exist_ok=True)
    # Front-end (driver + parsers). Full-toolset backends (rtm=8168, sp5=8966) use their
    # own matched front-end; c2-swap backends (pack/pack5) and base use the SP6 front-end.
    # MIXED toolsets take the front-end from their first cohort (a FULL_TOOLSET).
    if backend in MIXED_TOOLSETS:
        fe_bin = FULL_TOOLSETS[MIXED_TOOLSETS[backend][0]]
    else:
        fe_bin = FULL_TOOLSETS.get(backend, SP6_BIN)
    for f in ("CL.EXE", "C1.DLL", "C1XX.DLL"):
        _stage(os.path.join(fe_bin, f), os.path.join(dst, f))
    # Linker/dumpbin/cvtres are stable across the toolsets; take them from SP6.
    for f in ("LINK.EXE", "DUMPBIN.EXE", "CVTRES.EXE"):
        d = os.path.join(dst, f)
        if not os.path.exists(d):
            _stage(os.path.join(SP6_BIN, f), d)
    # mspdb (debug info) + msdis (dumpbin disassembler engine), both in Common/MSDev98/Bin
    for dll in ("MSPDB60.DLL", "MSDIS110.DLL"):
        srcdll = os.path.join(os.path.dirname(MSPDB), dll)
        if os.path.exists(srcdll) and not os.path.exists(os.path.join(dst, dll)):
            _stage(srcdll, os.path.join(dst, dll))
    # back-end code generator + assembler
    if backend in MIXED_TOOLSETS:
        d = BACKEND_DIRS[MIXED_TOOLSETS[backend][1]]
        c2 = os.path.join(d, "c2.dll")
        if not os.path.exists(c2):
            fail(f"back-end c2.dll not found at {c2}")
        _stage(c2, os.path.join(dst, "C2.DLL"))
        if os.path.exists(os.path.join(d, "ml.exe")):
            _stage(os.path.join(d, "ml.exe"), os.path.join(dst, "ML.EXE"))
    elif backend in FULL_TOOLSETS:
        _stage(os.path.join(FULL_TOOLSETS[backend], "C2.DLL"), os.path.join(dst, "C2.DLL"))
    elif backend in BACKEND_DIRS:
        d = BACKEND_DIRS[backend]
        c2 = os.path.join(d, "c2.dll")
        if not os.path.exists(c2):
            fail(f"back-end c2.dll not found at {c2}")
        _stage(c2, os.path.join(dst, "C2.DLL"))
        if os.path.exists(os.path.join(d, "ml.exe")):
            _stage(os.path.join(d, "ml.exe"), os.path.join(dst, "ML.EXE"))
    else:  # base SP6
        _stage(os.path.join(SP6_BIN, "C2.DLL"), os.path.join(dst, "C2.DLL"))
        if os.path.exists(os.path.join(SP6_BIN, "ML.EXE")):
            _stage(os.path.join(SP6_BIN, "ML.EXE"), os.path.join(dst, "ML.EXE"))
    return dst


def _abs_inc(p: str) -> str:
    """Resolve a --inc dir against the repo root. compile_obj runs cl.exe with cwd=work (the %TEMP%
    cache build dir) and passes these dirs through the INCLUDE env var, so a RELATIVE --inc silently
    resolves inside the cache dir and the compile dies with C1083 on the first #include.
    verify_tu.py and audit_bytematch.py already abspath their --inc; doing it here makes all three
    tools behave the same regardless of the cwd the tool was invoked from."""
    return p if os.path.isabs(p) else os.path.join(ROOT, p)


def compile_obj(src: str, backend: str, flags: str, extra_inc: list[str]) -> str:
    binp = toolchain_bin(backend)
    work = BUILD_DIR
    os.makedirs(work, exist_ok=True)
    obj = os.path.join(work, os.path.splitext(os.path.basename(src))[0] + ".obj")
    if os.path.exists(obj):
        os.remove(obj)
    # DX8 SDK headers must precede the VC98 defaults: VC98 ships an older DirectInput/DirectX
    # dinput.h/d3d*.h that would otherwise shadow the DirectInput-8 headers the game was built
    # against. The OG build's DX8 SDK include dir came first for the same reason.
    inc = os.pathsep.join([os.path.join(DX8, "include"), SP6_INC, *(_abs_inc(p) for p in extra_inc)])
    env = dict(os.environ, PATH=binp + os.pathsep + os.environ.get("PATH", ""),
               INCLUDE=inc, LIB=os.pathsep.join([SP6_LIB, os.path.join(DX8, "lib")]))
    cmd = [os.path.join(binp, "CL.EXE")] + flags.split() + [f"/Fo{obj}", os.path.abspath(src)]
    r = run(cmd, cwd=work, env=env)
    if r.returncode != 0 or not os.path.exists(obj):
        fail("compile failed:\n" + (r.stdout + r.stderr).strip())
    return obj


def disasm(path: str, backend: str = "base") -> list[str]:
    binp = toolchain_bin(backend)
    env = dict(os.environ, PATH=binp + os.pathsep + os.environ.get("PATH", ""))
    r = run([os.path.join(binp, "DUMPBIN.EXE"), "/disasm", os.path.abspath(path)], env=env)
    if r.returncode != 0:
        fail("dumpbin failed:\n" + (r.stdout + r.stderr).strip())
    return r.stdout.splitlines()


def og_disasm_cached() -> list[str]:
    if not os.path.exists(OG_EXE):
        fail(f"OG exe not found at {OG_EXE}")
    key = hashlib.md5(f"{OG_EXE}:{os.path.getmtime(OG_EXE)}".encode()).hexdigest()[:12]
    cf = os.path.join(CACHE, f"og_{key}.txt")
    if not os.path.exists(cf):
        os.makedirs(CACHE, exist_ok=True)
        lines = disasm(OG_EXE)
        with open(cf, "w", encoding="utf-8") as f:
            f.write("\n".join(lines))
        return lines
    return open(cf, encoding="utf-8").read().splitlines()


def extract_obj_func(lines: list[str], func: str, og_size: int | None = None) -> list[str]:
    """Pull the instructions of `func` (a dumpbin label) out of an obj disassembly.

    MSVC internal labels ($Lnnnn, $SGnnnn, ... — always `$`-prefixed) are NOT function
    boundaries: they appear inside any function with a jump-table `switch` or an inline
    string/jump table. Only a real symbol label ends the function. When og_size is given,
    the capture is additionally bounded to that many bytes from the function's first
    instruction, which drops an inline jump table / trailing pad that dumpbin would
    otherwise decode as junk instructions (the OG side is byte-sliced, so it has none)."""
    out, capturing, base = [], False, None
    for ln in lines:
        m = LABEL.match(ln)
        if m:
            if m.group(1).startswith("$"):
                continue                       # internal label: not a function boundary
            capturing = (m.group(1) == func)
            base = None
            continue
        if capturing:
            mi = INSN.match(ln)
            if mi:
                if og_size is not None:
                    addr = int(mi.group(1), 16)
                    if base is None:
                        base = addr
                    if addr - base >= og_size:
                        capturing = False      # past the function's byte window
                        continue
                out.append(mi.group(3))
    # Drop trailing inter-function alignment padding (nop / int3 / npad). The OG side
    # is sliced to the exact function size and has none, so leaving padding here would
    # cause spurious skeleton diffs.
    while out and norm_insn(out[-1]).split(" ", 1)[0] in ("nop", "int3", "npad"):
        out.pop()
    if not out:
        labels = sorted({LABEL.match(l).group(1) for l in lines if LABEL.match(l)})
        fail(f"function label {func!r} not found in obj. Labels present: {', '.join(labels) or '(none)'}")
    return out


def extract_va_range(lines: list[str], va: int, size: int) -> list[str]:
    out = []
    for ln in lines:
        mi = INSN.match(ln)
        if not mi:
            continue
        addr = int(mi.group(1), 16)
        if va <= addr < va + size:
            out.append(mi.group(3))
    if not out:
        fail(f"no instructions found in OG range 0x{va:x}..0x{va + size:x}")
    return out


def normalize_all(insns: list[str]) -> list[str]:
    return [s for s in (norm_insn(i) for i in insns) if s]


# --- byte-level verifier: the authoritative verdict ---------------------------
# The skeleton masks every numeric literal, so it cannot distinguish `cmp eax,5`
# from `cmp eax,6`, `[ebp-4]` from `[ebp-8]`, or a rotated branch that lands on a
# different target with the same mnemonic. This layer compares the RAW bytes of
# our function (sliced out of the COFF .obj at the symbol's section offset) with
# the OG byte window, masking exactly two things:
#   1. relocation sites listed in the obj's COFF reloc table (DIR32/DIR32NB/REL32)
#      — in the obj these hold addend placeholders, in the exe resolved addresses;
#   2. rel32/rel8 branch displacements whose target lies OUTSIDE the function
#      window and that carry no reloc — MSVC resolves intra-section references
#      (e.g. a call to a static function in the same .text) at assembly time, so
#      the displacement legitimately differs between obj layout and exe layout.
# Everything else — immediates, stack displacements, struct offsets, encoding
# forms (imm8 vs imm32, disp8 vs disp32, short vs near), intra-function branch
# distances, jump-table-adjacent padding — must match bit for bit.

IMAGE_REL_I386_DIR32, IMAGE_REL_I386_DIR32NB, IMAGE_REL_I386_REL32 = 0x06, 0x07, 0x14
_RELOC_MASKED = {IMAGE_REL_I386_DIR32, IMAGE_REL_I386_DIR32NB, IMAGE_REL_I386_REL32}


def coff_read(obj_path: str):
    """Parse an i386 COFF obj: (raw file bytes, section list, {symbol -> (secno, value)})."""
    data = open(obj_path, "rb").read()
    machine, nsec, _, symptr, nsym, optsz, _ = struct.unpack_from("<HHIIIHH", data, 0)
    if machine != 0x14C:
        fail(f"not an i386 COFF obj (machine 0x{machine:04x}): {obj_path}")
    secs = []
    for i in range(nsec):
        name, vsize, vaddr, rawsz, rawptr, relptr, _, nrel, _, _ = struct.unpack_from(
            "<8sIIIIIIHHI", data, 20 + optsz + i * 40)
        secs.append({"name": name.rstrip(b"\0").decode("ascii", "replace"),
                     "vaddr": vaddr, "rawsz": rawsz, "rawptr": rawptr,
                     "relptr": relptr, "nrel": nrel})
    strtab = symptr + nsym * 18
    syms: dict[str, tuple[int, int]] = {}
    i = 0
    while i < nsym:
        rec = data[symptr + i * 18: symptr + (i + 1) * 18]
        value, secno, _, _, naux = struct.unpack_from("<IhHBB", rec, 8)
        zeroes, off = struct.unpack_from("<II", rec, 0)
        if zeroes == 0:
            name = data[strtab + off: data.index(b"\0", strtab + off)].decode("ascii", "replace")
        else:
            name = rec[:8].rstrip(b"\0").decode("ascii", "replace")
        if secno > 0 and name not in syms:      # first *defined* occurrence wins
            syms[name] = (secno, value)
        i += 1 + naux
    return data, secs, syms


def obj_func_image(obj_path: str, func: str, size: int) -> tuple[bytes, set[int]]:
    """Slice `size` bytes of `func` out of the obj and return (bytes, reloc-masked offsets).
    Offsets in the mask are relative to the function start."""
    data, secs, syms = coff_read(obj_path)
    if func not in syms:
        fail(f"symbol {func!r} not in obj symbol table")
    secno, value = syms[func]
    sec = secs[secno - 1]
    raw = data[sec["rawptr"]: sec["rawptr"] + sec["rawsz"]]
    img = raw[value: value + size]
    mask: set[int] = set()
    for j in range(sec["nrel"]):
        va, _, rtype = struct.unpack_from("<IIH", data, sec["relptr"] + j * 10)
        off = va - sec["vaddr"] - value          # section VirtualAddress is 0 in objs, but be exact
        if 0 <= off < size and rtype in _RELOC_MASKED:
            mask.update(range(off, min(off + 4, size)))
    return img, mask


def obj_insn_boundaries(dis_lines: list[str], func: str) -> list[tuple[int, int, str]]:
    """(offset-from-func-start, length, text) per instruction of `func` in an obj disasm.
    Lengths come from successive address deltas (robust against dumpbin byte-column
    wrapping); the last instruction falls back to its byte-column count."""
    rows: list[tuple[int, int, str]] = []
    capturing = False
    for ln in dis_lines:
        m = LABEL.match(ln)
        if m:
            if m.group(1).startswith("$"):
                continue
            capturing = (m.group(1) == func)
            continue
        if capturing:
            mi = INSN.match(ln)
            if mi:
                rows.append((int(mi.group(1), 16), len(mi.group(2).split()), mi.group(3).strip()))
    if not rows:
        fail(f"function label {func!r} not found in obj disasm (byte mode)")
    base = rows[0][0]
    out = []
    for k, (addr, nb, text) in enumerate(rows):
        length = (rows[k + 1][0] - addr) if k + 1 < len(rows) else nb
        out.append((addr - base, length, text))
    return out


def branch_escape_mask(img: bytes, size: int, bounds: list[tuple[int, int, str]],
                       reloc_mask: set[int]) -> set[int]:
    """Mask rel32/rel8 displacements of branches whose target escapes the function
    window and that carry no relocation (intra-section references resolved by the
    assembler: their displacement differs between obj layout and exe layout).
    Branches WITHIN the window keep their displacement live — those distances are
    part of the match."""
    add: set[int] = set()
    for off, length, text in bounds:
        mnem = text.split(None, 1)[0].lower()
        if JCC.get(mnem, mnem) not in CF_MNEM:
            continue
        if any(o in reloc_mask for o in range(off, off + length)):
            continue                              # reloc already owns this displacement
        b0 = img[off] if off < len(img) else 0
        b1 = img[off + 1] if off + 1 < len(img) else 0
        if length >= 5 and (b0 in (0xE8, 0xE9) or (b0 == 0x0F and 0x80 <= b1 <= 0x8F)):
            doff, dlen = off + length - 4, 4      # call/jmp/jcc rel32
        elif length == 2 and (b0 == 0xEB or 0x70 <= b0 <= 0x7F or 0xE0 <= b0 <= 0xE3):
            doff, dlen = off + 1, 1               # short jmp/jcc, loopcc/jecxz rel8
        else:
            continue                              # indirect (ff /2, ff /4): operand relocs above
        if doff + dlen > len(img):
            continue
        disp = int.from_bytes(img[doff: doff + dlen], "little", signed=True)
        if not (0 <= off + length + disp < size):
            add.update(range(doff, doff + dlen))
    return add


def exe_bytes(va: int, size: int) -> bytes:
    """Slice `size` raw bytes at virtual address `va` out of the OG exe (PE32)."""
    if not os.path.exists(OG_EXE):
        fail(f"OG exe not found at {OG_EXE}")
    data = open(OG_EXE, "rb").read()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe: pe + 4] != b"PE\0\0":
        fail("bad PE signature in OG exe")
    _, nsec, _, _, _, optsz, _ = struct.unpack_from("<HHIIIHH", data, pe + 4)
    imgbase = struct.unpack_from("<I", data, pe + 24 + 28)[0]
    rva = va - imgbase
    secoff = pe + 24 + optsz
    for i in range(nsec):
        _, vsize, vaddr, rawsz, rawptr = struct.unpack_from("<8sIIII", data, secoff + i * 40)
        if vaddr <= rva < vaddr + max(vsize, rawsz):
            fo = rawptr + (rva - vaddr)
            out = data[fo: fo + size]
            if len(out) < size:
                fail(f"OG byte window 0x{va:x}+0x{size:x} runs past section raw data")
            return out
    fail(f"VA 0x{va:x} not inside any section of the OG exe")


def byte_verify(obj: str, func: str, og_img: bytes, dis_lines: list[str]) -> dict:
    size = len(og_img)
    img, mask = obj_func_image(obj, func, size)
    bounds = obj_insn_boundaries(dis_lines, func)
    mask |= branch_escape_mask(img, size, bounds, mask)

    def owner(off: int) -> str:
        for o, ln, text in bounds:
            if o <= off < o + ln:
                return text
        return "(past last instruction — padding/table region)"

    n = min(len(img), size)
    diffs = [(i, og_img[i], img[i], owner(i)) for i in range(n)
             if i not in mask and og_img[i] != img[i]]
    ours_end = bounds[-1][0] + bounds[-1][1]
    tail_pad = bool(diffs) and all(i >= ours_end and o in (0x90, 0xCC) for i, _, o, _ in diffs)
    masked_in = len([m for m in mask if m < n])
    return {"pass": not diffs and len(img) == size,
            "size": size, "ours_len": len(img), "masked": masked_in,
            "compared": n - masked_in, "diffs": diffs, "ours_end": ours_end,
            "tail_pad_hint": tail_pad}


def print_bytes(b: dict) -> None:
    print("\nBYTE VERDICT (raw obj bytes vs OG bytes; reloc sites + escaping branches masked):")
    print(f"  window {b['size']} bytes   masked {b['masked']}   compared {b['compared']}")
    if b["ours_len"] != b["size"]:
        print(f"  note: our image is {b['ours_len']} bytes vs window {b['size']} — SIZE MISMATCH")
    if b["pass"]:
        print("  RESULT: PASS — byte-identical modulo relocations")
        return
    print(f"  RESULT: FAIL — {len(b['diffs'])} differing byte(s)")
    for i, (off, ogb, ourb, ins) in enumerate(b["diffs"][:16]):
        print(f"    +0x{off:04x}  og {ogb:02x}  ours {ourb:02x}   in: {ins}")
    if len(b["diffs"]) > 16:
        print(f"    ... {len(b['diffs']) - 16} more")
    if b["tail_pad_hint"]:
        print("  hint: every diff is trailing 90/CC on our side — our function is SHORTER than")
        print("        the OG window and dumpbin padding fills the gap. Check --og-size, or the")
        print("        code really is smaller (a skeleton insn-count diff will confirm which).")


# --- diagnostic layer: classify *why* a skeleton diff exists ------------------
# The verdict above is a byte-match, so a differing register is a real failure (it
# changes the ModRM byte), NOT noise. But in the 96-99% "register-chaos" tail it
# matters which KIND of difference you're looking at, because the fix differs:
#   REGISTER_ALLOC  same logic, compiler colored a value into another register
#                   -> steer allocation (operand order, temp lifetimes, /O flags).
#   CONTROL_FLOW    branch/call/ret or block structure differs (added/removed/
#                   reordered block) -> a real structural mismatch; fix source shape.
#   LOGIC           same control flow, same registers, different op/operand
#                   -> a genuine data/logic difference; fix the expression.
# One early REGISTER_ALLOC decision propagates through a loop body and drifts the
# rest of its disassembly, which READS as "the loop is broken". First-divergence
# tagging kills that cascade illusion: it names the ONE instruction where the two
# sides first parted and what kind of parting it was. Everything after the first
# divergence is downstream and should not be chased independently.

# GP sub-register -> (family, width-class). esp/ebp (sp/bp) are deliberately left
# out: they are structural (stack/frame) and must match by name, not be renamed.
# 'b' vs 'H' keeps al and ah in distinct width-classes (not a legal rename pair).
GP = {
    "eax": ("A", "d"), "ax": ("A", "w"), "al": ("A", "b"), "ah": ("A", "H"),
    "ebx": ("B", "d"), "bx": ("B", "w"), "bl": ("B", "b"), "bh": ("B", "H"),
    "ecx": ("C", "d"), "cx": ("C", "w"), "cl": ("C", "b"), "ch": ("C", "H"),
    "edx": ("D", "d"), "dx": ("D", "w"), "dl": ("D", "b"), "dh": ("D", "H"),
    "esi": ("S", "d"), "si": ("S", "w"),
    "edi": ("I", "d"), "di": ("I", "w"),
}
CF_MNEM = set(JCC.values()) | {
    "jmp", "call", "ret", "retn", "iret", "iretd", "jecxz", "jcxz",
    "loop", "loopd", "loope", "loopne", "loopz", "loopnz",
}
# split a normalized line into letter-runs and non-letter-runs; letter-runs that
# name a GP sub-register are the only tokens allowed to differ under a rename.
_TOK = re.compile(r"[a-z]+|[^a-z]+")


def _mnem(line: str) -> str:
    return line.split(" ", 1)[0]


def cf_sequence(skel: list[str]) -> list[str]:
    """The control-flow spine: just the branch/call/ret mnemonics, in order.
    Targets are masked, so this catches added/removed/reordered branches (the
    common CFG divergence), not pure retargeting -- labeled honestly as such."""
    return [_mnem(s) for s in skel if _mnem(s) in CF_MNEM]


def is_reg_rename(a: list[str], b: list[str]) -> bool:
    """True iff block `b` is block `a` under a *consistent* GP-register renaming
    and nothing else: same mnemonics, same operand structure, same widths, and a
    one-to-one family bijection holding across the whole block. Local (per-hunk),
    so it does not depend on global virtual numbering staying in sync."""
    if len(a) != len(b):
        return False
    fwd: dict[str, str] = {}
    rev: dict[str, str] = {}
    for la, lb in zip(a, b):
        ta, tb = _TOK.findall(la), _TOK.findall(lb)
        if len(ta) != len(tb):
            return False
        for xa, xb in zip(ta, tb):
            ga, gb = GP.get(xa), GP.get(xb)
            if ga and gb:
                if ga[1] != gb[1]:                    # widths must match
                    return False
                fa, fb = ga[0], gb[0]
                if fwd.get(fa, fb) != fb or rev.get(fb, fa) != fa:
                    return False                      # not a consistent bijection
                fwd[fa], rev[fb] = fb, fa
            elif xa != xb:                            # non-register text must be equal
                return False
    return True


def reg_virtualize(skel: list[str]) -> list[str]:
    """Rewrite GP registers to family slots V0,V1,... by first appearance (width
    preserved), so a whole-function consistent renaming collapses to identity.
    Caveat: numbering is positional, so an inserted/removed register use before a
    hunk desyncs later slots. A high register-normalized score is strong evidence
    of pure rename; a low one does NOT by itself prove a logic difference."""
    order: dict[str, int] = {}
    out = []
    for line in skel:
        pieces = []
        for tok in _TOK.findall(line):
            g = GP.get(tok)
            if g:
                fam, w = g
                order.setdefault(fam, len(order))
                pieces.append(f"V{order[fam]}{w}")
            else:
                pieces.append(tok)
        out.append("".join(pieces))
    return out


def classify_block(og_b: list[str], ours_b: list[str]) -> str:
    if og_b and ours_b and is_reg_rename(og_b, ours_b):
        return "REGISTER_ALLOC"
    if cf_sequence(og_b) != cf_sequence(ours_b):
        return "CONTROL_FLOW"
    return "LOGIC"


def _kind_hint(kind: str) -> str:
    return {
        "REGISTER_ALLOC": "  (recoverable — steer allocation, not logic)",
        "CONTROL_FLOW":   "  (structural — real mismatch, fix source shape)",
        "LOGIC":          "  (genuine data/operation difference)",
    }.get(kind, "")


def _interpret(comp: dict, cf_sim: float) -> list[str]:
    reg, cf, logic = comp["REGISTER_ALLOC"], comp["CONTROL_FLOW"], comp["LOGIC"]
    ins, dele = comp["INSERT(ours)"], comp["DELETE(og)"]
    if cf or cf_sim < 1.0 or ins or dele:
        return ["CONTROL-FLOW / STRUCTURAL divergence: a branch, call or block differs.",
                "This is the real mismatch class. Fix the FIRST divergence above and",
                "re-check — everything downstream of it is cascade, not independent bugs."]
    if logic:
        return ["Control flow and registers line up, but an op/operand differs — a",
                "genuine logic/data difference. Fix the expression, not the structure."]
    if reg:
        return ["Control flow matches and every diff is a consistent register RENAME.",
                "Bytes still differ (register choice lives in the ModRM byte), so the",
                "byte-match still FAILS — but this is NOT logic/CFG. Steer allocation:",
                "operand order, temp lifetimes, /O flags. Do not restructure."]
    return ["Diffs fall below the classifier's categories (likely residual formatting)."]


def _ratio(a: list[str], b: list[str]) -> float:
    return difflib.SequenceMatcher(None, a, b).ratio()


def report(og: list[str], ours: list[str], brief: bool = False, as_json: bool = False,
           bytes_res: dict | None = None) -> bool:
    """Print skeleton diagnostics (and the byte verdict if provided). Returns the overall
    verdict: the BYTE result when byte mode ran (authoritative), else the skeleton result."""
    same = (og == ours)
    verdict = bytes_res["pass"] if bytes_res is not None else same
    sm = difflib.SequenceMatcher(None, og, ours)
    skel_sim = sm.ratio()
    reg_sim = _ratio(reg_virtualize(og), reg_virtualize(ours))
    cf_og, cf_ours = cf_sequence(og), cf_sequence(ours)
    cf_sim = _ratio(cf_og, cf_ours) if (cf_og or cf_ours) else 1.0

    # Walk the diff once: build composition counts, first divergence, tagged lines.
    first = None                       # (og_line|None, ours_line|None, kind, i1, j1)
    comp = {"REGISTER_ALLOC": 0, "CONTROL_FLOW": 0, "LOGIC": 0,
            "INSERT(ours)": 0, "DELETE(og)": 0}
    tagged: list[tuple[str, str, str]] = []
    for tag, i1, i2, j1, j2 in sm.get_opcodes():
        if tag == "equal":
            continue
        og_b, ours_b = og[i1:i2], ours[j1:j2]
        if tag == "replace":
            kind = classify_block(og_b, ours_b)
            comp[kind] += max(len(og_b), len(ours_b))
        elif tag == "delete":
            kind = "CONTROL_FLOW" if cf_sequence(og_b) else "LOGIC"
            comp["DELETE(og)"] += len(og_b)
        else:  # insert
            kind = "CONTROL_FLOW" if cf_sequence(ours_b) else "LOGIC"
            comp["INSERT(ours)"] += len(ours_b)
        if first is None:
            first = (og_b[0] if og_b else None, ours_b[0] if ours_b else None, kind, i1, j1)
        tagged += [(kind, "<=", l) for l in og_b] + [(kind, "=>", l) for l in ours_b]

    if as_json:
        out = {
            "pass": verdict,
            "skeleton_pass": same,
            "og_insns": len(og), "ours_insns": len(ours),
            "skeleton_similarity": round(skel_sim, 4),
            "register_normalized_similarity": round(reg_sim, 4),
            "controlflow_similarity": round(cf_sim, 4),
            "composition": comp,
            "first_divergence": None if first is None else {
                "type": first[2], "og_index": first[3], "ours_index": first[4],
                "og": first[0], "ours": first[1],
            },
        }
        if bytes_res is not None:
            out["bytes"] = {
                "pass": bytes_res["pass"], "size": bytes_res["size"],
                "ours_len": bytes_res["ours_len"], "masked": bytes_res["masked"],
                "compared": bytes_res["compared"], "n_diffs": len(bytes_res["diffs"]),
                "tail_pad_hint": bytes_res["tail_pad_hint"],
                "first_diff": None if not bytes_res["diffs"] else {
                    "offset": bytes_res["diffs"][0][0],
                    "og": f"{bytes_res['diffs'][0][1]:02x}",
                    "ours": f"{bytes_res['diffs'][0][2]:02x}",
                    "insn": bytes_res["diffs"][0][3],
                },
            }
        print(json.dumps(out, indent=2))
        return verdict

    print(f"OG insns: {len(og)}   ours: {len(ours)}")
    print(f"  skeleton similarity     : {skel_sim*100:5.1f}%   (byte-match proxy — the verdict is on THIS)")
    print(f"  register-normalized     : {reg_sim*100:5.1f}%   (similarity ignoring register *naming*)")
    print(f"  control-flow similarity : {cf_sim*100:5.1f}%   (branch/call/ret spine only)")
    if same:
        print("SKELETON: PASS (skeleton-identical — necessary but NOT sufficient for byte-match)"
              if bytes_res is not None else
              "RESULT: PASS (skeleton-identical — run --bytes for the authoritative verdict)")
        if bytes_res is not None:
            print_bytes(bytes_res)
            if not bytes_res["pass"]:
                print("\n  NOTE: skeleton PASSes but bytes differ — the difference lives in material")
                print("  the skeleton masks: an immediate, a stack/struct displacement, a branch")
                print("  distance, or an encoding form. The byte offsets above point at it.")
        return verdict
    print("SKELETON: FAIL" if bytes_res is not None else "RESULT: FAIL")

    if first is not None:
        og_line = f"[#{first[3]}] {first[0]}" if first[0] is not None else "(none — ours has extra)"
        ours_line = f"[#{first[4]}] {first[1]}" if first[1] is not None else "(none — og has extra)"
        print("\nFIRST DIVERGENCE:")
        print(f"  OG   {og_line}")
        print(f"  ours {ours_line}")
        print(f"  type: {first[2]}{_kind_hint(first[2])}")

    print("\nDIFF COMPOSITION (instructions):")
    for k, v in comp.items():
        if v:
            print(f"  {k:<14}: {v}")

    print("\nINTERPRETATION:")
    for line in _interpret(comp, cf_sim):
        print(f"  {line}")

    if not brief:
        print("\n--- diff  (<= OG   => ours), tagged ---")
        for kind, arrow, line in tagged:
            print(f"  [{kind:<14}] {arrow} {line}")
    if bytes_res is not None:
        print_bytes(bytes_res)
        if bytes_res["pass"]:
            print("\n  NOTE: bytes PASS while the skeleton FAILs — that means the skeleton")
            print("  normalization is over-strict for this function (a rendering split the")
            print("  masking rules don't cover yet). The byte verdict wins; fix norm_insn.")
    return verdict


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--src", help="reconstructed source file to compile")
    ap.add_argument("--func", help="dumpbin label of our function (e.g. _MEM_Alloc)")
    ap.add_argument("--backend", choices=["rtm", "sp5", "base", "pack", "pack5", "sp5fe-pack"], default="base",
                    help="C++ back-end: rtm=VC6 RTM (8168), sp5=SP5 (8966, OG dominant), "
                         "base=SP6 (9782), pack=Vcpp (8943), pack5=vcpp5 (9044); "
                         "sp5fe-pack=DIAGNOSTIC mix (sp5 front-end + pack c2)")
    ap.add_argument("--flags", default=DEFAULT_FLAGS, help="cl.exe flags (quoted)")
    ap.add_argument("--inc", action="append", default=[], help="extra INCLUDE dir (repeatable)")
    ap.add_argument("--og-va", help="OG function virtual address, e.g. 0x004a41d0")
    ap.add_argument("--og-size", help="OG function size in bytes, e.g. 0x84")
    ap.add_argument("--og-lst", help="pre-saved OG disassembly listing instead of slicing the exe")
    ap.add_argument("--match-file", help="golden path (default <src-dir>/<func>.match)")
    ap.add_argument("--bless", action="store_true", help="write the OG skeleton as the golden")
    ap.add_argument("--dump-og", action="store_true", help="print the OG skeleton and exit")
    ap.add_argument("--bytes", action="store_true", dest="bytes_",
                    help="byte-level verification: raw obj bytes vs OG bytes with reloc sites "
                         "masked — the AUTHORITATIVE verdict (needs --og-va/--og-size, or a "
                         "byte golden written by a prior --bless with --og-va/--og-size)")
    ap.add_argument("--brief", action="store_true",
                    help="scores + verdict + first divergence only; suppress the tagged full diff")
    ap.add_argument("--json", action="store_true",
                    help="emit scores, composition and first-divergence as JSON (for batch tooling)")
    a = ap.parse_args()

    og_skel: list[str] | None = None
    og_img: bytes | None = None
    if a.og_lst:
        og_skel = normalize_all([INSN.match(l).group(3) for l in open(a.og_lst, encoding="utf-8") if INSN.match(l)])
    elif a.og_va and a.og_size:
        og_skel = normalize_all(extract_va_range(og_disasm_cached(), int(a.og_va, 16), int(a.og_size, 16)))
        if a.bytes_ or a.bless:
            og_img = exe_bytes(int(a.og_va, 16), int(a.og_size, 16))

    if a.dump_og:
        if og_skel is None:
            fail("--dump-og needs --og-va/--og-size or --og-lst")
        print("\n".join(og_skel))
        return 0

    # C++ dumpbin labels contain ? and @ (illegal in Windows filenames), so sanitize
    # when deriving the default golden path.
    safe_func = re.sub(r"[^A-Za-z0-9._-]", "_", a.func) if a.func else None
    # Golden path must be src/<tu>/goldens/, which is the ONLY place verify_tu.goldens_for() and
    # audit_bytematch look. Same bug as match_function_2.py, fixed 2026-07-29 — see the long note there.
    match_file = a.match_file or (
        os.path.join(os.path.dirname(a.src), "goldens", f"{safe_func}.match")
        if a.src and safe_func else None)
    if a.bless and match_file:
        os.makedirs(os.path.dirname(match_file), exist_ok=True)

    if a.bless:
        if og_skel is None:
            fail("--bless needs an OG source (--og-va/--og-size or --og-lst)")
        if not match_file:
            fail("--bless needs --match-file or --src/--func")
        with open(match_file, "w", encoding="utf-8") as f:
            f.write("\n".join(og_skel))
        print(f"blessed golden ({len(og_skel)} insns) -> {match_file}")
        if og_img is not None:
            bf = match_file + ".bytes"
            with open(bf, "w", encoding="utf-8") as f:
                f.write(og_img.hex())
            print(f"blessed byte golden ({len(og_img)} bytes) -> {bf}")
        return 0

    if og_skel is None:                 # regression mode: load golden
        if not (match_file and os.path.exists(match_file)):
            fail("no OG source given and no golden found; pass --og-va/--og-size or --bless first")
        og_skel = open(match_file, encoding="utf-8").read().splitlines()

    if a.bytes_ and og_img is None:              # regression mode: load byte golden
        bf = (match_file + ".bytes") if match_file else None
        if not (bf and os.path.exists(bf)):
            fail("--bytes needs --og-va/--og-size, or a byte golden "
                 "(re-run --bless with --og-va/--og-size to create one)")
        og_img = bytes.fromhex(open(bf, encoding="utf-8").read().strip())

    if not (a.src and a.func):
        fail("need --src and --func to compile and compare ours")
    obj = compile_obj(a.src, a.backend, a.flags, a.inc)
    dis = disasm(obj, a.backend)
    og_size = int(a.og_size, 16) if a.og_size else (len(og_img) if og_img is not None else None)
    ours_skel = normalize_all(extract_obj_func(dis, a.func, og_size))
    bytes_res = byte_verify(obj, a.func, og_img, dis) if (a.bytes_ and og_img is not None) else None
    ok = report(og_skel, ours_skel, brief=a.brief, as_json=a.json, bytes_res=bytes_res)
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
