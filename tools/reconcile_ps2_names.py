#!/usr/bin/env python
"""reconcile_ps2_names.py -- turn status.json's `ps2_name` into a CHECKED field.

Root cause it exists to prevent (2026-07-23 hygiene audit): `ps2_name`/`ps2_addr` are hand-authored,
and the byte-match gate never reads them, so a manual omission (null name) or a mis-attribution (name
that disagrees with the PS2 map at that address) can persist silently -- exactly how 9 BuilderCommon/
Models entries sat with null `ps2_name` for days while the real names were in ps2_symbols.json all along.

The oracle join: every named PS2 function lives in tools/ps2_symbols.json (parsed from docs/reference/
LR2.MAP), keyed by DECIMAL address. For any DONE/REIMPL status entry that carries a `ps2_addr`, the map
row at that address IS the authoritative name. This tool joins the two and classifies each entry:

  OK        -- status `ps2_name` == map name (after identity normalization). Nothing to do.
  FILLABLE  -- `ps2_name` is null but `ps2_addr` resolves to a map row. `--fill` writes the map name.
  INTENTIONAL - status name carries a `[...]` annotation (a documented divergence, e.g. the PC fn is
                out-of-line where PS2 inlined it into the `ps2_addr` host). Reported, never failed.
  TYPEDIFF  -- same Class::method + arity, but an arg-TYPE render differs (void* vs cParticle*, const
               ordering, operator spacing). Benign type-modeling; reported at low severity.
  MISMATCH  -- Class, method, or arity disagree. A real mis-attribution OR a stale `ps2_addr`. FAILS.

`--check` exits non-zero if any un-annotated MISMATCH exists (gate use). `--fill` populates FILLABLE
names from the map (never overwrites a non-null name). Neither touches bytes/goldens.

Identity comparison is deliberately arg-TYPE-insensitive (compares Class::method + top-level arg COUNT)
so pointer-modeling and const-render differences don't create noise; genuine wrong-class / wrong-method /
wrong-arity attributions still fail. A TYPEDIFF is surfaced separately rather than hidden.

A trailing `[ ... ]` in `ps2_name` is one of TWO different things, and telling them apart is what
makes the join sound. A COMMENTARY note ("[no oracle symbol]", "[MEASURED t1127]", "[inferred]")
names nothing, so identity() strips it -- that is the documented-divergence convention. An IDENTITY
note states WHICH oracle symbol the row claims, so stripping it silently equates two different
functions; identity() keeps it and classify() demands the oracle corroborate it, else MISMATCH (an
identity note never takes the INTENTIONAL "reported, never failed" escape hatch). `--selftest`
carries the controls, including the mutation control that proves the annotation is load-bearing.

ATTESTED DROPS -- why `ps2_addr = ""` is NOT a hole to fill (2026-10-19, fifth defect in this file's family).
`ps2_addr = ""` is at least THREE facts and the ledger cannot tell them apart: NEVER EXAMINED (nobody has
looked -- the default); NO_TWIN (somebody looked, proved the oracle has no addressed symbol for THIS body,
and DROPPED a value the row used to carry -- a FINDING); TWIN_UNADDRESSABLE (the oracle spells the symbol for
the row's own class but the MAP gives it no address, i.e. PS2 fused the body into a neighbour's symbol --
nothing exists to record). The drops were recorded only as prose in `ps2_twin_note`, which no tool reads, so
`--fill-addr` rejoined the stale `ps2_name` -- which on those rows names a BASE-CLASS stub or a CALLER/CALLEE,
not the row's own body -- and wrote 5 of 6 deliberate drops straight back (item
hk-fill-addr-will-undo-deliberate-ps2-addr-drops). The representation is fixed in
docs/evidence/_audit/ps2_twin_attestations.json: a row is ATTENDED iff it carries an ACTIVE record there, and
"no record" now means NEVER EXAMINED rather than silently meaning both. --fill-addr consults the registry
BEFORE is_uncertain()/resolve(), never writes an attested row, and --force does NOT override that (--force's
documented scope is the MISMATCH/MAP_MISSING precondition, never an attestation). An attested row whose
ps2_addr has come back is ATTEST_VIOLATION and FAILS the gate. A registry that is missing or does not
validate ABORTS the write path: a record that is silently ignored is a gate that was silently removed.
"""
import argparse
import importlib.util
import io
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HERE = os.path.dirname(os.path.abspath(__file__))
STATUS = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")
SYMS = os.path.join(ROOT, "tools", "ps2_symbols.json")
# The attestation registry: who decided a row has NO PS2 twin, when, and on what quotable evidence.
ATTEST = os.path.join(ROOT, "docs", "evidence", "_audit", "ps2_twin_attestations.json")

# A GUARD THAT CANNOT FIRE IS NOT A GATE. Every invariant control in this file is an inline
# `assert` (the standing t528 rule), and `python -O` compiles asserts OUT of the module -- the
# file would then import, classify and WRITE status.json with all 20 controls absent and no
# warning at all. Refuse that interpreter mode rather than pretend the gate survived.
# (hk-coordinator-write-scripts-assert-helper-must-abort, 2026-10-18)
if not __debug__:
    raise SystemExit("reconcile_ps2_names.py refuses to run under `python -O`: its invariant "
                     "controls are assert statements and -O compiles them out. Run plain `python`.")

if HERE not in sys.path:
    sys.path.insert(0, HERE)
from safe_write import write_file_atomic  # the repo's ONE canonical writer (verified, atomic)


def require(cond, msg):
    """Precondition guard that ABORTS: prints to stderr and raises SystemExit(2).

    Every precondition on the WRITE path goes through here, so a failed check cannot fall
    through into a write. This deliberately does NOT collect into a `fail` list that some
    later `if fail:` block may or may not reach -- in this repo a collected failure placed
    after the only exit block was silently toothless twice (see the queue item this came from).
    """
    if not cond:
        print(msg, file=sys.stderr)
        raise SystemExit(2)


def load_json(p):
    return json.load(io.open(p, encoding="utf-8"))


def parse_addr(v):
    """status stores '0x00xxxxxx' (hex str) or '' ; ps2_symbols stores decimal int."""
    v = str(v or "").strip()
    if not v:
        return None
    try:
        return int(v, 16) if v.lower().startswith("0x") else int(v)
    except ValueError:
        return None


# -------------------------------------------------------------------------------------------
# THE `[@N@ MI adjustor thunk]` TAG IS PART OF THE SYMBOL IDENTITY -- IT IS NOT AN ANNOTATION.
#
# WHY THIS BLOCK EXISTS (measured 2026-10-17, hk-move-14-mi-adjustor-thunks-off-their-base-body).
# strip_annotation()/norm_ident()/identity() used to drop EVERY trailing `[ ... ]`, including the
# thunk tag -- the ONLY token that tells a thunk row apart from its BASE body. Consequence,
# reproduced 17/17: resolve() reduced a thunk spelling to the bare base name, the bare name uniquely
# resolved (len(exact)==1), and --fill-addr therefore wrote the BASE body address into a thunk row --
# a confident, incomplete answer, indistinguishable from a measured one. 14 of those 17 rows then
# COLLIDED with the row that legitimately owns the base body. The same stripping made classify()
# compare the row against the base symbol and return OK, so --check printed "GATE: PASS" over all 17.
# One stripping bug both wrote the wrong value and blessed it.
#
# LR2.MAP spells the two thunk shapes as `@88@__dt__7cCameraFv` and `cCamera::@88@UpdatePhysics()`.
# compiland_set.py already carries the tested normalisers for both, so reuse them (single source of
# truth) instead of re-mangling a class name here -- audit_ps2_addr.py warns about exactly that.
_THUNK_TAG = re.compile(r"\s*\[@(\d+)@ MI adjustor thunk\]\s*$")


