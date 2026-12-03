#!/usr/bin/env python3
"""Mass-weighted coverage dashboard for the LR2 decomp -- floor-class & backend aware.

Joins docs/evidence/_audit/status.json (the LIVE ledger: every rowed function with state/owner/backend)
against docs/evidence/_audit/function_census.json, which since 2026-10-18 is DEMOTED to a size
enumeration of the game-code region (3,487 non-thunk entry-deltas) and NOT a universe. Renders a single
self-contained coverage.html + coverage.json.

WHAT MAKES A NUMBER ACTIONABLE (2026-07-11 upgrade):
  * BYTE-match (DONE) is the true win. REIMPLEMENTED is a FLOOR -- behaviorally exact but not
    byte-identical -- and does NOT count toward byte coverage. The headline reports both separately,
    so "matchable remaining" (the real frontier) excludes floor mass that is already as-good-as-it-gets.
  * Every floor is tagged with a FLOOR CLASS (reg-alloc / loop-rotation / x87-fp / tail-merge / movsx /
    switch-table / copy-idiom / dce / platform / scheduling / unclassified). The per-class mass table
    tells you which floor type holds the most stuck bytes -- i.e. where a toolchain/source-shape
    investment would pay off. Class is read ONLY from the structured `floor_class` field the ledger
    owner wrote: the keyword pass over `match`/`notes` prose no longer produces a class (2026-10-18,
    hk-stop-floor-class-invention-move-keyword-pass-to-hint). It survives as floor_class_hint(), a
    labelled HINT carrying the matched keyword and its verbatim line -- never aggregated, never a bucket.
  * Each TU carries its pinned BACKEND (consensus of its matched fns). A TU whose matched fns disagree
    on backend is a DATA SMELL (usually a wrong-backend bless, like the Story Control.cpp sp5-vs-pack
    confusion) and is flagged. Pin the backend before mining a TU: tools/pin_backend.py.

DENOMINATOR POLICY (2026-10-18, hk-coverage-denominator-ledger-nonvendor; evidence
docs/evidence/coverage/evidence-census-denominator-2026-10-18.md): coverage is quoted against the LEDGER
NON-VENDOR universe -- every status.json row that is not VENDORED, massed at its measured pc_size
(6,259 rows / 979,240 B; .text = 1,235,464 B when the claim is about binary mass). The census figures
(51.48% count / 15.04% mass) are NOT defensible and are not printed: census `size` is an ENTRY DELTA
(its own note: 207,120 delta vs 131,379 true, ~1.58x) AND its universe is 2,772 rows smaller than the
ledger, so it is inflated per-function while simultaneously missing rows -- a bound that is both inflated
and short bounds nothing. The steering universe this tool walks is census(non-thunk) UNION ledger
row-starts with pc_size preferred for ANY rowed function (the union shape tools/worklist_mass.py
already used). EVERY printed figure names the universe it used, so a census denominator can never again
be mistaken for the ledger one.

Spec: docs/ai/reccmp-dashboard-spec.md. Steering tool only -- NOT an accuracy grader
(match_function_2.py remains the per-function truth). Regenerate after status.json changes:
    python tools/coverage_dashboard.py
Outputs land next to the audit JSONs (docs/evidence/_audit/coverage.{json,html}).
"""
import re, json
import os
from collections import Counter

import ledger_vendor as LV        # VENDORED-row predicate + the .text census (stdlib-only)
import audit_jump_tables as AJT     # in-.text DATA ISLAND registry (evidence, never a gate)

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
AUDIT = os.path.join(REPO, "docs", "evidence", "_audit")
CENSUS = os.path.join(AUDIT, "function_census.json")
STATUS = os.path.join(AUDIT, "status.json")
OUT_DIR = AUDIT

BYTE_STATE = "DONE"                       # true byte-identical
FLOOR_STATE = "REIMPLEMENTED"             # behaviorally exact, not byte-identical
COVERED_STATES = LV.COVERED_STATES   # owned (not the frontier) -- defined once in ledger_vendor.py
VENDOR_STATE = LV.VENDORED           # rowed third-party code: neither frontier nor floor

# --- 2026-10-18 (hk-coverage-denominator-ledger-nonvendor): TWO DENOMINATORS, ONE LABEL EACH.
# Every coverage figure this tool prints carries one of these names on the report face. The census was
# never a universe: its 3,487 non-thunk entries are 2,772 rows fewer than the ledger (6,281 rows) and an
# entry's `size` is an entry-delta UPPER BOUND, not a body length. Census = size enumeration only.
UNIVERSE_LEDGER = "LEDGER NON-VENDOR (status.json rows, state != VENDORED, mass = measured pc_size)"
UNIVERSE_UNION = ("UNION/steering (census non-thunk entries UNION every ledger row start; mass = pc_size "
                  "where a row exists, else the census entry-delta)")
FRONTIER_STATES = ("IDENTIFIED", "UNKNOWN")   # rowed and named, NOT yet built -- the real frontier


def _pc_size(row):
    '''Measured ledger extent as an int, or None if the row has no parseable pc_size (a hex STRING).'''
    try:
        return int(str(row.get("pc_size") or "").strip(), 16)
    except (ValueError, AttributeError):
        return None


def ledger_denominator(status_rows):
    '''Coverage against the LEDGER NON-VENDOR universe -- THE headline denominator.

    Predicate: population = every st["functions"] dict; VENDORED rows (LV.is_vendor: statically-linked
    third-party bytes) leave BOTH numerator and denominator. Mass = int(pc_size, 16) summed AT ROW
    STARTS -- deliberately NOT LV.text_census merged/clipped .text extent census, which answers the
    different question "how much of .text is owned" and would silently absorb overlapping rows. Nothing
    is invented: a row whose pc_size will not parse is counted in rows_blocked_no_size and contributes
    0 B, so a short byte total is visible rather than silent.
    '''
    pairs = [(r, _pc_size(r)) for r in status_rows if isinstance(r, dict)]
    blocked = sum(1 for _r, m in pairs if m is None)
    vend = [m for r, m in pairs if LV.is_vendor(r)]
    nv = [(r, m) for r, m in pairs if not LV.is_vendor(r)]
    den_f, den_m = len(nv), sum(m or 0 for _r, m in nv)
    text_bytes = LV.TEXT_HI - LV.TEXT_VA

    def bucket(keep):
        sel = [m for r, m in nv if keep(r)]
        f, bs = len(sel), sum(m or 0 for m in sel)
        return {"fns": f, "mass": bs,
                "pct_rows": 100.0 * f / den_f if den_f else 0.0,
                "pct_mass": 100.0 * bs / den_m if den_m else 0.0,
                "pct_text": 100.0 * bs / text_bytes if text_bytes else 0.0}

    def state(*names):
        return bucket(lambda r: str(r.get("state") or "").strip() in names)

    return {"universe": UNIVERSE_LEDGER, "text_bytes": text_bytes,
            "rows": den_f, "mass": den_m, "rows_blocked_no_size": blocked,
            "ledger_rows_all": len(pairs), "ledger_mass_all": sum(m or 0 for _r, m in pairs),
            "vendored_rows": len(vend), "vendored_mass": sum(v or 0 for v in vend),
            "buckets": {"DONE": state(BYTE_STATE), "REIMPLEMENTED": state(FLOOR_STATE),
                        "DECOMPILED": state("DECOMPILED"),
                        "COVERED": state(*sorted(COVERED_STATES)),
                        "FRONTIER": state(*FRONTIER_STATES)},
            "predicate": ("rows=st[functions]; denominator excludes LV.is_vendor; numerator=row state; "
                          "mass=sum(int(pc_size,16)) at row start; .text=%d B" % text_bytes)}


