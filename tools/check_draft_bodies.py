#!/usr/bin/env python3
"""check_draft_bodies.py -- close the hole check_dup_addr.py cannot see.

check_dup_addr answers "is one address DEFINED in two files?". It cannot answer the mirror question,
which is "this address is already written in src/, but its ledger row owns no file". A row in state
IDENTIFIED with no `src` field reads, to an agent, like nobody has touched that function. It is often
wrong: a draft body can already be sitting in src/ because a previous run wrote one and the row was
never advanced. That is exactly how a duplicate-TU incident starts -- check_dup_addr reports nothing,
because there is only one definition, so the agent creates the second one.

THE CANDIDATE SET IS IMPORTED, NOT REINVENTED
---------------------------------------------
Every candidate address comes from check_dup_addr.harvest_src(), and every marker this file looks at
is accepted by the SHARED predicates (D.DEF_MARKERS + D._is_definition_line) over the same file glob.
The run asserts that its own marker index lands on exactly harvest_src's address set and prints a
banner if it ever does not. check_dup_addr itself is NOT modified: its DUP / MISATTRIB verdicts still
see every address below as def-marked.

A MARKER IS NOT A BODY (added 2026-10-20, after a false-positive batch)
-----------------------------------------------------------------------
harvest_src answers one question per LINE: is this an address-first `// FUN_...` / `(OG 0x...` marker
that is not a trailing callee forward-decl? It cannot see the NEXT line, so it cannot know whether a
body follows. This tool used to read "harvested" as "has a body", and that is false: a banner comment
sitting above a `struct X { ... };` placeholder, an `extern`, or a `// TODO` line is def-marked and
has nothing to extend. Measured 2026-10-20, 3 addresses had a row that owns no file: only 2 of them
(0x0044b2f0, 0x004b3fd0) had code; 0x00477550 was a forward declaration and 0x004c1e10, 0x004e7b90,
0x004f6840 (the batch measured the same morning) were a forward decl, an extern and a TODO.

So every candidate gets a MARKER STRENGTH, decided from the code the marker actually sits above:
  DEFINITION                 POSITIVE proof of a body -- the marker's subject is a function/method
                             signature that opens `{`, or an initialized definition (`=` at top
                             level). A struct/class/union/enum definition is NOT a body at a
                             function address. ONLY this class is a draft body. A tag keyword
                             that is a RETURN TYPE is not a type declaration: `struct cModel *
                             cLegoUniqueBlocks::GetUniqueModel(int, int)` is a body (RETURN_TYPE_TAG).
  DECLARATION-OVER-COMMENT   the marker sits above a `;`-terminated declaration: prototype, member
                             declaration, `struct X { ... };`, typedef.
  EXTERN                     the marker sits above an `extern ...;` declaration.
  TODO                       the marker's own comment starts with TODO, or nothing here proves a
                             body. NOT the catch-all any more -- see the fifth class.
  SUBJECT NOT RESOLVED       no code line exists at or after the marker in this file, so the tool
                             cannot tell what the banner documents. This is the tool ADMITTING it is
                             unsure. It is never a strength, never a directive, and its --addr exit
                             code (2) is distinct from both EXTEND (1) and WRITE (0) precisely so a
                             caller cannot read uncertainty as "write a body". Added 2026-10-20 after
                             a bounded scan confidently ordered a duplicate body -- see Known limits.

The subject is bound BY NAME when the banner names one: the marker binds to the construct that
contains the banner's qualified name, and only falls back to the next code line when nothing in the
window carries it. Without that, src/builder/BuilderCommon.cpp:864 -- a banner for
cScrollingMenu::CalculateRotationQuat whose signature is 15 lines down, behind two `extern "C"
double sin(double);` lines -- reads as an extern and hides a real body.

Only DEFINITION may be labelled `DRAFT BODY, ROW OWNS NO FILE`. The other three are reported as
`BODY TO WRITE, ROW OWNS NO FILE`: a body must be WRITTEN there, which is different work from "a body
exists and needs matching", and an implementer sent to "EXTEND" those files finds nothing to extend.
That class never counts as a finding and never fails --strict -- an unwritten function is the normal
case, not a gate failure.

Known limits, stated rather than hidden:
  - The subject scan is NOT bounded by a line count, and that is the whole point. It used to be
    `CODE_WINDOW = 64`, justified by "banner comments in this repo run to ~40 lines (measured)". That
    measurement was stale: banners above real bodies measured 93 and 143 lines on 2026-10-20, so the
    window expired before the body, the scan returned the NEAREST declaration instead, and `--addr`
    confidently ordered a second body beside an existing one -- 0x0046ec10 reported
    `struct sFlareColourTable {` (src/sunshine/Sunshine.cpp:165) and 0x004270a0 reported
    `void *operator new(unsigned int n);` (src/secondaries/Secondaries.cpp:123), while the bodies sat
    at Sunshine.cpp:217 and Secondaries.cpp:234. AGENTS.md makes one-`.obj`-one-`src`-file a hard
    rule, so a false "a body must be WRITTEN here, do not treat this as EXTEND" is an instruction to
    violate it, and `match_function_2.py --bless` would then refuse the duplicate. The scan now
    follows STRUCTURE: bind by the banner's qualified name to the end of the file, else take the
    first code-bearing line to the end of the file, and never resolve a subject out of a comment.
  - A tag keyword (`struct|class|union|enum`) at the head of a line used to decide "type
    declaration" on its own, which misread a FUNCTION whose RETURN TYPE starts with a tag: the
    real body at src/uniqueblocks/UniqueModifier.cpp:353
    (`struct cModel *cLegoUniqueBlocks::GetUniqueModel(int, int)`, 0x00404fd0) classified as
    DECLARATION-OVER-COMMENT. That is the same mis-dispatch route as the CODE_WINDOW bug, by a
    different predicate: a row with an empty `src` would be told to WRITE a body it already has.
    A tag keyword is now a declaration ONLY when the signature does not continue past the tag
    name into a declarator with a name and a parameter list, so `struct X {` and `struct X;`
    stay declarations (a struct body is NOT a function body) while `struct X *cFoo::Bar(int)`
    is a function. Measured 2026-10-20: 1 address of 2464 moves (30 marker occurrences match
    STRUCT_DECL, 25 of them open a brace, 24 of those are genuine struct placeholders).
  - A banner whose named construct is absent from the file still binds by proximity, so a marker
    above a sibling declaration reads by that neighbour. The address stays def-marked for
    check_dup_addr and `--addr` prints the subject line, so a human always sees what was bound.
  - String literals are not masked, so a `//` inside a string literal truncates that line for the
    body scan. That can only weaken body proof, never invent one.

Every def marker is also split by where its ROW sits, because a checker that cries wolf gets ignored:
  DRAFT BODY, ROW OWNS NO FILE     the hazard this tool exists for. EXTEND, never duplicate.
  BODY TO WRITE, ROW OWNS NO FILE  def-marked, no body. Write it; there is nothing to extend.
  MARKED CODE, NO ROW COVERS IT    in .text, no row contains it: either a real function the ledger
                                   lost or a marker written at the wrong address. Needs a human call.
  MARKER INSIDE AN EXISTING ROW    a mid-function annotation (a case label, a handler). NOT a body.
  MARKER OUTSIDE .text             a vtable or global. A function row cannot own it, so never chase it.

ADVISORY by default (exit 0): a draft body is legitimate work-in-progress. What is NOT legitimate is a
brief claiming an address is untouched on the strength of an empty `src` field. Use --strict to make
findings fail, and --addr to ask about one function before writing anything. Exit codes count only
DRAFT BODY and UNROWED MARKED CODE; `--addr` exits 1 when a body or an owning row already exists
(EXTEND), 0 when the marker carries no body (WRITE it), and 2 when the subject could not be resolved
at all -- rc 2 is neither EXTEND nor WRITE, because a tool that is unsure must not issue an
instruction.

  python tools/check_draft_bodies.py
  python tools/check_draft_bodies.py --strict
  python tools/check_draft_bodies.py --addr 0x004b3fd0
  python tools/check_draft_bodies.py --selftest

Subject-scan regression, 2026-10-20 (see Known limits): --selftest drives a synthetic 101-line banner
above a real body through a file on disk and asserts DEFINITION + EXTEND + the right subject name, and
asserts that a banner with no code after it exits 2 rather than ordering work.
Return-type regression (same day): the same on-disk path asserts a function whose return type is
`struct X *` resolves DEFINITION + EXTEND naming the FUNCTION, and that a genuine bare
`struct X {` control STILL classifies as a declaration.
"""
from __future__ import annotations
import argparse, collections, contextlib, glob, io, json, os, re, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import check_dup_addr as D   # ONE definition of "def marker", shared with the duplicate gate