def _load_thunk_demanglers():
    spec = importlib.util.spec_from_file_location(
        "pick_residue", os.path.join(HERE, "pick_residue.py"))
    pr = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(pr)
    g = pr.load_compiland_set()
    return g["demangle_dtor_thunk"], g["demangle_method_thunk"]


_DEMANGLE_DTOR, _DEMANGLE_METH = _load_thunk_demanglers()


def canon_sym(nm):
    """LR2.MAP raw thunk spelling -> the ledger annotated spelling; anything else unchanged.

    Maps `@88@__dt__7cCameraFv` to `cCamera::~cCamera() [@88@ MI adjustor thunk]` and
    `cCamera::@88@UpdatePhysics()` to `cCamera::UpdatePhysics() [@88@ MI adjustor thunk]`.
    A symbol that is not one of the two thunk shapes passes through untouched.
    """
    if nm is None:
        return None
    s = str(nm).strip()
    return _DEMANGLE_DTOR(s) or _DEMANGLE_METH(s) or s


def thunk_offset(name):
    """The `@N@` of a thunk spelling (either spelling), else None."""
    if name is None:
        return None
    m = _THUNK_TAG.search(canon_sym(name))
    return m.group(1) if m else None


# CONTROLS (mandatory inline asserts for a new parser -- the standing t528 rule).
assert canon_sym("@88@__dt__7cCameraFv") == "cCamera::~cCamera() [@88@ MI adjustor thunk]"
assert canon_sym("cCamera::@88@UpdatePhysics()") == "cCamera::UpdatePhysics() [@88@ MI adjustor thunk]"
assert canon_sym("cCamera::UpdatePhysics()") == "cCamera::UpdatePhysics()", "a plain symbol passes through"
assert canon_sym("@88@__ct__7cCameraFv") == "@88@__ct__7cCameraFv", "a ctor is not a dtor thunk"
assert thunk_offset("cCamera::~cCamera() [@88@ MI adjustor thunk]") == "88"
assert thunk_offset("@396@__dt__10cLegoWheelFv") == "396", "the MAP spelling reads the same offset"
assert thunk_offset("cCamera::UpdatePhysics()") is None, "a plain method has no offset"
assert thunk_offset("cFoo::Bar() [inferred]") is None, "a plain annotation is not a thunk"
assert thunk_offset(None) is None


# -------------------------------------------------------------------------------------------
# IDENTITY NOTE vs COMMENTARY NOTE -- the GENERAL form of the bug fixed block above.
#
# The thunk tag was special-cased and every OTHER trailing note was still eaten. Measured on the
# live ledger 2026-10-17 (item hk-reconcile-strip-annotation-drops-nonthunk-notes): 1,054 rows carry
# a trailing bracket group over 665 distinct notes. 643 of those notes / 951 rows are commentary --
# for them stripping is not merely safe, it is the feature. 22 notes / 103 rows are IDENTITY, and
# they come in exactly two families:
#
#   MI adjustor thunk  31 rows   the oracle DOES spell them (`@88@__dt__7cCameraFv`) -> corroborable.
#   deleting-dtor glue 58 rows   MSVC `??_G` / `[scalar deleting destructor]`. LR2.MAP holds ZERO
#                                deleting-dtor symbols (all 224 dtors are `Class::~Class()`; no
#                                __td__/__tcf form), so NO address can corroborate one: 58/58 rows
#                                pointed at the destructor BODY they are not, 41 of them
#                                double-claiming a symbol the plain-dtor row already owns, and 57
#                                graded OK. Bigger than the thunk case, same failure mode.
#
# So the rule is a NAMED SET of identity tokens, not a blanket ban on stripping. A blanket ban was
# measured before choosing and rejected twice: it would also de-corroborate every legitimately
# annotated row, and on its own it does not even catch the bug -- an unstripped note only makes
# identity() disagree, classify() then falls through to has_annotation() -> INTENTIONAL, which is
# "reported, never failed", so the gate still prints PASS. The fix has to be in the CLASSIFIER.
_DELETING_TOKEN = re.compile(r"scalar[ -]?deleting|deleting[ -]dtor|\?\?_G", re.I)
# The whole note that carries the token, bracketed or backticked (both spellings occur in the ledger).
_DELETING_NOTE = re.compile(
    r"\[[^\]]*?scalar[ -]?deleting[^\]]*?\]|\[[^\]]*?\?\?_G[^\]]*?\]"
    r"|`[^`]*?scalar[ -]?deleting[^`]*?`", re.I)
# How LR2.MAP WOULD spell a deleting destructor if it had one. It has none, so this is FALSE for
# every symbol in the oracle -- which is exactly why such a row must carry no `ps2_addr`. Written as
# a real predicate, not `False`, so an oracle that ever does spell one corroborates instead of flags.
_MAP_DELETING = re.compile(r"__td__|__tcf__|scalar deleting destructor|`scalar deleting destructor`"
                           r"|\?\?_G", re.I)


def _identity_note(name):
    """The verbatim IDENTITY group inside `name` (thunk tag or deleting-dtor note), else None."""
    if name is None:
        return None
    s = canon_sym(name)
    m = _THUNK_TAG.search(s) or _DELETING_NOTE.search(s)
    return m.group(0).strip() if m else None


def identity_token(name):
    """The IDENTITY a ledger name asserts -- 'thunk:<N>' / 'deleting-dtor' / None.

    Two names with different tokens are DIFFERENT symbols even when Class::method and arity agree.
    """
    if name is None:
        return None
    s = canon_sym(name)
    off = thunk_offset(s)
    if off:
        return "thunk:%s" % off
    return "deleting-dtor" if _DELETING_TOKEN.search(s) else None


def map_token(name):
    """The IDENTITY LR2.MAP itself asserts for a symbol -- what a ledger token must be corroborated by."""
    if name is None:
        return None
    s = canon_sym(name)
    off = thunk_offset(s)
    if off:
        return "thunk:%s" % off
    return "deleting-dtor" if _MAP_DELETING.search(s) else None


