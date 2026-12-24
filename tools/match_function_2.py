#!/usr/bin/env python3
"""match_function.py - static OG-vs-ours instruction-skeleton matcher for the LEGO Racers 2
byte-match decomp (MSVC 6.0 / Processor Pack toolchain).

Pipeline:
  1. Compile a reconstructed source file to a .obj with the vendored VC6 toolchain
     (SP6 driver + optional Processor Pack back-end), using pinned flags.
  2. Disassemble our function out of the .obj with dumpbin /disasm.
  3. Disassemble the OG function out of `LEGO Racers 2.exe` over [--og-va, --og-va+--og-size)
     (cached), OR read a pre-saved listing via --og-lst.
  4. Normalize both to an instruction skeleton (ONLY relocation-class operands masked: symbols,
     absolute VAs >= image base, branch targets; small immediates and [reg+disp] displacements
     stay LITERAL, per-instruction byte length is part of the skeleton) and diff them.
  5. Byte layer: once the skeletons align 1:1, every instruction whose skeleton contains no mask
     (#) must be byte-identical; masked instructions carry a relocation/address operand and are
     verified by length only. PASS = skeleton match AND byte layer clean, which is the real
     "byte-identical modulo relocations".

This is the byte-accurate successor to the original all-immediates-masked skeleton: a wrong struct
offset (`[esi+14h]` vs `[esi+18h]`), a wrong immediate (`push 5` vs `push 7`) or a short-vs-near
encoding drift now surface as diffs instead of hiding behind `#`.

Golden formats (backward compatible):
  * v2 (`#match-v2` header, `bytes skel` per line) — written by --bless; carries the byte layer.
  * v1 (legacy, skeleton-only, all-immediates masked) — the ~1000 pre-existing goldens. Loaded
    under the PRESERVED legacy normalization so they keep passing unchanged; re-bless to upgrade.

Score provenance (added 2026-10-20, additive): every run prints one `INSN COUNTS:` line with the
structured OG-vs-ours instruction counts (og, ours, delta, counts-agree, matched, changed, and
whether the BYTE LAYER is even reachable), and one `SOURCE sha256:` line giving the sha256 of the
exact translation-unit bytes handed to cl.exe, so a score is attributable to a source tree. Both
are also in --json as the `counts` and `source` objects; a bless prints/echoes the same hash so the
golden it writes is attributed to a tree (the golden FILE format is unchanged). `changed` equals the
sum of the DIFF COMPOSITION buckets by construction, and `counts-agree=no` means the two sides are
not index-alignable, so the row is NOT a bless candidate (no STRICT/BYTEDIFF verdict is reachable).

Examples:
  # Compare our func against the OG live, print the diff (byte layer active):
  python tools/match_function_2.py --src src/mem/mem.c --func _MEM_Alloc \\
      --og-va 0x004a41d0 --og-size 0x84
  # Bless the OG skeleton+bytes as a v2 golden once the diff is clean:
  python tools/match_function_2.py --src src/mem/mem.c --func _MEM_Alloc \\
      --og-va 0x004a41d0 --og-size 0x84 --bless
  # Later regression check (no --og needed; uses the golden):
  python tools/match_function_2.py --src src/mem/mem.c --func _MEM_Alloc
  # Try the Processor Pack back-end instead of the SP6 base:
  python tools/match_function_2.py ... --backend pack
  # Sanity: dump the OG skeleton for a range without compiling anything:
  python tools/match_function_2.py --og-va 0x004a41d0 --og-size 0x84 --dump-og
"""
from __future__ import annotations
import bisect
import argparse, difflib, functools, hashlib, json, os, re, shutil, struct, subprocess, sys, tempfile

try:
    import ledger_vendor as LV    # VENDORED-row predicate (stdlib-only; spec 2026-10-16)
except ImportError:               # imported by a tool that did not put tools/ on sys.path
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import ledger_vendor as LV

try:
    import jumptable as JT        # inline switch tables -> checked dd/db data lines
except ImportError:
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import jumptable as JT
try:
    import winexec as WX          # Wine launcher for macOS/Linux (identity on Windows)
except ImportError:
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import winexec as WX
try:
    import safe_write as SW       # atomic, verified, NON-EMPTY writes (see its module docstring)
except ImportError:               # imported by a tool that did not put tools/ on sys.path
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import safe_write as SW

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
# Platform SDK Feb 2003 (last VC6-compatible PSDK): ONLY headers VC98/DX8 lack (ShFolder.h), so it shadows
# nothing; third on INCLUDE. Provenance: docs/reference/psdk-feb2003/README.md.
PSDK_INC = os.path.join(ROOT, "docs", "reference", "psdk-feb2003", "Include")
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

# Every bless copies the golden it is about to replace here FIRST (safe_write backs up strictly
# before the atomic swap). Deliberately OUTSIDE the repo: src/<tu>/goldens/ is scanned by name, and
# a bless must never litter the oracle directory -- but a v2 golden IS the byte oracle, so a bad
# re-bless has to stay recoverable.
GOLDEN_BACKUPS = os.path.join(CACHE, "golden-backups")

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
       "jp": "jp", "jpe": "jp", "jnp": "jnp", "jpo": "jnp",
       # BUG FIXED 2026-12-20: the sign/overflow branches were missing, so they never entered CF_MNEM and
       # their TARGETS were not masked -- the obj printed a section offset (`js 1070`) against the exe's
       # masked VA (`js #`): a phantom diff on every js/jns, an off-by-N masked-operand count in
       # accept_near T6, and the branch missing from the control-flow spine. Found on
       # cEffectFlameTrails::RenderDirectly 0x00476220 (`0f 88 9d 02 00 00` both sides, byte-identical).
       "js": "js", "jns": "jns", "jo": "jo", "jno": "jno"}

# Numbers >= this are treated as image VAs (resolved addresses -> masked). Default PE image
# base; everything below (struct offsets, small immediates, obj section offsets in non-branch
# operands) stays literal and must MATCH. Residual hole: a genuine 32-bit constant >= 0x400000
# (e.g. a float bit pattern) is masked on both sides and only length-verified.
ADDR_MASK_MIN = 0x00400000
# Control-flow mnemonics (post-JCC-canonicalization). Used by the diagnostic layer below AND by
# norm_insn: branch/call TARGETS are always masked (obj prints section offsets < ADDR_MASK_MIN,
# the exe prints VAs -- same bytes, different rendering). ret is deliberately NOT target-masked:
# `ret 4` vs `ret 8` is a real byte/ABI difference and must stay literal.
CF_MNEM = set(JCC.values()) | {
    "jmp", "call", "ret", "retn", "iret", "iretd", "jecxz", "jcxz",
    "loop", "loopd", "loope", "loopne", "loopz", "loopnz",
}
CF_TARGET_MASK = CF_MNEM - {"ret", "retn", "iret", "iretd"}
GOLDEN_MAGIC = "#match-v2"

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


def require_live_source(src: str) -> None:
    """ZERO-SOURCE GUARD: refuse a missing or 0-byte source BEFORE any toolchain process runs.

    Measured 2026-10-17: src/brick/BrickBuilder.cpp was truncated to 0 bytes by an agent script of
    the form  open(p, "wb").write(<expr>)  -- CPython evaluates `open(p,"wb")` (which truncates the
    file to 0) BEFORE it evaluates <expr>; <expr> raised KeyError, the write never happened, and
    53,934 B became 0. cl.exe compiles an empty TU "successfully", so this sweep printed a plausible
    pass/fail split and the data loss read as a regression for ~20 minutes. A tool that reports
    failures instead of "I could not read the input" HIDES data loss, so every entry point calls
    this first and aborts (exit 2) before CL.EXE / LINK / CVTRES / DUMPBIN can be invoked.
    """
    if not os.path.isfile(src):
        fail(f"ZERO-BYTE SOURCE: {src} does not exist -- refusing to sweep")
    size = os.path.getsize(src)
    if size == 0:
        fail(f"ZERO-BYTE SOURCE: {src} is 0 bytes -- source is empty -- refusing to sweep "
             f"(data loss? restore it first: docs/evidence/_audit/incident-2026-10-17-brickbuilder/)")


def bless_dup_guard(og_va: str | None, src: str | None, match_file: str, allow_dup: bool) -> None:
    """Refuse to bless an OG address that status.json already records as reconstructed in a DIFFERENT
    src file -- the double-reconstruction that the render/textures de-dup unwound (a god-object method
    reconstructed once per .obj TU under diverging names). Address is the only stable identity, so the
    guard keys on --og-va. No status.json / no --og-va -> no-op; --allow-dup suppresses ONLY the
    different-src double-reconstruction check, never the VENDORED check. See
    docs/ai/kickoff-textures-render-dedup.md and tools/check_dup_addr.py (the periodic backstop)."""
    if not og_va:
        return
    status_path = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")
    if not os.path.exists(status_path):
        return
    try:
        key = "0x%08x" % int(og_va, 16)
    except ValueError:
        return
    try:
        funcs = json.load(open(status_path, encoding="utf-8")).get("functions", {})
    except (OSError, ValueError):
        return
    e = funcs.get(key)
    if not e:
        return
    if LV.is_vendor(e):
        fail(f"refusing to bless {key}: status.json rows it as VENDORED "
             f"(owner {e.get('owner') or 'unset'}, size {e.get('pc_size')}). Vendored third-party "
             f"bytes are not a reconstruction target and must never carry a golden -- the byte gate "
             f"would then try to compile vendor bytes and FAIL forever. --allow-dup does not bypass "
             f"this. If this address is really game code, re-state the row first, citing evidence.")
    if allow_dup:
        return

    def _n(p: str | None) -> str:
        return os.path.normpath(p).replace("\\", "/").lower() if p else ""

    owner_src = e.get("src")
    if e.get("state") in {"DONE", "REIMPLEMENTED", "DECOMPILED"} and owner_src and src \
            and _n(owner_src) != _n(src):
        fail(f"refusing to bless {key}: status.json already owns it under {owner_src} "
             f"(state {e.get('state')}, golden {e.get('golden')}), but --src is {src}. "
             f"This is the double-reconstruction guard -- one OG .obj = one src file. Reconcile "
             f"first (audit BY ADDRESS across both files), or pass --allow-dup for an intentional fold.")


def _disp32_sign_fix(ops: str) -> str:
    """dumpbin renders a NEGATIVE disp32 inside a memory operand as UNSIGNED (`[...+0FFFFFF6Ch]`) when
    disassembling the linked EXE, but SIGNED (`[...-94h]`) when disassembling an OBJ -- the SAME bytes,
    a different sign glyph. Rewrite the exe's unsigned form to the signed magnitude so the two agree.
    disp32-SPECIFIC (bit 31 set); a disp8 negative like `[ebp-8]` is already signed on both sides and
    is left untouched, so the `[ebp-#]`/`[ebp-8]` goldens stay valid. Must run BEFORE number masking.
    (cEventList::End is byte-IDENTICAL 8D 9C 91 6C FF FF FF on both sides but mis-scores without this.)"""
    def _fix(m):
        raw = int(m.group(2), 16)
        if not 0x80000000 <= raw <= 0xffffffff:
            return m.group(0)
        mag = "%x" % (0x100000000 - raw)
        # A magnitude whose top nibble is a letter becomes a LETTER-initial token ("-c3b4h").
        # NUM only recognises a number that starts with a digit, so such a token falls through to
        # IDENT and is masked to "#", while the obj side (dumpbin prints "-0C3B4h", always
        # digit-initial) keeps its literal decimal -- same bytes, guaranteed false divergence.
        # dumpbin/MASM keep hex tokens digit-initial for exactly this reason; mirror that here.
        if mag[0] in "abcdef":
            mag = "0" + mag
        return "[%s-%sh]" % (m.group(1), mag)

    return re.sub(r"\[([^\][]*?)\+\s*([0-9a-f]+)h\]", _fix, ops)


@functools.lru_cache(maxsize=None)      # a pure function of the text; a sweep normalises the same lines many times
def norm_insn(text: str) -> str:
    """Normalize one disassembled instruction to a STRICT skeleton line (byte-match proxy).

    Only relocation-class operands are masked to `#`: symbols, absolute VAs >= ADDR_MASK_MIN, and
    branch/call targets. Struct displacements, immediates, `ret N`, scale factors stay LITERAL
    (canonicalized to decimal) and must MATCH -- a wrong offset/constant is a wrong byte and fails."""
    text = text.split(";", 1)[0].strip().lower()      # drop trailing comments
    if not text:
        return ""
    parts = text.split(None, 1)
    mnem = JCC.get(parts[0], parts[0])
    ops = parts[1] if len(parts) > 1 else ""
    # Strip default-segment overrides dumpbin prints for absolute addressing in the linked exe
    # (ds:/es:/cs:/ss:) but not for symbol relocations in an obj -- same bytes. Keep fs:/gs:.
    ops = re.sub(r"\b(ds|es|cs|ss):", "", ops)
    # "offset X" (address-of) is an address/relocation, not logic. Same opcode bytes; mask the keyword.
    ops = re.sub(r"\boffset\b", "", ops)
    ops = _disp32_sign_fix(ops)                        # exe unsigned disp32 -> obj signed (before NUM)

    # SELECTIVE number handling -- this is what makes the skeleton a byte-match proxy instead of a
    # logic-match proxy. dumpbin /disasm prints all numbers in hex, so parse base-16 unconditionally.
    def _num(m: "re.Match[str]") -> str:
        tok = m.group(0)
        v = int(tok[:-1] if tok[-1] in "hH" else tok, 16)
        # CF target masking applies only to BARE operands (direct near/short targets). Numbers inside
        # brackets of a jmp/call (SIB scale, jump-table displacement) follow the normal threshold rule.
        in_brackets = ops.count("[", 0, m.start()) > ops.count("]", 0, m.start())
        if v >= ADDR_MASK_MIN or (mnem in CF_TARGET_MASK and not in_brackets):
            return "#"
        return str(v)
    ops = NUM.sub(_num, ops)
    ops = re.sub(r"\b(short|near|far)\b", "", ops)     # TEXT only -- encoding size is in the |N field
    ops = IDENT.sub(lambda m: m.group(0)
                    if m.group(0) in REGS or m.group(0) in KEYWORDS else "#", ops)
    # A mangled-symbol operand contains embedded digits, so NUM splits it into adjacent `#` while a
    # raw address yields one `#`. Both are a single masked address reference -- collapse `#` runs.
    ops = re.sub(r"#+", "#", ops)
    # `disp[reg]` / `sym[reg]` (obj symbol-reloc / based) vs the exe's INFIX `[reg+disp]` -- same bytes.
    # After masking both to `#`, fold `#[...]` into `[...+#]` so the two renderings compare equal.
    ops = re.sub(r"#\[([^\][]+)\]", r"[\1+#]", ops)
    # A scaled-index memory operand with no base register always encodes a disp32, so `[reg*#]`
    # (obj: table at reloc offset 0) and `[reg*#+#]` (exe: absolute table addr) are the same bytes.
    ops = re.sub(r"\[(\w+\*(?:#|\d+))\]", r"[\1+#]", ops)
    # A NO-BASE absolute memory operand `[disp]` (nothing but a number in the brackets) is a global /
    # relocation reference: the linked exe shows the resolved VA (masked as >= image base) while the obj
    # shows the reloc ADDEND, which can be small (a global at section offset 0 -> `[16]`). Mask the bare
    # displacement so the two renderings agree. `[reg+disp]` struct offsets keep their literal (a register
    # is present), so this does NOT weaken struct-offset checking.
    ops = re.sub(r"\[-?\d+\]", "[#]", ops)
    ops = re.sub(r"\s+", " ", ops).strip()
    ops = re.sub(r"\s*,\s*", ",", ops)
    return f"{mnem} {ops}".strip()


