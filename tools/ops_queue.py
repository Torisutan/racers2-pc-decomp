#!/usr/bin/env python3
"""ops_queue.py -- durable work queue + build lock for the autonomous LR2 loop.

The queue is the loop's memory: it survives a restart, and it is what keeps two
agents from taking the same target or compiling on top of each other (compile_obj
writes a SHARED <cache>/build/<basename>.obj, so exactly ONE sweep may run at a time).

This tool never compiles and never touches src/ or status.json.

Notes/reason text: PowerShell splits argv at embedded double quotes BEFORE python sees
the command line, so --notes/--reason are safe ONLY for simple one-line text (no quotes,
no $, no backticks). For anything else put the text in a file and pass
--notes-file/--reason-file -- the bytes are decoded as UTF-8 and stored with exactly one edit: line
breaks are normalised to LF, because a CR arriving from a Windows-written file is a line ending and
never content (see _normalise_eol).
After every add/done/block the tool RE-READS the queue file from disk and prints the
stored length plus a preview, so a silently truncated write becomes loud.

Queue WRITES are concurrency-safe because several agents write this one file at once: a private
temp per writer, the JSON validated in memory and re-parsed from disk before os.replace, a retry
on a sharing violation, and a stale-safe write lock around load()->mutate()->save() (a unique
temp fixes torn writes, not lost updates -- see the comment above save()). If the file ever
fails to parse, load() RE-READS it a few times; do not hand-patch the data file.

A CLAIM held by another agent used to be immovable: `claim --who` refused a differing owner, `done`
required the current owner, and there is no release/unclaim -- so work left by an agent that died
mid-run was stranded forever (measured 2026-10-18: two items sat claimed for ~13 h). `claim` can now
TAKE ONE OVER, on evidence rather than on the clock alone: past TAKEOVER_AGE (90 min, comfortably
longer than a Tier-2 run or a ~3,200 s byte gate) a differing --who may take an item whose owner
shows NO sign of life, and an operator may steal a younger claim with the explicit --takeover.
Either way the takeover is recorded in the item (prev_owner / prev_updated / prev_status /
takeover{}) and printed. No other transition was weakened: `done`/`block`/`decline` still require
the current owner.

  python tools/ops_queue.py seed-md --md <worklist.md> [--section A] [--top N]
  python tools/ops_queue.py add --id ID --kind K --target T [--tu X] [--addr 0x..]
                              [--size N] [--ps2 NAME] [--notes TEXT | --notes-file PATH]
  python tools/ops_queue.py status [--all]
  python tools/ops_queue.py next [--kind K]
  python tools/ops_queue.py claim ID --who WHO [--takeover]
                              [--notes TEXT | --notes-file PATH] [--reason TEXT | --reason-file PATH]
  python tools/ops_queue.py done  ID --who WHO [--notes TEXT | --notes-file PATH] [--notes-mode append|replace]
  python tools/ops_queue.py block ID --who WHO --reason TEXT | --reason-file PATH [--blocked-by ID[,ID]]
  python tools/ops_queue.py unblock ID [--who WHO] [--reason TEXT | --reason-file PATH]
  python tools/ops_queue.py note   ID --who WHO [--notes TEXT | --notes-file PATH]
                               [--notes-mode append|replace]   (appends, changes NO state)
  python tools/ops_queue.py lock acquire|touch|release|status --who WHO [--force]
  python tools/ops_queue.py flag ID --who WHO --reason "which tree or file this writes"
  python tools/ops_queue.py unflag ID --who WHO --reason "why this may run beside a sweep"

Two state-machine defects were fixed on 2026-10-19, both found by an agent that had to work around them:
(a) `done` WROTE the item's `notes`, so the dispatch premise -- addresses, the predicate a count was
taken under, the MAP line and retail-byte citations -- was destroyed at close on the DEFAULT path, and
the correct workaround (`--reason-file`, which leaves notes alone) was undocumented. Close is now
LOSSLESS BY DEFAULT: the closing text is appended under a [closed] heading exactly as `decline` has
always appended under [declined], a byte-identical retry is not duplicated, and `--notes-mode replace`
is the explicit escape hatch that prints what it discards.
(b) `block` refused an OPEN item, so "run this only after that one" -- ordinary queue data -- had no CLI
path at all. `block --blocked-by ID` now performs that transition with a required reason of at least
_min_reason() characters and no claim, recording blocked_by/blocked_via; `unblock` records who
released it. `done`/`decline` on an open item are STILL refused, and a non-owner still cannot block,
close or decline somebody else's claimed work: `claim` remains the only transition that changes owners.
Three MORE defects the same day, reported by the thread that landed (a)/(b); all three live in this file:
(c) STORED TEXT CARRIED CARRIAGE RETURNS. --notes-file bytes were stored verbatim and PowerShell 5
    Set-Content writes CRLF, so the live queue held 326 `notes` + 8 `decline` + 4 `reason` values with a
    CR inside them. Any byte-exact compare of a stored value against the file an agent wrote then
    failed on a character nobody could see. Ingest normalises to LF (_normalise_eol).
(d) `claim` DROPPED --notes/--notes-file and --reason/--reason-file with rc=0 and no READBACK -- the
    exact bug (a) documents for `done --reason`, while the comment in main() asserted every transition
    forwards both flags. They are forwarded now (notes append under [claimed], so a premise survives).
(e) `blocked_by` had TWO SHAPES on disk: the canonical LIST of ids both block paths write, and a bare
    STRING left by a hand-written queue_txn() edit. The list is canonical, every reader accepts both
    through _blocked_by_ids(), and the next write normalises a legacy row instead of leaving it.
Two MORE gaps the same day, both about prose with nowhere to go:
(f) THERE IS NO NOTE-ONLY PATH. A thread that found a hazard at 08:00 needed to warn about it on an
    OPEN, UNOWNED, lock-flagged item and could not: every command that appends notes without
    destroying them is a TRANSITION. It reached the lossless append by issuing `block --blocked-by`
    and releasing it with `unblock` in the same turn, reporting the net state as unchanged -- true,
    but the item now carried blocked_via/blocked_at/unblocked_from_blocked_by stamps for a hold
    that never happened. `note ID --who WHO --notes-file F` is that path now: it appends under
    [note] through the SAME _merge_notes + verify_readback pair `done` and `block` use, and it
    touches no status, no owner and no `updated` -- `updated` is the AGE the takeover rule reads
    (_claim_takeover_block), so a note must never renew somebody else's claim.
(g) closed_by/closed_ts were a BROKEN PROMISE, not dead fields. Measured on the live queue: 25 rows
    carry both (all status=done), every one hand-stamped on 2026-10-17, and NO command in this file
    wrote them. They are not derivable from what IS written either: `owner` is who WORKED the item
    and closed_by differs from it on 18 of the 25 (a coordinator closing work somebody else owned),
    and closed_ts differs from `updated` on 25 of 25 because the hand path never touched `updated`
    and `updated` moves on every later write anyway. `done` writes both, with READBACK, and keeps
    the FIRST stamp when one exists so a retried close cannot rewrite history. Values already on
    disk are never deleted or rewritten. `decline` already had its own pair (declined_by/
    declined_at) and `block` has blocked_via/blocked_at, so closed_* belongs to the close path.
 (h) THE STAMP HAD ONLY ONE DIRECTION. `unflag` could CLEAR requires_build_lock and NOTHING in this
     file could SET it, so a row that KIND and the gate prose table both missed at birth -- a
     `rename` or `housekeeping` item whose target names `include/Foo.h` -- entered the corpus
     UNSTAMPED, was offered by `next` as lock-free while a sweep was in flight, and could only be
     repaired by hand-editing the live document
     (docs/evidence/_audit/unflagged-build-work-2026-10-19.md). `flag ID --who WHO --reason ...` is
     the mirror of `unflag`: the SAME queue_txn + save + re-read + verify_readback path and the same
     reason bar, with refusals cut for this direction -- no reason, a row that is ALREADY stamped
     truthy (a no-op would rewrite who/when/why on a decision nobody is making), or a row on the
     audited allowlist (a stamped exempt row is exactly the ALLOWLIST_FLAG_CONFLICT the gate reports).
     KIND does NOT block this direction: "kind beats prose" cuts toward MORE locking, and an
     unstamped compile-kind row is precisely what a stamp repairs.
"""
import argparse, datetime, json, errno, os, re, sys, time, uuid

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
AUD = os.path.join(ROOT, "docs", "evidence", "_audit")
# OPS_QUEUE_PATH/OPS_QUEUE_LOCK let a test run against a TEMP copy. With the env unset the
# paths are byte-identical to the historical ones; save() form is unaffected.
QPATH = os.environ.get("OPS_QUEUE_PATH") or os.path.join(AUD, "ops_queue.json")
LOCK = os.environ.get("OPS_QUEUE_LOCK") or os.path.join(AUD, "ops_build.lock")
LOCK_TTL = 3 * 3600.0  # BUILD lock (compiles), see _acquire_queue_lock for the WRITE lock
# --- THE PREDICATE LIVES IN THE GATE. THIS FILE HAS NO COPY OF IT. -------------------------------
# WHY (queue item hk-add-time-and-gate-time-lock-predicates-disagree, reproduced 2026-10-19 08:25 and
# again on a fixture at 09:11): this file used to keep its OWN prose table, LOCK_PROSE_TOKENS -- 10
# tokens read over `notes` + `target` -- while tools/check_queue_lock_flag.py matched 37 tokens over
# `notes` + `reason` + `target` and applied a KIND rule this file applied only at add() time. Two
# predicates, so two answers: `add` printed nothing and stored requires_build_lock = ABSENT while the
# very next gate run called the same stored text A_LOCK_IMPLIED and turned the gate RED. Measured
# today: 35 live items the gate calls lock-implied that this file's table did not even see; 0 in the
# other direction, so the divergence only ever ran one way -- toward a red gate.
# The fix is NOT a second predicate that happens to agree. tools/check_queue_lock_flag.py OWNS the
# rule; every answer here is a call into it, so a token added there changes `add`, `note`, `claim`,
# `done` and `block` on the same line of code. The selftest proves the coupling by MUTATING the gate's
# token table in memory and asserting THIS file's answer flips; if the two paths are ever forked
# again, that arm fails instead of passing quietly.
# If the gate cannot be imported this file EXITS. The alternative -- a private fallback predicate --
# is the defect being removed, so there is deliberately no degraded mode.
_TOOLS_DIR = os.path.dirname(os.path.abspath(__file__))
if _TOOLS_DIR not in sys.path:
    sys.path.insert(0, _TOOLS_DIR)
try:
    import check_queue_lock_flag as _LOCK_GATE
    _LOCK_GATE_ERR = None
except Exception as _exc:                      # noqa: BLE001 - any import failure is fatal here
    _LOCK_GATE = None
    _LOCK_GATE_ERR = _exc


def _gate():
    """The gate module, or a hard exit. Deliberately NO fallback predicate."""
    if _LOCK_GATE is None:
        sys.exit("ops_queue: cannot import tools/check_queue_lock_flag.py (%s). The build-lock "
                 "predicate lives THERE and this file keeps no copy, so there is nothing to fall "
                 "back on. Refusing to decide lock-ness by guesswork." % (_LOCK_GATE_ERR,))
    return _LOCK_GATE


def compile_kinds():
    """THE compile kinds, from the gate -- the SAME tuple object, not a copy of its contents."""
    return _gate().COMPILE_KINDS


def _min_reason():
    """THE adjudication reason bar, from the gate -- one number, not a duplicated 40."""
    return _gate().ADJUDICATION_MIN_REASON


KINDS = ("byte-match", "rename", "evidence", "housekeeping")
# --- MINTABLE KINDS: the four historical ones UNION whatever the queue file ALREADY holds ---------
# WHY (queue item hk-ops-queue-add-cannot-mint-9-of-13-kinds, 2026-10-20): `add --kind` accepted
# exactly the four values above, while this queue has always carried many more -- measured on the
# live file the same morning: 13 distinct kinds (behavior, byte-match, evidence, gate, housekeeping,
# implementation, ledger, ledger-write, process, reference, rename, spine, workflow). A coordinator
# who needed a `spine` or `implementation` row had two outs and both are bad: label it `housekeeping`
# (three rows in the live queue are mislabeled for exactly that reason, so every kind census lies),
# or hand-edit ops_queue.json -- the path that has already corrupted this file twice (CR injection,
# an orphaned claim).
# THE SET IS DERIVED, NEVER TYPED. A kind is mintable by EXISTING in the file, so the vocabulary
# widens with the queue while `add` still refuses to INVENT one: a typo'd or fabricated kind is
# refused with the mintable list in the message. The four historical kinds stay mintable ALWAYS (a
# fresh or empty queue must still accept them -- that is pre-2026-10-20 behaviour and this only adds).
# The snapshot read is TOLERANT on purpose: `mintable_kinds()` feeds argparse's choices at wiring
# time, where another writer may be mid-replace on the queue. An unreadable snapshot degrades to the
# four historical kinds; the AUTHORITATIVE check is `_mint_check()`, re-run inside the write lock on
# the rows as they are NOW, so a stale snapshot can only cost a retry, never admit an invented kind.
def kinds_in_file(path=None):
    """The `kind` values the queue file holds. Tolerant: never exits -> [] when unreadable."""
    try:
        with open(path or QPATH, encoding="utf-8") as f:
            q = json.load(f)
    except Exception:
        return []
    return sorted({str(it.get("kind") or "") for it in q.get("items", [])} - {""})


def mintable_kinds(path=None):
    """What `add --kind` / `rekind --kind` may choose: KINDS plus whatever the file already holds."""
    return sorted(set(KINDS) | set(kinds_in_file(path)))


def _mint_check(kind, q, verb):
    """Refuse a kind this queue does not hold. -> the sorted mintable list; EXITS on refusal."""
    mint = sorted(set(KINDS) | ({str(it.get("kind") or "") for it in q.get("items", [])} - {""}))
    if kind not in mint:
        sys.exit("ops_queue: %s --kind %r is REFUSED -- no item in %s carries that kind and this tool "
                 "will not INVENT one. Mintable kinds: %s. To CORRECT an existing row's label use "
                 "`rekind`; a genuinely NEW kind is a decision about the queue's vocabulary, not a "
                 "typo in a flag." % (verb, kind, os.path.basename(QPATH), ", ".join(mint)))
    return mint


def now():
    return datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")


# --- concurrent-writer safety -------------------------------------------------------------
# WHY THIS EXISTS (two independent incidents on 2026-10-18, same two minutes, two agents).
# save() used to write a temp file at a path IDENTICAL for every process (QPATH + ".tmp") and
# then os.replace() it. Windows opens such a temp with FILE_SHARE_READ|FILE_SHARE_WRITE, so a
# second writer could truncate and rewrite the very file the first writer still had open; the
# first writer's handle follows the file through os.replace, so its buffered tail landed AFTER
# the second writer's complete document in the LIVE queue -- "Extra data: line 8282", i.e. 829
# stale bytes past a complete JSON document (forensic sample: %TEMP%\lr2hk\ops_queue.corrupt.bak).
# Three distinct defects are fixed, and each needs its own mechanism:
#   1 TORN WRITE      -- unique temp name per writer (pid + uuid4) in the SAME directory as the
#                        queue, so os.replace stays atomic and no two writers share a file.
#   2 TORN PROMOTION  -- validate the serialized text in memory, then re-open and RE-PARSE the
#                        temp from disk, before os.replace: a temp that cannot parse never
#                        becomes the live file.
#   3 LOST UPDATES    -- a load()->mutate()->save() critical section serialised by a queue-write
#                        lock. Requirements note claims unique-tmp + validate might be enough;
#                        measured otherwise: with N concurrent `add` processes every writer
#                        rewrites the WHOLE document, so N-1 adds vanish with rc=0. The
#                        selftest measures exactly that against a lock-disabled copy.
# The lock is stale-safe by construction: age-bounded (QUEUE_LOCK_TTL, one order of magnitude
# above a 2 MB write), pid-recorded, released in __exit__ on every path (SystemExit from a
# validation failure inside the with-block releases too), and NEVER taken by read-only commands
# (status/next/lock status stay lock-free, so a read can never leave a lock behind).
# QUEUE_LOCK_TTL is how long a lock may look abandoned before its pid is consulted; a lock whose
# holder pid is ALIVE is never stolen before QUEUE_LOCK_HARD_CAP, because "alive but slow" is the
# normal state of a writer on a contended disk. Measured the hard way on 2026-10-18: with
# TTL=30s/WAIT=20s under heavy disk load, one 1.9 MB critical section overran the TTL, the next
# writer "stole the stale lock", and the fanout lost 11 of 12 adds with a lock left behind --
# i.e. an age-only stale rule recreates the exact lost-update race the lock exists to prevent.
# The three knobs are env-overridable ONLY so the selftest can exercise the stale-lock rules in
# seconds instead of minutes; unset they are exactly the numbers above.
QUEUE_LOCK_TTL = float(os.environ.get("OPS_QUEUE_LOCK_TTL") or 120.0)
QUEUE_LOCK_HARD_CAP = float(os.environ.get("OPS_QUEUE_LOCK_HARD_CAP") or 600.0)
QUEUE_LOCK_WAIT = float(os.environ.get("OPS_QUEUE_LOCK_WAIT") or 120.0)
# A zero-byte lock can only exist if its creator died between os.open(O_EXCL) and the os.write in
# the same call -- a microsecond window -- so it is reclaimed after a short grace instead of being
# trusted forever (that trap is what made a lock look "57 years stale" and get stolen at will).
QUEUE_LOCK_EMPTY_GRACE = float(os.environ.get("OPS_QUEUE_LOCK_EMPTY_GRACE") or 5.0)
QUEUE_SAVE_RETRY = 10.0
QUEUE_READ_RETRY = 4

# --- claim takeover: re-dispatching work a dead agent left behind ------------------------------
# WHY THIS EXISTS: `claim --who` refused a differing owner and there was no release/unclaim, so an
# item claimed by an agent that died mid-run could never be dispatched again by a live agent.
# An AGE-ONLY rule is NOT the fix -- the write lock proved that here this very week: stealing a
# lock because it merely looked old lost 11 of 12 writes, because "alive but slow" is normal under
# load. An agent is slower still: a Tier-2 run, or a ~3,200 s `audit_bytematch --all`, sits on ONE
# item with no writes to it at all, so 90 minutes of silence on an item is not death. TAKEOVER_AGE
# is the NECESSARY half; the SUFFICIENT half is the absence of any sign of life
# (_owner_signs_of_life: recent transitions by that owner elsewhere in the queue, a held build
# lock). Only past TAKEOVER_HARD is age alone enough, and that is the anti-deadlock escape, exactly
# like QUEUE_LOCK_HARD_CAP above. Env-overridable ONLY so the selftest can exercise it in seconds.
TAKEOVER_AGE = float(os.environ.get("OPS_TAKEOVER_AGE") or 90 * 60.0)
TAKEOVER_HARD = float(os.environ.get("OPS_TAKEOVER_HARD") or 12 * 3600.0)


def _dbg(msg):
    """Append one line to the file named by OPS_QUEUE_DEBUG. Off unless that env var is set, so
    normal runs pay nothing. This is how the lock-steal race was found -- reading the interleaving
    beats guessing at it."""
    path = os.environ.get("OPS_QUEUE_DEBUG")
    if not path:
        return
    try:
        with open(path, "a", encoding="utf-8", newline="\n") as f:
            f.write("%.3f pid=%d %s\n" % (time.time(), os.getpid(), msg))
    except OSError:
        pass


def _pid_alive(pid):
    """Is this pid a live process? Returns None when it cannot tell.

    os.kill(pid, 0) is NOT usable here: on Windows it maps to TerminateProcess(handle, 0) and
    KILLS the target. Query-limited OpenProcess is the read-only equivalent.
    """
    try:
        pid = int(pid)
    except (TypeError, ValueError):
        return None
    if pid <= 0:
        return None
    if os.name == "nt":
        try:
            import ctypes
            k32 = ctypes.windll.kernel32
            h = k32.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
            if not h:
                return False
            k32.CloseHandle(h)
            return True
        except Exception:
            return None
    try:
        os.kill(pid, 0)
    except OSError:
        return False
    return True


# --- BUILD-LOCK HOLDER LIVENESS: a handle that survives the acquiring process --------------------
# WHY (queue item hk-lock-cannot-prove-holder-alive, 2026-10-19). `lock acquire` stored
# os.getpid() -- the pid of THAT VERY CLI, which exits within milliseconds -- and derived `stale`
# from AGE alone. So `{"stale":false}` was read as "someone is working", which it can never mean,
# and a dead pid was read as proof of death, which it is not. What the field method actually uses
# (docs/evidence/_audit/lock-liveness-field-method-2026-10-19.md) is the PROCESS TREE: command lines
# for identity, a CPU delta for liveness, the scratch dir for ownership.
# The part of that which can be captured ONCE at acquire time and re-checked later is the identity
# half: the acquiring process has an ANCESTOR -- the shell or sweep driver that invoked it -- and
# that ancestor outlives this CLI for the whole agent run. So `lock acquire` records the ancestor
# chain, each entry bound to its CREATION TIME as well as its pid, and `lock status` re-checks it.
# The ctime binding is what makes the handle honest: pids are RECYCLED, so "a process with that
# number exists" can be true about a completely unrelated process (the same trap _acquire_queue_lock
# documents for the write lock, where a recycled pid would otherwise deadlock the queue forever).
# WHAT THIS STILL CANNOT DO: it proves liveness, NEVER death. A detached holder, a holder in another
# session, or one launched through a wrapper that exited right after acquire all read NOT_PROVEN.
# So the verdict wording is "NOT_PROVEN", never "DEAD", and NOTHING that enforces reads it: the
# TTL-3h valve plus polling stays the only takeover path, because a false-positive steal puts two
# sweeps on the SHARED <cache>/build/<basename>.obj and hands out a FALSE DIFF instead of a crash.
PROC_SNAP_LIMIT = 6          # ancestors recorded, nearest first; only the nearest can prove anything
FRESHNESS_WALK_CAP = 400     # entries a scratch-dir freshness walk will look at before giving up


def _proc_snapshot():
    """pid -> (ppid, exe name) for every live process, or None when it cannot be told.

    Read-only Windows Toolhelp32: no subprocess, no CIM. Measured here at 224 processes in ~4 ms,
    which is why this -- and not a CIM call -- sits in a command agents poll in a loop. Any failure
    returns None and every caller degrades to "cannot tell" rather than guessing.
    """
    if os.name != "nt":
        return None
    try:
        import ctypes
        from ctypes import wintypes
        k32 = ctypes.windll.kernel32
        # HANDLE must be the declared return type: the default c_int TRUNCATES a 64-bit handle, and
        # a truncated handle reads as "no such process" -- a wrong answer, not a missing one.
        k32.CreateToolhelp32Snapshot.restype = wintypes.HANDLE

        class _PE(ctypes.Structure):
            _fields_ = [("dwSize", wintypes.DWORD), ("cntUsage", wintypes.DWORD),
                        ("th32ProcessID", wintypes.DWORD),
                        ("th32DefaultHeapID", ctypes.POINTER(ctypes.c_ulong)),
                        ("th32ModuleID", wintypes.DWORD), ("cntThreads", wintypes.DWORD),
                        ("th32ParentProcessID", wintypes.DWORD),
                        ("pcPriClassBase", ctypes.c_long), ("dwFlags", wintypes.DWORD),
                        ("szExeFile", wintypes.WCHAR * 260)]

        invalid = ctypes.c_void_p(-1).value
        h = k32.CreateToolhelp32Snapshot(0x00000002, 0)      # TH32CS_SNAPPROCESS
        if h is None or h == invalid or h == -1:
            return None
        out = {}
        try:
            e = _PE()
            e.dwSize = ctypes.sizeof(_PE)
            if not k32.Process32FirstW(h, ctypes.byref(e)):
                return None
            while True:
                out[int(e.th32ProcessID)] = (int(e.th32ParentProcessID), e.szExeFile)
                if not k32.Process32NextW(h, ctypes.byref(e)):
                    break
        finally:
            k32.CloseHandle(h)
        return out or None
    except Exception:
        return None


def _proc_ctime(pid):
    """Creation time of `pid` in 100-ns FILETIME ticks, or None when it cannot be told.

    PROCESS_QUERY_LIMITED_INFORMATION is enough for GetProcessTimes and needs no privilege. This is
    what binds a recorded handle to a process IDENTITY rather than to a recycled number.
    """
    try:
        pid = int(pid)
    except (TypeError, ValueError):
        return None
    if pid <= 0 or os.name != "nt":
        return None
    try:
        import ctypes
        from ctypes import wintypes
        k32 = ctypes.windll.kernel32
        k32.OpenProcess.restype = wintypes.HANDLE

        class _FT(ctypes.Structure):
            _fields_ = [("lo", wintypes.DWORD), ("hi", wintypes.DWORD)]

        h = k32.OpenProcess(0x1000, False, pid)
        if not h:
            return None
        try:
            c, e_, k_, u = _FT(), _FT(), _FT(), _FT()
            if not k32.GetProcessTimes(h, ctypes.byref(c), ctypes.byref(e_), ctypes.byref(k_),
                                       ctypes.byref(u)):
                return None
            return (int(c.hi) << 32) | int(c.lo)
        finally:
            k32.CloseHandle(h)
    except Exception:
        return None


def _ancestor_chain(limit=PROC_SNAP_LIMIT):
    """This process's ANCESTORS, nearest first: [{pid, ppid, name, ctime}]; [] when untellable.

    Recorded by `lock acquire` because it is the only identity available here that SURVIVES the
    acquiring process. Nearest = whoever invoked this CLI: the agent shell, or a sweep driver such as
    the lr2_hk run dir under %TEMP%; it lives for the whole run.
    """
    snap = _proc_snapshot()
    if not snap:
        return []
    out, cur, seen = [], os.getppid(), {os.getpid()}
    while cur and cur in snap and cur not in seen and len(out) < limit:
        seen.add(cur)
        ppid, name = snap[cur]
        out.append({"pid": cur, "ppid": ppid, "name": name, "ctime": _proc_ctime(cur)})
        cur = ppid
    return out


def _handle_state(h):
    """'ALIVE' | 'DEAD' | 'UNKNOWN' for ONE recorded handle -- about the HANDLE, never the holder.

    ALIVE only when the same pid exists AND its creation time matches what was recorded. A pid that
    cannot be queried is UNKNOWN, never DEAD: absence of evidence is not evidence of absence, and the
    claim-takeover rule learned that the hard way the same week as this lock.
    """
    if not isinstance(h, dict) or not h.get("pid"):
        return "UNKNOWN"
    alive = _pid_alive(h.get("pid"))
    if alive is None:
        return "UNKNOWN"
    if alive is False:
        return "DEAD"
    want, got = h.get("ctime"), _proc_ctime(h.get("pid"))
    if want is None or got is None:
        return "UNKNOWN"
    try:
        return "ALIVE" if int(want) == int(got) else "DEAD"
    except (TypeError, ValueError):
        return "UNKNOWN"


def _fresh_owner_transitions(q, owner, exclude_id=None):
    """[(age_s, item_id)] for items owned by `owner` that moved within TAKEOVER_AGE, newest first.

    Shared by the CLAIM takeover rule (_owner_signs_of_life) and the BUILD-LOCK liveness report so the
    two cannot drift apart: both rest on one measured fact -- an agent outlives every ops_queue.py
    invocation it makes, so a recent transition on ITS OWN item is evidence it is still working, while
    silence on a single long-running item is not evidence it died.
    """
    if not owner or not q:
        return []
    fresh = []
    for other in q.get("items", []):
        if other.get("owner") != owner or other.get("id") == exclude_id:
            continue
        age = _parse_ts(other.get("updated"))
        if age is not None and age < TAKEOVER_AGE:
            fresh.append((age, other.get("id")))
    fresh.sort()
    return fresh


def _dir_freshness(path):
    """Age in seconds of the newest entry under `path`, or None. Bounded walk, never raises.

    The OWNERSHIP signal from the field method: an agent run dir under %TEMP% holds that agent's own
    working copies and logs, so its mtime says WHOSE run is live. It is declared by the holder
    (`lock acquire --heartbeat-dir`), never guessed, because a shared temp dir would prove nothing.
    """
    try:
        newest = os.path.getmtime(path)
    except OSError:
        return None
    try:
        seen = 0
        for root, _dirs, files in os.walk(path):
            for fn in files:
                seen += 1
                if seen > FRESHNESS_WALK_CAP:
                    return max(0.0, time.time() - newest)
                try:
                    newest = max(newest, os.path.getmtime(os.path.join(root, fn)))
                except OSError:
                    continue
    except OSError:
        pass
    return max(0.0, time.time() - newest)


