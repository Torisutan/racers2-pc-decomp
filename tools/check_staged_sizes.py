"""check_staged_sizes.py -- prove a proposed pc_size is a true LENGTH, not a distance.

WHY THIS EXISTS. pc_size is a LENGTH: start + size is EXCLUSIVE and the last code byte is
start + size - 1. The recurring staging defect is to write a DISTANCE instead: Ghidra's
`body_end - body_start` is an exclusive difference taken over an INCLUSIVE extent, so it is
exactly one byte LOW, and the written size cuts a terminator in half -- `c2 04 00` (ret 4)
becomes `c2 04`, `e9 <rel32>` loses its last displacement byte. Two agents staged exactly
this class within one hour on 2026-10-17 (0x004360d0 staged 0xa1c where 0xa1d is right,
0x004dd240 staged 0x21c where 0x21d is right) AFTER being warned in prose in their briefs.
Prose is not a control. This check is.

THE RULE (coordinator, 2026-10-17; proven over the 31 coordinator-verified sizes in
docs/evidence/_audit/ledger-cycle-C-verified-rows-2026-10-17.json, which record that the
un-corrected Ghidra body_end-start sizes for the SAME 31 addresses all fail it):
  1. The instruction at start+size-1 must END exactly there. Accepted terminators:
       c3                      ret
       c2 imm16                ret N     -- all THREE bytes inside, and N plausible
       e9 rel32                jmp rel32 (tail jump)
       eb rel8                 jmp rel8  (tail jump)
       cc                      int3 (MSVC emits the tail of a body as int3 pad)
     A `c2` whose imm16 is not a plausible stack-cleanup count is DATA, not a ret, and does
     not terminate anything: measured over the ret-imm rows of status.json the count is
     always non-zero, a multiple of 4, and <= 44, so this rejects garbage like `c2 c20c`
     (ret 3266) while accepting every legitimate row.
  2. The span [start, start+size) must not overlap a DIFFERENT row already in status.json.
     This is the real test: a size that ate the padding or the next function's prologue
     either overlaps the next row or is caught by rule 1.

start+size landing on 0x90/0xcc padding, or directly on a 16-aligned next body, is reported
as PADNEXT and is ADVISORY by default: 3 of the 36 coordinator-verified rows end beside a
`mov edi,edi` next-prologue or a post-body switch table instead of pad (see the fixture), so
a hard pad rule would reject verified sizes. --strict-pad makes it fatal.

THE ADVISORY FIRST-TERMINATOR AXIS (toolh-2, 2026-10-17). Rule 1 proves a span ENDS on a
terminator; it says NOTHING about an earlier terminator inside the body, so 0x004ab450 (a 10-byte
thiscall thunk: b9 40b15800 / e9 86050000 / 6x90) PASSes a 0x957 size -- the byte at start+size-1
is a `ret` belonging to a body the row swallowed. --census and the case table therefore also
linear-sweep the body and report the FIRST accepted terminator (1STTERM column / TERM-CLASS).
Classes: OK | MULTI-RETURN (LEGIT -- MSVC emits one ret per return path; 0x004f4a40 size 0x88 has
an earlier ret at 0x1f) | TAIL-JMP-THUNK (DEFECT CANDIDATE -- a <=0x10 prologue, the code run ends
on a jump, pad follows) | EARLY-TAIL-JMP | EARLY-INT3 | TERM-UNCL (no opinion).
IT IS ADVISORY: it never changes a verdict, an exit code, or the meaning of PASS/FAIL/UNCL. Making
it fatal would need a named legit multi-return case to exempt first, and there are ~1000 of them.

THE PAD-SEPARATED-JMP-INTO-OWN-BODY ARM (a VERDICT arm, 2026-10-19). The ENDS-ON rule also cannot see
a LEAD JUMP THAT LANDS INSIDE ITS OWN SPAN. Measured with the pre-arm tool: 0x0043eaa0:0x1c and
0x004b1000:0x15 both END on a real terminator, so both PASSed rule 1, and only the advisory thunk
class ever mentioned them. What makes them wrong is a SHAPE, not an early terminator: the row LEADS
with an unconditional jmp rel32, the resolved target T is INSIDE the same asserted span, and the only
bytes between the jump and T are 0x90/0xcc alignment pad -- MSVC inter-function pad, i.e. a swallowed
row boundary.
  TIER A (FATAL -- the whole point of the arm): an unconditional jmp rel32 begins within the first
    0x10 bytes of the span, addr < T < addr+size, and EVERY byte from the end of the jump to T is
    0x90/0xcc pad -> PAD-SEPARATED-JMP-INTO-OWN-BODY, verdict FAIL.
  TIER B (ADVISORY -- changes no verdict and no exit code): the same two position conditions WITHOUT
    the pad requirement. 0x004ab450:0x957 is that case (jmp -> 0x004ab9e0, and CODE not pad follows
    the jump): a jump into its own span is otherwise ordinary control flow (merge blocks, loop
    tails), so it is reported for triage and nothing more.
This is NOT the earlier-terminator condition, which stays advisory by adjudication
(hk-control-earlier-terminator-axis: MULTI-RETURN real functions must keep passing). eb rel8 is
deliberately outside the arm: the predicate was scoped to rel32, and a 2-byte lead jump cannot hide a
body the way a 5-byte jump plus pad can.

THE --ledger SIZE AUTHORITY (hk-check-staged-sizes-guard-is-vacuous, 2026-10-19). --ledger used to take
its sizes ONLY from prose mining (PAIR_RE over the --field text), which needs a literal "0xADDR 0xSIZE"
inside a sentence. Measured on docs/evidence/_audit/ledger-fixes-pending.json: 0 of 172 entries carry
one, so the case list was always EMPTY and the tool printed "nothing to check" and exited 3 forever --
on a file the build-slot holder DRAINS. A guard over an empty set is indistinguishable from a guard
that passed. It now resolves each entry's size from the authority that actually holds one: the
status.json row `pc_size`, read through the same load_spans() spans the overlap axis uses, so bare row
keys are normalised by the one parser (parse_row_key) instead of a second one. RESOLVED predicate:
parse_row_key(entry["addr"]) is a non-island row START in status.json with exactly one distinct banked
pc_size. Measured: 162 of 172 resolve over 150 distinct addresses; the 10 that do not (9 data addresses
past .text end 0x0052ea08, plus 0x0052cb90 which has no row) are NAMED on stderr and never get an
invented or defaulted size. MIN_BULK_ROWS refuses a bulk run that resolved too few sizes to tell a
clean file from an unreadable one -- exit 3, never exit 0.

Verdicts: PASS (indterm also passes unless --strict-rule), FAIL, UNCL (could not classify --
bytes are UNINIT/outside the image, or the tail is undecodable). UNCL is NOT a pass.
Exit codes: 0 all checked sizes passed, 1 at least one FAIL, 2 at least one UNCL and no FAIL,
3 usage/setup error, including a bulk (--ledger/--fixture) run whose resolved size count is under
MIN_BULK_ROWS -- a run that checked almost nothing must not look like a run that passed. --selftest
re-asserts the historical split and exits 1 if it ever moves.

Read-only: reads docs/reference/LR2/LEGO Racers 2.exe and ledger JSON. It never compiles and
never writes, so it is safe next to a running build-lock holder.

  python tools/check_staged_sizes.py 0x0046ebc0:0x45 0x004dd240:0x21c
  python tools/check_staged_sizes.py --fixture docs/evidence/_audit/ledger-cycle-C-verified-rows-2026-10-17.json
  python tools/check_staged_sizes.py --ledger  docs/evidence/_audit/ledger-fixes-pending.json
      # sizes come from status.json row pc_size (authority); --field only ADDS prose-mined pairs
  python tools/check_staged_sizes.py --selftest
  python tools/check_staged_sizes.py --census
  python tools/check_staged_sizes.py --coverage
As a library (for the staging reader / check_dup_addr):
  from check_staged_sizes import Oracle, load_spans, check, terminator_axis
"""
import argparse, json, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
if ROOT not in sys.path:
    sys.path.insert(0, os.path.join(ROOT, "tools"))
import read_data_consts as RDC
import audit_jump_tables as AJT      # the in-.text data-island registry (evidence, NOT a gate)

# Pseudo-row state for registry island bytes. It exists so overlaps() can refuse a staged row that
# swallows them, and so census()/coverage() can tell them apart from real rows. A registry entry can
# only ever ADD a rejection: see the ISLAND INVARIANT assertion in selftest().
ISLAND_STATE = "ISLAND"

AUD = os.path.join(ROOT, "docs", "evidence", "_audit")
STATUS = os.path.join(AUD, "status.json")
LEDGER = os.path.join(AUD, "ledger-fixes-pending.json")
FIXTURE = os.path.join(AUD, "ledger-cycle-C-verified-rows-2026-10-17.json")

TEXT_START, TEXT_END = 0x00401000, 0x0052ea08      # .text, AGENTS.md / PE section table
MAX_SIZE = 0x20000                                  # nothing in .text is a legal body this long
RET_IMM_MAX = 0x80                                  # measured band for MSVC6 `ret N`
# MIN_BULK_ROWS -- the NON-VACUITY FLOOR for a BULK input (--ledger / --fixture). A bulk run that
# resolved fewer than this many sizes cannot tell "every proposed size is fine" from "I could not
# read a single size", and those two produce the same summary line. That is exactly how this guard
# went vacuous (see LEDGER SIZE AUTHORITY below). Measured basis 2026-10-19: the live pending ledger
# resolves 162 of 172 entries, so the floor is about 1/7 of the real population, and
# tools/dep_index_guard.py MIN_ENTRIES=25 is the precedent -- same number on purpose. Explicit
# ADDR:SIZE arguments are NOT bulk and are never gated: one deliberate question about one size is
# the oldest use this tool has.
MIN_BULK_ROWS = 25

HEX_RE = re.compile(r"0[xX][0-9a-fA-F]+")
PAIR_RE = re.compile(r"(0[xX][0-9a-fA-F]{6,8})[ \t]+(0[xX][0-9a-fA-F]{1,6})\b")

# code -> the written-rule spec string
TERM_OK = {"ret": "c3", "int3": "cc", "retn": "c2 imm16", "jmp32": "e9 rel32", "jmp8": "eb rel8"}
TERM_IND = {"jmp-ind": "ff /4 indirect tail jump"}

REGS = ["eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"]


