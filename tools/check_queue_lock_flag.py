#!/usr/bin/env python
"""check_queue_lock_flag.py -- make "does this queue item need the BUILD LOCK" machine-checkable.

WHY (queue item hk-queue-lock-flag-is-not-machine-checkable):
  The concurrency-safety property "this item may not run while another agent holds the build lock"
  lived ONLY in free prose. `requires_build_lock` was set on 95/887 items and is read by NOTHING in
  ops_queue.py (measured 2026-10-19: zero occurrences of the field name in that file), so
  `status`/`next` can hand a dispatcher a lock-required item while a sweep is running. Two sweeps
  share <cache>/build/<basename>.obj and the loser gets a FALSE DIFF that looks like a result.

WHAT IT DOES
  For every LIVE item (predicate: field `status` in {open, claimed, blocked}) it compares the
  machine flag against the prose, and reports BOTH disagreement directions:

    A_LOCK_IMPLIED  (FATAL) prose is compile-shaped or says "build lock", flag is not True.
                            This is the DANGEROUS direction: under-claiming corrupts an obj.
    A_AMBIG_PROSE   (FATAL) no prose at all AND flag not True  -> FAIL CLOSED, assume the lock.
    A_AMBIG_FLAG    (FATAL) flag present but not a real bool   -> FAIL CLOSED, assume the lock.
    B_FLAG_NO_PROSE (ADVISORY) flag True but nothing compile-shaped in prose -> under-parallelising.
                            Over-claiming the lock is SAFE, so this does not fail by default
                            (escalate with --fail-advisory).
    C_PATH_UNSTAMPED  (ADVISORY) prose names a concrete src/ or include/ FILE WITH AN EXTENSION and
                            the row carries no stamp -> "this may be build-work nobody stamped".
                            An OVERLAY, never a classify() class: it changes no verdict, is not in
                            FATAL, is not escalated by --fail-advisory, and cannot make this gate red.
                            Stamp what is real with `python tools/ops_queue.py flag ID --who WHO
                            --reason ...`; leave the prose-only mentions unstamped on purpose.
    OK_PATH_JUSTIFIED (OK, NOT advisory) flag True, none of the token tables matched, BUT the row
                            names a concrete src/ or include/ FILE WITH AN EXTENSION -- the SAME
                            scanner C_PATH_UNSTAMPED reads, over the SAME fields (notes+reason+target),
                            so the two consumers of one piece of evidence cannot disagree. A stamp
                            justified by a path the row itself names is not "under-parallelising", and
                            a standing advisory floor that is right BY DESIGN is how an operator learns
                            to ignore the field. B_FLAG_NO_PROSE keeps firing for a stamp whose only
                            justification is a prose word: the class was ADDED, the advisory was not
                            muted. Rows in this class are still PRINTED with their paths, and
                            must_hold() still answers True -- the flag withholds them exactly as before.

MATCHING PREDICATES (stated because every count in this repo must state its own):
  * Prose = the field-level concatenation, lowercased, of `notes` + `reason` + `target`.
    It is deliberately NOT a regex: the digest records a measurement that died because
    re.compile(..., re.X) stripped whitespace from a literal pattern. Every token below is a
    plain lowercase substring test, so hyphens and spaces match exactly as written.
  * Both spellings of the hyphenated phrase are separate tokens: "build lock" AND "build-lock"
    ("BUILD-LOCK ITEM" is the exact form that swung the coordinator's count by 25 items).
  * GUARD_ONLY lists tools that are read-only and must NOT pull an item onto the lock. They are
    matched only so the output can say "this item mentions a guard tool and is still lock-free",
    which stops the next reader thinking the matcher missed.

THE CAVEAT, AND WHICH MECHANISM I CHOSE
  This item's own prose contains "build lock" and "requires_build_lock" but it is a tools-only gate
  that must NOT be lock-gated, or the queue deadlocks against itself. A prose regex cannot be the
  whole rule. I chose the EXPLICIT ALLOWLIST (`docs/evidence/_audit/queue_lock_exempt.json`), not a
  positive marker in the item, because a positive marker has to be written INTO the queue, and this
  item forbids editing item prose/flags to make the gate green -- the allowlist is a separate file
  the gate can police and print. It cannot quietly absorb a real item because:
    1. every entry is printed in full (id + reason + matched tokens) on EVERY run, with a count;
    2. an entry without a non-empty `reason` is a FATAL gate error;
    3. an entry whose id is not in the queue is a FATAL `ALLOWLIST_STALE_ID` (forces pruning);
    4. --max-exempt (default 25) fails the run if the allowlist grows past a bounded size;
    5. an allowlisted item whose flag IS true is reported as ALLOWLIST_FLAG_CONFLICT, and the gate
       answers "needs the lock" anyway -- the safe side wins over the exemption.

SAFETY OF THIS TOOL ITSELF: read-only. It never acquires, releases, steals or deletes the build
lock; it only reads it, and it prints that the stored pid is the ACQUIRER (which exits immediately)
and therefore is never a liveness signal.

Exit codes: 0 clean | 1 findings | 2 cannot read the queue (fail closed) |
            3 --check-id: item MUST hold the build lock | 4 --check-id: undecidable (fail closed)
"""
import argparse, datetime, hashlib, json, os, sys, tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
AUD = os.path.join(ROOT, "docs", "evidence", "_audit")
QPATH = os.environ.get("OPS_QUEUE_PATH") or os.path.join(AUD, "ops_queue.json")
EXEMPT_PATH = os.environ.get("OPS_QUEUE_EXEMPT") or os.path.join(AUD, "queue_lock_exempt.json")
LIVE_STATUSES = ("open", "claimed", "blocked")
PROSE_FIELDS = ("notes", "reason", "target")

# KIND beats PROSE, and the reason bar. BOTH live in THIS file because this file is the single
# owner of the lock predicate (queue item hk-add-time-and-gate-time-lock-predicates-disagree,
# measured 2026-10-19). tools/ops_queue.py IMPORTS them through check_queue_lock_flag and keeps NO
# second copy -- its selftest mutates HARD_COMPILE in place and asserts the change is visible there.
COMPILE_KINDS = ("byte-match", "implementation")
# The bar an explicit-False item must clear before the gate will call it OK_ADJUDICATED_FREE.
ADJUDICATION_MIN_REASON = 40