def _lock_liveness(st, q=None):
    """WHAT THE LOCK FILE CAN AND CANNOT PROVE about its holder. Reporting only -- no enforcement path
    reads the verdict, so this can never steal a lock, only inform the human polling for one.

    verdicts, strongest first:
      PROVEN_ALIVE              the acquiring shell is still the same process (pid + creation time)
      PROVEN_ALIVE_BY_HEARTBEAT the holder refreshed the lock with `lock touch` recently
      PROVEN_ALIVE_BY_QUEUE     the holder moved one of its OWN queue items recently -- the identical
                                evidence _owner_signs_of_life already accepts for a claim
      PROVEN_ALIVE_BY_SCRATCH   the scratch dir the holder DECLARED was written recently (ownership,
                                not proof of work)
      NOT_PROVEN                none of the above -- and that is NOT death: see cannot_prove
    Only the NEAREST ancestor may prove liveness. Session-level ancestors above it (explorer.exe,
    services.exe) are alive for the whole boot, so counting them would make the signal ALWAYS alive --
    decoration, which is precisely what this item forbids.
    """
    proofs, notes, states = [], [], []
    who = st.get("who")
    chain = st.get("holder_handle") or []
    for i, h in enumerate(chain):
        state = _handle_state(h)
        states.append({"pid": h.get("pid"), "name": h.get("name"), "state": state,
                       "can_prove_liveness": i == 0})
        if state != "ALIVE":
            continue
        if i == 0:
            proofs.append("the acquiring shell pid %s (%s) is STILL the same process: pid and "
                          "creation time both match what `lock acquire` recorded"
                          % (h.get("pid"), h.get("name")))
        else:
            notes.append("ancestor pid %s (%s) is alive but sits ABOVE the acquiring shell -- "
                         "session-level processes live for the whole boot and prove nothing about a "
                         "holder, so this is deliberately NOT counted"
                         % (h.get("pid"), h.get("name")))
    verdict = None
    if proofs:
        verdict = "PROVEN_ALIVE"
    touches = int(st.get("touch_count") or 0)
    if verdict is None and touches and st.get("age_s") is not None \
            and st["age_s"] < TAKEOVER_AGE:
        proofs.append("the holder refreshed the lock with `lock touch` %d time(s), most recently "
                      "%ss ago" % (touches, st.get("age_s")))
        verdict = "PROVEN_ALIVE_BY_HEARTBEAT"
    if verdict is None:
        if q is None:
            try:
                q = load()
            except SystemExit:
                q = None
        fresh = _fresh_owner_transitions(q, who)
        if fresh:
            age, iid = fresh[0]
            proofs.append("%s transitioned its OWN item %s %ds ago -- an agent outlives every "
                          "ops_queue.py invocation it makes" % (who, iid, int(age)))
            verdict = "PROVEN_ALIVE_BY_QUEUE"
    if verdict is None and st.get("heartbeat_dir"):
        age = _dir_freshness(st["heartbeat_dir"])
        if age is not None and age < TAKEOVER_AGE:
            proofs.append("the scratch dir the holder declared (%s) was written %ds ago -- ownership "
                          "evidence, not proof of work" % (st["heartbeat_dir"], int(age)))
            verdict = "PROVEN_ALIVE_BY_SCRATCH"
    if verdict is None:
        verdict = "NOT_PROVEN"
    if not chain:
        notes.append("this lock predates the holder handle (or the process tree was unreadable at "
                     "acquire time), so its liveness cannot be proven from identity at all -- the "
                     "queue-activity and heartbeat signals are all that is left")
    return {"verdict": verdict, "proofs": proofs, "handle_states": states, "notes": notes,
            "cannot_prove": "Nothing in the lock file can prove the holder is DEAD, and "
                            "stale/held/age_s describe only how LONG it has been held. NOT_PROVEN "
                            "means a detached holder, another session, or a wrapper that exited after "
                            "acquire would all look exactly like this. Liveness is measured from the "
                            "process tree, never from here.",
            'probe_hint': 'IDENTITY: Get-CimInstance Win32_Process -Filter "Name=\'python.exe\'" '
                          '| Select ProcessId,ParentProcessId,CommandLine  ::  LIVENESS: '
                          '$a=(Get-Process -Id PID).CPU; Start-Sleep 8; $b=(Get-Process -Id PID).CPU '
                          '(a live sweep burns ~one full core)  ::  OWNERSHIP: the scratch dir '
                          'the holder declared, under %TEMP%. Field method with two worked '
                          'cases: docs/evidence/_audit/lock-liveness-field-method-2026-10-19.md'}


def _lock_liveness_lines(lv):
    """The plain-language readout under `lock status`. A bare `\"stale\": false` in JSON is what got
    read as 'someone is working' for months, so the prose is part of the fix, not decoration."""
    out = ["  LIVENESS %s :: %s" % (lv["verdict"], "; ".join(lv["proofs"]) or "no signal available")]
    for n in lv["notes"]:
        out.append("  NOTE       %s" % n)
    out.append("  NOT PROVEN :: %s" % lv["cannot_prove"])
    out.append("  PROBE      %s" % lv["probe_hint"])
    out.append("  TAKEOVER   :: the ONLY sanctioned path is the TTL (%ds): poll `lock status` until "
               "held:false. NEVER `lock acquire --force`, NEVER delete the lock file."
               % int(LOCK_TTL))
    return "\n".join(out)



def _discard(path):
    try:
        os.remove(path)
    except OSError:
        pass


def _queue_lock_path():
    return QPATH + ".writelock"