def parse_addr(v):
    """Ledger keys may carry a `#sFileName` suffix -- int(k.split('#')[0],16)."""
    s = str(v).strip()
    m = HEX_RE.match(s) or HEX_RE.search(s)
    return int(m.group(0), 16) if m else None


def parse_size(v):
    if v is None:
        return None
    if isinstance(v, int):
        return v
    m = HEX_RE.search(str(v))
    if m:
        return int(m.group(0), 16)
    try:
        return int(str(v).strip(), 0)
    except Exception:
        return None


def hexs(v):
    return "-" if v is None else ("0x%x" % v)


# ------------------------------------------------------------------ LEDGER ROW KEYS
# A status.json row KEY is an address, and 910 of the 6,281 keys are spelled WITHOUT the `0x`
# prefix. Predicate (measured 2026-10-19): `key.split("#")[0]` does not match ^0x[0-9a-f]{8}$. All
# 910 are the CRT dynamic-initializer jump thunks rowed by
# docs/evidence/_audit/thunk-rows-910-batch-2026-10-18.md (state IDENTIFIED, src empty, pc_size 0x5
# each, 4,550 B). parse_addr() cannot see them -- HEX_RE demands a 0x -- so load_spans() DROPPED
# all 910 and main() never read the drop-list: 14.5 % of the ledger never reached overlaps(), and a
# staged row that swallowed one of those thunks was ACCEPTED (measured pre-fix: 0x00401060:0x15 ->
# PASS, OVERLAP=0, exit 0, although bare row 00401070 owns 00401070..00401075 inside it).
# A bare key is HEX, NEVER DECIMAL: int("00401000") is 401000 = 0x61e68, a plausible but WRONG .text
# address. Same hazard reconcile_ps2_names.norm_key() documents for the same key population.
BARE_KEY_RE = re.compile(r"[0-9a-fA-F]{6,8}$")


def parse_row_key(v):
    """(address, was_bare) for a ledger row KEY. A bare `00401070` is promoted as HEX, always.
    (None, False) means UNREADABLE: the caller must not let such a row slip past overlaps()."""
    s = str(v).strip().split("#")[0].strip()
    a = parse_addr(s)
    if a is not None:
        return a, False
    if BARE_KEY_RE.match(s):
        return int(s, 16), True
    return None, False


class Oracle(object):
    """The retail image, decoded just far enough to answer 'does an instruction end here?'."""

    def __init__(self, path=None):
        with open(path or RDC.EXE, "rb") as f:
            self.buf = f.read()
        self.base, self.secs = RDC.load_sections(self.buf)

    def read(self, va, n):
        """Bytes at a VA. None means UNINIT or off-image -- NEVER treated as zero."""
        try:
            return RDC.read(self.buf, self.secs, va, n)
        except SystemExit:
            return None

    def tail(self, end, n=8):
        return self.read(end - n, n)

    def terminator(self, end):
        """(code, spec, note). code in TERM_OK / TERM_IND / 'noterm' / 'uncl'."""
        t = self.tail(end)
        if t is None or len(t) < 5:
            return ("uncl", "-", "no bytes at 0x%08x (UNINIT or outside the image)" % end)
        b = t[-1]
        if b == 0xC3:
            return ("ret", TERM_OK["ret"], "ret")
        if b == 0xCC:
            return ("int3", TERM_OK["int3"], "int3/cc tail pad")
        if t[-3] == 0xC2:
            n = int.from_bytes(t[-2:], "little")
            if n == 0 or n > RET_IMM_MAX or n % 4:
                return ("noterm", "-", "c2 imm16 at end-2 counts %d bytes -- not a plausible "
                        "stack cleanup (measured band: 4..%d, multiple of 4), so this c2 is DATA"
                        % (n, RET_IMM_MAX))
            return ("retn", TERM_OK["retn"], "ret %d, third byte is the last" % n)
        if t[-5] == 0xE9:
            rel = int.from_bytes(t[-4:], "little", signed=True)
            return ("jmp32", TERM_OK["jmp32"], "jmp rel32 to 0x%08x" % (end + rel))
        if t[-2] == 0xEB:
            rel = int.from_bytes(t[-1:], "little", signed=True)
            return ("jmp8", TERM_OK["jmp8"], "jmp rel8 to 0x%08x" % (end + rel))
        # ff /4 indirect tail jumps: jmp [addr32] (6), jmp [reg+disp8] (3), jmp [reg] (2)
        if len(t) >= 6 and t[-6] == 0xFF and t[-5] == 0x25:
            return ("jmp-ind", TERM_IND["jmp-ind"], "jmp dword ptr [0x%08x]"
                    % int.from_bytes(t[-4:], "little"))
        if t[-3] == 0xFF and (t[-2] & 0xF8) == 0x60 and (t[-2] & 7) != 4:
            return ("jmp-ind", TERM_IND["jmp-ind"], "jmp dword ptr [%s+0x%x]"
                    % (REGS[t[-2] & 7], t[-1]))
        if t[-2] == 0xFF and (t[-1] & 0xF8) == 0x20 and (t[-1] & 7) not in (4, 5):
            return ("jmp-ind", TERM_IND["jmp-ind"], "jmp dword ptr [%s]" % REGS[t[-1] & 7])
        return ("noterm", "-", "last 8 bytes %s: no accepted terminator ENDS at 0x%08x (%s)"
                % (t.hex(), end, self.why_noterm(t)))

    @staticmethod
    def why_noterm(t):
        """Name the likely defect class so the author knows what to fix FIRST."""
        if t[-1] == 0x90:
            k = 1
            while k < len(t) and t[-1 - k] == 0x90:
                k += 1
            return "size runs %d byte(s) into 0x90 PADDING -- it is a distance to the pad, " \
                   "not an extent; back it off to the last code byte" % k
        if t[-3:] == b"\x8d\x49\x00":
            return "size ends on the MSVC `lea ecx,[ecx]` alignment NOP -- back it off by 3"
        if t[-2:] == b"\x8b\xff":
            return "size ends on `mov edi,edi` -- the first 2 bytes of the NEXT function"
        if t[-2] == 0xC2 and 0 < int.from_bytes(t[-1:] + b"\x00", "little") <= RET_IMM_MAX:
            return "TRUNCATED `ret imm16`: c2 at end-2 needs 1 MORE byte -- the size is 1 LOW"
        if t[-4] == 0xE9:
            return "TRUNCATED `jmp rel32`: e9 at end-4 needs 1 MORE byte -- the size is 1 LOW"
        if t[-3] == 0xE9:
            return "TRUNCATED `jmp rel32`: e9 at end-3 needs 2 MORE bytes -- the size is 2 LOW"
        if t[-2] == 0x00 and t[-4] == 0xC2:
            return "TRUNCATED `ret imm16`: the size is 1 or 2 LOW"
        return "no terminator class recognised in the tail"

    def boundary(self, end):
        """What starts at start+size. Advisory unless --strict-pad."""
        n = self.read(end, 4)
        if n is None:
            return ("uncl", "no bytes at start+size")
        if n[0] in (0x90, 0xCC):
            return ("pad", "%s padding" % ("0x90" if n[0] == 0x90 else "0xcc"))
        if n[0] == 0x8B and n[1] == 0xFF:
            return ("next-prologue", "`mov edi,edi` = next function body (dense code)")
        if n[0] == 0x55:
            return ("next-prologue", "`push ebp` = next function body (dense code)")
        if n[0] == 0x8D and n[1] == 0x49 and n[2] == 0x00:
            return ("pad", "`lea ecx,[ecx]` alignment NOP")
        if end % 16 == 0:
            return ("aligned", "16-aligned next body, bytes %s" % n[:2].hex())
        return ("other", "bytes %s (post-body data table or mid-code)" % n[:3].hex())

    def in_text(self, va):
        return TEXT_START <= va < TEXT_END


def load_spans(path=STATUS, islands=AJT.ISLANDS):
    """[(start, end, key, state, vendor, src)] from status.json, plus the DATA-ISLAND pseudo-rows.

    Returns (spans, dropped, n_bare_promoted). `dropped` is every ledger key whose address or
    pc_size could not be read: a NON-EMPTY list means overlaps() is BLIND to those rows, so main()
    treats it as FATAL (exit 3) unless --allow-unparsed-keys. `n_bare_promoted` is how many rows had
    a key spelled without `0x`; those are normalised to `0x%08x` HEX by parse_row_key() and take
    their real span into the overlap axis -- they are never silently skipped again.

    Keys may carry a `#sFileName` suffix. RESOLVED registry islands are appended with state
    ISLAND_STATE so overlaps() refuses any staged row that swallows them -- that is what makes an
    in-.text jump table stop being free real estate for the next staging pass. Rules:
      * a MISSING registry is a no-op (the file is additive evidence, not a required input);
      * status=unresolved entries are NEVER folded in: their extent is not trusted, so claiming a
        range for them would be guessing;
      * nothing here can make a check PASS -- islands only ever enter the overlap REJECT list, and
        census() skips them so they are never counted as rows. Pass islands=None with
        load_islands(...)(resolved_only) semantics, or use --no-islands, to see the bare ledger.
    """
    with open(path, encoding="utf-8") as f:
        data = json.load(f)
    fns = data.get("functions", data)
    out, dropped, promoted = [], [], 0
    for k, v in fns.items():
        head = str(k).split("#")[0]
        a, bare = parse_row_key(head)
        s = parse_size(v.get("pc_size"))
        if a is None or s is None:
            dropped.append(k)
            continue
        if bare:
            promoted += 1
            # keep the suffix, spell the address canonically, and SAY so -- the rejection text then
            # tells the author the row they collided with came from a bare key.
            k = "0x%08x%s [BARE-KEY]" % (a, str(k)[len(head):])
        out.append((a, a + s, k, v.get("state", ""), str(v.get("vendor", ""))[:24],
                    str(v.get("src", ""))[:40]))
    if islands:
        for lo, hi, e in AJT.load_islands(islands)[0]:
            out.append((lo, hi, "ISLAND %s+0x%x %s owner %s" % (
                e["start"], e["bytes"], e["kind"], e.get("owner") or "?"),
                ISLAND_STATE, "", ""))
    out.sort()
    return out, dropped, promoted