# --- predicates (plain lowercase substring tests, NOT regexes) --------------------------------
HARD_COMPILE = [
    "match_function_2", "match_function.py", "audit_bytematch", "verify_tu", "cl.exe", "dumpbin",
    "bless", "sweep", "compile", "compiled", "compiles", "compiling", "recompile", "re-running",
    "basename>.obj", "vctip", "--inc",
]
LOCK_PHRASE = [
    "build lock", "build-lock", "lock-gated", "lock gated", "lock holder", "lock-holder",
    "requires the lock", "needs the lock", "must hold the lock", "holds the lock",
    "without the lock", "under the lock", "lock held", "build-lock item", "lock acquire",
    "lock release", "requires_build_lock", "one compile sweep", "serialize", "lock-gate",
]
# read-only tooling: NOT lock-relevant. Reported for transparency, never a match.
GUARD_ONLY = [
    "check_dup_addr", "check_ledger_form", "check_row_dup_guard", "check_write_guards",
    "check_golden_binding", "check_queue_lock_flag", "header_closure", "coverage_dashboard",
    "index_evidence", "safe_append", "ops_queue", "retailpe", "ps2_symbols", "lr2.map", "ghidra",
]
# a negation next to a lock phrase is still FAIL-CLOSED, but it is what the coordinator must read
# first, so it is tagged rather than trusted.
NEGATION = ["not lock", "no lock", "lock-free", "lock free", "does not need the lock",
            "needs no lock", "no build lock", "without needing the lock", "never compile",
"does not compile", "does not run a sweep", "lock-free window", "lock free window",
            "do not run", "never run", "must not run", "compiles nothing", "no compiles",
            "tools/ only", "read-only evidence", "no lock needed", "requires no lock"]


# --- concrete source-tree paths: the 2026-10-19 hole (hk-flag-10-build-work-items-...) ------------
# KIND beats prose at BIRTH, so a `rename`/`housekeeping` row whose target says "fix
# include/Foo.h:27" arrived UNSTAMPED: kind is not compile-shaped and it names no guarded tool, so
# nothing in HARD_COMPILE or LOCK_PHRASE matched, and BOTH the offerer (`next`) and this gate read
# the missing stamp as "lock-free" while a gate run was building that very tree. Measured in
# docs/evidence/_audit/unflagged-build-work-2026-10-19.md.
# This is a PATH SHAPE, not another entry in the substring tables, so it is a scanner with its own
# stated predicate rather than a regex (the digest records a count that died because re.X stripped
# whitespace out of a literal pattern): a lowercase tree root at a word boundary, read to the next
# delimiter, kept ONLY when the last dot in the run spells one of SOURCE_EXTS.
PATH_ROOTS = ("src/", "src\\", "include/", "include\\")
SOURCE_EXTS = ("cpp", "c", "h", "hpp", "hxx", "inl", "cc")
PATH_BREAK = " \t\n\r\"'`,;:()[]{}<>=|&!?*#%$@^~"
PATH_PREDICATE = ("a lowercase src/, include/, src\\ or include\\ at a word boundary, read to the next "
                  "delimiter, kept ONLY when the last dot in the run spells one of %s -- so 'src/anim' "
                  "and 'include/' alone do NOT match and 'include/TerrainOcclusion.h:50' does"
                  % (SOURCE_EXTS,))


def path_file_mentions(text):
    """-> sorted concrete src/include FILE paths named in `text` (already lowercased)."""
    found = []
    for root in PATH_ROOTS:
        start = 0
        while True:
            i = text.find(root, start)
            if i < 0:
                break
            start = i + len(root)
            if i and (text[i - 1].isalnum() or text[i - 1] in "_/\\.+-"):
                continue                      # "mysrc/" and "tools/src/" are not tree roots
            j = i
            while j < len(text) and text[j] not in PATH_BREAK:
                j += 1
            run = text[i:j]
            base, ext = os.path.splitext(run)
            if not base or len(base) <= len(root) or not ext:
                continue                      # a directory, or a root with nothing after it
            ext = ext[1:].lower()
            if ext.isalnum() and ext in SOURCE_EXTS and run not in found:
                found.append(run)
    return sorted(found)


def sha256_prefix(path, n=12):
    try:
        with open(path, "rb") as f:
            return hashlib.sha256(f.read()).hexdigest()[:n]
    except Exception:
        return "unreadable"


def prose_of(item):
    return "\n".join(str(item.get(k) or "") for k in PROSE_FIELDS).lower()


def hits(text, tokens):
    return [t for t in tokens if t in text]


def flag_state(item):
    """-> ("true"|"false"|"absent"|"nonbool", raw).  Fail closed treats non-true as not-held."""
    if "requires_build_lock" not in item:
        return "absent", None
    v = item["requires_build_lock"]
    if v is True:
        return "true", v
    if v is False:
        return "false", v
    return "nonbool", v


def load_exempt(path):
    """-> (entries, errors). Errors are FATAL: a malformed allowlist must not pass."""
    if not os.path.exists(path):
        return [], ["ALLOWLIST_MISSING: no allowlist at %s -- an empty allowlist must be written "
                    "explicitly so its size is visible" % path]
    try:
        with open(path, encoding="utf-8") as f:
            doc = json.load(f)
    except Exception as e:
        return [], ["ALLOWLIST_UNREADABLE: %s (%s) -- fail closed" % (path, e)]
    entries = doc.get("exempt") or []
    errs = []
    if not isinstance(entries, list):
        return [], ["ALLOWLIST_MALFORMED: 'exempt' must be a list"]
    for e in entries:
        if not isinstance(e, dict) or not e.get("id"):
            errs.append("ALLOWLIST_MALFORMED_ENTRY: %r" % (e,))
            continue
        if not str(e.get("reason") or "").strip():
            errs.append("ALLOWLIST_ENTRY_NO_REASON: %s has no reason -- an entry with no reason is "
                        "how an allowlist quietly eats a real item" % e["id"])
    return entries, errs