# CONTROLS for the new parser (standing t528 rule: a checker nobody has seen go RED proves nothing).
assert identity_token("cLegoBrickObject::~cLegoBrickObject() [scalar deleting destructor]") == "deleting-dtor"
assert identity_token("cLegoBrickObject::~cLegoBrickObject() [scalar-deleting ??_G]") == "deleting-dtor"
assert identity_token("[PC-only concrete cSoundEffect subclass] `scalar deleting destructor` [vtable slot 0]") == "deleting-dtor"
assert identity_token("cLegoBrickObject::~cLegoBrickObject()") is None, "the BODY is not the GLUE"
assert map_token("cLegoBrickObject::~cLegoBrickObject()") is None, "LR2.MAP spells no deleting dtor"
assert map_token("@88@__dt__7cCameraFv") == "thunk:88", "the oracle DOES spell a thunk"
assert identity_token("cFoo::Bar() [no oracle symbol]") is None, "commentary carries no identity"
assert identity_token("cFoo::~cFoo() [MEASURED t1127, see evidence]") is None
assert _identity_note("cFoo::~cFoo() [scalar deleting destructor]") == "[scalar deleting destructor]"
assert _identity_note("cFoo::Bar() [@88@ MI adjustor thunk]") == "[@88@ MI adjustor thunk]"
assert _identity_note("cFoo::Bar() [inferred -- PS2-inlined]") is None


def strip_annotation(name):
    """Drop COMMENTARY notes; KEEP an IDENTITY note -- see the block above.

    Before 2026-10-17 this dropped EVERY trailing `[ ... ]`, first the thunk tag (17 rows written to
    the base body) and then, still, every deleting-dtor note (58 rows graded OK over the same bug).
    """
    if name is None:
        return None
    s = canon_sym(name)
    note = _identity_note(s)
    if not note:
        return re.split(r"\s+\[", s)[0].strip()
    head = re.split(r"\s+\[", s.replace(note, "", 1))[0].strip()
    return re.sub(r"\s+", " ", head + " " + note).strip()


def has_annotation(name):
    """True only for a REAL commentary note. An identity note is not a documented divergence."""
    if name is None:
        return None
    note = _identity_note(name)
    s = str(name).strip()
    if note:
        s = s.replace(note, " ", 1)
    return re.search(r"\s\[", _THUNK_TAG.sub("", s))


# Uncertainty markers that make a name an HONEST guess rather than an oracle claim: an entry carrying
# one of these is NOT expected to resolve to a PS2 map symbol (PC-only, ??_G thunk, or PS2-inlined).
UNCERTAIN_RE = re.compile(
    r"\[inferred|\[todo|\bplaceholder|pc-only|no ps2 (twin|orac)|inlined|- local\b|`scalar deleting"
    # compiler-generated glue / descriptive placeholders that by nature have NO PS2 map symbol:
    r"|dynamic initializer|\$e1?\b|data-table callback|-- data-table"
    # `scalar deleting` above matched ONLY the 2 rows that spell it backticked; the 56 rows that
    # spell it in brackets -- "[scalar deleting destructor]" -- slipped past the guard, which is how
    # they reached resolve() and got the destructor BODY written into ps2_addr.
    r"|\[scalar[ -]?deleting|\[deleting[ -]dtor|\?\?_G",
    re.I,
)


def is_uncertain(name):
    return name is not None and UNCERTAIN_RE.search(str(name)) is not None


def norm_ident(nm):
    """Whitespace/const-insensitive canonical form for name<->addr lookup (join key).

    Commentary notes are stripped; an IDENTITY note is KEPT. This is the WRITE path -- resolve()
    looks a name up here before --fill-addr writes it -- and it was still eating the identity note
    after the classifier was fixed, so a thunk row STILL resolved to the base body (measured:
    `cCamera::~cCamera() [@88@ MI adjustor thunk]` -> 0x00207FC0 = the body, tier "exact").
    """
    nm = strip_annotation(nm)
    nm = re.sub(r"\s+", "", nm)
    if nm.endswith(")const"):
        nm = nm[:-5]
    return nm.replace("const", "")


def identity(name):
    """Reduce a demangled signature to (qualified_method, arg_count) for a type-insensitive compare.

    'cFoo::Bar(int, cBaz*) const' -> ('cFoo::Bar', 1) ; whitespace, const, and arg TYPES are ignored,
    top-level (non-nested) argument COUNT is kept. A ctor/dtor/operator keeps its distinctive spelling
    so '~cFoo' != 'cFoo' != 'scalar deleting destructor'."""
    if name is None:
        return None
    s = strip_annotation(name)
    # The IDENTITY token joins the tuple. Without it a thunk spelling shares one identity with its
    # base body (filled 17 rows), and a deleting-dtor shares one with the destructor body (58 rows).
    off = identity_token(s)
    # split off the argument list at the FIRST top-level '('
    depth = 0
    argstart = None
    for i, ch in enumerate(s):
        if ch == "(" and depth == 0:
            argstart = i
            break
        if ch == "<":
            depth += 1
        elif ch == ">":
            depth -= 1
    if argstart is None:
        return (re.sub(r"\s+", "", s), 0, off)  # no arg list -> 0 args
    head = s[:argstart]
    args = s[argstart + 1:]
    # find matching close paren for the arg list
    depth = 1
    j = 0
    for j in range(len(args)):
        if args[j] == "(":
            depth += 1
        elif args[j] == ")":
            depth -= 1
            if depth == 0:
                break
    arglist = args[:j]
    head = re.sub(r"\s+", "", head)
    inner = arglist.strip()
    if inner == "" or inner == "void":
        n = 0
    else:
        # count top-level commas + 1
        depth = 0
        n = 1
        for ch in inner:
            if ch in "(<":
                depth += 1
            elif ch in ")>":
                depth -= 1
            elif ch == "," and depth == 0:
                n += 1
    return (head, n, off)


def classify(entry, sym):
    name = entry.get("ps2_name")
    mapname = canon_sym(sym["name"])          # a MAP thunk symbol speaks the ledger spelling
    if name is None:
        return "FILLABLE", mapname
    if identity(name) == identity(mapname):
        # same method+arity+IDENTITY token; is the full (whitespace/const-insensitive) form identical too?
        a = re.sub(r"\s+", "", strip_annotation(name)).replace("const", "")
        b = re.sub(r"\s+", "", mapname).replace("const", "")
        return ("OK" if a == b else "TYPEDIFF"), mapname
    tok = identity_token(name)
    if tok is not None and tok != map_token(mapname):
        # A row whose name asserts an IDENTITY the oracle does not corroborate at that address is a
        # MIS-ATTRIBUTION, not a documented divergence: the note says WHICH oracle symbol this row
        # is (or that no such symbol exists). Refuse the has_annotation() escape hatch here, or the
        # defect this tool exists to catch downgrades itself to "INTENTIONAL -- reported, never
        # failed", which is how 17 thunk rows AND 57 deleting-dtor rows each sat under GATE: PASS.
        return "MISMATCH", mapname
    if has_annotation(name):
        return "INTENTIONAL", mapname
    return "MISMATCH", mapname