def overlaps(spans, addr, size, self_ok=True):
    """Rows whose SPAN intersects [addr, addr+size). The row at `addr` itself is excluded
    (that is the row being staged/corrected), everything else is a real collision."""
    end = addr + size
    hit = []
    for lo, hi, k, state, vendor, src in spans:
        if hi <= lo:
            continue
        if lo < end and addr < hi:
            if self_ok and lo == addr and state != ISLAND_STATE:
                # `self_ok` exists so the ROW being staged does not collide with its own banked
                # span. An ISLAND pseudo-row is never the row being staged -- a proposal that
                # STARTS on a recorded island is exactly the steal we want to refuse, so islands
                # ignore self_ok. (Strictly more rejections: it can never rescue a proposal.)
                continue
            hit.append("%s (%s%s) %08x..%08x" % (k, state,
                       (" vendor=" + vendor) if vendor else "", lo, hi))
        # (the ISLAND pseudo-rows land in the same list: a staged row that swallows a recorded
        #  jump table / LUT is a FAIL, and the message names the island and its owner row)
    return hit


def nearest(oc, addr, size, window=0x18, limit=3):
    """Nearest sizes that DO end on a terminator -- the FIRST-DIVERGENCE pointer for the author."""
    out = []
    for delta in range(-window, window + 1):
        if delta == 0:
            continue
        cand = size + delta
        if cand <= 0 or addr + cand > TEXT_END:
            continue
        code, spec, _ = oc.terminator(addr + cand)
        if code in ("noterm", "uncl"):
            continue
        out.append({"size": hexs(cand), "term": code, "delta": delta,
                    "padnext": oc.boundary(addr + cand)[0]})
    out.sort(key=lambda d: abs(d["delta"]))
    return out[:limit]


# ------------------------------------------------------- FIRST-TERMINATOR AXIS (advisory only)
# THE BLIND SPOT THIS COVERS. The written rule proves a span ENDS on a terminator. It says nothing
# about an EARLIER terminator inside the body, so a 10-byte thiscall thunk at 0x004ab450
# (b9 40b15800 / e9 86050000 / 6x90) still PASSes a 0x957 size: the byte at start+size-1 happens to
# be a `ret` belonging to code the row swallowed. This axis linear-sweeps the body and reports the
# FIRST accepted terminator. It is ADVISORY: it adds a column, it never changes verdict/exit code.
# A row is legitimately early (MULTI-RETURN: MSVC emits one `ret` per return path), so a hard rule
# would need a named legit multi-return case first -- 0x004f4a40 size 0x88 (earlier ret at 0x1f) is
# exactly that, which is why TAIL-JMP-THUNK is the only class called a defect.
#
# WHY THE BARE EARLY-TERMINATOR CLAIM IS STILL ONLY A FLAG. No local fact separates a legitimate
# multi-return row from a swallowed boundary -- the oversized row even linear-tiles to its own end --
# so that class says "adjudicate this against the next row", never "this is wrong".
#
# SUPERSEDED CLAIM, KEPT ON THE RECORD (2026-10-19). This block used to read: 0x0043eaa0 (b9
# 00d15600 / e9 06000000 / 6x90 / body / c3, size 0x1c) "shares the thunk SHAPE but is a legitimate
# jump-OVER-an-alignment-pad: its jump target is inside the row and the body really does end at
# +0x1c". Measurement refutes it: the row is banked in status.json at pc_size 0xa (the extent of its
# own jmp rel32), and the bytes a 0x1c span swallows begin at 0x0043eab0, past 6 bytes of 0x90 pad.
# That is the TIER A shape exactly, so pad_separated_jump() now calls it FATAL. What survives as
# advisory is the early-terminator claim above, which no local fact can settle.

I386_PREFIXES = frozenset((0x66, 0x67, 0xF0, 0xF2, 0xF3, 0x26, 0x2E, 0x36, 0x3E, 0x64, 0x65))
# 0F-prefixed opcodes that take NO modrm byte. Anything else 0F is assumed to take one; an 0F
# opcode this table does not cover returns None (refuse) rather than guessing a length.
I386_0F_NOMODRM = frozenset((0x05, 0x0B, 0x09, 0x30, 0x31, 0x34, 0x35, 0xA0, 0xA1, 0xA2,
                             0xA8, 0xA9, 0xAA, 0x06, 0x07))
I386_0F_IMM8 = frozenset((0x0F, 0xA4, 0xAC, 0xBA, 0x70, 0x71, 0x72, 0x73, 0xC2, 0xC4, 0xC5, 0xC6,
                          0x3A))


def _i386_table():
    """[(modrm, imm_bytes)] per 1-byte opcode. imm -1/-2 = immediate only when modrm reg in (0,1)
    (the F6/F7 groups), sized 1 and 4. Anything the sweep may legitimately meet is covered;
    an opcode that is not covered yields a None length, which makes the axis silent."""
    t = {}
    for op in range(0x100):
        t[op] = (False, 0)
    for base in (0x00, 0x08, 0x10, 0x18, 0x20, 0x28, 0x30, 0x38):
        for i in range(6):
            t[base + i] = (True, 0)
    for op in (0x06, 0x07, 0x0E, 0x16, 0x17, 0x1E, 0x1F, 0x27, 0x2F, 0x37, 0x3F):
        t[op] = (False, 0)
    for op in range(0x40, 0x60):
        t[op] = (False, 0)
    t[0x62] = (True, 0)
    t[0x63] = (True, 0)
    t[0x68] = (False, 4)
    t[0x6A] = (False, 1)
    t[0x69] = (True, 4)
    t[0x6B] = (True, 1)
    for op in range(0x70, 0x80):
        t[op] = (False, 1)
    for op in range(0x80, 0x90):
        t[op] = (True, 0)
    t[0x80] = (True, 1)
    t[0x81] = (True, 4)
    t[0x82] = (True, 1)
    t[0x83] = (True, 1)
    for op in range(0xA0, 0xA4):
        t[op] = (False, 4)
    t[0xA8] = (False, 1)
    t[0xA9] = (False, 4)
    for op in range(0xB0, 0xB8):
        t[op] = (False, 1)
    for op in range(0xB8, 0xC0):
        t[op] = (False, 4)
    t[0xC0] = (True, 1)
    t[0xC1] = (True, 1)
    t[0xC2] = (False, 2)
    t[0xC4] = (True, 0)
    t[0xC5] = (True, 0)
    t[0xC6] = (True, 1)
    t[0xC7] = (True, 4)
    t[0xC8] = (False, 3)
    t[0xCA] = (False, 2)
    t[0xCD] = (False, 1)
    t[0x9A] = (False, 6)
    t[0xD4] = (False, 1)
    t[0xD5] = (False, 1)
    for op in range(0xD0, 0xE0):
        t[op] = (True, 0)
    for op in range(0xE0, 0xE4):
        t[op] = (False, 1)
    for op in (0xE4, 0xE5, 0xE6, 0xE7):
        t[op] = (False, 1)
    t[0xE8] = (False, 4)
    t[0xE9] = (False, 4)
    t[0xEA] = (False, 6)
    t[0xEB] = (False, 1)
    t[0xF6] = (True, -1)
    t[0xF7] = (True, -2)
    t[0xFE] = (True, 0)
    t[0xFF] = (True, 0)
    return t


I386_T1 = _i386_table()


def _i386_modrm_len(b, i, addr16):
    """Index just past modrm+SIB+disp, starting AT the modrm byte. None if the bytes run out."""
    if i >= len(b):
        return None
    mod, rm = (b[i] >> 6) & 3, b[i] & 7
    i += 1
    if mod == 3:
        return i
    if rm == 4:
        if i >= len(b):
            return None
        if mod == 0 and (b[i] & 7) == 5:
            i += 2 if addr16 else 4
        i += 1
    elif rm == 5 and mod == 0:
        i += 2 if addr16 else 4
    if mod == 1:
        i += 1
    elif mod == 2:
        i += 2 if addr16 else 4
    return i if i <= len(b) else None


def i386_len(b, i):
    """Instruction length at b[i], or None when this decoder refuses to guess (unknown opcode,
    0F 3A/38 three-byte escape, truncated operands). None keeps the axis ADVISORY and silent."""
    start, n = i, len(b)
    opsize16 = addr16 = False
    while i < n and b[i] in I386_PREFIXES:
        if b[i] == 0x66:
            opsize16 = True
        elif b[i] == 0x67:
            addr16 = True
        i += 1
    if i >= n:
        return None
    op = b[i]
    if op == 0x0F:
        if i + 1 >= n:
            return None
        op2 = b[i + 1]
        i += 2
        if 0x80 <= op2 <= 0x8F:
            return i + 4 - start
        if 0xC8 <= op2 <= 0xCF:
            return i - start
        if op2 in I386_0F_NOMODRM or op2 in (0x38, 0x3A):
            return None if op2 in (0x38, 0x3A) else i - start
        j = _i386_modrm_len(b, i, addr16)
        if j is None:
            return None
        return j + (1 if op2 in I386_0F_IMM8 else 0) - start
    modrm, imm = I386_T1[op]
    if imm in (-1, -2):
        if i + 1 >= n:
            return None
        imm = (1 if imm == -1 else 4) if ((b[i + 1] >> 3) & 7) in (0, 1) else 0
    if opsize16:
        imm = {4: 2, 2: 4, 6: 4}.get(imm, imm)
    i += 1
    if modrm:
        j = _i386_modrm_len(b, i, addr16)
        if j is None:
            return None
        i = j
    i += imm
    return i - start if i <= n else None


def _padafter(b, off):
    """True when the CODE RUN ends at off: 0x90/0xcc pad starts there, or the read ran out."""
    return True if off >= len(b) else b[off] in (0x90, 0xCC)