STATUS = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")
UNCREDITED = {"IDENTIFIED", "UNKNOWN", "DECOMPILED"}
TEXT_LO, TEXT_HI = 0x00401000, 0x00401000 + 0x12DA08   # pe_read.py --sections: .text vsize 0x12da08

# NO marker->subject line window. There used to be one (CODE_WINDOW = 64, comment: "Banner comments
# in this repo run to ~40 lines (measured)"), and that measurement was stale: banners above a real
# body were measured at 93 and 143 lines on 2026-10-20, so the window expired, the scan returned the
# NEAREST declaration instead of the body, and the tool ordered a SECOND body written next to an
# existing one (0x0046ec10, 0x004270a0). A banner is bounded by the construct it documents, not by a
# line count, so the scan is bounded by structure instead: see _subject().
BODY_WINDOW = 40    # subject -> its first '{' or ';'. A 13-store mem-initializer list needs ~20.

# SUBJECT NOT RESOLVED is the tool ADMITTING it cannot tell. It is deliberately NOT a strength: it
# must never be ranked, bucketed or printed as if it meant "no body" -- see answer()/UNRESOLVED.
DEFINITION, DECLARATION, EXTERN, TODO = ("DEFINITION", "DECLARATION-OVER-COMMENT", "EXTERN", "TODO")
UNRESOLVED = "SUBJECT NOT RESOLVED"
RANK = {UNRESOLVED: -1, TODO: 0, EXTERN: 1, DECLARATION: 2, DEFINITION: 3}
_TAG_HEAD = r'(?:extern\s+(?:"C"\s+")?)?(?:typedef\s+)?(?:struct|class|union|enum)\b'
STRUCT_DECL = re.compile(r'^' + _TAG_HEAD)
# A line that OPENS with a tag keyword is a type declaration ONLY when the tag IS the construct
# being described. It is a RETURN TYPE when the same signature continues past the tag name into a
# declarator: decorators (`*`, `&`, `const`), a possibly qualified NAME, and a parameter list.
# `struct cModel *cLegoUniqueBlocks::GetUniqueModel(int block, int rotation)`
# (src/uniqueblocks/UniqueModifier.cpp:353) is a function body whose return type is
# `struct cModel *`; STRUCT_DECL alone matched its leading keyword and the tool filed the real
# body as DECLARATION-OVER-COMMENT. Matched against the whitespace-flattened structural HEAD, not
# just the first line, so a signature whose declarator sits on the next physical line is caught
# too. The bare shapes stay declarations because nothing after the tag name spells `name(`:
# `struct sInitRaceManager;` (forward decl) and `struct cGeyserStorage { ... };` (type DEFINITION
# -- a struct body is still never a function body at a function address).
RETURN_TYPE_TAG = re.compile(
    _TAG_HEAD + r'\s+[A-Za-z_]\w*'                # the tag name itself
    r'(?:\s*(?:[*&]|const\b|volatile\b)\s*)*'    # return-type decorators
    r'(?:[A-Za-z_~]\w*\s*::\s*)*[A-Za-z_~]\w*'   # the declarator's name, qualified or not
    r'\s*\(')                                    # ... and its parameter list