def _acquire_queue_lock():
    """Take the queue-write lock; returns the path we own (or None when disabled).

    Waits at most QUEUE_LOCK_WAIT then exits with a retry instruction -- an explicit retryable
    failure beats hanging an agent. A lock older than QUEUE_LOCK_TTL is STOLEN: the age bound is
    the authority, the recorded pid is reported for diagnosis only and never used to keep
    waiting (a recycled pid would otherwise deadlock the queue forever).
    """
    path = _queue_lock_path()
    payload = json.dumps({"pid": os.getpid(), "ts": time.time(),
                          "cmd": " ".join(sys.argv[1:3])}).encode("utf-8")
    deadline = time.time() + QUEUE_LOCK_WAIT
    delay = 0.02
    while True:
        try:
            # O_EXCL is the mutex. The payload goes out in the SAME open so there is no window
            # where another writer can see a zero-byte lock file.
            fd = os.open(path, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
            try:
                os.write(fd, payload)
            finally:
                os.close(fd)
            _dbg("lock ACQUIRED %s" % " ".join(sys.argv[1:3]))
            return path
        except (FileExistsError, PermissionError) as exc:
            # WINDOWS, MEASURED HERE 2026-10-19 -- this is the writer three threads watched vanish.
            # A waiting writer polls the lock by OPENING it and Python's open() does not ask for
            # FILE_SHARE_DELETE, so the holder's os.remove() can only reach DELETE-PENDING state:
            # the name stays until the last reader lets go, and O_CREAT|O_EXCL on a delete-pending
            # name answers ERROR_ACCESS_DENIED instead of ERROR_FILE_EXISTS. That landed in the
            # generic OSError arm at the bottom of this loop, which EXITED: the writer died rc=1
            # having written nothing, its add was simply absent, and the fanout printed "11/12
            # present -- last writer won" (full text: "cannot take the queue-write lock
            # ...writelock: [Errno 13] Permission denied"). Nothing was clobbered -- a writer was
            # DENIED SERVICE by its own mutex, so waiting here is not a flake suppressor, it is the
            # wait the lock already promises. The staleness rules below are untouched: a live
            # holder is still never stolen from before the hard cap, so this cannot paper over a
            # lost update. If the name is ABSENT there is neither holder nor pending delete, the
            # directory really is unwritable, and the operator keeps the original sharp message.
            if isinstance(exc, PermissionError) and not os.path.exists(path):
                sys.exit("ops_queue: cannot take the queue-write lock %s: %s" % (path, exc))
            _dbg("lock BUSY via %s on %s (name present: held or delete-pending)"
                 % (type(exc).__name__, path))
            holder = {}
            age = None
            empty = False
            try:
                with open(path, encoding="utf-8") as f:
                    holder = json.load(f)
                age = time.time() - float(holder.get("ts") or 0)
            except Exception:
                age = None
                try:
                    empty = os.path.getsize(path) == 0
                except OSError:
                    continue
            if age is None:
                # Unparseable / half-written / ts-less: judge by the file's own mtime. Treating a
                # lock we cannot read as ts=0 makes it look 57 YEARS old, so every writer would
                # "steal the stale lock" and the mutex would be decorative -- that is exactly how
                # 8 concurrent adds still lost 1 item on the first attempt at this fix.
                try:
                    age = time.time() - os.path.getmtime(path)
                except OSError:
                    continue  # it vanished between the read and the stat -- race for it again
            if age < 0:
                age = 0.0
            alive = _pid_alive(holder.get("pid"))
            # Steal only on EVIDENCE of death: past the TTL and the holder pid is gone. A lock we
            # cannot attribute (no readable pid) is only stolen past the hard cap. A live holder
            # is never stolen from before the hard cap, so a slow writer cannot be walked over.
            if holder.get("released"):
                _dbg("lock RECLAIMED from a released tombstone")
                try:
                    os.remove(path)
                    continue
                except OSError:
                    pass
            if (empty and age > QUEUE_LOCK_EMPTY_GRACE) or (
                    age > QUEUE_LOCK_TTL and (alive is False or age > QUEUE_LOCK_HARD_CAP)):
                _dbg("lock STEAL held_by=%s age=%.1fs alive=%s (ttl=%.0f cap=%.0f)"
                     % (holder.get("pid"), age, alive, QUEUE_LOCK_TTL, QUEUE_LOCK_HARD_CAP))
                try:
                    os.remove(path)
                    continue
                except OSError:
                    pass
            if time.time() >= deadline:
                _dbg("lock TIMEOUT waiting behind pid=%s age=%.1fs" % (holder.get("pid"), age))
                sys.exit("ops_queue: queue-write lock held by pid %s for %ds (alive=%s) -- "
                         "another agent is mid-write, retry in a moment"
                         % (holder.get("pid"), int(age), alive))
            time.sleep(delay)
            delay = min(delay * 1.5, 0.25)
            continue
        except OSError as exc:
            sys.exit("ops_queue: cannot take the queue-write lock %s: %s" % (path, exc))


def _release_queue_lock(path):
    """Delete the lock we own. A failed delete is NOT allowed to be silent.

    A waiting writer polls the lock file to judge staleness, and on Windows a file opened without
    FILE_SHARE_DELETE cannot be deleted while that read is in flight -- so the first EACCES here is
    normal and transient, and RETRYING is the fix. Swallowing it is not: measured 2026-10-18, a
    writer finished its save, "exited cleanly", and left the lock in place, so eight writers then
    timed out behind a lock whose owner was already gone (trace: 121s of lock TIMEOUT behind
    pid=5472 alive=False). If the delete still fails, the file is rewritten as a RELEASED tombstone
    so the next writer reclaims it immediately instead of waiting out the age bound.
    """
    if not path:
        return True
    deadline = time.time() + 5.0
    delay = 0.01
    while True:
        try:
            os.remove(path)
            return True
        except OSError as exc:
            if time.time() >= deadline:
                _dbg("lock RELEASE failed %s: %s -- writing a released tombstone" % (path, exc))
                try:
                    with open(path, "w", encoding="utf-8", newline="\n") as f:
                        json.dump({"pid": None, "ts": 0, "released": True}, f)
                except OSError:
                    pass
                sys.stderr.write("ops_queue: WARNING could not delete the queue-write lock %s "
                                 "(%s); marked it released so the next writer reclaims it\n"
                                 % (path, exc))
                return False
            time.sleep(delay)
            delay = min(delay * 1.4, 0.1)


class queue_txn:
    """Serialise a read-modify-write:  with queue_txn(): q = load(); ...; save(q)

    This is the part a unique temp file cannot fix -- see defect 3 above.
    """

    def __enter__(self):
        self.path = _acquire_queue_lock()
        return self

    def __exit__(self, exc_type, exc, tb):
        _release_queue_lock(getattr(self, "path", None))
        return False


def load():
    """Read the queue. A transient parse/share failure is RE-READ, never hand-patched.

    "Extra data: line N" or a sharing violation while another process is mid-replace means this
    read raced a write; the correct response is to wait and re-read (two agents hand-patched the
    data file on 2026-10-18 for exactly this, which is how data gets lost).
    """
    if not os.path.exists(QPATH):
        return {"updated": now(), "source": None, "items": []}
    last = None
    for attempt in range(QUEUE_READ_RETRY):
        try:
            with open(QPATH, encoding="utf-8") as f:
                return json.load(f)
        except json.JSONDecodeError as exc:
            last = "unparseable (%s)" % exc
        except OSError as exc:
            if getattr(exc, "winerror", None) not in (5, 32) and exc.errno not in (
                    errno.EACCES, getattr(errno, "EBUSY", errno.EACCES)):
                raise
            last = "sharing violation (%s)" % exc
        time.sleep(0.25 * (attempt + 1))
    _dbg("load GAVE UP %s: %s after %d re-reads -- exiting WITHOUT writing" % (QPATH, last,
                                      QUEUE_READ_RETRY))
    sys.exit("ops_queue: %s still %s after %d re-reads. DO NOT hand-patch the data file: wait "
             "and re-run, and only if it persists restore from a backup."
             % (QPATH, last, QUEUE_READ_RETRY))


def save(q):
    """Write the queue: validate in memory -> PRIVATE temp -> re-parse the temp -> replace.

    The temp name is unique per writer and lives in the SAME directory as the queue, so
    os.replace stays an atomic same-volume rename. Nothing here can leave a partially written
    document at QPATH, and a failed attempt deletes its own temp instead of littering.
    """
    q["updated"] = now()
    text = json.dumps(q, indent=1, ensure_ascii=False) + "\n"
    json.loads(text)
    tmp = "%s.%d.%s.tmp" % (QPATH, os.getpid(), uuid.uuid4().hex[:8])
    deadline = time.time() + QUEUE_SAVE_RETRY
    delay = 0.05
    while True:
        try:
            with open(tmp, "w", encoding="utf-8", newline="\n") as f:
                f.write(text)
                f.flush()
                os.fsync(f.fileno())
            with open(tmp, encoding="utf-8") as f:
                json.load(f)
            _dbg("save REPLACE n=%d bytes=%d" % (len(q.get("items", [])), len(text)))
            os.replace(tmp, QPATH)
            return
        except json.JSONDecodeError as exc:
            _discard(tmp)
            sys.exit("ops_queue: private temp re-parsed as invalid JSON (%s) -- live queue left "
                     "untouched" % exc)
        except OSError as exc:
            busy = getattr(exc, "winerror", None) in (5, 32) or exc.errno in (
                errno.EACCES, getattr(errno, "EBUSY", errno.EACCES))
            if busy and time.time() < deadline:
                time.sleep(delay)
                delay = min(delay * 1.5, 0.4)
                continue
            _discard(tmp)
            _dbg("save RAISED %s after %ds of busy-retries -- nothing replaced" % (exc,
                                   int(QUEUE_SAVE_RETRY)))
            raise


def _normalise_eol(text):
    """Store queue text with LF line breaks: a CR is a Windows line ending, never content.

    WHY (defect (c), 2026-10-19): --FLAG-file bytes used to be stored VERBATIM, and PowerShell 5
    Set-Content writes CRLF, so every note typed from a here-string landed in the ledger carrying a
    CR -- measured on the live queue: 326 `notes` + 8 `decline` + 4 `reason` values. The damage is a
    PHANTOM MISMATCH: compare a stored value byte-exactly against the file an agent wrote, or against
    a golden string, and it fails on an INVISIBLE character. The queue FILE is LF-only
    (check_ledger_form.py), so no reader could ever have relied on a CR inside a value. CRLF collapses
    to LF and a lone CR becomes LF too, so stored text holds ZERO CR by construction and ingest and
    backfill agree on ONE predicate. This is the last write path for prose: --notes, --reason and
    --unflag-reason all come through here.
    """
    if text is None:
        return None
    return text.replace("\r\n", "\n").replace("\r", "\n")


def _text_arg(a, flag):
    """Resolve --FLAG / --FLAG-file into text (None when neither is given).

    --FLAG-file reads the file as UTF-8 and stores it with exactly one edit: line breaks become LF
    (_normalise_eol). It exists because PowerShell splits argv at embedded double quotes before
    python sees the command line: --notes/--reason are only safe for simple one-line text.
    """
    inline = getattr(a, flag, None)
    path = getattr(a, flag + "_file", None)
    if inline is not None and path:
        sys.exit("ops_queue: give --%s OR --%s-file, not both" % (flag, flag))
    if path:
        try:
            with open(path, "rb") as f:
                raw = f.read()
        except OSError as exc:
            sys.exit("ops_queue: cannot read --%s-file %r: %s" % (flag, path, exc))
        try:
            return _normalise_eol(raw.decode("utf-8"))
        except UnicodeDecodeError as exc:
            sys.exit("ops_queue: --%s-file %r is not valid UTF-8: %s" % (flag, path, exc))
    return _normalise_eol(inline)


# --- notes APPEND at close; an OPEN item may be BLOCKED for sequencing (defects fixed 2026-10-19) ---
# Both live in the same state machine, so they are documented together:
#   * `done` used to WRITE it["notes"], destroying the dispatcher's premise (measured 2026-10-19: one
#     item closed over 4,408 chars of coordinator premise). The default is now append -- `decline` has
#     always appended under `[declined]`, this generalises that to every transition carrying notes.
#   * `block` refused an OPEN item outright, so "run this only after that one" had no CLI path and a
#     thread was pushed into the low-level queue_txn() helper to write blocked_by by hand. Ordering is
#     ordinary queue data: it now has a command, gated by a written reason instead of a claim.
NOTES_MODES = ("append", "replace")
NOTES_HEADINGS = {"done": "closed", "blocked": "blocked", "claimed": "claimed",
                  "note": "note", "unclaim": "unclaimed"}
# Written by a transition but NOT evidence the caller supplied, so they must not silence the
# "this transition records no evidence" line on a bare close (see _set_inner's `carried`).
PROVENANCE_KEYS = ("closed_by", "closed_ts")
# Under this length a closing note is too generic to dedupe safely ("done" is a substring of most
# premises); above it, byte-identical text means the SAME close was retried, not that there is news.
NOTES_DEDUPE_MIN = 24


def _merge_notes(existing, incoming, status, mode):
    """Fold closing text into it["notes"] WITHOUT destroying what is already there. -> (text, [report])

    WHY THIS EXISTS: the notes field is where the dispatch premise lives -- addresses, the predicate a
    count was taken under, the MAP line and retail-byte citations. That is the EVIDENCE; the closing
    text is an addition to it, so append is the default and `--notes-mode replace` is the explicit
    escape hatch, which says out loud how many characters it discards. A byte-identical retry of the
    same closing text is NOT appended twice, so re-running a close whose READBACK you could not see
    cannot double-stamp the item.
    """
    old = existing or ""
    new = incoming or ""
    if not new:
        return old, []
    if mode == "replace":
        if old:
            return new, ["NOTES mode=replace: DISCARDED %d chars of prior notes (the dispatch "
                         "premise) -- this is the lossy path, kept only as an explicit escape hatch"
                         % len(old)]
        return new, []
    if not old:
        return new, ["NOTES: no prior notes on this item, storing the text as-is"]
    if len(new.strip()) >= NOTES_DEDUPE_MIN and new in old:
        return old, ["NOTES: closing text already present VERBATIM (%d chars) -- NOT duplicated, so a "
                     "retried close cannot double-append" % len(new)]
    head = NOTES_HEADINGS.get(status, status)
    return ("%s\n\n[%s] %s" % (old, head, new),
            ["NOTES: kept %d chars of existing notes and appended %d under [%s]"
             % (len(old), len(new), head)])


def _prereq_ids(a, q):
    """Parse --blocked-by into a list of ids and prove each one exists. -> [id]

    Fails CLOSED on a dangling prerequisite: a sequence pointing at a typo or a renamed id can never
    be released, because nobody can tell when it is done. Shared by BOTH block paths so the flag can
    never be silently dropped -- `done` used to drop --reason the same way, with rc=0 and no READBACK.
    """
    prereq = []
    for piece in (getattr(a, "blocked_by", None) or "").split(","):
        pid = piece.strip()
        if pid and pid not in prereq:
            prereq.append(pid)
    if a.id in prereq:
        sys.exit("ops_queue: %s cannot be blocked by itself" % a.id)
    known = {x["id"] for x in q["items"]}
    unknown = [p for p in prereq if p not in known]
    if unknown:
        sys.exit("ops_queue: --blocked-by names unknown id(s) %s on %s -- a sequence that points at "
                 "nothing never unblocks. Check the ids with `status --all`."
                 % (", ".join(unknown), a.id))
    return prereq


def _blocked_by_ids(it):
    """CANONICAL SHAPE = a LIST of prerequisite ids. Readers accept the legacy shape too. -> [id]

    WHY (defect (e), 2026-10-19): both block paths write a list, but a hand-written queue_txn() edit
    left a bare STRING on the live queue (measured: 1 row of the 63 that carry the field). A reader
    written as `it.get("blocked_by") or []` hands that str to ",".join(), which renders
    "t,-,s,-,e,-,q..." -- an unreadable row, which is worse than a missing one because it still looks
    like data. Splitting a string on a comma matches how --blocked-by is typed. Writers normalise a
    legacy row on its NEXT write; history is never rewritten blind.
    """
    raw = it.get("blocked_by")
    if not raw:
        return []
    pieces = raw.split(",") if isinstance(raw, str) else list(raw)
    out = []
    for piece in pieces:
        pid = str(piece).strip()
        if pid and pid not in out:
            out.append(pid)
    return out


def _seq_block(a, q, it, reason, notes):
    """OPEN -> BLOCKED for sequencing: no claim, no owner change, blocked_by/blocked_via recorded.

    WHY THIS EXISTS: a sequence is not a claim and not a decision about the work, so it needs a
    REASON (the same _min_reason() bar the lock adjudication uses) rather than an owner.
    `done`/`decline` on an open item are still refused -- those record who did the work, and that is
    exactly the invariant the claim-first rule protects. Prerequisite ids are checked against the
    queue: a sequence pointing at a typo can never be released, because nobody can tell when it is
    done. Owner is deliberately NOT touched (a block must not fabricate a claim); a stale owner stamp
    on an open item is preserved in blocked_prev_owner instead of being silently cleared.
    """
    text = (reason or "").strip()
    bar = _min_reason()
    if len(text) < bar:
        sys.exit("ops_queue: blocking an OPEN item %s is SEQUENCING and needs --reason/--reason-file "
                 "of at least %d characters (got %d). Name the prerequisite or the external wait that "
                 "holds it -- a block with no reason is a TODO hiding as a decision. To work the item "
                 "instead: claim %s --who %s."
                 % (a.id, bar, len(text), a.id, a.who))
    prereq = _prereq_ids(a, q)
    prev_owner = it.get("owner")
    it["status"] = "blocked"
    it["updated"] = now()
    it["reason"] = reason
    it["blocked_by"] = prereq
    it["blocked_via"] = a.who
    it["blocked_at"] = now()
    if prev_owner:
        it["blocked_prev_owner"] = prev_owner
    reports = []
    if notes:
        merged, reports = _merge_notes(it.get("notes"), notes, "blocked",
                                       getattr(a, "notes_mode", None) or "append")
        it["notes"] = merged
    save(q)
    print("%s -> blocked (SEQUENCED, NOT claimed -- blocked_by=%s via %s)"
          % (a.id, ",".join(prereq) if prereq else "(no prerequisite item named)", a.who))
    for line in reports:
        print("  " + line)
    if not prereq:
        print("  NOTE: no --blocked-by prerequisite was named, so nothing releases this "
              "automatically -- `unblock %s --who WHO --reason ...` when the wait is over." % a.id)
    verify_readback(a.id, "reason", reason)
    verify_readback(a.id, "blocked_by", prereq)
    verify_readback(a.id, "blocked_via", a.who)
    if notes:
        verify_readback(a.id, "notes", it["notes"])


def verify_readback(ident, key, expected):
    """Prove the note landed: re-read the queue file from DISK and compare.

    Prints the STORED length plus a short preview taken from the re-read file.
    Any mismatch (silent argv truncation, failed write) is a hard error.
    """
    got = find(load(), ident).get(key)
    if got != expected:
        # This is the line that WOULD mean a lost update: the writer's own re-read cannot find what
        # it just saved. Logged before exiting so the interleaving shows it, and deliberately NOT
        # retried -- a mismatch is evidence, not a hiccup to wait out.
        _dbg("READBACK MISMATCH %s[%s]: wrote %d chars, disk holds %r"
             % (ident, key, len(expected), (got or "")[:80]))
        sys.exit("ops_queue: WRITE MISMATCH on %s[%s]: wrote %d chars, file holds %r"
                 % (ident, key, len(expected), got))
    print("  READBACK %s: stored_len=%d (re-read from %s) preview=%r"
          % (key, len(got), os.path.basename(QPATH), got[:70]))


def find(q, ident):
    for it in q["items"]:
        if it["id"] == ident:
            return it
    sys.exit("ops_queue: no such id %r -- run `status` to list" % ident)


def cmd_note(a):
    """Append prose to an item WITHOUT a state transition. A note is not a decision.

    WHY THIS EXISTS (defect (f); reported 2026-10-19 08:00): the thread that added the G5 guard arm
    had to attach a warning to an OPEN, UNOWNED, lock-flagged item, and the only commands that
    append notes losslessly (claim/done/block) are transitions. It got the append by faking a state
    transition -- `block --blocked-by` then `unblock` in one turn -- which is lossless for the NOTES
    but not for the item: it left blocked_via/blocked_at/unblocked_from_blocked_by on a row nobody
    ever held. A note-only path must never require that.

    WHAT IT DOES NOT TOUCH, and why that is the point: status, owner and `updated` stay exactly as
    they were, and this is checked after the write rather than assumed. `updated` is the age
    _claim_takeover_block reads, so a third party appending a note would otherwise refresh a dead
    agent's claim and strand the work -- the exact failure takeover exists to fix. Attribution lives
    in noted_by/noted_at/note_count instead, and only when text actually landed: a byte-identical
    retry dedupes in _merge_notes and leaves the row EXACTLY as it was.
    """
    text = _text_arg(a, "notes")
    if not text:
        sys.exit("ops_queue: note %s needs --notes or --notes-file -- an empty note is a no-op that "
                 "would print a READBACK line for nothing stored." % a.id)
    with queue_txn():
        q = load()
        it = find(q, a.id)
        before = (it.get("status"), it.get("owner"), it.get("updated"))
        old = it.get("notes") or ""
        merged, reports = _merge_notes(old, text, "note",
                                       getattr(a, "notes_mode", None) or "append")
        landed = merged != old
        it["notes"] = merged
        if landed:
            it["noted_by"] = a.who
            it["noted_at"] = now()
            it["note_count"] = int(it.get("note_count") or 0) + 1
        # APPEND RE-CLASSIFIES: prose added to an already-open row is read by the gate on the
        # next run, so the predicate is re-asked HERE and an ABSENT flag healed. An explicit
        # False is an adjudication and is never overwritten. `updated`/status/owner untouched.
        healed = _stamp_if_the_gate_says(it) if landed else None
        save(q)
    print("%s: %s (status=%s owner=%s UNCHANGED -- a note is not a transition)"
          % (a.id, "note appended by " + a.who if landed else
             "NOTES UNCHANGED: this text is already on the item verbatim, so nothing was stamped",
             before[0], before[1]))
    for line in reports:
        print("  " + line)
    verify_readback(a.id, "notes", merged)
    if landed:
        verify_readback(a.id, "noted_by", a.who)
    after = find(load(), a.id)
    now_state = (after.get("status"), after.get("owner"), after.get("updated"))
    if now_state != before:
        sys.exit("ops_queue: `note` MOVED the state machine on %s: %s -> %s. A note is not a "
                 "transition -- this is a bug and the note just written cannot be trusted."
                 % (a.id, before, now_state))
    print("  STATE UNCHANGED: status=%s owner=%s updated=%s" % now_state)
    if healed:
        print("  FLAG HEALED by the append: requires_build_lock=true, implied_by=%s. The "
              "appended text is what the gate matches; leaving the flag absent here is what "
              "made the gate RED under another thread's feet." % healed)
    _print_gate_verdict(find(load(), a.id), "note")


def lock_state():
    """The build lock as the FILE reports it. The semantics of held/stale are UNCHANGED on purpose:
    `stale` is the takeover valve that `acquire` obeys, and every enforcement path keys off `held`.

    What is ADDED is the wording, because `{"stale": false}` alone was read for months as "someone is
    working". It is not: it is an age comparison. Liveness is a separate question -- see
    _lock_liveness(), which `lock status` reports and no enforcement path reads.
    """
    if not os.path.exists(LOCK):
        return {"held": False}
    try:
        with open(LOCK, encoding="utf-8") as f:
            d = json.load(f)
    except Exception:
        return {"held": True, "corrupt": True, "path": LOCK}
    age = time.time() - float(d.get("ts", 0))
    d["age_s"] = int(age)
    d["stale"] = age > LOCK_TTL
    d["held"] = not d["stale"]
    d["age_note"] = ("stale/held are AGE comparisons against the %ds TTL. `stale` is the TAKEOVER "
                     "VALVE, not proof that the holder died; `stale: false` is not proof that it "
                     "lives. Liveness is the `liveness` block in `lock status`, measured from the "
                     "process tree.") % int(LOCK_TTL)
    d["pid_note"] = ("pid is the `lock acquire` process, which exits within milliseconds. It is "
                     "NEVER a liveness signal: a live pid here proves nothing about a sweep and a "
                     "dead one proves nothing about the holder.")
    return d


def cmd_lock(a):
    st = lock_state()
    if a.op == "status":
        out = dict(st)
        if st.get("who"):
            out["liveness"] = _lock_liveness(st)
        print(json.dumps(out, indent=1))
        if "liveness" in out:
            print(_lock_liveness_lines(out["liveness"]))
        return
    if a.op == "acquire":
        if st.get("held"):
            lv = _lock_liveness(st)
            sys.exit("BUILD LOCK HELD by %s for %ss -- serialize (see AGENTS.md: never two sweeps). "
                     "Its liveness reads %s: %s. Poll `lock status`; the TTL is the only valve."
                     % (st.get("who"), st.get("age_s"), lv["verdict"],
                        "; ".join(lv["proofs"]) or "no signal"))
        if os.path.exists(LOCK):
            # Past the TTL: the valve opened by itself and this acquire is the sanctioned takeover.
            # Report what the previous holder looked like BEFORE overwriting the evidence -- advisory
            # only. Nothing here auto-steals: TTL is still the only thing that got us this far.
            prev = _lock_liveness(st)
            print("  NOTE: taking over a lock %ds past nothing -- its age alone crossed the %ds TTL. "
                  "Previous holder %s read %s (%s). If that agent is in fact still alive you are now "
                  "running TWO sweeps on the shared <cache>/build/<basename>.obj, which yields a "
                  "FALSE DIFF rather than a crash -- probe its process tree first: %s"
                  % (int(st.get("age_s") or 0), int(LOCK_TTL), st.get("who"), prev["verdict"],
                     "; ".join(prev["proofs"]) or "no signal", prev["probe_hint"]))
        payload = {"who": a.who, "ts": time.time(), "pid": os.getpid(),
                   "pid_role": "the `lock acquire` process itself -- it exits within milliseconds "
                               "and is NEVER a liveness signal",
                   "holder_handle": _ancestor_chain(),
                   "handle_role": "ancestors of the acquirer, nearest first, each bound to its "
                                  "creation time so a recycled pid cannot impersonate it. `lock "
                                  "status` re-checks them; only the NEAREST can prove liveness, "
                                  "because session-level ancestors live for the whole boot"}
        hb = getattr(a, "heartbeat_dir", None)
        if hb:
            payload["heartbeat_dir"] = os.path.abspath(hb)
        with open(LOCK, "w", encoding="utf-8", newline="\n") as f:
            json.dump(payload, f, indent=1)
        print("lock acquired by", a.who)
        hh = payload["holder_handle"]
        print("  holder handle: %s"
              % (", ".join("%s pid=%s" % (h.get("name"), h.get("pid")) for h in hh)
                 or "UNAVAILABLE (the process tree could not be read at acquire time) -- `lock "
                    "status` will not be able to prove liveness from identity for this hold"))
        return
    if a.op == "touch":
        # Opt-in heartbeat: refreshes ts so a legitimately long run is not read as abandoned. It is the
        # ONLY way the lock file itself can carry a liveness signal, and it stays ADVISORY -- touching
        # does not make a holder steal-proof, because an alive-but-stuck holder must stay stealable.
        if not os.path.exists(LOCK):
            sys.exit("ops_queue: no build lock to touch -- `lock acquire --who %s` first" % a.who)
        if st.get("who") != a.who:
            sys.exit("ops_queue: the build lock is held by %s, not %s -- only the holder may refresh "
                     "its heartbeat" % (st.get("who"), a.who))
        try:
            with open(LOCK, encoding="utf-8") as f:
                d = json.load(f)
        except Exception as exc:
            sys.exit("ops_queue: the lock file will not parse (%s) -- refusing to touch it" % exc)
        d["ts"] = time.time()
        d["touch_count"] = int(d.get("touch_count") or 0) + 1
        d["touched_at"] = now()
        with open(LOCK, "w", encoding="utf-8", newline="\n") as f:
            json.dump(d, f, indent=1)
        print("lock touched by %s -- age reset, heartbeat #%d" % (a.who, d["touch_count"]))
        return
    if a.op == "release":
        if not os.path.exists(LOCK):
            print("lock already free")
            return
        if st.get("who") != a.who and not a.force:
            sys.exit("lock is held by %s, not %s (use --force to steal)" % (st.get("who"), a.who))
        os.remove(LOCK)
        print("lock released")


def cmd_seed_md(a):
    with queue_txn():
        _cmd_seed_md(a)


def _cmd_seed_md(a):
    q = load()
    have = {it.get("addr") for it in q["items"]}
    txt = open(a.md, encoding="utf-8", errors="replace").read().splitlines()
    sect, added, seen = "", 0, 0
    for line in txt:
        m = re.match(r"^##\s+([A-Z])[\.\s]", line)
        if m:
            sect = m.group(1)
            continue
        if a.section and sect != a.section:
            continue
        c = [x.strip() for x in line.strip().strip("|").split("|")]
        if len(c) < 6 or not re.fullmatch(r"\d+", c[0] or ""):
            continue
        addr = c[1].strip("`")
        if not addr.lower().startswith("0x"):
            continue
        seen += 1
        if addr.lower() in have:
            continue
        size = c[2].strip("`")
        owner = c[3]
        ps2 = c[4].strip("`")
        state = c[5]
        floor = c[6] if len(c) > 6 else ""
        cohort = c[7] if len(c) > 7 else ""
        added += 1
        have.add(addr.lower())
        q["items"].append({
            "id": "bm-" + addr.lower().replace("0x", ""),
            "kind": "byte-match",
            "status": "open",
            "pc_addr": addr.lower(),
            "og_size": size,
            "owner_tu": owner,
            "ps2_name": ps2,
            "state": state,
            "floor": floor,
            "tu_backend": cohort,
            "band_section": sect,
            "source": os.path.basename(a.md),
            "notes": "",
            "owner": None,
            "updated": now(),
        })
        if a.top and added >= a.top:
            break
    q["source"] = os.path.basename(a.md)
    save(q)
    print("seeded %d new byte-match items from %s (rows seen %d, queue now %d)"
          % (added, os.path.basename(a.md), seen, len(q["items"])))


def cmd_add(a):
    with queue_txn():
        _cmd_add(a)


def _cmd_add(a):
    q = load()
    if any(it["id"] == a.id for it in q["items"]):
        sys.exit("ops_queue: id %s already present" % a.id)
    # THE KIND GATE. argparse already narrowed --kind from a snapshot of the file (mintable_kinds);
    # this re-asks the same predicate inside the write lock, on the rows as they are NOW, because a
    # snapshot can be stale or unreadable and a refusal must never depend on which read won.
    _mint_check(a.kind, q, "add")
    notes = _text_arg(a, "notes")
    it = {"id": a.id, "kind": a.kind, "status": "open", "target": a.target,
          "notes": notes or "", "owner": None, "updated": now()}
    for k in ("tu", "addr", "size", "ps2"):
        v = getattr(a, k)
        if v:
            it[k] = v
    # CORRECT BY CONSTRUCTION, AND ANSWERED BY THE GATE. Every queue defect of this class started as
    # an item added without the lock flag and detected only later -- the gate caught the coordinator's
    # OWN item minutes after it was written, and until 2026-10-19 `add` asked a DIFFERENT question
    # than the gate did, so it could not even see that. So a new row is now classified by the gate's
    # own predicate, on the row as it will be stored, and the verdict is PRINTED whether or not a flag
    # is written. An absent flag with no warning is the failure being removed.
    #
    # THE STAMP IS STILL NOT A DECISION. Prose cannot tell "run a sweep" from "NEVER run a sweep
    # here", so an item that merely TELLS its worker not to touch a compile tool is stamped anyway
    # (measured on 6 of 6 coordinator-authored items, each then needing an adjudication).
    # Over-claiming only under-parallelises, so the stamp stays the default; the author makes the
    # decision AT BIRTH with --unflag-reason, under the same bar `unflag` and the gate apply.
    unflag_reason = _text_arg(a, "unflag_reason")
    if unflag_reason is not None:
        errs = _adjudicate_lock_free(it, unflag_reason, "add", "add --unflag-reason")
        if errs:
            sys.exit("ops_queue: --unflag-reason for %s REFUSED -- %s The item was NOT added."
                     % (a.id, " ".join(errs)))
        q["items"].append(it)
        save(q)
        print("added", a.id)
        print("  ADJUDICATED LOCK-FREE at birth: requires_build_lock=false with the reason recorded. "
              "This OVERRIDES the add-time stamp the predicate would otherwise have written. The "
              "gate must agree -- python tools/check_queue_lock_flag.py --check-id %s (0 lock-free / "
              "3 needs the lock / 4 undecidable)." % a.id)
        _print_gate_verdict(it, "add")
        if notes:
            verify_readback(a.id, "notes", notes)
        return
    # THE VERDICT IS TAKEN BEFORE THE STAMP, ON THE ROW AS IT WILL BE STORED. That is the exact
    # question the gate asks about an unstamped row; printing the answer AFTER stamping would
    # always read verdict=OK (flag set) and prove nothing. This printed line is the whole point of
    # the fix: `add` can no longer be quiet about text the gate calls FATAL.
    v, needs, d = _gate_verdict(it)
    implied = ",".join(d["implied_by"]) or None
    print("  GATE VERDICT %s (as added, flag not yet written): verdict=%s must_hold_build_lock=%s "
          "implied_by=%s -- this is the SAME verdict check_queue_lock_flag.py prints"
          % (a.id, v, needs, implied or "(nothing)"))
    if needs:
        it["requires_build_lock"] = True
        it["lock_flag_reason"] = ("stamped at add() time on the gate's verdict %s (implied_by=%s); "
                              "over-claiming only under-parallelises" % (v, implied or "-"))
    q["items"].append(it)
    save(q)
    print("added", a.id)
    if needs:
        print("  NOTE: requires_build_lock=true because the GATE says so (verdict %s, implied_by=%s; "
              "the gate reads kind + notes + reason + target, so it sees more than the old "
              "add-time table did). If that is wrong, adjudicate it: python tools/ops_queue.py "
              "unflag %s --who WHO --reason \"why it may run beside a sweep\" (at least %d "
              "characters, and never on a compile-kind item). If this item is ABOUT the lock "
              "mechanism it cannot be flag-cleared quietly -- add a reasoned entry to "
              "docs/evidence/_audit/queue_lock_exempt.json instead."
              % (v, implied, a.id, _min_reason()))
    if notes:
        verify_readback(a.id, "notes", notes)


def cmd_status(a):
    q = load()
    bys, byk = {}, {}
    for it in q["items"]:
        bys[it["status"]] = bys.get(it["status"], 0) + 1
        byk[it["kind"]] = byk.get(it["kind"], 0) + 1
    print("queue %s -- %d items" % (os.path.relpath(QPATH, ROOT), len(q["items"])))
    print("  by status:", " ".join("%s=%d" % kv for kv in sorted(bys.items())))
    print("  by kind  :", " ".join("%s=%d" % kv for kv in sorted(byk.items())))
    print("  build lock:", json.dumps(lock_state()))
    dec = [it for it in q["items"] if it["status"] == "declined"]
    if dec:
        print("  DECLINED (permanent, NOT open work -- re-open with `reinstate`, never by editing the "
              "status by hand):")
        for it in dec if a.all else dec[:10]:
            why = it.get("decline") or "(no structured reason recorded)"
            print("    %-40s %s" % (it["id"], str(why)[:110]))
        if len(dec) > (10 if not a.all else len(dec)):
            print("    ... %d more, use --all" % (len(dec) - 10))
    blk = [it for it in q["items"] if it["status"] == "blocked"]
    if blk:
        # Blocked items are otherwise INVISIBLE here (only OPEN rows are listed), which is how a
        # sequence somebody wrote by hand became indistinguishable from a permanent hold. Release
        # with `unblock`, never by editing the status.
        print("  BLOCKED (sequenced or held -- NOT open work):")
        for it in blk if a.all else blk[:10]:
            by = _blocked_by_ids(it)
            why = it.get("reason") or "(no reason recorded)"
            print("    %-40s %-26s %s" % (it["id"], ("after " + ",".join(by))[:26], str(why)[:80]))
        if len(blk) > (10 if not a.all else len(blk)):
            print("    ... %d more, use --all" % (len(blk) - 10))
    rows = [it for it in q["items"] if it["status"] == "open"]
    if not a.all:
        rows = rows[:15]
    for it in rows:
        tgt = it.get("ps2_name") or it.get("target") or it["id"]
        print("  [%s] %-22s %-11s %s%s" % (it["kind"], it["id"], (it.get("pc_addr") or "-"),
                                           str(tgt)[:60],
                                           ("  @" + it["owner_tu"][:34]) if it.get("owner_tu") else ""))
    # Read-only advisory. A claimed item nobody owns any more is invisible above (only OPEN rows are
    # listed), which is how a claimed=N figure stayed fiction for 13 hours.
    stranded = _stranded_claims(q)
    if stranded:
        stranded.sort(reverse=True)
        print("  STRANDED (claimed, no sign of life for >= %dm -- re-dispatch with "
              "`claim ID --who WHO [--takeover]`, which records prev_owner):"
              % int(TAKEOVER_AGE // 60))
        for age, iid, owner in stranded[:10]:
            print("    %5dm  %-44s was %s" % (int(age) // 60, iid, owner))
        if len(stranded) > 10:
            print("    ... %d more" % (len(stranded) - 10))


# COMPILE_KINDS and ADJUDICATION_MIN_REASON are READ FROM THE GATE (see compile_kinds()/_min_reason()
# above). This file deliberately holds no literal copy of either: the September repair rotted because
# a rule lived twice, and the 40 below used to be one of the two copies.
EXEMPT_PATH = os.environ.get("OPS_QUEUE_EXEMPT") or os.path.join(
    ROOT, "docs", "evidence", "_audit", "queue_lock_exempt.json")
_EXEMPT_CACHE = {}
_EXEMPT_ERRORS = []


def _exempt_ids(force=False):
    """The gate's audited allowlist, read THROUGH the gate's own loader so a malformed entry cannot
    parse here and be silently ignored there. Cached per path; --fail-closed on any error.

    The allowlist exists because an item that is ABOUT the lock mechanism necessarily quotes it, and
    gating such an item deadlocks the queue against itself. It is not an anonymous bypass: every
    entry is printed in full on every gate run, a reasonless or stale entry is FATAL there, and
    --max-exempt bounds the size. An UNREADABLE allowlist exempts NOTHING.
    """
    g = _gate()
    if EXEMPT_PATH in _EXEMPT_CACHE and not force:
        return _EXEMPT_CACHE[EXEMPT_PATH]
    try:
        entries, errs = g.load_exempt(EXEMPT_PATH)
    except Exception as exc:                     # noqa: BLE001 - fail CLOSED, exempt nothing
        entries, errs = [], ["ALLOWLIST_UNREADABLE: %s" % exc]
    del _EXEMPT_ERRORS[:]
    _EXEMPT_ERRORS.extend(errs)
    ids = {e.get("id") for e in entries if isinstance(e, dict) and e.get("id")}
    _EXEMPT_CACHE[EXEMPT_PATH] = ids
    return ids


def _gate_verdict(it):
    """THE one call. -> (verdict, needs_build_lock, detail), answered by check_queue_lock_flag.

    Every lock question in this file goes through here. There is no second predicate to drift.
    """
    return _gate().lock_verdict(it, _exempt_ids())


def _print_gate_verdict(it, action):
    """Print the GATE's own verdict on this row, so a command cannot report success while the gate
    would call the same stored text FATAL. The wording is the gate's verdict string verbatim."""
    v, needs, d = _gate_verdict(it)
    print("  GATE VERDICT %s: verdict=%s must_hold_build_lock=%s flag=%s implied_by=%s%s"
          % (it.get("id"), v, needs, d["flag"],
             ",".join(d["implied_by"]) or "(nothing)",
             "" if d["allowlisted"] else ""))
    return v, needs, d


def _stamp_if_the_gate_says(it):
    """Heal an ABSENT flag from the gate's verdict. Returns the reason string, or None.

    Only an ABSENT flag is ever healed, and only upward to True. An explicit False is an
    ADJUDICATION with a name and a reason attached and this function will not overwrite it -- that is
    what `unflag` is for. This is what stops an `add`-clean item from becoming a red gate three
    commands later when someone APPENDS prose (measured 2026-10-19 09:11: `note` on a live,
    already-open item re-classified it and nobody was told).
    """
    if "requires_build_lock" in it:
        return None
    v, needs, d = _gate_verdict(it)
    if not needs:
        return None
    it["requires_build_lock"] = True
    it["lock_flag_reason"] = ("stamped by ops_queue on the gate's verdict %s (implied_by=%s); "
                              "over-claiming only under-parallelises" % (v, ",".join(d["implied_by"])))
    return ",".join(d["implied_by"]) or v


def needs_build_lock(it):
    """THE answer, delegated to the gate. True when an item may not run beside a compile sweep.

    This function used to be the second copy of the rule: it read KIND + `requires_build_lock` +
    the reason bar itself, over a narrower prose question than the gate asked, so the two components
    could and did disagree about the same stored row. It is now a call into
    tools/check_queue_lock_flag.lock_verdict(), which is the same call the gate's report is built
    from, so `claim`/`next`/`lock` here and the gate's PASS/FAIL cannot diverge by construction.

    What `None` (an ABSENT flag) means, decided explicitly because the item demanded a decision:
    "nobody adjudicated this row". It stays a LEGAL state for exactly one reason -- the single
    predicate is now asked at BIRTH (`add`) and on EVERY append (`note`/`claim`/`done`/`block`), and
    each of those heals an absent flag when the gate says needs-lock. A row can still reach None by
    being hand-written into the JSON, and for those the gate's fail-closed classes stay FATAL: an
    absent flag on lock-implied prose is A_LOCK_IMPLIED, and the dispatch answer is NEEDS THE LOCK.
    """
    return bool(_gate_verdict(it)[1])
def _adjudicate_lock_free(it, reason, who, source):
    """Validate an explicit "this item may run beside a sweep" decision. -> list of errors, [] = ok.
    On success it MUTATES `it` and returns nothing to apply -- the caller still owns save().

    Every route to `requires_build_lock: False` is fail-closed here, because the dangerous direction is
    UNDER-claiming: two sweeps share <cache>/build/<basename>.obj and the loser gets a FALSE DIFF.
      * no reason of >= _min_reason() chars             -> refused (and a bare False stays fail-closed)
      * compile-kind item                              -> refused: KIND beats prose, dispatch-gate
        rule 3. Its prose saying "never compile" does not make a byte-match item not a byte-match item.
      * already on the audited allowlist               -> refused: an item ABOUT the lock mechanism is
        decided in queue_lock_exempt.json, where the reason is printed in full on every gate run and a
        stale entry is fatal. A flag flip here would move the decision out of the audited file.
    Deliberately does NOT touch it["updated"]: that stamp is the CLAIM age the takeover rule measures,
    and an unrelated coordinator write would silently postpone redispatching a stranded item. The
    adjudication is dated by lock_flag_adjudicated_at instead.
    """
    errs = []
    text = (reason or "").strip()
    bar = _min_reason()
    if len(text) < bar:
        errs.append("no adjudication reason of at least %d characters (got %d). An explicit False "
                    "without a substantive reason FAILS CLOSED and still needs the build lock; this is "
                    "the same bar tools/check_queue_lock_flag.py applies to call an item "
                    "OK_ADJUDICATED_FREE." % (bar, len(text)))
    if it.get("kind") in compile_kinds():
        errs.append("kind=%s is compile work BY DEFINITION (kind beats prose), so no reason can "
                    "adjudicate it lock-free -- it runs match_function_2 / verify_tu / a sweep whatever "
                    "its notes say." % it.get("kind"))
    if it.get("id") in _exempt_ids():
        errs.append("it is on the audited allowlist (%s), where an item that is ABOUT the lock is "
                    "decided with a printed reason -- flipping the flag here would move that decision "
                    "out of the audited file." % os.path.relpath(EXEMPT_PATH, ROOT))
    if errs:
        return errs
    it["requires_build_lock"] = False
    it["lock_flag_reason"] = text
    it["lock_flag_adjudicated_by"] = who or "unknown"
    it["lock_flag_adjudicated_at"] = now()
    it["lock_flag_adjudicated_via"] = source
    return []


def _adjudicate_build_work(it, reason, who, source):
    """Validate an explicit "this item DOES need the lock" decision. -> list of errors, [] = ok.
    On success it MUTATES `it` and returns nothing to apply -- the caller still owns save().

    The mirror of _adjudicate_lock_free(), and the only route that SETS the stamp after birth:
    measured 2026-10-19, `unflag` existed and nothing did the opposite, so a row that KIND and the
    gate's prose table both missed at birth (a `rename`/`housekeeping` item whose target names
    `include/Foo.h:27`) stayed UNSTAMPED forever and could only be repaired by hand-editing the live
    document. Under-claiming is the dangerous direction -- two sweeps share
    <cache>/build/<basename>.obj and the loser gets a FALSE DIFF -- so every stamp this writes
    carries a name, a time and a reason, exactly like every un-stamp.

    Refusals, symmetric with the un-claiming direction but cut for THIS one:
      * no reason of >= _min_reason() chars    -> refused. A stamp moves the row OUT of lock-free
        dispatch, so it needs a named reason the same way clearing one does.
      * the row is ALREADY stamped truthy      -> refused as a NO-OP: it would rewrite
        lock_flag_adjudicated_by/at/via on a decision nobody is making, and the READBACK would print
        a fresh adjudication that never happened.
      * already on the audited allowlist       -> refused: a stamped exempt row IS the
        ALLOWLIST_FLAG_CONFLICT the gate reports, and an item that is ABOUT the lock is decided in
        queue_lock_exempt.json, where its reason is printed in full on every run.
    KIND deliberately does NOT refuse here. "Kind beats prose" cuts toward MORE locking, and an
    unstamped compile-kind row is exactly what this command repairs -- refusing it would keep the
    corpus under-claimed, which is the unsafe side.
    Like _adjudicate_lock_free this does NOT touch it["updated"]: that stamp is the CLAIM age the
    takeover rule measures, and an unrelated coordinator write would postpone redispatching a
    stranded item. The adjudication is dated by lock_flag_adjudicated_at instead. An explicit reason
    REPLACES the auto-stamp text `_stamp_if_the_gate_says()` writes, which is the point: a human has
    now said which tree the row writes.
    """
    errs = []
    text = (reason or "").strip()
    bar = _min_reason()
    if len(text) < bar:
        errs.append("no adjudication reason of at least %d characters (got %d). A stamp withholds the "
                    "row from lock-free dispatch, so it needs a substantive reason naming what it "
                    "writes; this is the same bar tools/check_queue_lock_flag.py applies to call an "
                    "item OK." % (bar, len(text)))
    fs, raw = _gate().flag_state(it)
    if raw:
        errs.append("it is ALREADY stamped (requires_build_lock=%r, flag_state=%s), so this is a NO-OP "
                    "that would rewrite the adjudication stamps. If the stamp needs explaining, use "
                    "`note %s --who WHO --notes ...`." % (raw, fs, it.get("id")))
    if it.get("id") in _exempt_ids():
        errs.append("it is on the audited allowlist (%s): a stamped allowlist row is the "
                    "ALLOWLIST_FLAG_CONFLICT the gate reports, and an item that is ABOUT the lock is "
                    "decided in that file, not here." % os.path.relpath(EXEMPT_PATH, ROOT))
    if errs:
        return errs
    it["requires_build_lock"] = True
    it["lock_flag_reason"] = text
    it["lock_flag_adjudicated_by"] = who or "unknown"
    it["lock_flag_adjudicated_at"] = now()
    it["lock_flag_adjudicated_via"] = source
    return []


def cmd_flag(a):
    """Stamp an item as lock-required IN THE QUEUE, with who/when/why recorded.

    The missing half of `unflag`. `add` stamps from the gate's verdict at birth and every append
    heals an ABSENT flag, but a row that arrives clean and is later understood to write a compiled
    tree had no way to say so except a hand-edit of ops_queue.json -- which is how 10 spine/rename
    items ended up offered lock-free while a gate run was building those very trees.
    """
    with queue_txn():
        q = load()
        it = find(q, a.id)
        reason = _text_arg(a, "reason")
        errs = _adjudicate_build_work(it, reason, a.who, "flag")
        if errs:
            sys.exit("ops_queue: flag %s REFUSED -- %s" % (a.id, " ".join(errs)))
        save(q)
        got = find(load(), a.id)
        if got.get("requires_build_lock") is not True:
            sys.exit("ops_queue: WRITE MISMATCH on %s[requires_build_lock]: file holds %r"
                     % (a.id, got.get("requires_build_lock")))
        print("%s: adjudicated LOCK-REQUIRED by %s -- requires_build_lock=true (re-read from %s)"
              % (a.id, a.who, os.path.basename(QPATH)))
        verify_readback(a.id, "lock_flag_reason", got["lock_flag_reason"])
        print("  CHECK THE GATE AGREES: python tools/check_queue_lock_flag.py --check-id %s "
              "(exit 0 lock-free / 3 needs the lock)" % a.id)



def cmd_unflag(a):
    """Adjudicate an item lock-free IN THE QUEUE, with who/when/why recorded.

    This is the first-class path for a decision that until now needed a hand-written queue_txn() edit:
    measured 2026-10-19, `add` stamped 6 of 6 coordinator-authored items onto the lock from prose that
    merely TELLS the worker not to touch a compile tool. Over-claiming is safe, so the stamp is right;
    what was missing is an audited way to say "not this one" without anyone editing the live document
    by hand.
    """
    with queue_txn():
        q = load()
        it = find(q, a.id)
        reason = _text_arg(a, "reason")
        errs = _adjudicate_lock_free(it, reason, a.who, "unflag")
        if errs:
            sys.exit("ops_queue: unflag %s REFUSED -- %s" % (a.id, " ".join(errs)))
        save(q)
        got = find(load(), a.id)
        if got.get("requires_build_lock") is not False:
            sys.exit("ops_queue: WRITE MISMATCH on %s[requires_build_lock]: file holds %r"
                     % (a.id, got.get("requires_build_lock")))
        print("%s: adjudicated LOCK-FREE by %s -- requires_build_lock=false (re-read from %s)"
              % (a.id, a.who, os.path.basename(QPATH)))
        verify_readback(a.id, "lock_flag_reason", got["lock_flag_reason"])
        print("  CHECK THE GATE AGREES: python tools/check_queue_lock_flag.py --check-id %s "
              "(exit 0 lock-free / 3 needs the lock)" % a.id)


def cmd_gate(a):
    """Mark an item as needing a USER decision before it may be dispatched.

    Mirror of flag/unflag for the other kind of hold: not "cannot run beside a build", but
    "must not run until the user answers a question". Recorded with who/when/why and re-read from
    disk, because the alternative is hand-editing the live queue document.
    """
    with queue_txn():
        q = load()
        it = find(q, a.id)
        reason = _text_arg(a, "reason")
        if len(reason.strip()) < 40:
            sys.exit("ops_queue: gate %s REFUSED -- the reason must say what is being asked of "
                     "the user, at least 40 characters, got %d" % (a.id, len(reason.strip())))
        it["requires_user_decision"] = True
        it["decision_question"] = reason
        it["decision_by"] = a.who
        it["decision_at"] = now()
        save(q)
        got = find(load(), a.id)
        if got.get("requires_user_decision") is not True:
            sys.exit("ops_queue: WRITE MISMATCH on %s[requires_user_decision]: holds %r"
                     % (a.id, got.get("requires_user_decision")))
        print("%s: USER-DECISION-GATED by %s -- requires_user_decision=true (re-read from %s)"
              % (a.id, a.who, os.path.basename(QPATH)))
        print("  next now withholds it. Clear it only when the user answers, via ops_queue ungate.")


def cmd_ungate(a):
    """Release a user-decision gate, recording what the user actually answered."""
    with queue_txn():
        q = load()
        it = find(q, a.id)
        reason = _text_arg(a, "reason")
        if len(reason.strip()) < 40:
            sys.exit("ops_queue: ungate %s REFUSED -- record what the user decided, at least 40 "
                     "characters" % a.id)
        it["requires_user_decision"] = False
        it["decision_resolved_by"] = a.who
        it["decision_resolved_at"] = now()
        it["decision_resolution"] = reason
        save(q)
        got = find(load(), a.id)
        if got.get("requires_user_decision") is not False:
            sys.exit("ops_queue: WRITE MISMATCH on %s[requires_user_decision]: holds %r"
                     % (a.id, got.get("requires_user_decision")))
        print("%s: gate RELEASED by %s -- requires_user_decision=false (re-read from %s)"
              % (a.id, a.who, os.path.basename(QPATH)))


def _stranded_claims(q):
    """Claimed items whose owner shows NO sign of life for >= TAKEOVER_AGE. [(age_s, id, owner)],
    oldest first.

    ONE definition on purpose. `status` printed this advisory inline, which meant the dispatch path
    (`next`) -- the one an UNATTENDED run actually reads -- could not see stranded work at all: an
    item claimed by an agent that finished or died is invisible to a loop that only offers OPEN rows,
    so it rots silently while `claimed` stays non-zero. Same class of gap as the user-decision gate.
    Measured 2026-10-19: two items sat stranded at 169m and 162m while `next` cheerfully offered
    unrelated work.
    """
    out = []
    for it in q["items"]:
        if it["status"] != "claimed" or not it.get("owner"):
            continue
        age = _parse_ts(it.get("updated"))
        if age is None or age < TAKEOVER_AGE or _owner_signs_of_life(q, it):
            continue
        out.append((age, it["id"], it["owner"]))
    out.sort(reverse=True)
    return out


def cmd_next(a):
    # Dispatch is LOCK-AWARE. The `requires_build_lock` flag existed but was DECORATIVE: no code
    # read it, so `next` handed out compile work mid-sweep and two agents could share
    # <cache>/build/<basename>.obj -- the loser gets a FALSE DIFF, not a crash (measured by
    # hk-queue-lock-flag-is-not-machine-checkable, 2026-10-19). Fail CLOSED: an item that asserts it
    # needs the lock is withheld while ANYONE holds it.
    q = load()
    ls = lock_state()
    held_by = ls.get("who") if ls.get("held") else None
    withheld = []
    gated = []
    for it in q["items"]:
        if it["status"] == "open" and (not a.kind or it["kind"] == a.kind):
            # USER-DECISION GATE. `next` is the dispatch path an unattended run reads, and on
            # 2026-10-19 it returned rename-updir-candidates, whose own notes say USER DECISION and
            # "needs a user OK before renaming". Dispatching that would have an agent rename a
            # symbol on a binding its own row calls [inferred] -- inventing a name, unattended.
            # Gating is on an EXPLICIT field, never on prose: prose detection is exactly the
            # false-positive mechanism that has cost this project several cycles.
            if it.get("requires_user_decision") and not a.include_gated:
                gated.append(it["id"])
                continue
            if held_by and needs_build_lock(it):
                withheld.append(it["id"])
                continue
            print(json.dumps(it, indent=1, ensure_ascii=False))
            if gated:
                print("// %d open item(s) withheld as user-decision-gated: %s"
                      % (len(gated), ", ".join(gated[:6])), file=sys.stderr)
            str_ = _stranded_claims(q)
            if str_:
                print("// %d claimed item(s) STRANDED, owner silent >= %dm: %s  -- re-dispatch with "
                      "`claim ID --who WHO --takeover` when a slot frees; they are invisible to `next` "
                      "until someone takes them back"
                      % (len(str_), int(TAKEOVER_AGE // 60),
                         ", ".join(i for _, i, _ in str_[:5])), file=sys.stderr)
            return
    if gated and not withheld:
        print("nothing dispatchable: %d open item(s) are user-decision-gated and nothing else is "
              "open. Ask the user; do NOT clear the flag to make work appear, it records a real "
              "unanswered question." % len(gated))
        for i in gated[:10]:
            print("  gated: %s" % i)
        return
    if withheld:
        print("nothing lock-free open: %d lock-required item(s) WITHHELD while the build lock is held "
              "by %s. Poll `python tools/ops_queue.py lock status` until held:false. NEVER pass "
              "--force and NEVER delete the lock file. First withheld: %s"
              % (len(withheld), held_by, withheld[0]))
        return
    print("nothing open")


def _parse_ts(text):
    """Age in seconds of an item timestamp, or None when it cannot be told.

    A missing or garbage stamp must NOT be read as ts=0 -- that makes the claim look 57 years old
    and every age rule passes. Same trap that made an unreadable write lock look ancient.
    """
    try:
        dt = datetime.datetime.strptime(text, "%Y-%m-%d %H:%M:%S")
    except (TypeError, ValueError):
        return None
    return max(0.0, time.time() - dt.timestamp())


def _owner_signs_of_life(q, it):
    """Evidence that the CURRENT owner of `it` is still working; a list of strings, empty meaning
    no evidence either way.

    There is no process to probe. An agent outlives every `ops_queue.py` invocation it makes, so a
    pid recorded at claim time is dead within seconds and says nothing about the agent; and
    `os.kill(pid, 0)` is not even a probe on Windows (it is TerminateProcess). What an ACTIVE agent
    does leave behind is recent transitions on its own items and a held build lock, so that is the
    evidence. A pid that is ALIVE still counts, because it means the owner's own CLI is running
    right now; a dead or unknown pid is never treated as proof of death.
    """
    owner = it.get("owner")
    if not owner:
        return []
    signs = []
    # Same helper the BUILD-LOCK liveness report uses -- one definition of "this owner is moving", so
    # the claim rule and the lock report cannot drift into disagreeing about the same agent.
    fresh = _fresh_owner_transitions(q, owner, exclude_id=it["id"])
    if fresh:
        age, iid = fresh[0]
        signs.append("%s touched %s %ds ago" % (owner, iid, int(age)))
    for key in ("owner_pid", "claim_pid"):
        if _pid_alive(it.get(key)) is True:
            signs.append("%s=%s is a live process" % (key, it.get(key)))
    st = lock_state()
    if st.get("held") and st.get("who") == owner:
        signs.append("%s holds the BUILD lock (age %ss)" % (owner, st.get("age_s")))
    return signs


def _claim_takeover_block(q, it, force):
    """May a differing --who take `it`? None = yes; a string = the reason it may not."""
    age = _parse_ts(it.get("updated"))
    if force:
        return None
    if age is None:
        return ("its `updated` stamp %r is unreadable, so no age can be established -- pass "
                "--takeover to override deliberately" % (it.get("updated"),))
    if age < TAKEOVER_AGE:
        return ("only %ds old (takeover needs %ds) -- wait, or pass --takeover to take it now"
                % (int(age), int(TAKEOVER_AGE)))
    if age < TAKEOVER_HARD:
        signs = _owner_signs_of_life(q, it)
        if signs:
            return ("age alone is not proof of death; the owner is still working: %s -- wait for "
                    "it, or pass --takeover" % ("; ".join(signs),))
    return None


def _set(a, status, **kw):
    with queue_txn():
        _set_inner(a, status, **kw)


def _set_inner(a, status, **kw):
    q = load()
    it = find(q, a.id)
    # EXACTLY ONE COMPILE-HOLDING AGENT, enforced here rather than in prose. `claim` is the moment an
    # agent commits to work, so a lock-required item may only be claimed by whoever already holds the
    # build lock. Over-claiming the lock is SAFE (it only under-parallelises); under-claiming it
    # corrupts the shared obj, so this refuses by default.
    if status == "claimed" and needs_build_lock(it):
        ls = lock_state()
        if ls.get("held") and ls.get("who") != a.who:
            sys.exit("ops_queue: %s requires the build lock, which is held by %s. Poll "
                     "`python tools/ops_queue.py lock status` until held:false, then "
                     "`lock acquire --who %s` and claim again. NEVER --force, NEVER delete the lock "
                     "file (the recorded pid is the acquiring process, never a liveness signal)."
                     % (a.id, ls.get("who"), a.who))
    if status == "blocked" and it["status"] == "open":
        # SEQUENCING is legal for an OPEN item and needs no claim -- see _seq_block. This is the only
        # transition widened on 2026-10-19; the two below still require a recorded owner.
        _seq_block(a, q, it, kw.get("reason"), kw.get("notes"))
        return
    if status in ("done", "declined") and it["status"] == "open":
        sys.exit("ops_queue: %s is open -- claim it first (owner must be recorded)" % a.id)
    takeover = None
    prev_owner, prev_updated, prev_status = it.get("owner"), it.get("updated"), it["status"]
    if prev_owner and a.who and prev_owner != a.who:
        if status != "claimed":
            # NOT weakened: `claim` is the only transition that may change owners, and the message
            # names the exit -- agents were impersonating the dead owner instead (2026-10-18).
            sys.exit("ops_queue: %s is claimed by %s -- only that owner may %s it; to take the "
                     "item over instead run: claim %s --who %s --takeover"
                     % (a.id, prev_owner, "block" if status == "blocked" else status, a.id, a.who))
        force = getattr(a, "takeover", False)
        why_not = _claim_takeover_block(q, it, force)
        if why_not:
            age = _parse_ts(prev_updated)
            sys.exit("ops_queue: %s is claimed by %s%s -- %s"
                     % (a.id, prev_owner, "" if age is None else " for %ds" % int(age), why_not))
        takeover = {"from": prev_owner, "at": now(),
                    "mode": "force" if force else "age",
                    "prev_age_s": int(_parse_ts(prev_updated) or -1),
                    "signs_of_life": _owner_signs_of_life(q, it)}
        reason = _text_arg(a, "reason")
        if reason:
            takeover["reason"] = reason
    it["status"] = status
    it["updated"] = now()
    if a.who:
        it["owner"] = a.who
    if takeover:
        # Audit trail: a takeover must be reconstructable from the queue alone, with no prose to
        # trust. prev_status is kept because a takeover can also hit a blocked item.
        it["prev_owner"] = prev_owner
        it["prev_updated"] = prev_updated
        it["prev_status"] = prev_status
        it["takeover"] = takeover
    if status == "blocked":
        # --blocked-by is honoured on the CLAIMED path too. Silently dropping a flag the caller typed
        # is the defect this file already documents for `done --reason`: rc=0, no READBACK, decision gone.
        prereq = _prereq_ids(a, q)
        if prereq:
            kw["blocked_by"] = prereq
            kw["blocked_via"] = a.who
        elif isinstance(it.get("blocked_by"), str):
            # NORMALISE ON WRITE (defect (e)): this row still carries the legacy bare-string shape, so
            # the next transition through here canonicalises it into a list of ids. It lands through
            # the same kw loop and READBACK as any other stored value, so the change stays
            # attributable to this transition instead of being an anonymous edit to the data file.
            legacy = _blocked_by_ids(it)
            if legacy:
                kw["blocked_by"] = legacy
                print("  CANONICALISED blocked_by: legacy %r becomes the canonical list %s"
                      % (it.get("blocked_by"), ",".join(legacy)))
    # Did the CALLER supply anything? Measured before the provenance stamp below, because a close
    # that carries no --notes/--reason must still be told it recorded no evidence even though it
    # now always writes closed_by/closed_ts.
    # The gate is re-asked on every transition, so a row cannot drift into a fatal verdict
    # between commands. `done` is NOT stamped: closing takes the row out of the gate's live
    # universe, and stamping a row that will never be dispatched is noise, not information.
    gate_healed = _stamp_if_the_gate_says(it) if status in ("claimed", "blocked") else None
    carried = [k for k, v in kw.items() if v is not None]
    if status == "done":
        # defect (g): 25 rows carried these two fields with no writer in this file. FIRST STAMP
        # WINS -- a retried close cannot rewrite when the item closed, and a row that already
        # carries them (hand-stamped history) is left exactly as it is. They land through the same
        # kw loop and READBACK as any other stored value, so the close stays attributable.
        if not it.get("closed_by"):
            kw["closed_by"] = a.who or it.get("owner")
        if not it.get("closed_ts"):
            kw["closed_ts"] = now()
    notes_reports = []
    if kw.get("notes"):
        # LOSSLESS CLOSE: fold the closing text into `notes` rather than overwriting the dispatch
        # premise that lives there. verify_readback() below then proves the WHOLE merged field landed,
        # not just the caller's own text.
        kw["notes"], notes_reports = _merge_notes(it.get("notes"), kw["notes"], status,
                                                  getattr(a, "notes_mode", None) or "append")
    for k, v in kw.items():
        if v:
            it[k] = v
    save(q)
    print(a.id, "->", status)
    if gate_healed:
        print("  FLAG HEALED: requires_build_lock=true on the gate's verdict, implied_by=%s" % gate_healed)
    if status in ("claimed", "blocked"):
        _print_gate_verdict(it, status)
    elif status == "done":
        _print_gate_verdict(it, "done")
        print("  (this row is now status=done, so it is OUT of the gate's live universe "
              "%s -- the verdict above is the last one it will ever get)"
              % (_gate().LIVE_STATUSES,))
    for line in notes_reports:
        print("  " + line)
    if takeover:
        print("  TAKEOVER %s: %s -> %s (prev_updated=%s age=%ds mode=%s)"
              % (a.id, takeover["from"], a.who, prev_updated, takeover["prev_age_s"],
                 takeover["mode"]))
        if takeover["signs_of_life"]:
            print("  WARNING: taken over although the owner is working: %s"
                  % ("; ".join(takeover["signs_of_life"]),))
        verify_readback(a.id, "prev_owner", takeover["from"])
        verify_readback(a.id, "prev_updated", prev_updated)
    stored = 0
    for k, v in kw.items():
        if v:
            verify_readback(a.id, k, v)
            stored += 1
        elif v is not None:
            # A flag WAS given and resolved to empty text. Say so: a missing READBACK
            # line must never be readable as success.
            print("  NO-OP: --%s resolved to EMPTY text; nothing stored under %r"
                  % (k.replace("_", "-"), k))
    if kw and not carried and status != "claimed":
        # The status test is what keeps a plain `claim` byte-identical: forwarding --notes/--reason on
        # claim (defect (d)) means kw is no longer EMPTY even when the caller typed nothing, and a
        # bare claim legitimately carries no evidence. On a close the line stays a warning.
        print("  NOTE: no --notes/--reason supplied; this transition records no evidence")


def cmd_decline(a):
    with queue_txn():
        _cmd_decline(a)


def _cmd_decline(a):
    """Mark an item permanently not-work, with a machine-readable reason.

    WHY THIS EXISTS: before 2026-10-17 a decline had nowhere to live, so refused premises and
    accepted floors were left `open` (inflating the work estimate) or closed as `done` (claiming
    work that was never done). Both lied about the state of the project.
    """
    q = load()
    it = find(q, a.id)
    if it["status"] == "open":
        sys.exit("ops_queue: %s is open -- claim it first (a decline is a decision by a named owner)" % a.id)
    if it["status"] == "declined":
        sys.exit("ops_queue: %s is already declined" % a.id)
    if it.get("owner") and a.who and it["owner"] != a.who:
        # Refused, exactly as before -- but name the exit, or the next agent impersonates the dead
        # owner (agents did that on 2026-10-18) instead of taking the claim over.
        sys.exit("ops_queue: %s is claimed by %s -- only that owner may decline it; to take the "
                 "item over instead run: claim %s --who %s --takeover"
                 % (a.id, it["owner"], a.id, a.who))
    reason = _text_arg(a, "reason")
    if not reason:
        sys.exit("ops_queue: decline requires --reason/--reason-file")
    it["status"] = "declined"
    it["decline"] = reason
    it["declined_by"] = a.who
    it["declined_at"] = now()
    if a.supersedes:
        it["decline_supersedes"] = a.supersedes
    notes = _text_arg(a, "notes")
    if notes:
        it["notes"] = ((it.get("notes") or "") + "\n\n[declined] " + notes)
    it["updated"] = now()
    save(q)
    print(a.id, "-> declined (kept out of open work; visible under `status`)")
    verify_readback(a.id, "decline", reason)


def cmd_reinstate(a):
    with queue_txn():
        _cmd_reinstate(a)


def _cmd_reinstate(a):
    q = load()
    it = find(q, a.id)
    if it["status"] != "declined":
        sys.exit("ops_queue: %s is %s, not declined" % (a.id, it["status"]))
    it["decline_rescinded"] = now()
    if a.reason:
        it["decline_rescinded_because"] = a.reason
    it["status"] = "open"
    it["owner"] = None
    it["updated"] = now()
def cmd_rekind(a):
    with queue_txn():
        _cmd_rekind(a)


def _cmd_rekind(a):
    """Correct a MISLABELED kind. Changes `kind` and nothing else.

    WHY (hk-ops-queue-add-cannot-mint-9-of-13-kinds, 2026-10-20): while `add --kind` could mint only
    four kinds, a mislabeled row was permanent -- the only repair was a hand-edit of the JSON, the
    path that has corrupted this file before. `rekind` is the narrow verb: it moves `kind`, refuses a
    kind the file does not hold, and never touches `status`, `owner` or `updated`.
    """
    q = load()
    it = find(q, a.id)
    _mint_check(a.kind, q, "rekind")
    old = it.get("kind")
    if old == a.kind:
        sys.exit("ops_queue: %s already has kind %r -- nothing to change. A no-op would rewrite the "
                 "provenance of a decision nobody is making." % (a.id, old))
    reason = _text_arg(a, "reason")
    if not reason or len(reason.strip()) < _min_reason():
        sys.exit("ops_queue: rekind needs --reason (or --reason-file) of at least %d characters -- got "
                 "%r. `kind` is how the gate, the census and dispatch all classify this row, so the "
                 "change carries a name and a reason like every other decision here."
                 % (_min_reason(), (reason or "")[:40]))
    # `updated` is DELIBERATELY NOT refreshed: _stranded_claims() and _claim_takeover_block() read it
    # as the AGE OF THE CLAIM, so a label fix that bumped it would quietly renew a live claim's
    # takeover clock. The provenance of THIS edit lives in rekind_at instead.
    it["kind"] = a.kind
    it["rekind_from"] = old
    it["rekind_by"] = a.who
    it["rekind_at"] = now()
    it["rekind_reason"] = reason
    # KIND BEATS PROSE, AND ONLY EVER TOWARD MORE LOCKING. implementation/byte-match imply the build
    # lock by definition, so a row rekinded INTO a compile kind must carry the stamp -- the same
    # upward-only heal `claim`/`block` use. The other direction is the one worth saying out loud:
    # rekinding OUT of a compile kind does NOT un-stamp it, because an explicit False is an
    # ADJUDICATION (`unflag`), and a label change must never launder an item out of the lock.
    gate_healed = _stamp_if_the_gate_says(it)
    save(q)
    print(a.id, "kind", old, "->", a.kind)
    print("  KIND CHANGED ONLY: status=%r owner=%r updated=%r are exactly as they were"
          % (it["status"], it.get("owner"), it.get("updated")))
    if gate_healed:
        print("  FLAG HEALED: requires_build_lock=true on the gate's verdict, implied_by=%s"
              % gate_healed)
    elif old in compile_kinds() and a.kind not in compile_kinds():
        print("  NOT un-stamped: requires_build_lock=%r stays as adjudicated. To release it run "
              "`unflag %s --who WHO --reason ...` -- a kind change never launders an item out of the "
              "build lock." % (it.get("requires_build_lock", "absent"), a.id))
    if it["status"] in ("done", "declined"):
        print("  NOTE: this row is %s, so its kind is HISTORY. Correcting it fixes the census; the "
              "gate no longer classifies closed rows." % it["status"])
    _print_gate_verdict(it, "rekind")
    verify_readback(a.id, "kind", a.kind)
    verify_readback(a.id, "rekind_reason", reason)


def cmd_unclaim(a):
    with queue_txn():
        _cmd_unclaim(a)


def _cmd_unclaim(a):
    """Release a CLAIM that outlived its run: claimed -> open, owner -> None.

    WHY (hk-add-unclaim-verb-for-stale-claims, 2026-10-20): claim/done/block/decline/reinstate all
    exist and NOTHING released a claim. An item left `claimed` by a handle that no longer exists is
    invisible to `next` and rots, and the only outs were `claim --takeover` (which invents a NEW owner
    where the truth is "nobody") or a hand-edit of the JSON -- two live cases on 2026-10-20, one of
    them repaired by hand by the coordinator because there was no verb.

    SAFE BY CONSTRUCTION, in this order, not by hope:
      1 IDENTIFY IT OR REFUSE. Acts on status == "claimed" ONLY, and only when the row really carries
         an `owner` to clear. It NEVER nulls `owner` on a done/declined row: a closed item legitimately
         RETAINS its owner as the record of who did it (707 done rows in the live queue do), and a
         cleanup that nulls those erases provenance -- that exact mistake is already on record here.
      2 A LIVE CLAIM IS NOT STEALABLE. When --who is NOT the owner, the release must clear the SAME
         predicate `claim --takeover` uses (_claim_takeover_block: the takeover age, plus any sign of
         life from the owner until TAKEOVER_HARD). No new liveness heuristic is invented -- the tool
         re-uses the one the queue already trusts, and --force is an explicit, RECORDED override
         rather than a quiet default.
      3 NO RELEASE UNDER A COMPILE. If the item is build-lock work and the lock is held, only the
         holder may release it: while a sweep runs the holder is the one agent whose liveness is
         proven, so a release by anyone else cannot be told from a takeover.
      4 ATOMIC, FORM-PRESERVING, READ BACK. It writes through save() (private temp, re-parse,
         os.replace, LF-only + trailing newline) and re-reads every stored value from disk before rc=0.
    """
    q = load()
    it = find(q, a.id)
    status, owner = it["status"], it.get("owner")
    if status != "claimed":
        if status == "open":
            why = ("there is no claim to release -- it is OPEN and unowned. A NO-OP here would stamp "
                   "release provenance onto an item nobody holds")
        elif status == "blocked":
            why = ("blocked is a hold, not a claim. Release it the way holds are released: "
                   "`python tools/ops_queue.py unblock %s --who %s --reason ...`" % (a.id, a.who))
        else:
            why = ("a %s row LEGITIMATELY RETAINS its owner -- that is the record of who closed it, "
                   "and unclaim never nulls the owner of a closed item. If the work is really not "
                   "done, the exit is `reinstate %s --who %s --reason ...`"
                   % (status, a.id, a.who))
        sys.exit("ops_queue: %s is %s -- %s" % (a.id, status, why))
    if not owner:
        # Refuse rather than tidy up: claimed-without-owner is a row this tool cannot describe, and
        # clearing a claim you cannot NAME is how an orphaned claim gets laundered into open work.
        sys.exit("ops_queue: %s is status=claimed with NO owner recorded -- refusing to release a "
                 "claim we cannot identify. That shape means a hand-edit or a torn write; adjudicate "
                 "it deliberately (`claim %s --who WHO`) instead of clearing it blind." % (a.id, a.id))
    reason = _text_arg(a, "reason")
    if not reason or len(reason.strip()) < _min_reason():
        sys.exit("ops_queue: unclaim needs --reason (or --reason-file) of at least %d characters -- "
                 "got %r. stale-vs-dead is a claim about somebody else's run, so it is written "
                 "down with a name or it is not made." % (_min_reason(), (reason or "")[:40]))
    ls = lock_state()
    if needs_build_lock(it) and ls.get("held") and ls.get("who") != a.who:
        sys.exit("ops_queue: %s is build-lock work and the build lock is held by %s (%ss old), not by "
                 "you (%s) -- REFUSED. While a compile is in flight the holder is the one agent whose "
                 "liveness is PROVEN, so nobody may release a lock-work claim. Poll `python "
                 "tools/ops_queue.py lock status` until held:false, then re-run. NEVER delete %s"
                 % (a.id, ls.get("who"), ls.get("age_s", 0), a.who, os.path.basename(LOCK)))
    forced = None
    if owner != a.who:
        why_not = _claim_takeover_block(q, it, a.force)
        if why_not:
            age = _parse_ts(it.get("updated"))
            sys.exit("ops_queue: %s is claimed by %s%s and you are %s -- %s. Releasing somebody "
                     "else's claim needs the SAME evidence a takeover needs. If that owner is you, "
                     "pass your own --who; do NOT unclaim a live claim to free it for yourself"
                     % (a.id, owner, "" if age is None else " for %ds" % int(age), a.who, why_not))
        forced = {"from": owner, "age_s": int(_parse_ts(it.get("updated")) or -1),
                  "mode": "force" if a.force else "age",
                  "signs_of_life": _owner_signs_of_life(q, it)}
    released_from = owner
    it["status"] = "open"
    it["owner"] = None
    it["updated"] = now()
    it["unclaimed_by"] = a.who
    it["unclaimed_at"] = now()
    it["unclaim_reason"] = reason
    # The released owner SURVIVES the write under its own key, so "who lost this claim" stays
    # answerable after the field that held it has been cleared.
    it["unclaimed_from"] = released_from
    if forced:
        it["unclaim_forced"] = forced
    it["notes"], reports = _merge_notes(it.get("notes"),
                                        "%s (claim released from %s by %s at %s)"
                                        % (reason, released_from, a.who, it["unclaimed_at"]),
                                        "unclaim", "append")
    save(q)
    print(a.id, "-> open (claim released; owner was %s)" % released_from)
    for line in reports:
        print("  " + line)
    if forced:
        print("  RELEASE OF ANOTHER AGENT'S CLAIM: from=%s mode=%s age=%ds -- %s"
              % (forced["from"], forced["mode"], forced["age_s"],
                 "explicit --force, recorded on the row" if forced["mode"] == "force"
                 else "past the takeover age with no sign of life"))
        if forced["signs_of_life"]:
            print("  WARNING: released although the owner is working: %s"
                  % ("; ".join(forced["signs_of_life"]),))
    back = find(load(), a.id)
    if back.get("status") != "open" or back.get("owner") is not None:
        sys.exit("ops_queue: WRITE MISMATCH on %s after unclaim: disk holds status=%r owner=%r -- the "
                 "release did not land as intended. DO NOT hand-patch the file."
                 % (a.id, back.get("status"), back.get("owner")))
    print("  READBACK status=open owner=NULL (re-read from %s): no owner is recorded on this row"
          % os.path.basename(QPATH))
    verify_readback(a.id, "unclaim_reason", reason)
    verify_readback(a.id, "unclaimed_by", a.who)
    verify_readback(a.id, "unclaimed_from", released_from)


    save(q)
    print(a.id, "-> open (decline preserved as decline_rescinded, history kept)")


# --- classifying a fanout's writers: three different events that used to print as one ---------
# The arms below drive N PROCESSES at one queue file and then assert every payload survived. When
# they went red the message was always "last writer won and N adds vanished", which accuses the
# write lock of a lost update. Under load, though, a writer can also go red WITHOUT writing
# anything (it refused the lock, or died), and that is a different event with a different fix --
# conflating them is how a load artifact got read as a data-loss bug three times in one morning.
# Pure and module-level so the non-vacuity controls can drive it with injected inputs, which is
# the only way to prove BOTH directions without racing anything.
LOCK_REFUSAL_MARK = "queue-write lock held by"


def _writer_outcome(writers, present):
    """Split fanout writers into the three classes -> {lost, refused, other, wrote}.

    writers = [(tag, rc, output)], one entry per writer process, each of which performed ONE
    read-modify-write whose payload is identified by `tag`; present = the markers found on disk.

      LOST WRITE -- rc==0 (the writer believes it wrote) and its payload is NOT on disk. That is a
                    read-modify-write clobbered by a concurrent writer: the failure these arms
                    EXIST to see. Nothing here ever downgrades it, and a payload absent while its
                    writer exited 0 stays LOST WRITE even when other writers were refused, so
                    contention can never mask a genuine lost update.
      REFUSED    -- rc!=0 AND the writer printed the tool's own lock-refusal line. It wrote
                    nothing, so the absent payload is a DEGRADED FIXTURE rather than lost data:
                    loud, bounded, and never retried into green, but not an accusation against the
                    mutex either.
      OTHER      -- rc!=0 for any reason this arm cannot attribute. Not swept under REFUSED: an
                    unexplained writer death is its own finding.
    """
    lost, refused, other = [], [], []
    for tag, rc, out in writers:
        if rc == 0:
            if tag not in present:
                lost.append(tag)
        elif LOCK_REFUSAL_MARK in (out or ""):
            refused.append(tag)
        else:
            other.append(tag)
    return {"lost": lost, "refused": refused, "other": other,
            "wrote": len(writers) - len(refused) - len(other)}


def selftest(legacy=None):
    """Prove every payload flag actually lands. Runs against a TEMP queue only.

    WHY THIS EXISTS: `done` used to forward only --notes and `block` only --reason, so a
    decision written with the other flag name vanished with rc=0 and no READBACK line.
    The probes drive the REAL command line in a subprocess because the defect lived in the
    main() wiring, not in _set -- a check that called _set directly would test itself and
    verify nothing.

    --legacy <file> re-runs the same probes against a pre-fix copy and REQUIRES failures:
    if a pre-fix copy passes everything, the checks are vacuous and this exits non-zero.
    """
    import shutil
    import subprocess
    import tempfile
    import hashlib
    tmp = tempfile.mkdtemp(prefix="opsq_selftest_")
    qp = os.path.join(tmp, "ops_queue.json")
    real_q = os.path.join(AUD, "ops_queue.json")
    # Snapshot the LIVE queue read-only so the run can prove afterwards that it did not damage
    # it. mtime/size alone is the wrong predicate now that several agents write this file while a
    # selftest runs -- another agent's legitimate write is not damage. So: byte-identical is
    # proof of untouched, and if it moved, the invariant is that the queue still parses and no
    # item that existed before is gone.
    real_before = None
    if os.path.exists(real_q):
        with open(real_q, "rb") as f:
            blob = f.read()
        real_before = {"sha": hashlib.sha256(blob).hexdigest(), "blob": blob}
    target = os.path.abspath(__file__)
    if legacy:
        # A pre-fix copy predates OPS_QUEUE_PATH, so probing it as-is would point its writes
        # at the REAL queue and every probe would "fail" merely because the seeded ids are
        # invisible -- a red for the wrong reason. Shim the two PATH lines only (forwarding
        # logic untouched), in a copy under tmp, so the probe isolates the real defect.
        text = open(os.path.abspath(legacy), encoding="utf-8", newline="").read()
        a = text.replace('QPATH = os.path.join(AUD, "ops_queue.json")',
                         'QPATH = os.environ.get("OPS_QUEUE_PATH") or os.path.join(AUD, "ops_queue.json")')
        b = a.replace('LOCK = os.path.join(AUD, "ops_build.lock")',
                      'LOCK = os.environ.get("OPS_QUEUE_LOCK") or os.path.join(AUD, "ops_build.lock")')
        if b == a:
            print("NOTE: the legacy copy is already OPS_QUEUE_PATH-aware -- probing it directly; "
                  "the pre-flight below still refuses to run if it cannot see the temp queue.")
        target = os.path.join(tmp, "legacy_target.py")
        with open(target, "w", encoding="utf-8", newline="\n") as f:
            f.write(b)
    ids = ("t-done-notes", "t-done-reason", "t-block-both", "t-block-empty", "t-decline")
    items = [{"id": i, "kind": "housekeeping", "status": "claimed", "target": "selftest",
              "notes": "seed", "owner": "selftest", "updated": now()} for i in ids]
    # Takeover cases. ONE OWNER PER CASE on purpose: a fresh item owned by the same agent is
    # evidence that the agent is still working, so cases must not share owners. "live_owner" is
    # allowed to own two -- the aged target plus the fresh item that proves it is alive.
    take = (("t-take-young", "stale_young"), ("t-take-old", "stale_old"),
            ("t-take-hb", "live_owner"), ("t-take-hb-b", "live_owner"),
            ("t-take-force", "stale_force"), ("t-take-badts", "stale_bad"),
            ("t-take-lock", "stale_locky"))
    items += [{"id": i, "kind": "housekeeping", "status": "claimed", "owner": o,
               "target": "selftest takeover", "notes": "seed", "updated": now()} for i, o in take]

    # --- 2026-10-19 fixtures: a ~4 KB dispatch premise, plus OPEN items to sequence -----------------
    # Sized like a real one ON PURPOSE: a 20-char note cannot catch a truncate-and-overwrite
    # regression in the way dispatch actually writes items (the live premise that got destroyed was
    # 4,408 chars). PREMISE is compared BYTE-EXACT, never by length alone.
    PREMISE = ("PREMISE: 0x004BEEF cFoo::Bar -- measured under RetailPE read(0x4BEEF,16) and the "
               "LR2.MAP line for the class; predicate = status.json rows with state != VENDORED.\n"
               + "\n".join("line %03d: predicate state!=VENDORED addr=0x004B%02X size=0x%X oracle=MAP"
                           % (i, i % 256, 0x10 + i) for i in range(80)))
    items += [
        {"id": "t-premise-done", "kind": "housekeeping", "status": "claimed", "owner": "selftest",
         "target": "selftest lossless close", "notes": PREMISE, "updated": now()},
        {"id": "t-premise-block", "kind": "housekeeping", "status": "claimed", "owner": "selftest",
         "target": "selftest lossless block", "notes": PREMISE, "updated": now()},
        {"id": "t-replace", "kind": "housekeeping", "status": "claimed", "owner": "selftest",
         "target": "selftest notes-mode replace", "notes": PREMISE, "updated": now()},
        {"id": "t-seq-prereq", "kind": "housekeeping", "status": "open", "owner": None,
         "target": "selftest prerequisite", "notes": "", "updated": now()},
        {"id": "t-seq-open", "kind": "housekeeping", "status": "open", "owner": None,
         "target": "selftest sequence an open item", "notes": PREMISE, "updated": now()},
        {"id": "t-seq-short", "kind": "housekeeping", "status": "open", "owner": None,
         "target": "selftest short reason", "notes": "", "updated": now()},
        {"id": "t-seq-unknown", "kind": "housekeeping", "status": "open", "owner": None,
         "target": "selftest unknown prerequisite", "notes": "", "updated": now()},
        {"id": "t-seq-open2", "kind": "housekeeping", "status": "open", "owner": None,
         "target": "selftest open stays claim-first", "notes": "", "updated": now()},
        {"id": "t-seq-claimed", "kind": "housekeeping", "status": "claimed", "owner": "selftest",
         "target": "selftest claimed block records prereq", "notes": "", "updated": now()},
        {"id": "t-seq-plain", "kind": "housekeeping", "status": "blocked", "owner": None,
         "target": "selftest plain unblock", "notes": "", "updated": now(),
         "blocked_by": ["t-seq-prereq"], "reason": "seeded blocked to prove plain unblock works"},
        # --- 2026-10-19 SECOND BUNDLE: CR at ingest, `claim --notes`, blocked_by shape ----------------
        {"id": "t-cr-done", "kind": "housekeeping", "status": "claimed", "owner": "selftest",
         "target": "selftest CRLF notes file", "notes": "seed", "updated": now()},
        {"id": "t-cr-lf", "kind": "housekeeping", "status": "claimed", "owner": "selftest",
         "target": "selftest LF notes file control", "notes": "seed", "updated": now()},
        {"id": "t-cr-bare", "kind": "housekeeping", "status": "claimed", "owner": "selftest",
         "target": "selftest bare CR notes file", "notes": "", "updated": now()},
        {"id": "t-claim-notes", "kind": "housekeeping", "status": "open", "owner": None,
         "target": "selftest claim carries notes", "notes": PREMISE, "updated": now()},
        {"id": "t-claim-plain", "kind": "housekeeping", "status": "open", "owner": None,
         "target": "selftest claim without flags", "notes": PREMISE, "updated": now()},
        {"id": "t-bbs-legacy", "kind": "housekeeping", "status": "blocked", "owner": None,
         "target": "selftest legacy string blocked_by", "notes": "", "updated": now(),
         "blocked_by": "t-seq-prereq",
         "reason": "seeded with the pre-2026-10-19 hand-written bare-string shape"},
        {"id": "t-bbs-normalise", "kind": "housekeeping", "status": "claimed", "owner": "selftest",
         "target": "selftest blocked_by normalises on write", "notes": "", "updated": now(),
         "blocked_by": "t-seq-prereq,t-seq-open2"},
        # --- 2026-10-19 THIRD BUNDLE: the note-only path (defect f) and the close stamps (g) ----
        # t-note-open is the exact shape the 08:00 report was blocked on: OPEN, UNOWNED and
        # lock-flagged, so the only way to append prose to it was to fake a block and an unblock.
        {"id": "t-note-open", "kind": "housekeeping", "status": "open", "owner": None,
         "target": "selftest warn on an open unowned lock-flagged item", "notes": PREMISE,
         "updated": now(), "requires_build_lock": True},
        {"id": "t-note-claimed", "kind": "housekeeping", "status": "claimed",
         "owner": "otheragent", "target": "selftest a note is not a claim", "notes": "seed",
         "updated": now()},
        {"id": "t-note-age", "kind": "housekeeping", "status": "claimed",
         "owner": "stale_note", "target": "selftest a note must not renew a claim",
         "notes": "seed", "updated": now()},
        {"id": "t-close-stamp", "kind": "housekeeping", "status": "claimed",
         "owner": "selftest", "target": "selftest closed_by/closed_ts", "notes": "seed",
         "updated": now()},
        {"id": "t-close-bare", "kind": "housekeeping", "status": "claimed",
         "owner": "selftest", "target": "selftest bare close records no evidence",
         "notes": "seed", "updated": now()},
    ]
    # --- 2026-10-20 BUNDLE: mintable kinds, `rekind`, and the release verb that was missing ---------
    # Fixtures for hk-ops-queue-add-cannot-mint-9-of-13-kinds and hk-add-unclaim-verb-for-stale-claims.
    # EVERY arm is written as BOTH directions -- the release that must land and the release that must
    # be refused -- because a verb that clears state is exactly the verb that can erase provenance.
    # One owner per case, as above, because a second fresh item owned by the same agent is evidence
    # that agent is still working. `t-rk-vocab` carries kind "spine" for no reason but this: it makes
    # `spine` part of THIS fixture file's vocabulary, which is what makes it mintable.
    items += [
        {"id": "t-rk-vocab", "kind": "spine", "status": "open", "owner": None,
         "target": "selftest seed of the spine kind so it is mintable here", "notes": "",
         "updated": now()},
        {"id": "t-rk-open", "kind": "housekeeping", "status": "open", "owner": None,
         "target": "selftest rekind a mislabeled spine row", "notes": "", "updated": now()},
        {"id": "t-rk-same", "kind": "housekeeping", "status": "open", "owner": None,
         "target": "selftest rekind to the SAME kind is a refused no-op", "notes": "",
         "updated": now()},
        {"id": "t-rk-compile", "kind": "implementation", "status": "claimed", "owner": "selftest",
         "target": "selftest rekind OUT of a compile kind must not launder the lock flag",
         "notes": "", "updated": now(), "requires_build_lock": True},
        {"id": "t-rk-into-compile", "kind": "housekeeping", "status": "open", "owner": None,
         "target": "selftest rekind INTO a compile kind heals the stamp", "notes": "",
         "updated": now()},
        {"id": "t-unclaim-open", "kind": "housekeeping", "status": "open", "owner": None,
         "target": "selftest unclaim of an OPEN row must be refused", "notes": "", "updated": now()},
        {"id": "t-unclaim-stale", "kind": "housekeeping", "status": "claimed",
         "owner": "stale_unclaim", "target": "selftest the stale claim that must be releasable",
         "notes": PREMISE, "updated": now()},
        {"id": "t-unclaim-fresh", "kind": "housekeeping", "status": "claimed",
         "owner": "fresh_unclaim", "target": "selftest a live claim is not stealable",
         "notes": "seed", "updated": now()},
        {"id": "t-unclaim-own", "kind": "housekeeping", "status": "claimed", "owner": "selftest",
         "target": "selftest the owner may always release its own claim", "notes": "seed",
         "updated": now()},
        {"id": "t-unclaim-done", "kind": "housekeeping", "status": "done", "owner": "closed_owner",
         "target": "selftest a closed row keeps its owner", "notes": "seed", "updated": now(),
         "closed_by": "closed_owner", "closed_ts": now()},
        {"id": "t-unclaim-declined", "kind": "housekeeping", "status": "declined",
         "owner": "declining_owner", "target": "selftest declined keeps its owner too",
         "notes": "seed", "updated": now()},
        {"id": "t-unclaim-blocked", "kind": "housekeeping", "status": "blocked",
         "owner": "blocked_owner", "target": "selftest blocked is released by unblock not unclaim",
         "notes": "", "updated": now(), "blocked_by": [],
         "reason": "seeded blocked to prove unclaim routes a hold to unblock"},
        {"id": "t-unclaim-noowner", "kind": "housekeeping", "status": "claimed", "owner": None,
         "target": "selftest claimed-without-owner cannot be identified", "notes": "",
         "updated": now()},
        {"id": "t-unclaim-lock", "kind": "byte-match", "status": "claimed", "owner": "stale_locky2",
         "target": "selftest a lock-work claim is not releasable while the lock is held",
         "notes": "", "updated": now(), "requires_build_lock": True},
    ]
    with open(qp, "w", encoding="utf-8", newline="\n") as f:
        json.dump({"updated": now(), "source": None, "items": items}, f, indent=1)
        f.write("\n")
    env = dict(os.environ, OPS_QUEUE_PATH=qp, OPS_QUEUE_LOCK=os.path.join(tmp, "b.lock"))

    def run(*argv, **kw):
        # env_extra is ONLY for the takeover probes, which need the age thresholds shrunk to
        # seconds. With no env_extra this is byte-identical to the previous run().
        e = dict(env)
        e.update(kw.get("env_extra") or {})
        r = subprocess.run([sys.executable, target] + list(argv), capture_output=True,
                           text=True, encoding="utf-8", errors="replace", env=e)
        return r.returncode, (r.stdout or "") + (r.stderr or "")

    def textfile(name, body):
        p = os.path.join(tmp, name)
        with open(p, "w", encoding="utf-8", newline="\n") as f:
            f.write(body)
        return p

    def stored(iid, key):
        for it in json.load(open(qp, encoding="utf-8"))["items"]:
            if it["id"] == iid:
                return it.get(key)
        return "<item missing>"

    # Pre-flight: prove the target can SEE the temp queue before any probe can write. Without
    # this, a target wired to a different queue file pokes the real one and "fails" vacuously.
    # The predicate is the ITEM COUNT, not the ids: `status` lists only open/declined rows, and
    # the seeded rows are claimed, so an id search would be wrong in the other direction.
    rc, out = run("status")
    if "-- %d items" % len(items) not in out:
        shutil.rmtree(tmp, ignore_errors=True)
        sys.exit("ops_queue selftest: target %s cannot see the temp queue (rc=%d, wanted %d "
                 "items, got %r) -- refusing to probe it, because its writes would land "
                 "elsewhere" % (target, rc, len(items), out[:160]))

    NF = "SELFTEST-NOTES-MARKER"
    RF = "SELFTEST-REASON-MARKER"
    nf, rf = textfile("notes.txt", NF), textfile("reason.txt", RF)
    checks = []
    rc, out = run("done", "t-done-notes", "--who", "selftest", "--notes-file", nf)
    checks.append(("done --notes-file lands + READBACK (append keeps the seed premise)",
                   rc == 0 and stored("t-done-notes", "notes") == "seed\n\n[closed] " + NF
                   and "READBACK notes" in out,
                   "rc=%d stored=%r" % (rc, stored("t-done-notes", "notes"))))
    rc, out = run("done", "t-done-reason", "--who", "selftest", "--reason-file", rf)
    checks.append(("done --reason-file lands (was silently dropped)",
                   rc == 0 and stored("t-done-reason", "reason") == RF,
                   "rc=%d stored=%r" % (rc, stored("t-done-reason", "reason"))))
    rc, out = run("block", "t-block-both", "--who", "selftest", "--reason-file", rf, "--notes-file", nf)
    checks.append(("block --reason-file AND --notes-file both land (notes appended, not replaced)",
                   rc == 0 and stored("t-block-both", "reason") == RF
                   and stored("t-block-both", "notes") == "seed\n\n[blocked] " + NF,
                   "rc=%d reason=%r notes=%r" % (rc, stored("t-block-both", "reason"),
                                                 stored("t-block-both", "notes"))))
    rc, out = run("block", "t-block-empty", "--who", "selftest", "--reason", "ok", "--notes", "")
    checks.append(("empty --notes reports NO-OP instead of vanishing",
                   rc == 0 and "NO-OP" in out and stored("t-block-empty", "notes") == "seed",
                   "rc=%d tail=%r stored=%r" % (rc, out[-90:], stored("t-block-empty", "notes"))))
    rc, out = run("decline", "t-decline", "--who", "selftest", "--reason-file", rf)
    checks.append(("decline --reason-file alone is accepted",
                   rc == 0 and stored("t-decline", "decline") == RF,
                   "rc=%d stored=%r" % (rc, stored("t-decline", "decline"))))

    # --- DEFECT 1 (2026-10-19): closing an item must NOT destroy the dispatch premise ---------------
    # Both directions are asserted separately, because the incident was one-sided: the tool looked
    # healthy (its own text landed) while the premise it wrote over was gone.
    CLOSING = "CLOSED BY SELFTEST: rebuilt, blessed, and the predicate was re-measured first."
    cf = textfile("closing.txt", CLOSING)
    rc, out = run("done", "t-premise-done", "--who", "selftest", "--notes-file", cf)
    want = PREMISE + "\n\n[closed] " + CLOSING
    nd = stored("t-premise-done", "notes") or ""
    checks.append(("close KEEPS a ~4 KB dispatch premise BYTE-EXACT (append is the default)",
                   rc == 0 and len(PREMISE) >= 4000 and nd.startswith(PREMISE) and nd == want
                   and "READBACK notes" in out,
                   "rc=%d premise_len=%d stored_len=%d tail=%r"
                   % (rc, len(PREMISE), len(nd), out[-150:])))
    rc, out = run("block", "t-premise-block", "--who", "selftest", "--reason-file", rf,
                  "--notes-file", cf)
    nb = stored("t-premise-block", "notes") or ""
    checks.append(("close still LANDS the closing text (other direction, on `block` as well)",
                   rc == 0 and nb == PREMISE + "\n\n[blocked] " + CLOSING
                   and "kept %d chars of existing notes and appended %d under [blocked]"
                           % (len(PREMISE), len(CLOSING)) in out,
                   "rc=%d stored_len=%d tail=%r" % (rc, len(nb), out[-150:])))
    rc, out = run("done", "t-premise-done", "--who", "selftest", "--notes-file", cf)
    checks.append(("re-running a close does NOT append the same closing text twice",
                   rc == 0 and (stored("t-premise-done", "notes") or "") == want
                   and "NOT duplicated" in out,
                   "rc=%d stored_len=%d tail=%r"
                   % (rc, len(stored("t-premise-done", "notes") or ""), out[-150:])))
    rc, out = run("done", "t-replace", "--who", "selftest", "--notes-file", cf,
                  "--notes-mode", "replace")
    checks.append(("--notes-mode replace still works but SAYS what it discards",
                   rc == 0 and stored("t-replace", "notes") == CLOSING
                   and "DISCARDED %d chars" % len(PREMISE) in out,
                   "rc=%d stored_len=%d stored=%r tail=%r"
                   % (rc, len(stored("t-replace", "notes") or ""),
                      (stored("t-replace", "notes") or "")[:60], out[-150:])))

    # --- DEFECT 2 (2026-10-19): an OPEN item could not be sequenced ---------------------------------
    SEQREASON = "sequenced behind t-seq-prereq: one TU and one compile slot, so the bless comes after"
    rc, out = run("block", "t-seq-open", "--who", "sequencer", "--reason", SEQREASON,
                  "--blocked-by", "t-seq-prereq")
    checks.append(("open -> blocked is SEQUENCING-eligible now (this exited 1 before the fix)",
                   rc == 0 and stored("t-seq-open", "status") == "blocked"
                   and "SEQUENCED, NOT claimed" in out,
                   "rc=%d status=%r tail=%r" % (rc, stored("t-seq-open", "status"), out[-150:])))
    checks.append(("the sequence records blocked_by/blocked_via, keeps notes, and takes NO claim",
                   stored("t-seq-open", "blocked_by") == ["t-seq-prereq"]
                   and stored("t-seq-open", "blocked_via") == "sequencer"
                   and stored("t-seq-open", "owner") is None
                   and stored("t-seq-open", "reason") == SEQREASON
                   and (stored("t-seq-open", "notes") or "") == PREMISE,
                   "blocked_by=%r blocked_via=%r owner=%r notes_len=%d"
                   % (stored("t-seq-open", "blocked_by"), stored("t-seq-open", "blocked_via"),
                      stored("t-seq-open", "owner"), len(stored("t-seq-open", "notes") or ""))))
    rc, out = run("block", "t-seq-short", "--who", "sequencer", "--reason", "later please")
    checks.append(("sequencing with a reason under %d chars is REFUSED and the item stays open"
                   % _min_reason(),
                   rc != 0 and "at least %d characters" % _min_reason() in out
                   and stored("t-seq-short", "status") == "open",
                   "rc=%d status=%r tail=%r" % (rc, stored("t-seq-short", "status"), out[-150:])))
    rc, out = run("block", "t-seq-unknown", "--who", "sequencer", "--reason", SEQREASON,
                  "--blocked-by", "no-such-prereq")
    checks.append(("a sequence pointing at an UNKNOWN prerequisite is REFUSED (it could never release)",
                   rc != 0 and "unknown id" in out
                   and stored("t-seq-unknown", "status") == "open",
                   "rc=%d status=%r tail=%r" % (rc, stored("t-seq-unknown", "status"), out[-150:])))
    rc, out = run("done", "t-seq-open2", "--who", "sequencer", "--notes", "x")
    checks.append(("done on an OPEN item is STILL refused (only `block` was widened)",
                   rc != 0 and "claim it first" in out
                   and stored("t-seq-open2", "status") == "open",
                   "rc=%d status=%r tail=%r" % (rc, stored("t-seq-open2", "status"), out[-150:])))
    rc, out = run("block", "t-seq-claimed", "--who", "selftest", "--reason", SEQREASON,
                  "--blocked-by", "t-seq-prereq")
    checks.append(("block of a CLAIMED item records --blocked-by too (no silent flag drop)",
                   rc == 0 and stored("t-seq-claimed", "status") == "blocked"
                   and stored("t-seq-claimed", "blocked_by") == ["t-seq-prereq"]
                   and stored("t-seq-claimed", "blocked_via") == "selftest",
                   "rc=%d status=%r blocked_by=%r tail=%r"
                   % (rc, stored("t-seq-claimed", "status"),
                      stored("t-seq-claimed", "blocked_by"), out[-150:])))
    rc, out = run("block", "t-seq-open2", "--who", "sequencer", "--reason", SEQREASON)
    checks.append(("a hold with no prerequisite item is allowed but SAYS nothing releases it",
                   rc == 0 and stored("t-seq-open2", "status") == "blocked"
                   and stored("t-seq-open2", "blocked_by") == []
                   and "no --blocked-by prerequisite" in out,
                   "rc=%d blocked_by=%r tail=%r"
                   % (rc, stored("t-seq-open2", "blocked_by"), out[-150:])))
    rc, out = run("status")
    checks.append(("status lists BLOCKED work with its prerequisite (a hold must be visible to dispatch)",
                   rc == 0 and "BLOCKED" in out and "after t-seq-prereq" in out,
                   "rc=%d tail=%r" % (rc, out[-200:])))
    rc, out = run("unblock", "t-seq-open", "--who", "sequencer",
                  "--reason", "prerequisite is done and blessed at 0x004BEEF")
    checks.append(("unblock --who records who RELEASED the sequence and keeps the prerequisite history",
                   rc == 0 and stored("t-seq-open", "status") == "open"
                   and stored("t-seq-open", "unblocked_by") == "sequencer"
                   and stored("t-seq-open", "blocked_by") == []
                   and stored("t-seq-open", "unblocked_from_blocked_by") == ["t-seq-prereq"],
                   "rc=%d status=%r unblocked_by=%r history=%r"
                   % (rc, stored("t-seq-open", "status"), stored("t-seq-open", "unblocked_by"),
                      stored("t-seq-open", "unblocked_from_blocked_by"))))
    rc, out = run("unblock", "t-seq-plain")
    checks.append(("plain `unblock ID` with no --who still works (the unchanged path)",
                   rc == 0 and stored("t-seq-plain", "status") == "open"
                   and "sequence RELEASED" in out
                   and stored("t-seq-plain", "unblocked_by") is None
                   and stored("t-seq-plain", "unblocked_from_blocked_by") == ["t-seq-prereq"],
                   "rc=%d status=%r tail=%r" % (rc, stored("t-seq-plain", "status"), out[-150:])))

    # --- DEFECT (c) 2026-10-19: a CRLF --notes-file wrote CR into the LEDGER -------------------------
    # The fixture must write REAL CRLF bytes -- textfile() opens with newline="\n", so it cannot
    # reproduce the defect and would make this whole bundle vacuous. And "no CR afterwards" alone is
    # NOT evidence: the same body is fed twice, once as CRLF and once already LF, and both must land
    # BYTE-IDENTICAL. That is what proves ingest normalises the line endings instead of truncating or
    # silently dropping anything.
    BODY = "first line\nsecond line\n"
    crlf_p = os.path.join(tmp, "crlf_notes.txt")
    with open(crlf_p, "wb") as f:
        f.write(BODY.replace("\n", "\r\n").encode("utf-8"))
    lf_p = textfile("lf_notes.txt", BODY)
    checks.append(("the CR fixture really wrote CRLF bytes (this probe is not vacuous)",
                   b"\r\n" in open(crlf_p, "rb").read() and b"\r" not in open(lf_p, "rb").read(),
                   "crlf=%r lf=%r" % (open(crlf_p, "rb").read()[:24], open(lf_p, "rb").read()[:24])))
    rc, out = run("done", "t-cr-done", "--who", "selftest", "--notes-file", crlf_p)
    got_crlf = stored("t-cr-done", "notes") or ""
    rc2, out2 = run("done", "t-cr-lf", "--who", "selftest", "--notes-file", lf_p)
    got_lf = stored("t-cr-lf", "notes") or ""
    checks.append(("a CRLF --notes-file stores ZERO CR (the phantom-mismatch class)",
                   rc == 0 and "\r" not in got_crlf and got_crlf == "seed\n\n[closed] " + BODY,
                   "rc=%d stored=%r" % (rc, got_crlf)))
    checks.append(("CRLF and LF inputs land BYTE-IDENTICAL (normalise, never truncate)",
                   rc2 == 0 and got_crlf == got_lf == "seed\n\n[closed] " + BODY,
                   "rc2=%d crlf=%r lf=%r" % (rc2, got_crlf, got_lf)))
    bare_p = os.path.join(tmp, "bare_cr.txt")
    with open(bare_p, "wb") as f:
        f.write(b"A\rB\r")
    rc, out = run("block", "t-cr-bare", "--who", "selftest", "--reason", SEQREASON,
                  "--notes-file", bare_p)
    checks.append(("a BARE CR is a line ending too: no CR survives ingest on `block` either",
                   rc == 0 and (stored("t-cr-bare", "notes") or "") == "A\nB\n",
                   "rc=%d stored=%r" % (rc, stored("t-cr-bare", "notes"))))

    # --- DEFECT (d) 2026-10-19: `claim` dropped --notes/--reason with rc=0 and no READBACK -----------
    rc, out = run("claim", "t-claim-notes", "--who", "claimer", "--notes-file", cf,
                  "--reason-file", rf)
    nc = stored("t-claim-notes", "notes") or ""
    checks.append(("claim --notes-file AND --reason-file both land (both were silently dropped)",
                   rc == 0 and stored("t-claim-notes", "status") == "claimed"
                   and stored("t-claim-notes", "owner") == "claimer"
                   and nc == PREMISE + "\n\n[claimed] " + CLOSING
                   and stored("t-claim-notes", "reason") == RF
                   and "READBACK notes" in out and "READBACK reason" in out,
                   "rc=%d status=%r notes_len=%d reason=%r tail=%r"
                   % (rc, stored("t-claim-notes", "status"), len(nc),
                      stored("t-claim-notes", "reason"), out[-160:])))
    rc, out = run("claim", "t-claim-plain", "--who", "claimer2")
    checks.append(("UNCHANGED: a plain `claim` still stores nothing and prints no extra NOTE",
                   rc == 0 and stored("t-claim-plain", "notes") == PREMISE
                   and stored("t-claim-plain", "reason") is None
                   and "no --notes/--reason supplied" not in out,
                   "rc=%d notes_len=%d reason=%r tail=%r"
                   % (rc, len(stored("t-claim-plain", "notes") or ""),
                      stored("t-claim-plain", "reason"), out[-160:])))

    # --- DEFECT (e) 2026-10-19: TWO blocked_by shapes on disk ----------------------------------------
    # CANONICAL = the list of ids both block paths write. The live queue also holds a bare STRING left
    # by a hand-written queue_txn() edit (measured 1 row of 63), so readers must accept BOTH or an
    # existing row is unreadable, and a write must canonicalise or the legacy row outlives the fix.
    rc, out = run("status")
    checks.append(("status renders a legacy bare-string blocked_by as ONE id, not as characters",
                   rc == 0 and "after t-seq-prereq" in out and "after t,-,s,e,q" not in out,
                   "rc=%d tail=%r" % (rc, out[-220:])))
    rc, out = run("unblock", "t-bbs-legacy", "--who", "releaser",
                  "--reason", "prerequisite is closed, so the hand-written hold is released")
    checks.append(("unblock of a legacy STRING row preserves a LIST in unblocked_from_blocked_by",
                   rc == 0 and stored("t-bbs-legacy", "status") == "open"
                   and stored("t-bbs-legacy", "unblocked_from_blocked_by") == ["t-seq-prereq"]
                   and stored("t-bbs-legacy", "blocked_by") == [],
                   "rc=%d history=%r tail=%r"
                   % (rc, stored("t-bbs-legacy", "unblocked_from_blocked_by"), out[-160:])))
    rc, out = run("block", "t-bbs-normalise", "--who", "selftest", "--reason", SEQREASON)
    checks.append(("a write NORMALISES a legacy comma-string blocked_by to the canonical list",
                   rc == 0 and stored("t-bbs-normalise", "blocked_by")
                   == ["t-seq-prereq", "t-seq-open2"]
                   and "CANONICALISED blocked_by" in out and "READBACK blocked_by" in out,
                   "rc=%d blocked_by=%r tail=%r"
                   % (rc, stored("t-bbs-normalise", "blocked_by"), out[-160:])))

    # --- claim takeover: re-dispatching work a dead agent left behind ---------------------------
    # The rule under test is NOT "old means free". The probe that matters is the heartbeat one: an
    # agent mid-`audit_bytematch --all` (~3,200 s) or mid-Tier-2 run is SILENT on its one item, so
    # an age-only gate would steal live work -- the same mistake that lost 11 of 12 writes on the
    # write lock. Thresholds come from env so a probe costs seconds; stamps are backdated IN THIS
    # TEMP COPY only, never in the live queue.
    TAGE = {"OPS_TAKEOVER_AGE": "60", "OPS_TAKEOVER_HARD": "3600"}

    def set_stamp(iid, secs=None, stamp=None):
        doc = json.load(open(qp, encoding="utf-8"))
        if stamp is None:
            stamp = (datetime.datetime.now()
                     - datetime.timedelta(seconds=secs)).strftime("%Y-%m-%d %H:%M:%S")
        for row in doc["items"]:
            if row["id"] == iid:
                row["updated"] = stamp
        with open(qp, "w", encoding="utf-8", newline="\n") as f:
            json.dump(doc, f, indent=1)
            f.write("\n")
        return stamp

    rc, out = run("claim", "t-take-young", "--who", "tw2t", env_extra=TAGE)
    checks.append(("a young claim still refuses a differing --who (owner, age, threshold named)",
                   rc != 0 and "claimed by stale_young" in out and "takeover needs 60s" in out
                   and stored("t-take-young", "owner") == "stale_young",
                   "rc=%d out=%r" % (rc, out[-150:])))
    oldstamp = set_stamp("t-take-old", 300)
    rc, out = run("claim", "t-take-old", "--who", "tw2t", env_extra=TAGE)
    checks.append(("an aged claim with NO sign of life is taken over (mode=age)",
                   rc == 0 and "TAKEOVER" in out and "mode=age" in out and "READBACK prev_" in out,
                   "rc=%d out=%r" % (rc, out[-150:])))
    checks.append(("the takeover left an audit trail: prev_owner/prev_updated/prev_status",
                   stored("t-take-old", "prev_owner") == "stale_old"
                   and stored("t-take-old", "prev_updated") == oldstamp
                   and stored("t-take-old", "prev_status") == "claimed"
                   and stored("t-take-old", "owner") == "tw2t",
                   "prev_owner=%r prev_updated=%r owner=%r"
                   % (stored("t-take-old", "prev_owner"), stored("t-take-old", "prev_updated"),
                      stored("t-take-old", "owner"))))
    set_stamp("t-take-hb", 300)
    rc, out = run("claim", "t-take-hb", "--who", "tw2t", env_extra=TAGE)
    checks.append(("NON-VACUITY: an aged claim whose owner is STILL working is NOT stolen",
                   rc != 0 and "not proof of death" in out
                   and "live_owner touched t-take-hb-b" in out
                   and stored("t-take-hb", "owner") == "live_owner",
                   "rc=%d out=%r" % (rc, out[-150:])))
    rc, out = run("claim", "t-take-force", "--who", "tw2t", "--takeover", "--reason", "operator")
    checks.append(("--takeover steals a YOUNG claim now and keeps the audit trail",
                   rc == 0 and "mode=force" in out
                   and stored("t-take-force", "prev_owner") == "stale_force"
                   and stored("t-take-force", "takeover")["reason"] == "operator",
                   "rc=%d out=%r prev=%r"
                   % (rc, out[-120:], stored("t-take-force", "prev_owner"))))
    rc, out = run("done", "t-take-old", "--who", "tw2t", "--reason", "worked after taking over")
    checks.append(("done works for the owner that took over",
                   rc == 0 and stored("t-take-old", "status") == "done",
                   "rc=%d out=%r" % (rc, out[-120:])))
    rc, out = run("done", "t-take-force", "--who", "notev", "--reason", "no")
    checks.append(("done by a NON-owner is STILL refused and names the --takeover exit",
                   rc != 0 and "claimed by tw2t" in out and "--takeover" in out
                   and stored("t-take-force", "status") == "claimed",
                   "rc=%d out=%r" % (rc, out[-150:])))
    rc, out = run("decline", "t-take-force", "--who", "notev", "--reason", "no")
    checks.append(("decline by a NON-owner is STILL refused and names the --takeover exit",
                   rc != 0 and "only that owner may decline it" in out
                   and "--takeover" in out and stored("t-take-force", "status") == "claimed",
                   "rc=%d out=%r" % (rc, out[-150:])))
    rc, out = run("block", "t-take-force", "--who", "notev", "--reason", "no")
    checks.append(("block by a NON-owner is STILL refused (no other transition weakened)",
                   rc != 0 and "only that owner may block it" in out
                   and stored("t-take-force", "status") == "claimed",
                   "rc=%d out=%r" % (rc, out[-150:])))
    set_stamp("t-take-badts", stamp="0")
    rc, out = run("claim", "t-take-badts", "--who", "tw2t", env_extra=TAGE)
    checks.append(("an unreadable `updated` stamp is never read as ancient",
                   rc != 0 and "unreadable" in out
                   and stored("t-take-badts", "owner") == "stale_bad",
                   "rc=%d out=%r" % (rc, out[-150:])))
    set_stamp("t-take-lock", 300)
    with open(env["OPS_QUEUE_LOCK"], "w", encoding="utf-8") as f:
        json.dump({"who": "stale_locky", "ts": time.time(), "pid": os.getpid()}, f)
    try:
        rc, out = run("claim", "t-take-lock", "--who", "tw2t", env_extra=TAGE)
    finally:
        _discard(env["OPS_QUEUE_LOCK"])
    checks.append(("an owner HOLDING THE BUILD LOCK is a sign of life (no takeover)",
                   rc != 0 and "BUILD lock" in out
                   and stored("t-take-lock", "owner") == "stale_locky",
                   "rc=%d out=%r" % (rc, out[-150:])))
    rc, out = run("claim", "t-take-hb", "--who", "pastcap",
                  env_extra=dict(TAGE, OPS_TAKEOVER_HARD="1"))
    checks.append(("past the HARD cap age alone wins (anti-deadlock) and the theft WARNES",
                   rc == 0 and "WARNING: taken over although" in out
                   and stored("t-take-hb", "prev_owner") == "live_owner",
                   "rc=%d out=%r" % (rc, out[-150:])))
    # --- DEFECT (f) 2026-10-19 08:00: prose with nowhere to go --------------------------------------
    # The report was a thread that BLOCKED and then UNBLOCKED an item it neither owned nor worked,
    # purely to reach the lossless notes append. Both halves of the fix are asserted here: the note
    # lands through the SAME merge + readback path a close uses, and the state machine does not move.
    NOTETXT = ("G5 GUARD: this item is lock-flagged -- do not run the matcher beside a sweep; "
               "measured 08:00 while adding the guard arm")
    ntf = textfile("note_g5.txt", NOTETXT)
    want_note = PREMISE + "\n\n[note] " + NOTETXT
    rc, out = run("note", "t-note-open", "--who", "noter", "--notes-file", ntf)
    nn = stored("t-note-open", "notes") or ""
    checks.append(("note appends on an OPEN, UNOWNED, lock-flagged item and keeps the premise "
                   "byte-exact (the 08:00 case had no CLI path at all)",
                   rc == 0 and nn == want_note and "READBACK notes" in out
                   and "STATE UNCHANGED" in out,
                   "rc=%d premise_len=%d stored_len=%d tail=%r"
                   % (rc, len(PREMISE), len(nn), out[-160:])))
    checks.append(("the note is ATTRIBUTED and no transition was faked: owner/status untouched, no "
                   "blocked_via, no unblocked_by on the row",
                   stored("t-note-open", "noted_by") == "noter"
                   and stored("t-note-open", "note_count") == 1
                   and stored("t-note-open", "owner") is None
                   and stored("t-note-open", "status") == "open"
                   and stored("t-note-open", "blocked_via") is None
                   and stored("t-note-open", "unblocked_by") is None,
                   "noted_by=%r count=%r owner=%r status=%r"
                   % (stored("t-note-open", "noted_by"), stored("t-note-open", "note_count"),
                      stored("t-note-open", "owner"), stored("t-note-open", "status"))))
    rc, out = run("note", "t-note-open", "--who", "noter", "--notes-file", ntf)
    checks.append(("the same note retried is NOT appended twice and stamps NOTHING -- the same dedupe "
                   "a retried close uses",
                   rc == 0 and (stored("t-note-open", "notes") or "") == want_note
                   and stored("t-note-open", "note_count") == 1 and "NOT duplicated" in out
                   and "NOTES UNCHANGED" in out,
                   "rc=%d count=%r tail=%r"
                   % (rc, stored("t-note-open", "note_count"), out[-160:])))
    rc, out = run("note", "t-note-claimed", "--who", "noter", "--notes", "observed while owned")
    checks.append(("a note on somebody else's CLAIMED item is not a claim: owner and status stand",
                   rc == 0 and stored("t-note-claimed", "owner") == "otheragent"
                   and stored("t-note-claimed", "status") == "claimed"
                   and stored("t-note-claimed", "notes") == "seed\n\n[note] observed while owned",
                   "rc=%d owner=%r status=%r notes=%r"
                   % (rc, stored("t-note-claimed", "owner"), stored("t-note-claimed", "status"),
                      stored("t-note-claimed", "notes"))))
    aged = set_stamp("t-note-age", 300)
    rc, out = run("note", "t-note-age", "--who", "noter", "--notes", "a warning from a third party")
    # Read the stamp BEFORE the claim below: `claim` is a transition and moves `updated` by design,
    # so comparing afterwards would only ever prove that a claim claims.
    after_note = stored("t-note-age", "updated")
    rc2, out2 = run("claim", "t-note-age", "--who", "tw2t", env_extra=TAGE)
    checks.append(("a note does NOT refresh `updated`: a third-party note cannot renew a dead agent's "
                   "claim and strand the work -- takeover still fires after it",
                   rc == 0 and after_note == aged and rc2 == 0 and "mode=age" in out2,
                   "note_rc=%d updated_after_note=%r want=%r claim_rc=%d tail=%r"
                   % (rc, after_note, aged, rc2, out2[-130:])))
    rc, out = run("note", "t-note-open", "--who", "noter", "--notes", "")
    checks.append(("an EMPTY note is REFUSED and stores nothing -- no READBACK line for nothing stored",
                   # "stored_len=" is what a READBACK line IS; the refusal sentence mentions the
                   # word READBACK itself, so matching on the word would make this arm unsatisfiable.
                   rc != 0 and "needs --notes" in out and "stored_len=" not in out
                   and (stored("t-note-open", "notes") or "") == want_note,
                   "rc=%d tail=%r" % (rc, out[-160:])))
    kept_len = len(stored("t-note-claimed", "notes") or "")
    rc, out = run("note", "t-note-claimed", "--who", "noter", "--notes", "REPLACED",
                  "--notes-mode", "replace")
    checks.append(("note --notes-mode replace is the same explicit escape hatch, and it says what it "
                   "discards",
                   rc == 0 and stored("t-note-claimed", "notes") == "REPLACED"
                   and "DISCARDED %d chars" % kept_len in out,
                   "rc=%d notes=%r tail=%r" % (rc, stored("t-note-claimed", "notes"), out[-160:])))

    # --- DEFECT (g): closed_by/closed_ts lived on 25 rows with NO writer in this file ----------------
    rc, out = run("done", "t-close-stamp", "--who", "selftest", "--notes", "closed with a stamp")
    checks.append(("close writes closed_by/closed_ts with READBACK (owner is who WORKED it; closed_by "
                   "differs from owner on 18 of the 25 existing rows)",
                   rc == 0 and stored("t-close-stamp", "closed_by") == "selftest"
                   and bool(stored("t-close-stamp", "closed_ts"))
                   and "READBACK closed_by" in out and "READBACK closed_ts" in out,
                   "rc=%d closed_by=%r closed_ts=%r tail=%r"
                   % (rc, stored("t-close-stamp", "closed_by"),
                      stored("t-close-stamp", "closed_ts"), out[-140:])))
    first_ts = stored("t-close-stamp", "closed_ts")
    rc, out = run("done", "t-close-stamp", "--who", "selftest", "--notes", "a retried close")
    checks.append(("a RETRIED close keeps the FIRST closed_by/closed_ts -- history a re-run can "
                   "rewrite is not history",
                   rc == 0 and stored("t-close-stamp", "closed_ts") == first_ts
                   and stored("t-close-stamp", "closed_by") == "selftest",
                   "rc=%d closed_ts=%r was=%r" % (rc, stored("t-close-stamp", "closed_ts"), first_ts)))
    rc, out = run("done", "t-close-bare", "--who", "selftest")
    checks.append(("a BARE close STILL warns that it recorded no evidence -- closed_* is provenance, "
                   "not something the caller supplied",
                   rc == 0 and "records no evidence" in out
                   and stored("t-close-bare", "closed_by") == "selftest",
                   "rc=%d tail=%r closed_by=%r"
                   % (rc, out[-140:], stored("t-close-bare", "closed_by"))))

    # --- concurrent writers: the defect that corrupted the LIVE queue twice on 2026-10-18 ------
    # Every probe above is single-process, so none of them could ever have caught the incident.
    # This fanout drives N separate PROCESSES at one queue file. It runs against qp under tmp and
    # never against docs/evidence/_audit/ops_queue.json -- the real-queue-untouched check at the
    # end of this function is what proves that claim.
    N = 12
    infos = []
    # LOAD SENSITIVITY, MEASURED BEFORE TOUCHING THIS BLOCK. Three threads had reported these arms
    # red about 1 run in 15 under a real gate sweep; re-measured here on the same machine while a
    # byte sweep held the build lock: 2 red in 8 full selftest runs (25%), and with the tool's own
    # OPS_QUEUE_DEBUG logging switched on, 0 red in 10 -- so the flake is real, load-coupled and
    # timing-sensitive, and every one of those reds printed the SAME accusation: "last writer won
    # and 1 add vanished". Two separate things were hiding behind that one message:
    #   * the fixture inherits the OPERATIONAL wait bound (120 s) that the live queue wants, which
    #     a 12-way serialised fanout on a contended disk can reach without any mutex being wrong;
    #   * a writer that is cut off writes NOTHING, so its payload is missing for a reason that is
    #     not a lost update, and the arm had no way to tell the two apart.
    # So: an explicit, generous, BOUNDED bound for the fanout only (BOUNDED on purpose -- a
    # genuinely stuck holder must produce a red arm in CONC_WAIT seconds, not a hung agent), the
    # fixture keeps its own lock namespace (the writelock is derived from OPS_QUEUE_PATH, which is
    # already under tmp), and every red line is classified by _writer_outcome. What is NOT done and
    # must not be: retry a writer until it goes green. The predicate "every payload is on disk"
    # is untouched, and a writer that exits 0 without its payload is still fatal.
    CONC_WAIT = "600"
    adbg = os.path.join(tmp, "conc_add.dbg")
    cdbg = os.path.join(tmp, "conc_claim.dbg")

    def fanout(argvs, queue_path, tgt=None, extra=None, dbg=None):
        # tgt defaults to the tool under test; the non-vacuity control passes the lock-disabled
        # copy. Forgetting to pass it made that control run the REAL tool and report "no overlap"
        # for three straight runs, so the parameter is explicit rather than implicit.
        e = dict(env, OPS_QUEUE_PATH=queue_path, OPS_QUEUE_LOCK_WAIT=CONC_WAIT)
        if dbg:
            e["OPS_QUEUE_DEBUG"] = dbg
        if extra:
            e.update(extra)   # after CONC_WAIT so a control can name its own bound
        exe = tgt or target
        ps = [subprocess.Popen([sys.executable, exe] + list(av), stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT, env=e, text=True,
                               encoding="utf-8", errors="replace") for av in argvs]
        out = []
        for p in ps:
            text = p.communicate()[0] or ""   # communicate() first: returncode is None until it runs
            out.append((p.returncode, text))
        return out

    def reparse(path):
        try:
            with open(path, encoding="utf-8") as f:
                return [it["id"] for it in json.load(f)["items"]], None
        except Exception as exc:
            return [], str(exc)

    def lock_trace(dbg):
        """Measured lock interleaving for one fanout -> (acquires, timeouts, mean slot seconds).

        The _dbg timestamps are the tool's OWN record ("reading the interleaving beats guessing at
        it"), so this is a measurement of how long a critical section actually took under whatever
        load exists right now -- the number that says whether the arm can still see a race.
        """
        acq, to = [], 0
        if dbg and os.path.exists(dbg):
            with open(dbg, encoding="utf-8", errors="replace") as f:
                for ln in f:
                    if "lock ACQUIRED" in ln:
                        try:
                            acq.append(float(ln.split()[0]))
                        except (ValueError, IndexError):
                            pass
                    elif "lock TIMEOUT" in ln:
                        to += 1
        slot = (max(acq) - min(acq)) / max(1, len(acq) - 1) if len(acq) > 1 else 0.0
        return len(acq), to, slot

    def oc_detail(oc, writers, prefix=""):
        """Say WHICH failure a red fanout arm actually is, and quote the writer that said so.

        The old detail quoted results[0] -- the FIRST writer, which is almost never the one that
        failed -- so three threads read a red arm and could not tell a lost write from a writer
        that never wrote. This names the writers and quotes their own output.
        """
        tails = dict((tag, (out or "").strip()[-160:])
                    for tag, rc, out in writers if rc != 0)
        # For a writer this arm cannot classify, the slice is the whole diagnosis: the identifying
        # words are at the START of the message. Quote it in full up to a sane cap so a red run
        # names its own cause instead of being re-investigated by the next three threads.
        tails_full = dict((tag, (out or "").strip()[:700])
                         for tag, rc, out in writers if rc != 0)
        bits = []
        if oc["lost"]:
            bits.append("LOST WRITE: %s exited 0 and its payload is NOT on disk -- a clobbered "
                        "read-modify-write, the failure these arms exist to catch" %
                        ",".join(oc["lost"][:4]))
        if oc["refused"]:
            bits.append("REFUSED-LOCK: %s printed the tool's own lock-wait refusal, so it wrote "
                        "NOTHING: the fixture was contended, this is NOT a lost update and it was "
                        "NOT retried. tail=%r" %
                        (",".join(oc["refused"][:2]),
                         [tails.get(t) for t in oc["refused"][:2]]))
        if oc["other"]:
            bits.append("UNATTRIBUTED: %s exited non-zero for a reason this arm cannot name, and "
                        "is NOT being labelled contention. FULL OUTPUT=%r" %
                        (",".join(oc["other"][:2]),
                         [tails_full.get(t) for t in oc["other"][:2]]))
        return (prefix if not bits else prefix + " | " if prefix else "") + "; ".join(bits)

    # Tearing scales with how long a save takes, and the incident happened on a ~1.9 MB queue.
    # A bulk filler note makes this copy the same ORDER of magnitude as the live file instead of
    # a toy where the race window is ~0 -- a green here would otherwise prove nothing.
    with open(qp, encoding="utf-8") as f:
        bulk = json.load(f)
    bulk["items"].append({"id": "bulk", "kind": "housekeeping", "status": "done",
                          "target": "selftest bulk filler", "notes": "x" * 1500000,
                          "owner": "selftest", "updated": now()})
    with open(qp, "w", encoding="utf-8", newline="\n") as f:
        json.dump(bulk, f, indent=1)
        f.write("\n")

    results = fanout([["add", "--id", "conc-%d" % i, "--kind", "housekeeping",
                       "--target", "selftest-concurrency", "--notes", "writer %d" % i]
                      for i in range(N)], qp, dbg=adbg)
    rcs = sorted({rc for rc, _ in results})
    writers = [("conc-%d" % i, results[i][0], results[i][1]) for i in range(len(results))]
    checks.append(("concurrent add x%d: every writer exited 0" % N, rcs == [0],
                   "rcs=%s" % rcs))
    ids, torn = reparse(qp)
    checks.append(("concurrent add x%d: queue still parses (no 'Extra data')" % N, torn is None,
                   "TORN WRITE: %s" % torn))
    gained = len([i for i in ids if i.startswith("conc-")])
    dups = sorted({i for i in ids if ids.count(i) > 1})
    oc_add = _writer_outcome(writers, set(ids))
    checks.append(("concurrent add x%d: all %d adds survived (no lost update)" % (N, N),
                   gained == N,
                   "%d/%d present -- NOT a verdict, a symptom. " % (gained, N)
                   + oc_detail(oc_add, writers)))
    checks.append(("concurrent add x%d: no duplicate ids" % N, not dups, "dups=%s" % dups))
    acq_a, to_a, slot_a = lock_trace(adbg)
    worst_a = slot_a * (N - 1)
    head_a = (float(CONC_WAIT) / worst_a) if worst_a > 0 else 0.0
    infos.append("concurrency fixture: %d writers serialised, mean critical section %.2fs -> "
                 "worst-case wait %.1fs against the %ss bound = %.0fx headroom, timeouts=%d"
                 % (N, slot_a, worst_a, CONC_WAIT, head_a, to_a))
    checks.append(("concurrent add x%d: the fixture can still SEE a 12-way race (>=10x headroom "
                   "against its own wait bound)" % N,
                   acq_a >= 2 and to_a == 0 and worst_a * 10 < float(CONC_WAIT),
                   "ENVIRONMENT SATURATED, not an arm failure: mean critical section %.2fs x %d "
                   "writers = %.1fs against a %ss bound (%.1fx). This machine cannot give the "
                   "fixture 10x headroom right now, so the fanout above measured less than it "
                   "claims -- re-run when the load is lower rather than trusting a green."
                   % (slot_a, N - 1, worst_a, CONC_WAIT, head_a)))

    # Second fanout: in-place transitions, not inserts, so a whole-document rewrite that drops a
    # sibling claim is caught too.
    tids = ["t-conc-%d" % i for i in range(N)]
    with open(qp, encoding="utf-8") as f:
        base = json.load(f)
    base["items"] += [{"id": i, "kind": "housekeeping", "status": "open", "target": "selftest",
                       "notes": "", "owner": None, "updated": now()} for i in tids]
    with open(qp, "w", encoding="utf-8", newline="\n") as f:
        json.dump(base, f, indent=1)
        f.write("\n")
    cres = fanout([["claim", i, "--who", "cw" + i.split("-")[-1]] for i in tids], qp,
                  dbg=cdbg)
    ids2, torn2 = reparse(qp)
    with open(qp, encoding="utf-8") as f:
        doc2 = json.load(f) if torn2 is None else {"items": []}
    owners = {it["id"]: (it.get("status"), it.get("owner")) for it in doc2["items"]}
    bad = [i for i in tids if owners.get(i) != ("claimed", "cw" + i.split("-")[-1])]
    lost_adds = N - len([i for i in ids2 if i.startswith("conc-")])
    cwriters = [(tids[i], cres[i][0], cres[i][1]) for i in range(len(cres))]
    # `present` here is the CLAIM, not the id: a claim writer that exited 0 while its item is still
    # open is a lost claim exactly the way a lost add is a lost write, so it goes through the same
    # classifier instead of the same ambiguous sentence.
    oc_cl = _writer_outcome(cwriters, {i for i in tids if owners.get(i) == ("claimed",
                                                                        "cw" + i.split("-")[-1])})
    checks.append(("concurrent claim x%d: no lost claim, no lost add, parses" % N,
                   torn2 is None and not bad and lost_adds == 0,
                   "torn=%s wrong=%s lost_adds=%d -- NOT a verdict, a symptom. "
                   % (torn2, bad[:3], lost_adds) + oc_detail(oc_cl, cwriters)))

    leftovers = sorted(n for n in os.listdir(tmp)
                       if n.endswith(".tmp") or n.endswith(".writelock"))
    checks.append(("no orphaned .tmp / .writelock left beside the queue", not leftovers,
                   "left behind: %s" % leftovers))

    # --- stale-lock rules, with the test overrides so they cost seconds instead of minutes ------
    def lock_case(name, iid, make_lock):
        cdir = os.path.join(tmp, "stale_" + name)
        os.makedirs(cdir, exist_ok=True)
        cq = os.path.join(cdir, "q.json")
        with open(cq, "w", encoding="utf-8", newline="\n") as f:
            json.dump({"updated": now(), "source": None, "items": [
                {"id": iid, "kind": "housekeeping", "status": "claimed", "target": "t",
                 "notes": "", "owner": "selftest", "updated": now()}]}, f, indent=1)
            f.write("\n")
        make_lock(cq + ".writelock")
        e2 = dict(env, OPS_QUEUE_PATH=cq, OPS_QUEUE_LOCK_TTL="1", OPS_QUEUE_LOCK_HARD_CAP="8",
                  OPS_QUEUE_LOCK_WAIT="2", OPS_QUEUE_LOCK_EMPTY_GRACE="1")
        r = subprocess.run([sys.executable, target, "done", iid, "--who", "selftest"],
                           capture_output=True, text=True, encoding="utf-8", errors="replace",
                           env=e2)
        ids_now, err = reparse(cq)
        return (r.returncode, (r.stdout or "") + (r.stderr or ""),
                os.path.exists(cq + ".writelock"), err)

    rc, out, still_locked, _ = lock_case(
        "deadpid", "s-dead", lambda p: open(p, "w", encoding="utf-8").write(
            json.dumps({"pid": 999999, "ts": time.time() - 30})))
    checks.append(("stale lock held by a DEAD pid is reclaimed", rc == 0,
                   "rc=%d out=%r" % (rc, out[-140:])))

    # age must sit BETWEEN ttl(1) and hard_cap(8) here: past the cap even a live holder is
    # reclaimed, which is the anti-deadlock rule, not a theft bug.
    rc, out, still_locked, _ = lock_case(
        "livepid", "s-live", lambda p: open(p, "w", encoding="utf-8").write(
            json.dumps({"pid": os.getpid(), "ts": time.time() - 4})))
    checks.append(("a lock held by a LIVE pid is NOT stolen (no lost update by theft)",
                   rc != 0 and still_locked and "alive=True" in out,
                   "rc=%d lock_still_there=%s out=%r" % (rc, still_locked, out[-140:])))

    def _mk_empty(p):
        open(p, "w").close()
        os.utime(p, (time.time() - 30, time.time() - 30))

    rc, out, _, _ = lock_case("emptylock", "s-empty", _mk_empty)
    checks.append(("a zero-byte lock is reclaimed after the grace window", rc == 0,
                   "rc=%d out=%r" % (rc, out[-140:])))

    # NON-VACUITY CONTROL for the lock: same fanout against a copy whose write lock is disabled
    # while unique-tmp + validate stay in place. It MUST lose writers -- that measurement is the
    # evidence that requirement 4's "unique tmp + validate + retry" is not sufficient on its own.
    fixed = open(os.path.abspath(__file__), encoding="utf-8", newline="").read()
    # Disable ONLY the mutex; unique temp + validate + retry stay in force. Shimmed at the call
    # site so the copy differs from the real tool in exactly one statement.
    nl = fixed.replace("        self.path = _acquire_queue_lock()", "        self.path = None")
    if nl == fixed:
        infos.append("CONTROL NOT RUN: could not build the lock-disabled copy")
    else:
        nlp = os.path.join(tmp, "nolock_target.py")
        with open(nlp, "w", encoding="utf-8", newline="\n") as f:
            f.write(nl)
        nlq = os.path.join(tmp, "nolock_queue.json")
        # The control's queue is deliberately heavier than the real one: without the mutex the
        # critical section is the write itself, so a bigger document is a wider race window. At
        # the live file's ~1.9 MB the writers sometimes finish before the next one starts, and a
        # control that never overlaps proves nothing.
        with open(qp, encoding="utf-8") as f:
            heavy = json.load(f)
        heavy["items"].append({"id": "heavy", "kind": "housekeeping", "status": "done",
                               "target": "selftest control filler", "notes": "x" * 8000000,
                               "owner": "selftest", "updated": now()})
        with open(nlq, "w", encoding="utf-8", newline="\n") as f:
            json.dump(heavy, f, indent=1)
            f.write("\n")
        got = fanout([["add", "--id", "nl-%d" % i, "--kind", "housekeeping", "--target", "control",
                       "--notes", "control writer %d" % i] for i in range(N)], nlq, tgt=nlp)
        if all(rc == 0 for rc, _ in got):
            pass
        else:
            infos.append("control: %d/%d lock-disabled writers exited non-zero"
                         % (sum(1 for rc, _ in got if rc != 0), N))
        nlids, nltorn = reparse(nlq)
        nlgained = len([i for i in nlids if i.startswith("nl-")])
        if nltorn is not None:
            infos.append("CONTROL BIT (torn): lock-disabled copy left an UNPARSEABLE queue: %s"
                         % nltorn[:90])
        elif nlgained < N:
            infos.append("CONTROL BIT: lock-disabled copy kept %d/%d adds -> unique tmp + "
                         "validate alone is insufficient, the write lock is required"
                         % (nlgained, N))
        else:
            infos.append("CONTROL DID NOT BITE this run (lock-disabled copy kept all %d adds) "
                         "-- the writers did not overlap; re-run selftest before trusting the "
                         "lost-update claim" % N)
    # --- NON-VACUITY IN BOTH DIRECTIONS (2026-10-19) -------------------------------------------------
    # A red concurrency arm now prints a CLASS, which makes the classifier load-bearing -- and a
    # classifier that only ever said "lost write" would be as useless as one that only ever said
    # "refused". Neither direction may depend on winning a race, so BOTH classes are INJECTED and
    # both arms below are deterministic:
    #   RED      -- real writer processes write a real fixture, then one writer's payload is deleted
    #               from the file by hand. That is byte-for-byte what a clobber leaves behind, and it
    #               must read as LOST WRITE with zero refusals.
    #   REFUSED  -- the write lock is held by a LIVE pid (this process) with a 0.2 s wait bound, so
    #               the writer MUST refuse: rc!=0, its own refusal text, nothing written, fixture
    #               bytes untouched. It must read as REFUSED with ZERO lost writes.
    inj = os.path.join(tmp, "inject_queue.json")
    with open(inj, "w", encoding="utf-8", newline="\n") as f:
        json.dump({"updated": now(), "source": None, "items": [
            {"id": "inj-seed", "kind": "housekeeping", "status": "done", "target": "t",
             "notes": "n", "owner": "selftest", "updated": now()}]}, f, indent=1)
        f.write("\n")
    inj_ids = ["inj-%d" % i for i in range(4)]
    inj_res = fanout([["add", "--id", i, "--kind", "housekeeping", "--target", "inject",
                       "--notes", "inj writer"] for i in inj_ids], inj)
    inj_now, inj_torn = reparse(inj)
    victim = inj_ids[0] if (inj_torn is None and all(i in inj_now for i in inj_ids)) else None
    if victim:
        doc_inj = json.load(open(inj, encoding="utf-8"))
        doc_inj["items"] = [x for x in doc_inj["items"] if x["id"] != victim]
        with open(inj, "w", encoding="utf-8", newline="\n") as f:
            json.dump(doc_inj, f, indent=1)
            f.write("\n")
    inj_after, _ = reparse(inj)
    oc_inj = _writer_outcome([(inj_ids[i], inj_res[i][0], inj_res[i][1])
                              for i in range(len(inj_res))], set(inj_after))
    checks.append(("CONTROL (RED direction): a real lost write injected into the fixture reads as LOST "
                   "WRITE, never as contention",
                   victim is not None and oc_inj["lost"] == [victim] and not oc_inj["refused"]
                   and not oc_inj["other"],
                   "victim=%r lost=%r refused=%r other=%r rcs=%s"
                   % (victim, oc_inj["lost"], oc_inj["refused"], oc_inj["other"],
                      sorted(set(rc for rc, _ in inj_res)))))
    held = os.path.join(tmp, "envcontended_queue.json")
    with open(held, "w", encoding="utf-8", newline="\n") as f:
        json.dump({"updated": now(), "source": None, "items": []}, f, indent=1)
        f.write("\n")
    with open(held + ".writelock", "w", encoding="utf-8", newline="\n") as f:
        json.dump({"pid": os.getpid(), "ts": time.time(),
                   "cmd": "selftest contention holder"}, f)
    held_before = open(held, "rb").read()
    env_res = fanout([["add", "--id", "env-0", "--kind", "housekeeping", "--target", "t",
                       "--notes", "must not land"]], held,
                     extra={"OPS_QUEUE_LOCK_WAIT": "0.2", "OPS_QUEUE_LOCK_TTL": "600",
                            "OPS_QUEUE_LOCK_HARD_CAP": "3600"})
    oc_env = _writer_outcome([("env-0", env_res[0][0], env_res[0][1])], set(reparse(held)[0]))
    checks.append(("CONTROL (REFUSED direction): a writer denied by a LIVE holder reads as REFUSED "
                   "with ZERO lost writes and the fixture bytes untouched",
                   oc_env["refused"] == ["env-0"] and not oc_env["lost"] and not oc_env["other"]
                   and LOCK_REFUSAL_MARK in (env_res[0][1] or "")
                   and open(held, "rb").read() == held_before,
                   "rc=%s lost=%r other=%r out=%r"
                   % (env_res[0][0], oc_env["lost"], oc_env["other"],
                      (env_res[0][1] or "")[-160:])))
    try:
        os.remove(held + ".writelock")
    except OSError:
        pass


    # --- BUILD-LOCK DISPATCH, LIVENESS and UNFLAG arms --------------------------------------------
    # The four DISPATCH arms below are the properties the gate packet verified BY HAND on scratch
    # fixtures (docs/evidence/gate/evidence-queue-lock-flag-gate-turing-2026-10-19.md, "Verified four
    # ways"): lock free => offered AND claimable; held => withheld and refused with the item left
    # open; held => a lock-free item still claimable; holder => allowed. Hand-verified is one refactor
    # away from a silent regression and the failure they guard is a FALSE DIFF on the shared obj, so
    # they are arms now. Everything here runs in this temp tree -- never the live queue, which the
    # real-queue-untouched check at the end of this function proves.
    REQ = {"id": "d-req", "kind": "housekeeping", "status": "open", "target": "dispatch probe",
           "notes": "run a full sweep and match_function_2", "requires_build_lock": True,
           "owner": None, "updated": now()}
    FREE = {"id": "d-free", "kind": "housekeeping", "status": "open", "target": "dispatch probe",
            "notes": "reads LR2.MAP only", "requires_build_lock": False,
            "lock_flag_reason": "selftest adjudication: reads maps and retail bytes only, compiles "
                                "nothing, and must stay dispatchable while a sweep holds the lock",
            "owner": None, "updated": now()}
    REASON = ("selftest adjudication: this item reads maps and retail bytes only, compiles nothing, "
              "touches no golden and no obj, and must be dispatchable while another agent holds the "
              "build lock")
    DEAD = [{"pid": 999999, "ppid": 4, "name": "gone.exe", "ctime": 1}]

    def bcase(name, items, lock_text=None, exempt=None):
        """One isolated queue + build-lock (+ optional allowlist) under an absolute temp path."""
        cdir = os.path.join(tmp, "bcase_" + name)
        os.makedirs(cdir, exist_ok=True)
        cq = os.path.join(cdir, "q.json")
        with open(cq, "w", encoding="utf-8", newline="\n") as f:
            json.dump({"updated": now(), "source": None, "items": items}, f, indent=1)
            f.write("\n")
        ce = dict(env, OPS_QUEUE_PATH=cq, OPS_QUEUE_LOCK=os.path.join(cdir, "b.lock"))
        if exempt is not None:
            ep = os.path.join(cdir, "exempt.json")
            with open(ep, "w", encoding="utf-8", newline="\n") as f:
                json.dump({"exempt": exempt}, f, indent=1)
            ce["OPS_QUEUE_EXEMPT"] = ep
        if lock_text is not None:
            with open(ce["OPS_QUEUE_LOCK"], "w", encoding="utf-8", newline="\n") as f:
                f.write(lock_text)
        return ce, cq, cdir

    def bstored(cq, iid, key):
        try:
            doc = json.load(open(cq, encoding="utf-8"))
        except Exception:
            return "<queue unreadable>"
        for row in doc.get("items", []):
            if row.get("id") == iid:
                return row.get(key)
        return "<item missing>"

    def locktext(who, **kw):
        d = {"who": who, "ts": time.time(), "pid": 999999}
        d.update(kw)
        return json.dumps(d)

    def verdict_of(out):
        m = re.search(r'verdict":\s*"([A-Z_]+)"', out)
        return m.group(1) if m else "<no verdict in output>"

    # ---- the four documented dispatch arms ----
    e, cq, cdir = bcase("free", [dict(REQ), dict(FREE)])
    rc, out = run("next", env_extra=e)
    checks.append(("lock FREE: `next` OFFERS a lock-required item",
                   rc == 0 and '"id": "d-req"' in out,
                   "rc=%d tail=%r" % (rc, out[-140:])))
    rc, out = run("claim", "d-req", "--who", "alice", env_extra=e)
    checks.append(("lock FREE: a lock-required item is CLAIMABLE",
                   rc == 0 and bstored(cq, "d-req", "owner") == "alice",
                   "rc=%d tail=%r" % (rc, out[-140:])))
    e, cq, cdir = bcase("held", [dict(REQ), dict(FREE)], locktext("bob"))
    rc, out = run("next", env_extra=e)
    checks.append(("lock HELD: `next` does NOT offer the lock-required item, it offers the lock-free "
                   "one instead",
                   rc == 0 and '"id": "d-req"' not in out and '"id": "d-free"' in out,
                   "rc=%d tail=%r" % (rc, out[-170:])))
    e2, cq2, cdir2 = bcase("heldonly", [dict(REQ)], locktext("bob"))
    rc, out = run("next", env_extra=e2)
    checks.append(("lock HELD with nothing lock-free: `next` prints the WITHHELD count and offers "
                   "nothing -- the same message the gate packet quoted for 171 items",
                   rc == 0 and "WITHHELD" in out and "d-req" in out and '"id"' not in out,
                   "rc=%d tail=%r" % (rc, out[-170:])))
    rc, out = run("claim", "d-req", "--who", "alice", env_extra=e)
    checks.append(("lock HELD: `claim` of a lock-required item is REFUSED, item left open and unowned",
                   rc != 0 and "requires the build lock" in out and "bob" in out
                   and bstored(cq, "d-req", "status") == "open"
                   and bstored(cq, "d-req", "owner") is None, "rc=%d tail=%r" % (rc, out[-170:])))
    rc, out = run("claim", "d-free", "--who", "alice", env_extra=e)
    checks.append(("lock HELD: an adjudicated LOCK-FREE item is still claimable (not permanently red)",
                   rc == 0 and bstored(cq, "d-free", "owner") == "alice",
                   "rc=%d tail=%r" % (rc, out[-140:])))
    rc, out = run("claim", "d-req", "--who", "bob", env_extra=e)
    checks.append(("lock HELD: the HOLDER may claim the lock-required item",
                   rc == 0 and bstored(cq, "d-req", "owner") == "bob",
                   "rc=%d tail=%r" % (rc, out[-140:])))

    # ---- liveness: what the lock file can prove, and what it cannot ----
    elive, cq, cdir = bcase("live", [dict(FREE)])
    rc, out = run("lock", "acquire", "--who", "livelock", "--heartbeat-dir", cdir, env_extra=elive)
    checks.append(("lock acquire records a HOLDER HANDLE that survives the acquiring process",
                   rc == 0 and "holder handle: " in out and "python.exe" in out,
                   "rc=%d tail=%r" % (rc, out[-170:])))
    rc, out = run("lock", "status", env_extra=elive)
    checks.append(("LIVENESS: the surviving ancestor reads PROVEN_ALIVE (pid + creation time match)",
                   rc == 0 and verdict_of(out) == "PROVEN_ALIVE"
                   and "creation time both match" in out, "rc=%d verdict=%s" % (rc, verdict_of(out))))
    checks.append(("`lock status` says plainly that pid is the ACQUIRER and stale is only the valve",
                   "It is NEVER a liveness signal" in out and "TAKEOVER VALVE" in out
                   and "LIVENESS PROVEN_ALIVE ::" in out, "tail=%r" % out[-260:]))
    rc, out = run("lock", "touch", "--who", "nottheholder", env_extra=elive)
    checks.append(("`lock touch` by a NON-holder is refused (only the holder refreshes a heartbeat)",
                   rc != 0 and "only the holder may refresh" in out,
                   "rc=%d tail=%r" % (rc, out[-140:])))
    rc, out = run("lock", "touch", "--who", "livelock", env_extra=elive)
    touched = None
    try:
        touched = json.load(open(elive["OPS_QUEUE_LOCK"], encoding="utf-8")).get("touch_count")
    except Exception:
        pass
    checks.append(("`lock touch` by the holder records a heartbeat the report can use",
                   rc == 0 and "heartbeat #1" in out and touched == 1,
                   "rc=%d count=%r tail=%r" % (rc, touched, out[-140:])))
    rc, out = run("lock", "release", "--who", "livelock", env_extra=elive)
    checks.append(("the liveness probes leave no build lock behind",
                   rc == 0 and not os.path.exists(elive["OPS_QUEUE_LOCK"]),
                   "rc=%d still_there=%s" % (rc, os.path.exists(elive["OPS_QUEUE_LOCK"]))))
    e, cq, cdir = bcase("dead", [dict(FREE)], locktext("ghost", holder_handle=DEAD))
    rc, out = run("lock", "status", env_extra=e)
    checks.append(("NON-VACUITY: a dead handle chain reads NOT_PROVEN (the signal CAN disagree)",
                   verdict_of(out) == "NOT_PROVEN" and "NOT PROVEN ::" in out,
                   "rc=%d verdict=%s" % (rc, verdict_of(out))))
    e, cq, cdir = bcase("recycled", [dict(FREE)],
                        locktext("ghost2", holder_handle=[{"pid": os.getpid(), "ppid": 4,
                                                           "name": "python.exe", "ctime": 1}]))
    rc, out = run("lock", "status", env_extra=e)
    checks.append(("NON-VACUITY: a LIVE pid with a mismatched creation time is NOT proof (recycling)",
                   verdict_of(out) == "NOT_PROVEN", "rc=%d verdict=%s" % (rc, verdict_of(out))))
    e, cq, cdir = bcase("queueproof",
                        [{"id": "qa-1", "kind": "housekeeping", "status": "claimed", "target": "t",
                          "notes": "", "owner": "hopper", "updated": now()}],
                        locktext("hopper", ts=time.time() - 8000, holder_handle=DEAD))
    rc, out = run("lock", "status", env_extra=e)
    checks.append(("LIVENESS: an item the holder OWNS that moved recently proves it is working",
                   verdict_of(out) == "PROVEN_ALIVE_BY_QUEUE" and "qa-1" in out,
                   "rc=%d verdict=%s" % (rc, verdict_of(out))))
    e, cq, cdir = bcase("heartbeat", [dict(FREE)],
                        locktext("throb", ts=time.time() - 60, touch_count=3, holder_handle=DEAD))
    rc, out = run("lock", "status", env_extra=e)
    checks.append(("LIVENESS: a refreshed heartbeat is a fourth independent sign of life",
                   verdict_of(out) == "PROVEN_ALIVE_BY_HEARTBEAT",
                   "rc=%d verdict=%s" % (rc, verdict_of(out))))

    # ---- unflag: a first-class, fail-closed adjudication path ----
    u = [{"id": "u-req", "kind": "housekeeping", "status": "open", "target": "unflag probe",
          "notes": "never run match_function_2 here; do not acquire the build lock",
          "requires_build_lock": True, "owner": None, "updated": now()},
         {"id": "u-compile", "kind": "byte-match", "status": "open", "target": "unflag probe",
          "notes": "never compile anything", "requires_build_lock": True,
          "owner": None, "updated": now()},
         {"id": "u-bare", "kind": "housekeeping", "status": "open", "target": "unflag probe",
          "notes": "run a sweep with match_function_2", "requires_build_lock": False,
          "owner": None, "updated": now()}]
    e, cq, cdir = bcase("unflag", [dict(x) for x in u], locktext("bob"))
    rc, out = run("unflag", "u-req", "--who", "coord", "--reason", "too short", env_extra=e)
    checks.append(("unflag with a short reason is REFUSED and the flag stays True (fail closed)",
                   rc != 0 and "REFUSED" in out and "40 characters" in out
                   and bstored(cq, "u-req", "requires_build_lock") is True,
                   "rc=%d tail=%r" % (rc, out[-170:])))
    rc, out = run("unflag", "u-compile", "--who", "coord", "--reason", REASON, env_extra=e)
    checks.append(("unflag on a COMPILE-KIND item is refused (kind beats prose)",
                   rc != 0 and "compile work BY DEFINITION" in out
                   and bstored(cq, "u-compile", "requires_build_lock") is True,
                   "rc=%d tail=%r" % (rc, out[-170:])))
    rc, out = run("claim", "u-bare", "--who", "alice", env_extra=e)
    checks.append(("FAIL CLOSED end-to-end: explicit False with NO reason still needs the lock",
                   rc != 0 and "requires the build lock" in out
                   and bstored(cq, "u-bare", "status") == "open",
                   "rc=%d tail=%r" % (rc, out[-170:])))
    rc, out = run("unflag", "u-req", "--who", "coord", "--reason", REASON, env_extra=e)
    checks.append(("unflag with a substantive reason lands False + reason + who + READBACK",
                   rc == 0 and bstored(cq, "u-req", "requires_build_lock") is False
                   and bstored(cq, "u-req", "lock_flag_adjudicated_by") == "coord"
                   and "READBACK lock_flag_reason" in out,
                   "rc=%d tail=%r" % (rc, out[-170:])))
    rc, out = run("claim", "u-req", "--who", "alice", env_extra=e)
    checks.append(("BOTH DIRECTIONS: the adjudicated item IS claimable while the lock is held",
                   rc == 0 and bstored(cq, "u-req", "owner") == "alice",
                   "rc=%d tail=%r" % (rc, out[-170:])))
    e, cq, cdir = bcase("allowlist",
                        [{"id": "u-meta", "kind": "housekeeping", "status": "open",
                          "target": "about requires_build_lock and the build lock",
                          "requires_build_lock": True, "owner": None, "updated": now()}],
                        locktext("bob"),
                        exempt=[{"id": "u-meta", "reason": "meta item about the lock mechanism"}])
    rc, out = run("unflag", "u-meta", "--who", "coord", "--reason", REASON, env_extra=e)
    checks.append(("unflag on an ALLOWLISTED item is refused (decide it in the audited file)",
                   rc != 0 and "allowlist" in out
                   and bstored(cq, "u-meta", "requires_build_lock") is True,
                   "rc=%d tail=%r" % (rc, out[-170:])))
    e, cq, cdir = bcase("addfree", [dict(FREE)])
    rc, out = run("add", "--id", "a-free", "--kind", "housekeeping", "--target", "reads maps only",
                  "--notes", "never run match_function_2 here", "--unflag-reason", REASON, env_extra=e)
    checks.append(("add --unflag-reason adjudicates AT BIRTH instead of leaving a hand-edit",
                   rc == 0 and bstored(cq, "a-free", "requires_build_lock") is False
                   and bstored(cq, "a-free", "lock_flag_adjudicated_via") == "add --unflag-reason"
                   and "ADJUDICATED LOCK-FREE" in out and "OVERRIDES the add-time stamp" in out,
                   "rc=%d tail=%r" % (rc, out[-170:])))
    rc, out = run("add", "--id", "a-bad", "--kind", "housekeeping", "--target", "t",
                  "--notes", "never run match_function_2 here", "--unflag-reason", "short",
                  env_extra=e)
    checks.append(("add --unflag-reason with a short reason REFUSES and does NOT add the item",
                   rc != 0 and bstored(cq, "a-bad", "requires_build_lock") == "<item missing>",
                   "rc=%d tail=%r" % (rc, out[-170:])))
    rc, out = run("add", "--id", "a-kind", "--kind", "byte-match", "--target", "t",
                  "--unflag-reason", REASON, env_extra=e)
    checks.append(("add --unflag-reason on a compile-kind item REFUSES (kind beats prose at birth)",
                   rc != 0 and "compile work BY DEFINITION" in out
                   and bstored(cq, "a-kind", "requires_build_lock") == "<item missing>",
                   "rc=%d tail=%r" % (rc, out[-170:])))
    rc, out = run("add", "--id", "a-stamp", "--kind", "housekeeping", "--target", "t",
                  "--notes", "never run match_function_2 here", env_extra=e)
    checks.append(("UNCHANGED default: prose-only items still arrive stamped requires_build_lock=true, "
                   "and `add` now prints the GATE verdict rather than its own private "
                   "answer",
                   rc == 0 and bstored(cq, "a-stamp", "requires_build_lock") is True
                   and "requires_build_lock=true because the GATE says so" in out
                   and "GATE VERDICT a-stamp (as added, flag not yet written): verdict=A_LOCK_IMPLIED "
                   "must_hold_build_lock=True" in out,
                   "rc=%d tail=%r" % (rc, out[-170:])))

    # --- 2026-10-19 SINGLE-PREDICATE arms (hk-add-time-and-gate-time-lock-predicates-disagree) ----
    # These are the arms that were MISSING when the loop last bit itself: the old suite proved the
    # add-time stamp worked, but proved it against add's OWN 10-token table, so it stayed green while
    # the gate called the same stored text FATAL. A1/A2 pin the behaviour, A3 pins the gate's own
    # answer over the same file, and A4 is the one that matters longest -- it MUTATES the gate and
    # requires this file's answer to move, so re-forking the two predicates FAILS here rather than
    # passing quietly. Everything lands in one isolated bcase, never the live queue.
    def _run_gate(argv, extra_env):
        ee = dict(os.environ)
        ee.update(extra_env)
        r = subprocess.run([sys.executable] + list(argv), capture_output=True, text=True,
                           encoding="utf-8", errors="replace", env=ee)
        return r.returncode, (r.stdout or "") + (r.stderr or "")

    def _key_present(cq_, iid, key):
        for row in json.load(open(cq_, encoding="utf-8")).get("items", []):
            if row.get("id") == iid:
                return key in row
        return None

    def _drift_probe(tpath):
        """Import `tpath` as a module and prove it has no second predicate AND moves with the gate.

        This is the arm that outlives the fix: an agreement check between two forks passes whenever
        the forks agree today, which is exactly the state that was already false-happy on 2026-10-19.
        Moving the gate's own token table and requiring THIS file's answer to move with it can only
        pass if there is genuinely one predicate.
        """
        import importlib.util
        try:
            src = open(tpath, encoding="utf-8", newline="").read()
            # Built by concatenation on purpose: written as literals these two strings are
            # themselves in this file, so the probe would match its own detector and report a
            # second predicate that does not exist.
            _banned = ["LOCK_PROSE_TOKENS" + " =", "COMPILE_KINDS" + " =",
                         "ADJUDICATION_MIN_REASON" + " = "]
            _hits = [b for b in _banned if b in src]
            if _hits:
                return False, ("target still assigns a second predicate: %s" % _hits)
            if "import check_queue_lock_flag" not in src:
                return False, "target does not import the gate at all"
            spec = importlib.util.spec_from_file_location("drift_target", tpath)
            mod = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(mod)
            g = mod._gate()
            if mod.compile_kinds() is not g.COMPILE_KINDS:
                return False, "compile_kinds() is not the gate's OWN tuple object"
            if mod._min_reason() != g.ADJUDICATION_MIN_REASON:
                return False, "_min_reason() is not the gate's reason bar"
            probe = {"id": "drift", "kind": "housekeeping", "status": "open",
                     "notes": "routine tidy; quicksort the ledger afterwards maybe",
                     "target": "", "reason": ""}
            before = bool(mod.needs_build_lock(probe))
            g.HARD_COMPILE.append("quicksort the ledger")
            try:
                after = bool(mod.needs_build_lock(probe))
            finally:
                g.HARD_COMPILE.pop()
            back = bool(mod.needs_build_lock(probe))
            if (before, after, back) != (False, True, False):
                return False, ("needs_build_lock did not move False->True->False when the gate's "
                               "table moved: %s" % ((before, after, back),))
            return True, ""
        except Exception as exc:
            return False, "%s: %s" % (type(exc).__name__, exc)

    e, cq, cdir = bcase("singlepred", [{"id": "sp-seed", "kind": "housekeeping", "status": "open",
                                        "target": "seeded row", "notes": "seed", "owner": None,
                                        "updated": now()}], exempt=[])
    XE = dict(e, OPS_QUEUE_EXEMPT=os.path.join(cdir, "exempt.json"))
    # A1: the exact repro-b shape -- prose ONLY the gate's table sees. It must REPORT and STAMP.
    rc, out = run("add", "--id", "sp-gateonly", "--kind", "housekeeping", "--target", "tidy docs",
                  "--notes", "the dispatcher must know whether it needs the lock before starting",
                  env_extra=XE)
    checks.append(("add REPORTS the gate's own verdict and stamps prose its old table could not see",
                   rc == 0 and bstored(cq, "sp-gateonly", "requires_build_lock") is True
                   and "GATE VERDICT sp-gateonly (as added, flag not yet written): "
                   "verdict=A_LOCK_IMPLIED must_hold_build_lock=True" in out,
                   "rc=%d flag=%r tail=%r" % (rc, bstored(cq, "sp-gateonly", "requires_build_lock"),
                                              out[-220:])))
    # A2 NON-VACUITY CONTROL: a lock-free row stays UNSTAMPED. Without this, stamping every
    # housekeeping item true would satisfy A1 and train threads to ignore the flag.
    rc, out = run("add", "--id", "sp-free", "--kind", "housekeeping", "--target", "retune wording",
                  "--notes", "prose polish only", env_extra=XE)
    checks.append(("CONTROL: a lock-free row is still added UNSTAMPED (no blanket stamping) and the "
                   "verdict is still printed",
                   rc == 0 and _key_present(cq, "sp-free", "requires_build_lock") is False
                   and "GATE VERDICT sp-free (as added, flag not yet written): verdict=OK "
                   "must_hold_build_lock=False" in out,
                   "rc=%d key_present=%r tail=%r"
                   % (rc, _key_present(cq, "sp-free", "requires_build_lock"), out[-180:])))
    # A3: the GATE, as its own subprocess over the queue those adds wrote, gives the same answer.
    grc, gout = _run_gate([os.path.join(ROOT, "tools", "check_queue_lock_flag.py")], XE)
    checks.append(("the GATE run over that same queue agrees: PASS with zero A_LOCK_IMPLIED",
                   grc == 0 and "GATE: PASS" in gout and "A_LOCK_IMPLIED        0" in gout,
                   "rc=%d tail=%r" % (grc, gout[-240:])))
    # A4 THE DRIFT ARM, against THIS run's own target source (the legacy copy under --legacy).
    ok4, why4 = _drift_probe(target)
    checks.append(("DRIFT CONTROL: target holds no second predicate and MOVES with the gate "
                   "(False->True->False)", ok4, why4))
    # A5: an APPEND re-classifies, so `note` heals an ABSENT flag and moves no state.
    rc, out = run("add", "--id", "sp-note", "--kind", "housekeeping", "--target", "tidy",
                  "--notes", "wording only", env_extra=XE)
    was_updated = bstored(cq, "sp-note", "updated")
    rc, out = run("note", "sp-note", "--who", "noter", "--notes",
                  "follow-up: check whether it holds the build lock first", env_extra=XE)
    checks.append(("note APPEND heals an absent flag, prints the verdict, and moves NO state",
                   rc == 0 and bstored(cq, "sp-note", "requires_build_lock") is True
                   and "FLAG HEALED by the append" in out and "GATE VERDICT sp-note" in out
                   and bstored(cq, "sp-note", "status") == "open"
                   and bstored(cq, "sp-note", "owner") is None
                   and bstored(cq, "sp-note", "updated") == was_updated,
                   "rc=%d flag=%r status=%r owner=%r updated %r->%r tail=%r"
                   % (rc, bstored(cq, "sp-note", "requires_build_lock"),
                      bstored(cq, "sp-note", "status"), bstored(cq, "sp-note", "owner"),
                      was_updated, bstored(cq, "sp-note", "updated"), out[-200:])))
    # A6: an explicit False is an ADJUDICATION; an append must never overwrite it.
    rc, out = run("add", "--id", "sp-keep", "--kind", "housekeeping", "--target", "tidy",
                  "--notes", "wording only", "--unflag-reason", REASON, env_extra=XE)
    rc, out = run("note", "sp-keep", "--who", "noter", "--notes",
                  "follow-up: check whether it holds the build lock first", env_extra=XE)
    checks.append(("note NEVER flips an adjudicated False (that is what `unflag` is for)",
                   rc == 0 and bstored(cq, "sp-keep", "requires_build_lock") is False
                   and "FLAG HEALED" not in out,
                   "rc=%d flag=%r tail=%r" % (rc, bstored(cq, "sp-keep", "requires_build_lock"),
                                              out[-180:])))
    # A7: `done` prints the verdict and says the row is leaving the live universe.
    rc, out = run("add", "--id", "sp-close", "--kind", "housekeeping", "--target", "tidy",
                  "--notes", "wording only", env_extra=XE)
    rc, out = run("claim", "sp-close", "--who", "closer", env_extra=XE)
    rc, out = run("done", "sp-close", "--who", "closer", "--reason", REASON, env_extra=XE)
    checks.append(("done prints the gate verdict and states the row left the LIVE universe",
                   rc == 0 and "GATE VERDICT sp-close" in out and "live universe" in out,
                   "rc=%d tail=%r" % (rc, out[-200:])))

    # ---- `flag`: the mirror of `unflag` (hk-flag-10-build-work-items-that-the-stamp-predicates-miss)
    # The queue could CLEAR a stamp since 2026-10-19 and could not SET one, so a row that both birth
    # rules missed (kind is not compile-shaped, prose names no guarded tool -- it names a HEADER) had
    # no repair but a hand-edit of the live document. The arms below pin the command AND the coupling
    # the hole was made of: after stamping, the OFFERER withholds the row and the GUARD answers exit
    # 3; after un-stamping, BOTH flip back. Both directions, because an arm that only watches one
    # direction still passes when the field is decorative in the other.
    STAMP = ("selftest adjudication: this row writes a header in a compiled tree, so it must not run "
             "while another agent has a sweep in flight")
    FL = [{"id": "f-clean", "kind": "housekeeping", "status": "open",
           "target": "tidy the wording in include/Widget.h", "notes": "spine view only",
           "owner": None, "updated": now()},
          {"id": "f-kind", "kind": "byte-match", "status": "open",
           "target": "re-verify 0x004B1010", "notes": "seeded with no stamp at all",
           "owner": None, "updated": now()},
          {"id": "f-stamped", "kind": "housekeeping", "status": "open",
           "target": "tidy the wording in include/Gadget.h", "notes": "already stamped by hand",
           "requires_build_lock": True, "owner": None, "updated": now()},
          {"id": "f-meta", "kind": "housekeeping", "status": "open",
           "target": "a row ABOUT the stamp field itself", "notes": "meta probe",
           "owner": None, "updated": now()}]
    e, cq, cdir = bcase("flag", [dict(x) for x in FL], locktext("bob"),
                        exempt=[{"id": "f-meta", "reason": "meta row about the stamp mechanism"}])
    rc, out = run("flag", "f-clean", "--who", "coord", "--reason", "too short", env_extra=e)
    checks.append(("flag with a short reason is REFUSED and the row stays UNSTAMPED (fail closed)",
                   rc != 0 and "REFUSED" in out and "40 characters" in out
                   and _key_present(cq, "f-clean", "requires_build_lock") is False,
                   "rc=%d tail=%r" % (rc, out[-170:])))
    rc, out = run("flag", "f-stamped", "--who", "coord", "--reason", STAMP, env_extra=e)
    checks.append(("flag on an ALREADY STAMPED row is refused as a NO-OP (no silent re-adjudication)",
                   rc != 0 and "NO-OP" in out
                   and bstored(cq, "f-stamped", "requires_build_lock") is True
                   and bstored(cq, "f-stamped", "lock_flag_adjudicated_by") is None,
                   "rc=%d tail=%r" % (rc, out[-170:])))
    rc, out = run("flag", "f-meta", "--who", "coord", "--reason", STAMP, env_extra=e)
    checks.append(("flag on an ALLOWLISTED row is refused (a stamped exempt row IS the gate's conflict)",
                   rc != 0 and "allowlist" in out
                   and _key_present(cq, "f-meta", "requires_build_lock") is False,
                   "rc=%d tail=%r" % (rc, out[-170:])))
    rc, out = run("flag", "f-kind", "--who", "coord", "--reason", STAMP, env_extra=e)
    checks.append(("CONTROL (the asymmetry): `flag` on a compile-KIND row that arrived unstamped is "
                   "ALLOWED -- kind beats prose toward MORE locking",
                   rc == 0 and bstored(cq, "f-kind", "requires_build_lock") is True,
                   "rc=%d tail=%r" % (rc, out[-170:])))
    rc, out = run("flag", "f-clean", "--who", "coord", "--reason", STAMP, env_extra=e)
    checks.append(("flag with a substantive reason lands True + reason + who + via + READBACK",
                   rc == 0 and bstored(cq, "f-clean", "requires_build_lock") is True
                   and bstored(cq, "f-clean", "lock_flag_adjudicated_by") == "coord"
                   and bstored(cq, "f-clean", "lock_flag_adjudicated_via") == "flag"
                   and "READBACK lock_flag_reason" in out,
                   "rc=%d tail=%r" % (rc, out[-170:])))
    rc, out = run("next", "--kind", "housekeeping", env_extra=e)
    checks.append(("BOTH DIRECTIONS 1/2: with the lock HELD, `next` WITHHOLDS the row just stamped "
                   "and offers an unstamped one instead",
                   rc == 0 and '"id": "f-clean"' not in out and '"id": "f-meta"' in out,
                   "rc=%d tail=%r" % (rc, out[-200:])))
    grc, gout = _run_gate([os.path.join(ROOT, "tools", "check_queue_lock_flag.py"),
                           "--check-id", "f-clean"], e)
    checks.append(("THE GUARD AGREES with the stamp: --check-id f-clean needs the lock (exit 3)",
                   grc == 3 and '"must_hold_build_lock": true' in gout
                   and '"flag": "true"' in gout,
                   "rc=%d tail=%r" % (grc, gout[-200:])))
    rc, out = run("claim", "f-clean", "--who", "alice", env_extra=e)
    checks.append(("a stamped row is NOT claimable by a non-holder while the lock is held",
                   rc != 0 and "requires the build lock" in out
                   and bstored(cq, "f-clean", "status") == "open",
                   "rc=%d tail=%r" % (rc, out[-170:])))
    rc, out = run("unflag", "f-clean", "--who", "coord", "--reason", REASON, env_extra=e)
    checks.append(("the round trip is legal: `unflag` un-stamps what `flag` stamped",
                   rc == 0 and bstored(cq, "f-clean", "requires_build_lock") is False
                   and bstored(cq, "f-clean", "lock_flag_adjudicated_via") == "unflag",
                   "rc=%d tail=%r" % (rc, out[-170:])))
    rc, out = run("next", "--kind", "housekeeping", env_extra=e)
    checks.append(("BOTH DIRECTIONS 2/2: un-stamped, `next` OFFERS the same row again while the lock "
                   "is still held",
                   rc == 0 and '"id": "f-clean"' in out,
                   "rc=%d tail=%r" % (rc, out[-200:])))
    grc, gout = _run_gate([os.path.join(ROOT, "tools", "check_queue_lock_flag.py"),
                           "--check-id", "f-clean"], e)
    checks.append(("and the guard flips back too: --check-id f-clean is lock-free (exit 0)",
                   grc == 0 and '"must_hold_build_lock": false' in gout
                   and '"flag": "false"' in gout,
                   "rc=%d tail=%r" % (grc, gout[-200:])))

    # --- 2026-10-20: `unclaim` (the missing release) and `rekind` (the missing label fix) ------------
    # Both verbs clear or rewrite something an agent relied on, so the arm that matters is the
    # REFUSAL, not the success: an unclaim that fires on a closed row erases who did the work, and an
    # unclaim that fires on somebody else live claim frees the item for the thief. Both directions are
    # asserted for every rule. Timestamps make the merged notes non-comparable byte-for-byte, so the
    # notes assertions are prefix-exact plus the identifying tail.
    def stored_in(path, iid, key):
        try:
            for row in json.load(open(path, encoding="utf-8"))["items"]:
                if row["id"] == iid:
                    return row.get(key)
        except Exception:
            return "<unreadable>"
        return "<item missing>"

    REL = ("released by the harness run: the agent that claimed this ended without closing it, so the "
           "claim outlived the handle")
    relf = textfile("unclaim_reason.txt", REL)

    rc, out = run("unclaim", "t-unclaim-open", "--who", "unclaimer", "--reason", REL)
    checks.append(("unclaim CONTROL 1: an OPEN row is REFUSED (nothing to release) and stays open",
                   rc != 0 and "no claim to release" in out
                   and stored("t-unclaim-open", "status") == "open",
                   "rc=%d tail=%r" % (rc, out[-170:])))
    rc, out = run("unclaim", "t-unclaim-done", "--who", "unclaimer", "--reason-file", relf)
    checks.append(("unclaim CONTROL 2: a DONE row is REFUSED and KEEPS its owner (closed rows retain "
                   "owner as the record of who did it)",
                   rc != 0 and "LEGITIMATELY RETAINS its owner" in out and "reinstate" in out
                   and stored("t-unclaim-done", "status") == "done"
                   and stored("t-unclaim-done", "owner") == "closed_owner",
                   "rc=%d owner=%r tail=%r"
                   % (rc, stored("t-unclaim-done", "owner"), out[-170:])))
    rc, out = run("unclaim", "t-unclaim-declined", "--who", "unclaimer", "--reason", REL)
    checks.append(("unclaim CONTROL 3: a DECLINED row is REFUSED and keeps its owner too",
                   rc != 0 and stored("t-unclaim-declined", "owner") == "declining_owner",
                   "rc=%d owner=%r tail=%r"
                   % (rc, stored("t-unclaim-declined", "owner"), out[-150:])))
    rc, out = run("unclaim", "t-unclaim-blocked", "--who", "unclaimer", "--reason", REL)
    checks.append(("unclaim CONTROL 4: a BLOCKED row is REFUSED and the message routes to `unblock`",
                   rc != 0 and "unblock t-unclaim-blocked" in out
                   and stored("t-unclaim-blocked", "status") == "blocked",
                   "rc=%d status=%r tail=%r"
                   % (rc, stored("t-unclaim-blocked", "status"), out[-150:])))
    rc, out = run("unclaim", "t-unclaim-noowner", "--who", "unclaimer", "--reason", REL)
    checks.append(("unclaim CONTROL 5: claimed-but-UNOWNED is REFUSED -- a claim that cannot be "
                   "identified is never cleared blind",
                   rc != 0 and "NO owner recorded" in out
                   and stored("t-unclaim-noowner", "status") == "claimed",
                   "rc=%d tail=%r" % (rc, out[-170:])))
    rc, out = run("unclaim", "t-unclaim-own", "--who", "selftest", "--reason", "too short")
    checks.append(("unclaim CONTROL 6: a reason under %d chars is REFUSED and the claim stands"
                   % _min_reason(),
                   rc != 0 and "at least %d characters" % _min_reason() in out
                   and stored("t-unclaim-own", "status") == "claimed"
                   and stored("t-unclaim-own", "owner") == "selftest",
                   "rc=%d status=%r tail=%r"
                   % (rc, stored("t-unclaim-own", "status"), out[-170:])))
    rc, out = run("unclaim", "t-unclaim-own", "--who", "selftest", "--reason-file", relf)
    own_notes = stored("t-unclaim-own", "notes") or ""
    checks.append(("unclaim THE OWNER may always release its own claim: -> open, owner NULL, "
                   "provenance + [unclaimed] note recorded, read back from disk",
                   rc == 0 and stored("t-unclaim-own", "status") == "open"
                   and stored("t-unclaim-own", "owner") is None
                   and stored("t-unclaim-own", "unclaimed_by") == "selftest"
                   and stored("t-unclaim-own", "unclaimed_from") == "selftest"
                   and bool(stored("t-unclaim-own", "unclaimed_at"))
                   and own_notes.startswith("seed\n\n[unclaimed] ") and REL in own_notes
                   and "READBACK status=open owner=NULL" in out
                   and "READBACK unclaim_reason" in out and "READBACK unclaimed_from" in out,
                   "rc=%d status=%r owner=%r notes=%r tail=%r"
                   % (rc, stored("t-unclaim-own", "status"), stored("t-unclaim-own", "owner"),
                      own_notes[:60], out[-170:])))
    rc, out = run("unclaim", "t-unclaim-fresh", "--who", "thief", "--reason", REL)
    checks.append(("unclaim CONTROL 7: a FRESH claim held by ANOTHER agent is not releasable by a "
                   "differing --who (a claim cannot be laundered into open work)",
                   rc != 0 and "claimed by fresh_unclaim" in out and "only that owner" not in out
                   and stored("t-unclaim-fresh", "status") == "claimed"
                   and stored("t-unclaim-fresh", "owner") == "fresh_unclaim",
                   "rc=%d status=%r owner=%r tail=%r"
                   % (rc, stored("t-unclaim-fresh", "status"), stored("t-unclaim-fresh", "owner"),
                      out[-170:])))
    set_stamp("t-unclaim-stale", 300)
    rc, out = run("unclaim", "t-unclaim-stale", "--who", "coordinator", "--reason-file", relf,
                  env_extra=TAGE)
    stale_notes = stored("t-unclaim-stale", "notes") or ""
    checks.append(("unclaim THE STALE CLAIM that stranded work today: an aged claim with no sign of "
                   "life becomes OPEN with owner NULL, and the dispatch premise in notes SURVIVES with "
                   "the release appended under [unclaimed]",
                   rc == 0 and stored("t-unclaim-stale", "status") == "open"
                   and stored("t-unclaim-stale", "owner") is None
                   and stored("t-unclaim-stale", "unclaimed_from") == "stale_unclaim"
                   and stored("t-unclaim-stale", "unclaimed_by") == "coordinator"
                   and stale_notes.startswith(PREMISE + "\n\n[unclaimed] ")
                   and "(claim released from stale_unclaim by coordinator" in stale_notes
                   and "claim released; owner was stale_unclaim" in out
                   and "no sign of life" in out,
                   "rc=%d status=%r owner=%r notes_len=%d tail=%r"
                   % (rc, stored("t-unclaim-stale", "status"), stored("t-unclaim-stale", "owner"),
                      len(stale_notes), out[-170:])))
    checks.append(("the release is AUDITABLE without prose: unclaimed_from names who lost it and the "
                   "age path is recorded on the row",
                   stored("t-unclaim-stale", "unclaim_forced")["mode"] == "age"
                   and stored("t-unclaim-stale", "unclaim_reason") == REL,
                   "forced=%r reason=%r" % (stored("t-unclaim-stale", "unclaim_forced"),
                                            (stored("t-unclaim-stale", "unclaim_reason") or "")[:40])))
    rc, out = run("unclaim", "t-unclaim-fresh", "--who", "coordinator", "--reason", REL, "--force")
    checks.append(("unclaim --force is the explicit override and is RECORDED (mode=force), not a "
                   "quiet default -- and it still refuses to touch the status/owner of any other row",
                   rc == 0 and "explicit --force" in out
                   and stored("t-unclaim-fresh", "status") == "open"
                   and stored("t-unclaim-fresh", "unclaim_forced")["mode"] == "force",
                   "rc=%d forced=%r tail=%r"
                   % (rc, stored("t-unclaim-fresh", "unclaim_forced"), out[-150:])))
    set_stamp("t-unclaim-lock", 300)
    with open(env["OPS_QUEUE_LOCK"], "w", encoding="utf-8") as f:
        json.dump({"who": "other_holder", "ts": time.time(), "pid": os.getpid()}, f)
    try:
        rc, out = run("unclaim", "t-unclaim-lock", "--who", "coordinator", "--reason", REL,
                      "--force", env_extra=TAGE)
        locked_rc, locked_out, locked_status = rc, out, stored("t-unclaim-lock", "status")
    finally:
        _discard(env["OPS_QUEUE_LOCK"])
    checks.append(("POSITIVE CONTROL 8: a build-lock item is NOT releasable by a NON-HOLDER while the "
                   "lock is held (the holder is the one agent proven alive)",
                   locked_rc != 0 and "build lock is held by other_holder" in locked_out
                   and locked_status == "claimed",
                   "rc=%d status=%r tail=%r" % (locked_rc, locked_status, locked_out[-170:])))
    rc, out = run("unclaim", "t-unclaim-lock", "--who", "coordinator", "--reason", REL,
                  "--force", env_extra=TAGE)
    checks.append(("and the refusal above was the LOCK clause: same command with the lock free lands",
                   rc == 0 and stored("t-unclaim-lock", "status") == "open"
                   and stored("t-unclaim-lock", "owner") is None,
                   "rc=%d status=%r tail=%r"
                   % (rc, stored("t-unclaim-lock", "status"), out[-150:])))
    form = open(qp, "rb").read()
    checks.append(("every release above preserved the queue byte form: LF-only, trailing newline, "
                   "re-parses", b"\r" not in form and form.endswith(b"\n")
                   and isinstance(json.loads(form.decode("utf-8")), dict),
                   "cr=%s ends_nl=%s" % (b"\r" in form, form.endswith(b"\n"))))

    # --- `rekind`: correct a label, invent nothing --------------------------------------------------
    rc, out = run("rekind", "t-rk-open", "--who", "coordinator", "--kind", "spine", "--reason", "no")
    checks.append(("rekind CONTROL 1: a reason under %d chars is REFUSED and the kind is unchanged"
                   % _min_reason(),
                   rc != 0 and "at least %d characters" % _min_reason() in out
                   and stored("t-rk-open", "kind") == "housekeeping",
                   "rc=%d tail=%r" % (rc, out[-150:])))
    rc, out = run("rekind", "t-rk-same", "--who", "coordinator", "--kind", "housekeeping",
                  "--reason", REL)
    checks.append(("rekind CONTROL 2: the same kind again is REFUSED as a no-op (provenance is not "
                   "rewritten by a command that decides nothing)",
                   rc != 0 and "already has kind" in out
                   and stored("t-rk-same", "rekind_at") is None,
                   "rc=%d tail=%r" % (rc, out[-150:])))
    before = (stored("t-rk-open", "status"), stored("t-rk-open", "owner"),
              stored("t-rk-open", "updated"))
    rc, out = run("rekind", "t-rk-open", "--who", "coordinator", "--kind", "spine",
                  "--reason", "filed housekeeping only because add could not mint spine; it is spine "
                              "work (the mislabel this verb exists to fix)")
    checks.append(("rekind CHANGES ONLY THE KIND: kind->spine, and status/owner/updated are byte-"
                   "identical to before (a label fix must not renew a claim age or move state)",
                   rc == 0 and stored("t-rk-open", "kind") == "spine"
                   and stored("t-rk-open", "rekind_from") == "housekeeping"
                   and stored("t-rk-open", "rekind_by") == "coordinator"
                   and (stored("t-rk-open", "status"), stored("t-rk-open", "owner"),
                        stored("t-rk-open", "updated")) == before
                   and "KIND CHANGED ONLY" in out and "READBACK kind" in out,
                   "rc=%d kind=%r before=%r after=%r tail=%r"
                   % (rc, stored("t-rk-open", "kind"), before,
                      (stored("t-rk-open", "status"), stored("t-rk-open", "owner"),
                       stored("t-rk-open", "updated")), out[-170:])))
    rc, out = run("rekind", "t-rk-open", "--who", "coordinator", "--kind", "no-such-kind-xyz",
                  "--reason", REL)
    checks.append(("rekind CONTROL 3: a kind ABSENT from the file is REFUSED -- the verb corrects a "
                   "label, it does not invent vocabulary",
                   rc != 0 and ("REFUSED" in out or "invalid choice" in out)
                   and stored("t-rk-open", "kind") == "spine",
                   "rc=%d kind=%r tail=%r" % (rc, stored("t-rk-open", "kind"), out[-150:])))
    rc, out = run("rekind", "t-rk-compile", "--who", "selftest", "--kind", "housekeeping",
                  "--reason", "this is a tooling item mislabeled implementation by its author")
    checks.append(("rekind OUT of a compile kind does NOT launder the lock flag: requires_build_lock "
                   "stays true and the tool says so (an explicit False is `unflag`, never a label edit)",
                   rc == 0 and stored("t-rk-compile", "kind") == "housekeeping"
                   and stored("t-rk-compile", "requires_build_lock") is True
                   and "NOT un-stamped" in out,
                   "rc=%d flag=%r tail=%r"
                   % (rc, stored("t-rk-compile", "requires_build_lock"), out[-170:])))
    rc, out = run("rekind", "t-rk-into-compile", "--who", "selftest", "--kind", "byte-match",
                  "--reason", "this really is byte-match work, so it must carry the stamp")
    checks.append(("rekind INTO a compile kind HEALS the stamp upward on the gate's verdict (kind "
                   "beats prose toward MORE locking)",
                   rc == 0 and stored("t-rk-into-compile", "kind") == "byte-match"
                   and stored("t-rk-into-compile", "requires_build_lock") is True
                   and "FLAG HEALED" in out,
                   "rc=%d flag=%r tail=%r"
                   % (rc, stored("t-rk-into-compile", "requires_build_lock"), out[-170:])))
    rc, out = run("add", "--id", "t-add-spine", "--kind", "spine",
                  "--target", "selftest a spine item is mintable once spine exists in the file")
    checks.append(("add MINTS every kind the file already holds: --kind spine lands here because the "
                   "fixture carries spine (the 4-kind --kind choices are gone)",
                   rc == 0 and stored("t-add-spine", "kind") == "spine"
                   and stored("t-add-spine", "status") == "open",
                   "rc=%d kind=%r tail=%r" % (rc, stored("t-add-spine", "kind"), out[-150:])))
    rc, out = run("add", "--id", "t-add-workflow", "--kind", "workflow",
                  "--target", "selftest a kind this queue does not hold")
    checks.append(("add STILL REFUSES to invent: --kind workflow is not in this file, so the row is "
                   "not created (checked on the fixture, where workflow genuinely does not exist)",
                   rc != 0 and ("REFUSED" in out or "invalid choice" in out)
                   and stored("t-add-workflow", "kind") == "<item missing>",
                   "rc=%d tail=%r" % (rc, out[-170:])))

    # --- MINTABILITY PROVEN AGAINST THE REAL VOCABULARY, ON A COPY ---------------------------------
    # "Every kind the live queue holds is mintable" cannot be answered from a fixture list without
    # begging the question. So copy the LIVE queue into this temp dir, derive its kinds from the COPY,
    # mint one row of each into the copy, re-parse it. Nothing here ever points QPATH at the real
    # file; the real-queue-untouched check at the end of this function is what proves that.
    mdir = os.path.join(tmp, "mint")
    os.makedirs(mdir)
    mqp = os.path.join(mdir, "ops_queue.json")
    live_kinds = []
    if os.path.exists(real_q):
        with open(real_q, "rb") as f:
            live_blob = f.read()
        with open(mqp, "wb") as f:
            f.write(live_blob)
        live_kinds = sorted({str(it.get("kind") or "")
                             for it in json.loads(live_blob.decode("utf-8"))["items"]} - {""})
    else:
        with open(mqp, "wb") as f:
            f.write(b'{"updated": null, "source": null, "items": []}\n')
    want = sorted(set(KINDS) | set(live_kinds))
    menv = {"OPS_QUEUE_PATH": mqp, "OPS_QUEUE_LOCK": os.path.join(mdir, "b.lock")}
    bad = []
    for k in want:
        iid = "t-mint-" + re.sub(r"[^a-z0-9_-]+", "-", k.lower())
        rc, out = run("add", "--id", iid, "--kind", k,
                      "--target", "selftest mintability of kind %s" % k, env_extra=menv)
        got = stored_in(mqp, iid, "kind")
        if rc != 0 or got != k:
            bad.append("%s:rc=%d:disk=%s:%s" % (k, rc, got, out.strip()[-80:]))
    checks.append(("EVERY kind the live queue holds is mintable by `add` -- %d kinds minted into a "
                   "COPY of the live file and re-parsed: %s" % (len(want), ",".join(want)),
                   not bad and len(want) >= len(KINDS), "FAILED=%s" % (bad[:4],)))
    rc, out = run("add", "--id", "t-mint-invented", "--kind", "no-such-kind-xyz",
                  "--target", "selftest must be refused", env_extra=menv)
    checks.append(("a kind absent from the COPY is REFUSED there too, and no row appears",
                   rc != 0 and ("REFUSED" in out or "invalid choice" in out)
                   and stored_in(mqp, "t-mint-invented", "kind") == "<item missing>",
                   "rc=%d tail=%r" % (rc, out[-150:])))
    mraw = open(mqp, "rb").read()
    checks.append(("minting %d rows into a COPY of the live 5 MB queue kept its byte form: no CR, "
                   "trailing LF, re-parses" % len(want),
                   b"\r" not in mraw and mraw.endswith(b"\n")
                   and json.loads(mraw.decode("utf-8")) is not None,
                   "cr=%s ends_nl=%s" % (b"\r" in mraw, mraw.endswith(b"\n"))))
    guard = "<not run>"
    try:
        import importlib.util as _ilu
        spec = _ilu.spec_from_file_location("opsq_probed", target)
        mod = _ilu.module_from_spec(spec)
        spec.loader.exec_module(mod)
        mod.QPATH = mqp
        try:
            mod._mint_check("no-such-kind-xyz", mod.load(), "add")
            guard = "ACCEPTED -- the in-txn guard does not fire"
        except SystemExit as exc:
            guard = str(exc)
    except Exception as exc:
        guard = "probe error: %s" % exc
    checks.append(("defense in depth: the AUTHORITATIVE in-txn `_mint_check()` refuses an invented "
                   "kind even if the argparse snapshot were stale", "REFUSED" in guard,
                   "guard=%r" % (guard[:200],)))

    raw = open(qp, "rb").read()
    checks.append(("save() form unchanged: no CR, trailing LF",
                   b"\r" not in raw and raw.endswith(b"\n"),
                   "cr=%s ends_nl=%s" % (b"\r" in raw, raw.endswith(b"\n"))))
    rc, out = run("status")
    checks.append(("queue still round-trips through status", rc == 0, "rc=%d tail=%s" % (rc, out[-90:])))
    if real_before is None:
        checks.append(("the REAL ops_queue.json was not damaged",
                       not os.path.exists(real_q), "the live queue appeared during the run"))
    else:
        with open(real_q, "rb") as f:
            now_blob = f.read()
        if hashlib.sha256(now_blob).hexdigest() == real_before["sha"]:
            checks.append(("the REAL ops_queue.json was not touched (byte-identical)", True, ""))
        else:
            moved = ("the live queue moved during the run (another agent wrote it): %d -> %d bytes"
                     % (len(real_before["blob"]), len(now_blob)))
            try:
                before_ids = {it["id"] for it in json.loads(
                    real_before["blob"].decode("utf-8"))["items"]}
                after_ids = {it["id"] for it in json.loads(now_blob.decode("utf-8"))["items"]}
                lost = sorted(before_ids - after_ids)
                checks.append(("the REAL ops_queue.json was not damaged (it moved, nothing lost)",
                               not lost, "%s; lost ids=%s" % (moved, lost[:5])))
            except Exception as exc:
                checks.append(("the REAL ops_queue.json was not damaged", False,
                               "%s; live queue UNPARSEABLE after the run: %s" % (moved, exc)))
    shutil.rmtree(tmp, ignore_errors=True)
    print("selftest target:", target)
    fails = [n for n, ok, d in checks if not ok]
    for line in infos:
        print("  info %s" % line)
    for n, ok, d in checks:
        print("  %-4s %s%s" % ("ok" if ok else "FAIL", n, "" if ok else "  -> " + d))
    if legacy:
        if fails:
            print("RED CONFIRMED: %d/%d probes fail against the pre-fix copy -- the checks bite."
                  % (len(fails), len(checks)))
            return 0
        print("VACUOUS: the pre-fix copy passed every probe, so these checks verify nothing.")
        return 1
    if fails:
        print("SELFTEST FAIL: %d/%d" % (len(fails), len(checks)))
        return 1
    print("SELFTEST PASS: %d/%d" % (len(checks), len(checks)))
    return 0


def main():
    ap = argparse.ArgumentParser()
    s = ap.add_subparsers(dest="cmd", required=True)
    p = s.add_parser("seed-md"); p.add_argument("--md", required=True)
    p.add_argument("--section", default=""); p.add_argument("--top", type=int, default=0)
    p.set_defaults(fn=cmd_seed_md)
    # ONE snapshot of the queue's vocabulary per run (a ~34 ms read of the queue file), shared by the
    # two verbs that take a kind. `add --kind` used to accept four values while this queue has always
    # carried thirteen -- see mintable_kinds() for why the set is DERIVED from the file, and
    # _mint_check() for the authoritative refusal re-asked inside the write lock.
    mk = mintable_kinds()
    p = s.add_parser("add"); p.add_argument("--id", required=True)
    p.add_argument("--kind", required=True, choices=mk,
                   help="a kind this queue ALREADY holds, plus the four historical ones (byte-match, "
                        "rename, evidence, housekeeping). A kind the file does not hold is REFUSED -- "
                        "this tool does not invent vocabulary. Correct a mislabeled row with `rekind`, "
                        "do not hand-edit the JSON. (Was: choices=KINDS, four values only, filed as "
                        "hk-ops-queue-add-cannot-mint-9-of-13-kinds.)")
    p.add_argument("--target", required=True)
    for k in ("tu", "addr", "size", "ps2", "notes"):
        p.add_argument("--" + k)
    p.add_argument("--notes-file", dest="notes_file",
                   help="read --notes text VERBATIM from this file (quote-free on the command line)")
    p.add_argument("--unflag-reason", dest="unflag_reason",
                   help="adjudicate this item LOCK-FREE at birth instead of leaving it stamped. Needs "
                        "at least %d characters and is refused on a compile-kind item or an allowlisted "
                        "one; without it a prose-implied stamp stands (fail closed)." % _min_reason())
    p.add_argument("--unflag-reason-file", dest="unflag_reason_file",
                   help="read --unflag-reason text VERBATIM from this file (quote-free)")
    p.set_defaults(fn=cmd_add)
    p = s.add_parser("status"); p.add_argument("--all", action="store_true"); p.set_defaults(fn=cmd_status)
    p = s.add_parser("next"); p.add_argument("--kind", choices=KINDS)
    p.add_argument("--include-gated", dest="include_gated", action="store_true",
                   help="also offer items the coordinator marked requires_user_decision. Use it to "
                        "INSPECT them; an unattended run must not dispatch them.")
    p.set_defaults(fn=cmd_next)
    for gname, gfn in (("gate", cmd_gate), ("ungate", cmd_ungate)):
        p = s.add_parser(gname)
        p.add_argument("id")
        p.add_argument("--who", required=True)
        p.add_argument("--reason")
        p.add_argument("--reason-file", dest="reason_file",
                       help="read --reason text VERBATIM from this file (quote-free)")
        p.set_defaults(fn=gfn)
    for name in ("claim", "done", "block"):
        p = s.add_parser(name); p.add_argument("id"); p.add_argument("--who", required=True)
        p.add_argument("--notes"); p.add_argument("--reason")
        p.add_argument("--notes-file", dest="notes_file",
                       help="read --notes text VERBATIM from this file (quote-free)")
        p.add_argument("--reason-file", dest="reason_file",
                       help="read --reason text VERBATIM from this file (quote-free)")
        if name in ("done", "block"):
            p.add_argument("--notes-mode", dest="notes_mode", choices=NOTES_MODES, default="append",
                           help="append (DEFAULT) keeps whatever `notes` already holds (the dispatch "
                                "premise) and adds this text under a [closed]/[blocked] heading; "
                                "replace overwrites it and prints how many characters it discards")
        if name == "block":
            p.add_argument("--blocked-by", dest="blocked_by",
                           help="prerequisite item id(s), comma-separated. On an OPEN item this is the "
                                "SEQUENCING path: no claim is needed and --reason of at least %d "
                                "characters is required. The ids are checked against the queue." % _min_reason())
        if name == "claim":
            p.add_argument("--takeover", action="store_true",
                           help="steal the item from its current owner NOW. Without it, a claim "
                                "held by someone else is takeover-eligible only past "
                                "OPS_TAKEOVER_AGE (default 90 min) AND with no sign of life from "
                                "the owner. Either way prev_owner/prev_updated are recorded.")
    p = s.add_parser("unblock"); p.add_argument("id")
    p.add_argument("--who", help="optional: record WHO released the sequence (plain `unblock ID` "
                                 "still works exactly as before)")
    p.add_argument("--reason")
    p.add_argument("--reason-file", dest="reason_file",
                   help="read --reason text VERBATIM from this file (quote-free)")
    p = s.add_parser("note")
    p.add_argument("id")
    p.add_argument("--who", required=True,
                   help="who is writing the note. Recorded in noted_by; it is NOT a claim, does "
                        "not change the owner, and does not refresh `updated`.")
    p.add_argument("--notes")
    p.add_argument("--notes-file", dest="notes_file",
                   help="read --notes text VERBATIM from this file (quote-free)")
    p.add_argument("--notes-mode", dest="notes_mode", choices=NOTES_MODES, default="append",
                   help="append (DEFAULT) keeps whatever `notes` already holds (the dispatch "
                        "premise) and adds this text under a [note] heading; replace overwrites "
                        "it and prints how many characters it discards")
    p.set_defaults(fn=cmd_note)
    p = s.add_parser("decline"); p.add_argument("id"); p.add_argument("--who", required=True)
    p.add_argument("--reason",
                   help="WHY this is permanently not work: refuted premise, oracle cannot answer it, "
                        "accepted floor, forbidden by a convention. A decline without a reason is a "
                        "TODO hiding as a decision. Or use --reason-file.")
    p.add_argument("--reason-file", dest="reason_file",
                   help="read --reason text VERBATIM from this file (quote-free)")
    p.add_argument("--notes")
    p.add_argument("--notes-file", dest="notes_file",
                   help="read --notes text VERBATIM from this file (quote-free)")
    p.add_argument("--supersedes", help="item id whose decision this replaces, if any")
    p.set_defaults(fn=cmd_decline)
    p = s.add_parser("reinstate"); p.add_argument("id"); p.add_argument("--who", required=True)
    p.add_argument("--reason", help="why the decline no longer holds")
    p.set_defaults(fn=cmd_reinstate)
    p = s.add_parser("lock"); p.add_argument("op", choices=["acquire", "touch", "release", "status"])
    p.add_argument("--who"); p.add_argument("--force", action="store_true")
    p.add_argument("--heartbeat-dir", dest="heartbeat_dir",
                   help="at acquire: declare the scratch dir YOUR run writes to (usually your "
                        "%%TEMP%% run dir). `lock status` then reports its freshness as the OWNERSHIP "
                        "signal. Optional: nothing is inferred about anybody else's temp files.")
    p.set_defaults(fn=cmd_lock)
    p = s.add_parser("flag"); p.add_argument("id"); p.add_argument("--who", required=True)
    p.add_argument("--reason",
                   help="WHY this item is work that must not run beside another agent's sweep -- name "
                        "the tree or file it writes. At least %d characters or the command REFUSES. "
                        "Refused when the row is already stamped (a no-op) and on allowlisted rows "
                        "(decide those in queue_lock_exempt.json). Or use --reason-file."
                        % _min_reason())
    p.add_argument("--reason-file", dest="reason_file",
                   help="read --reason text VERBATIM from this file (quote-free)")
    p.set_defaults(fn=cmd_flag)
    p = s.add_parser("unflag"); p.add_argument("id"); p.add_argument("--who", required=True)
    p.add_argument("--reason",
                   help="WHY this item may run while another agent holds the build lock. At least %d "
                        "characters or the command REFUSES -- a bare False stays fail-closed. Refused "
                        "on byte-match/implementation items (kind beats prose) and on allowlisted "
                        "items (decide those in queue_lock_exempt.json). Or use --reason-file." % _min_reason())
    p.add_argument("--reason-file", dest="reason_file",
                   help="read --reason text VERBATIM from this file (quote-free)")
    p.set_defaults(fn=cmd_unflag)
    p = s.add_parser("unclaim")
    p.add_argument("id")
    p.add_argument("--who", required=True,
                   help="who is releasing the claim; recorded in unclaimed_by. If it is NOT the row's "
                        "owner the release must clear the SAME evidence a takeover needs (age past "
                        "OPS_TAKEOVER_AGE, and no sign of life from the owner until "
                        "OPS_TAKEOVER_HARD) or pass --force. A live claim is not stealable here.")
    p.add_argument("--reason",
                   help="WHY the claim is dead: name the run that ended, or the fact the handle no "
                        "longer exists. At least %d characters or the command REFUSES -- "
                        "stale-vs-dead is a claim about somebody else's run, so it is written down. "
                        "Or use --reason-file." % _min_reason())
    p.add_argument("--reason-file", dest="reason_file",
                   help="read --reason text VERBATIM from this file (quote-free)")
    p.add_argument("--force", action="store_true",
                   help="release a claim that is neither yours nor past the takeover age. Unlike "
                        "`lock acquire --force` (never permitted), this is the sanctioned coordinator "
                        "override, and it is RECORDED on the row as unclaim_forced.mode=force. It "
                        "still cannot release a build-lock item while another agent holds the lock.")
    p.set_defaults(fn=cmd_unclaim)
    p = s.add_parser("rekind")
    p.add_argument("id")
    p.add_argument("--who", required=True, help="who is correcting the label; recorded in rekind_by")
    p.add_argument("--kind", required=True, choices=mk,
                   help="the kind this row ACTUALLY is. Must already exist in the queue file (plus the "
                        "four historical kinds): this verb corrects a label, it does not invent a "
                        "vocabulary. Changes `kind` and NOTHING else -- not status, not owner, not the "
                        "claim age.")
    p.add_argument("--reason",
                   help="WHY the old kind was wrong. At least %d characters or the command REFUSES. "
                        "Or use --reason-file." % _min_reason())
    p.add_argument("--reason-file", dest="reason_file",
                   help="read --reason text VERBATIM from this file (quote-free)")
    p.set_defaults(fn=cmd_rekind)
    p = s.add_parser("selftest")
    p.add_argument("--legacy", help="pre-fix copy of this file; the probes MUST fail "
                                        "against it -- red-before-green proof")
    p.set_defaults(fn=lambda _a: sys.exit(selftest(_a.legacy)))
    a = ap.parse_args()
    if a.cmd == "claim":
        # DEFECT (d) 2026-10-19: the comment below asserts BOTH payload flags are forwarded on every
        # transition. For `claim` that was false -- --notes/--notes-file AND --reason/--reason-file
        # were dropped with rc=0 and no READBACK line, so a takeover justification typed by an agent
        # was silently gone, and NOTES_HEADINGS already carried a "claimed" heading for a path that
        # could never run. Forward both: notes go through _merge_notes, so a claim note is appended
        # under [claimed] and can never eat the dispatch premise it sits on top of.
        a.fn = lambda _a=None: _set(a, "claimed", notes=_text_arg(a, "notes"),
                                    reason=_text_arg(a, "reason"))
    elif a.cmd == "done":
        # BOTH payload flags are forwarded on every transition. Before 2026-10-17 `done`
        # dropped --reason/--reason-file and `block` dropped --notes/--notes-file WITHOUT
        # ERRORING, so a decision written with the wrong flag name was silently lost.
        a.fn = lambda _a=None: _set(a, "done", notes=_text_arg(a, "notes"),
                                     reason=_text_arg(a, "reason"))
    elif a.cmd == "block":
        a.fn = lambda _a=None: _set(a, "blocked", reason=_text_arg(a, "reason"),
                                     notes=_text_arg(a, "notes"))
    elif a.cmd == "unblock":
        def u(_a=None):
            with queue_txn():
                q = load(); it = find(q, a.id)
                was = _blocked_by_ids(it)
                reason = _text_arg(a, "reason")
                it["status"] = "open"; it["owner"] = None
                it["updated"] = now()
                # --who/--reason are OPTIONAL so `unblock ID` behaves byte-identically to before. When
                # given, the release is attributable: a sequence nobody can say was released is how
                # blocked items quietly rot into permanent blocked. The prerequisite is preserved
                # rather than dropped -- the history of a hold is evidence too.
                if a.who:
                    it["unblocked_by"] = a.who
                    it["unblocked_at"] = now()
                if reason:
                    it["unblocked_reason"] = reason
                if was:
                    it["unblocked_from_blocked_by"] = was
                    it["blocked_by"] = []
                save(q)
            print(a.id, "-> open")
            if was:
                print("  sequence RELEASED: blocked_by=%s moved to unblocked_from_blocked_by"
                      % ",".join(was))
            if a.who:
                verify_readback(a.id, "unblocked_by", a.who)
        a.fn = u
    a.fn(a)


if __name__ == "__main__":
    main()