def norm_insn_legacy(text: str) -> str:
    """LEGACY normalization: masks ALL numbers (addresses, displacements, immediates) to `#`. This is
    the pre-byte-layer skeleton that the ~1000 v1 goldens were blessed under; kept verbatim so those
    goldens keep passing in regression mode. Do not use for new work -- it is blind to wrong immediates
    and struct offsets (`[esi+14h]` == `[esi+18h]`)."""
    text = text.split(";", 1)[0].strip().lower()
    if not text:
        return ""
    parts = text.split(None, 1)
    mnem = JCC.get(parts[0], parts[0])
    ops = parts[1] if len(parts) > 1 else ""
    ops = re.sub(r"\b(ds|es|cs|ss):", "", ops)
    ops = re.sub(r"\boffset\b", "", ops)
    ops = _disp32_sign_fix(ops)
    ops = NUM.sub("#", ops)                            # addresses / disps / immediates all masked
    ops = re.sub(r"\b(short|near|far)\b", "", ops)
    ops = IDENT.sub(lambda m: m.group(0)
                    if m.group(0) in REGS or m.group(0) in KEYWORDS else "#", ops)
    ops = re.sub(r"#+", "#", ops)
    ops = re.sub(r"#\[([^\][]+)\]", r"[\1+#]", ops)
    ops = re.sub(r"\[(\w+\*#)\]", r"[\1+#]", ops)
    ops = re.sub(r"\s+", " ", ops).strip()
    ops = re.sub(r"\s*,\s*", ",", ops)
    return f"{mnem} {ops}".strip()


def run(cmd: list[str], cwd: str | None = None, env: dict | None = None) -> subprocess.CompletedProcess:
    # macOS/Linux: .exe commands go through Wine (tools/winexec.py); identity on Windows.
    cmd, env = WX.wrap(cmd, env)
    if WX.POSIX:
        return subprocess.run(cmd, cwd=cwd, env=env, text=True, capture_output=True, errors="replace")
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


# The repo header spine, injected into EVERY compile (see compile_obj). Added 2026-10-20 by
# hk-fail-loud-when-inc-is-missing-in-byte-verifiers: none of the three byte verifiers defaulted
# --inc, and an --inc-less run does not fail loudly -- it dies C1083, then audit_bytematch counts
# the goldens of a TU that was NEVER COMPILED as NOLABEL and reports a false GATE FAIL (measured:
# 54 spurious NOLABEL on src/render). Defaulting it here, at the single choke point all three tools
# share, makes the omission harmless. Measured on this tree: include/ (200 files) shares ZERO
# filenames with the vendored DX8 include (116) and VC98 include (971), and it is appended AFTER
# both, so for any invocation that already passed --inc this changes nothing at all.
REPO_INC = os.path.join(ROOT, "include")

# A compile that never happened licenses NO verdict. Deliberately NOT a SystemExit: the sweep tools
# swallow SystemExit per translation unit (audit_bytematch prints "(compile failed)" and carries on
# into NOLABEL), which is exactly how a missing include dir became a VERDICT. Deriving from
# RuntimeError means it escapes those handlers and aborts the run.
class ToolchainSetupError(RuntimeError):
    """cl.exe could not start on the source at all because the INVOCATION was wrong."""


_MISSING_INCLUDE = re.compile(r"C1083:.*?Cannot open include file: '([^']+)", re.I)


def _abs_inc(p: str) -> str:
    """Resolve a --inc dir against the repo root. compile_obj runs cl.exe with cwd=work (the %TEMP%
    cache build dir) and passes these dirs through the INCLUDE env var, so a RELATIVE --inc silently
    resolves inside the cache dir and the compile dies with C1083 on the first #include.
    verify_tu.py and audit_bytematch.py already abspath their --inc; doing it here makes all three
    tools behave the same regardless of the cwd the tool was invoked from."""
    return p if os.path.isabs(p) else os.path.join(ROOT, p)


# ---------------------------------------------------------------------------------------------
# SOURCE PROVENANCE (added 2026-10-20, hk-match-function-2-print-source-sha256).
# The harness prints scores but used to print NOTHING about the tree it scored, so two scores on
# the same address could not be attributed to different source states: a banked "58.9 %" and a
# re-measured "46.4 %" were both on the record and neither was reproducible on demand. Every score
# this tool prints is now stamped with the sha256 of the EXACT translation-unit bytes handed to
# cl.exe (the file `compile_obj` passes by absolute path -- cl.exe reads no other user bytes; the
# headers it also reads live under include/ + the vendored SDK and are covered by their own
# Get-FileHash, not by this hash). ADDITIVE ONLY: nothing here changes a skeleton, a byte, a
# verdict, the golden file FORMAT, or the order/meaning of any pre-existing output line.
SOURCE_PROVENANCE: dict = {}    # obj path -> provenance dict, recorded by compile_obj()


def source_provenance(src: str | None, backend: str = "", flags: str = "") -> "dict | None":
    """sha256 + size of the source bytes a compile/run is attributable to. None when no source
    was given (a bless can run on --match-file alone) or the file cannot be read."""
    if not src:
        return None
    p = os.path.abspath(src)
    try:
        with open(p, "rb") as f:
            data = f.read()
    except OSError:
        return None
    return {"file": src, "abs_path": p, "sha256": hashlib.sha256(data).hexdigest(),
            "bytes": len(data), "backend": backend or None, "flags": flags or None}


def provenance_line(prov: dict | None) -> str:
    """One-line human rendering of a provenance dict (empty string when there is none)."""
    if not prov:
        return ""
    return (f"SOURCE sha256: {prov['sha256']}  bytes={prov['bytes']}  file={prov['file']}"
            + (f"  backend={prov['backend']}" if prov.get("backend") else "")
            + (f"  flags={prov['flags']}" if prov.get("flags") else ""))


def _include_path(extra_inc: list[str]) -> str:
    """The INCLUDE value handed to cl.exe, in priority order: DX8, VC98 SDK, then every --inc.

    DX8 BEFORE the VC6 SDK. The VC98 include dir ships its own DINPUT.H pinned to
    DIRECTINPUT_VERSION 0x0500, which has no IDirectInputDevice8; with SP6_INC first it SHADOWED the
    vendored DX8 dinput.h (HEADER_VERSION 0x0800) and every DirectInput TU failed to compile -- so
    src/dinput/* (27 goldens) and the cForceEffect COM-vcall goldens were never regression-checked by
    verify_tu OR audit_bytematch (they landed in the counted-but-not-failed NOLABEL bucket).
    DX8-first is also the historically correct order for a DX8-era game: the SDK headers are meant to
    shadow the older ones the compiler shipped with. Verified 2026-07-21: with this order the two
    DirectInput TUs compile clean (rc=0), and a full `audit_bytematch --all` re-run shows no other TU
    changed (same BYTE-OK count, still 0 STRICT/BYTEDIFF/SLICE).

    Split out of compile_obj (2026-10-20) so the ordering and the REPO_INC default can be asserted
    without invoking cl.exe -- compile_obj deletes <cache>/build/<basename>.obj, which every variant
    of that basename SHARES, so it can never be exercised speculatively while the build lock is held.
    """
    dirs = [os.path.join(DX8, "include"), SP6_INC, PSDK_INC] + [_abs_inc(x) for x in (extra_inc or [])]
    if os.path.isdir(REPO_INC) and not any(os.path.normcase(x) == os.path.normcase(REPO_INC) for x in dirs):
        dirs.append(REPO_INC)   # LAST: DX8 still shadows VC98, and an explicit --inc still wins
    return os.pathsep.join(dirs)


def _compile_failure(src: str, backend: str, flags: str, inc: str, out: str) -> "NoReturn":
    """Turn a compile that produced NO obj into the right kind of noise.

    C1083 (a header that could not be found) means the INVOCATION was wrong or the source references
    a header that does not exist yet. Either way no object file exists, so every verdict the sweep
    would otherwise derive for that TU is unfounded -- it must abort, not become NOLABEL.
    """
    missing = _MISSING_INCLUDE.search(out)
    if missing:
        raise ToolchainSetupError(
            "COMPILE FAILED - cl.exe never produced an obj (C1083)\n"
            "  source   : %s\n"
            "  missing  : %s\n"
            "  INCLUDE  : %s\n"
            "  backend  : %s   flags: %s\n"
            "  This is a TOOLCHAIN INVOCATION failure, not a result. No skeleton, no byte, no "
            "NOLABEL/NOINFO/STRICT verdict from this run describes any golden, and none may be "
            "recorded from it. Either the TU needs an include dir outside %s, or the source "
            "#includes a header that does not exist yet (a real finding - say so, do not "
            "gate with it)." % (src, missing.group(1), inc, backend, flags, REPO_INC))
    fail("compile failed:\n" + out)


def compile_obj(src: str, backend: str, flags: str, extra_inc: list[str], *, work_dir=None) -> str:
    require_live_source(src)   # ZERO-SOURCE GUARD: nothing is compiled, no toolchain is staged
    binp = toolchain_bin(backend)
    work = work_dir or BUILD_DIR
    os.makedirs(work, exist_ok=True)
    obj = os.path.join(work, os.path.splitext(os.path.basename(src))[0] + ".obj")
    if os.path.exists(obj):
        os.remove(obj)
    # Stamp the provenance BEFORE invoking cl.exe: this is the byte state the resulting .obj --
    # and therefore every score printed from it -- is attributable to.
    SOURCE_PROVENANCE[obj] = source_provenance(src, backend, flags)
    inc = _include_path(extra_inc)
    env = dict(os.environ, PATH=binp + os.pathsep + os.environ.get("PATH", ""),
               INCLUDE=inc, LIB=os.pathsep.join([SP6_LIB, os.path.join(DX8, "lib")]))
    cmd = [os.path.join(binp, "CL.EXE")] + flags.split() + [f"/Fo{WX.wp(obj)}", WX.wp(os.path.abspath(src))]
    r = run(cmd, cwd=work, env=env)
    if r.returncode != 0 or not os.path.exists(obj):
        _compile_failure(src, backend, flags, inc, (r.stdout + r.stderr).strip())
    return obj


def disasm(path: str, backend: str = "base") -> list[str]:
    binp = toolchain_bin(backend)
    env = dict(os.environ, PATH=binp + os.pathsep + os.environ.get("PATH", ""))
    r = run([os.path.join(binp, "DUMPBIN.EXE"), "/disasm", WX.wp(os.path.abspath(path))], env=env)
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


def extract_obj_func(lines: list[str], func: str, og_size: int | None = None, to_end: bool = False) -> list:
    """Pull the instructions of `func` (a dumpbin label) out of an obj disassembly.

    MSVC internal labels ($Lnnnn, $SGnnnn, ... — always `$`-prefixed) are NOT function
    boundaries: they appear inside any function with a jump-table `switch` or an inline
    string/jump table. Only a real symbol label ends the function. When og_size is given,
    the capture is additionally bounded to that many bytes from the function's first
    instruction, which drops an inline jump table / trailing pad that dumpbin would
    otherwise decode as junk instructions (the OG side is byte-sliced, so it has none).

    `to_end` (owner OK 24.12.2026, matcher-tail-cut): when OURS is a little longer than retail, og_size cuts its
    last instructions off and the lost `ret` reads as a control-flow difference (0x00477830). If the window ends
    before an unconditional end (ret/jmp), the following instructions up to the first one are kept as well, at most
    16 bytes and never past a label (a jump table starts at one). Only the single-function matcher asks for it.

    Returns (addr, hex_bytes, text) per instruction."""
    out, capturing, base = [], False, None
    tail, tail_open = [], to_end
    for ln in lines:
        m = LABEL.match(ln)
        if m:
            if base is not None and og_size is not None and out and out[-1][0] - base + len(out[-1][1]) // 2 >= og_size:
                tail_open = False
            if m.group(1).startswith("$"):
                continue                       # internal label: not a function boundary
            capturing = (m.group(1) == func)
            base = None
            continue
        if capturing:
            mi = INSN.match(ln)
            if mi:
                addr = int(mi.group(1), 16)
                if base is None:
                    base = addr
                if og_size is not None and addr - base >= og_size:
                    ends = lambda i: i[2].split(None, 1)[0].lower() in ("ret", "retn", "jmp")
                    if tail_open and out and not ends(out[-1]) and addr - base < og_size + 16:
                        tail.append((addr, mi.group(2).replace(" ", "").lower(), mi.group(3)))
                        if ends(tail[-1]):
                            out += tail
                            capturing = False
                        continue
                    capturing = False          # past the function's byte window
                    continue
                out.append((addr, mi.group(2).replace(" ", "").lower(), mi.group(3)))
    # Drop trailing inter-function alignment padding (nop / int3 / npad). The OG side
    # is sliced to the exact function size and has none, so leaving padding here would
    # cause spurious skeleton diffs.
    while out and norm_insn(out[-1][2]).split(" ", 1)[0] in ("nop", "int3", "npad"):
        out.pop()
    if not out:
        labels = sorted({LABEL.match(l).group(1) for l in lines if LABEL.match(l)})
        fail(f"function label {func!r} not found in obj. Labels present: {', '.join(labels) or '(none)'}")
    return out


# PERFORMANCE (02.12.2026): the gate called extract_va_range once per golden on the WHOLE-EXE listing
# (~430k lines), regex-matching every line each time -- profiled at 95% of audit_bytematch's wall time
# (13.8M regex calls for one 32-golden dir; cl.exe was 0.44 s of 40 s). Large listings are now parsed ONCE
# into an address index and sliced by bisect. The result is IDENTICAL by construction: the same INSN parse,
# the same [va, va+size) predicate, and the selected instructions are returned in their ORIGINAL listing
# order (positions re-sorted), exactly as the linear scan produced them. tools/selftest_va_index.py checks it
# against the linear scan (sampled ledger, random and edge ranges). Small listings (one obj) keep the plain scan.
_VA_INDEX_MIN_LINES = 20000
_VA_INDEX: dict = {}


def _extract_va_range_linear(lines: list[str], va: int, size: int) -> list:
    out = []
    for ln in lines:
        mi = INSN.match(ln)
        if not mi:
            continue
        addr = int(mi.group(1), 16)
        if va <= addr < va + size:
            out.append((addr, mi.group(2).replace(" ", "").lower(), mi.group(3)))
    return out


def _va_index(lines: list[str]):
    ent = _VA_INDEX.get(id(lines))
    if ent is not None and ent[0] is lines and ent[1] == len(lines):
        return ent
    parsed = []
    for ln in lines:
        mi = INSN.match(ln)
        if mi:
            parsed.append((int(mi.group(1), 16), mi.group(2), mi.group(3)))
    order = sorted(range(len(parsed)), key=lambda i: parsed[i][0])
    addrs = [parsed[i][0] for i in order]
    ent = (lines, len(lines), parsed, order, addrs)
    if len(_VA_INDEX) >= 4:            # a process only ever holds one or two whole-exe listings
        _VA_INDEX.clear()
    _VA_INDEX[id(lines)] = ent
    return ent


def _extract_va_range_linear_index(lines: list[str], va: int, size: int) -> list:
    """The indexed slice of the whole-exe listing, exactly as the sweep decoded it."""
    import bisect
    _, _, parsed, order, addrs = _va_index(lines)
    lo, hi = bisect.bisect_left(addrs, va), bisect.bisect_left(addrs, va + size)
    return [(parsed[i][0], parsed[i][1].replace(" ", "").lower(), parsed[i][2])
            for i in sorted(order[lo:hi])]


_REDECODED: dict = {}


def redecode_va_range(va: int, size: int) -> list:
    """extract_va_range's result for one retail function, decoded from its own start address."""
    key = (va, size)
    if key not in _REDECODED:
        import og_reslice
        _REDECODED[key] = _extract_va_range_linear(og_reslice.reslice(va, size), va, size)
    return list(_REDECODED[key])