TODO_MARK = re.compile(r'^\s*(?://|/\*)\s*TODO\b', re.I)
QUAL_NAME = re.compile(r'([A-Za-z_~]\w*(?:::[A-Za-z_~]\w*)+)')
# A bound name must match WHOLE, not as a prefix. A bare `want in line` let the banner for
# cLightning::Render() bind to `void cLightning::RenderDirectly(void *ctx)` two lines above the real
# body at Lightning.cpp:122, and let a banner that merely MENTIONS a callee (RenderObject.cpp:28,
# "called by cRenderObject::Render") bind to `void cRenderObject::RenderShadow()`. A trailing word
# character means "a longer, different name"; a leading `:` means "the tail of somebody else's
# qualified name". Both are refused.
NAME_TOKEN = {}

# Live attestations for --selftest: (expected strength, address, file, 1-based subject line, text
# that line must contain). Each file is re-read from disk by selftest() through a path the
# classifier does not use, so an edit that moves the line turns the control RED instead of leaving
# a green attestation that proves nothing.
ATTEST = (
    (DEFINITION, "0x004b3fd0", "src/overlay/Overlay.cpp", 736,
     "void cTextString::Render(cTextureBlends &blends)"),
    (DECLARATION, "0x00477550", "src/geyser/Geyser.cpp", 154,
     "struct cGeyserStorage { cGeyserObject *Construct(); };"),
    (EXTERN, "0x0051aca8", "src/memory/Memory.cpp", 17,
     "extern void crtFree(void *p);"),
    # The return-type misclassification, attested on the live tree: this is a REAL function body
    # (lines 353-356) that STRUCT_DECL used to file as DECLARATION-OVER-COMMENT because its
    # RETURN TYPE opens with `struct`. Its row credits the file, so the ledger verdict never
    # moved -- which is exactly why the STRENGTH has to be attested here rather than trusted.
    (DEFINITION, "0x00404fd0", "src/uniqueblocks/UniqueModifier.cpp", 353,
     "struct cModel *cLegoUniqueBlocks::GetUniqueModel(int block, int rotation)"),
)
# The two shapes that fooled this tool on 2026-10-20, kept as in-memory controls because neither
# survives in the tree: 0x004e7b90's `extern void *alignedMalloc(...);` is now an [declared-only]
# extern of GetSystemMemory at src/memory/Memory.cpp:36 whose address comment (`// 0x004e7b90`)
# matches no DEF_MARKER, and 0x004f6840's TODO banner at src/anim/AnimPlayer.cpp:11 now sits above
# a ctor that has since been written. (address, expected strength, lines, 1-based marker line)
SYNTH = (
    ("0x004e7b90", EXTERN,
     ["// aligned allocator for the engine heap (OG FUN_004e7b90, 0x1f bytes) -- defined in another TU",
      "extern void *alignedMalloc(unsigned size, unsigned align);"], 1),
    ("0x004f6840", TODO,
     ["// TODO cAnimPlayer::cAnimPlayer(int) (OG FUN_004f6840, 87B): the zeroed stack local is open",
      "struct cAnimMemSys { void *GetMemoryHigh(int n, const char *tag); };"], 1),
)
# The shape that broke dispatch on 2026-10-20: a banner LONGER than any line-count window this tool
# ever used (CODE_WINDOW was 64), sitting above a real body. selftest() writes this to a real file in
# the temp dir and reads it back, so the control exercises the on-disk path and not a string the
# classifier already saw. BANNER_FILLER must stay free of the subject name -- if a filler line ever
# carries it, the name-bound scan would bind to the filler and the control would prove nothing.
LONG_BANNER_ADDR = "0x00dead01"
LONG_BANNER_NAME = "cBannerStress::Render"
BANNER_FILLER = 101      # lines of banner between marker and body; the old window was 64
LONG_BANNER_BODY = ("void %s()" % LONG_BANNER_NAME, "{", "    g_used += 1;", "}")
# And the case that must stay UNSURE instead of ordering work: a banner with no code after it at all.
UNRESOLVED_ADDR = "0x00dead02"
# The THIRD mis-dispatch route, measured by galvani-ix on 2026-10-20: a FUNCTION whose RETURN
# TYPE starts with a tag keyword. The real body at src/uniqueblocks/UniqueModifier.cpp:353
# (`struct cModel *cLegoUniqueBlocks::GetUniqueModel(int, int)`, 0x00404fd0) classified as
# DECLARATION-OVER-COMMENT because STRUCT_DECL matched the leading keyword of the RETURN TYPE.
# These two shapes are the pair: STRUCT-RET must resolve DEFINITION + EXTEND naming the FUNCTION;
# STRUCT-DEF is the negative control proving a genuine bare `struct X {` STILL classifies as a
# declaration, because a struct body is not a function body at a function address. Measured
# against the banked pre-fix copy
# (docs/evidence/_audit/_tool-backups/check_draft_bodies.py.2026-10-20-pre-struct-return-fix):
# STRUCT-RET FAILS there (DECLARATION-OVER-COMMENT routed to rc 0 = a WRITE directive for a
# function that already has a body), STRUCT-DEF PASSES there -- it is by construction a shape the
# old code also got right, so it attests NON-regression rather than discrimination.
STRUCT_RET_ADDR = "0x00dead03"
STRUCT_RET_NAME = "cStructRetStress::GetModel"
STRUCT_DEF_ADDR = "0x00dead04"