# Floor-class taxonomy. Order matters WITHIN the keyword-HINT pass: first keyword hit wins. Keep in
# sync with docs/ai/workflow.md. Since 2026-10-18 (hk-stop-floor-class-invention-move-keyword-pass-to-hint)
# these keywords feed ONLY floor_class_hint() -- a labelled lead a human must verify. The published
# class comes ONLY from the structured "floor_class" field: floor_class() never invents one.
FLOOR_CLASSES = [
    ("reg-alloc",     ["reg-alloc", "register-alloc", "register alloc", "coloring",
                       "reg-role", "reg-scheduling", "spill-slot", "spill slot",
                       "reg swap", "reg-swap", "esi<->edi", "esi/edi",
                       # added 2026-10-17 (canonicalisation pass): the ledger stores the CLASS NAME
                       # itself in floor_class, and these spellings of reg-alloc were NOT keywords, so
                       # 9 banked rows (incl. all 'REGALLOC' and all 'register-role'/'register coloring'
                       # prose) fell through to unclassified. Additive only -- reg-alloc stays FIRST.
                       "regalloc", "register-role", "register role", "register coloring",
                       "spill placement", "spill schedule", "callee-saved", "register assignment",
                       "scratch register", "scratch-register"]),
    ("loop-rotation", ["loop-rotation", "loop rotation", "rotated", "rotation floor",
                       "lea-induction", "lea induction", "loop-induction", "un-rotated"]),
    ("x87-fp",        ["x87", "fcom", "fp floor", "float floor", "clamp", "fistp",
                       "round-slot", "commutative-fp", "fp operand", "x87-clamp"]),
    ("tail-merge",    ["tail-merge", "tail merge", "unmerged", "un-merged", "tail-dup"]),
    ("movsx",         ["movsx"]),
    ("switch-table",  ["switch-table", "switch table", "jump-table", "jump table",
                       "switch-table-form", "two-level"]),
    ("copy-idiom",    ["copy-idiom", "copy idiom", "copy threshold", "copy-threshold",
                       "unrolls", "unroll floor", "lea-rebase"]),
    ("dce",           ["dce", "dead loop", "dead-code", "dead code", "dead store"]),
    ("platform",      ["platform-divergent", "dx8", "pc-only", "pc only", "no ps2 twin",
                       "name-only", "name only", "inferred-behavioral", "platform stub"]),
    ("scheduling",    ["scheduling floor", "scheduling transposition", "prologue-scheduling",
                       "transposition", "hoist", "interleav",
                       # added 2026-10-17: the bare class name was not a keyword, so 17 rows labelled
                       # exactly 'scheduling' were UNCLASSIFIED -- the single biggest classification hole
                       # in the ledger (2,613 B). NOT added: "branch-arm order", which one banked row
                       # (0x0047b8f0) explicitly records as NOT scheduling. KNOWN CAVEAT introduced here:
                       # the keyword pass has no negation handling, so prose saying "not scheduling" now
                       # matches. Accepted deliberately (recognising the class name is worth far more than
                       # the rare negation), but the structured floor_class field always wins over this
                       # pass, so any row whose real class is something else must SET the field.
                       "scheduling", "arg-push"]),
    # --- added 2026-07-28 (hygiene pass). Deliberately LAST: first-hit-wins means these can only
    # drain "unclassified", never reclassify a floor an older class already owns. Each is backed by
    # >=2 real banked floors whose prose already names the mechanism.
    # These are ordered MOST-SPECIFIC FIRST among themselves: the generic mechanisms
    # (const-materialization, inline-budget) also appear in the prose of the specific ones.
    ("eobjtype-byval",
                      ["eobjtype-byval", "eobjtype by-value", "by-value arg", "byval ctor",
                       "eobjtype(9)", "by-value class arg", "constructed in place",
                       # 2026-10-17: the generalised form banked on 0x004cd3c0-style rows
                       "type-tag temp"]),
    ("arg-eval-order",
                      ["arg-eval-order", "arg eval", "evaluation order", "arg-evaluation"]),
    ("block-placement",
                      ["block-placement", "block placement", "shrink-wrap", "shrink wrap",
                       "early-out block"]),
    ("strength-reduction",
                      ["strength-reduction", "strength reduction", "induction-var",
                       "induction var"]),
    ("stack-temp",    ["stack temp", "stack-temp"]),
    ("inline-budget", ["inline-budget", "inline budget", "og inlines", "inlines the general",
                       "folds the"]),
    ("const-materialization",
                      ["materialis", "materializ", "imm-vs-reg", "immediate store",
                       "constant-in-register", "mixed-constant"]),
    # --- added 2026-10-17. Deliberately LAST for the same reason as the 2026-07-28 block:
    # first-hit-wins means this can only drain "unclassified", never resteal a class.
    # Backed by til2's banked corpus (item workflow-floor-taxonomy-keyword-local-slot-tiling):
    # the OG reuses ONE stack slot for values of several different types in a way C cannot
    # express -- including a byte store into a dead float-parameter slot ([ebp+8]).
    # 0x00412770 (1,320 B) is the anchor floor: D9 5D F4 / C7 45 F4 06 / 88 5D F4 share
    # [ebp-0xc], then 88 5D 08 stores a byte into the float-param slot.
    ("local-slot-tiling",
                      ["local-slot-tiling", "local slot tiling", "slot tiling",
                       "slot-tiling", "stack-slot-coloring", "stack slot coloring"]),
]

CLASS_MAP = {   # advisory colouring for big UNMATCHED fns (function-class, not floor-class)
    0x41dec0: "switch-monster", 0x420d30: "switch-monster",
    0x4e2850: "global-init (byte-matchable, big transcription)",
    0x40c460: "float-saturated", 0x4653b0: "near-floor", 0x4132c0: "near-floor", 0x487860: "near-floor",
    0x455d60: "mislabeled-tiny orphan (ctor/dtor)", 0x483b00: "mislabeled-tiny orphan (ctor/dtor)",
    0x474330: "mislabeled-tiny orphan", 0x40baf0: "mislabeled-tiny orphan",
    0x46b470: "mislabeled-tiny orphan", 0x45cb70: "mislabeled-tiny orphan",
    0x474db0: "mislabeled-tiny orphan", 0x4e02d0: "mislabeled-tiny orphan",
}

BUCKET_ORDER = ["leaf(<=32)", "small(33-128)", "medium(129-512)", "large(513-2048)", "huge(>2048)"]

# Back-end cohorts. sp5/base/rtm are the product-11 line (sp5==base codegen-equivalent); pack/pack5 are
# the Processor Pack line. A TU spanning MORE THAN ONE cohort is a real smell; sp5-vs-base within the
# product-11 cohort is not (they're interchangeable), so we key the mixed-backend check on cohort.
COHORT = {"sp5": "product-11", "base": "product-11", "rtm": "product-11",
          "pack": "proc-pack", "pack5": "proc-pack"}


def norm(a):
    return a if isinstance(a, int) else int(str(a), 16)


def norm_backend(b):
    """Extract the canonical back-end token from a possibly-annotated field
    (e.g. 'base (non-discriminating; all 5 pass)' -> 'base')."""
    if not b:
        return None
    tok = str(b).strip().split()[0].strip("(),").lower()
    return tok if tok in COHORT else str(b).strip()


def bucket(sz):
    if sz <= 32:
        return "leaf(<=32)"
    if sz <= 128:
        return "small(33-128)"
    if sz <= 512:
        return "medium(129-512)"
    if sz <= 2048:
        return "large(513-2048)"
    return "huge(>2048)"


# Keywords that MUST match on word boundaries. Kept as an explicit list, NOT a length rule: the first
# attempt used len(kw) <= 4, which silently UNCLASSIFIED 5 correctly-x87-fp rows because their prose names
# the real mnemonic `fcomp` and `fcom` is an x87 keyword. Only tokens that collide with hex-address literals
# belong here -- `dce` matched inside the address `0x0047edce` and filed that row under dead-code-elimination.
_BOUNDARY_KWS = frozenset({"dce"})

_KW_RE = {}


def _kw_hit(kw, text):
    """Keyword match with a guard for short tokens.

    A bare 3-letter keyword matched by substring is unsafe in THIS text because match/notes are full of
    hex addresses: the `dce` class keyword hit `0x0047edce` and filed that row under dead-code-elimination.
    Only the tokens in _BOUNDARY_KWS are anchored; everything else stays a plain substring on purpose,
    because some keywords are deliberate stems ("interleav") and some are prefixes of real mnemonics
    ("fcom" is inside "fcomp", which IS an x87 instruction -- anchoring it loses 5 correct rows)."""
    if kw not in _BOUNDARY_KWS:
        return kw in text
    rx = _KW_RE.get(kw)
    if rx is None:
        rx = re.compile(r"\b" + re.escape(kw) + r"\b")
        _KW_RE[kw] = rx
    return rx.search(text) is not None


PROVENANCE_FIELD = "field"
PROVENANCE_NO_EVIDENCE = "no-evidence"   # NO floor_class field at all -- NOT the same statement as a
                                         # curated field whose value is literally "unclassified"
PROVENANCE_NONE = "unclassified"         # the CLASS value a row without an attested class carries
HINT_LABEL = "HINT"
PROVENANCE_PROSE = "class-prose"         # where a REJECTED class key routes to -- see floor_class()
# The complete set of class keys the dashboard is allowed to PUBLISH. A value outside it is prose, not
# a class, and must never become a bucket name (hk-dashboard-publishes-prose-as-a-floor-class).
FLOOR_CLASS_NAMES = frozenset([n for n, _ in FLOOR_CLASSES] + [PROVENANCE_NONE, PROVENANCE_PROSE])


def floor_class(entry, label_inferred=False):
    """Attested floor class of a REIMPLEMENTED entry: the structured field, else "unclassified".

    2026-10-18 (hk-stop-floor-class-invention-move-keyword-pass-to-hint): this used to fall back to
    the keyword pass and publish "inferred:<class>" strings that were quoted as ledger truth. The live
    audit (docs/evidence/_audit/floor-class-live-audit-2026-10-18.md) showed the heuristic inventing
    reg-alloc on 0x004d17d0 from a back-end aside while the row's own verdict says "purely x87
    SCHEDULING", inventing reg-alloc on 0x00420d30 against its explicit "not register allocation",
    and -- with the field blanked -- contradicting the curated value on ~45% of the floored corpus.
    A keyword heuristic must never mint a verdict again: the field is the ONLY class source. Prose
    evidence survives as a labelled hint -- see floor_class_hint(). `label_inferred` is accepted for
    call-site compatibility and ignored.

    2026-10-21 (hk-dashboard-publishes-prose-as-a-floor-class): the field was taken VERBATIM, so a row
    whose field holds a SENTENCE published a bucket named after that sentence -- 0x00420d30 and
    0x4827c0 put 6,172 B under 'CLEARED 2026-10-20 (was reg-alloc floor)', the 4th-largest floor bucket
    in the published output and unnameable by any query, while 0x004ce7a0's 2,014 B reg-alloc SYNONYM was
    counted as something else and UNDER-reported reg-alloc. A class key is now CHECKED against the
    taxonomy; a value that fails routes to PROVENANCE_PROSE. It is deliberately NOT folded into
    "unclassified": that value already carries a precise, separately-tested meaning (a curated field
    whose value is literally "unclassified", as opposed to no field at all -- see
    PROVENANCE_NO_EVIDENCE and tools/test_coverage_dashboard_floor_class.py), and collapsing prose into it
    would both destroy that distinction and hide the exact rows that need a measurement. Renaming here
    would be the wrong fix too -- the real class of those rows is a measurement question that needs the
    exclusive slot, so the dashboard's job is only to refuse, report, and stop crediting a guess.
    """
    value = (entry.get("floor_class") or "").strip()
    if not value:
        return PROVENANCE_NONE
    return value if value in FLOOR_CLASS_NAMES else PROVENANCE_PROSE