def extract_va_range(lines: list[str], va: int, size: int) -> list:
    """Returns (addr, hex_bytes, text) per instruction in [va, va+size)."""
    if len(lines) < _VA_INDEX_MIN_LINES:
        out = _extract_va_range_linear(lines, va, size)
    else:
        out = _extract_va_range_linear_index(lines, va, size)
    if not out and size and len(lines) >= _VA_INDEX_MIN_LINES:
        return redecode_va_range(va, size)      # one-byte row behind a jump table: the sweep swallowed all of it
    if not out:
        fail(f"no instructions found in OG range 0x{va:x}..0x{va + size:x}")
    # SLICE-DESYNC GUARD (added 2026-07-29, mass-pivot iteration 71). The whole-exe disassembly is a LINEAR
    # SWEEP; if it desynced upstream (data or a jump table decoded as code) the preceding "instruction" can
    # SWALLOW the first bytes of this function, so the slice silently starts PART-WAY IN. The diff then
    # reports our real leading instructions as spurious INSERTs and blames the reconstruction.
    # This cost a full misdiagnosis on cCarBuilderManager::End 0x00468e30, where the sweep ate `push ebx;
    # push esi` and a genuinely BYTE-IDENTICAL function was reported as a 94% FAIL with two phantom pushes.
    # A correct slice ALWAYS begins exactly at va, so say so loudly instead of producing a wrong verdict.
    # REDECODE (22.12.2026): such a slice is decoded again from va itself (og_reslice.py: the same bytes, the same
    # dumpbin), so the function is really compared instead of being warned about. tools/selftest_va_index.py checks it.
    if out[0][0] != va and len(lines) >= _VA_INDEX_MIN_LINES:
        return redecode_va_range(va, size)
    if out[0][0] != va:
        sys.stderr.write(
            f"WARNING: OG SLICE DESYNC -- requested 0x{va:x} but the cached linear-sweep disassembly's "
            f"first instruction in range is 0x{out[0][0]:x} ({out[0][0] - va} bytes in). The sweep is "
            f"misaligned here, so the OG stream is MISSING its leading instruction(s) and any 'ours has "
            f"extra' diff at the top is an ARTIFACT, not a real difference. Verify by hand (dumpbin the "
            f"obj and compare against a Ghidra listing) before trusting -- or believing -- this result.\n")
    return out


def normalize_all(triples: list) -> list:
    """(addr, hex_bytes, raw_text) -> (skeleton_line, hex_bytes) using the STRICT normalization.

    The per-instruction BYTE LENGTH is appended to the skeleton (` |N`), making encoding size part
    of the compared identity: short-vs-near jumps and imm8-vs-imm32 forms now fail the skeleton diff
    instead of hiding. LENGTH comes from the ADDRESS DELTA to the next instruction (dumpbin caps its
    byte column at 6, so any >=6-byte instruction shows a truncated tail); when the true length
    exceeds the displayed bytes the operand text is unreliable, so we mask the trailing immediate and
    length-verify only (the byte layer then skips it, like a reloc)."""
    out = []
    n = len(triples)
    for i, (addr, b, t) in enumerate(triples):
        b = b.replace(" ", "").lower()
        disp_len = len(b) // 2
        true_len = triples[i + 1][0] - addr if i + 1 < n else disp_len
        if true_len <= 0 or true_len > 15:     # 15 = max x86 insn; a bad delta -> trust display
            true_len = disp_len
        # dumpbin symbolises an imm32 that merely EQUALS a function-local code label's offset as
        # `offset $Lnnnn` (switch-case constant 0x61 == label $L1469 at +0x61, 0x00435870), turning a
        # literal into a masked "reloc". C code never takes a $L label's address in an instruction (only
        # jump-table DATA does), so for mov r32,imm32 / push imm32 read the literal back from the bytes.
        if "offset $L" in t and len(b) == 10 and (b[:2] == "68" or "b8" <= b[:2] <= "bf"):
            imm = int.from_bytes(bytes.fromhex(b[2:10]), "little")
            t = re.sub(r"offset \$L\d+", "0%Xh" % imm, t)
        s = norm_insn(t)
        # BUG FIXED 2026-07-29 (mass-pivot iteration 71): the fold below was gated ONLY on the display
        # being truncated (instruction longer than dumpbin's 6-byte column). But dumpbin renders the bogus
        # `offset <sym>` for a ZERO imm32 whenever it can resolve the value in the symbol table, INCLUDING
        # at exactly 6 bytes, where nothing is truncated and the gate never fired. `mov dword ptr [esi],0`
        # encodes as `C7 06 00 00 00 00` -- exactly 6 -- so cCarBuilderManager::End 0x00468e30 was reported
        # as a 94.0% FAIL while being BYTE-IDENTICAL to the OG, and the mis-pairing also fabricated two
        # phantom "extra push" diffs. cMenuManager::PushMenu (iteration 61) escaped only because its stores
        # were 7 and 10 bytes and so were truncated.
        # The fold must be SYMMETRIC: keying it on the `offset` text alone folded only OUR side, leaving the
        # exe's literal `,0` unfolded and the diff intact. Key it on the ENCODING instead -- a trailing
        # all-zero imm32 -- which is true of both renderings of the same zero store. This CANNOT hide a real
        # difference: a non-zero immediate on either side does not end in four zero bytes, so it never folds
        # and still mismatches. It is also exactly the rule the truncated-display path above already applies
        # to 7+ byte stores, so this only makes the 6-byte case consistent.
        artifact = b.endswith("00000000") and len(b) >= 10
        if s and (true_len > disp_len or artifact):
            # Display truncated: dumpbin dropped the tail immediate (and for `C7 mem,imm32` rendered a
            # bogus `offset <sym>`). Mask JUST that trailing immediate so the exe's `,0` and the obj's
            # `,offset<sym>`/`,#` fold; the destination/displacement stay literal and checked.
            head, sep, tail = s.rpartition(",")
            if sep and re.fullmatch(r"#|-?\d+", tail):
                s = f"{head},#"
            else:                                       # single-operand form (e.g. push imm32)
                mn, _, rest = s.partition(" ")
                if rest and re.fullmatch(r"#|-?\d+", rest):
                    s = f"{mn} #"
        if s:
            out.append((f"{s} |{true_len}", b))
    return out


def normalize_all_legacy(triples: list) -> list:
    """(addr, hex_bytes, raw_text) -> (legacy_skeleton, "") pairs. Bytes are dropped (""), so the byte
    layer stays inactive and the verdict is skeleton-only -- exactly the pre-byte-layer behavior the
    v1 goldens were blessed against."""
    return [(s, "") for s in (norm_insn_legacy(t) for _, _, t in triples) if s]


def skels_legacy(triples: list) -> list:
    """(addr, hex_bytes, raw_text) -> [legacy_skeleton] (strings only). Convenience for the TU-level
    regression tool (verify_tu.py), which compares against v1 (all-immediates-masked) goldens."""
    return [s for s in (norm_insn_legacy(t) for _, _, t in triples) if s]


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


# ---------------------------------------------------------------------------
# RELOCATION-FIELD VERIFICATION  (item hk-bytematch-verify-dir32-reloc-fields-by-addend)
# ---------------------------------------------------------------------------
# WHY THIS EXISTS. An unlinked .obj states an absolute reference as <symbol> + <addend>, and COFF
# IMAGE_REL_I386_DIR32 stores that addend INSIDE the instruction. So dumpbin prints an addend-0 field
# as a SYMBOL operand -- which the strict skeleton masks to `#` -- and a NONZERO-addend field as a BARE
# NUMBER -- which the strict skeleton compares LITERALLY against the linked exe's resolved VA. Same
# global, same instruction, same encoding: the ADDEND alone decides whether the site passes or STRICTs
# (measured on six rows, docs/evidence/gate/evidence-strict-triage-{0..5}-*-2026-10-18.md; in every one
# of them every differing byte lay inside a relocation field and no non-relocating byte differed).
# Masking that field is unsound (a check that cannot fail is a mask), and comparing it literally is
# wrong (it compares an unlinked addend against a linked address). So VERIFY it instead:
#
#     DIR32:   linked(symbol) + addend  ==  the imm32 the OG holds at that offset
#     REL32:   linked(symbol) + addend - (field_va + 4)  ==  the SIGNED disp32 the OG holds there
#
# and FAIL when it does not close. `linked(symbol)` cannot come from an unlinked obj, so it is taken
# from retail -- the only value oracle -- through an ANCHOR SITE that positively identifies the
# symbol's linked address:
#   S1 PEER-IN-FUNCTION   another DIR32 site of the SAME symbol inside the SAME function. Its stored
#                         imm32 minus its own addend is linked(symbol). Retail-attested at an offset
#                         of a function whose own VA is pinned. A field is never its own anchor.
#   S2 CROSS-FUNCTION     an addend-0 DIR32 site of the same symbol in ANOTHER function of the same
#                         .obj. That function is located in retail by a reloc-wildcarded byte
#                         signature that must hit EXACTLY ONCE and land exactly on a ledger row START;
#                         the dword there IS linked(symbol) (addend 0). Every candidate must agree.
# With no anchor the field is reported UNRESOLVED and behaves exactly as before -- it is NOT folded,
# NOT blessed and NOT called a match. Per-row counts are printed so a human can audit the claim.
COFF_DIR32 = 0x06
COFF_REL32 = 0x14
COFF_RELOC_NAME = {COFF_DIR32: "DIR32", COFF_REL32: "REL32"}
RELOC_SIG_BYTES = 64          # signature window used to locate a sibling function in retail
RELOC_SIG_MIN_LITERALS = 16   # a window with fewer non-relocated bytes is not unique (measured:
                              # 12 literal bytes already hit 40+ times in .text)
RELOC_FAIL_REL32 = True       # a REL32 whose anchored target does not close is a hard failure

_coff_cache: dict = {}
# linked(symbol) values THE CURRENT ADJUDICATION proved (a peer-derived base that reproduced the
# OG's imm32). Keyed by (obj md5, func, symbol): a base may only be reused inside the reloc_verify()
# call that proved it. It used to be keyed (obj md5, symbol) on the reasoning that "a base is a
# property of the LINK, not of the row" -- true of the LINK, fatal for the GATE. Reuse across rows is
# FAIL-capable, so a base proven while adjudicating golden A could condemn a field on golden B of the
# same .obj, which makes a verdict a function of the ORDER goldens were processed in: measured
# 2026-10-19, extra reloc_verify() calls alone (no src/ or include/ change) flipped
# cSlider.SetMessageText 0x0041ac50 from BYTE-OK to RELOC-FAIL. Within one call the cache is also
# redundant by construction -- `peer_bases()` already reads every same-symbol DIR32 site of THIS
# function -- so scoping costs nothing a single adjudication could use. See
# docs/evidence/gate/evidence-proven-bases-order-independence-2026-10-19.md and CONTROL 6 of
# tools/unit_reloc_verify.py, which fails on the old key.
_proven_bases: dict = {}
_retail_state: dict = {}
_ledger_rows: dict = {}


def coff_obj(obj_path):
    """Parse one COFF object: sections (1-based, each with its relocations) + RAW-indexed symbols.

    `obj_path` is a path OR the object's raw BYTES. Pass BYTES from any caller that holds an obj PATH
    handed out by `compile_obj`: every build variant of a basename is written to the SAME
    `<cache>/build/<basename>.obj`, so a path outlives its contents and a later compile of another
    variant silently replaces those bytes. Measured 2026-10-18: the byte GATE reading relocations by
    path reported 3 bogus RELOC-FAILs in src/story, whose second variant (pack) obj differs from the
    sp5 obj being adjudicated -- `__real@3e4ccccd` at rva 0x1c exists only in the pack obj.

    Symbol indexing is the COFF RAW index (aux records counted), because that is what a relocation's
    SymbolTableIndex refers to; dumping only the primary symbols silently shifts every index."""
    if isinstance(obj_path, (bytes, bytearray)):
        data = bytes(obj_path)
        key, label = ("<bytes>", hashlib.md5(data).hexdigest()), "<obj bytes>"
    else:
        key = (os.path.abspath(obj_path), os.path.getmtime(obj_path), os.path.getsize(obj_path))
        label = os.path.basename(obj_path)
    if key in _coff_cache:
        return _coff_cache[key]
    if not isinstance(obj_path, (bytes, bytearray)):
        data = open(obj_path, "rb").read()
    machine, nsec, _tds, ptrsym, nsym, szopt, _ch = struct.unpack_from("<HHIIIHH", data, 0)
    if machine != 0x14C:
        fail(f"coff_obj: {label} is machine 0x{machine:x}, not i386")
    off, secs = 20 + szopt, []
    for i in range(nsec):
        nm = data[off:off+8].rstrip(b"\0").decode("latin1")
        # IMAGE_SECTION_HEADER after Name[8]: six DWORDs, NumberOfRelocations + NumberOfLinenumbers as two
        # WORDs, then Characteristics. Was '<9I' until 2026-11-30, which read `chars` from the NEXT header's
        # Name bytes (every lowercase/'.' byte has bit 0x20, so the code-section filters were silent no-ops).
        vsize, va, rawsize, ptrraw, ptrrel, _pl, nrel, _nl, chars = struct.unpack_from("<6IHHI", data, off+8)
        secs.append(dict(idx=i+1, name=nm, vsize=vsize, va=va, rawsize=rawsize, ptrraw=ptrraw,
                         ptrrel=ptrrel, nrel=nrel, chars=chars, relocs=[]))
        off += 40
    strtab = ptrsym + nsym * 18
    syms = []
    for i in range(nsym):
        p = ptrsym + 18 * i
        nm = data[p:p+8]
        if nm[:4] == b"\0\0\0\0":
            so = struct.unpack_from("<I", nm, 4)[0]
            name = data[strtab + so:data.index(b"\0", strtab + so)].decode("latin1")
        else:
            name = nm.rstrip(b"\0").decode("latin1")
        value, secnum, symtype, sclass, naux = struct.unpack_from("<IhHBB", data, p + 8)
        syms.append(dict(idx=i, name=name, value=value, secnum=secnum, type=symtype,
                         sclass=sclass, naux=naux))
    for s in secs:
        for k in range(s["nrel"]):
            rva, symidx, rtype = struct.unpack_from("<IIH", data, s["ptrrel"] + 10 * k)
            s["relocs"].append((rva, symidx, rtype))
    out = dict(data=data, sections=secs, symbols=syms,
               funcs_by_sec={})
    for s in syms:
        # A .file aux record's "type" word can happen to carry DT_FUNCTION bits while its secnum is a
        # garbage high value (observed: 28015 for a path string), so the section index is bounds-checked.
        if 0 < s["secnum"] <= nsec and (s["type"] & 0x20):  # DT_FUNCTION
            out["funcs_by_sec"].setdefault(s["secnum"], []).append((s["value"], s["name"]))
    for v in out["funcs_by_sec"].values():
        v.sort()
    _coff_cache[key] = out
    return out


def retail_pe():
    """The retail PE (the ONLY value oracle), opened lazily and shared."""
    if "pe" not in _retail_state:
        try:
            import audit_golden_target as AGT
        except ImportError:
            sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
            import audit_golden_target as AGT
        _retail_state["pe"] = AGT.RetailPE(OG_EXE)
    return _retail_state["pe"]


def retail_read(va: int, n: int):
    try:
        return retail_pe().read(va, n)
    except Exception:
        return None


def retail_section(name: str):
    """(va, size, bytes) of one retail section, cached. Asserts the bound from the section table
    itself rather than trusting any prose bound (ops-rules: assert `va + rsize`)."""
    if name not in _retail_state:
        pe = retail_pe()
        sec = next((s for s in pe.sections if s["name"] == name), None)
        if not sec:
            return None
        b = pe.read(sec["va"], sec["rsize"])
        if b is None or len(b) != sec["rsize"]:
            return None
        _retail_state[name] = (sec["va"], sec["rsize"], b)
    return _retail_state[name]