def _term_insn(b, off, size, base):
    """Accepted terminator at b[off]? Returns (code, detail, ended) or None, or ("stop", detail, 0)
    when the sweep must stop and abstain. Same accepted set as Oracle.terminator.
    An unconditional jump terminates only when it LEAVES the span or the code run ENDS there
    (0x90/0xcc pad follows): an interior `jmp` to a merge point is control flow, and a
    `ff 24 85 <tbl>` switch dispatch is followed by jump-TABLE DATA that a linear sweep cannot
    decode -- there the axis abstains rather than inventing an early terminator.

    b[] is indexed by OFFSET WITHIN THE SPAN, so every offset here (tgt included) is span-relative;
    `base` is the span's VA and exists ONLY so the rendered target is an absolute address. It used to
    be missing, which made a tail jump print its own displacement as if it were a VA (0x004ab450's
    `jmp` rendered as the nonsense 0x00000590 instead of 0x004ab9e0). It is a required argument, so a
    future caller cannot reintroduce that silently. Verdict logic is untouched: `leaves` below stays
    span-relative on purpose."""
    op = b[off]
    if op == 0xC3:
        return ("ret", "ret", False)
    if op == 0xCC:
        return ("int3", "int3/cc pad", False)
    if op == 0xC2:
        if off + 3 > len(b):
            return None
        k = int.from_bytes(b[off + 1:off + 3], "little")
        return ("retn", "ret %d" % k, False) if (k and k <= RET_IMM_MAX and k % 4 == 0) else None
    if op in (0xE9, 0xEB):
        w = 5 if op == 0xE9 else 2
        if off + w > len(b):
            return None
        rel = int.from_bytes(b[off + 1:off + w], "little", signed=True)
        tgt = off + w + rel
        ended = _padafter(b, off + w)
        leaves = tgt < 0 or tgt >= size
        if not (ended or leaves):
            return None
        return ("jmp32" if op == 0xE9 else "jmp8",
                "jmp rel%d -> 0x%08x (%s)" % (32 if op == 0xE9 else 8, base + tgt,
                                              "code run ends: pad follows" if ended
                                              else "leaves the span"), ended)
    if op == 0xFF:
        if off + 1 >= len(b) or ((b[off + 1] >> 3) & 7) != 4:
            return None
        L = i386_len(b, off)
        if not L:
            return None
        if not _padafter(b, off + L):
            return ("stop", "ff /4 indirect jump at +%d is followed by code, not pad -- a switch "
                            "dispatch whose table a linear sweep cannot decode; no opinion" % off, 0)
        return ("jmp-ind", "ff /4 indirect jump, code run ends there", True)
    return None


def first_terminator(oc, addr, size, cap=0x1000):
    """Linear forward sweep from addr. (code, distance, detail) for the FIRST accepted terminator
    inside [addr, addr+size); code 'decofail'/'stop'/'nobytes'/'past-cap' mean NO OPINION. The
    final instruction of a correct row IS its terminator, so distance == size is the normal,
    silent case -- this is what makes the axis quiet on well-formed bodies."""
    n = min(size, cap)
    b = oc.read(addr, n)
    if not b:
        return ("nobytes", None, "no bytes at 0x%08x (UNINIT or outside the image)" % addr)
    off = 0
    while off < len(b):
        L = i386_len(b, off)
        if not L or L <= 0:
            return ("decofail", off, "undecodable opcode %02x at 0x%08x+%d -- no opinion"
                    % (b[off], addr, off))
        t = _term_insn(b, off, size, addr)
        if t:
            if t[0] == "stop":
                return ("stop", None, t[1])
            return (t[0], off + L, t[1])
        off += L
    return ("past-cap", None, "no accepted terminator in the first 0x%x bytes" % n)


TERM_DEFECT = ("TAIL-JMP-THUNK",)          # the ONLY class this axis calls a defect (advisory)
THUNK_MAX = 0x10                           # a thunk is a prologue + one jump, never longer
NO_OPINION = ("decofail", "stop", "nobytes", "past-cap")


def terminator_axis(oc, addr, size):
    """Advisory verdict for one row -- NEVER a verdict, never an exit code. Returns
    {first_term, first_term_at, term_class, term_note}. Classes:
      OK              the first accepted terminator is exactly the end of the span (normal)
      MULTI-RETURN    LEGIT -- an earlier `ret`/`ret N`. MSVC6 emits one ret per return path, so
                      this is expected on ~1 row in 5; 0x004f4a40 size 0x88 (earlier ret at 0x1f)
                      is the named legit case. Advisory only, no action.
      TAIL-JMP-THUNK  DEFECT CANDIDATE -- <= 0x%x of prologue, the code run ENDS on a jump (0x90/0xcc
                      pad follows), so a larger pc_size would have swallowed padding and the next
                      body. 0x004ab450 (b9 40b15800 / e9 86050000 / 6x90: real extent 0xa, proposed
                      0x957, which the ENDS-ON rule still PASSes) is the proof case. Adjudicate
                      against the next row. (0x0043eaa0 used to be cited here as the same SHAPE
                      LEGITIMATELY, jumping over a pad into a body that really ends at +0x1c --
                      SUPERSEDED 2026-10-19: that row is banked at pc_size 0xa, and its 0x1c variant
                      is now FATAL under PAD-SEPARATED-JMP-INTO-OWN-BODY. Right flag, wrong verdict.)
      EARLY-TAIL-JMP  advisory -- a jump out of the code run deeper in the body (hot/cold split).
      EARLY-INT3      advisory -- int3 pad inside the span.
      TERM-UNCL       no opinion: the sweep could not decode, or hit a switch dispatch.
    """ % THUNK_MAX
    code, dist, detail = first_terminator(oc, addr, size)
    out = {"first_term": code, "first_term_at": dist, "term_class": "TERM-UNCL", "term_note": detail}
    if dist is None:
        return out
    if dist == size:
        out["term_class"] = "OK"
        return out
    if dist > size:
        out["term_note"] = "first terminator at %d is past size %d -- no opinion" % (dist, size)
        return out
    if code in ("ret", "retn"):
        out["term_class"] = "MULTI-RETURN"
        return out
    if code in ("int3",):
        out["term_class"] = "EARLY-INT3"
        return out
    if code in ("jmp32", "jmp8", "jmp-ind"):
        # the defect claim needs a BYTE FACT, not a buffer edge: pad really follows the jump
        nxt = oc.read(addr + dist, 2)
        if dist <= THUNK_MAX and nxt and nxt[0] in (0x90, 0xCC):
            out["term_class"] = "TAIL-JMP-THUNK"
            out["term_note"] = "%s | 0x%02x pad follows at 0x%08x, so the body really ended at " \
                               "0x%08x (+0x%x); pc_size 0x%x is %d bytes too long" \
                               % (detail, nxt[0], addr + dist, addr + dist, dist, size, size - dist)
        else:
            out["term_class"] = "EARLY-TAIL-JMP"
        return out
    return out




# ------------------------------------------------- PAD-SEPARATED JMP INTO ITS OWN BODY (ARM)
# See the module docstring for the rule. TIER A (FATAL) requires pad separation, TIER B (ADVISORY)
# does not. The arm ABSTAINS ("-") whenever it cannot decode, so it can only ever ADD a rejection on
# evidence -- it can never rescue a proposal or invent a rejection. Same asymmetry as the data-island
# registry above.
PADJMP_WINDOW = 0x10        # a LEAD jump starts in the prologue, never deeper
PADJMP_PROBE = 0x40         # bytes decoded to find the instruction starts inside the window


def pad_separated_jump(oc, addr, size, window=PADJMP_WINDOW):
    """(start, size) -> {padjmp, padjmp_jmp, padjmp_target, padjmp_pad, padjmp_note}.
    padjmp is "FATAL" (TIER A), "ADVISORY" (TIER B) or "-" (no opinion, no claim). Linear-sweep
    decode from the row start; the first instruction start in [0, window) that is an unconditional
    jmp rel32 whose target lands strictly inside the span decides the tier."""
    out = {"padjmp": "-", "padjmp_jmp": None, "padjmp_target": None, "padjmp_pad": None,
           "padjmp_note": ""}
    b = oc.read(addr, min(size, PADJMP_PROBE))
    if not b:
        out["padjmp_note"] = "no bytes at 0x%08x -- no opinion" % addr
        return out
    off = 0
    while off < min(window, len(b)):
        L = i386_len(b, off)
        if not L or L <= 0:
            out["padjmp_note"] = ("undecodable opcode %02x at 0x%08x+%d -- no opinion"
                                    % (b[off], addr, off))
            return out
        if b[off] == 0xE9 and off + 5 <= len(b) and off + 5 <= size:
            rel = int.from_bytes(b[off + 1:off + 5], "little", signed=True)
            jmp_va, tgt = addr + off, addr + off + 5 + rel
            if addr < tgt < addr + size:
                padlen = tgt - (jmp_va + 5)
                pb = oc.read(jmp_va + 5, padlen) if padlen > 0 else b""
                if pb is None:
                    out["padjmp_note"] = "no bytes between the jump and its target -- no opinion"
                    return out
                out["padjmp_jmp"] = "0x%08x" % jmp_va
                out["padjmp_target"] = "0x%08x" % tgt
                out["padjmp_pad"] = padlen
                if padlen > 0 and all(x in (0x90, 0xCC) for x in pb):
                    out["padjmp"] = "FATAL"
                    out["padjmp_note"] = (
                        "jmp 0x%08x -> 0x%08x: the target is INSIDE the asserted span 0x%08x..0x%08x "
                        "(+%d) and %d byte(s) of 0x90/0xcc pad separate the jump from it, so the span "
                        "begins by jumping over the boundary MSVC put between two functions -- a "
                        "swallowed row boundary, not a function body"
                        % (jmp_va, tgt, addr, addr + size, tgt - addr, padlen))
                else:
                    out["padjmp"] = "ADVISORY"
                    out["padjmp_note"] = (
                        "jmp 0x%08x -> 0x%08x: the target is INSIDE the asserted span 0x%08x..0x%08x "
                        "(+%d), but the %d byte(s) between the jump and the target are not all pad -- "
                        "TIER B triage only: an interior jump is ordinary control flow"
                        % (jmp_va, tgt, addr, addr + size, tgt - addr, padlen))
                return out
        if b[off] in (0xC3, 0xCC):
            break               # the code run ended before any lead jump: nothing to say
        off += L
    return out