def floor_class_rejected(entry):
    """The raw `floor_class` value when it is NOT a taxonomy key, else None.

    Lets the report name the offending rows and their verbatim values instead of only showing a bucket
    whose mass moved. Read-only; it never mutates the ledger."""
    value = (entry.get("floor_class") or "").strip()
    return value if value and value not in FLOOR_CLASS_NAMES else None


def floor_class_hint(entry):
    """Keyword HINT about a floor mechanism -- a lead, NEVER a verdict, NEVER aggregated.

    Runs the FLOOR_CLASSES keyword pass over the lower-cased match/notes prose (class order and
    keyword order unchanged: first hit wins). Returns None, or a dict explicitly labelled HINT:
      {"label": "HINT", "class": <taxonomy name>, "keyword": <matched token>,
       "source_field": "match" | "notes", "line": <verbatim line carrying the keyword>}
    Hints never enter floor_class_rows, headline mass, or any histogram. The matcher has no negation
    handling -- "not register allocation" hits "register alloc" -- which is exactly why this may only
    point a human at a line, never name a class.
    """
    for name, kws in FLOOR_CLASSES:
        for kw in kws:
            for field in ("match", "notes"):
                text = entry.get(field) or ""
                if _kw_hit(kw, text.lower()):
                    line = next((ln.strip() for ln in text.splitlines()
                                 if _kw_hit(kw, ln.lower())), "")
                    return {"label": HINT_LABEL, "class": name, "keyword": kw,
                            "source_field": field, "line": line}
    return None


def floor_class_provenance(entry):
    """field | no-evidence -- how the class above was obtained (a curated "unclassified" is field)."""
    return PROVENANCE_FIELD if (entry.get("floor_class") or "").strip() else PROVENANCE_NO_EVIDENCE



def atomic_write_text(path, text):
    """Write a sibling temp file, then os.replace, so a concurrent reader never sees a half-written file."""
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        f.write(text)
    os.replace(tmp, path)


# ---- OWNED-BY-ROWS SPLIT: attributed vs placeholder vs by-state (2026-10-17) -----------------------
# Prompted by ledger cycle F (queue item hk-dashboard-split-attributed-coverage). The headline
# "owned by rows N B (P percent) of .text" counts EVERY row as progress, but cycle F merged 114 rows /
# 12,687 B of which 109 rows / 10,316 B carry an "unattributed (...)" owner: a verified EXTENT that
# attributes no translation unit and names no target. Owned can therefore climb ~0.9 points of .text
# while reconstructed knowledge barely moves. These keys make that visible. They are ADDITIVE: the
# owned total, what counts as a gap, and what counts as a span are all untouched.
OWNER_ATTRIBUTED = "attributed"        # owner names a class/TU in the usual "Name (File.cpp)" form
OWNER_UNATTRIBUTED = "unattributed"    # placeholder: an unattributed note, a bare bracket, or no owner

# Bucket order for the by-state histograms. The five states the brief names come first, plus DECOMPILED
# (a real ledger state). A state missing from the ledger still prints as 0 so the histogram keeps a
# stable shape across runs; a state the ledger invents later lands in an extra row rather than silently
# vanishing from the total.
OWNED_STATE_ORDER = ["DONE", "REIMPLEMENTED", "IDENTIFIED", "VENDORED", "UNKNOWN", "DECOMPILED"]

# Priority that hands each owned byte to exactly ONE row (see owned_attribution).
OWNED_STATE_PRIORITY = ("DONE", "REIMPLEMENTED", "DECOMPILED", "VENDORED", "IDENTIFIED",
                        "UNATTRIBUTED", "UNKNOWN")

# Some placeholder owners are prefixed with the address they shadow, e.g. "0x004dfec0 [no owner]" and
# "0x004ee6d0 [unattributed (region unmapped; ...)]". Strip a leading bare hex token ONLY when a bracket
# immediately follows it, so no real "Name (File.cpp)" owner can ever be re-bucketed.
_HEX_ADDR_HEAD = re.compile(r"^\(?(?:0x)?[0-9a-fA-F]{4,8}\)?\s*(?=[\[(])")


def row_owner(row):
    """The owner string the dashboard attributes a row to: `owner`, else basename(src), else None.

    Mirrors how main() derives r["owner"], so the split and the per-TU table can never disagree.
    """
    o = row.get("owner")
    if o:
        return str(o)
    s = row.get("src")
    if s:
        return os.path.basename(str(s)) or None
    return None


def owner_kind(owner):
    """(kind, flavor) for a row's owner string. flavor records WHY it was called a placeholder.

    UNATTRIBUTED is a measurement of the ledger, not a judgement: the row documents an extent (a
    verified callee span, a region) but attributes no translation unit and names no target. Flavors:
      "unattributed-prefix"  -- starts with unattributed / UNATTRIBUTED... (the cycle-F family)
      "bare-bracket"         -- the owner is nothing but a bracketed note, e.g. "[slot 0 of vtable ...]",
                                including the address-prefixed form "0x004dfec0 [no owner]"
      "no-owner"             -- neither `owner` nor `src` at all
    """
    if owner is None or not str(owner).strip():
        return OWNER_UNATTRIBUTED, "no-owner"
    head = str(owner).strip()
    if head[0] not in "[(" and not head.lower().startswith("unattributed"):
        stripped = _HEX_ADDR_HEAD.sub("", head)
        if stripped != head and stripped[:1] in "[(":
            head = stripped
    if head.lower().startswith("unattributed"):
        return OWNER_UNATTRIBUTED, "unattributed-prefix"
    if head[:1] in "[(":
        return OWNER_UNATTRIBUTED, "bare-bracket"
    return OWNER_ATTRIBUTED, "named"


def owned_attribution(status_rows):
    """Partition the OWNED .text bytes by owner-attribution and by state WITHOUT moving the total.

    owned_bytes (LV.text_census) is a UNION measure -- overlapping rows count once -- so summing row
    sizes would over-report. Instead: sweep the row extents into atomic cells (no row boundary falls
    strictly inside a cell) and hand each cell to exactly one row by a fixed priority:
        1. state strength in OWNED_STATE_PRIORITY order (DONE first: the strongest claim on a byte);
        2. an ATTRIBUTED owner beats a placeholder, so a byte an attested row documents is never
           credited to an unattributed note that merely shadows it;
        3. lowest start, then lowest end (pure tie-break, so the numbers are reproducible).
    Because that is a partition, every marginalization below sums to owned_bytes exactly; closure_ok
    records whether it still does and main() shouts if it ever stops being true.
    """
    rows = [r for r in status_rows if isinstance(r, dict)]
    recs, no_extent = [], 0
    for r in rows:
        ext = LV.row_extent(r)
        if ext is None:
            no_extent += 1                       # rowed, but contributes nothing to owned_bytes
            continue
        owner = row_owner(r)
        kind, flavor = owner_kind(owner)
        state = str(r.get("state") or "").strip() or "UNKNOWN"
        rank = (OWNED_STATE_PRIORITY.index(state) if state in OWNED_STATE_PRIORITY
                else len(OWNED_STATE_PRIORITY), 0 if kind == OWNER_ATTRIBUTED else 1, ext[0], ext[1])
        recs.append({"lo": ext[0], "hi": ext[1], "state": state, "kind": kind,
                     "flavor": flavor, "owner": owner, "rank": rank})
    recs.sort(key=lambda r: r["lo"])

    kind_b, state_b, flavor_b, owner_b, ks_b = (Counter(), Counter(), Counter(), Counter(), Counter())
    active, i, cells = [], 0, 0
    bounds = sorted({p for r in recs for p in (r["lo"], r["hi"])})
    for lo, hi in zip(bounds, bounds[1:]):
        while i < len(recs) and recs[i]["lo"] <= lo:
            active.append(recs[i])
            i += 1
        active = [r for r in active if r["hi"] > lo]      # such a row covers the whole cell
        if not active:
            continue
        cells += 1
        w = min(active, key=lambda r: r["rank"])
        n = hi - lo
        kind_b[w["kind"]] += n
        state_b[w["state"]] += n
        ks_b[(w["kind"], w["state"])] += n
        if w["kind"] == OWNER_UNATTRIBUTED:
            flavor_b[w["flavor"]] += n          # "named" is not a placeholder flavor
            owner_b[w["owner"] or "(no owner)"] += n

    text_bytes = LV.TEXT_HI - LV.TEXT_VA
    owned = sum(kind_b.values())
    ref = LV.text_census(rows)["owned_bytes"]

    def pct(n):
        return 100.0 * n / text_bytes if text_bytes else 0.0

    rows_kind = Counter(r["kind"] for r in recs)
    rows_state = Counter(r["state"] for r in recs)
    order = list(OWNED_STATE_ORDER) + sorted(s for s in state_b if s not in OWNED_STATE_ORDER)
    flavors = ["unattributed-prefix", "bare-bracket", "no-owner"]
    return {
        "note": "owned_bytes split by owner-attribution and by state. This is a PRESENTATION split only: "
                "the owned total, the gap definition and the span definition are unchanged. UNATTRIBUTED "
                "means the row documents an extent but attributes no translation unit and names no target; "
                "only DONE/REIMPLEMENTED bytes are byte-match work.",
        "text_bytes": text_bytes,
        "owned_bytes": owned,
        "owned_bytes_reference_text_census": ref,
        "owned_pct_text": pct(owned),
        "attributed_bytes": kind_b.get(OWNER_ATTRIBUTED, 0),
        "attributed_pct_text": pct(kind_b.get(OWNER_ATTRIBUTED, 0)),
        "attributed_rows": rows_kind.get(OWNER_ATTRIBUTED, 0),
        "unattributed_bytes": kind_b.get(OWNER_UNATTRIBUTED, 0),
        "unattributed_pct_text": pct(kind_b.get(OWNER_UNATTRIBUTED, 0)),
        "unattributed_rows": rows_kind.get(OWNER_UNATTRIBUTED, 0),
        "by_kind": [{"bucket": k, "rows": rows_kind.get(k, 0), "bytes": kind_b.get(k, 0),
                     "pct_text": pct(kind_b.get(k, 0))}
                    for k in (OWNER_ATTRIBUTED, OWNER_UNATTRIBUTED)],
        "by_state": [{"state": s, "rows": rows_state.get(s, 0), "bytes": state_b.get(s, 0),
                      "pct_text": pct(state_b.get(s, 0))}
                     for s in order + sorted(s for s in state_b if s not in order)],
        "by_kind_state": [{"kind": k, "state": s, "bytes": v, "pct_text": pct(v)}
                          for (k, s), v in sorted(ks_b.items(), key=lambda kv: -kv[1])],
        "placeholder_flavors": [{"bucket": f, "bytes": flavor_b.get(f, 0), "pct_text": pct(flavor_b.get(f, 0))}
                                for f in flavors + sorted(set(flavor_b) - set(flavors))],
        "placeholder_owners": [{"owner": o, "bytes": v, "pct_text": pct(v)}
                               for o, v in sorted(owner_b.items(), key=lambda kv: -kv[1])],
        "rows_with_text_extent": len(recs),
        "rows_without_text_extent": no_extent,
        "cells": cells,
        "priority": {"state_order": list(OWNED_STATE_PRIORITY),
                     "then": "attributed owner beats placeholder owner, then lowest start, then lowest end"},
        "closure_ok": (owned == ref == sum(state_b.values()) == sum(ks_b.values())
                       and sum(flavor_b.values()) == kind_b.get(OWNER_UNATTRIBUTED, 0)),
    }