# -------------------------------------------------------------------------------------------
# ATTESTED DROPS -- the REPRESENTATION fix, not an instance fix.
#
# WHY THIS BLOCK EXISTS (measured 2026-10-19, hk-fill-addr-will-undo-deliberate-ps2-addr-drops):
# mv1 dropped six bogus ps2_addr values to "" after per-row proof that the oracle has no symbol for the
# row's OWN body (LR2.MAP:15977/15984 are BASE-class stubs; 17057/17058/18785 are the CALLER; 18787 is the
# CALLEE). It left ps2_name untouched -- so the same name->addr join that made the 17-thunk defect resolved
# five of them again and --fill-addr would have written them back. The finding lived ONLY in prose
# (ps2_twin_note), and a fact that only prose carries is a fact a tool can undo at full confidence.
#
# The ambiguity is the bug, so the fix is a NAMED, VALIDATED, TOOL-READ record:
#   NO_TWIN              -- the oracle has no symbol of any spelling for this body's own class/method.
#   TWIN_UNADDRESSABLE   -- the oracle spells it but the MAP gives it NO address (symbol-list line), i.e.
#                           the PS2 body is fused/inlined: there is literally no address to record.
#   (no record)          -- NEVER EXAMINED. Not a claim of absence, and NOT licence to fill.
# Both verdict values block --fill-addr. `pc_size` is deliberately NOT consulted anywhere in this file:
# for 0x005074f0 the dropped row sits 23 B from the MAP size while its rightful owner 0x00507770 sits 36 B
# away, and for 0x00410f10 it is 46 B vs the owner's 58 B -- a nearest-size tie-break would re-introduce
# the WRONG value with MORE confidence, because those PS2 bodies are fused. Identity here comes from the
# oracle spelling plus the row's own body, never from a size heuristic.
ATTEST_SCHEMA = "lr2.ps2_twin_attestation/1"
ATTEST_VERDICTS = ("NO_TWIN", "TWIN_UNADDRESSABLE")
ATTEST_STATUSES = ("ACTIVE", "RETIRED")
_DATE_RE = re.compile(r"^\d{4}-\d{2}-\d{2}$")


def attestation_problems(rec, idx):
    """Schema check for ONE attestation record -> list of problem strings (empty means sound).

    FAIL CLOSED on purpose. A record this tool cannot read must abort the write path, because a record
    that is silently ignored is a gate that was silently removed -- and the whole point of the registry is
    that dropping a gate is a visible act.
    """
    where = "attestation[%s]" % idx
    if not isinstance(rec, dict):
        return ["%s is not an object" % where]
    addr, p = rec.get("pc_addr"), []
    if not isinstance(addr, str) or parse_addr(addr) is None:
        p.append("%s: pc_addr missing/unparsable (%r)" % (where, addr))
    if rec.get("verdict") not in ATTEST_VERDICTS:
        p.append("%s %s: verdict %r is not one of %s -- a verdict this tool cannot name blocks nothing "
                 "while looking like it does" % (where, addr, rec.get("verdict"), ATTEST_VERDICTS))
    if not str(rec.get("reason") or "").strip():
        p.append("%s %s: 'reason' is empty -- every drop must say WHY the oracle cannot answer for this body"
                 % (where, addr))
    if rec.get("status") not in ATTEST_STATUSES:
        p.append("%s %s: status %r is not one of %s (there is no default status)" % (where, addr,
                 rec.get("status"), ATTEST_STATUSES))
    if not _DATE_RE.match(str(rec.get("decided_on") or "")):
        p.append("%s %s: decided_on %r is not YYYY-MM-DD -- an undated attestation cannot be re-tested"
                 % (where, addr, rec.get("decided_on")))
    if not str(rec.get("decided_by") or "").strip():
        p.append("%s %s: decided_by is empty -- WHO decided is part of the fact" % (where, addr))
    proof = rec.get("proof")
    if not isinstance(proof, list) or not [x for x in proof if str(x).strip()]:
        p.append("%s %s: proof is empty -- 'no twin' without a quotable oracle citation is an opinion, and "
                 "opinions do not get to block writes" % (where, addr))
    if rec.get("status") == "RETIRED":
        if (not _DATE_RE.match(str(rec.get("retracted_on") or ""))
                or not str(rec.get("retracted_by") or "").strip()
                or not str(rec.get("retraction_reason") or "").strip()):
            p.append("%s %s: RETIRED requires retracted_on + retracted_by + retraction_reason -- a record is "
                     "retired in the open or not at all" % (where, addr))
    return p


def index_attestations(recs):
    """Validate and index records -> (active_by_pc_addr, problems). Only ACTIVE records index."""
    if not isinstance(recs, list):
        return {}, ["'attestations' is not a list"]
    problems, active = [], {}
    for i, rec in enumerate(recs):
        problems += attestation_problems(rec, i)
        if not isinstance(rec, dict):
            continue
        addr = rec.get("pc_addr")
        if not isinstance(addr, str) or parse_addr(addr) is None:
            continue
        key = norm_key(addr)
        if rec.get("status") == "ACTIVE":
            if key in active:
                problems.append("attestation[%s] %s: TWO ACTIVE records for one pc_addr -- the later would "
                                "silently win" % (i, key))
            active[key] = rec
    return active, problems


def load_attestations(path):
    """Read the registry -> (active_by_pc_addr, problems). A MISSING FILE IS A PROBLEM, not an empty set.

    Returning {} when the file is absent would make DELETING one file the same act as disabling the gate.
    """
    if not os.path.exists(path):
        return {}, ["attestation registry MISSING: %s -- restore it (or reconstruct it from the rows' "
                    "ps2_twin_note prose); do NOT proceed as though no drop was ever attested" % path]
    try:
        doc = load_json(path)
    except Exception as exc:
        return {}, ["attestation registry %s does not parse: %s" % (path, exc)]
    if not isinstance(doc, dict):
        return {}, ["attestation registry %s is not an object" % path]
    problems = []
    if doc.get("schema") != ATTEST_SCHEMA:
        problems.append("attestation registry %s has schema %r, expected %r -- the reader and the file "
                        "disagree, so trust neither" % (path, doc.get("schema"), ATTEST_SCHEMA))
    active, more = index_attestations(doc.get("attestations"))
    return active, problems + more


def norm_key(addr):
    """Normalise an address to 0x%08x so a registry key and a ledger key can never MISS each other.

    Measured 2026-10-19: 910 of the 6,281 status.json function keys are spelled WITHOUT the 0x prefix
    (predicate: key not matching ^0x[0-9a-f]{8}$). Matching raw strings would therefore skip an attestation
    on such a row and the gate would look green while doing nothing -- a guard that cannot fire.
    """
    s = str(addr).strip()
    s = s[2:] if s[:2].lower() == "0x" else s
    # Hex, ALWAYS -- deliberately NOT parse_addr(): its documented fallback reads a bare string as
    # DECIMAL, which is right for a ps2_addr VALUE (measured 2026-10-19: 0 of 6,281 rows store ps2_addr
    # without a 0x prefix) and WRONG for a row KEY (910 of them are bare, all matching ^[0-9a-f]{8}$).
    # Reading "00401000" as decimal gives 401000 = 0x61E88, so the attestation lookup would MISS and the
    # gate would print green while blocking nothing -- a guard that cannot fire.
    try:
        return "0x%08x" % int(s, 16)
    except ValueError:
        return str(addr)


def drop_prose_only(entry):
    """True when the row's own prose claims a DROP the registry does not carry.

    Prose in ps2_twin_note was the ONLY record of mv1's six drops and no tool read it. Reporting the gap
    (rather than gating on it) is how the registry catches up with the rest of the ledger without me
    attesting findings I did not prove myself.
    """
    return "DROPPED" in str(entry.get("ps2_twin_note") or "")