def check(oc, spans, addr, size, strict_rule=False, strict_pad=False, window=0x18):
    """Machine-readable verdict for one (start, size) proposal."""
    r = {"addr": "0x%08x" % addr, "size": hexs(size), "verdict": "UNCL", "term": "-",
         "spec": "-", "padnext": "-", "boundary": "", "overlap": [], "suggest": [], "note": "",
         "first_term": "-", "first_term_at": None, "term_class": "-", "term_note": "",
         "padjmp": "-", "padjmp_jmp": None, "padjmp_target": None, "padjmp_pad": None,
         "padjmp_note": ""}
    if size is None or size <= 0:
        r["verdict"], r["note"] = "FAIL", "pc_size missing or not > 0"
        return r
    if addr < TEXT_START or addr >= TEXT_END:
        r["verdict"] = "FAIL"
        r["note"] = "start is outside .text %s..%s -- a data row has no instruction terminator" % (
            hexs(TEXT_START), hexs(TEXT_END))
        return r
    if size > MAX_SIZE:
        r["verdict"] = "FAIL"
        r["note"] = "size %s exceeds the largest plausible .text body (%s)" % (hexs(size), hexs(MAX_SIZE))
        return r
    if addr + size > TEXT_END:
        r["verdict"] = "FAIL"
        r["note"] = "span ends 0x%08x, past .text end %s" % (addr + size, hexs(TEXT_END))
        return r
    end = addr + size
    code, spec, note = oc.terminator(end)
    r["term"], r["spec"], r["note"] = code, spec, note
    pad, padnote = oc.boundary(end)
    r["padnext"], r["boundary"] = pad, padnote
    if code == "uncl":
        r["verdict"] = "UNCL"
    elif code == "noterm":
        r["verdict"] = "FAIL"
    elif code in TERM_IND and strict_rule:
        r["verdict"] = "FAIL"
        r["note"] = note + " -- rejected: --strict-rule allows only " + ", ".join(TERM_OK.values())
    else:
        r["verdict"] = "PASS"
    r["overlap"] = overlaps(spans, addr, size)
    if r["overlap"]:
        r["verdict"] = "FAIL"
        r["note"] = ("OVERLAPS an existing status.json row: " + "; ".join(r["overlap"][:3])
                     + (" | " + r["note"] if r["note"] else ""))
    if strict_pad and pad in ("other", "uncl"):
        r["verdict"] = "FAIL"
        r["note"] = "PADNEXT=%s and --strict-pad is set: %s | %s" % (pad, padnote, r["note"])
    # PAD-SEPARATED-JMP-INTO-OWN-BODY: a VERDICT arm, unlike the advisory axis computed after it. An
    # asserted span that LEADS with a jmp rel32 landing on its own body across alignment pad is a
    # swallowed row boundary, and rule 1 cannot see it -- pre-arm, 0x0043eaa0:0x1c and 0x004b1000:0x15
    # both PASSed. TIER B lands in the same fields and never touches the verdict.
    r.update(pad_separated_jump(oc, addr, size))
    if r["padjmp"] == "FATAL":
        r["verdict"] = "FAIL"
        r["note"] = ("PAD-SEPARATED-JMP-INTO-OWN-BODY: " + r["padjmp_note"]
                       + (" | " + r["note"] if r["note"] else ""))
    # ADVISORY, computed LAST so it cannot touch any verdict above. It never sets r["verdict"].
    r.update(terminator_axis(oc, addr, size))
    if r["verdict"] != "PASS":
        r["suggest"] = nearest(oc, addr, size, window)
    return r


# ---------------------------------------------------------------- fixture / ledger bulk
def iter_rows(path, key=None):
    with open(path, encoding="utf-8") as f:
        data = json.load(f)
    if isinstance(data, list):
        groups = [("rows", data)]
    elif key:
        groups = [(key, data[key])]
    else:
        groups = [(k, v) for k, v in data.items() if isinstance(v, list)]
    for gname, rows in groups:
        for r in rows:
            if not isinstance(r, dict):
                continue
            a = parse_addr(r.get("addr") or r.get("pc_addr") or r.get("start"))
            s = parse_size(r.get("pc_size") or r.get("size"))
            if a is None or s is None:
                continue
            yield gname, a, s, r


def ledger_pairs(path, fields=("correct",), max_size=MAX_SIZE):
    with open(path, encoding="utf-8") as f:
        data = json.load(f)
    entries = data.get("fixes", data) if isinstance(data, dict) else data
    for e in entries:
        if not isinstance(e, dict):
            continue
        for fld in fields:
            for m in PAIR_RE.finditer(str(e.get(fld, ""))):
                a, s = int(m.group(1), 16), int(m.group(2), 16)
                if s == 0 or s > max_size:
                    continue          # an address list, not an addr/size pair
                yield e.get("id", "?"), fld, a, s


# ------------------------------------------------------------- LEDGER SIZE AUTHORITY
# WHY THIS EXISTS (hk-check-staged-sizes-guard-is-vacuous, 2026-10-19). The --ledger path used to get
# its sizes ONLY from PAIR_RE prose mining, which needs the literal text "0xADDR 0xSIZE" inside the
# --field string. Measured on docs/evidence/_audit/ledger-fixes-pending.json: 0 of 172 entries carry
# one. A pending entry is {id, addr, field, wrong, correct, evidence, ts} where `field` is PROSE
# ("src note (src/unknown/tu_004e2850.cpp:53)") and wrong/correct are SENTENCES -- there is NO SIZE IN
# THE FILE. So `cases` stayed empty, main() printed "nothing to check" and exited 3, forever, on a
# file the build-slot holder DRAINS (173 -> 172 the same day). A guard whose input set is always empty
# is indistinguishable from a guard that passed, which is the failure this file exists to stop.
# THE FIX TAKES THE SIZE FROM AN AUTHORITY THAT HAS ONE: the status.json row `pc_size`, read through
# the SAME load_spans() spans the overlap axis uses -- one parser, so the 910 bare row keys are
# normalised by parse_row_key() here exactly as they are in the overlap axis, and no second copy of
# the ledger can drift. RESOLVED means: parse_row_key(entry["addr"]) is a NON-ISLAND row START in
# status.json with exactly ONE distinct banked pc_size. Everything else is REFUSED AND NAMED: no
# default, no guess, no silence. An ISLAND pseudo-row never lends its length -- islands are bytes, not
# rows, and attesting a size from one would be guessing.
def ledger_row_sizes(path, spans, limit=None):
    """[(entry_id, field, addr, size, bare_key)] for every ledger entry whose addr has a banked
    pc_size, plus [((entry_id, addr_text), reason)] for every entry with NO size authority, plus the
    number of entries considered. `limit` truncates the entry list for the --selftest CONTROL arm, so
    that arm exercises the SAME resolver on the SAME real file instead of an invented fixture."""
    banked = {}
    for lo, hi, key, state, vendor, src in spans:
        if state == ISLAND_STATE or hi <= lo:
            continue
        banked.setdefault(lo, set()).add(hi - lo)
    with open(path, encoding="utf-8-sig") as f:
        data = json.load(f)
    entries = data.get("fixes", data) if isinstance(data, dict) else data
    if limit is not None:
        entries = entries[:limit]
    out, refused = [], []
    for e in entries:
        if not isinstance(e, dict):
            refused.append((("(entry)", "?"), "entry is not a JSON object"))
            continue
        eid, raw = e.get("id", "?"), e.get("addr")
        a, bare = parse_row_key(raw)
        if a is None:
            refused.append(((eid, str(raw)), "addr is unreadable"))
            continue
        sizes = banked.get(a)
        if not sizes:
            refused.append(((eid, "0x%08x" % a),
                           "no status.json row starts here, so NOTHING attests a size"))
            continue
        if len(sizes) > 1:
            refused.append(((eid, "0x%08x" % a),
                           "%d different banked pc_size values here (%s) -- ambiguous, refusing to "
                           "pick one" % (len(sizes), ",".join(sorted(hexs(s) for s in sizes)))))
            continue
        out.append((eid, "status:pc_size", a, sorted(sizes)[0], bare))
    return out, refused, len(entries)


# bulk_gate is the non-vacuity floor, split out of main() so --selftest can assert BOTH directions of
# it (a 1-entry population must be refused, the live one must not) without reaching sys.exit().
def bulk_gate(n):
    """(ok, why) for a bulk run that resolved `n` sizes."""
    if n >= MIN_BULK_ROWS:
        return True, "%d sizes resolved" % n
    return False, ("only %d size(s) resolved, below the MIN_BULK_ROWS=%d floor" % (n, MIN_BULK_ROWS))


def union(spans):
    """Containment-aware byte math: merge row spans before counting ANY bytes. Quoting a sum of
    pc_sizes instead double-counts nested rows -- the mistake that over-counted two censuses ~3x."""
    iv = [(lo, hi) for lo, hi, k, s, v, src in spans if hi > lo]
    iv.sort()
    m = []
    for lo, hi in iv:
        if m and lo <= m[-1][1]:
            m[-1][1] = max(m[-1][1], hi)
        else:
            m.append([lo, hi])
    return m


# ---------------------------------------------------------------- selftest / census / coverage
REQUIRED_PASS = [(0x0046EBC0, 0x45), (0x00491AB0, 0x1691), (0x0040A540, 0xB9), (0x004360D0, 0xA1D)]
REQUIRED_FAIL = [(0x004360D0, 0xA1C), (0x0046EBC0, 0x44), (0x004DD240, 0x21C)]