def _long_banner_lines():
    head = ["// %s  (OG %s, 0x10 bytes) -- SYNTHETIC subject-scan control, do not put in src/"
            % (LONG_BANNER_NAME, LONG_BANNER_ADDR)]
    head += ["//   filler %03d: measured note about pool slots and frame layout." % i
             for i in range(BANNER_FILLER)]
    head += ["// ======================================================================================"]
    return head + list(LONG_BANNER_BODY)


def _unresolved_lines():
    return ["// mysteryFunction()  (OG %s, 0x20 bytes) -- SYNTHETIC: the body lives in another TU"
            % UNRESOLVED_ADDR,
            "//   Nothing below this banner. The tool must NOT conclude 'no body exists' from that."]


def _struct_ret_lines():
    """A real function body whose RETURN TYPE opens with `struct`, the shape this tool filed as a type
    declaration. The banner names the function, so the subject must bind to it by NAME."""
    return ["// cStructRetStress::GetModel(int slot)  (OG FUN_00dead03, 0x12 bytes) -- SYNTHETIC:",
            "//   a function whose return type starts with `struct`. NOT a type declaration.",
            "struct cStressModel *%s(int slot)" % STRUCT_RET_NAME,
            "{",
            "    return g_models[slot];",
            "}"]


def _struct_def_lines():
    """The negative control: a genuine bare struct DEFINITION. Must stay a declaration -- if the
    return-type rule ever lets a struct body read as a function body, this control goes RED."""
    return ["// sStructDefStress placeholder  (OG FUN_00dead04, 0x40 bytes) -- SYNTHETIC control:",
            "//   a bare struct definition; nothing after the tag name spells `name(`.",
            "struct sStructDefStress {",
            "    int a;",
            "    int b;",
            "};"]


NEGATIVE = "0x00deadbe"    # never written up: it must appear in no bucket at all


def _code_view(raw):
    """Per line, keep only real code: block comments blanked out (line and column count preserved),
    `//` tails cut. A line INSIDE a comment can then never be read as the code a marker sits above,
    and a `/*` that only appears inside a `//` tail cannot swallow the rest of the file -- a global
    find("/*") did exactly that and invented 19 false TODOs on 2026-10-20."""
    out, in_block = [], False
    for line in raw.splitlines():
        buf, i, n = [], 0, len(line)
        while i < n:
            if in_block:
                j = line.find("*/", i)
                if j < 0:
                    i = n
                else:
                    in_block, i = False, j + 2
                continue
            if line.startswith("//", i):
                break
            if line.startswith("/*", i):
                in_block, i = True, i + 2
                buf.append("  ")
                continue
            buf.append(line[i])
            i += 1
        out.append("".join(buf))
    return out


def _name_hit(line, want):
    """True when `line` spells `want` as a whole qualified name, not as the prefix of a longer one
    (`cLightning::Render` must NOT match `cLightning::RenderDirectly`) and not as the tail of a longer
    one (`cFoo::Bar` must NOT match `xY::cFoo::Bar`). Compiled once per name, then cached."""
    rx = NAME_TOKEN.get(want)
    if rx is None:
        rx = re.compile(r'(?<![\w:])' + re.escape(want) + r'(?![\w])')
        NAME_TOKEN[want] = rx
    return rx is not None and bool(rx.search(line))


def _is_top(view, j):
    """Column 0 of the CODE view. Indented code already lives inside some construct, so it cannot be
    the thing a file-scope banner is describing; the first column-0 line after a banner is the next
    top-level definition (or declaration)."""
    return view[j][:1] not in (" ", "\t")