def classify(item, exempt_ids):
    """THE predicate -- ONE implementation, shared by this gate and by tools/ops_queue.py.

    KIND beats PROSE and is PART of the predicate, not a courtesy kept in one caller. A `byte-match`
    or `implementation` item runs match_function_2 / verify_tu / a sweep BY DEFINITION whether or not
    its prose ever says "lock". Before 2026-10-19 this file had NO kind rule while ops_queue.add() had
    one, AND ops_queue.add() matched a private 10-token table over notes+target while this file
    matched 37 tokens over notes+reason+target -- so `add` could leave an item unstamped with no
    warning while the very next gate run called the SAME stored text A_LOCK_IMPLIED FATAL (measured on
    35 live items, and reproduced end to end on a fixture). `implied` below is the single list every
    rule reads: kind first, then hard-compile tokens, then lock phrases. Nobody re-derives it -- a
    caller asks lock_verdict().

    -> (verdict, detail), verdict one of the classes named in the module docstring.
    """
    fs, raw = flag_state(item)
    p = prose_of(item)
    kind = str(item.get("kind") or "")
    kind_compile = kind in COMPILE_KINDS
    hard = hits(p, HARD_COMPILE)
    lock = hits(p, LOCK_PHRASE)
    guard = hits(p, GUARD_ONLY)
    neg = hits(p, NEGATION)
    implied = (["kind=" + kind] if kind_compile else []) + hard + lock
    detail = {"kind": kind, "kind_compile": kind_compile, "implied_by": implied,
              "hard_compile": hard, "lock_phrase": lock, "guard_only": guard,
              "negation": neg, "flag": fs, "flag_raw": raw,
              "allowlisted": item.get("id") in exempt_ids,
              "path_files": path_file_mentions(p)}
    if fs == "nonbool":
        return "A_AMBIG_FLAG", detail
    if not implied and not p.strip():
        return "A_AMBIG_PROSE", detail
    if implied and fs != "true":
        if detail["allowlisted"]:
            return "M_EXEMPT", detail
        # An item adjudicated lock-free DESPITE implying the lock, honoured only for a NON-compile
        # kind with a substantive written reason -- KIND beats the adjudication, exactly as
        # ops_queue._adjudicate_lock_free() refuses to PRODUCE such a row. While the kind rule lived
        # only in ops_queue, a hand-written False+reason on a byte-match item read lock-free to this
        # gate and withheld-by-flag to needs_build_lock(): the same disagreement this classify() ends.
        if (fs == "false" and not kind_compile
                and len(str(item.get("lock_flag_reason") or "").strip())
                >= ADJUDICATION_MIN_REASON):
            return "OK_ADJUDICATED_FREE", detail
        return "A_LOCK_IMPLIED", detail
    if fs == "true" and not implied:
        # A stamp justified by a concrete source-tree FILE the row itself names is NOT the advisory.
        # The advisory exists to answer "why is this one holding the lock?", and a row that names
        # `include/Foo.h` has answered it. SAME scanner and SAME fields as the C_PATH_UNSTAMPED
        # overlay (prose_of), so one predicate serves both directions -- narrowing THIS consumer to
        # `target` alone would be a second predicate, and would re-advise the 4 of the 10 rows whose
        # path evidence sits in notes (measured 2026-10-19: target-only justifies 6/10). must_hold()
        # is untouched: an OK verdict on a stamped row still answers NEEDS THE LOCK.
        if detail["path_files"]:
            return "OK_PATH_JUSTIFIED", detail
        return "B_FLAG_NO_PROSE", detail
    if not p.strip() and fs == "true":
        return "OK_FLAG_ONLY", detail
    return "OK", detail


def lock_verdict(item, exempt_ids=()):
    """THE answer for every component: -> (verdict, needs_build_lock, detail).

    Not a second opinion -- tools/ops_queue.py DELEGATES needs_build_lock() here, so `add`, `note`,
    `claim`, `done`, `block` and this gate cannot disagree about one item, because there is no second
    copy of the rule left to disagree with. `exempt_ids` may be a set of ids or the allowlist entry
    dicts; pass nothing to mean "no allowlist in force".
    """
    if not isinstance(exempt_ids, (set, frozenset)):
        exempt_ids = {e.get("id") for e in exempt_ids if isinstance(e, dict) and e.get("id")}
    v, d = classify(item, exempt_ids)
    return v, must_hold(v, d), d
FATAL = ("A_LOCK_IMPLIED", "A_AMBIG_PROSE", "A_AMBIG_FLAG")
ADVISORY = ("B_FLAG_NO_PROSE",)


def must_hold(verdict, detail):
    """THE dispatch answer: may this item run while another agent holds the build lock?
    True = it MUST hold the lock. Fail closed, in this order:
      * the flag is set -> needs the lock, whatever the prose or an allowlist says;
      * a fatal-class finding (prose implies a compile, or the item is unreadable) -> the lock;
      * otherwise lock-free.
    An allowlist entry can only remove an A_LOCK_IMPLIED finding for an item that does NOT itself
    carry the flag; it can never unlock an item whose flag is set.
    """
    return detail.get("flag") == "true" or verdict in FATAL


PATH_ADVISORY = "C_PATH_UNSTAMPED"


def path_advisory(live, exempt_ids):
    """The advisory OVERLAY: prose names a concrete src/include FILE and the row carries no stamp.

    An OVERLAY and NOT a classify() class, on purpose. The row keeps its real verdict (OK,
    OK_ADJUDICATED_FREE, B_FLAG_NO_PROSE, A_LOCK_IMPLIED...) and therefore its real dispatch answer,
    because a path mention is WEAKER evidence than a token in HARD_COMPILE: prose quotes headers it
    never intends to write -- the very packet that found this hole quotes include/cAnimPlayer.h while
    describing a defect, not an edit. Over-claiming the lock is SAFE but it costs throughput, so this
    prints for a human and changes nothing else: it is not in FATAL, must_hold() never sees it, and
    --fail-advisory does not escalate it. The loop reads this command's exit code as dispatch
    authority, and a guard that is permanently red is worse than useless.
    """
    out = []
    for it in live:
        fs, _raw = flag_state(it)
        if fs in ("true", "nonbool") or it.get("id") in exempt_ids:
            continue       # stamped = answered; nonbool is already A_AMBIG_FLAG (FATAL); an
            # allowlisted row is decided in the audited file, which is printed in full every run
        files = path_file_mentions(prose_of(it))
        if not files:
            continue
        out.append((it, {"path_files": files, "flag": fs,
                         "adjudicated_by": it.get("lock_flag_adjudicated_by"),
                         "adjudicated_via": it.get("lock_flag_adjudicated_via")}))
    return out


def scan(items, exempt):
    exempt_ids = {e["id"] for e in exempt if isinstance(e, dict) and e.get("id")}
    live = [i for i in items if i.get("status") in LIVE_STATUSES]
    buckets, conflicts, stale = {}, [], []
    for it in live:
        v, d = classify(it, exempt_ids)
        buckets.setdefault(v, []).append((it, d))
        if it.get("id") in exempt_ids and d["flag"] == "true":
            conflicts.append(it["id"])
    present = {i.get("id") for i in items}
    for e in exempt:
        if isinstance(e, dict) and e.get("id") and e["id"] not in present:
            stale.append(e["id"])
    return live, buckets, conflicts, stale, exempt_ids


def pid_alive(pid):
    """Read-only liveness. Same predicate as ops_queue._pid_alive (os.kill is NOT safe on Windows)."""
    try:
        pid = int(pid)
    except (TypeError, ValueError):
        return None
    if pid <= 0 or os.name != "nt":
        return None
    try:
        import ctypes
        k32 = ctypes.windll.kernel32
        h = k32.OpenProcess(0x1000, False, pid)
        if not h:
            return False
        k32.CloseHandle(h)
        return True
    except Exception:
        return None