def selftest(oc, spans, dropped=None):
    """Reproduce the coordinator's split: 36 verified sizes PASS, the body_end-start
    variants and the two historical staged sizes FAIL. Returns (ok, lines)."""
    lines, ok = [], True
    fx = list(iter_rows(FIXTURE))
    rows31 = [(a, s) for g, a, s, r in fx if g == "toppers3_31_rows"]
    rows5 = [(a, s) for g, a, s, r in fx if g == "toppers3_5_rows"]
    for name, cases, want in (("31 coordinator-verified sizes", rows31, "PASS"),
                              ("5 census-topper sizes", rows5, "PASS"),
                              ("required ACCEPT cases", REQUIRED_PASS, "PASS"),
                              ("required REJECT cases", REQUIRED_FAIL, "FAIL"),
                              ("the 31 body_end-start variants (-1)",
                               [(a, s - 1) for a, s in rows31], "FAIL"),
                              ("the 5 body_end-start variants (-1)",
                               [(a, s - 1) for a, s in rows5], "FAIL")):
        npass = nfail = nuncl = 0
        for a, s in cases:
            v = check(oc, spans, a, s)["verdict"]
            npass += v == "PASS"
            nfail += v == "FAIL"
            nuncl += v == "UNCL"
        good = (want == "PASS" and nfail == 0 and nuncl == 0) or \
               (want == "FAIL" and npass == 0 and nuncl == 0 and nfail == len(cases))
        ok = ok and good
        lines.append("%-42s n=%-3d want=%-4s pass=%-3d fail=%-3d uncl=%-2d  %s"
                     % (name, len(cases), want, npass, nfail, nuncl, "OK" if good else "*** BROKEN ***"))
    # The FIRST-TERMINATOR axis. Gated on IMAGE facts only (class + distance), never on the
    # verdict -- 0x004ab450:0x957 is PASS or FAIL depending on whether the cRenderer ctor row
    # 0x004ab9e0 has been banked yet, and that is the overlap axis' business, not this one's.
    for addr, size, want_at, want_class in ((0x004AB450, 0x957, 0xA, "TAIL-JMP-THUNK"),
                                            (0x004F4A40, 0x88, 0x1F, "MULTI-RETURN")):
        r = check(oc, spans, addr, size)
        good = r["term_class"] == want_class and r["first_term_at"] == want_at
        ok = ok and good
        lines.append("%-42s first-term=%-6s class=%-14s verdict=%-4s %s"
                     % ("terminator axis 0x%08x:0x%x" % (addr, size), hexs(r["first_term_at"]),
                        r["term_class"], r["verdict"], "OK" if good else "*** BROKEN ***"))
    # ---- PAD-SEPARATED-JMP-INTO-OWN-BODY arm. BOTH DIRECTIONS are asserted and the CONTROLS are the
    # point: the same two starts cut at their TRUE extent (0xa and 0x5, where the lead jump lands
    # OUTSIDE the span) must still PASS with the arm active. A control that went REJECT would mean the
    # arm rejects the SHAPE rather than the SWALLOW, which is a broader predicate than this arm owns.
    # The asserted facts are IMAGE facts (target + pad length), not verdicts. 0x004ab450:0x957 is
    # checked for CLASS only: its verdict is the overlap axis business (row 0x004ab9e0 is banked, so
    # it FAILs for overlap and always did); what matters is that missing pad separation makes it
    # ADVISORY and not FATAL -- that is the arm NOT firing, asserted, not assumed.
    for addr, size, want_v, want_c, want_tgt, want_pad in (
            (0x0043EAA0, 0x1C, "FAIL", "FATAL", "0x0043eab0", 6),
            (0x004B1000, 0x15, "FAIL", "FATAL", "0x004b1010", 11),
            (0x0043EAA0, 0x0A, "PASS", "-", None, None),
            (0x004B1000, 0x05, "PASS", "-", None, None),
            (0x004AB450, 0x957, None, "ADVISORY", "0x004ab9e0", 0x586)):
        r = check(oc, spans, addr, size)
        good = ((want_v is None or r["verdict"] == want_v) and r["padjmp"] == want_c
                and (want_tgt is None or r["padjmp_target"] == want_tgt)
                and (want_pad is None or r["padjmp_pad"] == want_pad))
        ok = ok and good
        lines.append("%-42s padjmp=%-9s target=%-11s pad=%-5s verdict=%-4s %s"
                     % ("pad-jmp arm 0x%08x:0x%x" % (addr, size), r["padjmp"],
                        r["padjmp_target"] or "-",
                        "-" if r["padjmp_pad"] is None else r["padjmp_pad"],
                        r["verdict"], "OK" if good else "*** BROKEN ***"))
    # ---- ISLAND INVARIANT: the registry is EVIDENCE, never a gate, and that is a TEST not a
    # promise. Adding island spans must only ever make a proposal FAIL. Deterministic sample: every
    # 64th rowed span plus every row that owns an island (the owners are the rows most likely to be
    # affected, so they are all in). A single flip to PASS means the registry can launder a verdict.
    bare = [t for t in spans if t[3] != ISLAND_STATE]
    isl = [t for t in spans if t[3] == ISLAND_STATE]
    if isl:
        owners = set()
        for lo, hi, k, st, v, s in isl:
            m = re.search(r"owner (0x[0-9a-f]{8})", k)
            if m:
                owners.add(int(m.group(1), 16))
        sample = bare[::64] + [t for t in bare if t[0] in owners]
        flipped, tightened = [], 0
        for lo, hi, k, st, v, s in sample:
            vb = check(oc, bare, lo, hi - lo)["verdict"]
            vi = check(oc, spans, lo, hi - lo)["verdict"]
            if vb != "PASS" and vi == "PASS":
                flipped.append(k)
            if vb == "PASS" and vi != "PASS":
                tightened += 1
        ok = ok and not flipped
        lines.append("%-42s n=%-3d islands=%-4d PASS->reject=%-3d reject->PASS=%-3d  %s"
                     % ("ISLAND INVARIANT (evidence, not a gate)", len(sample), len(isl),
                        tightened, len(flipped), "OK" if not flipped else "*** BROKEN: "
                        + "; ".join(flipped[:4])))
    else:
        lines.append("%-42s no islands loaded -- the invariant was NOT exercised"
                     % "ISLAND INVARIANT (evidence, not a gate)")
    # ---- BARE-KEY PROMOTION (hk-fix-check-staged-sizes-bare-key-rows-skip-overlap, 2026-10-19).
    # 910 status.json keys are spelled without `0x`. load_spans() used to DROP them, so overlaps()
    # was blind over 14.5 % of the ledger and a proposal that SWALLOWED one of those thunks was
    # ACCEPTED. BOTH directions are asserted. FIRING: 0x00401060:0x15 ends on a real `jmp rel32` and
    # covers bare row 00401070 (00401070..00401075) -- it must FAIL and name that row. CONTROL: the
    # same start cut at its own banked extent (0x00401060 is banked at 0x10, ending exactly where
    # 00401070 starts) must still PASS -- a control that went REJECT would mean the fix rejects the
    # SHAPE instead of the SWALLOW. The parser arm pins HEX-NEVER-DECIMAL: 00401000 is 0x00401000,
    # while int("00401000") = 0x61e68 is a plausible WRONG address that must never be used.
    bad = [k for k, want in (("00401000", (0x00401000, True)), ("0x00401000", (0x00401000, False)),
                             ("0X00401000", (0x00401000, False)),
                             ("00401000#sFoo.cpp", (0x00401000, True)),
                             ("not-an-address", (None, False))) if parse_row_key(k) != want]
    ok = ok and not bad
    lines.append("%-42s n=5 decimal-trap=%-9s %s"
                 % ("row-key parser (HEX, never decimal)", hexs(int("00401000")),
                    "OK" if not bad else "*** BROKEN: " + ", ".join(bad)))
    n_bare = sum(1 for t in spans if str(t[2]).endswith(" [BARE-KEY]"))
    if n_bare:
        sw = check(oc, spans, 0x00401060, 0x15)
        ct = check(oc, spans, 0x00401060, 0x10)
        named = any("0x00401070" in h for h in sw["overlap"])
        good = sw["verdict"] == "FAIL" and named and ct["verdict"] == "PASS"
        ok = ok and good
        lines.append("%-42s rows=%-4d swallow :0x15=%-4s names 0x00401070=%-5s control :0x10=%-4s  %s"
                     % ("bare-key overlap axis (fires + control)", n_bare, sw["verdict"], named,
                        ct["verdict"], "OK" if good else "*** BROKEN ***"))
    else:
        lines.append("%-42s no bare keys in the ledger -- promotion was NOT exercised"
                     % "bare-key overlap axis (fires + control)")
    # The channel that made this a false PASS was not the parse, it was the IGNORED drop-list. main()
    # now refuses to run on a non-empty one, so the ledger must be fully readable to get a verdict.
    nd = 0 if dropped is None else len(dropped)
    ok = ok and nd == 0
    lines.append("%-42s unparsed ledger keys=%-3d (non-empty is FATAL in main())  %s"
                 % ("drop-list is never silent", nd, "OK" if nd == 0 else "*** BROKEN ***"))
    # ---- LEDGER SIZE AUTHORITY (hk-check-staged-sizes-guard-is-vacuous, 2026-10-19). --ledger used to
    # take its sizes ONLY from prose mining, which matched 0 of the live pending entries, so main()
    # printed "nothing to check" and exited 3 forever: assertions over an empty set. Sizes now come
    # from the status.json row pc_size. NO COUNT IS PINNED HERE -- the build-slot holder DRAINS
    # ledger-fixes-pending.json (173 -> 172 on 2026-10-19), so a pinned 162 would rot within hours and
    # invite exactly the re-baseline this project forbids. What IS asserted is the PREDICATE, in both
    # directions, plus one mutation per arm on a REAL pending-fix address (0x00470740):
    #   FIRE     -- the live ledger resolves >= MIN_BULK_ROWS sizes and every entry is accounted for
    #              exactly once (resolved + refused == entries, so nothing vanishes into a silent drop);
    #   CONTROL  -- the SAME resolver fed the FIRST ENTRY ONLY of the same real file is REFUSED by
    #              bulk_gate(). Without this arm the FIRE arm's "yes" is unfalsifiable;
    #   MUTATE   -- extend 0x00470740 to the end of the NEXT row (0x7f) so the span swallows row
    #              0x004707b0 while STILL ending on a real `ret`: only the OVERLAP arm may trip. Cut it
    #              one byte short (0x6e): only the TERMINATOR arm may trip. Base 0x6d must PASS.
    if spans:
        try:
            lrows, lref, lent = ledger_row_sizes(LEDGER, spans)
            acct = len(lrows) + len(lref) == lent
            fire = bulk_gate(len(lrows))[0]
            ctl = not bulk_gate(len(ledger_row_sizes(LEDGER, spans, limit=1)[0]))[0]
            good = acct and fire and ctl
            ok = ok and good
            lines.append("%-42s entries=%-4d resolved=%-4d refused=%-4d sum=%-5s fire=%-5s "
                         "1-entry-refused=%-5s  %s"
                         % ("ledger size authority (status.json)", lent, len(lrows), len(lref), acct,
                            fire, ctl, "OK" if good else "*** BROKEN ***"))
        except Exception as exc:
            ok = False
            lines.append("%-42s could not run: %s  *** BROKEN ***"
                         % ("ledger size authority (status.json)", exc))
        for addr, size, arm in ((0x00470740, 0x6D, "base"),
                                (0x00470740, 0x7F, "overlap"),
                                (0x00470740, 0x6E, "terminator")):
            r = check(oc, spans, addr, size)
            if arm == "overlap":
                good = (r["verdict"] == "FAIL" and r["overlap"] and r["term"] != "noterm"
                        and r["padjmp"] != "FATAL")
            elif arm == "terminator":
                good = (r["verdict"] == "FAIL" and not r["overlap"] and r["term"] == "noterm"
                        and r["padjmp"] != "FATAL")
            else:
                good = r["verdict"] == "PASS"
            ok = ok and good
            lines.append("%-42s 0x%08x:0x%-4x verdict=%-4s term=%-6s overlap=%-2d padjmp=%-8s %s"
                         % ("size arm: " + arm + " only", addr, size, r["verdict"], r["term"],
                            len(r["overlap"]), r["padjmp"], "OK" if good else "*** BROKEN ***"))
        # ---- RENDERED JUMP TARGET IS ABSOLUTE (hk-fix-check-staged-sizes-rel-target-render). b[] is
        # indexed by span OFFSET, so a tail jump used to print its own DISPLACEMENT where a VA belongs:
        # the 10-byte thunk at 0x004ab450 (b9 40 b1 58 00 | e9 86 05 00 00 | 90...) rendered
        # `jmp rel32 -> 0x00000590`, a nonsense address that would get quoted into a packet and
        # believed. The expected target is RECOMPUTED here from the image's own bytes rather than copied
        # from the tool, so a shared-arithmetic bug cannot make both sides agree.
        tcode, tdist, tdetail = first_terminator(oc, 0x004AB450, 0x957)
        jbytes = oc.read(0x004AB455, 5)
        want = 0x004AB45A + int.from_bytes(jbytes[1:5], "little", signed=True)
        disp_only = "0x00000590" in tdetail
        good = (tcode == "jmp32" and tdist == 0xA and want == 0x004AB9E0
                and ("0x%08x" % want) in tdetail and not disp_only)
        ok = ok and good
        lines.append("%-42s 0x004ab450 -> 0x%08x dist=0x%-3x displacement-leak=%-5s %s"
                     % ("rendered jmp target is absolute", want, tdist, disp_only,
                        "OK" if good else "*** BROKEN ***"))
    else:
        lines.append("%-42s no status.json spans loaded (--no-status) -- NOT exercised"
                     % "ledger size authority (status.json)")
    lines.append("selftest: %s" % ("ALL ASSERTIONS HOLD" if ok else "ASSERTIONS BROKEN"))
    return ok, lines