def classify_noaddr(addr, entry, resolve, active):
    """(bucket, payload, refused) for one row. THE ORDER IS THE GATE.

    The attestation is consulted BEFORE is_uncertain() and BEFORE resolve(). Consulted after, a row whose
    stale name still resolves lands in ADDR_FILLABLE and gets written -- which is exactly how five of mv1's
    six drops were re-written. The 6th (0x00411670) survived only because its name happens to carry
    '[inferred]', i.e. by a wording accident, not by a gate.
    """
    rec = active.get(norm_key(addr))
    nm = entry.get("ps2_name")
    if rec is not None:
        pa = parse_addr(entry.get("ps2_addr"))
        ra, tier = resolve(nm) if nm else (None, None)
        if pa is not None:
            # The drop was UN-done after it was attested: the destruction this registry exists to stop.
            return "ATTEST_VIOLATION", (addr, entry.get("ps2_addr"), nm, rec), False
        return "ATTESTED_NOTWIN", (addr, nm, ra, tier, rec), ra is not None
    if nm is None:
        return "NONAME_NOADDR", addr, False
    if is_uncertain(nm):
        return "ANNOTATED_NOADDR", addr, False
    ra, tier = resolve(nm)
    if ra is not None:
        return "ADDR_FILLABLE", (addr, nm, ra), False
    return "UNATTESTED", (addr, nm), False


def name_indexes(functions):
    """(byname, byident) over LR2.MAP -- the reverse name->addr join used by resolve()/--fill-addr.

    byname keys on the exact whitespace/const-insensitive form; byident on (Class::method, arity,
    identity-token), which tolerates arg-TYPE render differences but still respects overload arity.
    """
    byname, byident = {}, {}
    for f in functions:
        byname.setdefault(norm_ident(f["name"]), set()).add(f["addr"])
        byident.setdefault(identity(f["name"]), set()).add(f["addr"])
    return byname, byident


def resolve_name(nm, byname, byident):
    """Return (addr, tier) if nm uniquely resolves to a map symbol, else (None, None).

    THIS IS THE WRITE PATH -- --fill-addr records whatever it returns. A name carrying an IDENTITY
    note resolves against the symbols that carry the SAME identity (norm_ident keeps the note, so a
    base body is not even a candidate) and returns (None, None) rather than falling back to the base:
    that fallback is what wrote 17 base addresses into thunk rows, and -- until norm_ident was fixed
    for the same bug -- it was STILL doing so after the classifier was repaired.
    """
    exact = byname.get(norm_ident(nm))
    if exact and len(exact) == 1:
        return next(iter(exact)), ("thunk" if thunk_offset(nm) is not None else "exact")
    ident = byident.get(identity(nm))
    if ident and len(ident) == 1:
        return next(iter(ident)), "arity"
    return None, None