def _subject(view, lineno, want):
    """The line the marker sits above, resolved by STRUCTURE and not by a line count.

    Phase A -- name-bound, to the end of the file. When the banner names a qualified construct, the
    subject is the top-level code line carrying that name AS A WHOLE TOKEN (see _name_hit), preferring
    one that opens a body. This is
    the case the old 64-line window lost: a 143-line banner hid the body entirely and the scan
    reported an unrelated struct 52 lines below the marker as if it were the subject.
    Phase B -- proximity, to the end of the file. A banner with no name to bind takes the first
    code-bearing line at or after it, exactly as before, only now unbounded.

    A line inside a comment can never be returned: `_code_view` blanks comment content first, so
    every blank/comment-only line is skipped by the `if not s` guard. `#`-lines are skipped too.

    Returns (None, None) ONLY when no code line exists at or after the marker. The caller must treat
    that as UNKNOWN, never as evidence that a body is absent."""
    if want:
        cand = [j for j in range(lineno, len(view)) if _name_hit(view[j], want) and _is_top(view, j)]
        if cand:
            opens = [j for j in cand if _structural(view, j)[0] == "{"]
            j = opens[0] if opens else cand[0]
            return j, view[j].strip()
    for j in range(lineno, len(view)):
        s = view[j].strip()
        if not s or s.startswith("#"):
            continue
        return j, s
    return None, None


def _structural(view, idx):
    """('{' , head) when the construct at view[idx] opens a body, (';', head) when it terminates a
    declaration, ('?', head) when neither shows inside BODY_WINDOW code lines."""
    txt, seen = view[idx], 0
    for j in range(idx, len(view)):
        s = view[j].strip()
        if not s or s.startswith("#"):
            continue
        if j != idx:
            txt += "\n" + s
            seen += 1
        body, semi, nl = txt.find("{"), txt.find(";"), txt.find("\n")
        if body >= 0 or semi >= 0:
            cut = min(x for x in (body, semi, nl) if x >= 0)
            return ("{" if (body >= 0 and (semi < 0 or body < semi)) else ";"), txt[:cut]
        if seen > BODY_WINDOW:
            break
    return "?", txt


def _has_initializer(head):
    """A top-level `=` -- not inside parentheses, so a default argument does not count -- means this
    is a definition with an initializer: `float g_pi = 0.0f;` is written code, `void f(int x = 3);`
    is not."""
    depth = 0
    for ch in head:
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth = max(0, depth - 1)
        elif ch == "=" and depth == 0:
            return True
    return False


def _is_return_type(head):
    """True when a line that opens with struct/class/union/enum is really a FUNCTION whose return
    type is that tag type -- `struct cModel *cLegoUniqueBlocks::GetUniqueModel(int, int)`. The
    signature is whitespace-flattened first, so a declarator on the next physical line counts and
    runs of spaces cannot make the pattern ambiguous."""
    return bool(RETURN_TYPE_TAG.match(" ".join(str(head).split())))


def _classify(view, lineno, marker):
    """(strength, subject_line_or_None, subject_text_or_reason). DEFINITION requires POSITIVE proof;
    every other class names the line that disproved it, so a downgrade is always checkable."""
    name = QUAL_NAME.search(marker.split("//", 1)[-1])
    want = name.group(1) if name else None
    own = view[lineno - 1].strip()
    idx, subj = (lineno - 1, own) if own else _subject(view, lineno, want)
    if subj is None:
        # LOUD, never confident: no code at all follows the marker in this file. That is the tool not
        # knowing, NOT proof that nothing was written -- the body may be in another TU entirely.
        return UNRESOLVED, None, ("no code line at or after this marker in this file: the subject is "
                                  "UNKNOWN here, which is not evidence that no body exists")
    kind, head = _structural(view, idx)
    # STRUCT_DECL says the line OPENS with a tag keyword; RETURN_TYPE_TAG says that keyword is the
    # return type of a function. Only the first WITHOUT the second is a type declaration.
    is_type_decl = bool(STRUCT_DECL.match(subj)) and not _is_return_type(head)
    if (kind == "{" and not is_type_decl) or (kind == ";" and _has_initializer(head)):
        return DEFINITION, idx + 1, subj
    if TODO_MARK.match(marker):
        return TODO, idx + 1, subj
    if is_type_decl:
        return DECLARATION, idx + 1, subj
    if subj.startswith("extern"):
        return EXTERN, idx + 1, subj
    if kind == ";":
        return DECLARATION, idx + 1, subj
    return TODO, idx + 1, subj


def scan_markers():
    """address -> [(relpath, marker_line, marker_text)] for every marker the SHARED predicates
    accept, plus one code view per file. Same glob and same predicates as harvest_src -- if that
    ever stops being true, analyse() prints the drift instead of quietly disagreeing with the gate."""
    views, marks = {}, {}
    for path in sorted(glob.glob(os.path.join(D.SRC, "**", "*.cpp"), recursive=True)):
        r = D.rel(path)
        raw = open(path, encoding="utf-8", errors="replace").read()
        views[r] = _code_view(raw)
        for i, line in enumerate(raw.splitlines()):
            if not D._is_definition_line(line):
                continue
            for rx in D.DEF_MARKERS:
                for m in rx.finditer(line):
                    marks.setdefault(D.norm_addr(m.group(1)), []).append((r, i + 1, line))
    return marks, views


def strength_index(marks, views):
    """address -> (strength, relpath, marker_line, subject_line, subject_text). When an address is
    marked more than once the STRONGEST marker wins -- a written body outranks a stray declaration."""
    best = {}
    for addr, occs in marks.items():
        for rel, lineno, marker in occs:
            s, sline, subj = _classify(views[rel], lineno, marker)
            if addr not in best or RANK[s] > RANK[best[addr][0]]:
                best[addr] = (s, rel, lineno, sline, subj)
    return best