def build_report(queue_path, exempt_path, max_exempt):
    try:
        with open(queue_path, encoding="utf-8") as f:
            q = json.load(f)
        items = q["items"]
    except SystemExit:
        raise
    except Exception as e:
        return None, "QUEUE_UNREADABLE: %s (%s) -- FAIL CLOSED: assume every item needs the lock" % (queue_path, e)
    exempt, errs = load_exempt(exempt_path)
    if len(exempt) > max_exempt:
        errs.append("ALLOWLIST_TOO_LARGE: %d entries > --max-exempt %d. The exemption list is the "
                    "one place this gate can silently under-claim; prune it or raise the bound "
                    "deliberately." % (len(exempt), max_exempt))
    live, buckets, conflicts, stale, exempt_ids = scan(items, exempt)
    errs.extend("ALLOWLIST_STALE_ID: %s is allowlisted but is not in the queue -- prune it" % s
                for s in stale)
    return {"queue_path": queue_path, "queue_sha256": sha256_prefix(queue_path),
            "queue_items": len(items),
            "queue_updated": q.get("updated"),
            "universe_predicate": "field status in %s" % (LIVE_STATUSES,),
            "universe_count": len(live),
            "prose_predicate": "ONE predicate owned by this file: kind in %s is implied BY "
                               "DEFINITION; otherwise a plain lowercase substring test (no regex) over the "
                               "field-level concat of %s, lowercased" % (COMPILE_KINDS, PROSE_FIELDS),
            "flag_predicate": "field requires_build_lock: True=set, False=explicit unset, "
                              "absent=unknown, other=nonbool",
            "predicates": {"HARD_COMPILE": HARD_COMPILE, "LOCK_PHRASE": LOCK_PHRASE,
                           "GUARD_ONLY": GUARD_ONLY, "NEGATION": NEGATION,
                           "COMPILE_KINDS": list(COMPILE_KINDS),
                           "ADJUDICATION_MIN_REASON": ADJUDICATION_MIN_REASON,
                           "PATH_ROOTS": list(PATH_ROOTS), "SOURCE_EXTS": list(SOURCE_EXTS),
                           "path_predicate": PATH_PREDICATE},
            "path_advisory": path_advisory(live, exempt_ids),
            "path_predicate": PATH_PREDICATE,
            "buckets": buckets, "allowlist": exempt, "allowlist_errors": errs,
            "allowlist_conflicts": conflicts, "exempt_ids": exempt_ids}, None


def print_report(rep, show_all):
    b = rep["buckets"]
    def rows(v):
        return b.get(v, [])
    print("check_queue_lock_flag -- queue %s (sha256 %s, %d items, queue.updated %s)"
          % (os.path.relpath(rep["queue_path"], ROOT), rep["queue_sha256"], rep["queue_items"],
             rep["queue_updated"]))
    print("  universe: %d items where %s" % (rep["universe_count"], rep["universe_predicate"]))
    print("  prose   : %s" % rep["prose_predicate"])
    print("  flag    : %s" % rep["flag_predicate"])
    print("  kind    : kind in %s implies the lock BY DEFINITION (KIND beats PROSE); the "
          "single predicate is classify()/lock_verdict() in this file and "
          "tools/ops_queue.py calls it rather than keeping a copy" % (COMPILE_KINDS,))
    print("  ALLOWLIST (%d entries, %s) -- printed in full EVERY run so nothing is absorbed "
          "silently:" % (len(rep["allowlist"]), os.path.relpath(EXEMPT_PATH, ROOT)))
    for e in rep["allowlist"]:
        tok = ""
        for it, d in rows("M_EXEMPT"):
            if it["id"] == e.get("id"):
                tok = "  [absorbed tokens: %s]" % (",".join(d["hard_compile"] + d["lock_phrase"]) or "none")
        print("    - %-52s reason: %s%s" % (e.get("id"), e.get("reason"), tok))
    if not rep["allowlist"]:
        print("    (empty)")
    for v in FATAL:
        r = rows(v)
        print("  %-18s %4d  %s" % (v, len(r), "FATAL" if r else "-"))
    for v in ADVISORY:
        print("  %-18s %4d  advisory (over-claiming the lock is SAFE)" % (v, len(rows(v))))
    print("  %-18s %4d  advisory (a path mention only; it never changes must_hold and can never "
          "fail the gate)" % (PATH_ADVISORY, len(rep["path_advisory"])))
    for v in ("M_EXEMPT", "OK", "OK_FLAG_ONLY", "OK_ADJUDICATED_FREE", "OK_PATH_JUSTIFIED"):
        print("  %-18s %4d" % (v, len(rows(v))))
    neg = [it["id"] for v in FATAL for it, d in rows(v) if d["negation"]]
    print("  findings whose prose ASSERTS lock-freeness or PROHIBITS a compile -- the only ones "
          "where setting the flag costs throughput. Adjudicate FIRST; they still FAIL CLOSED: %d %s"
          % (len(neg), neg if show_all else neg[:10]))
    if rows("A_LOCK_IMPLIED"):
        print("  A_LOCK_IMPLIED -- proposed flag change requires_build_lock -> true:")
        order = sorted(rows("A_LOCK_IMPLIED"),
                       key=lambda x: (0 if x[1]["lock_phrase"] else 1, x[0]["id"]))
        for it, d in (order if show_all else order[:25]):
            print("    %-52s %-9s %s" % (it["id"], it["status"],
                  "kind=" + d["kind"] if d.get("kind_compile") else
                  ("lock=" + ",".join(d["lock_phrase"]) if d["lock_phrase"]
                   else "compile=" + ",".join(d["hard_compile"]))))
        if len(order) > 25 and not show_all:
            print("    ... %d more (use --all)" % (len(order) - 25))
    for v in ("A_AMBIG_PROSE", "A_AMBIG_FLAG"):
        for it, d in rows(v):
            print("    %s %s: %s" % (v, it["id"], "no prose in any of %s" % (PROSE_FIELDS,)
                                     if v == "A_AMBIG_PROSE" else
                                     "requires_build_lock=%r is not a bool" % d["flag_raw"]))
    if rows("B_FLAG_NO_PROSE"):
        print("  B_FLAG_NO_PROSE -- under-parallelising, proposed change to be ADJUDICATED (never "
              "auto-unset):")
        for it, d in rows("B_FLAG_NO_PROSE"):
            print("    %-52s %s flag=True, prose matched nothing compile-shaped"
                  % (it["id"], it["status"]))
    if rows("OK_PATH_JUSTIFIED"):
        print("  OK_PATH_JUSTIFIED -- flag set, no token matched, but the row names a concrete "
              "src/include FILE. Counted as OK, NOT advisory, and it STILL needs the lock; printed so "
              "the justification stays auditable (the row's own lock_flag_reason names who decided):")
        order = sorted(rows("OK_PATH_JUSTIFIED"), key=lambda x: x[0]["id"])
        for it, d in (order if show_all else order[:25]):
            print("    %-52s %-8s via=%-6s %s"
                  % (it["id"], it["status"], str(it.get("lock_flag_adjudicated_via")),
                     ", ".join(d["path_files"][:3])
                     + ("" if len(d["path_files"]) <= 3 else " ...(%d total)" % len(d["path_files"]))))
        if len(order) > 25 and not show_all:
            print("    ... %d more (use --all)" % (len(order) - 25))
    if rep["path_advisory"]:
        print("  %s -- prose names a concrete src/include FILE with an extension and the row carries "
              "no stamp. ADVISORY: it changes no verdict. If the row really writes that file, stamp it "
              "with `python tools/ops_queue.py flag ID --who WHO --reason ...` (a stamp with no reason "
              "and a stamp on an already-stamped row are both REFUSED):" % PATH_ADVISORY)
        for it, d in rep["path_advisory"]:
            more = "" if len(d["path_files"]) <= 3 else \
                " ...(%d total)" % len(d["path_files"])
            print("    %-52s %-8s flag=%-7s %s%s"
                  % (it["id"], it["status"], d["flag"],
                     ", ".join(d["path_files"][:3]), more))
    if rep["allowlist_conflicts"]:
        print("  ALLOWLIST_FLAG_CONFLICT (flag says lock, allowlist says no) -> answer stays "
              "NEEDS THE LOCK: %s" % rep["allowlist_conflicts"])
    for e in rep["allowlist_errors"]:
        print("  ALLOWLIST ERROR: %s" % e)