def _selftest():
    """Fixture controls for the IDENTITY-vs-commentary rule. Touches no project file, writes nothing.

    Every control names the failure it exists to catch. C6 and AT2 are the MUTATION controls: each proves
    its checker actually discriminates -- C5 goes RED because of the identity annotation, AT1 goes
    ATTESTED_NOTWIN because of the registry record and back to ADDR_FILLABLE without it. A checker nobody
    has seen go RED is worth nothing. AT0 is the non-vacuity control for AT1: it proves the stale name in
    the fixture really does resolve, i.e. the hazard AT1 blocks is live.
    """
    mini = [
        {"addr": 0x1000, "name": "cFoo::~cFoo()"},                       # the destructor BODY
        {"addr": 0x1010, "name": "@88@__dt__4cFooFv"},                    # its @88@ MI adjustor thunk
        {"addr": 0x1020, "name": "@120@__dt__4cFooFv"},                   # a DIFFERENT adjustor thunk
        {"addr": 0x1030, "name": "cFoo::UpdatePhysics()"},
        {"addr": 0x1040, "name": "cFoo::@88@UpdatePhysics()"},
        {"addr": 0x1050, "name": "cBar::~cBar() [scalar deleting destructor]"},  # hypothetical oracle
    ]
    sym = {f["addr"]: f for f in mini}
    byname, byident = name_indexes(mini)

    def verdict(addr, ps2_name):
        return classify({"ps2_name": ps2_name}, sym[addr])[0]

    checks = []

    def ctl(name, got, want, why):
        checks.append((name, got, want, why))

    ctl("C1 dtor row at its own body",
        verdict(0x1000, "cFoo::~cFoo()"), "OK", "a plain row must still pass")
    ctl("C2 thunk row at its thunk symbol",
        verdict(0x1010, "cFoo::~cFoo() [@88@ MI adjustor thunk]"), "OK",
        "thunk1's fix, corroborated by the oracle")
    ctl("C3 thunk row at the BASE body",
        verdict(0x1000, "cFoo::~cFoo() [@88@ MI adjustor thunk]"), "MISMATCH",
        "the 17-row defect: must never be OK, and never INTENTIONAL")
    ctl("C4 thunk row at a DIFFERENT offset thunk",
        verdict(0x1020, "cFoo::~cFoo() [@88@ MI adjustor thunk]"), "MISMATCH",
        "@88@ is not @120@")
    ctl("C5 deleting-dtor row at the dtor body",
        verdict(0x1000, "cFoo::~cFoo() [scalar deleting destructor]"), "MISMATCH",
        "THE NEW CONTROL -- 58 live rows sat under GATE: PASS on exactly this shape")
    ctl("C6 MUTATION: C5 minus the annotation",
        verdict(0x1000, "cFoo::~cFoo()"), "OK",
        "the verdict MOVES when the identity note goes -> the check discriminates, it is not vacuous")
    ctl("C7 backticked spelling still resolves to identity",
        verdict(0x1000, "[PC-only concrete cSoundEffect subclass] `scalar deleting destructor` [slot 0]"),
        "MISMATCH", "the ledger spells the note two ways")
    ctl("C8 oracle that DOES spell a deleting dtor corroborates",
        verdict(0x1050, "cBar::~cBar() [scalar deleting destructor]"), "OK",
        "the rule is corroboration, not a ban on the token")
    ctl("C9 COMMENTARY note on a correct row stays OK",
        verdict(0x1030, "cFoo::UpdatePhysics() [inferred -- PS2-inlined]"), "OK",
        "the 951 commentary rows must keep corroborating, or the gate drowns")
    ctl("C10 COMMENTARY note on a wrong row is INTENTIONAL",
        verdict(0x1000, "cFoo::UpdatePhysics() [inferred -- PS2-inlined]"), "INTENTIONAL",
        "the documented-divergence escape hatch must survive -- gate-safe by design")
    ctl("C11 is_uncertain fires on the BRACKET spelling",
        bool(is_uncertain("cFoo::~cFoo() [scalar deleting destructor]")), True,
        "the old pattern matched only the backticked spelling, so 56 rows reached resolve()")
    ctl("C12 is_uncertain fires on the BACKTICKED spelling",
        bool(is_uncertain("cFoo::~cFoo() `scalar deleting destructor`")), True, "no regression")

    note = strip_annotation("cFoo::UpdatePhysics() [MEASURED t1127, see evidence]")
    ctl("C13 strip_annotation drops commentary", note, "cFoo::UpdatePhysics()",
        "commentary stripping IS the documented-divergence feature")
    keep = strip_annotation("cFoo::~cFoo() [scalar deleting destructor]")
    ctl("C14 strip_annotation keeps identity", keep, "cFoo::~cFoo() [scalar deleting destructor]",
        "identity is not a note to be tidied away")

    addr, _tier = resolve_name("cFoo::~cFoo() [@88@ MI adjustor thunk]", byname, byident)
    ctl("C15 WRITE PATH: thunk name resolves to the THUNK", "0x%04x" % addr, "0x1010",
        "norm_ident used to eat the tag here, so --fill-addr wrote 0x1000, the base body")
    bad, _ = resolve_name("cFoo::~cFoo() [scalar deleting destructor]", byname, byident)
    ctl("C16 WRITE PATH: uncorroborable identity fills NOTHING", str(bad), "None",
        "a silent None is honest; a confident wrong address is not")

    # ---- ATTESTED-DROP controls (hk-fill-addr-will-undo-deliberate-ps2-addr-drops, 2026-10-19) ----
    # The shape that destroyed five findings: a row whose ps2_addr was proved-and-dropped, whose ps2_name
    # was left spelling a NEIGHBOUR's symbol, and whose name therefore still resolves with total
    # confidence. AT0 proves the fixture is non-vacuous; AT2 is the MUTATION control that makes AT1 mean
    # something. In-memory only -- no project file is read and nothing is written.
    mini2 = [{"addr": 0x0026B080, "name": "cBase::Thing(int)"}]      # the NEIGHBOUR's addressed symbol
    bn2, bi2 = name_indexes(mini2)

    def res2(nm):
        return resolve_name(nm, bn2, bi2)

    arow = {"ps2_name": "cBase::Thing(int)", "ps2_addr": ""}
    arec = {"pc_addr": "0x00493550", "verdict": "NO_TWIN", "reason": "PC_ONLY_DERIVED_OVERRIDE",
            "status": "ACTIVE", "decided_on": "2026-10-17", "decided_by": "mv1",
            "proof": ["MAP:15977 verbatim ..."], "value_dropped_to_empty": "0x0026b080",
            "dropped_value_kept_by_row": "0x0049a6e0"}
    act = {"0x00493550": arec}
    ctl("AT0 non-vacuity: the stale name DOES resolve",
        "0x%08x" % res2(arow["ps2_name"])[0], "0x0026b080",
        "if this is None the fixture is vacuous and AT1 proves nothing -- the hazard needs a live name")
    ctl("AT1 attested row is never fillable",
        classify_noaddr("0x00493550", arow, res2, act)[0], "ATTESTED_NOTWIN",
        "five live rows were destroyed by exactly this shape")
    ctl("AT1b it is reported as REFUSED, not silently skipped",
        classify_noaddr("0x00493550", arow, res2, act)[2], True,
        "a refusal nobody can print is a refusal nobody audits")
    ctl("AT2 MUTATION: no attestation -> the row IS fillable",
        classify_noaddr("0x00493550", arow, res2, {})[0], "ADDR_FILLABLE",
        "without this control AT1 is a tautology -- the registry is what moves the verdict")
    retired = dict(arec, status="RETIRED", retracted_on="2026-10-19", retracted_by="someone",
                   retraction_reason="twin produced")
    ctl("AT3 RETIRED releases the row (retirement works, in the open)",
        classify_noaddr("0x00493550", arow, res2, index_attestations([retired])[0])[0], "ADDR_FILLABLE",
        "a one-way door makes people DELETE records instead of retiring them")
    ctl("AT4 RETIRED without its retraction fields is a PROBLEM",
        bool(index_attestations([dict(arec, status="RETIRED")])[1]), True,
        "quiet retirement is deletion under another name")
    ctl("AT5 an unknown verdict is a PROBLEM, not a silent no-op",
        bool(index_attestations([dict(arec, verdict="NO_TWIN_PROBABLY")])[1]), True,
        "a verdict the reader cannot name blocks nothing while looking like it does")
    ctl("AT6 an attestation with no proof is a PROBLEM",
        bool(index_attestations([dict(arec, proof=[])])[1]), True,
        "'no twin' with no quotable oracle citation is an opinion, not a gate")
    ctl("AT7 a re-filled attested row is ATTEST_VIOLATION (gate FAIL)",
        classify_noaddr("0x00493550", {"ps2_name": "cBase::Thing(int)", "ps2_addr": "0x0026b080"},
                        res2, act)[0], "ATTEST_VIOLATION",
        "the destruction already happened, so it must FAIL rather than be advisory")
    ctl("AT8 TWIN_UNADDRESSABLE blocks exactly like NO_TWIN",
        classify_noaddr("0x00493550", arow, res2, {"0x00493550": dict(arec, verdict="TWIN_UNADDRESSABLE")})[0],
        "ATTESTED_NOTWIN", "a PS2-fused body has no address to record either")
    ctl("AT9 the registry key and a 0x-less LEDGER key still meet",
        classify_noaddr("00493550", arow, res2, act)[0], "ATTESTED_NOTWIN",
        "910 of 6,281 ledger keys are spelled without 0x -- a raw string compare would skip those rows")
    ctl("AT10 a prose-only drop is DETECTED",
        bool(drop_prose_only({"ps2_twin_note": "... ps2_addr `0x0026b080` DROPPED ..."})), True,
        "12 rows still attest their drop in prose only -- reported, so the registry can catch up")
    ctl("AT11 a missing registry is a PROBLEM, not an empty set",
        bool(load_attestations(os.path.join(HERE, "_no_such_attestations_.json"))[1]), True,
        "if deleting one file disabled the gate, the gate was never a gate")

    ok = 0
    for name, got, want, why in checks:
        good = got == want
        ok += good
        print("%s  %-46s got=%-10r want=%-10r  %s" % ("PASS" if good else "FAIL", name, got, want, why))
    print("\nSELFTEST: %d/%d controls pass" % (ok, len(checks)))
    if ok != len(checks):
        print("SELFTEST: FAIL -- at least one control cannot fire, so the gate verifies nothing.")
        return 1
    print("SELFTEST: PASS -- C5/C6 prove the identity rule fires and is load-bearing; AT0/AT1/AT2 prove the "
          "same for the attested-drop gate.")
    return 0