def ledger_rows():
    """[(start, end, row)] over every ledger row that pins a span, cached (for REL32 target checks)."""
    if "rows" not in _retail_state:
        p = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")
        out = []
        if os.path.exists(p):
            try:
                rows = json.load(open(p, encoding="utf-8")).get("functions", {}).values()
            except (OSError, ValueError):
                rows = []
            for r in rows:
                try:
                    a = int(r["pc_addr"], 16)
                    out.append((a, a + int(r["pc_size"], 16), r))
                except (KeyError, TypeError, ValueError):
                    continue
        out.sort(key=lambda t: (t[0], t[1]))
        _retail_state["rows"] = out
    return _retail_state["rows"]


_SIBLING_STARTS = None


def declared_sibling_base(name: str):
    """The one claimed address of data symbol `name` IF a confirmed PC<->PS2 global sibling starts there."""
    global _SIBLING_STARTS
    import reloc_target_check
    bases = _reloc_data_claims().get(reloc_target_check.ident_of(name) or "", ())
    if len(bases) != 1:
        return None
    if _SIBLING_STARTS is None:
        import sqlite3
        try:
            con = sqlite3.connect(f"file:{reloc_target_check.DB}?mode=ro", uri=True)
            _SIBLING_STARTS = {r[0] for r in con.execute(
                "SELECT pc FROM sibling WHERE kind='global' AND confidence='confirmed'")}
            con.close()
        except sqlite3.Error:
            _SIBLING_STARTS = set()
    base = next(iter(bases))
    return base if base in _SIBLING_STARTS else None


@functools.lru_cache(maxsize=1)
def _reloc_data_claims():
    """Use the same declaration and database identities as the gate's target check."""
    from sqlite3 import OperationalError
    import reloc_target_check
    if not os.path.isfile(reloc_target_check.DB):
        return {}
    try:
        return reloc_target_check.build_claims()
    except OperationalError:
        # The standalone matcher can run before the index is initialized.
        return {}


LOCAL_STATIC_RE = re.compile(r"^_?\?([A-Za-z_]\w*)@\?[0-9A-P]+@?\?\?")


def local_static_name(symbol: dict):
    """The plain name of a function-local static (`static T FileCat;` in GetFileCat is
    `_?FileCat@?4??GetFileCat@...`), else None."""
    m = LOCAL_STATIC_RE.match(symbol["name"])
    return m.group(1) if m and symbol["secnum"] > 0 and not (symbol["type"] & 0x20) else None


def declared_addend_base(symbol: dict, addend: int, og_imm: int):
    """The declared address of a named external data object, for an operand whose addend shows as a number.

    A nonzero addend, negative ones included (`Table[i - 1]` = `[edx*4-4]`), prints as a literal where retail
    prints an address. Returns (base, "") only if the tree and the index claim exactly ONE address for the name
    (the identity reloc_target_check uses) and that address + addend IS retail's dword. Otherwise (None, why):
    an unknown address or a wrong index masks nothing.

    A function-local static counts as named too (audit-addend-4a2550, 24.12.2026): its declaration line carries
    the address the same way, and the same two conditions hold for it."""
    local = local_static_name(symbol)
    if local is None and (symbol["sclass"] != IMAGE_SYM_CLASS_EXTERNAL or symbol["type"] & 0x20):
        return None, "not a named external data symbol: its address is not known here"
    import reloc_target_check
    bases = _reloc_data_claims().get(local or reloc_target_check.ident_of(symbol["name"]) or "", ())
    if len(bases) != 1:
        return None, ("%d declared addresses for this symbol: symbol + addend cannot be checked, the operand is "
                      "not masked" % len(bases))
    base = next(iter(bases))
    got = (base + addend) & 0xffffffff
    if got != og_imm:
        return None, "declared address 0x%08x + addend 0x%x = 0x%08x != OG imm32 0x%08x" % (base, addend, got, og_imm)
    return base, ""


def _reloc_witness_object(src, backend, flags):
    """Compile a ledger-owned witness in its own directory so the caller's object stays intact."""
    import verify_tu
    path = os.path.join(ROOT, src)
    if not os.path.isfile(path):
        return None
    try:
        witness = compile_obj(path, backend or "sp5", verify_tu.clean_flags(flags) or DEFAULT_FLAGS, [],
                              work_dir=os.path.join(BUILD_DIR, "reloc-witness"))
        with open(witness, "rb") as fp:
            return coff_obj(fp.read())
    except (OSError, SystemExit):
        return None


def _reloc_call_witness(symbol, target, caller, witness_object):
    """Verify a zero-addend direct call from a separate matched definition or two independent TUs."""
    import sqlite3
    from contextlib import closing
    import reloc_target_check as rt
    if not os.path.isfile(rt.DB):
        return None
    with closing(sqlite3.connect("file:" + rt.DB.replace("\\", "/") + "?mode=ro", uri=True)) as db:
        owner = db.execute("select src,backend,flags,size from fn where pc=? and state='DONE' and src is not null",
                           (target,)).fetchall()
        if len(owner) == 1:
            src, be, flags, size = owner[0]
            pin = (row_start_at(target) or {}).get("obj_label")
            if pin and pin != symbol:
                return None
            obj = witness_object(src, be, flags)
            if obj:
                hits = rt.resolve(obj, target, size)
                if symbol in {h[3] for h in hits} and (pin or len(hits) == 1):
                    return "callee-matched-definition"
        # An unwritten callee can still be identified at calls from independently matched source.
        rows = db.execute("select distinct f.pc,f.size,f.src,f.backend,f.flags from call_edge e "
                          "join fn f on f.pc=e.caller where e.side='pc' and e.callee=? and f.pc!=? "
                          "and f.state='DONE' and f.src is not null and f.src not in "
                          "(select src from fn where pc=? and src is not null) order by f.size,f.pc",
                          (target, caller, caller)).fetchall()
    witnesses = set()
    for pc, size, src, be, flags in rows:
        if src in witnesses:
            continue
        obj = witness_object(src, be, flags)
        if not obj:
            continue
        hits = rt.resolve(obj, pc, size)
        if len(hits) != 1:
            continue
        secnum, start, end, _ = hits[0]
        sec = obj["sections"][secnum - 1]
        data = rt.sec_bytes(obj, secnum)
        for offset, index, kind in sec["relocs"]:
            if (kind != COFF_REL32 or not start <= offset <= end - 4
                    or obj["symbols"][index]["name"] != symbol or data[offset:offset + 4] != bytes(4)):
                continue
            field = pc + offset - start
            disp = retail_read(field, 4)
            if disp and field + 4 + int.from_bytes(disp, "little", signed=True) == target:
                witnesses.add(src)
                break
        if len(witnesses) == 2:
            return "callee-independent-calls"
    return None


def _complete_data_row(coff, func, pc, fields, counts, closed_by):
    """For a proved based-array row, independently resolve its remaining operands before an upgrade."""
    from sqlite3 import OperationalError
    import reloc_target_check as rt
    row = row_start_at(pc)
    if not row:
        return
    matches = [hit for hit in rt.resolve(coff, pc, int(row["pc_size"], 16)) if hit[3] == func]
    if len(matches) != 1:
        return
    claims = _reloc_data_claims()
    checked = {f["off"]: f for f in rt.check_fields(coff, matches[0], pc, claims)}
    # Scope compiled witnesses to this row and source revision.
    witness_object = functools.lru_cache(maxsize=None)(_reloc_witness_object)
    call_witness = functools.lru_cache(maxsize=None)(_reloc_call_witness)
    for f in fields:
        if f["status"] != "UNRESOLVED" or f.get("og_va") is None:
            continue
        if f["kind"] == "DIR32":
            data = checked.get(f["og_va"] - pc, {})
            if data.get("sym") != f["sym"] or data.get("status") not in ("ID-CONFIRMED", "VALUE-OK"):
                continue
            source, base = data["status"], (data["og_imm"] - f["addend"]) & 0xffffffff
            literal = f["sym"].startswith(("??_C@", "__real@", "__xmm@"))
            if not literal and claims.get(rt.ident_of(f["sym"])) != {base}:
                continue
        else:
            if f["addend"] or not f.get("rowed"):
                continue
            try:
                source = call_witness(f["sym"], f["target"], pc, witness_object)
            except OperationalError:
                continue
            if not source:
                continue
            base = f["target"]
        f.update(status="CLOSED", base=base, base_src=source, why="")
        closed_by.setdefault(f["insn"], []).append((f["off"], 4))
        key = f["kind"].lower()
        counts[key + "_unresolved"] -= 1
        counts[key + "_closed"] += 1


def row_start_at(va: int, _starts={}):
    """The ledger row that STARTS at va, else None (a target mid-row is not a rowed callee)."""
    if not _starts:
        for k, r, _rr in ((s, r, None) for s, _e, r in ledger_rows()):
            _starts.setdefault(k, r)
    return _starts.get(va)


def _reloc_sig(data: bytes, sec: dict, start: int, n: int):
    """Regex for the obj bytes [start, start+n) with every DIR32-relocated dword wildcarded.

    Relocated bytes are addends, NOT linked values, so they legitimately differ from retail; the
    rest of the window is literal. Metacharacters are escaped byte by byte -- a raw x86 byte like
    0x2a ('*') is a quantifier, which is what made a first attempt find zero hits in retail."""
    bad = set()
    for rva, _si, rtype in sec["relocs"]:
        # BOTH relocation kinds, not just DIR32: a REL32 field is an addend too (0 for an external
        # call), and retail holds the LINKED displacement there -- leaving it literal made every
        # signature containing a call miss, which is how the cross-function anchors came back empty.
        if rtype in (COFF_DIR32, COFF_REL32):
            bad.update(range(rva, rva + 4))
    end = min(start + n, sec["rawsize"])
    if end - start < 8:
        return None
    # NOTE the slice bounds: `data[base + k:base + k + 1]`, NOT `data[base + k:k + 1]` -- the second
    # reads [base+k, k+1), which is EMPTY for any base > 0, so every literal byte silently vanished
    # and the "signature" became a run of wildcards that hit 100k+ times in .text. Caught because a
    # cross-function anchor came back ambiguous on a function with plenty of literal bytes.
    lits, parts = 0, []
    for k in range(start, end):
        if k in bad:
            parts.append(b".")
        else:
            lits += 1
            parts.append(re.escape(data[sec["ptrraw"] + k:sec["ptrraw"] + k + 1]))
    if lits < RELOC_SIG_MIN_LITERALS:
        return None          # too little to be unique -- refuse rather than return a near-wildcard
    return re.compile(b"".join(parts), re.S)


def locate_in_retail(coff: dict, sec: dict, value: int):
    """Locate the obj section [value, ...) in retail .text. Returns (va, nhits).

    Sound only when the signature is UNIQUE; callers must also require the hit to be a ledger row
    start before believing it identifies a function of this compiland."""
    blob = retail_section(".text")
    if not blob:
        return None, 0
    base, _size, text = blob
    rx = _reloc_sig(coff["data"], sec, value, RELOC_SIG_BYTES)
    if rx is None:
        return None, -1     # -1 = "signature refused": too little literal content to be unique
    hits = [m.start() + base for m in re.finditer(rx, text)]
    return (hits[0] if len(hits) == 1 else None), len(hits)


def _func_end(coff: dict, sec: dict, value: int) -> int:
    """Where the function starting at section offset `value` ends: the next function symbol in the
    same section, else the end of the section's raw data."""
    later = [v for v, _ in coff["funcs_by_sec"].get(sec["idx"], []) if v > value]
    return min(later) if later else sec["rawsize"]


def func_identical_in_retail(coff: dict, sec: dict, value: int, va: int, upto: int | None = None):
    """True when the obj's bytes for the function at section offset `value` equal the RETAIL bytes at
    VA `va`, ignoring only the bytes inside DIR32/REL32 relocation fields.

    This is the gate that makes an ANCHOR honest. Both anchor kinds read retail bytes at
    `va + (some obj offset)`, which is only a valid address map if our function and the OG's have the
    SAME layout byte for byte. An obj whose function is only NEAR-MATCH (measured 2026-10-18,
    ?LoadNPCs@cNPCTextManager@@QAEXH@Z: 65.1% skeleton, 34-byte size shortfall) has a signature that
    still locates uniquely in retail, but every offset past the divergence points at a different
    instruction -- that is how a garbage base 0xff52018b was read for ?gNPCInfoTable and one honest
    row was reported RELOC-FAIL. Refusing is safe: the field falls back to UNRESOLVED, which is
    counted, never folded. Returns None when the extent cannot be read at all."""
    end = _func_end(coff, sec, value)
    if upto is not None:
        # Compare only up to the anchor FIELD, not the whole function. Offset correspondence is what
        # an anchor actually needs: if every byte from the function start through the end of the
        # field is identical (modulo reloc fields), the field sits at the same retail offset and
        # holds the linked value -- even in a function that diverges further down.
        end = min(end, value + upto)
    n = end - value
    if n <= 0:
        return None
    rb = retail_read(va, n)
    if rb is None or len(rb) < n:
        return None
    ob = coff["data"][sec["ptrraw"] + value:sec["ptrraw"] + end]
    if len(ob) < n:
        return None
    skip = bytearray(n)
    for rva, _si, rt in sec["relocs"]:
        if value <= rva < end and rt in COFF_RELOC_NAME:
            for k in range(4):
                if rva + k < end:
                    skip[rva + k - value] = 1
    for i in range(n):
        if not skip[i] and ob[i] != rb[i]:
            return False
    # Bytes equal modulo reloc fields is not yet IDENTITY: two functions can differ ONLY in what their
    # relocations name (measured 2026-12-17: once the AI base chain inlined, ??0cBonusAIObject compiled to
    # the OG cCarAIObject ctor 0x00455ca0 byte for byte except its vtable and refcount fields, so the
    # signature "located" the Bonus ctor at the Car ctor and a DONE caller was reported RELOC-FAIL). A DIR32
    # field whose data symbol has exactly ONE declared address (the gate's own claims) must hold that
    # address + our addend in retail; if it holds something else, this is a different function.
    claims = None
    for rva, si, rt in sec["relocs"]:
        if rt != COFF_DIR32 or not (value <= rva and rva + 4 <= end):
            continue
        if claims is None:
            import reloc_target_check
            claims, ident_of = _reloc_data_claims(), reloc_target_check.ident_of
        bases = claims.get(ident_of(coff["symbols"][si]["name"]) or "", ())
        if len(bases) != 1:
            continue
        o = rva - value
        want = (next(iter(bases)) + int.from_bytes(ob[o:o + 4], "little")) & 0xffffffff
        if int.from_bytes(rb[o:o + 4], "little") != want:
            return False
    return True


# --- callee IDENTITY: what address does a relocation's SYMBOL actually denote ----------------------
# The strict skeleton MASKS a `call #` / `jmp #` operand and the byte layer then skips those bytes, so a
# call to ANYWHERE satisfies a golden whose call names one specific function. reloc_verify() could name a
# callee only when it could read the callee's BYTES, which an unlinked .obj holds for the functions it
# defines and NOTHING for a call into another compiland: that is exactly the population that comes back
# `rel32_unresolved` (measured 2026-10-21 whole-tree: 2,783 of 3,185 REL32 fields and 1,175 of 2,661 DIR32
# fields are length-verified ONLY). A golden re-write cannot help -- a golden stores the OG's bytes, not ours.
#
# CalleeIndex closes that gap without inventing a target. The caller hands over the other objects of the
# SAME adjudication scope, and a symbol is assigned an address only under the proof standard this file
# already applies to a locally-defined callee: its reloc-wildcarded signature must locate EXACTLY ONCE in
# retail .text, the hit must be a ledger row START, and the function must be byte-identical there. If any
# of those fails the name gets NO address and the field stays a counted residual, exactly as today. So the
# mechanism can only ever turn a length-verified-only field into a PROVEN one or a PROVEN mismatch; it
# cannot condemn a field whose target it cannot name.
IMAGE_SYM_CLASS_EXTERNAL = 2       # COFF storage class 2 = a global symbol the linker can resolve
IMAGE_SCN_CNT_CODE = 0x00000020    # a section that contains code
IMAGE_SCN_MEM_EXECUTE = 0x20000000