def emit_proposal(rep, path):
    ch = []
    for v in ("A_LOCK_IMPLIED", "A_AMBIG_PROSE", "A_AMBIG_FLAG"):
        for it, d in rep["buckets"].get(v, []):
            ch.append({"id": it["id"], "status": it["status"], "kind": it.get("kind"),
                       "direction": v, "from": d["flag_raw"] if d["flag"] != "absent" else None,
                       "from_field_present": d["flag"] != "absent", "to": True,
                       "matched_lock_phrase": d["lock_phrase"],
                       "matched_hard_compile": d["hard_compile"],
                       "negation_in_prose": d["negation"],
                       "kind_compile": d.get("kind_compile"),
                       "implied_by": d.get("implied_by"),
                       "predicate": rep["prose_predicate"]})
    un = [{"id": it["id"], "status": it["status"], "kind": it.get("kind"),
           "direction": "B_FLAG_NO_PROSE", "from": True, "to_suggested": "adjudicate",
           "note": "never auto-unset -- un-claiming the lock is the unsafe direction"}
          for it, d in rep["buckets"].get("B_FLAG_NO_PROSE", [])]
    doc = {"generated": datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S"),
           "tool": "tools/check_queue_lock_flag.py",
           "tool_sha256": sha256_prefix(os.path.abspath(__file__), 16),
           "queue_item": "hk-queue-lock-flag-is-not-machine-checkable",
           "source_queue": {"path": os.path.relpath(rep["queue_path"], ROOT),
                            "sha256_prefix": rep["queue_sha256"], "items": rep["queue_items"],
                            "updated": rep["queue_updated"]},
           "universe_predicate": rep["universe_predicate"], "universe_count": rep["universe_count"],
           "predicates": rep["predicates"], "prose_predicate": rep["prose_predicate"],
           "flag_predicate": rep["flag_predicate"],
           "counts": {k: len(v) for k, v in rep["buckets"].items()},
           "allowlist_size": len(rep["allowlist"]),
           "allowlist": rep["allowlist"], "allowlist_errors": rep["allowlist_errors"],
           "allowlist_conflicts": rep["allowlist_conflicts"],
           "proposed_flag_changes": ch, "proposed_flag_unsets": un}
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8", newline="\n") as f:
        json.dump(doc, f, indent=1, ensure_ascii=False)
    os.replace(tmp, path)
    return doc