def island_report(status_rows):
    """DATA ISLANDS (in-.text jump tables / LUTs) measured AGAINST the unowned .text pool.

    The registry (docs/evidence/_audit/text_data_islands.json) is EVIDENCE, NOT A GATE: it changes
    no verdict and no golden -- its only coverage effect is that RECORDED island bytes stop being
    counted as unexplained, and they are printed as a BEFORE/AFTER PAIR with the pre-registry figure
    kept in the same record, so publishing the new number can never silently re-baseline the old one.
    status=unresolved candidates are counted separately and stay INSIDE the pool: their extent is not
    trusted, so they claim no bytes.
    """
    isl = AJT.load_islands()[0]
    unres = [t for t in AJT.load_islands(AJT.ISLANDS, resolved_only=False)[0]
             if str(t[2].get("status", "")) not in AJT.ISLAND_RESOLVED]

    def merge(iv):
        out = []
        for lo, hi in sorted([t for t in iv if t[1] > t[0]]):
            if out and lo <= out[-1][1]:
                out[-1][1] = max(out[-1][1], hi)
            else:
                out.append([lo, hi])
        return out

    owned = merge([(s, e) for r in status_rows if isinstance(r, dict)
                   for s, e in [LV.row_extent(r) or (0, 0)]])
    gaps, cur = [], LV.TEXT_VA
    for s, e in owned:
        if e <= LV.TEXT_VA or s >= LV.TEXT_HI:
            continue
        if s > cur:
            gaps.append((cur, min(s, LV.TEXT_HI)))
        cur = max(cur, min(e, LV.TEXT_HI))
    if cur < LV.TEXT_HI:
        gaps.append((cur, LV.TEXT_HI))
    unowned = sum(b - a for a, b in gaps)

    def in_gaps(runs):
        return sum(o for a, b in runs for s, e in gaps for o in [max(0, min(b, e) - max(a, s))] if o)

    isl_bytes = in_gaps([(a, b) for a, b, _e in isl])
    unres_bytes = in_gaps([(a, b) for a, b, _e in unres])
    return {
        "islands_recorded": len(isl),
        "island_bytes": isl_bytes,
        "islands_unresolved_candidates": len(unres),
        "island_unresolved_bytes_still_unowned": unres_bytes,
        "unowned_bytes_before_islands": unowned,
        "unowned_bytes_after_islands": unowned - isl_bytes,
        "note": "ADDITIVE -- LV.text_census gap_bytes is the BEFORE figure. A registry entry can "
                "make bytes unclaimable; it cannot make a golden, a byte verdict or a match PASS.",
    }