def analyse():
    owners = D.harvest_src()                     # THE candidate set: the shared harvester's, unchanged
    marks, views = scan_markers()
    drift = sorted(set(owners) ^ set(marks))
    strength = strength_index(marks, views)
    rows = json.load(open(STATUS, encoding="utf-8"))["functions"]

    extents = []
    for k, r in rows.items():
        try:
            a = int(k, 0)
        except ValueError:
            continue
        try:
            n = int(r.get("pc_size"), 0)
        except (TypeError, ValueError):
            n = 0
        extents.append((a, a + n, k))
    extents.sort()

    def container(v):
        for a, b, k in extents:
            if a > v:
                return None
            if a <= v < b:
                return k
        return None

    buckets = {"draft": [], "write": [], "unresolved": [], "unrowed": [], "inside": [],
               "notcode": [], "credited": []}
    by_addr = {}
    for addr in sorted(strength):
        s, rel, mline, sline, subj = strength[addr]
        files = sorted(owners.get(addr, {rel}))
        where = "%s:%s" % (rel, sline if sline else mline)
        detail = "%s  %s" % (where, str(subj).replace("\n", " ")[:64])
        r = rows.get(addr)
        if r is not None:
            state = (r.get("state") or "").strip()
            src = (r.get("src") or "").strip()
            if not src and state in UNCREDITED:
                # A subject the tool could not resolve is NOT a "write a body" instruction. It gets
                # its own bucket so no caller can read uncertainty as a directive.
                key = ("draft" if s == DEFINITION else "unresolved" if s == UNRESOLVED else "write")
                buckets[key].append((addr, state, s, detail))
                by_addr[addr] = (key, state, s, detail, src)
            else:
                buckets["credited"].append((addr, state, s, detail))
                by_addr[addr] = ("credited", state, s, detail, src)
        elif not (TEXT_LO <= int(addr, 0) < TEXT_HI):
            buckets["notcode"].append((addr, s, ", ".join(files)))
            by_addr[addr] = ("notcode", "", s, detail, "")
        elif container(int(addr, 0)) is not None:
            host = container(int(addr, 0))
            buckets["inside"].append((addr, host, s, ", ".join(files)))
            by_addr[addr] = ("inside", host, s, detail, "")
        else:
            buckets["unrowed"].append((addr, s, ", ".join(files)))
            by_addr[addr] = ("unrowed", "", s, detail, "")
    tally = collections.Counter(s for s, *_ in strength.values())
    meta = {"harvested": len(owners), "rows": len(rows), "classified": len(strength),
            "harvester": "check_dup_addr.harvest_src", "text": "%#x..%#x" % (TEXT_LO, TEXT_HI),
            "drift": drift, "tally": tally}
    return meta, buckets, by_addr


def _banner(meta):
    """The divergence, out loud: what the imported harvester counts is NOT what has a body."""
    t, bodyless = meta["tally"], meta["classified"] - meta["tally"].get(DEFINITION, 0)
    if not bodyless:
        return
    print("")
    print("!! MARKER STRENGTH IS NOT THE HARVEST COUNT -- read this before dispatching anything !!")
    print("   %d of the %d def-marked addresses carry NO body: their marker sits above a declaration,"
          % (bodyless, meta["classified"]))
    print("   an extern, or a TODO. harvest_src (imported here, UNMODIFIED) still counts all %d as"
          % meta["classified"])
    print("   def-marked, so check_dup_addr's DUP/MISATTRIB view is unchanged -- those %d are a"
          % bodyless)
    print("   SECOND BODY away, not a body to extend. Only DEFINITION is dispatchable as EXTEND;")
    print("   %d resolve to NOTHING RESOLVABLE -- those are UNKNOWN, and NOT 'write a body':"
          % t.get(UNRESOLVED, 0))
    print("     DEFINITION %d  DECLARATION-OVER-COMMENT %d  EXTERN %d  TODO %d  %s %d"
          % (t.get(DEFINITION, 0), t.get(DECLARATION, 0), t.get(EXTERN, 0), t.get(TODO, 0),
             UNRESOLVED, t.get(UNRESOLVED, 0)))


def answer(one, meta, buckets, by_addr):
    rec = by_addr.get(one)
    if rec is None:
        print("%s: NO def-marker in src/. Nothing here says a body exists. Forward-decls of callees "
              "are excluded by the shared harvester, so grep before you write anyway." % one)
        return 0
    key, state, s, detail, src = rec
    if key == "draft":
        print("%s: DRAFT BODY PRESENT -- %s (row state %s, src empty). EXTEND that file; do not "
              "create a second one for this OG address." % (one, detail, state))
        return 1
    if key == "unresolved":
        print("%s: %s -- %s (row state %s, src empty). No code line exists at or after the marker, "
              "so this tool issues NO instruction. Grep the name and the OG address by hand before "
              "writing anything." % (one, UNRESOLVED, detail, state))
        print("    SUBJECT NOT RESOLVED -- do not infer that no body exists. (exit 2: neither an "
              "EXTEND nor a WRITE directive.)")
        return 2
    if key == "write":
        print("%s: MARKER ONLY, strength %s -- %s. Row state %s, src empty, and there is NO body: a "
              "body must be WRITTEN here. Do not treat this as EXTEND." % (one, s, detail, state))
        return 0
    if key == "credited":
        print("%s: row credits %s (state %s) and the marker there is %s -- %s. Not a hazard; do not "
              "open a second TU." % (one, src or "(no src!)", state, s, detail))
        return 1
    if key == "inside":
        print("%s: MARKER INSIDE ROW %s -- a mid-function annotation, not a body (%s). The owning row "
              "has a file; do not write a separate body." % (one, state, detail))
        return 1
    if key == "notcode":
        print("%s: MARKER OUTSIDE .text -- %s. A vtable/global: no function row can own it. If you "
              "are about to write a FUNCTION here, stop and re-check the address." % (one, detail))
        return 1
    print("%s: MARKED CODE, NO ROW COVERS IT -- %s. Needs a human call (a real function the ledger "
          "lost, or a marker at the wrong address)." % (one, detail))
    return 1