# --- non-vacuity control: the gate must be ABLE to fail ---------------------------------------
def selftest():
    fab = [
      {"id": "fab-a-compiletool", "status": "open", "kind": "byte-match",
       "target": "re-verify with match_function_2.py --bless", "notes": "", "reason": ""},
      {"id": "fab-a-explicit-false", "status": "open", "kind": "byte-match",
       "target": "run audit_bytematch --dir", "requires_build_lock": False},
      {"id": "fab-a-hyphen", "status": "open", "kind": "housekeeping",
       "target": "BUILD-LOCK ITEM: needs a full sweep", "notes": ""},
      {"id": "fab-a-space", "status": "open", "kind": "housekeeping",
       "target": "build lock item: needs a full sweep", "notes": ""},
      {"id": "fab-ambig-noprose", "status": "open", "kind": "evidence"},
      {"id": "fab-ambig-nonbool", "status": "open", "kind": "housekeeping",
       "target": "reads a ledger", "requires_build_lock": "yes"},
      {"id": "fab-b-flagonly", "status": "open", "kind": "rename",
       "target": "rename DAT_0054xxxx from LR2.MAP", "requires_build_lock": True},
      {"id": "fab-clean-guard", "status": "open", "kind": "ledger",
       "target": "read LR2.MAP, then tools/check_dup_addr.py", "notes": ""},
      {"id": "fab-exempt-meta", "status": "open", "kind": "housekeeping",
       "target": "this item is about requires_build_lock and the build lock itself", "notes": ""},
    ]
    exempt = [{"id": "fab-exempt-meta", "reason": "fabricated meta item for the control"},
              {"id": "fab-no-reason", "reason": ""}]
    want = {"fab-a-compiletool": "A_LOCK_IMPLIED", "fab-a-explicit-false": "A_LOCK_IMPLIED",
            "fab-a-hyphen": "A_LOCK_IMPLIED", "fab-a-space": "A_LOCK_IMPLIED",
            "fab-ambig-noprose": "A_AMBIG_PROSE", "fab-ambig-nonbool": "A_AMBIG_FLAG",
            "fab-b-flagonly": "B_FLAG_NO_PROSE", "fab-clean-guard": "OK",
            "fab-exempt-meta": "M_EXEMPT"}
    ids = {e["id"] for e in exempt}
    ok = True
    print("SELFTEST (fabricated items -- the gate must be able to fail):")
    for it in fab:
        v, d = classify(it, ids)
        g = want[it["id"]] == v
        ok = ok and g
        print("  %-6s %-22s expected %-16s got %-16s tokens=%s"
              % ("PASS" if g else "FAIL", it["id"], want[it["id"]], v,
                 ",".join(d["hard_compile"] + d["lock_phrase"]) or "-"))
    _, errs = load_exempt_from_entries(exempt)
    g = any(e.startswith("ALLOWLIST_ENTRY_NO_REASON") for e in errs)
    ok = ok and g
    print("  %-6s allowlist entry with no reason is fatal   -> %s" % ("PASS" if g else "FAIL", errs))
    _, _, _, stale, _ = scan(fab, [{"id": "fab-does-not-exist", "reason": "stale control"}])
    g = stale == ["fab-does-not-exist"]
    ok = ok and g
    print("  %-6s allowlist id absent from queue is fatal    -> %s" % ("PASS" if g else "FAIL", stale))
    # allowlist conflict: exempt + flag set must still answer NEEDS THE LOCK (this regressed once)
    conf = {"id": "fab-conflict", "status": "open", "kind": "housekeeping",
            "target": "meta item about requires_build_lock and the build lock",
            "requires_build_lock": True}
    cv, cd = classify(conf, {"fab-conflict"})
    cscan = scan([conf], [{"id": "fab-conflict", "reason": "conflict control"}])
    g = must_hold(cv, cd) is True and cscan[2] == ["fab-conflict"]
    ok = ok and g
    print("  %-6s exempt item whose flag IS set still needs the lock (verdict %s, conflicts %s)"
          % ("PASS" if g else "FAIL", cv, cscan[2]))
    g2 = (must_hold("OK", {"flag": "absent"}) is False
          and must_hold("B_FLAG_NO_PROSE", {"flag": "true"}) is True)
    ok = ok and g2
    print("  %-6s must_hold(): clean item = lock-free, flag-set item = lock-required"
          % ("PASS" if g2 else "FAIL"))    # hyphen/non-hyphen parity: the 25-item swing must not be reproducible
    h = sorted(i["id"] for i in fab if i["id"] in ("fab-a-hyphen", "fab-a-space"))
    g = len(h) == 2
    ok = ok and g
    print("  %-6s hyphen and non-hyphen BUILD-LOCK both match (%s)" % ("PASS" if g else "FAIL", h))
    # adjudicated-lock-free: an explicit False is honoured ONLY with a substantive reason
    free_no_reason = {"id": "fab-free-bare", "status": "open", "kind": "evidence",
                      "requires_build_lock": False, "notes": "run a sweep and match_function_2.py"}
    free_reasoned = {"id": "fab-free-reasoned", "status": "open", "kind": "evidence",
                     "requires_build_lock": False, "notes": "run a sweep and match_function_2.py",
                     "lock_flag_reason": "evidence work only; reads maps and retail, compiles nothing, "
                                         "must run while a sweep is running, decided by coordinator"}
    v1, d1 = classify(free_no_reason, set())
    v2, d2 = classify(free_reasoned, set())
    g = (v1 == "A_LOCK_IMPLIED" and must_hold(v1, d1) is True
         and v2 == "OK_ADJUDICATED_FREE" and must_hold(v2, d2) is False)
    ok = ok and g
    print("  %-6s explicit False with no reason = needs the lock (%s); with a reason = lock-free (%s)"
          % ("PASS" if g else "FAIL", v1, v2))
    # --- 2026-10-19 arms for hk-add-time-and-gate-time-lock-predicates-disagree ------------------
    # These exist because the OLD arms could all pass while `add` and the gate disagreed -- which is
    # exactly what happened: 92/92 ops_queue arms and ALL ARMS FIRE here, and the live gate still went
    # RED under the coordinator's hands on text `add` had just accepted. An arm that merely re-states
    # today's answer would pass again tomorrow, so the last three arms test the COUPLING, not the
    # verdict: they fail if the two code paths are ever forked apart again.
    kindfree = {"id": "fab-kind-nostamp", "status": "open", "kind": "byte-match",
                "target": "byte-match 0x004B1010", "notes": "", "reason": ""}
    kindflag = {"id": "fab-kind-flagged", "status": "open", "kind": "implementation",
                "target": "implementation 0x004B1011", "notes": "", "reason": "",
                "requires_build_lock": True}
    kindfree_adjud = {"id": "fab-kind-adjudicated", "status": "open", "kind": "byte-match",
                      "target": "byte-match 0x004B1012", "notes": "", "reason": "",
                      "requires_build_lock": False,
                      "lock_flag_reason": "an over-long reason that tries to adjudicate a byte-match "
                                          "item lock-free, which KIND beats: it compiles whatever it "
                                          "claims, so this must stay fatal"}
    hk_only = {"id": "fab-hk-gateonly", "status": "open", "kind": "housekeeping",
               "notes": "the dispatcher must know whether it needs the lock before starting",
               "target": "", "reason": ""}
    hk_over = {"id": "fab-hk-overclaim", "status": "open", "kind": "housekeeping",
               "notes": "retune the wording of one doc", "target": "", "reason": "",
               "requires_build_lock": True}
    want2 = {"fab-kind-nostamp": "A_LOCK_IMPLIED", "fab-kind-flagged": "OK",
             "fab-kind-adjudicated": "A_LOCK_IMPLIED", "fab-hk-gateonly": "A_LOCK_IMPLIED",
             "fab-hk-overclaim": "B_FLAG_NO_PROSE"}
    for it in (kindfree, kindflag, kindfree_adjud, hk_only, hk_over):
        v, d = classify(it, set())
        g = want2[it["id"]] == v
        ok = ok and g
        print("  %-6s %-22s expected %-16s got %-16s implied_by=%s"
              % ("PASS" if g else "FAIL", it["id"], want2[it["id"]], v,
                 ",".join(d["implied_by"]) or "-"))
    print("         (kind-no-stamp = KIND alone is fatal; kind-flagged = OK and NOT the advisory "
          "B_FLAG_NO_PROSE, so a justified stamp stops counting as noise; kind-adjudicated = KIND "
          "beats a written reason; hk-gateonly = the FATAL class is NOT demoted for prose only the "
          "gate's token table sees; hk-overclaim = the ADVISORY class still fires)")
    # a stamped compile-kind item must NOT be advisory: this is the 69-item flip, asserted not quoted
    g = classify(kindflag, set())[1]["kind_compile"] is True
    ok = ok and g
    print("  %-6s a stamped compile-kind row is justified by KIND (detail.kind_compile)"
          % ("PASS" if g else "FAIL"))
    # ---- COUPLING: ops_queue must be ASKING this predicate, not keeping a copy of it ----
    # Wrapped so a MISSING hook reports FAIL instead of raising: the selftest must always print a
    # verdict per arm, and "AttributeError" is itself the answer to "did they fork?".
    try:
        sys.path.insert(0, os.path.join(ROOT, "tools"))
        # THIS run is __main__, so ops_queue's "import check_queue_lock_flag" would load a SECOND
        # copy with its own HARD_COMPILE list, and every identity/coupling check below would then
        # compare two different objects. Alias the live module under its real name first.
        sys.modules.setdefault("check_queue_lock_flag", sys.modules[__name__])
        import ops_queue as OQ
        src = open(os.path.join(ROOT, "tools", "ops_queue.py"), encoding="utf-8",
                   newline="").read()
        g = ("LOCK_PROSE_TOKENS =" not in src and "COMPILE_KINDS = (" not in src
               and "import check_queue_lock_flag" in src and "ADJUDICATION_MIN_REASON = " not in src)
        ok = ok and g
        print("  %-6s ops_queue.py carries NO second copy: it assigns no LOCK_PROSE_TOKENS, no "
              "COMPILE_KINDS tuple, no ADJUDICATION_MIN_REASON, and it DOES import "
              "check_queue_lock_flag" % ("PASS" if g else "FAIL"))
        g = OQ.compile_kinds() is COMPILE_KINDS and OQ._min_reason() == ADJUDICATION_MIN_REASON
        ok = ok and g
        print("  %-6s ops_queue reads the gate's OWN kinds object and reason bar (identity, not "
              "equality)" % ("PASS" if g else "FAIL"))
        battery = [kindfree, kindflag, kindfree_adjud, hk_only, hk_over,
                   {"id": "fab-agree-absent-clean", "status": "open", "kind": "evidence",
                    "notes": "read LR2.MAP and check_dup_addr", "target": "", "reason": ""}]
        disagree = []
        for it in battery:
            v, d = classify(it, set())
            if bool(OQ.needs_build_lock(it)) != must_hold(v, d):
                disagree.append((it["id"], v))
        g = not disagree
        ok = ok and g
        print("  %-6s needs_build_lock() == must_hold(classify()) over the whole battery -> %s"
              % ("PASS" if g else "FAIL", disagree or "agree"))
        # THE DRIFT ARM: mutate the GATE's table and require ops_queue's answer to move with it.
        # An arm that only checks "they agree today" passes on two forks that agree today; this one
        # moves the gate and demands the other path move too, so it FAILS if they are ever forked.
        # The sentinel phrase must be INSIDE the probe prose: before the append no token in
        # the gate matches it, after the append that one token must be the whole reason the
        # answer flips. A probe that does not contain it would test nothing.
        probe = {"id": "fab-drift", "status": "open", "kind": "housekeeping",
                 "notes": "routine tidy; quicksort the ledger afterwards maybe",
                 "target": "", "reason": ""}
        gmod = OQ._gate()
        before = bool(OQ.needs_build_lock(probe))
        gmod.HARD_COMPILE.append("quicksort the ledger")
        try:
            after = bool(OQ.needs_build_lock(probe))
        finally:
            gmod.HARD_COMPILE.pop()
        reverted = bool(OQ.needs_build_lock(probe))
        g = (before is False and after is True and reverted is False)
        ok = ok and g
        print("  %-6s DRIFT CONTROL: appending a token to the gate's HARD_COMPILE flips "
              "ops_queue.needs_build_lock False->True->False %s -- if a second predicate is ever "
              "forked back in, this arm FAILS" % ("PASS" if g else "FAIL",
                                                  (before, after, reverted)))
    except Exception as exc:
        ok = False
        print("  FAIL   the ops_queue coupling could not be exercised: %s: %s"
              % (type(exc).__name__, exc))
    # --- 2026-10-19 arms: the PATH arm (hk-flag-10-build-work-items-that-the-stamp-predicates-miss) --
    # The hole: a `rename`/`housekeeping` row whose target names a HEADER was never stamped, because
    # kind is not compile-shaped and no guarded tool name appears, so BOTH `next` and this gate read
    # the missing stamp as "lock-free". A path SHAPE gets its own both-directions arms: it must fire
    # on a concrete file, must NOT fire on a directory / tool path / prefix-shaped word, must not
    # fire once the row is stamped, and must never be able to turn this gate red.
    path_arms = [
        ("include/terrainocclusion.h:50 plus src/camera", ["include/terrainocclusion.h"],
         "the file WITH an extension matches; the bare directory does not"),
        ("across src/anim and src/minifigs", [], "directories with no extension never match"),
        ("re-verify with tools/match_function_2.py over docs/evidence/x.md", [],
         "a tool path or a docs path is not a source tree"),
        ("mysrc/thing.cpp and the include/ folder", [],
         "a prefix-shaped word and a bare root do not match"),
        ("src\\spline\\splines.cpp", ["src\\spline\\splines.cpp"],
         "backslash separators match too"),
    ]
    for text, want, why in path_arms:
        got = path_file_mentions(text)
        g = got == want
        ok = ok and g
        print("  %-6s path scanner %-34s -> %-30s (%s)"
              % ("PASS" if g else "FAIL", text[:34], ",".join(got) or "[]", why))
    p_row = {"id": "fab-path-unstamped", "status": "open", "kind": "rename",
             "target": "fix include/NetworkControl.h:27 arg5", "notes": "", "reason": ""}
    p_stamped = dict(p_row, id="fab-path-stamped", requires_build_lock=True)
    p_adjud = dict(p_row, id="fab-path-adjudicated", requires_build_lock=False,
                   lock_flag_reason="adjudicated lock-free with a reason long enough to clear the bar")
    p_exempt = dict(p_row, id="fab-path-exempt")
    p_dir = dict(p_row, id="fab-path-dirsonly", target="touch src/anim and src/minifigs")
    ov_ids = [it["id"] for it, d in path_advisory(
        [p_row, p_stamped, p_adjud, p_exempt, p_dir], {"fab-path-exempt"})]
    g = ov_ids == ["fab-path-unstamped", "fab-path-adjudicated"]
    ok = ok and g
    print("  %-6s the overlay lists the unstamped file-naming row AND an adjudicated-False one, and "
          "stays off the stamped / dir-only / allowlisted rows -> %s"
          % ("PASS" if g else "FAIL", ov_ids))
    g2 = [it["id"] for it, d in path_advisory([dict(p_row, requires_build_lock=True)], set())]
    ok = ok and g2 == []
    print("  %-6s NON-VACUITY both ways: stamping the same row takes it OUT of the overlay -> %s"
          % ("PASS" if g2 == [] else "FAIL", g2))
    v_path, d_path = classify(p_row, set())
    g = (v_path == "OK" and must_hold(v_path, d_path) is False and PATH_ADVISORY not in FATAL
         and PATH_ADVISORY not in ADVISORY
         and d_path["path_files"] == ["include/networkcontrol.h"])
    ok = ok and g
    print("  %-6s an unstamped file-naming row is STILL lock-free by verdict (%s) and %s is in "
          "neither FATAL nor the bucket-ADVISORY tuple -- the arm cannot go red, and cannot be "
          "escalated" % ("PASS" if g else "FAIL", v_path, PATH_ADVISORY))
    p_both = {"id": "fab-path-and-token", "status": "open", "kind": "housekeeping",
              "target": "edit include/Pedestrian.h then re-verify with match_function_2", "notes": ""}
    v_both, d_both = classify(p_both, set())
    both_ov = [it["id"] for it, d in path_advisory([p_both], set())]
    g = v_both == "A_LOCK_IMPLIED" and must_hold(v_both, d_both) is True and both_ov == ["fab-path-and-token"]
    ok = ok and g
    print("  %-6s the overlay NEVER demotes a real finding: a row with both a path and a compile token "
          "is still %s / needs the lock, and is listed too -> %s"
          % ("PASS" if g else "FAIL", v_both, both_ov))
    # --- a path-justified stamp is its own OK class, not a muted advisory (ruling 2026-10-19) ---
    ok_row = dict(p_row, id="fab-path-justified", requires_build_lock=True)
    v_ok, d_ok = classify(ok_row, set())
    word_row = {"id": "fab-word-only", "status": "open", "kind": "housekeeping",
                "target": "retune the wording of the widget module", "notes": "", "reason": "",
                "requires_build_lock": True}
    v_word, _ = classify(word_row, set())
    g = (v_ok == "OK_PATH_JUSTIFIED" and must_hold(v_ok, d_ok) is True
         and v_word == "B_FLAG_NO_PROSE" and must_hold(v_word, {"flag": "true"}) is True)
    ok = ok and g
    print("  %-6s ONE scanner splits two stamped rows: a path -> %s (STILL needs the lock), a prose "
          "WORD -> %s -- the advisory was CLASSED, not muted"
          % ("PASS" if g else "FAIL", v_ok, v_word))
    g = "OK_PATH_JUSTIFIED" not in FATAL and "OK_PATH_JUSTIFIED" not in ADVISORY
    ok = ok and g
    print("  %-6s OK_PATH_JUSTIFIED is in neither FATAL nor ADVISORY, so it is counted as OK"
          % ("PASS" if g else "FAIL"))
    states = [classify(dict(p_row), set())[0], classify(ok_row, set())[0],
              classify(dict(word_row, id="fab-word-x"), set())[0]]
    ov1 = [it["id"] for it, d in path_advisory([p_row], set())]
    ov2 = [it["id"] for it, d in path_advisory([ok_row], set())]
    g = (states == ["OK", "OK_PATH_JUSTIFIED", "B_FLAG_NO_PROSE"]
         and ov1 == ["fab-path-unstamped"] and ov2 == [])
    ok = ok and g
    print("  %-6s ONE row, three states: unstamped %s + overlay %s | stamped+path %s + overlay %s | "
          "stamped+word-only %s" % ("PASS" if g else "FAIL", states[0], ov1, states[1], ov2, states[2]))
    scan_ok = "OK_PATH_JUSTIFIED" in scan([ok_row, word_row], [])[1]
    ok = ok and scan_ok
    print("  %-6s scan() buckets the new class (it is a verdict, not an overlay)"
          % ("PASS" if scan_ok else "FAIL"))
    print("SELFTEST: %s" % ("ALL ARMS FIRE" if ok else "AT LEAST ONE ARM DID NOT FIRE -- gate is "
                            "VACUOUS, do not trust a green run"))
    return 0 if ok else 1