RELOC_ID_FAIL = True               # a proven callee identity that is not the OG's target is a hard failure
RELOC_ID_DIR32 = True              # same rule for a DIR32 that names a FUNCTION (callback / function slot)

_identity_cache: dict = {}         # (defining-obj md5, symbol name, value) -> (va | None, why)
                                   # Keyed by the DEFINING object's content, never by the row being
                                   # adjudicated: an identity is a property of one object's bytes and the
                                   # retail image, so it cannot leak proof state from one golden to the
                                   # next (the _proven_bases lesson, CONTROL 6 of tools/unit_reloc_verify.py).


def locate_function_identity(coff: dict, sec: dict, value: int):
    """(va, why): the retail address of the function at section offset `value`, or why it cannot be named.

    Three independent gates, each already required of a locally-defined callee elsewhere in this file:
    the signature must locate EXACTLY ONCE (a repeat hit is not unique; a REFUSED signature -- too little
    literal content -- proves nothing); the hit must START a ledger row (mid-row is not a function the
    ledger can name); and the function must be byte-identical to retail there, ignoring only its own
    relocation fields. The last gate is what makes the address usable as an OPERAND value: a near-match
    function locates uniquely by signature while its later offsets no longer correspond to retail, which
    is how a garbage base was once read (see func_identical_in_retail)."""
    va, nhits = locate_in_retail(coff, sec, value)
    if nhits == -1:
        return None, "signature refused (too little literal content to be unique)"
    if nhits == 0:
        return None, "bytes not found in retail .text"
    if nhits != 1:
        return None, "signature locates %d times in retail, not unique" % nhits
    if row_start_at(va) is None:
        return None, "unique hit 0x%08x is not a ledger row start" % va
    if func_identical_in_retail(coff, sec, value, va) is not True:
        return None, "locates at 0x%08x but is not byte-identical there" % va
    return va, "signature-located once, byte-identical, on a ledger row start"


class CalleeIndex:
    """symbol name -> every object in ONE adjudication scope that DEFINES it as a global function.

    Built from object BYTES, never a path: the shared build cache writes every build variant of a
    basename into the same <cache>/build/<basename>.obj, so a path outlives its contents and one
    variant's bytes would answer for another. Only GLOBAL, DEFINED, CODE-section symbols enter: a static
    or obj-local label (`_$E6`) is a different function in each file, and a data symbol is not a target."""

    def __init__(self):
        self._defs: dict = {}          # name -> [(md5, coff, sec, value)]
        self._objs: set = set()        # obj content md5s already indexed

    def add_obj(self, obj_bytes) -> int:
        """Index one object's global function definitions. Returns the number of definition entries added
        (0 for an object already indexed or unparsable -- an unparsable object silently stays out, which
        costs coverage and can never produce a finding)."""
        data = bytes(obj_bytes)
        md5 = hashlib.md5(data).hexdigest()
        if md5 in self._objs:
            return 0
        self._objs.add(md5)
        try:
            coff = coff_obj(data)
        except (OSError, ValueError, struct.error, SystemExit):
            return 0
        coff["_md5"] = md5
        added = 0
        for s in coff["symbols"]:
            if (s["sclass"] != IMAGE_SYM_CLASS_EXTERNAL or s["secnum"] <= 0
                    or not (s["type"] & 0x20) or s["name"].startswith(".")):
                continue
            sec = coff["sections"][s["secnum"] - 1]
            if not (sec["chars"] & IMAGE_SCN_CNT_CODE and sec["chars"] & IMAGE_SCN_MEM_EXECUTE):
                continue
            self._defs.setdefault(s["name"], []).append((md5, coff, sec, s["value"]))
            added += 1
        return added

    def names(self) -> int:
        return len(self._defs)

    def identity(self, name: str):
        """(va, why): the address the symbol `name` denotes, or (None, why it cannot be named).

        One name may be defined by several objects (COMDAT/inline folding, or the same TU under two build
        variants). Each definition is located independently. A definition that cannot locate is NOT
        evidence against the others -- it proves nothing -- but a second definition that locates at a
        DIFFERENT address is a disagreement, and the name is then refused outright rather than guessed."""
        hits = self._defs.get(name)
        if not hits:
            return None, "defined by no object in this adjudication scope"
        vals, refused = {}, []
        for md5, coff, sec, value in hits:
            key = (md5, name, value)
            if key not in _identity_cache:
                _identity_cache[key] = locate_function_identity(coff, sec, value)
            va, why = _identity_cache[key]
            if va is None:
                refused.append(why)
            else:
                vals[va] = vals.get(va, 0) + 1
        if len(vals) > 1:
            return None, ("defined by %d objects whose retail locations DISAGREE (%s)"
                          % (len(hits), ", ".join("0x%08x" % v for v in sorted(vals))))
        if vals:
            return next(iter(vals)), "signature-located once, byte-identical, on a ledger row start"
        return None, "; ".join(refused[:2]) or "no definition located"


def _sym_function(coff: dict, sym: dict):
    """(section dict, value) of a symbol DEFINED in this obj, else (None, None)."""
    if sym["secnum"] <= 0 or sym["secnum"] > len(coff["sections"]):
        return None, None
    return coff["sections"][sym["secnum"] - 1], sym["value"]