def main():
    ap = argparse.ArgumentParser(description="reconcile status.json ps2_name against the PS2 map by address")
    ap.add_argument("--check", action="store_true", help="report + gate (default when no --fill* flag)")
    ap.add_argument("--fill", action="store_true", help="write map name into FILLABLE (null-name) entries")
    ap.add_argument("--fill-addr", action="store_true",
                    help="back-fill ps2_addr for NOADDR entries whose ps2_name UNIQUELY resolves to a map symbol")
    ap.add_argument("--force", action="store_true",
                    help="with --fill/--fill-addr, write even though the gate precondition is "
                         "FALSE (MISMATCH/MAP_MISSING rows present). Default refuses BEFORE any write.")
    ap.add_argument("--show-typediff", action="store_true", help="list TYPEDIFF/INTENTIONAL/UNATTESTED rows too")
    ap.add_argument("--selftest", action="store_true",
                    help="run the built-in fixture controls (no project files read, nothing written) and exit")
    ap.add_argument("--status", default=STATUS)
    ap.add_argument("--syms", default=SYMS)
    ap.add_argument("--attestations", default=ATTEST,
                    help="attestation registry (default %s). A row with an ACTIVE record there is NEVER "
                         "written by --fill/--fill-addr, and --force does not override that." % ATTEST)
    a = ap.parse_args()
    if a.selftest:
        return _selftest()

    s = load_json(a.status)
    ps = load_json(a.syms)
    sym = {f["addr"]: f for f in ps["functions"]}
    # name -> set(addr) for the reverse (name->addr) join used by NOADDR classification + --fill-addr.
    # byname = exact whitespace/const-insensitive form; byident = (Class::method, arity) fallback that
    # tolerates arg-TYPE render differences (unsigned vs int, eEnum vs int) but still respects overload arity.
    byname, byident = name_indexes(ps["functions"])

    def resolve(nm):
        return resolve_name(nm, byname, byident)

    # The registry is loaded BEFORE classification -- never lazily, never per row -- so an unparseable or
    # absent file is known before a single bucket is decided.
    active, aproblems = load_attestations(a.attestations)
    if aproblems:
        print("ATTESTATION REGISTRY PROBLEMS (%d) in %s:" % (len(aproblems), a.attestations))
        for _p in aproblems:
            print("  ! %s" % _p)

    buckets = {k: [] for k in ("OK", "FILLABLE", "INTENTIONAL", "TYPEDIFF", "MISMATCH", "MAP_MISSING",
                               "ADDR_FILLABLE", "UNATTESTED", "ANNOTATED_NOADDR", "NONAME_NOADDR",
                               "ATTESTED_NOTWIN", "ATTEST_VIOLATION")}
    refused, prose_drops = [], []
    for addr, e in s["functions"].items():
        if e.get("state") not in ("DONE", "REIMPLEMENTED"):
            continue
        pa = parse_addr(e.get("ps2_addr"))
        if pa is None or norm_key(addr) in active:
            # An ATTESTED row is routed through classify_noaddr even when it carries an address, so a
            # drop that got re-filled lands in ATTEST_VIOLATION rather than being graded OK against the
            # neighbour's symbol it was never a twin of.
            b, payload, is_refused = classify_noaddr(addr, e, resolve, active)
            buckets[b].append(payload)
            if is_refused:
                refused.append(payload)
            if norm_key(addr) not in active and drop_prose_only(e):
                prose_drops.append((addr, e.get("ps2_name")))
            continue
        m = sym.get(pa)
        if not m:
            buckets["MAP_MISSING"].append((addr, e.get("ps2_addr")))
            continue
        verdict, mapname = classify(e, m)
        buckets[verdict].append((addr, e.get("ps2_name"), mapname))

    # ---- REFUSAL TABLE -- printed in BOTH modes, BEFORE any write -------------------------------
    # A refusal nobody can print is a refusal nobody audits, so it is not hidden behind --show-typediff.
    if refused:
        print("REFUSED-ATTESTED %d row(s): ps2_addr was DELIBERATELY dropped and is attested in %s"
              % (len(refused), a.attestations))
        for _addr, _nm, _ra, _tier, _rec in sorted(refused, key=lambda x: x[0]):
            print("  %s  would have been filled with 0x%08x (tier=%s)  [%s / %s, decided %s by %s]  NOT WRITTEN"
                  % (_addr, _ra, _tier, _rec["verdict"], _rec["reason"], _rec["decided_on"],
                     _rec["decided_by"]))
        print("  That is the gate WORKING, not a bug to unblock. To fill one of these rows you must RETIRE "
              "its record with proof (status RETIRED + retracted_on + retracted_by + retraction_reason) and "
              "produce the twin. --force does NOT override this: its documented scope is the "
              "MISMATCH/MAP_MISSING precondition, never an attestation. Never delete a record and never "
              "edit decided_on/decided_by to quiet a bucket.")

    if (a.fill and buckets["FILLABLE"]) or (a.fill_addr and buckets["ADDR_FILLABLE"]):
        # ============================================ THE WRITE PATH ===============
        # BEFORE this block was rewritten (2026-10-18) the two fills were applied and the
        # ledger was re-serialised and written, and only AFTER that did the run reach the
        # `if fail:` gate further down -- so `--fill` returned 0 and mutated status.json even
        # when the same ledger made `--check` print GATE: FAIL. It also dumped indent=2/LF into
        # a ledger whose canonical form is indent=1/CRLF with no trailing newline, which is how
        # check_ledger_form.py says 69,763 CR bytes once vanished. Precondition first, form
        # verified second, verified atomic write last -- all BEFORE anything is replaced.
        require(not aproblems,
                "REFUSING to write %s: the attestation registry %s does not validate (%d problem(s) printed "
                "above). A missing or unparseable registry is a REMOVED gate, not an empty one. NOTHING WAS "
                "WRITTEN." % (a.status, a.attestations, len(aproblems)))
        blocking = len(buckets["MISMATCH"]) + len(buckets["MAP_MISSING"])
        require(a.force or blocking == 0,
                "REFUSING to write %s: the gate precondition is FALSE -- %d MISMATCH and %d "
                "MAP_MISSING row(s) (this ledger makes --check FAIL). Fix those rows first, or "
                "pass --force to write despite them. NOTHING WAS WRITTEN."
                % (a.status, len(buckets["MISMATCH"]), len(buckets["MAP_MISSING"])))

        if a.fill:
            for addr, _, mapname in buckets["FILLABLE"]:
                s["functions"][addr]["ps2_name"] = mapname
        if a.fill_addr:
            for addr, _, pa in buckets["ADDR_FILLABLE"]:
                s["functions"][addr]["ps2_addr"] = "0x%08x" % pa

        # COMPARE BEFORE SERIALIZE: take the form from the file that EXISTS and accept only a
        # form that round-trips its CURRENT bytes exactly. A ledger this tool cannot reproduce
        # byte-for-byte is a ledger it must not re-lay-out.
        orig = io.open(a.status, "rb").read()
        base = json.dumps(json.loads(orig.decode("utf-8")), indent=1, ensure_ascii=False)
        forms = {"lf": base.encode("utf-8"), "crlf": base.replace("\n", "\r\n").encode("utf-8")}
        matched = [k for k, v in forms.items() if orig in (v, v + b"\n")]
        require(len(matched) == 1,
                "REFUSING to write %s: it is NOT byte-canonical json.dumps(indent=1, "
                "ensure_ascii=False) in LF or CRLF, so this tool cannot preserve its form "
                "(%d bytes). Repair the form first -- see tools/check_ledger_form.py. "
                "NOTHING WAS WRITTEN." % (a.status, len(orig)))
        style = matched[0]
        # re-serialise the MUTATED doc in the form proven against the original
        body = json.dumps(s, indent=1, ensure_ascii=False)
        out_bytes = (body if style == "lf" else body.replace("\n", "\r\n")).encode("utf-8")
        if orig.endswith(b"\n"):
            out_bytes += b"\n"
        require(out_bytes != orig, "nothing to write: the fill produced no change in %s" % a.status)
        write_file_atomic(a.status, out_bytes)
        require(io.open(a.status, "rb").read() == out_bytes,
                "WRITE MISMATCH: %s does not hold the %d bytes this run serialised. The fill did "
                "NOT land -- treat it as failed." % (a.status, len(out_bytes)))
        if a.fill:
            print(f"FILLED {len(buckets['FILLABLE'])} null ps2_name(s) from the map.")
        if a.fill_addr:
            print(f"FILLED {len(buckets['ADDR_FILLABLE'])} ps2_addr(s) from unique name matches.")
        if a.fill_addr and refused:
            print(f"EXIT 2 -- {len(refused)} ATTESTED drop(s) collided with --fill-addr and were NOT written "
                  f"(table above). Re-running changes nothing; only retiring the record does.")
            return 2
        return 0

    for addr, en, mn in buckets["MISMATCH"]:
        print(f"MISMATCH  {addr}\n    status: {en}\n    map   : {mn}")
    for addr, ea in buckets["MAP_MISSING"]:
        print(f"MAP_MISSING {addr}  (ps2_addr {ea} not in ps2_symbols.json -- stale/wrong addr)")
    for addr, _, mn in buckets["FILLABLE"]:
        print(f"FILLABLE  {addr}  (null ps2_name; map says {mn})  -- run --fill")
    for addr, pa, en, rec in buckets["ATTEST_VIOLATION"]:
        print(f"ATTEST_VIOLATION {addr}  ps2_addr {pa} was ATTESTED DROPPED on {rec['decided_on']} by "
              f"{rec['decided_by']} ({rec['verdict']}/{rec['reason']}) and is BACK in the ledger -- the "
              f"finding has been UNDONE. Restore the empty value and find who wrote it. Proof: "
              f"{rec.get('attestation_packet', 'the registry')}")
    if buckets["ATTESTED_NOTWIN"]:
        print(f"ATTESTED_NOTWIN {len(buckets['ATTESTED_NOTWIN'])} entr(ies): a proved no-twin or an "
              "unaddressable (PS2-fused) twin, attested in the registry. ps2_addr STAYS empty. Never "
              "fillable, never gated.")
    if buckets["ADDR_FILLABLE"]:
        print(f"ADDR_FILLABLE {len(buckets['ADDR_FILLABLE'])} entr(ies): ps2_name uniquely resolves "
              "to a map addr but ps2_addr is blank -- run --fill-addr to record it (extends coverage).")
    if a.show_typediff:
        for addr, en, mn in buckets["TYPEDIFF"]:
            print(f"TYPEDIFF  {addr}  status:{en!r}  map:{mn!r}")
        for addr, en, mn in buckets["INTENTIONAL"]:
            print(f"INTENTIONAL {addr}  status:{en!r}  map:{mn!r}")
        for addr, en in buckets["UNATTESTED"]:
            print(f"UNATTESTED {addr}  {en!r}  (confident name, NOT in map, no [inferred]/[TODO] marker)")
        for addr, en, ra, tier, rec in buckets["ATTESTED_NOTWIN"]:
            print(f"ATTESTED_NOTWIN {addr}  {en!r}  [{rec['verdict']}/{rec['reason']} by "
                  f"{rec['decided_by']} on {rec['decided_on']}; the dropped value "
                  f"{rec.get('value_dropped_to_empty')} belongs to row "
                  f"{rec.get('dropped_value_kept_by_row')}"
                  + (f"; stale name STILL resolves to 0x{ra:08x} tier={tier} -- refused" if ra is not None
                     else "") + "]")
        for addr, en in prose_drops:
            print(f"DROP_PROSE_ONLY {addr}  {en!r}  ps2_twin_note claims a DROP the registry does not carry "
                  f"-- reported, not gated: attest it with proof, or retract the prose")

    print(
        f"\nOK {len(buckets['OK'])}  TYPEDIFF {len(buckets['TYPEDIFF'])}  INTENTIONAL "
        f"{len(buckets['INTENTIONAL'])}  FILLABLE {len(buckets['FILLABLE'])}  MISMATCH "
        f"{len(buckets['MISMATCH'])}  MAP_MISSING {len(buckets['MAP_MISSING'])}\n"
        f"NOADDR: ADDR_FILLABLE {len(buckets['ADDR_FILLABLE'])}  UNATTESTED {len(buckets['UNATTESTED'])}  "
        f"ANNOTATED {len(buckets['ANNOTATED_NOADDR'])}  NONAME {len(buckets['NONAME_NOADDR'])}\n"
        f"ATTESTED: NOTWIN {len(buckets['ATTESTED_NOTWIN'])}  VIOLATION {len(buckets['ATTEST_VIOLATION'])}  "
        f"refused-by-fill-addr {len(refused)}  prose-only-drops {len(prose_drops)}  "
        f"registry-problems {len(aproblems)}"
    )
    # An undone attestation and a registry that does not validate are BOTH failures: the first is the
    # destruction this file exists to catch, the second means the catcher is blind.
    fail = (len(buckets["MISMATCH"]) + len(buckets["MAP_MISSING"]) + len(buckets["FILLABLE"])
            + len(buckets["ATTEST_VIOLATION"]) + len(aproblems))
    ident_fail = [x for x in buckets["MISMATCH"] if identity_token(x[1]) is not None]
    if fail:
        print(f"GATE: FAIL — {fail} entr(ies) need attention "
              "(MISMATCH=review name/addr, FILLABLE=run --fill, MAP_MISSING=fix addr, "
              "ATTEST_VIOLATION=an attested ps2_addr drop was UNDONE -- restore the empty value, "
              "registry-problems=fix the registry, never delete it).")
        if ident_fail:
            print(f"  IDENTITY ANNOTATION: {len(ident_fail)} MISMATCH row(s) name a symbol the oracle does "
                  "NOT have at that address (thunk tag / deleting-dtor glue). The note is the claim -- "
                  "the fix is the row's ps2_addr, not its wording.")
        return 1
    print("GATE: PASS — every ps2_addr-bearing DONE/REIMPL entry agrees with the PS2 map.")
    if buckets["ADDR_FILLABLE"] or buckets["UNATTESTED"]:
        print(f"  (advisory: {len(buckets['ADDR_FILLABLE'])} addr-fillable, "
              f"{len(buckets['UNATTESTED'])} unattested names -- not gated)")
    if buckets["ATTESTED_NOTWIN"]:
        print(f"  (advisory: {len(buckets['ATTESTED_NOTWIN'])} attested no-twin rows are NOT counted as "
              f"addr-fillable -- they were adjudicated, not overlooked; {len(prose_drops)} more claim a "
              f"drop in prose only)")
    if a.fill_addr and refused:
        print(f"EXIT 2 -- --fill-addr was asked for and {len(refused)} ATTESTED drop(s) were refused "
              f"(table above). NOTHING WAS WRITTEN. Retiring a record with proof is the only unblock.")
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