def report(meta, buckets, by_addr, one=None):
    if one:
        return answer(one, meta, buckets, by_addr)
    t = meta["tally"]
    print("harvested %d def-marked addresses via %s against %d ledger rows; .text %s"
          % (meta["harvested"], meta["harvester"], meta["rows"], meta["text"]))
    print("classified %d of them by marker strength (strongest marker per address)" % meta["classified"])
    if meta["drift"]:
        print("!! MARKER-SET DRIFT vs %s: %s -- the shared harvester and this file no longer agree on "
              "what a marker is. Fix the import, do not trust either output."
              % (meta["harvester"], ", ".join(meta["drift"][:8])))
    _banner(meta)
    print("  DRAFT BODY, ROW OWNS NO FILE   : %d  (DEFINITION only -- EXTEND, never duplicate)"
          % len(buckets["draft"]))
    print("  BODY TO WRITE, ROW OWNS NO FILE: %d  (marker WITHOUT a body -- WRITE it, nothing to "
          "extend)" % len(buckets["write"]))
    print("  %-32s: %d  (the tool is UNSURE -- not a directive, never read this as WRITE)"
          % (UNRESOLVED, len(buckets["unresolved"])))
    print("  MARKED CODE, NO ROW COVERS IT  : %d" % len(buckets["unrowed"]))
    print("  MARKER INSIDE AN EXISTING ROW  : %d  (mid-function annotation, NOT a body)"
          % len(buckets["inside"]))
    print("  MARKER OUTSIDE .text           : %d  (vtable/globals, no function row can own it)"
          % len(buckets["notcode"]))
    for addr, state, s, detail in buckets["draft"]:
        print("    %s  %-11s %-13s %s" % (addr, state, s, detail))
    for addr, state, s, detail in buckets["write"]:
        print("    %s  %-11s %-24s %s" % (addr, state, s, detail))
    for addr, state, s, detail in buckets["unresolved"]:
        print("    %s  %-11s %-24s %s  <-- UNKNOWN, not a directive" % (addr, state, s, detail))
    for addr, s, files in buckets["unrowed"]:
        print("    %s  NO-ROW      %-24s %s" % (addr, s, files))
    for addr, host, s, files in buckets["inside"]:
        print("    %s  inside %s  %-13s %s" % (addr, host, s, files))
    for addr, s, files in buckets["notcode"]:
        print("    %s  not-code    %-24s %s" % (addr, s, files))
    if buckets["draft"] or buckets["unrowed"]:
        print("ADVISORY: a draft body is legitimate work-in-progress. What is NOT legitimate is "
              "treating an empty `src` field as proof an address is untouched -- grep, then EXTEND.")
        print("NOTE: `BODY TO WRITE` above is NOT counted as a finding and never fails --strict: it "
              "asks for a body to be written, which is the normal state of an unwritten function.")
    elif buckets["write"]:
        print("NO DRAFT BODIES. %d address(es) are def-marked with no body and no owning file -- "
              "write, do not extend." % len(buckets["write"]))
    else:
        print("CLEAN: every def-marked address is credited to a file on its ledger row.")
    return 1 if (buckets["draft"] or buckets["unrowed"]) else 0


def _read_line(rel, lineno):
    """Independent re-read of one source line for the attestations -- deliberately not the code view
    the classifier uses, so the control checks the file and not the classifier's own reading of it."""
    path = os.path.join(ROOT, *rel.split("/"))
    if not os.path.exists(path):
        return None
    lines = open(path, encoding="utf-8", errors="replace").read().splitlines()
    return lines[lineno - 1] if 0 < lineno <= len(lines) else None