def reloc_verify(obj_path: str, func: str, ours_triples: list, og_pairs: list,
                 og_va: int | None = None, callee_index=None) -> dict:
    """Verify every DIR32/REL32 field of `func` in `obj_path` against the OG's bytes, arithmetically.

    `ours_triples` are OUR (addr, hex_bytes, text) as extract_obj_func returns them, and `og_pairs`
    the (skeleton, hex_bytes) pairs the compare is running on -- both index-aligned. `og_va` is the
    OG function's VA (the row's pc_addr / --og-va): the field bytes are read from RETAIL at
    og_va + offset, because dumpbin truncates its byte column at 6 and neither the exe slice nor a v2
    golden therefore carries a tail immediate. Without og_va nothing can be verified.

    The result is a PURE function of these arguments: no verdict state crosses a call. The caches it
    reads (`_coff_cache`, `_retail_state`, `row_start_at._starts`) are content-keyed memos of the
    .obj bytes and of retail, and `_proven_bases` is scoped to (obj md5, `func`); the two per-call
    caches are locals. Before that scoping a later golden could inherit a FAIL-capable base proven by
    an earlier one, so the same row could come out BYTE-OK or RELOC-FAIL depending on sweep order.

    `callee_index` is an optional CalleeIndex over every object THIS adjudication scope built. It is
    what lets a relocation whose symbol lives in another compiland get a target IDENTITY at all: without
    it such a field is UNRESOLVED (length-verified only), which is how a call to the WRONG function
    reached BYTE-OK. It is strictly additive -- it is consulted only on a field that has no local
    resolution and no anchor, it can only CLOSE a field or PROVE a mismatch under its own three-gate
    proof, and a name it cannot locate leaves the verdict exactly as it was.

    Returns {"fields": [...], "failed": [...], "closed_by_insn": {i: [(start, len)]},
            "failed_by_insn": {i: [field]}, "counts": {...}}."""
    empty = dict(fields=[], failed=[], closed_by_insn={}, failed_by_insn={},
                 counts={"dir32": 0, "dir32_closed": 0, "dir32_failed": 0, "dir32_unresolved": 0,
                         "rel32": 0, "rel32_closed": 0, "rel32_failed": 0, "rel32_unresolved": 0,
                         "sig_ambiguous": 0, "rel32_ambiguous": 0, "base_conflict": 0,
                         "anchor_nonidentical": 0,
                         "dir32_unproven": 0, "rel32_unproven": 0, "base_cached": 0,
                         "rel32_identified": 0, "dir32_identified": 0, "xobj_refused": 0},
                 note="not run")
    if not obj_path or not func or not ours_triples or not og_pairs:
        empty["note"] = "missing obj/func/insn input"
        return empty
    if len(ours_triples) != len(og_pairs):
        empty["note"] = f"ours {len(ours_triples)} insns != OG {len(og_pairs)} insns: not index-alignable"
        return empty
    if og_va is None:
        empty["note"] = "no OG VA given (--og-va / the row's pc_addr): field bytes are unknowable"
        return empty
    label = ("<obj bytes>" if isinstance(obj_path, (bytes, bytearray))
             else os.path.basename(obj_path))
    try:
        coff = coff_obj(obj_path)
    except (OSError, ValueError, struct.error) as e:
        empty["note"] = f"COFF parse failed: {e}"
        return empty
    sym = next((s for s in coff["symbols"] if s["name"] == func and s["secnum"] > 0), None)
    if sym is None:
        empty["note"] = f"symbol {func} not found (defined) in {label}"
        return empty
    sec, value = _sym_function(coff, sym)
    data = coff["data"]
    base_addr = ours_triples[0][0]
    # OUR instruction spans, in SECTION-relative offsets: dumpbin restarts its address column per
    # section, so addr - base_addr is the offset within the function and `value` is where the
    # function starts inside its section. The sum is correct under either rendering.
    spans = []
    for k, (addr, b, _t) in enumerate(ours_triples):
        b = b.replace(" ", "").lower()
        disp = len(b) // 2
        tl = ours_triples[k + 1][0] - addr if k + 1 < len(ours_triples) else disp
        if tl <= 0 or tl > 15:          # 15 = max x86 insn: a bad delta -> trust the display
            tl = disp
        spans.append((value + (addr - base_addr), tl))
    # OG instruction offsets, from the skeleton's own |N length (the true length; the byte column is
    # truncated). og_off(i) is where instruction i begins inside the OG function.
    og_off, og_len = [], []
    for skel, b in og_pairs:
        head, sep, tail = skel.rpartition(" |")
        n = int(tail) if sep and tail.isdigit() else (len(b) // 2)
        og_off.append(sum(og_len))
        og_len.append(n)
    if sum(og_len) != sum(s for _s, s in spans):
        # The ONLY tolerated gap is a truncated byte column on the LAST instruction (dumpbin caps the
        # display at 6 bytes, and nothing follows it to take a delta from). Anything earlier means the
        # two streams really are different shapes, and there is no trustworthy offset map.
        if (spans and og_len and sum(og_len) - sum(s for _s, s in spans[:-1]) > 0
                and [s for _s, s in spans[:-1]] == og_len[:-1]):
            spans[-1] = (spans[-1][0], og_len[-1])
        else:
            empty["note"] = (f"total length mismatch: ours {sum(s for _s, s in spans)} B != "
                             f"OG {sum(og_len)} B -- no trustworthy offset map")
            return empty

    def og_dword(off, signed=False):
        b = retail_read(og_va + off, 4)
        if b is None or len(b) < 4:
            return None
        return int.from_bytes(b, "little", signed=signed)

    def og_prefix_matches(i):
        """Do the retail bytes at this instruction agree with the OG bytes the compare is using?"""
        want = og_pairs[i][1].replace(" ", "").lower()
        if not want:
            return True
        got = retail_read(og_va + og_off[i], len(want) // 2)
        return got is not None and got.hex().startswith(want)

    # The spans tile the function in address order, so the owner is found by bisection (peer_bases asks this for
    # every pair of sites of one symbol). Any other layout keeps the plain scan.
    span_starts = [s for s, _n in spans]
    span_tiled = all(spans[k][0] + spans[k][1] == spans[k + 1][0] for k in range(len(spans) - 1))

    def insn_of_rva(rva):
        if span_tiled:
            i = bisect.bisect_right(span_starts, rva) - 1
            if i >= 0 and rva < spans[i][0] + spans[i][1]:
                return i, rva - spans[i][0]
            return None, None
        for i, (s, n) in enumerate(spans):
            if s <= rva < s + n:
                return i, rva - s
        return None, None

    # Every DIR32 site of every symbol in this obj, grouped by symbol name, split into sites that
    # live in THIS function (S1 peers) and sites that do not (S2 cross-function anchors).
    in_func, off_func = {}, {}
    for s in coff["sections"]:
        fns = coff["funcs_by_sec"].get(s["idx"], [])
        fvals = [v for v, _ in fns]

        def owner_of(rva, fns=fns, fvals=fvals):
            """The function that OWNS a relocation: the LAST function symbol at or before it. Taking
            the section's HIGHEST function instead is wrong for any section holding more than one
            function (and this obj's sections are 1:1 only because of /Gy-style pooling)."""
            lo, hi, best = 0, len(fvals) - 1, None
            while lo <= hi:
                mid = (lo + hi) // 2
                if fvals[mid] <= rva:
                    best = mid
                    lo = mid + 1
                else:
                    hi = mid - 1
            return fns[best] if best is not None else None

        for rva, symidx, rtype in s["relocs"]:
            owner = owner_of(rva)
            if rtype != COFF_DIR32:
                continue
            name = coff["symbols"][symidx]["name"]
            add = int.from_bytes(data[s["ptrraw"] + rva:s["ptrraw"] + rva + 4], "little")
            rec = (s, rva, add, owner)
            if s["idx"] == sec["idx"] and value <= rva < value + sec["rawsize"]:
                in_func.setdefault(name, []).append(rec)
            else:
                off_func.setdefault(name, []).append(rec)

    def peer_bases(name, exclude_rva):
        """linked(name) from the OTHER DIR32 sites of the same symbol in this same function."""
        out = []
        for s, rva, add, _owner in in_func.get(name, []):
            if rva == exclude_rva:
                continue
            i, _o = insn_of_rva(rva)
            if i is None or not og_prefix_matches(i):
                continue
            im = og_dword(og_off[i] + (rva - spans[i][0]))
            if im is None:
                continue
            out.append((im - add) & 0xffffffff)
        return out

    _anchor_cache: dict = {}
    _locate_cache: dict = {}
    _ident_cache: dict = {}

    def identical(s, value, va, upto=None):
        """memoised func_identical_in_retail -- the same callee/anchor owner is asked about repeatedly
        and each answer walks the function's bytes against a retail read."""
        key = (id(coff), s["idx"], value, va, upto)
        if key not in _ident_cache:
            _ident_cache[key] = func_identical_in_retail(coff, s, value, va, upto)
        return _ident_cache[key]

    def locate_owner(s, owner_value):
        """locate_in_retail, memoised per (obj, section, offset) -- the same sibling function is
        referenced by many sites and each signature scan costs a full .text regex sweep."""
        key = (id(coff), s["idx"], owner_value)
        if key not in _locate_cache:
            _locate_cache[key] = locate_in_retail(coff, s, owner_value)
        return _locate_cache[key]

    def cross_bases(name):
        """linked(name) from EVERY addend-0 DIR32 site of the same symbol elsewhere in this obj whose
        containing function locates in retail EXACTLY ONCE on a ledger row START and is byte-identical
        up to the anchor field.

        EVERY admissible site is scanned, and a SECOND DISTINCT value is the DISAGREEMENT signal.
        The old code was broken twice over (item hk-fix-cross-bases-break-and-rel32-counter, measured
        2026-10-19 with this file's own controls): (1) it `break`ed right after appending the first
        value, so `out` was always empty the one time the test below ran and `base_conflict` could
        never leave 0 -- the census printed a reassuring "bases disagree 0" that this code was
        structurally incapable of producing; (2) the test itself was INVERTED: `im in out` counts a
        REPEATED value, which is AGREEMENT between two anchors, so even without the break the counter
        would have flagged corroboration and stayed silent about a real disagreement.
        Both matter for more than the counter: two anchors of ONE symbol DO disagree in the wild
        (measured 2026-10-19 on ?g_half52f408@@3MA -- 0x0056120c at one site, 0x0052f408 at another,
        docs/evidence/gate/evidence-setmessagetext-base-adjudication-2026-10-19.md sec 5 CONTROL 5),
        so stopping at the first site also DISCARDS the only correct base whenever the first site is
        the poisoned one. Every distinct value is kept as a candidate: a closure is self-validating,
        so an extra candidate can only ever close a field, never condemn one.
        Cost: the .text signature sweep is memoised per adjudication (_locate_cache) and so is the
        identity check (_ident_cache), so the scan is bounded by the number of DISTINCT anchor-owner
        functions for the symbol. (The pre-memoisation measurement that motivated the break cost 194
        .text sweeps on one row; that cost is no longer there.)
        """
        if name in _anchor_cache:
            return _anchor_cache[name]
        out, ambiguous, conflicts, nonident = [], 0, 0, 0
        for s, rva, add, owner in off_func.get(name, []):
            if add != 0 or owner is None:
                continue
            va, nhits = locate_owner(s, owner[0])
            if nhits != 1:
                ambiguous += 1
                continue
            if row_start_at(va) is None:
                continue
            if identical(s, owner[0], va, upto=rva + 4 - owner[0]) is not True:
                nonident += 1
                continue
            b = retail_read(va + (rva - owner[0]), 4)
            im = int.from_bytes(b, "little") if b and len(b) == 4 else None
            if im is None:
                continue
            if im in out:
                continue               # AGREEMENT: the same linked value read twice corroborates the
                                       # base. It is not a conflict, and the old code called it one.
            if out:
                conflicts += 1         # a SECOND DISTINCT value from another admissible anchor site:
                                       # the anchors DISAGREE. Counted and printed; never folded into
                                       # a verified base and never FAIL-capable.
            out.append(im)
        _anchor_cache[name] = (out, ambiguous, conflicts, nonident)
        return _anchor_cache[name]

    def declared_cross_base(name, addend):
        """Corroborate a declared external data base using a different field in another function."""
        others = [(s, rva, add, owner) for s, rva, add, owner in off_func.get(name, [])
                  if owner is not None and add not in (0, addend)]
        if not others:
            return None
        import reloc_target_check
        bases = _reloc_data_claims().get(reloc_target_check.ident_of(name), ())
        if len(bases) != 1:
            return None
        base = next(iter(bases))
        corroborated = False
        for s, rva, add, owner in others:
            va, hits = locate_owner(s, owner[0])
            if hits != 1 or va == og_va:
                continue
            row = row_start_at(va)
            offset = rva - owner[0]
            if (row is None or offset + 4 > int(row["pc_size"], 16)
                    or rva + 4 > _func_end(coff, s, owner[0])):
                continue
            if identical(s, owner[0], va, upto=offset + 4) is not True:
                continue
            operand = retail_read(va + offset, 4)
            if operand is None or len(operand) != 4:
                continue
            if operand != struct.pack("<I", (base + add) & 0xffffffff):
                return None
            corroborated = True
        return base if corroborated else None

    ours_skel = [p[0] for p in normalize_all(ours_triples)]

    def addend_shows(i):
        """Our operand prints differently from retail's masked address, so its addend is still a literal."""
        return len(ours_skel) == len(og_pairs) and ours_skel[i] != og_pairs[i][0] and "#" in og_pairs[i][0]

    def plain_bytes_equal(i):
        """Every byte of the instruction outside its relocation fields equals retail's, at full length."""
        start, n = spans[i]
        want = retail_read(og_va + og_off[i], n)
        if n != og_len[i] or want is None or len(want) != n:
            return False
        got = data[sec["ptrraw"] + start:sec["ptrraw"] + start + n]
        field = {r - start + k for r, _s, _t in sec["relocs"] if start <= r < start + n for k in range(4)}
        return all(got[k] == want[k] for k in range(n) if k not in field)

    fields, failed, closed_by, failed_by = [], [], {}, {}
    c = empty["counts"]
    coff_md5 = coff.get("_md5")
    if coff_md5 is None:
        coff_md5 = coff["_md5"] = hashlib.md5(coff["data"]).hexdigest()
    for rva, symidx, rtype in sec["relocs"]:
            if rtype not in COFF_RELOC_NAME or not (value <= rva < value + sec["rawsize"]):
                continue
            kind = COFF_RELOC_NAME[rtype]
            i, off = insn_of_rva(rva)
            name = coff["symbols"][symidx]["name"]
            raw = int.from_bytes(data[sec["ptrraw"] + rva:sec["ptrraw"] + rva + 4], "little")
            f = dict(kind=kind, rva=rva, sym=name, addend=raw if rtype == COFF_DIR32
                     else raw - (1 << 32 if raw >= (1 << 31) else 0),
                     insn=i, off=off, base=None, base_src=None, status="UNRESOLVED", why="")
            if kind == "DIR32":
                c["dir32"] += 1
            else:
                c["rel32"] += 1
            if i is None:
                f["why"] = "reloc field is not inside any compared instruction"
                fields.append(f)
                if kind == "DIR32":
                    c["dir32_unresolved"] += 1
                else:
                    c["rel32_unresolved"] += 1
                continue
            if off + 4 > spans[i][1]:
                f["why"] = "field straddles the instruction boundary"
                fields.append(f)
                continue
            if not og_prefix_matches(i):
                f["why"] = "retail bytes at this instruction != the OG bytes compared (slice desync?)"
                fields.append(f)
                c["dir32_unresolved" if kind == "DIR32" else "rel32_unresolved"] += 1
                continue
            og_field_off = og_off[i] + off
            f["og_va"] = og_va + og_field_off
            if kind == "DIR32":
                og_imm = og_dword(og_field_off)
                f["og_imm"] = og_imm
                if og_imm is None:
                    f["why"] = "OG dword unreadable (outside a file-backed section?)"
                    fields.append(f)
                    c["dir32_unresolved"] += 1
                    continue
                cands = [(b, "peer-in-function", True) for b in dict.fromkeys(peer_bases(name, rva))]
                cached = _proven_bases.get((coff_md5, func, name))
                if cached is not None and cached not in [b for b, _s, _p in cands]:
                    cands.append((cached, "cached-peer-proof", True))
                if not any(p for _b, _s, p in cands):
                    x, amb, conf, nonid = cross_bases(name)
                    c["sig_ambiguous"] += amb
                    c["base_conflict"] += conf
                    c["anchor_nonidentical"] += nonid
                    cands += [(b, "cross-function-anchor", False) for b in dict.fromkeys(x)]
                symbol = coff["symbols"][symidx]
                section = symbol["secnum"]
                if (not cands and raw and symbol["sclass"] == IMAGE_SYM_CLASS_EXTERNAL
                        and not (symbol["type"] & 0x20) and 0 < section <= len(coff["sections"])
                        and coff["sections"][section - 1]["name"].split("$")[0] in (".data", ".rdata", ".bss")):
                    base = declared_cross_base(name, raw)
                    if base is not None:
                        cands.append((base, "declared-data-base", True))
                if (not cands and raw and section == 0 and symbol["sclass"] == IMAGE_SYM_CLASS_EXTERNAL
                        and not (symbol["type"] & 0x20)):
                    # 16.12.2026: an UNDEFINED extern data object (declared here, defined elsewhere) used
                    # at an addend -- `NPCInfo[i].jibberBit` = `[ecx*4+NPCInfo+8]` -- has no anchor in
                    # this obj at all. Its base is admitted only on TWO independent facts: the codebase's
                    # ONE address claim for the name (`extern sNPCInfo NPCInfo[63]; // 0x00543728`) AND a
                    # CONFIRMED PC<->PS2 global sibling starting at that very address (verified against
                    # the PS2 symbol, not against this operand). Proven=True: base + addend that does not
                    # reproduce the OG imm32 is a FAILED field, so a wrong member offset fails loudly.
                    base = declared_sibling_base(name)
                    if base is not None:
                        cands.append((base, "declared-sibling-base", True))
                if (not cands and raw == 0 and callee_index is not None
                        and RELOC_ID_FAIL and RELOC_ID_DIR32):
                    # No anchor exists for this symbol anywhere in this obj, so today this field is
                    # length-verified ONLY. If the symbol names a FUNCTION this scope can identify, its
                    # address is a fact and the field can be PROVEN or CONDEMNED. Two extra limits keep
                    # the arm conservative: addend must be 0 (an OG-side addend split, `X` vs `X+12`, is
                    # exactly what makes the UNPROVEN class un-failable above), and a mismatch is called
                    # a divergence only when the OG's own dword names ANOTHER ledger row start -- a
                    # pointer into data, a thunk or mid-function is not proof of a wrong target.
                    idva, idwhy = callee_index.identity(name)
                    if idva is not None:
                        c["dir32_identified"] += 1
                        f["base"], f["base_src"] = idva, "callee-obj-signature"
                        if idva == og_imm:
                            f["status"] = "CLOSED"
                            closed_by.setdefault(i, []).append((off, 4))
                            c["dir32_closed"] += 1
                        elif row_start_at(og_imm) is not None:
                            f["status"] = "FAILED"
                            f["why"] = ("DIR32 names " + name + ", whose proven identity is 0x%08x, "
                                        "but the OG's dword is 0x%08x = ledger row %s: a DIFFERENT "
                                        "target" % (idva, og_imm, row_start_at(og_imm).get("pc_addr")))
                            failed.append(f)
                            failed_by.setdefault(i, []).append(f)
                            c["dir32_failed"] += 1
                        else:
                            f["status"] = "UNPROVEN"
                            f["why"] = ("identity 0x%08x != OG dword 0x%08x, which names no ledger row "
                                        "start (data / thunk / mid-function): not proof" % (idva, og_imm))
                            c["dir32_unproven"] += 1
                        fields.append(f)
                        continue
                    c["xobj_refused"] += 1
                    f["id_why"] = idwhy
                literal_why = ""
                if (not cands and raw and addend_shows(i) and plain_bytes_equal(i)
                        and all(add in (0, raw) for _s, _r, add, _o in off_func.get(name, []))):
                    # Used only where the operand would FAIL as a literal, so no masked operand changes. It can
                    # only close the field; a disagreement leaves the literal difference standing. A symbol read
                    # at another offset elsewhere in this obj is judged by declared_cross_base above, not here.
                    base, literal_why = declared_addend_base(symbol, raw, og_imm)
                    if base is not None:
                        cands.append((base, "declared-local-static" if local_static_name(symbol)
                                      else "declared-address", False))
                if not cands and literal_why:
                    f["status"], f["why"] = "UNPROVEN", literal_why     # stays a literal, so the row FAILS on it
                    fields.append(f)
                    c["dir32_unproven"] += 1
                    continue
                if not cands:
                    f["why"] = ("no anchor: this is the only DIR32 site of the symbol and no "
                                "addend-0 sibling site exists in this obj")
                    fields.append(f)
                    c["dir32_unresolved"] += 1
                    continue
                # TRY EVERY candidate. A closure is self-validating -- a wrong base cannot reproduce
                # the OG's imm32 at this offset -- so any candidate that closes PROVES the field.
                hit = next(((b, s) for b, s, _p in cands
                            if (b + (raw & 0xffffffff)) & 0xffffffff == og_imm), None)
                proven_here = [b for b, _s, p in cands if p]
                if hit is not None:
                    base, src = hit
                    f["base"], f["base_src"] = base, src
                    f["status"] = "CLOSED"
                    closed_by.setdefault(i, []).append((off, 4))
                    c["dir32_closed"] += 1
                    if src == "cached-peer-proof":
                        c["base_cached"] += 1
                    if proven_here and src != "declared-data-base":
                        # Cache peer proofs only. Data declarations are a separate input.
                        _proven_bases.setdefault((coff_md5, func, name), base)
                elif proven_here:
                    f["base_src"] = next(src for _base, src, proven in cands if proven)
                    f["base"] = proven_here[0]
                    f["status"] = "FAILED"
                    f["why"] = (f"linked({name})=0x{proven_here[0]:08x} + addend 0x{raw:x} = "
                                f"0x{(proven_here[0] + raw) & 0xffffffff:08x} != OG imm32 "
                                f"0x{og_imm:08x} at 0x{og_va + og_field_off:08x} (base proven by "
                                f"{f['base_src']}; candidates "
                                + ", ".join(f"0x{b:08x}" for b in dict.fromkeys(b for b, _s, _p in cands))
                                + ")")
                    failed.append(f)
                    failed_by.setdefault(i, []).append(f)
                    c["dir32_failed"] += 1
                else:
                    # Every candidate here came from a CROSS-FUNCTION anchor, whose OWN addend in the
                    # OG is unknowable in an unlinked obj: if our source and the OG's split the same
                    # effective address differently (`mov eax,X` vs `mov eax,X+12` -- same opcode, and
                    # the identity check ignores reloc FIELD bytes), the anchor reads X+12 and calls it
                    # linked(X). That is not proof, so a mismatch here may NOT be called a byte bug --
                    # and it is emphatically not folded either: it is counted and printed as UNPROVEN.
                    f["status"] = "UNPROVEN"
                    f["why"] = ("no candidate reproduces the OG's imm32, but no base here is PROVEN: "
                                "candidates " + ", ".join(f"0x{b:08x}" for b, _s, _p in cands)
                                + f" vs OG 0x{og_imm:08x} + our addend 0x{raw:x}; a cross-function "
                                  "anchor cannot rule out a different OG-side addend at the anchor site")
                    fields.append(f)
                    c["dir32_unproven"] += 1
                    continue
            else:
                disp = og_dword(og_field_off, signed=True)
                if disp is None:
                    f["why"] = "OG displacement unreadable"
                    fields.append(f)
                    c["rel32_unresolved"] += 1
                    continue
                target = (og_va + og_field_off + 4 + disp) & 0xffffffff
                f["og_disp"], f["target"] = disp, target
                row = row_start_at(target)
                f["rowed"] = bool(row)
                s2, v2 = _sym_function(coff, coff["symbols"][symidx])
                linked = None
                if s2 is not None and s2["chars"] & 0x20000000:      # an executable section
                    va, nhits = locate_in_retail(coff, s2, v2)
                    if nhits != 1:
                        # A callee whose signature locates 0 times, more than once, or is REFUSED for
                        # too little literal content cannot name a base. COUNT it: sig_ambiguous had
                        # exactly ONE increment site, on the DIR32 anchor path, so every "signature
                        # ambiguous N" figure ever published was DIR32-only while the census line
                        # reads as global, and the REL32 population was invisible. Same predicate as
                        # the DIR32 anchor path (nhits != 1) so the pooled number keeps ONE meaning
                        # across both paths; rel32_ambiguous carries the split.
                        c["sig_ambiguous"] += 1
                        c["rel32_ambiguous"] += 1
                    if nhits == 1 and row_start_at(va) is not None:
                        # Same rule as the DIR32 anchor: a located function whose bytes are not the
                        # OG's is not PROVEN to be that function, so its start address is not a base.
                        if identical(s2, v2, va) is True:
                            linked = va
                        else:
                            c["anchor_nonidentical"] += 1
                base_src = "callee-signature-in-retail"
                if (linked is None and callee_index is not None and RELOC_ID_FAIL):
                    # The callee is not in THIS obj, so nothing here can name it. Ask the scope's index
                    # for its IDENTITY (locates once in retail + byte-identical there + a ledger row
                    # start). A name the index cannot locate gets NO address, and this field stays the
                    # counted residual it is today -- the check cannot condemn what it cannot name.
                    idva, idwhy = callee_index.identity(name)
                    if idva is not None:
                        linked, base_src = idva, "callee-obj-signature"
                        c["rel32_identified"] += 1
                    else:
                        c["xobj_refused"] += 1
                        f["id_why"] = idwhy
                if linked is not None:
                    f["base"], f["base_src"] = linked, base_src
                    want = (linked + f["addend"] - (og_va + og_field_off + 4)) & 0xffffffff
                    if want == disp & 0xffffffff:
                        f["status"] = "CLOSED"
                        closed_by.setdefault(i, []).append((off, 4))
                        c["rel32_closed"] += 1
                    elif RELOC_FAIL_REL32:
                        f["status"] = "FAILED"
                        f["why"] = (f"REL32 operand at 0x{og_va + og_field_off:08x} points at "
                                    f"0x{(og_va + og_field_off + 4 + f['addend']) & 0xffffffff:08x} "
                                    f"(our own addend), but the "
                                    f"symbol it names ({name}) has the PROVEN identity 0x{linked:08x}"
                                    + ("" if f.get("base_src") != "callee-obj-signature"
                                       else " (its own bytes locate once in retail, on a ledger row "
                                            "start, byte-identical)")
                                    + f" -- the OG targets 0x{target:08x}"
                                    + (f" = ledger row {row_start_at(target).get('pc_addr')}"
                                       if row_start_at(target) else " (no ledger row starts there)"))
                        failed.append(f)
                        failed_by.setdefault(i, []).append(f)
                        c["rel32_failed"] += 1
                    else:
                        f["why"] = "anchored target does not close (RELOC_FAIL_REL32 off)"
                        c["rel32_failed"] += 1
                else:
                    f["status"] = "UNRESOLVED"
                    f["why"] = ("callee is not resolvable from this obj (external, or not uniquely "
                                "locatable in retail); the OG's own target is "
                                + ("rowed at 0x%08x" % target if row else "not a ledger row start"))
                    c["rel32_unresolved"] += 1
            fields.append(f)
    if not failed and any(f["base_src"] == "declared-data-base" and f["status"] == "CLOSED" for f in fields):
        _complete_data_row(coff, func, og_va, fields, c, closed_by)
    return dict(fields=fields, failed=failed, closed_by_insn=closed_by, failed_by_insn=failed_by,
                counts=c, note="ok", obj=label, func=func, og_va=og_va)


def reloc_bytes_outside_equal(bo: str, bu: str, ranges) -> bool:
    """True when the two instructions are the same length and every differing byte lies inside one
    of `ranges` (verified relocation fields). The complement is the point: any byte OUTSIDE a
    verified field must be identical, so this can only ever be claimed for a field whose arithmetic
    closed -- it is a stronger statement than the `#` mask it replaces, never a weaker one."""
    if not bo or not bu or len(bo) != len(bu):
        return False
    for k in range(0, len(bo), 2):
        if bo[k:k+2] == bu[k:k+2]:
            continue
        idx = k // 2
        if not any(s <= idx < s + n for s, n in ranges):
            return False
    return True


def reloc_diff_only_in(bo: str, bu: str, ranges) -> bool:
    """Like reloc_bytes_outside_equal but requires at least ONE differing byte, so a pair that is
    already byte-identical keeps going down the pre-existing render-fold path instead of being
    re-labelled as relocation-verified (that is what keeps a byte-identical `js 145` vs `js #`,
    item hk-match-fn2-jcc-missing-js-jns-false-strict, OUT of this mechanism)."""
    if not bo or not bu or len(bo) != len(bu):
        return False
    diff = any(bo[k:k+2] != bu[k:k+2] for k in range(0, len(bo), 2))
    return diff and reloc_bytes_outside_equal(bo, bu, ranges)


def reloc_upgrade(og_pairs: list, ours_pairs: list, reloc: dict) -> bool:
    """Would this compare PASS once the PROVEN relocation fields are counted? The audit sweep uses
    this on top of verify_tu.strict_verdict (which cannot see relocations); report() applies the same
    rules inline. Rules, in order, for each index-aligned pair:
      * same skeleton, same bytes                      -> identical, nothing to do
      * same skeleton, bytes differ                    -> the difference must lie wholly inside a
        field whose arithmetic CLOSED, else the answer is no
      * different skeleton, identical bytes            -> the pre-existing reloc-render fold (not this
        mechanism, so a byte-identical `js 145` vs `js #` is NOT credited to relocation verification)
      * different skeleton, bytes differ               -> same rule: wholly inside a CLOSED field
    A field that did NOT close makes the whole answer False, so this can only ever convert a finding
    into a pass when the arithmetic says the linked bytes are equal -- never the other way."""
    if not reloc or reloc.get("failed"):
        return False
    closed = reloc.get("closed_by_insn") or {}
    if not closed or len(og_pairs) != len(ours_pairs):
        return False
    for i, ((so, bo), (su, bu)) in enumerate(zip(og_pairs, ours_pairs)):
        rng = closed.get(i, [])
        if so == su:
            # 16.12.2026: a MASKED (`#`) same-skeleton pair is decided exactly as the baseline byte
            # predicate decides it (verify_tu.strict_verdict: masked = length-verified). Demanding a
            # CLOSED field here too made the upgrade stricter than the check it upgrades: one unrelated
            # `push offset "NoName"` / `call String24::String24` (unresolved, masked, fine for BYTE-OK)
            # vetoed rows whose ONLY real differences were proven `init+4` addends -- 45 such rows were
            # carried by hand-written STRICT-reloc-render exemptions (0x004966a0, 0x0048d410, ...).
            # A FAILED field anywhere still returns False above.
            if "#" not in so and bo != bu and not reloc_bytes_outside_equal(bo, bu, rng):
                return False
        elif bo and bu and bo == bu:
            continue
        elif not reloc_diff_only_in(bo, bu, rng):
            return False
    return True


def format_reloc_block(reloc: dict) -> list:
    """Human-readable per-row relocation-field accounting (so a person can audit the claim)."""
    c = reloc.get("counts") or {}
    if reloc.get("note") not in (None, "ok"):
        return [f"RELOC-FIELD VERIFY : not run -- {reloc['note']}"]
    lines = [f"RELOC-FIELD VERIFY : {os.path.basename(reloc.get('obj') or '?')} :: "
             f"{(reloc.get('func') or '')[:56]} @ {reloc.get('og_va') and hex(reloc['og_va'])}"]
    lines.append(f"  DIR32 {c.get('dir32', 0):>3} fields : {c.get('dir32_closed', 0)} VERIFIED-RELOC-ADDEND"
                 f"   {c.get('dir32_failed', 0)} FAILED   {c.get('dir32_unproven', 0)} UNPROVEN"
                 f"   {c.get('dir32_unresolved', 0)} unresolved")
    lines.append(f"  REL32 {c.get('rel32', 0):>3} fields : {c.get('rel32_closed', 0)} verified"
                 f"   {c.get('rel32_failed', 0)} FAILED   {c.get('rel32_unresolved', 0)} unresolved"
                 f"   ({c.get('sig_ambiguous', 0)} signature locate(s) not unique "
                 f"[{c.get('sig_ambiguous', 0) - c.get('rel32_ambiguous', 0)} DIR32 anchor site(s) / "
                 f"{c.get('rel32_ambiguous', 0)} REL32 callee(s)], "
                 f"{c.get('base_conflict', 0)} base conflict, "
                 f"{c.get('anchor_nonidentical', 0)} anchor owner not byte-identical)")
    for f in (reloc.get("failed") or [])[:8]:
        lines.append(f"  FAILED {f['kind']} insn #{f['insn']} rva 0x{f['rva']:x} {f['sym'][:40]}: {f['why']}")
    for f in [x for x in (reloc.get("fields") or []) if x["status"] == "UNPROVEN"][:4]:
        lines.append(f"  UNPROVEN {f['kind']} insn #{f['insn']} rva 0x{f['rva']:x} "
                     f"{f['sym'][:40]}: {f['why']}")
    srcs = {}
    for f in reloc.get("fields") or []:
        if f["status"] == "CLOSED":
            srcs[f["base_src"]] = srcs.get(f["base_src"], 0) + 1
    if srcs:
        lines.append("  base sources: " + "  ".join(f"{k}={v}" for k, v in sorted(srcs.items())))
    return lines


def reloc_counts_line(reloc: dict) -> str:
    c = reloc.get("counts") or {}
    if reloc.get("note") not in (None, "ok"):
        return "reloc-verify: not run"
    return (f"reloc-verify DIR32 {c.get('dir32_closed', 0)}/{c.get('dir32', 0)} closed"
            f" REL32 {c.get('rel32_closed', 0)}/{c.get('rel32', 0)} closed"
            + (f" {c.get('dir32_failed', 0) + c.get('rel32_failed', 0)} FAILED"
               if (c.get("dir32_failed") or c.get("rel32_failed")) else "")
            + (f" {c.get('dir32_unproven', 0)} UNPROVEN(base unproven)"
               if c.get("dir32_unproven") else ""))


def golden_row_va(gpath: str):
    """The OG VA the ledger records for a golden (its row pc_addr), or None. Lets a regression run
    (golden only, no --og-va) still know WHERE the OG bytes came from, which is what the relocation
    arithmetic needs to read the linked value out of retail."""
    key = os.path.relpath(os.path.abspath(gpath), ROOT).replace("\\", "/").lower()
    p = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")
    if not os.path.exists(p):
        return None
    try:
        rows = json.load(open(p, encoding="utf-8")).get("functions", {}).values()
    except (OSError, ValueError):
        return None
    for r in rows:
        if (r.get("golden") or "").replace("\\", "/").lower() == key and r.get("pc_addr"):
            try:
                return int(r["pc_addr"], 16)
            except ValueError:
                return None
    return None


def mask_static_reloc_literals(obj_bytes, func: str, ours_triples: list, ours_pairs: list) -> list:
    """Mask OUR bare literals that are really DIR32 relocation addends against a STATIC symbol, or (owner OK
    24.12.2026, t6-symbol-offset) a non-zero addend against any other symbol: `mov esi,8` for TankTrackLinks+8.

    A file-scope or function-local static (`static T x;`, `$S1572`) is referenced through its section
    symbol, so dumpbin prints the field as the section offset (`mov edi,18h`) where the linked exe holds
    the VA (masked to `#` as >= image base). Owner ruling 21.12.2026 #14: mask these like any other
    reloc operand; reloc_target_check still verifies where they point. Only a field that carries a DIR32
    relocation to a storage-class STATIC symbol, inside an instruction whose skeleton shows its addend
    as exactly ONE bare literal, is masked: nothing without a relocation behind it changes."""
    if len(ours_triples) != len(ours_pairs) or not ours_triples:
        return ours_pairs
    try:
        coff = coff_obj(obj_bytes)
    except (OSError, ValueError, struct.error):
        return ours_pairs
    sym = next((s for s in coff["symbols"] if s["name"] == func and s["secnum"] > 0), None)
    if sym is None:
        return ours_pairs
    sec, value = _sym_function(coff, sym)
    if sec is None:
        return ours_pairs
    data, base_addr = coff["data"], ours_triples[0][0]
    spans = []
    for k, (addr, b, _t) in enumerate(ours_triples):
        disp = len(b.replace(" ", "")) // 2
        tl = ours_triples[k + 1][0] - addr if k + 1 < len(ours_triples) else disp
        if tl <= 0 or tl > 15:
            tl = disp
        spans.append((value + (addr - base_addr), tl))
    out = list(ours_pairs)
    for rva, symidx, rtype in sec["relocs"]:
        if rtype != COFF_DIR32 or symidx >= len(coff["symbols"]):
            continue
        static = coff["symbols"][symidx]["sclass"] == 3      # IMAGE_SYM_CLASS_STATIC
        i = next((k for k, (s, n) in enumerate(spans) if s <= rva and rva + 4 <= s + n), None)
        if i is None:
            continue
        addend = struct.unpack_from("<i", data, sec["ptrraw"] + rva)[0]
        if not static and addend == 0:
            continue
        skel, b = out[i]
        head, sep, tail = skel.rpartition(" |")
        if not sep:
            continue
        # dumpbin drops a displacement that is zero, so a static at offset 0 of its section leaves no number to
        # mask: `mov al,byte ptr [ecx+edx*2]` in the obj is retail's `[ecx+edx*2+553640h]` (0x00402470). The
        # relocation entry proves the field is there.
        if addend == 0 and head.count("[") == 1 and "#" not in head[head.index("["):head.index("]")] \
                and not re.search(r"[+-]\d+\]", head):
            out[i] = (f"{head.replace(']', '+#]', 1)} |{tail}", b)
            continue
        hits = [m for m in re.finditer(r"(?<![\w#])-?\d+(?![\w])", head)
                if int(m.group(0)) in (addend, addend & 0xffffffff)]
        if len(hits) != 1:
            continue
        m = hits[0]
        out[i] = (f"{head[:m.start()]}#{head[m.end():]} |{tail}", b)
    # The reverse: `lea r,[r*8]` has a disp32 as well. norm_insn masks it as a table address, but with no
    # relocation on the instruction and four zero bytes at its end it is retail's literal `[r*8+0]`.
    reloc_rvas = [r[0] for r in sec["relocs"]]
    for i, (start, n) in enumerate(spans):
        if n == 7 and re.match(r"lea \w+,\[\w+\*\d+\+#\]", out[i][0]) \
                and not any(start <= r < start + n for r in reloc_rvas) \
                and data[sec["ptrraw"] + start + 3:sec["ptrraw"] + start + 7] == b"\0\0\0\0":
            out[i] = (out[i][0].replace("+#]", "+0]", 1), out[i][1])
    return out


def report(og_pairs: list, ours_pairs: list, brief: bool = False, as_json: bool = False,
           reloc: dict | None = None, provenance: dict | None = None) -> bool:
    og = [p[0] for p in og_pairs]
    ours = [p[0] for p in ours_pairs]
    skel_same = (og == ours)

    # Byte layer: once the two sides align 1:1, decide each instruction by BYTES, which are the ground
    # truth (the skeleton is only a proxy). Per instruction:
    #   * same skeleton, unmasked  -> bytes must be identical (a wrong constant that slipped past masking)
    #   * same skeleton, masked (#) -> a relocation/address operand; length-verified only (length is in
    #     the skeleton), bytes legitimately differ (obj addend vs exe resolved value)
    #   * DIFFERENT skeleton but IDENTICAL bytes -> a reloc-RENDER asymmetry (dumpbin shows an obj's
    #     `offset <sym>` where the linked exe shows the resolved small literal, e.g. a zero-init whose
    #     symbol sits at section offset 0); the bytes prove identity, so FOLD it.
    # When either side lacks byte data (a v1 golden) the byte layer is unavailable, so a differing
    # skeleton cannot be folded and the verdict is skeleton-only -- exactly the legacy behavior.
    have_bytes = bool(og_pairs) and all(p[1] for p in og_pairs) and all(p[1] for p in ours_pairs)
    aligned = len(og_pairs) == len(ours_pairs)
    byte_fails: list = []      # (index, skel, og_bytes, ours_bytes) -- unmasked, same skel, bytes differ
    skel_mism = 0              # differing skeletons NOT foldable by bytes (a real skeleton difference)
    folded = 0                 # differing skeletons folded because the bytes are identical (reloc render)
    unverified = 0             # masked (reloc) instructions, length-verified only
    # RELOCATION-FIELD VERIFICATION. A masked (`#`) instruction used to be length-verified ONLY, and a
    # differing skeleton was a STRICT diff whatever the bytes said. When reloc_verify() has PROVEN the
    # field arithmetic -- linked(symbol) + addend == the OG's imm32 at that offset -- the field stops
    # being a mask and becomes a CHECK: (a) the instruction is byte-verified instead of length-verified,
    # (b) a skeleton difference whose differing bytes ALL lie inside PROVEN fields is closed by
    # arithmetic, and (c) a field that does NOT close FAILS even where the old mask hid it. Nothing
    # here folds a difference that arithmetic has not established: bytes outside a verified field must
    # still be identical, so this path is strictly stronger than the `#` mask it supplements.
    closed_by = (reloc or {}).get("closed_by_insn") or {}
    failed_by = (reloc or {}).get("failed_by_insn") or {}
    reloc_bad = sorted(failed_by)
    reloc_verified = 0      # insns whose relocating operand is PROVEN (was: masked, length-only)
    reloc_folded = 0        # differing skeletons whose differing bytes all lie inside PROVEN fields
    if aligned:
        for i, ((so, bo), (su, bu)) in enumerate(zip(og_pairs, ours_pairs)):
            rng = closed_by.get(i)
            if so == su:
                if "#" in so:
                    if rng and reloc_bytes_outside_equal(bo, bu, rng):
                        reloc_verified += 1
                    else:
                        unverified += 1
                elif have_bytes and bo != bu:
                    if rng and reloc_bytes_outside_equal(bo, bu, rng):
                        reloc_verified += 1
                    else:
                        byte_fails.append((i, so, bo, bu))
            elif have_bytes and bo and bu and bo == bu:
                folded += 1
            elif rng and reloc_diff_only_in(bo, bu, rng):
                reloc_folded += 1
            else:
                skel_mism += 1
        same = (skel_mism == 0 and not byte_fails and not reloc_bad)
    else:
        same = False
    bytes_known = have_bytes
    sm = difflib.SequenceMatcher(None, og, ours)
    skel_sim = sm.ratio()
    reg_sim = _ratio(reg_virtualize(og), reg_virtualize(ours))
    cf_og, cf_ours = cf_sequence(og), cf_sequence(ours)
    cf_sim = _ratio(cf_og, cf_ours) if (cf_og or cf_ours) else 1.0

    # Walk the diff once: build composition counts, first divergence, tagged lines.
    first = None                       # (og_line|None, ours_line|None, kind, i1, j1)
    comp = {"REGISTER_ALLOC": 0, "CONTROL_FLOW": 0, "LOGIC": 0,
            "INSERT(ours)": 0, "DELETE(og)": 0}
    tagged: list = []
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

    # STRUCTURED INSTRUCTION COUNTS. Same source variables the scores and the DIFF COMPOSITION
    # block are computed from, so they cannot disagree with them: `changed_insns` IS the sum of
    # the composition buckets, `matched_insns` the difflib-matched (equal) instructions. The
    # bless-candidate predicate is `counts_agree` -- the BYTE LAYER is unreachable unless the two
    # sides are index-alignable, so a 100.0 % skeleton with counts_agree=false is NOT blessable.
    # Emitting it in a machine field is what turns "is this row a bless candidate" from a
    # re-compile into a query over a stored --json run.
    matched_insns = sum(blk.size for blk in sm.get_matching_blocks())
    changed_insns = sum(comp.values())
    counts = {"og": len(og), "ours": len(ours), "delta": len(ours) - len(og),
              "counts_agree": aligned, "byte_layer_reachable": aligned and have_bytes,
              "matched_insns": matched_insns, "changed_insns": changed_insns,
              "byte_layer_available": have_bytes}

    if as_json:
        print(json.dumps({
            "pass": same,
            "skeleton_pass": skel_same,
            "byte_pass": same and bytes_known,
            "byte_layer_available": bytes_known,
            "render_folded_insns": folded,
            "byte_mismatches": [
                {"index": i, "skel": s, "og": ob, "ours": ub} for i, s, ob, ub in byte_fails],
            "unverified_reloc_insns": unverified if bytes_known else None,
            "reloc_verified_insns": reloc_verified,
            "reloc_addend_folded_insns": reloc_folded,
            "reloc_verify": None if reloc is None else {
                "note": reloc.get("note"), "counts": reloc.get("counts"),
                "failed": [f["why"] for f in (reloc.get("failed") or [])],
            },
            "og_insns": len(og), "ours_insns": len(ours),
            "skeleton_similarity": round(skel_sim, 4),
            "register_normalized_similarity": round(reg_sim, 4),
            "controlflow_similarity": round(cf_sim, 4),
            "composition": comp,
            "first_divergence": None if first is None else {
                "type": first[2], "og_index": first[3], "ours_index": first[4],
                "og": first[0], "ours": first[1],
            },
            # ADDED 2026-10-20 (additive; every key above keeps its name, value and order).
            "counts": counts,
            "source": provenance,
        }, indent=2))
        return same

    print(f"OG insns: {len(og)}   ours: {len(ours)}")
    print(f"INSN COUNTS: og={counts['og']} ours={counts['ours']} delta={counts['delta']} "
          f"counts-agree={'yes' if counts['counts_agree'] else 'no'} "
          f"matched={counts['matched_insns']} changed={counts['changed_insns']} "
          f"byte-layer={'reachable' if counts['byte_layer_reachable'] else 'unreachable'}")
    if provenance:
        print(provenance_line(provenance))
    if reloc is not None:
        for ln in format_reloc_block(reloc):
            print(ln)
    print(f"  skeleton similarity     : {skel_sim*100:5.1f}%   (byte-match proxy — the verdict is on THIS)")
    print(f"  register-normalized     : {reg_sim*100:5.1f}%   (similarity ignoring register *naming*)")
    print(f"  control-flow similarity : {cf_sim*100:5.1f}%   (branch/call/ret spine only)")
    if same:
        if bytes_known:
            extra = f" + {folded} reloc-render-folded" if folded else ""
            rv = ""
            if reloc_verified or reloc_folded:
                rv = f"; {reloc_verified} insn(s) PROVEN by reloc-addend arithmetic"
                rv += (f", {reloc_folded} skeleton diff(s) closed the same way"
                       if reloc_folded else "")
            print(f"RESULT: PASS (byte-identical; {unverified} reloc-operand{extra} "
                  f"insns length-verified only{rv})")
        else:
            print("RESULT: PASS (skeleton only — v1 golden, no byte data; re-bless for the byte layer)")
        return True
    if reloc_bad:
        print(f"RESULT: FAIL (RELOC-ADDEND DOES NOT CLOSE -- {len(reloc_bad)} instruction(s) whose "
              f"relocating operand provably differs from the OG's -- a REAL byte divergence, not a mask)")
        for i in reloc_bad:
            for f in failed_by[i]:
                print(f"  [#{i}] {f['kind']} rva 0x{f['rva']:x} {f['sym'][:56]}: {f['why']}")
        return False
    if skel_mism == 0 and byte_fails:
        print("RESULT: FAIL (skeleton matches, BYTES differ — same shape, wrong encoding "
              "or constant that slipped past masking)")
        for i, s, ob, ub in byte_fails:
            print(f"  [#{i}] {s}")
            print(f"        OG   {ob}")
            print(f"        ours {ub}")
        return False
    print("RESULT: FAIL")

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
    return False


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--src", help="reconstructed source file to compile")
    ap.add_argument("--func", help="dumpbin label of our function (e.g. _MEM_Alloc)")
    ap.add_argument("--backend", choices=["rtm", "sp5", "base", "pack", "pack5", "sp5fe-pack"], default="sp5",
                    help="C++ back-end: rtm=VC6 RTM (8168), sp5=SP5 (8966, OG dominant), "
                         "base=SP6 (9782), pack=Vcpp (8943), pack5=vcpp5 (9044); "
                         "sp5fe-pack=DIAGNOSTIC mix (sp5 front-end + pack c2)")
    ap.add_argument("--flags", default=DEFAULT_FLAGS, help="cl.exe flags (quoted)")
    ap.add_argument("--inc", action="append", default=[], help="extra INCLUDE dir (repeatable)")
    ap.add_argument("--og-va", help="OG function virtual address, e.g. 0x004a41d0")
    ap.add_argument("--og-size", help="OG function size in bytes, e.g. 0x84")
    ap.add_argument("--og-lst", help="pre-saved OG disassembly listing instead of slicing the exe")
    ap.add_argument("--match-file", help="golden path (default <src-dir>/<func>.match)")
    ap.add_argument("--bless", action="store_true", help="write the OG skeleton+bytes as a v2 golden")
    ap.add_argument("--allow-dup", action="store_true",
                    help="bless even if the OG address is already owned by another src in status.json "
                         "(bypasses the double-reconstruction guard; use only for an intentional fold)")
    ap.add_argument("--dump-og", action="store_true", help="print the OG skeleton and exit")
    ap.add_argument("--dump-ours", action="store_true",
                    help="print OUR compiled function's skeleton and exit (mirror of --dump-og). "
                         "Added 2026-08-15 (tick 27x): without this there was NO way to read our own "
                         "emitted instructions -- the staged DUMPBIN.EXE rejects /disasm from the shell "
                         "-- so every 'the OG leas a base, so write a struct assignment' claim was "
                         "unverifiable and had to be banked as CONSISTENT rather than CONFIRMED.")
    ap.add_argument("--no-reloc-verify", action="store_true",
                    help="skip relocation-field verification (DIR32/REL32 addend arithmetic). On by "
                         "default: verification replaces the `#` mask with a CHECK that can fail. Use "
                         "this only to reproduce a pre-verification verdict.")
    ap.add_argument("--brief", action="store_true",
                    help="scores + verdict + first divergence only; suppress the tagged full diff")
    ap.add_argument("--json", action="store_true",
                    help="emit scores, composition and first-divergence as JSON (for batch tooling)")
    a = ap.parse_args()
    # ZERO-SOURCE GUARD before ANY work: --og-va below would otherwise spend a full-exe dumpbin
    # linear sweep before CL.EXE finally reported nothing about the empty source.
    if a.src:
        require_live_source(a.src)

    og_pairs: list | None = None
    if a.og_lst:
        og_pairs = normalize_all([(int(m.group(1), 16), m.group(2).replace(" ", "").lower(), m.group(3))
                                  for m in map(INSN.match, open(a.og_lst, encoding="utf-8")) if m])
    elif a.og_va and a.og_size:
        _va, _sz = int(a.og_va, 16), int(a.og_size, 16)
        # Inline switch tables inside the extent -> checked dd/db data lines (tools/jumptable.py).
        og_pairs = normalize_all(JT.retile_retail(extract_va_range(og_disasm_cached(), _va, _sz), _va, _sz,
                                                  retail_read))

    if a.dump_og:
        if og_pairs is None:
            fail("--dump-og needs --og-va/--og-size or --og-lst")
        print("\n".join(f"{b:<24} {s}" for s, b in og_pairs))
        return 0

    # C++ dumpbin labels contain ? and @ (illegal in Windows filenames), so sanitize
    # when deriving the default golden path.
    #
    # BUG FIXED 2026-07-29 (mass-pivot iteration 66): this used to derive
    # `os.path.dirname(src)/<name>.match`, i.e. `src/<tu>/`, but verify_tu.goldens_for() and
    # audit_bytematch only ever scan `src/<tu>/goldens/`. Every golden blessed WITHOUT an explicit
    # --match-file therefore landed one directory ABOVE the gate and was silently never verified --
    # it still "blessed" and still passed a direct re-run, so nothing looked wrong. Three goldens
    # (cMenuManager::PushMenu, cCinematicEvent::cCinematicEvent, cCamera::InitialiseObject) had
    # accumulated outside the gate before this was caught by a golden count that did not move after
    # a bless. The default now points at the goldens/ subdirectory and creates it if needed.
    safe_func = re.sub(r"[^A-Za-z0-9._-]", "_", a.func) if a.func else None
    match_file = a.match_file or (
        os.path.join(os.path.dirname(a.src), "goldens", f"{safe_func}.match")
        if a.src and safe_func else None)
    if a.bless:
        if og_pairs is None:
            fail("--bless needs an OG source (--og-va/--og-size or --og-lst)")
        if not match_file:
            fail("--bless needs --match-file or --src/--func")
        if not og_pairs:
            # A 0-insn golden is not a check: audit_bytematch / verify_tu would read it as "nothing
            # to disagree with" and call the row verified. Refuse rather than mint a vacuous oracle.
            fail("--bless resolved an EMPTY instruction list: nothing to bless "
                 "(check --og-va/--og-size or --og-lst)")
        bless_dup_guard(a.og_va, a.src, match_file, a.allow_dup)
        # Nothing is created before the guard: a refused bless (double-reconstruction, or a VENDORED
        # address) must leave no directory and no golden behind.
        os.makedirs(os.path.dirname(match_file), exist_ok=True)
        # A v2 golden IS the byte oracle, so its write is atomic + read-back verified. This used to
        # be `with open(match_file, "w") as f: f.write(...)` and open(p,"w") TRUNCATES BEFORE the
        # write evaluates -- a bless that raised mid-payload used to leave a truncated or 0-byte
        # golden where the oracle was (that is the exact failure class that erased a 54 KB TU).
        # newline="\r\n" is NOT cosmetic: the replaced writer ran in TEXT mode, so Windows had
        # already been emitting CRLF with no trailing newline (measured 2026-10-17: 1179/1179 v2
        # goldens pure CRLF, 0 trailing newline). Forcing CRLF reproduces those bytes exactly for a
        # new AND an existing target; style-matching instead would reformat any LF target.
        SW.write_text_atomic(
            match_file,
            GOLDEN_MAGIC + "\n" + "\n".join(f"{b} {s}" for s, b in og_pairs),
            newline="\r\n", backup_dir=GOLDEN_BACKUPS)
        print(f"blessed golden v2 ({len(og_pairs)} insns, bytes included) -> {match_file}")
        # The golden FILE format is deliberately untouched (a `#match-v2` header plus one
        # "<bytes> <skel>" line per insn): every reader splits line 1 as the magic and every other
        # line as bytes+skel, so a metadata line inside the golden would be parsed as an
        # instruction. The tree a bless records is therefore printed here, and in --json below.
        prov = source_provenance(a.src)
        if prov:
            print(provenance_line(prov))
        if a.json:
            print(json.dumps({"blessed": match_file, "og_insns": len(og_pairs),
                              "bytes_included": True, "golden_format": "v2",
                              "source": prov}, indent=2))
        return 0

    legacy_mode = False
    if og_pairs is None:                # regression mode: load golden
        if not (match_file and os.path.exists(match_file)):
            fail("no OG source given and no golden found; pass --og-va/--og-size or --bless first")
        lines = open(match_file, encoding="utf-8").read().splitlines()
        if lines and lines[0] == GOLDEN_MAGIC:       # v2: bytes + strict skeleton
            og_pairs = []
            for ln in lines[1:]:
                if not ln.strip():
                    continue
                b, _, s = ln.partition(" ")
                og_pairs.append((s, b))
        else:                                        # v1: legacy skeleton-only (backward compatible)
            legacy_mode = True
            og_pairs = [(ln, "") for ln in lines if ln.strip()]

    if not (a.src and a.func):
        fail("need --src and --func to compile and compare ours")
    obj = compile_obj(a.src, a.backend, a.flags, a.inc)
    og_size = int(a.og_size, 16) if a.og_size else None
    ours_triples = extract_obj_func(disasm(obj, a.backend), a.func, og_size, to_end=True)
    # The same table rendering on our side, from the obj's own DIR32 relocations (tools/jumptable.py).
    ours_triples = JT.retile_obj(ours_triples, coff_obj(open(obj, "rb").read()), a.func, og_size)
    # Match the OURS normalization to the golden's format so a v1 golden keeps passing under the
    # legacy (all-masked) skeleton it was blessed with, while v2/live get the strict skeleton + bytes.
    ours_pairs = normalize_all_legacy(ours_triples) if legacy_mode else normalize_all(ours_triples)
    if not legacy_mode:     # static-symbol reloc addends rendered as bare literals (owner ruling 21.12 #14)
        ours_pairs = mask_static_reloc_literals(open(obj, "rb").read(), a.func, ours_triples, ours_pairs)
    if a.dump_ours:
        print("\n".join(f"{b:<24} {s}" for s, b in ours_pairs))
        return 0
    reloc = None
    if not a.no_reloc_verify and not legacy_mode and len(ours_triples) == len(ours_pairs):
        og_va_i = int(a.og_va, 16) if a.og_va else (golden_row_va(match_file) if match_file else None)
        reloc = reloc_verify(obj, a.func, ours_triples, og_pairs, og_va_i)
    ok = report(og_pairs, ours_pairs, brief=a.brief, as_json=a.json, reloc=reloc,
                provenance=SOURCE_PROVENANCE.get(obj))
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