def main():

    with open(CENSUS, encoding="utf-8") as f:
        census = json.load(f)
    with open(STATUS, encoding="utf-8") as f:
        status = json.load(f)

    live = {}
    for k, v in status["functions"].items():
        live[norm(v.get("pc_addr", k))] = v

    census_addrs = set()
    rows = []
    for fn in census["functions"]:
        if fn.get("thunk"):
            continue
        a = norm(fn["addr"])
        census_addrs.add(a)
        sz = int(fn["size"])                       # census entry-delta (upper bound)
        lv = live.get(a)
        state = (lv or {}).get("state")
        covered = bool(lv) and state in COVERED_STATES
        vendor = bool(lv) and LV.is_vendor(lv)   # rowed, owned, and NOT work -- never "remaining"
        owner = (lv or {}).get("owner") or (
            os.path.basename((lv or {}).get("src", "")) if lv else None
        )
        # 2026-10-18 (hk-coverage-denominator-ledger-nonvendor): the measured pc_size is preferred for
        # ANY rowed function, not only covered/vendor ones. Massing an OPEN (IDENTIFIED) row by the
        # census entry-delta is the inflated half of the census defect: a ~1.58x upper bound, per fn.
        tsize = _pc_size(lv)
        mass = tsize if tsize is not None else sz  # TRUE if covered, else delta
        rows.append({
            "addr": "0x%08x" % a, "size": sz, "mass": mass,
            "covered": covered, "vendor": vendor, "state": state, "owner": owner or None,
            "backend": norm_backend((lv or {}).get("backend")),
            "floor_class": floor_class(lv) if (covered and state == FLOOR_STATE) else None,
            "floor_class_provenance": (floor_class_provenance(lv)
                                       if (covered and state == FLOOR_STATE) else None),
            "floor_class_hint": (floor_class_hint(lv)
                                 if (covered and state == FLOOR_STATE) else None),
            "floor_class_rejected": (floor_class_rejected(lv)
                                     if (covered and state == FLOOR_STATE) else None),
            "bucket": bucket(mass), "cls": CLASS_MAP.get(a),
        })

    # --- 2026-10-18 (hk-coverage-denominator-ledger-nonvendor): THE UNIVERSE IS census UNION LEDGER.
    # The block this replaces (hk-fix-coverage-dashboard-stale-census-left-join) was NUMERATOR-ONLY: it
    # appended the COVERED rows the frozen 2026-07-15 census does not list but left every OPEN row it
    # does not list out of the DENOMINATOR, so the report printed remaining_fns=1430 where the live
    # frontier is 3,566 rows / 693,838 B (packet reconciliation: 1,156 + 7 + 274 - 7 = 1,430). Same
    # union shape as tools/worklist_mass.py:universe(), now applied to EVERY ledger row: a census-blind
    # row contributes its MEASURED pc_size, never an entry-delta. ledger_supplement_* keeps its exact
    # old predicate (covered rows only) so this stays comparable with the 2026-10-18 runs.
    ledger_supplement_fns = 0
    ledger_supplement_mass = 0
    census_addrs_all = {norm(fn["addr"]) for fn in census["functions"]}   # INCLUDING the 13 thunk entries
    union_fns = union_mass = union_blocked_no_size = 0
    banked_union_fns = banked_union_mass = 0
    # Packet predicate (docs/evidence/coverage/evidence-census-denominator-2026-10-18.md): a banked row is
    # CENSUS-BLIND when its address is listed by NO census entry at all, thunks included -> 637 / 40,299 B.
    # Banked rows that sit on a THUNK-flagged census entry are counted separately: the census does list
    # their address (at a stale delta), it just refuses to use it -- a different predicate, named apart.
    blind_banked_fns = blind_banked_mass = 0
    largest_blind = None
    for a, lv in sorted(live.items()):
        if a in census_addrs:
            continue
        state = lv.get("state")
        mass = _pc_size(lv)
        if mass is None:
            union_blocked_no_size += 1
            mass = 0
        covered = LV.is_covered(lv)
        vendor = LV.is_vendor(lv)
        rows.append({
            "addr": "0x%08x" % a, "size": mass, "mass": mass,
            "covered": covered, "vendor": vendor, "state": state,
            "owner": lv.get("owner") or os.path.basename(lv.get("src", "")) or None,
            "backend": norm_backend(lv.get("backend")),
            "floor_class": (floor_class(lv) if (covered and state == FLOOR_STATE) else None),
            "floor_class_provenance": (floor_class_provenance(lv)
                                       if (covered and state == FLOOR_STATE) else None),
            "floor_class_hint": (floor_class_hint(lv) if (covered and state == FLOOR_STATE) else None),
            "floor_class_rejected": (floor_class_rejected(lv)
                                     if (covered and state == FLOOR_STATE) else None),
            "bucket": bucket(mass), "cls": CLASS_MAP.get(a),
            "from_ledger": True,
        })
        union_fns += 1
        union_mass += mass
        if covered:
            ledger_supplement_fns += 1
            ledger_supplement_mass += mass
        if str(state or "") in (BYTE_STATE, FLOOR_STATE):
            # Banked work (DONE/REIMPLEMENTED) that the census left-join cannot see at all: invisible
            # banked work is a sweep that cannot see its own regressions. This is the population
            # hk-coverage-denominator-ledger-nonvendor exists to close.
            banked_union_fns += 1
            banked_union_mass += mass
            if a not in census_addrs_all:
                blind_banked_fns += 1
                blind_banked_mass += mass
            if largest_blind is None or mass > largest_blind[1]:
                largest_blind = (a, mass, str(state),
                               lv.get("src") or lv.get("owner") or lv.get("tu"))

    vendor_addrs = {a for a, v in live.items() if LV.is_vendor(v)}
    off_census = ["0x%08x" % a for a in sorted(live)
                  if a not in census_addrs and a not in vendor_addrs]

    total_fns = len(rows)
    total_mass = sum(r["mass"] for r in rows)

    def agg(pred):
        return (sum(1 for r in rows if pred(r)), sum(r["mass"] for r in rows if pred(r)))

    byte_fns, byte_mass = agg(lambda r: r["state"] == BYTE_STATE)
    floor_fns, floor_mass = agg(lambda r: r["state"] == FLOOR_STATE)
    decomp_fns, decomp_mass = agg(lambda r: r["covered"] and r["state"] == "DECOMPILED")
    vendor_fns, vendor_mass = agg(lambda r: r["vendor"])
    remaining_fns, remaining_mass = agg(lambda r: not r["covered"] and not r["vendor"])

    # Floor-class breakdown (mass stuck per class).
    fc_agg = {}
    for r in rows:
        if r["state"] != FLOOR_STATE:
            continue
        d = fc_agg.setdefault(r["floor_class"], {"cls": r["floor_class"], "fns": 0, "mass": 0})
        d["fns"] += 1
        d["mass"] += r["mass"]
    floor_class_rows = sorted(fc_agg.values(), key=lambda x: -x["mass"])
    # Rows whose curated field holds prose rather than a class key. Their mass is real floored mass; it
    # is routed to PROVENANCE_PROSE above and named here so it can be fixed instead of admired.
    floor_class_prose = sorted(
        [{"addr": r["addr"], "value": r.get("floor_class_rejected"), "mass": r["mass"]}
         for r in rows if r["state"] == FLOOR_STATE and r.get("floor_class_rejected")],
        key=lambda x: -x["mass"])

    # Backend breakdown (byte+floor mass per backend).
    be_agg = {}
    for r in rows:
        if not r["covered"]:
            continue
        b = r["backend"] or "(unset)"
        d = be_agg.setdefault(b, {"backend": b, "fns": 0, "mass": 0})
        d["fns"] += 1
        d["mass"] += r["mass"]
    backend_rows = sorted(be_agg.values(), key=lambda x: -x["mass"])

    # Per-TU: split byte vs floor mass, pin backend consensus, flag mixed-backend TUs.
    tu = {}
    for r in rows:
        if not r["covered"]:
            continue
        o = r["owner"] or "(unknown owner)"
        t = tu.setdefault(o, {"tu": o, "fns": 0, "byte_mass": 0, "floor_mass": 0,
                              "mass": 0, "_backends": Counter()})
        t["fns"] += 1
        t["mass"] += r["mass"]
        if r["state"] == BYTE_STATE:
            t["byte_mass"] += r["mass"]
        elif r["state"] == FLOOR_STATE:
            t["floor_mass"] += r["mass"]
        if r["backend"]:
            t["_backends"][r["backend"]] += 1
    for t in tu.values():
        backs = t.pop("_backends")
        t["backend"] = backs.most_common(1)[0][0] if backs else None
        # Smell only when the TU spans >1 back-end COHORT (product-11 vs proc-pack); sp5-vs-base is fine.
        cohorts = {COHORT.get(b, b) for b in backs}
        t["mixed_backend"] = len(cohorts) > 1
        t["backends"] = dict(backs)
    tu_rows = sorted(tu.values(), key=lambda x: -x["mass"])
    mixed_backend_tus = [t["tu"] for t in tu_rows if t["mixed_backend"]]

    bk = {b: {"bucket": b, "b_fns": 0, "b_mass": 0, "f_fns": 0, "f_mass": 0,
              "r_fns": 0, "r_mass": 0} for b in BUCKET_ORDER}
    for r in rows:
        d = bk[r["bucket"]]
        if r["state"] == BYTE_STATE:
            d["b_fns"] += 1; d["b_mass"] += r["mass"]
        elif r["state"] == FLOOR_STATE:
            d["f_fns"] += 1; d["f_mass"] += r["mass"]
        elif not r["covered"] and not r["vendor"]:
            d["r_fns"] += 1; d["r_mass"] += r["mass"]
    bucket_rows = [bk[b] for b in BUCKET_ORDER]

    worklist = sorted([r for r in rows if not r["covered"] and not r["vendor"]],
                      key=lambda x: -x["mass"])[:40]

    # Both denominators, from the same rows at the same threshold: honouring VENDORED, and the
    # counterfactual where vendor bytes were game work. Never type either number.
    text_now = LV.text_census(status["functions"].values())
    text_gap = LV.text_census(status["functions"].values(), treat_vendor_as_gap=True)
    # Additive presentation split of the SAME owned bytes (see owned_attribution above).
    owned_split = owned_attribution(status["functions"].values())
    islands = island_report(status["functions"].values())

    # THE headline denominator -- see DENOMINATOR POLICY in the module docstring.
    ledger_cov = ledger_denominator(status["functions"].values())

    data = {
        "headline": {
            "total_fns": total_fns, "total_mass": total_mass,
            "byte_fns": byte_fns, "byte_mass": byte_mass,
            "floor_fns": floor_fns, "floor_mass": floor_mass,
            "decomp_fns": decomp_fns, "decomp_mass": decomp_mass,
            "remaining_fns": remaining_fns, "remaining_mass": remaining_mass,
            "vendor_fns": vendor_fns, "vendor_mass": vendor_mass,
            "text_census": text_now,
            "text_census_if_vendor_were_work": text_gap,
            "byte_count_pct": byte_fns / total_fns * 100 if total_fns else 0,
            "byte_mass_pct": byte_mass / total_mass * 100 if total_mass else 0,
            "behavioral_mass_pct": (byte_mass + floor_mass) / total_mass * 100 if total_mass else 0,
            "off_census_count": len(off_census),
            # --- added 2026-10-18 (hk-fix-coverage-dashboard-stale-census-left-join). ADDITIVE: every
            # key above keeps its exact meaning; these DISCLOSE how much covered mass the stale census
            # join had been dropping (both figures are ALREADY inside total_fns/byte/floor above).
            # Predicate: LV.is_covered(live row) AND addr not in census_addrs.
            "ledger_supplement_fns": ledger_supplement_fns,
            "ledger_supplement_mass": ledger_supplement_mass,
            # --- added 2026-10-18 (hk-coverage-denominator-ledger-nonvendor). ADDITIVE: the keys above
            # keep their meaning, but total_fns/total_mass and every *_pct above now divide by the UNION
            # universe (census UNION ledger) instead of the frozen census, and print labelled as such.
            # ledger_coverage is the HEADLINE denominator and the only one to quote as "coverage";
            # quoting a union figure without its label is exactly the mistake this block exists to stop.
            "universe_headline": UNIVERSE_LEDGER,
            "universe_totals": UNIVERSE_UNION,
            "ledger_coverage": ledger_cov,
            "union_rows_added": union_fns,
            "union_rows_added_mass": union_mass,
            "union_rows_added_blocked_no_size": union_blocked_no_size,
            "census_blind_banked_fns": blind_banked_fns,
            "banked_union_fns": banked_union_fns,
            "banked_union_mass": banked_union_mass,
            "census_blind_banked_mass": blind_banked_mass,
            "banked_on_census_thunk_entry_fns": banked_union_fns - blind_banked_fns,
            "banked_on_census_thunk_entry_mass": banked_union_mass - blind_banked_mass,
            "largest_census_blind_banked": (None if largest_blind is None else
                                            {"addr": "0x%08x" % largest_blind[0],
                                             "size": largest_blind[1],
                                             "state": largest_blind[2],
                                             "src": largest_blind[3]}),
            "census_entries_no_ledger_row": len(census_addrs - set(live)),
            "unclassified_floor_fns": sum(1 for r in rows
                                          if r["state"] == FLOOR_STATE and r["floor_class"] == "unclassified"),
            # --- added 2026-10-18 (hk-stop-floor-class-invention-move-keyword-pass-to-hint). ADDITIVE:
            # the key above keeps its exact meaning and EQUALS the sum of the two below. A curated
            # field saying "unclassified" is a triage verdict; NO field is no evidence. They must not
            # share a bucket. floor_class_hints counts floor rows carrying a labelled keyword HINT --
            # disclosure only: hints are never classes and never enter any aggregate.
            "unclassified_curated_floor_fns": sum(
                1 for r in rows if r["state"] == FLOOR_STATE
                and r["floor_class"] == PROVENANCE_NONE
                and r["floor_class_provenance"] == PROVENANCE_FIELD),
            "unclassified_no_evidence_floor_fns": sum(
                1 for r in rows if r["state"] == FLOOR_STATE
                and r["floor_class"] == PROVENANCE_NONE
                and r["floor_class_provenance"] == PROVENANCE_NO_EVIDENCE),
            "floor_class_hints": sum(1 for r in rows if r.get("floor_class_hint")),
            # --- added 2026-10-21 (hk-dashboard-publishes-prose-as-a-floor-class). ADDITIVE: no key above
            # changes meaning. The floor rows whose curated field holds a SENTENCE rather than a taxonomy
            # key, with the verbatim value, so the mass routed to the 'class-prose' bucket is traceable
            # instead of mysterious. Fixing them is a measurement, not a rename.
            "floor_class_prose": floor_class_prose,
            # --- added 2026-10-17 (hk-dashboard-split-attributed-coverage). ADDITIVE: every key above
            # keeps its exact meaning. owned_bytes below is a COPY of text_census.owned_bytes, not a new
            # measure. The tables behind these numbers are coverage.json.owned_split.
            "owned_bytes": owned_split["owned_bytes"],
            "owned_pct_text": owned_split["owned_pct_text"],
            "owned_attributed_bytes": owned_split["attributed_bytes"],
            "owned_attributed_pct_text": owned_split["attributed_pct_text"],
            "owned_attributed_rows": owned_split["attributed_rows"],
            "owned_unattributed_bytes": owned_split["unattributed_bytes"],
            "owned_unattributed_pct_text": owned_split["unattributed_pct_text"],
            "owned_unattributed_rows": owned_split["unattributed_rows"],
            "owned_by_state_bytes": {r["state"]: r["bytes"] for r in owned_split["by_state"]},
            # --- added 2026-10-18 (hk-implement-text-data-islands-registry). ADDITIVE again: no key
            # above changes meaning. text_data_islands is the in-.text DATA ISLAND carve-out.
            "text_data_islands": islands,
        },
        "floor_class_rows": floor_class_rows,
        "backend_rows": backend_rows,
        "tu_rows": tu_rows,
        "mixed_backend_tus": mixed_backend_tus,
        "bucket_rows": bucket_rows,
        "worklist": worklist,
        "off_census": off_census,
        "owned_split": owned_split,
    }

    atomic_write_text(os.path.join(OUT_DIR, "coverage.json"), json.dumps(data, indent=1))
    render(data)
    h = data["headline"]
    print("wrote %s\\coverage.{json,html}" % OUT_DIR)
    lc = h["ledger_coverage"]
    print("COVERAGE -- UNIVERSE = %s : %s rows / %s B  [.text %s B]"
          % (lc["universe"], f'{lc["rows"]:,}', f'{lc["mass"]:,}', f'{lc["text_bytes"]:,}'))
    for _k, _label in (("DONE", "BYTE-DONE"),
                       ("COVERED", "COVERED (DONE+REIMPLEMENTED+DECOMPILED)"),
                       ("FRONTIER", "FRONTIER (IDENTIFIED+UNKNOWN)")):
        _d = lc["buckets"][_k]
        print("  %-40s %5s/%s fns (%.2f%% of rows) | %9s B (%.2f%% of mass | %.2f%% of .text)"
              % (_label, f'{_d["fns"]:,}', f'{lc["rows"]:,}', _d["pct_rows"], f'{_d["mass"]:,}',
                 _d["pct_mass"], _d["pct_text"]))
    print("  VENDORED excluded from BOTH sides: %s rows / %s B  (ledger all rows %s / %s B; rows with no "
          "parseable pc_size: %d)"
          % (f'{lc["vendored_rows"]:,}', f'{lc["vendored_mass"]:,}', f'{lc["ledger_rows_all"]:,}',
             f'{lc["ledger_mass_all"]:,}', lc["rows_blocked_no_size"]))
    _lb = h["largest_census_blind_banked"]
    print("  largest census-blind BANKED row (regression assertion): %s"
          % ("(none)" if not _lb else "%s %s 0x%x %s"
             % (_lb["addr"], _lb["state"], _lb["size"], _lb["src"])))
    print("UNION/steering universe -- %s: %d fns / %s B  (NOT a coverage figure)"
          % (UNIVERSE_UNION, h["total_fns"], f'{h["total_mass"]:,}'))
    print("  BYTE: %d/%d fns (%.1f%% count) / %.2f%% mass | FLOOR: %d fns, %.2f%% mass | behavioral %.2f%% mass"
          % (h["byte_fns"], h["total_fns"], h["byte_count_pct"], h["byte_mass_pct"],
             h["floor_fns"], h["floor_mass"] / h["total_mass"] * 100 if h["total_mass"] else 0,
             h["behavioral_mass_pct"]))
    print("  BANKED ROWS VISIBLE IN THE UNION UNIVERSE: %d fns / %s B. Of those, %d rows / %s B sit at "
          "addresses NO census entry lists (packet predicate, 637 / 40,299 on the 2026-10-18 snapshot) and "
          "%d rows / %s B sit on a THUNK-flagged census entry -- a census left-join saw 0 of the former"
          % (h["byte_fns"] + h["floor_fns"] + h["decomp_fns"],
             f'{h["byte_mass"] + h["floor_mass"] + h["decomp_mass"]:,}',
             h["census_blind_banked_fns"], f'{h["census_blind_banked_mass"]:,}',
             h["banked_on_census_thunk_entry_fns"], f'{h["banked_on_census_thunk_entry_mass"]:,}'))
    tc, tg = h["text_census"], h["text_census_if_vendor_were_work"]
    print("UNOWNED .text (gaps >= 0x200): vendor-EXCLUDED %s B (%.2f%%, %d gaps) | "
          "IF VENDOR WERE WORK %s B (%.2f%%, %d gaps) | vendored rowed %s B (%.2f%%)"
          % (f"{tc['big_gap_bytes']:,}", 100.0 * tc["big_gap_bytes"] / tc["text_bytes"],
             tc["big_gap_count"],
             f"{tg['big_gap_bytes']:,}", 100.0 * tg["big_gap_bytes"] / tg["text_bytes"],
             tg["big_gap_count"],
             f"{tc['owned_vendor_bytes']:,}", 100.0 * tc["owned_vendor_bytes"] / tc["text_bytes"]))
    print("  .text %s B ; owned by rows %s B (%.2f%%) ; all gaps %s B in %d runs"
          % (f"{tc['text_bytes']:,}", f"{tc['owned_bytes']:,}",
             100.0 * tc['owned_bytes'] / tc['text_bytes'],
             f"{tc['gap_bytes']:,}", tc["gap_count"]))
    if h["union_rows_added"]:
        print("UNION vs CENSUS: %d ledger rows / %s B sit at addresses the census does not list at all "
              "(predicate: not in census.functions[].addr, thunks included -- the packet's 3,055 / 435,334 "
              "on its snapshot); %d of them are BANKED DONE/REIMPLEMENTED rows, which is the population a "
              "census-driven sweep cannot see and therefore cannot regress. %d further banked rows sit on "
              "thunk-flagged census entries. %d census entries have no ledger row at all and are massed by "
              "their entry-delta. Census role since 2026-10-18: SIZE ENUMERATION ONLY."
              % (len(live) - len(set(live) & census_addrs_all),
                 sum(_pc_size(v) or 0 for a, v in live.items() if a not in census_addrs_all),
                 h["census_blind_banked_fns"], h["banked_on_census_thunk_entry_fns"],
                 h["census_entries_no_ledger_row"]))
        if h["union_rows_added_blocked_no_size"]:
            print("  !! %d union rows carry NO parseable pc_size and contribute 0 B -- the byte totals "
                  "are short by exactly those rows, name them before quoting a total"
                  % h["union_rows_added_blocked_no_size"])
    il = h["text_data_islands"]
    print("DATA ISLANDS: %d recorded entries = %s B are now reported OUTSIDE the unowned pool: "
          "unowned %s B -> %s B | %d unresolved candidates (%s B) stay IN the pool -- their extent "
          "is not trusted"
          % (il["islands_recorded"], f'{il["island_bytes"]:,}',
             f'{il["unowned_bytes_before_islands"]:,}', f'{il["unowned_bytes_after_islands"]:,}',
             il["islands_unresolved_candidates"],
             f'{il["island_unresolved_bytes_still_unowned"]:,}'))
    print("  evidence, not a gate: docs/evidence/_audit/text_data_islands.json "
          "(tools/audit_jump_tables.py --verify-islands)")
    sp = owned_split
    print(f"OWNED SPLIT of {sp['owned_bytes']:,} B ({sp['owned_pct_text']:.2f}% of .text) -- a "
          f"presentation split of the SAME owned bytes; only DONE/REIMPLEMENTED bytes are byte work")
    print(f"  ATTRIBUTED   {sp['attributed_bytes']:>9,} B ({sp['attributed_pct_text']:.2f}%, "
          f"{sp['attributed_rows']:,} rows)  |  UNATTRIBUTED {sp['unattributed_bytes']:>9,} B "
          f"({sp['unattributed_pct_text']:.2f}%, {sp['unattributed_rows']:,} rows)")
    print("  BY STATE     " + "  ".join(f"{r['state']}={r['bytes']:,}" for r in sp["by_state"]))
    print("  PLACEHOLDERS " + "  ".join(f"{r['bucket']}={r['bytes']:,}" for r in sp["placeholder_flavors"]))
    if not sp["closure_ok"]:
        print(f"  !! CLOSURE WARNING: attributed+unattributed != text_census.owned_bytes "
              f"({sp['owned_bytes_reference_text_census']:,} B) -- do not quote this split")
    if sp["rows_without_text_extent"]:
        print(f"  rows with no usable .text extent (0 B toward owned): {sp['rows_without_text_extent']:,}")
    if mixed_backend_tus:
        print("MIXED-BACKEND TUs (data smell -- pin & re-verify): " + ", ".join(mixed_backend_tus))
    _prov = {}
    for r in rows:
        pv = r.get("floor_class_provenance")
        if pv:
            _prov[pv] = _prov.get(pv, 0) + 1
    if _prov:
        print("FLOOR CLASS PROVENANCE (the curated `floor_class` field is the ONLY class source; "
              "keyword prose is a labelled HINT and is never aggregated): "
              + "  ".join("%s=%d" % kv for kv in sorted(_prov.items())))
    _hint_rows = [r for r in rows if r.get("floor_class_hint")]
    if _hint_rows:
        _unatt = [r for r in _hint_rows
                  if r["floor_class_provenance"] == PROVENANCE_NO_EVIDENCE]
        print("FLOOR CLASS HINTS (keyword prose, NOT classes, NOT summed; read the quoted line "
              "before believing it -- no negation handling): %d floor rows carry a hint, %d of "
              "them have no attested class" % (len(_hint_rows), len(_unatt)))
        for r in _unatt[:10]:
            _h = r["floor_class_hint"]
            print("  HINT %s %s (keyword %r in %s): %s"
                  % (r["addr"], _h["class"], _h["keyword"], _h["source_field"], _h["line"][:100]))
    if h["unclassified_floor_fns"]:
        print("unclassified floors: %d (add a floor_class field or a keyword to workflow.md taxonomy)"
              % h["unclassified_floor_fns"])
    if h["floor_class_prose"]:
        print("!! REJECTED FLOOR CLASS KEYS: %d floor row(s) carry a `floor_class` that is not a "
              "taxonomy key. Their mass is routed to '%s' and credited to NO real class -- the fix is a "
              "measurement on the exclusive slot, never a rename:"
              % (len(h["floor_class_prose"]), PROVENANCE_PROSE))
        for _p in h["floor_class_prose"][:10]:
            print("   %s  %8s B  %r" % (_p["addr"], format(_p["mass"], ","), _p["value"][:90]))