def selftest():
    meta, buckets, by_addr = analyse()
    marks, views = scan_markers()
    strength = strength_index(marks, views)
    fails = []

    for want_s, addr, rel, lineno, text in ATTEST:
        got = strength.get(addr)
        cls_ok = got is not None and got[0] == want_s
        line = _read_line(rel, lineno)
        line_ok = line is not None and text in line
        subj_ok = got is not None and got[1] == rel and got[3] == lineno
        ok = cls_ok and line_ok and subj_ok
        if not ok:
            fails.append("%s=%s" % (addr, want_s))
        print("  attest %-24s %s  %s:%s  %s" % (want_s, addr, rel, lineno, "OK" if ok else "FAIL"))
        print("         classifier=%s  subject-bound=%s  line-on-disk=%s"
              % (got[0] if got else "absent", "OK" if subj_ok else "FAIL",
                 (line.strip()[:78] if line_ok else "MISSING/CHANGED")))

    for addr, want_s, lines, mline in SYNTH:
        got, _, _ = _classify(_code_view("\n".join(lines)), mline, lines[mline - 1])
        ok = got == want_s
        if not ok:
            fails.append("%s(synth)=%s" % (addr, want_s))
        print("  attest %-24s %s  SYNTHETIC historical shape  %s"
              % (want_s, addr, "OK" if ok else "FAIL (got %s)" % got))
        print("         marker=%s" % lines[mline - 1].strip()[:78])

    # ---- synthetic controls driven through a REAL file on disk and the REAL answer() routing ----
    # (case, file name, address, lines, want strength, want rc, string the verdict must contain,
    #  string the subject must contain, min marker->subject distance the SHAPE must exceed)
    for case, fname, addr, lines, want_s, want_rc, want_txt, want_subj, min_dist in (
            ("LONG-BANNER(>%d lines)" % BANNER_FILLER, "LongBanner.cpp", LONG_BANNER_ADDR,
             _long_banner_lines(), DEFINITION, 1, "EXTEND", LONG_BANNER_NAME, 64),
            ("BANNER-WITH-NO-CODE", "NoCode.cpp", UNRESOLVED_ADDR, _unresolved_lines(),
             UNRESOLVED, 2, "SUBJECT NOT RESOLVED", None, 0),
            ("STRUCT-RETURN-TYPE", "StructRet.cpp", STRUCT_RET_ADDR, _struct_ret_lines(),
             DEFINITION, 1, "EXTEND", STRUCT_RET_NAME, 0),
            ("BARE-STRUCT-DEF(NEG)", "StructDef.cpp", STRUCT_DEF_ADDR, _struct_def_lines(),
             DECLARATION, 0, "must be WRITTEN", "struct sStructDefStress {", 0)):
        tmp = tempfile.mkdtemp(prefix="cdb_selftest_")
        path = os.path.join(tmp, fname)
        try:
            with open(path, "wb") as fh:
                fh.write("\n".join(lines).encode("utf-8"))
            raw = open(path, encoding="utf-8", errors="replace").read()      # independent re-read
            view = _code_view(raw)
            got_s, sline, subj = _classify(view, 1, raw.splitlines()[0])
            cls_ok = got_s == want_s
            dist = (sline - 1) if sline else -1
            # A shape control only means something if it EXCEEDS the bound the broken code used --
            # otherwise it silently tests the old path. min_dist 0 = no distance bound for this shape.
            shape_ok = (min_dist <= 0) or dist > min_dist
            subj_ok = (want_subj is None) or (want_subj in str(subj))
            key = ("draft" if want_s == DEFINITION
                   else "unresolved" if want_s == UNRESOLVED else "write")
            # mirror analyse()'s own `where` rendering exactly, incl. the marker-line fallback
            detail = "%s:%s  %s" % (fname, sline if sline else 1,
                                    str(subj).replace(chr(10), " ")[:64])
            bk = dict((k, []) for k in ("draft", "write", "unresolved", "unrowed", "inside",
                                        "notcode", "credited"))
            rec = (key, "IDENTIFIED", got_s, detail, "")
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf):
                got_rc = answer(addr, {}, bk, {addr: rec})
            out = buf.getvalue()
            routing_ok = got_rc == want_rc and want_txt in out
            ok = cls_ok and shape_ok and subj_ok and routing_ok
            if not ok:
                fails.append("%s=%s" % (case, want_s))
            print("  attest %-24s %s  marker->subject %s lines apart  %s"
                  % (case, addr, dist, "OK" if ok else "FAIL"))
            print("         classifier=%s  routing rc=%s (want %s)  verdict=%s"
                  % (got_s, got_rc, want_rc, out.strip().splitlines()[0][:70]))
            if not shape_ok:
                fails.append("%s(shape-not-discriminating)" % case)
                print("         !! subject is %d lines from the marker, within the required >%d -- "
                      "the control would pass on the broken code" % (dist, min_dist))
            if want_subj is not None and not subj_ok:
                print("         !! subject must name %s, got %r" % (want_subj, str(subj)[:60]))
        finally:
            if os.path.exists(path):
                os.remove(path)          # never Remove-Item: the tool cleans up after itself
            os.rmdir(tmp)

    if NEGATIVE in strength or NEGATIVE in by_addr:
        fails.append("negative=%s" % NEGATIVE)
        print("  attest %-24s %s  FAIL (it was classified)" % ("NEGATIVE", NEGATIVE))
    else:
        print("  attest %-24s %s  OK (classified nowhere, as it must be)" % ("NEGATIVE", NEGATIVE))

    cov = meta["classified"] == meta["harvested"] == len(strength) and not meta["drift"]
    if not cov:
        fails.append("coverage")
    print("  attest %-24s opened %d == harvested %d == classified %d, marker-set drift %d  %s"
          % ("COVERAGE", len(strength), meta["harvested"], meta["classified"],
             len(meta["drift"]), "OK" if cov else "FAIL"))

    print("SELFTEST: " + ("PASS" if not fails else "FAIL " + ", ".join(fails)))
    return 0 if not fails else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--strict", action="store_true", help="exit 1 when any finding exists")
    ap.add_argument("--addr", help="ask about one address before writing anything")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    meta, buckets, by_addr = analyse()
    code = report(meta, buckets, by_addr, one=a.addr)
    return code if (a.addr or a.strict) else 0


if __name__ == "__main__":
    sys.exit(main())