def census(oc, spans):
    """Classify every banked status.json row under the same rule (read-only, no gate).
    VENDORED blobs are reported separately: they are third-party data/code with no game-code
    terminator, so the rule is NOT APPLICABLE rather than FAILED."""
    from collections import Counter
    c, fails, vend = Counter(), [], Counter()
    tcls, tdef, tvend = Counter(), [], Counter()
    pcls, pdef, pvend = Counter(), [], Counter()      # the PAD-JMP arm, over the same rows
    for lo, hi, k, state, vendor, src in spans:
        if state == ISLAND_STATE:
            continue        # registry DATA ISLAND bytes are not rows; counted by coverage() only
        s = hi - lo
        if not oc.in_text(lo) or s <= 0 or hi > TEXT_END or s > MAX_SIZE:
            c["off-text/implausible"] += 1
            continue
        code, _, _ = oc.terminator(hi)
        # ADVISORY first-terminator axis, counted separately and never fed into `c`/`fails`
        ax = terminator_axis(oc, lo, s)
        if vendor:
            vend[code] += 1
            tvend[ax["term_class"]] += 1
            pvend[pad_separated_jump(oc, lo, s)["padjmp"]] += 1
            continue
        c[code] += 1
        if code == "noterm":
            fails.append((k, hexs(s), state, oc.tail(hi).hex(), oc.why_noterm(oc.tail(hi))))
        tcls[ax["term_class"]] += 1
        if ax["term_class"] in TERM_DEFECT:
            tdef.append((k, hexs(s), hexs(ax["first_term_at"]), state, ax["term_note"]))
        # The PAD-JMP arm applied to BANKED rows: this is where an ALREADY BANKED swallowed boundary
        # shows up, which is the strictness cost of the arm and must never be swept under a counter.
        pj = pad_separated_jump(oc, lo, s)
        pcls[pj["padjmp"]] += 1
        if pj["padjmp"] == "FATAL":
            pdef.append((k, hexs(s), state, pj["padjmp_jmp"], pj["padjmp_target"],
                         pj["padjmp_pad"], pj["padjmp_note"]))
    return c, fails, vend, tcls, tdef, tvend, pcls, pdef, pvend


def coverage(oc, spans):
    """Containment-aware byte census of .text -- spans subtracted BEFORE any count is quoted.

    DATA-ISLAND pseudo-rows are their OWN class here, never folded into `owned_union`: they are
    recorded evidence about bytes that NO row owns. So `unowned_bytes` drops them, and
    `unowned_bytes_including_islands` keeps the pre-registry figure quotable side by side -- the
    published number is never silently re-baselined, it is reported as a before/after PAIR.
    """
    rows = [t for t in spans if t[3] != ISLAND_STATE]
    isl = [t for t in spans if t[3] == ISLAND_STATE]
    text = TEXT_END - TEXT_START
    naive = sum(hi - lo for lo, hi, k, s, v, src in rows if hi > lo)
    m = union(rows)
    def clip(lo, hi):
        lo, hi = max(lo, TEXT_START), min(hi, TEXT_END)
        return (hi - lo) if hi > lo else 0
    owned = sum(clip(lo, hi) for lo, hi in m)
    gaps = []
    cur = TEXT_START
    for lo, hi in m:
        lo2, hi2 = max(lo, TEXT_START), min(hi, TEXT_END)
        if hi2 <= TEXT_START or lo2 >= TEXT_END:
            continue
        if lo2 > cur:
            gaps.append((cur, lo2))
        cur = max(cur, hi2)
    if cur < TEXT_END:
        gaps.append((cur, TEXT_END))
    gsum = sum(b - a for a, b in gaps)
    im = union(isl)
    in_gap = in_row = 0
    for a, b in im:
        for glo, ghi in gaps:
            in_gap += max(0, min(b, ghi) - max(a, glo))
        for rlo, rhi in m:
            in_row += max(0, min(b, rhi) - max(a, rlo))
    return {"text_bytes": text, "naive_sum_sizes": naive, "owned_union": owned,
            "unowned_bytes": gsum - in_gap,
            "unowned_bytes_including_islands": gsum,
            "island_bytes": in_gap, "island_runs": len(im),
            "island_bytes_overlapping_rows": in_row,
            "gap_runs": len(gaps),
            "largest_gaps": sorted(gaps, key=lambda g: g[1] - g[0], reverse=True)[:8]}


def parse_spec(s):
    for sep in (":", "=", ","):
        if sep in s:
            a, b = s.split(sep, 1)
            return parse_addr(a), parse_size(b)
    return None, None