HEAD = """<!doctype html><html lang=en><head><meta charset=utf-8>
<meta name=viewport content="width=device-width,initial-scale=1">
<title>LR2 coverage - floor & backend aware</title>
<style>
:root{color-scheme:light dark}
body{font:14px/1.5 system-ui,Segoe UI,sans-serif;margin:0;padding:1.5rem;max-width:1100px;margin:auto}
h1{font-size:1.3rem;margin:.2rem 0} h2{font-size:1rem;margin:1.6rem 0 .4rem;border-bottom:1px solid #8884;padding-bottom:.2rem}
.sub{color:#888;font-size:.8rem;margin-bottom:1rem}
.cards{display:flex;gap:1rem;flex-wrap:wrap;margin:1rem 0}
.card{border:1px solid #8884;border-radius:8px;padding:.8rem 1.1rem;min-width:150px}
.card .n{font-size:1.7rem;font-weight:600} .card .l{color:#888;font-size:.78rem;text-transform:uppercase;letter-spacing:.03em}
.bar{height:10px;border-radius:5px;background:#8883;overflow:hidden;margin-top:.4rem;display:flex}
.bar>i{display:block;height:100%;background:#3a9} .bar>i.f{background:#c84}
table{border-collapse:collapse;width:100%;font-size:13px;margin-bottom:.5rem}
th,td{padding:.32rem .6rem;text-align:right;border-bottom:1px solid #8883}
th:first-child,td:first-child{text-align:left} th{cursor:pointer;user-select:none;color:#888;font-weight:600}
th:hover{color:inherit} tbody tr:hover{background:#8881}
code{font-family:ui-monospace,Consolas,monospace}
.tag{font-size:.72rem;padding:.05rem .4rem;border-radius:4px;background:#8883;white-space:nowrap}
.cls-switch-monster,.cls-float-saturated{background:#c5443344} .cls-global{background:#3a996644}
.cls-mis{background:#88881f44} .cls-near-floor{background:#c8842044}
.fc-reg-alloc{background:#c5443344}.fc-loop-rotation{background:#c8842044}.fc-x87-fp{background:#3a6fc844}
.fc-tail-merge{background:#9944c844}.fc-movsx{background:#88881f44}.fc-unclassified{background:#8884}
.warn{color:#c74;font-size:.82rem;margin:.3rem 0}
.smell{color:#c44;font-weight:600}
</style></head><body>"""