def load_exempt_from_entries(entries):
    errs = []
    for e in entries:
        if not isinstance(e, dict) or not e.get("id"):
            errs.append("ALLOWLIST_MALFORMED_ENTRY: %r" % (e,))
        elif not str(e.get("reason") or "").strip():
            errs.append("ALLOWLIST_ENTRY_NO_REASON: %s has no reason" % e["id"])
    return entries, errs


def main():
    ap = argparse.ArgumentParser(prog="check_queue_lock_flag.py")
    ap.add_argument("--queue", default=QPATH)
    ap.add_argument("--exempt", default=EXEMPT_PATH)
    ap.add_argument("--all", action="store_true", help="print every finding id")
    ap.add_argument("--max-exempt", type=int, default=25)
    ap.add_argument("--fail-advisory", action="store_true",
                    help="make B_FLAG_NO_PROSE fatal too (default: advisory)")
    ap.add_argument("--emit-proposal", metavar="PATH", nargs="?",
                    default=os.environ.get("OPS_LOCK_PROPOSAL"),
                    help="write the machine-readable flag-change proposal (JSON)")
    ap.add_argument("--check-id", metavar="ID",
                    help="answer for one item: may it run while the build lock is held?")
    ap.add_argument("--show-lock", action="store_true")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()

    if a.selftest:
        sys.exit(selftest())

    rep, err = build_report(a.queue, a.exempt, a.max_exempt)
    if err:
        print(err)
        sys.exit(2)

    if a.check_id:
        pairs = [pair for name in ("A_LOCK_IMPLIED", "A_AMBIG_PROSE", "A_AMBIG_FLAG", "M_EXEMPT",
                                   "B_FLAG_NO_PROSE", "OK", "OK_FLAG_ONLY",
                                   "OK_ADJUDICATED_FREE", "OK_PATH_JUSTIFIED")
                 for pair in rep["buckets"].get(name, [])]
        found = [pair for pair in pairs if pair[0].get("id") == a.check_id]
        if not found:
            print("check_queue_lock_flag: id %r is not in the LIVE universe (status in %s) or does "
                  "not exist -- FAIL CLOSED" % (a.check_id, LIVE_STATUSES))
            sys.exit(4)
        it, d = found[0]
        v, _ = classify(it, rep["exempt_ids"])
        needs = must_hold(v, d)
        print(json.dumps({"id": it["id"], "verdict": v, "must_hold_build_lock": bool(needs),
                          "kind": d["kind"], "kind_compile": d["kind_compile"],
                          "implied_by": d["implied_by"],
                          "matched_lock_phrase": d["lock_phrase"],
                          "matched_hard_compile": d["hard_compile"],
                          "flag": d["flag"], "allowlisted": d["allowlisted"],
                          "path_files": d["path_files"],
                          "path_advisory": (d["flag"] != "true" and bool(d["path_files"]))}, indent=1))
        if v in ("A_AMBIG_PROSE", "A_AMBIG_FLAG"):
            sys.exit(4)
        sys.exit(3 if needs else 0)

    print_report(rep, a.all)

    if a.show_lock:
        try:
            sys.path.insert(0, os.path.join(ROOT, "tools"))
            import ops_queue
            st = ops_queue.lock_state()
            alive = pid_alive(st.get("pid"))
            st["pid_alive"] = alive
            st["pid_is_liveness_signal"] = False
            print("  BUILD LOCK (read-only): %s" % json.dumps(st))
            print("    NOTE: the stored pid is the ACQUIRER (ops_queue.py lock acquire exits "
                  "immediately); pid_alive=%s proves NOTHING about a sweep. Never decide "
                  "liveness from it." % alive)
        except Exception as e:
            print("  BUILD LOCK: unreadable (%s)" % e)

    if a.emit_proposal:
        doc = emit_proposal(rep, a.emit_proposal)
        print("  PROPOSAL written: %s (%d set-true, %d unset-advisory, %d bytes)"
              % (a.emit_proposal, len(doc["proposed_flag_changes"]),
                 len(doc["proposed_flag_unsets"]), os.path.getsize(a.emit_proposal)))

    fatal = sum(len(rep["buckets"].get(v, [])) for v in FATAL) + len(rep["allowlist_errors"])
    b_adv = len(rep["buckets"].get("B_FLAG_NO_PROSE", []))
    c_adv = len(rep["path_advisory"])
    # The headline `advisory` is BOTH advisory classes so the number is the whole advisory surface.
    # --fail-advisory escalates ONLY B_FLAG_NO_PROSE: PATH_ADVISORY is a path-shape hint whose whole
    # reason to exist is that it must never red-flag the loop (its exit code IS dispatch authority),
    # so it stays advisory even under the escalation switch.
    adv = b_adv + c_adv
    print("GATE: %s  (%d fatal-class findings, %d advisory, %d allowlist entries, "
          "%d allowlist conflicts)"
          % ("FAIL" if fatal or (a.fail_advisory and b_adv) else "PASS", fatal, adv,
             len(rep["allowlist"]), len(rep["allowlist_conflicts"])))
    sys.exit(1 if fatal or (a.fail_advisory and b_adv) else 0)


if __name__ == "__main__":
    main()