def main():
    ap = argparse.ArgumentParser(description="prove a pc_size is a LENGTH, not a distance")
    ap.add_argument("specs", nargs="*", help="ADDR:SIZE pairs, e.g. 0x0046ebc0:0x45")
    ap.add_argument("--addr", help="single start address")
    ap.add_argument("--size", help="single proposed pc_size (LENGTH)")
    ap.add_argument("--fixture", help="JSON with rows {addr, pc_size} (the cycle-C fixture is the oracle)")
    ap.add_argument("--list-key", help="only this key of the fixture object")
    ap.add_argument("--ledger", nargs="?", const=LEDGER, help="bulk: addr/size pairs from a pending-fixes ledger")
    ap.add_argument("--field", default="correct", help="ledger field(s) to mine: correct,wrong")
    ap.add_argument("--status", default=STATUS, help="ledger whose SPANS are used for overlap")
    ap.add_argument("--no-status", action="store_true", help="skip the overlap axis")
    ap.add_argument("--allow-unparsed-keys", action="store_true",
                    help="proceed even though some ledger rows have no readable address/pc_size. "
                         "Without it that condition is FATAL: a row overlaps() cannot see is a "
                         "false PASS waiting to happen. (A bare key is PROMOTED, not dropped.)")
    ap.add_argument("--no-islands", action="store_true",
                    help="ignore docs/evidence/_audit/text_data_islands.json (bare ledger spans). "
                         "Debug/invariant use only -- the default DOES fold islands in, which is "
                         "the whole point: island bytes must not be stailable.")
    ap.add_argument("--strict-rule", action="store_true",
                    help="accept only the 5 terminators in the written rule (no ff /4)")
    ap.add_argument("--strict-pad", action="store_true", help="make PADNEXT=other/unaligned fatal")
    ap.add_argument("--selftest", action="store_true", help="re-assert the historical split")
    ap.add_argument("--census", action="store_true",
                    help="classify every banked row (read-only); adds the ADVISORY "
                         "first-terminator axis, which changes no verdict")
    ap.add_argument("--coverage", action="store_true", help="containment-aware .text byte census")
    ap.add_argument("--json", action="store_true", help="machine-readable output")
    ap.add_argument("--brief", action="store_true", help="counts + failures only")
    ap.add_argument("--window", type=int, default=0x18, help="nearest-good-size search window")
    a = ap.parse_args()

    try:
        oc = Oracle()
    except Exception as exc:
        sys.stderr.write("check_staged_sizes: cannot read the image: %s\n" % exc)
        return 3
    spans, dropped = [], []
    if not a.no_status:
        try:
            spans, dropped, promoted = load_spans(a.status, None if a.no_islands else AJT.ISLANDS)
        except Exception as exc:
            sys.stderr.write("check_staged_sizes: cannot read %s: %s\n" % (a.status, exc))
            return 3
        # stderr, not stdout: --json must stay a clean machine-readable payload.
        if promoted:
            sys.stderr.write("check_staged_sizes: promoted %d bare ledger key(s) to 0x%%08x hex -- "
                             "their spans now reach overlaps() (pre-fix they were dropped silently)\n"
                             % promoted)
        if dropped:
            sys.stderr.write("check_staged_sizes: %d ledger row(s) have NO readable address or "
                             "pc_size, so overlaps() CANNOT see them: %s\n"
                             % (len(dropped), ", ".join(str(k) for k in dropped[:5]) +
                                (" ..." if len(dropped) > 5 else "")))
            if not a.allow_unparsed_keys:
                sys.stderr.write("check_staged_sizes: FATAL -- a blind overlap axis is a false PASS. "
                                 "Fix the key/pc_size, or pass --allow-unparsed-keys to proceed.\n")
                return 3

    if a.selftest:
        ok, lines = selftest(oc, spans, dropped)
        print("\n".join(lines))
        return 0 if ok else 1
    if a.coverage:
        print(json.dumps(coverage(oc, spans), indent=1))
        return 0
    if a.census:
        c, fails, vend, tcls, tdef, tvend, pcls, pdef, pvend = census(oc, spans)
        n_isl = sum(1 for t in spans if t[3] == ISLAND_STATE)
        print("CENSUS over %d status.json rows (read-only; no gate, no writes)%s"
              % (len(spans) - n_isl,
                 "" if not n_isl else " -- %d ISLAND pseudo-rows excluded, they are NOT rows"
                 % n_isl))
        print("GAME rows (vendored blobs reported separately -- the rule is not applicable to them):")
        for k, v in sorted(c.items(), key=lambda x: -x[1]):
            print("  %-22s %d" % (k, v))
        print("VENDORED rows: " + ", ".join("%s=%d" % (k, v) for k, v in sorted(vend.items(), key=lambda x: -x[1])))
        print("\n%d game rows do NOT end on a terminator:" % len(fails))
        for k, s, st, tail, why in fails:
            print("  %-24s %-7s %-14s tail=%s  %s" % (k, s, st, tail, why))
        print("\nFIRST-TERMINATOR AXIS -- ADVISORY ONLY, it re-classified nothing above:")
        for k, v in sorted(tcls.items(), key=lambda x: -x[1]):
            print("  %-16s %d" % (k, v))
        if tvend:
            print("  (vendored rows, not applicable: " +
                  ", ".join("%s=%d" % (k, v) for k, v in sorted(tvend.items(), key=lambda x: -x[1])) + ")")
        print("  MULTI-RETURN/EARLY-* are EXPECTED and need no action; only TAIL-JMP-THUNK is a")
        print("  defect candidate, and even that is a FLAG: adjudicate it against the next row.")
        print("\n%d game row(s) whose FIRST accepted terminator is early on a thunk shape:" % len(tdef))
        for k, s, ft, st, why in tdef:
            print("  %-24s size=%-7s first terminator at %-6s %-14s %s" % (k, s, ft, st, why))
        print("\nPAD-SEPARATED-JMP-INTO-OWN-BODY ARM (FATAL for a proposal; banked rows re-checked):")
        for k, v in sorted(pcls.items(), key=lambda x: -x[1]):
            print("  %-16s %d" % (k, v))
        if pvend:
            print("  (vendored rows, not applicable: " +
                  ", ".join("%s=%d" % (k, v) for k, v in sorted(pvend.items(), key=lambda x: -x[1])) + ")")
        print("  The dash means NO OPINION: no lead jmp in the window, the prologue would not")
        print("  decode, or the code run ended first. The arm only ever ADDS a rejection.")
        print("  %d banked game row(s) REJECTED by the FATAL arm:" % len(pdef))
        for k, s, st, jv, tg, pl, why in pdef:
            print("  %-24s size=%-7s %-14s jmp=%s target=%s pad=%s" % (k, s, st, jv, tg, pl))
            print("      %s" % why)
        return 0

    cases = []
    for s in a.specs:
        ad, sz = parse_spec(s)
        if ad is None or sz is None:
            sys.stderr.write("check_staged_sizes: cannot parse spec %r (want ADDR:SIZE)\n" % s)
            return 3
        cases.append(("%s:%s" % (hexs(ad), hexs(sz)), ad, sz))
    if a.addr or a.size:
        ad, sz = parse_addr(a.addr), parse_size(a.size)
        if ad is None or sz is None:
            sys.stderr.write("check_staged_sizes: --addr and --size are both required\n")
            return 3
        cases.append(("%s:%s" % (hexs(ad), hexs(sz)), ad, sz))
    bulk = 0            # sizes that came from a BULK source, never from a spec typed on the command line
    if a.fixture:
        for g, ad, sz, _ in iter_rows(a.fixture, a.list_key):
            cases.append(("%s %s:%s" % (g, hexs(ad), hexs(sz)), ad, sz))
            bulk += 1
    if a.ledger:
        if a.no_status:
            sys.stderr.write(
                "check_staged_sizes: --ledger WITH --no-status has NO SIZE AUTHORITY. Without the "
                "ledger rows the only size source left is prose mining, which matches 0 of the live "
                "pending entries -- refusing rather than checking nothing: exit 3.\n")
            return 3
        fields = tuple(x.strip() for x in a.field.split(",") if x.strip())
        mined = 0
        for eid, fld, ad, sz in ledger_pairs(a.ledger, fields):
            cases.append(("%s[%s] %s:%s" % (eid, fld, hexs(ad), hexs(sz)), ad, sz))
            mined += 1
        try:
            rows, refused, nent = ledger_row_sizes(a.ledger, spans)
        except Exception as exc:
            sys.stderr.write("check_staged_sizes: cannot resolve sizes from %s: %s\n" % (a.ledger, exc))
            return 3
        seen = set()
        for eid, fld, ad, sz, bare in rows:
            if (ad, sz) in seen:
                continue          # one row named by two fixes is ONE size proposal, not two
            seen.add((ad, sz))
            cases.append(("%s[%s%s] %s:%s" % (eid, fld, "/bare" if bare else "", hexs(ad), hexs(sz)),
                          ad, sz))
            bulk += 1
        # stderr, never stdout: --json must stay a clean machine-readable payload.
        sys.stderr.write("check_staged_sizes: --ledger %s: %d entries; SIZE AUTHORITY = %s row "
                         "pc_size resolved %d entry/entries -> %d distinct size proposal(s); prose "
                         "miner (--field %s) found %d ADDR/SIZE pair(s)\n"
                         % (a.ledger, nent, a.status, len(rows), len(seen), ",".join(fields), mined))
        if refused:
            # An entry with no size authority is NOT a pass and not a drop: it is a named gap. It gets
            # no default size (that is the forbidden "softer input"), and it never changes a verdict --
            # the checked population is what the SUMMARY line reports, and it is a real count.
            sys.stderr.write("check_staged_sizes: %d of those %d entries have NO size authority and are "
                             "NOT checked -- no size is defaulted or invented for them: %s\n"
                             % (len(refused), nent, "; ".join(
                                 "%s@%s (%s)" % (i, ad, why) for (i, ad), why in refused[:6])
                                 + (" ..." if len(refused) > 6 else "")))
    if not cases:
        ap.print_usage(sys.stderr)
        sys.stderr.write("check_staged_sizes: nothing to check -- give ADDR:SIZE, --fixture, --ledger, "
                         "--selftest, --census or --coverage\n")
        return 3
    if bulk:
        okb, whyb = bulk_gate(bulk)
        if not okb:
            sys.stderr.write(
                "check_staged_sizes: REFUSING -- %s. A bulk run under the floor cannot tell a clean "
                "input from an unreadable one, and both would otherwise print a summary and exit 0. "
                "Pass explicit ADDR:SIZE specs for a small batch.\n"
                "  floor: MIN_BULK_ROWS=%d   evidence: docs/evidence/_audit/"
                "evidence-check-staged-sizes-vacuous-hk-fix-2026-10-19.md\n"
                % (whyb, MIN_BULK_ROWS))
            return 3

    res = [dict(check(oc, spans, ad, sz, a.strict_rule, a.strict_pad, a.window), label=lab)
           for lab, ad, sz in cases]
    n = {"PASS": 0, "FAIL": 0, "UNCL": 0}
    for r in res:
        n[r["verdict"]] = n.get(r["verdict"], 0) + 1

    if a.json:
        print(json.dumps({"summary": n, "checked": len(res),
                          "rule": sorted(TERM_OK.values()) + ([] if a.strict_rule else list(TERM_IND.values())),
                          "results": res}, indent=1))
    else:
        if not a.brief:
            print("%-58s %-8s %-9s %-6s %-14s %-8s %-15s %-9s %s" % (
                "CASE", "SIZE", "VERDICT", "TERM", "PADNEXT", "1STTERM", "TERM-CLASS",
                "PAD-JMP", "OVERLAP"))
            for r in res:
                print("%-58s %-8s %-9s %-6s %-14s %-8s %-15s %-9s %s" % (
                    r["label"][:58], r["size"], r["verdict"], r["term"], r["padnext"],
                    hexs(r["first_term_at"]), r["term_class"], r["padjmp"], len(r["overlap"])))
        print("\nSUMMARY: %d checked  PASS=%d FAIL=%d UNCL=%d  (rule: %s%s)"
              % (len(res), n["PASS"], n["FAIL"], n["UNCL"],
                 ", ".join(TERM_OK.values()) + ("" if a.strict_rule else " + ff /4"),
                 " + strict-pad" if a.strict_pad else ""))
        for r in res:
            if r["verdict"] == "PASS":
                continue
            print("\n%s  -> %s  [%s]" % (r["label"], r["verdict"], r["term"]))
            print("   WHY: %s" % r["note"])
            print("   PADNEXT %s at 0x%08x: %s" % (r["padnext"],
                  parse_addr(r["addr"]) + parse_size(r["size"]), r["boundary"]))
            if r["suggest"]:
                print("   NEAREST TERMINATOR-EXACT SIZES: " + "; ".join(
                    "%s (%+d, %s, padnext=%s)" % (d["size"], d["delta"], d["term"], d["padnext"])
                    for d in r["suggest"]))
    # ADVISORY block: human-readable output only. Under --json the same facts are already fields
    # on each result, and appending prose would corrupt the machine-readable payload.
    adv = [r for r in res if not a.json and r["term_class"] not in ("OK", "-")]
    if adv:
        print("\nTERMINATOR ADVISORIES (never a verdict, never an exit code):")
        for r in adv:
            print("  %-58s 1st terminator at %-6s of %-7s  %s" % (
                r["label"][:58], hexs(r["first_term_at"]), r["size"], r["term_class"]))
            print("      %s" % r["term_note"])
        npass = sum(1 for r in adv if r["verdict"] == "PASS")
        if npass:
            print("  %d of these still PASS the ENDS-ON rule: rule 1 cannot see an earlier "
                  "terminator.\n  MULTI-RETURN and EARLY-* are LEGIT and need no action; only "
                  "TAIL-JMP-THUNK is worth adjudicating." % npass)
    # TIER B pad-jmp advisories get their OWN block: they are not verdicts and must not be read as
    # part of the terminator axis above. FATAL rows already show in the FAIL detail (WHY line).
    padadv = [r for r in res if not a.json and r["padjmp"] == "ADVISORY"]
    if padadv:
        print("\nPAD-JMP ADVISORIES (TIER B -- never a verdict, never an exit code):")
        for r in padadv:
            print("  %-58s %s" % (r["label"][:58], r["padjmp_note"]))
    if n["FAIL"]:
        return 1
    return 2 if n["UNCL"] else 0


if __name__ == "__main__":
    sys.exit(main())