SCRIPT = r"""
<script>
const D = __BLOB__;
const clsClass = c => !c ? "" : c.startsWith("switch")||c.startsWith("float") ? "cls-switch-monster"
  : c.startsWith("global") ? "cls-global" : c.startsWith("mislabeled") ? "cls-mis"
  : c.startsWith("near") ? "cls-near-floor" : "";
const fcClass = c => "fc-"+(c||"unclassified");
function fill(id, rows, cells){
  const tb=document.querySelector('#'+id+' tbody');
  if(!tb) return;
  tb.innerHTML=rows.map(r=>'<tr>'+cells(r).join('')+'</tr>').join('');
}
fill('buckets', D.bucket_rows, r=>{
  const tot=r.b_mass+r.f_mass+r.r_mass;
  const bpct = tot? r.b_mass/tot*100 : 0;
  return [`<td>${r.bucket}</td>`,`<td>${r.b_fns}</td>`,`<td>${r.b_mass.toLocaleString()}</td>`,
   `<td>${r.f_fns}</td>`,`<td>${r.f_mass.toLocaleString()}</td>`,
   `<td>${r.r_fns.toLocaleString()}</td>`,`<td>${r.r_mass.toLocaleString()}</td>`,`<td>${bpct.toFixed(1)}%</td>`];
});
fill('floors', D.floor_class_rows, r=>[`<td><span class="tag ${fcClass(r.cls)}">${r.cls}</span></td>`,
   `<td>${r.fns}</td>`,`<td>${r.mass.toLocaleString()}</td>`]);
fill('backends', D.backend_rows, r=>[`<td><code>${r.backend}</code></td>`,`<td>${r.fns}</td>`,`<td>${r.mass.toLocaleString()}</td>`]);
fill('tu', D.tu_rows, r=>[`<td>${r.tu}</td>`,`<td>${r.fns}</td>`,`<td>${r.byte_mass.toLocaleString()}</td>`,
   `<td>${r.floor_mass.toLocaleString()}</td>`,
   `<td><code>${r.backend||'-'}</code>${r.mixed_backend?' <span class=smell>MIXED</span>':''}</td>`]);
fill('work', D.worklist, r=>[`<td><code>${r.addr}</code></td>`,`<td>${r.size.toLocaleString()}</td>`,
   `<td>${r.bucket}</td>`,`<td>${r.cls?('<span class="tag '+clsClass(r.cls)+'">'+r.cls+'</span>'):'<span class=sub>unclassified</span>'}</td>`]);
const SP = D.owned_split || {by_kind:[], by_state:[], placeholder_flavors:[]};
const split4 = r => [`<td>${r.bucket}</td>`,`<td>${r.rows.toLocaleString()}</td>`,
  `<td>${r.bytes.toLocaleString()}</td>`,`<td>${r.pct_text.toFixed(2)}%</td>`];
fill('ownedsplit', SP.by_kind, r=>split4(r).map((c,i)=>i===0?`<td><code>${r.bucket}</code></td>`:c));
fill('ownedstate', SP.by_state.map(r=>({bucket:r.state, rows:r.rows, bytes:r.bytes, pct_text:r.pct_text})), split4);
fill('ownedflavor', SP.placeholder_flavors, r=>[`<td><code>${r.bucket}</code></td>`,
  `<td>${r.bytes.toLocaleString()}</td>`,`<td>${r.pct_text.toFixed(2)}%</td>`]);
document.querySelectorAll('table').forEach(t=>{
  t.querySelectorAll('th').forEach((th,i)=>th.onclick=()=>{
    const tb=t.tBodies[0], rs=[...tb.rows];
    const num=v=>parseFloat(v.replace(/[^0-9.\-]/g,''))||0;
    const asc=th.dataset.asc=th.dataset.asc==='1'?'':'1';
    rs.sort((a,b)=>{const x=a.cells[i].innerText,y=b.cells[i].innerText;
      const nx=num(x),ny=num(y); const c=(isNaN(nx)||x.trim()===''?x.localeCompare(y):nx-ny); return asc?c:-c;});
    rs.forEach(r=>tb.appendChild(r));
  });
});
</script></body></html>"""


def render(d):
    h = d["headline"]
    sp = d.get("owned_split") or {}
    lcd = d["headline"].get("ledger_coverage") or {}
    blob = json.dumps(d)
    warn = ""
    if sp and not sp.get("closure_ok", True):
        warn += (f"<div class=warn>&#9888; <span class=smell>owned-split closure broken</span>: "
                 f"attributed + unattributed = {sp.get('owned_bytes', 0):,} B but "
                 f"text_census.owned_bytes = {sp.get('owned_bytes_reference_text_census', 0):,} B "
                 f"- do not quote the split.</div>")
    if h["off_census_count"]:
        warn += (f"<div class=warn>&#9888; {h['off_census_count']} live status entries fall outside the "
                 "ABSENT from the frozen census, carried by the UNION universe - see coverage.json.off_census</div>")
    if h["vendor_fns"]:
        warn += (f"<div class=warn>{h['vendor_fns']} rows are VENDORED "
                 f"({h['text_census']['owned_vendor_bytes']:,} B rowed): statically-linked "
                 "third-party code, excluded from remaining work and never a matcher target.</div>")
    if d["mixed_backend_tus"]:
        warn += ("<div class=warn>&#9888; <span class=smell>mixed-backend TUs</span> (a TU should compile "
                 "under ONE backend; disagreement usually means a wrong-backend bless -- pin with "
                 "tools/pin_backend.py and re-verify): " + ", ".join(d["mixed_backend_tus"]) + "</div>")
    if h["unclassified_floor_fns"]:
        warn += (f"<div class=warn>{h['unclassified_floor_fns']} floor fns have no class: "
                 f"{h.get('unclassified_curated_floor_fns', 0)} carry the CURATED "
                 "<code>unclassified</code> triage verdict and "
                 f"{h.get('unclassified_no_evidence_floor_fns', 0)} have NO evidence at all - set a "
                 "<code>floor_class</code> field or extend the taxonomy in docs/ai/workflow.md</div>")
    if h.get("floor_class_prose"):
        def _esc(t):
            return str(t).replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
        warn += ("<div class=warn>&#9888; <span class=smell>rejected floor_class keys</span> "
                 f"{len(h['floor_class_prose'])} row(s), mass routed to <code>{PROVENANCE_PROSE}</code> "
                 "and credited to NO real class: the curated field holds a SENTENCE, not a class key. "
                 "The fix is a measurement on the exclusive slot, never a rename: "
                 + ", ".join("%s (%s B) = <code>%s</code>"
                             % (_esc(_p["addr"]), format(_p["mass"], ","), _esc(_p["value"])[:70])
                             for _p in h["floor_class_prose"][:6]) + "</div>")
    behav = h["behavioral_mass_pct"]
    body = f"""
<h1>LEGO Racers 2 - coverage by byte-mass (floor & backend aware)</h1>
<div class=sub>HEADLINE universe = <b>LEDGER NON-VENDOR</b>: every <code>status.json</code> row that is
not VENDORED, massed at its measured <code>pc_size</code> -- <b>{lcd['rows']:,} rows / {lcd['mass']:,} B</b>.
<code>function_census.json</code> is DEMOTED to a size enumeration: its <code>size</code> is an
<b>entry-delta</b> (~1.58x true by its own note) and its 3,487-entry universe is 2,772 rows smaller than
the ledger, so <b>no census-based percentage is quoted anywhere on this page</b>. The byte/behavioral
cards divide by the <b>UNION/steering</b> universe (census entries UNION every ledger row start) and say
so: read % and rankings, not absolute bytes, and never compare a UNION figure with the LEDGER one.
<b>BYTE</b> = DONE (byte-identical). <b>FLOOR</b> = REIMPLEMENTED (behaviorally exact, not byte-identical
-- already as-good-as-it-gets, so excluded from "matchable remaining"). Steering tool, not an accuracy
grader.</div>

<div class=cards>
 <div class=card><div class=l>Coverage vs LEDGER NON-VENDOR</div>
   <div class=n>{lcd['buckets']['DONE']['pct_mass']:.2f}%</div>
   <div class=sub><b>HEADLINE.</b> {lcd['buckets']['DONE']['fns']:,} BYTE-DONE fns
     ({lcd['buckets']['DONE']['pct_rows']:.2f}% of {lcd['rows']:,} rows) / {lcd['buckets']['DONE']['mass']:,} B
     of {lcd['mass']:,} B ({lcd['buckets']['DONE']['pct_text']:.2f}% of .text). COVERED
     {lcd['buckets']['COVERED']['pct_mass']:.2f}% of mass; FRONTIER
     {lcd['buckets']['FRONTIER']['pct_mass']:.2f}% ({lcd['buckets']['FRONTIER']['fns']:,} rows) still open.</div></div>
 <div class=card><div class=l>Byte-matched by mass</div><div class=n>{h['byte_mass_pct']:.2f}%</div>
   <div class=bar><i style="width:{max(h['byte_mass_pct'],0.4):.2f}%"></i><i class=f style="width:{h['floor_mass']/h['total_mass']*100 if h['total_mass'] else 0:.2f}%"></i></div>
   <div class=sub>{h['byte_mass']:,} byte + {h['floor_mass']:,} floor / {h['total_mass']:,} approx-bytes of the UNION universe (green=byte, orange=floor)</div></div>
 <div class=card><div class=l>Byte-matched by count</div><div class=n>{h['byte_count_pct']:.1f}%</div>
   <div class=bar><i style="width:{h['byte_count_pct']:.1f}%"></i></div>
   <div class=sub>UNION universe: {h['byte_fns']:,} byte / {h['total_fns']:,} fns ({h['floor_fns']:,} floors) -- NOT the ledger denominator</div></div>
 <div class=card><div class=l>Behavioral by mass</div><div class=n>{behav:.2f}%</div>
   <div class=sub>byte + floor combined</div></div>
 <div class=card><div class=l>Matchable remaining</div><div class=n>{h['remaining_mass']:,}</div>
   <div class=sub>{h['remaining_fns']:,} untried fns (frontier; floors excluded)</div></div>
 <div class=card><div class=l>.text unowned, vendor excluded</div>
   <div class=n>{h['text_census']['big_gap_bytes']:,}</div>
   <div class=sub>{h['text_census']['big_gap_count']} gaps &gt;= 0x200 =
     {100.0*h['text_census']['big_gap_bytes']/h['text_census']['text_bytes']:.2f}% of .text.
     Counting vendored bytes as work it is
     {h['text_census_if_vendor_were_work']['big_gap_bytes']:,} B
     ({100.0*h['text_census_if_vendor_were_work']['big_gap_bytes']/h['text_census']['text_bytes']:.2f}%);
     {h['text_census']['owned_vendor_bytes']:,} B is rowed third-party code.</div></div>
 <div class=card><div class=l>Owned but unattributed</div><div class=n>{sp['unattributed_bytes']:,}</div>
   <div class=sub>of {sp['owned_bytes']:,} B owned ({sp['owned_pct_text']:.2f}% of .text):
     {sp['unattributed_rows']:,} rows attest an EXTENT but attribute no TU and name no target.
     Attributed {sp['attributed_bytes']:,} B ({sp['attributed_pct_text']:.2f}%).</div></div>
</div>
{warn}

<h2>Owned-by-rows split - attributed vs placeholder vs state</h2>
<div class=sub>The same {sp['owned_bytes']:,} owned bytes the headline reports, shown three ways. <b>The owned
total is unchanged</b> - this only says what kind of ownership it is. <b>Attributed</b> = the owner names a
class/TU. <b>Unattributed</b> = the owner is an <code>unattributed (...)</code> note or a bare bracket: a
verified extent that attributes no translation unit and names no target, i.e. bookkeeping rather than
translation progress. Each overlapping row is handed to ONE winner (strongest state first, then an attributed
owner), so every table below sums to {sp['owned_bytes']:,} B. Only <b>DONE</b>/<b>REIMPLEMENTED</b> bytes are
byte-match work. The full placeholder-owner list is in <code>coverage.json.owned_split.placeholder_owners</code>.</div>
<table id=ownedsplit><thead><tr><th>owner attribution</th><th>rows</th><th>owned bytes</th><th>% of .text</th></tr></thead><tbody></tbody></table>
<table id=ownedstate><thead><tr><th>state</th><th>rows</th><th>owned bytes</th><th>% of .text</th></tr></thead><tbody></tbody></table>
<table id=ownedflavor><thead><tr><th>placeholder flavor</th><th>owned bytes</th><th>% of .text</th></tr></thead><tbody></tbody></table>

<h2>Floor mass by class - where the stuck bytes are</h2>
<div class=sub>REIMPLEMENTED-only. High mass in one class = candidate for a toolchain/source-shape
investment (e.g. a backend fix). Class ONLY from the entry's curated <code>floor_class</code> field --
the keyword pass over prose is a labelled HINT only (count in
<code>headline.floor_class_hints</code>; the no-evidence ones print verbatim on the console run),
never a bucket, never summed.</div>
<table id=floors><thead><tr><th>floor class</th><th>fns</th><th>floor mass</th></tr></thead><tbody></tbody></table>

<h2>Backend distribution - covered mass per pinned backend</h2>
<table id=backends><thead><tr><th>backend</th><th>fns</th><th>covered mass</th></tr></thead><tbody></tbody></table>

<h2>Size buckets - byte vs floor vs remaining mass</h2>
<table id=buckets><thead><tr><th>bucket</th><th>byte fns</th><th>byte mass</th><th>floor fns</th><th>floor mass</th><th>remaining fns</th><th>remaining mass</th><th>% byte</th></tr></thead><tbody></tbody></table>

<h2>Per-TU - byte vs floor mass + pinned backend</h2>
<div class=sub>A <span class=smell>MIXED</span> backend means the TU's matched fns disagree -- a wrong-backend
bless smell. Pin it before mining more (tools/pin_backend.py).</div>
<table id=tu><thead><tr><th>TU / owner</th><th>fns</th><th>byte mass</th><th>floor mass</th><th>backend</th></tr></thead><tbody></tbody></table>

<h2>Unmatched worklist - top 40 by approx-mass (the frontier)</h2>
<div class=sub>Untried fns only (floors excluded -- they are already banked). Class tags from
census_size_note: red = trap (switch/float), green = plausibly byte-matchable, olive = mislabeled-tiny.</div>
<table id=work><thead><tr><th>addr</th><th>approx size</th><th>bucket</th><th>class</th></tr></thead><tbody></tbody></table>
"""
    doc = HEAD + body + SCRIPT.replace("__BLOB__", blob)
    atomic_write_text(os.path.join(OUT_DIR, "coverage.html"), doc)


if __name__ == "__main__":
    main()
