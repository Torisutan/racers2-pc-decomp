#!/usr/bin/env python3
"""ONE correct LR2.MAP parser + matcher, for every tool that joins the ledger to the oracle.

WHY THIS FILE EXISTS.  On 2026-10-17 an agent reported "107 ledger rows contradict the oracle,
51 of them byte-DONE" and had to RETRACT all of it -- see
docs/evidence/_audit/compiland-oracle-mismatch-nos1-2026-10-17.md Sec 0.  The number was
measuring its own parser, not the ledger.  Four rules would have made that failure impossible
(Sec 7 Tier C), and until now they lived only in that prose packet, so the next reader
reproduces the error.  They are encoded here instead, ONCE, so duplicated hand-rolled parsers
cannot drift apart from them.

THE THREE ROW SHAPES OF docs/reference/LR2.MAP (24,226 lines, CodeWarrior PS2 link map):

  R1 dep-tree   "   9] ModeShutDown__12cMenuManagerF9eMenuMode (func,global) found in Menu.cpp"
                MAP:2463.  MANGLED name + kind/scope column + ownership column.
  R2 name-only  "\t.mwcats_SetAxis__12cControlDataFif\t(Car.cpp )"                    MAP:9391
                MANGLED name, NO address, NO kind column.  3,570 ".mwcats_" lines.
  R3 layout     "  0048F330 00000024 .bss    RotationMatrix2$1943\t(Material Animators.cpp)"
                DEMANGLED name + PS2 address + size + section + compiland.

RULE (a) -- STRIP THE "NN] " DEPTH MARKER BEFORE MATCHING.
  MAP:7891  "          9] GetvizMaxIndices__12cApplicationCFv (func,multidef) found in
  Visualization Objects.cpp"  -- a symbol never starts at column 0; the token after the indent is
  the depth marker, not the name.  A matcher that splits on whitespace looks up "9]" and misses
  everything.  See strip_depth(); ROW strips the marker by construction.

RULE (b) -- DECODE SEQUOIA-SN LENGTH-PREFIXED MANGLING; NEVER GREEDY-CAPTURE THE CLASS.
  MAP:1570  "         8] SetAxis__12cControlDataFif (func,multidef) found in Camera.cpp"
  The class is written <len><Class>: "12" then EXACTLY 12 chars = "cControlData".  A greedy
  [A-Za-z_][A-Za-z0-9_]* capture yields "cControlDataFif" -- not a class -- so the class lookup
  returns ZERO and the caller reports a phantom "class not in the oracle".  Greedy capture is
  what turned SetAxis__12cControlDataFif into "class cControlDataFv" in the retracted packet.
  decode_mangled() slices rest[:n] and REFUSES a tail shorter than n.

RULE (c) -- A (func,multidef) LINE IS NOT OWNERSHIP-BEARING; ONLY A (func,global) LINE MAY
ASSERT A TRANSLATION UNIT.  (The single most important rule: a multidef line is one copy of many
and cannot own a TU.)
  MAP:7892  "9] eMemUsedWillChange__12cApplicationCFv (func,multidef) found in scShell.cpp"
  MAP:7893  "9] memFatalOnFragment__12cApplicationCFv (func,multidef) found in Load World.cpp"
  MAP:1570, 9325, 9391, 10084, 10420, 10453, 11000, 12106, 12359 -- SetAxis__12cControlDataFif is
  multidef and appears once per TU that INLINED a copy (Camera.cpp, Control Generic.cpp, Car.cpp,
  Lego Racer.cpp, Race Start.cpp, Game Control.cpp, Script Trigger.cpp, Bonus Games
  Common.cpp, Secondary Controls.cpp).  multidef == header-defined == COMDAT == ONE COPY OF MANY,
  so "found in X" records linker chance, not ownership.  Two different questions, two indexes:
    OWNERSHIP        -> tu_of(): scope "global" may name a compiland; "local" may too, because a
                        TU-local symbol is emitted by exactly one compiland (MAP:129
                        "__sinit_Models.cpp (func,local) found in Models.cpp"); "multidef" may NOT.
    EXISTENCE/SHAPE  -> methods_of()/symbol_exists(): a multidef symbol STILL proves the class has
                        that method (tools/vtable_folds.py oracle_methods, t1312), and the R2 half
                        names symbols the PS2 inlined away.  Dropping those loses real statements.
  Conflating the two either invents an owner (multidef as ownership) or invents an absence
  (multidef/mwcats dropped from attestation).

RULE (d) -- BEFORE ANY ZERO OR "CONTRADICTS" IS REPORTED, RUN CONTROLS.
  run_controls() proves the parser FINDS a string the oracle demonstrably contains (POSITIVE) and
  CANNOT find one it demonstrably does not (NEGATIVE).  guard_zero() raises ControlFailure when a
  tool is about to print a zero / a contradiction count with the controls not green.  An
  unvalidated zero is exactly the shape of the retracted 107.

POLICY (coordinator adjudication 2026-10-17, ops_queue hk-map-matcher-ownership-rules; PROMOTED
  to a HARD GATE the same day by ops_queue hk-promote-owner-attestation-gate):
  * owner_attestation_violations() IS A HARD GATE now that the unmarked-assert count measures
    exactly 0: a non-zero count is a GATE FAIL and the caller exits non-zero.  It stayed a printed
    warning while the baseline was 129 -> 86 because a gate that is always red gets ignored, and
    the original adjudication said "escalate to a hard failure only once the count reaches zero".
    The MENTION bucket (122 rows measured 2026-10-17) is NOT in the gate: a mention is not a claim,
    and putting it in would restore 122 permanent reds -- which is how a gate gets ignored.
  * THE GATE RUNS ITS OWN CONTROLS BEFORE IT IS ALLOWED A VERDICT (attestation_selftest: rule (d)
    applied to a GATE rather than to a parser).  It must FIRE on a fabricated unmarked assert and
    stay quiet on a known-attested owner; otherwise it prints NOT TRUSTWORTHY and exits 2.  A gate
    that has never been observed to fail is not a gate, and a green zero from a reader that cannot
    see presence is the retracted-107 failure shape.
  * derived_owner_conflicts() checks that a "[derived: nearest preceding row]" / "bracket:" owner
    never justifies DONE state (321 such rows, 0 DONE today -- the check exists to keep it that
    way).  Printed beside the gate; it is NOT part of this gate's exit code.

Pure text parsing: reads docs/reference/LR2.MAP only.  No compile, no ledger write, no network.
CLI:  python tools/map_oracle.py selftest | stats | sym <mangled> | class <Name> | tu <mangled>
      python tools/map_oracle.py policy [ledger.json]  -- the owner-attestation HARD GATE.
      Exit 0 = PASS, 1 = GATE FAIL (owner rows asserting a compiland LR2.MAP does not name with no
      OWNER_MARKERS tag), 2 = the gate's own controls are red so no verdict may be reported.
      Read-only: it reads LR2.MAP + the ledger and writes nothing.
"""
import collections
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
MAP_PATH = os.path.join(ROOT, "docs", "reference", "LR2.MAP")

# ---------------------------------------------------------------- row shapes
# R1 dep-tree.  The "NN] " depth marker is part of the pattern, so rule (a) cannot be forgotten
# by a caller.  The symbol group is ".+?" and NOT "\S+": 357 of the 465 compiland names contain
# spaces (t1294), and __sinit_ symbols embed the source filename verbatim.
ROW = re.compile(r"^ *\d+\] +(.+?) +\((\w+),(\w+)\) +found in +(.+?) *$")
# R1 variant without a kind column -- 16 lines, all section rows (".vubss found in X.dsm").
ROW_NOKIND = re.compile(r"^ *\d+\] +(\S+) +found in +(.+?) *$")
# R2 name-only, with or without the ".mwcats_" object-section prefix.
NAMEONLY = re.compile(r"^\t(?:\.mwcats_)?([A-Za-z_$@][\w$@]*)\t\((.*?) *\) *$")
# R2 as it appears in an object-section listing ("  .mwcats_Foo__9cBarFv  (File.cpp )").
ALESS = re.compile(r"^ +(?:\.mwcats_)?([@A-Za-z_][\w$@]*__[^\s()]*) +\(([^()]+?) *\) *$")
# R3 layout/address table.
LAYOUT = re.compile(r"^ *([0-9A-Fa-f]{8}) +([0-9A-Fa-f]{8}) +(\.\S+) +(.+?) *\(([^()]*?) *\) *$")
DEPTH = re.compile(r"^ *\d+\] +")
ADJUSTOR = re.compile(r"^@(\d+)@")

CODE_SECTIONS = {".text", ".main", ".init", ".fini", ".vutext"}

# ---------------------------------------------------------------- rule (a)
def strip_depth(s):
    """Remove the leading "NN] " depth marker from an R1 line or an already-extracted symbol.

    MAP:7891 is "          9] GetvizMaxIndices__12cApplicationCFv ...".  Anything that compares a
    symbol by string equality MUST come through here first, otherwise the marker is part of the
    key and every lookup is a miss.  Idempotent: a string with no marker is returned unchanged
    (minus trailing whitespace).
    """
    s = str(s or "").rstrip()
    return DEPTH.sub("", s).strip()


# ---------------------------------------------------------------- rule (b)
# GNU/cfront SN mangling: <method>__<len><Class><argcodes>, with __ct/__dt/__vt__ and friends
# spelled with a LEADING underscore.  The trailing class group stays deliberately greedy -- the
# length prefix is what cuts the class off, and decode_mangled enforces it.
_MANGLED = re.compile(r"^(__ct|__dt|__vt|__ti|__td|__qc|__as|__pt|__st|__nv|__nt|__sch|__sf|"
                      r"__[A-Za-z]+|[A-Za-z_][A-Za-z0-9_$]*)__(\d+)(.*)$")
_FREE = re.compile(r"^([A-Za-z_][A-Za-z0-9_$]*)__F")
_VT = "__vt"

Sym = collections.namedtuple("Sym", "cls meth args adjustor")


def decode_mangled(sym):
    """Decode one SN-mangled oracle symbol into Sym(cls, meth, args, adjustor).

    cls is None for a free function.  Returns None if the symbol is not SN-mangled at all
    (demangled R3 names, "init$179", section names, ...).

    RULE (b) IS LOAD-BEARING HERE: the class is rest[:n] with n taken from the length prefix, and
    a rest SHORTER than n is refused (None) rather than answered with a truncated class.  A
    truncated or greedy-captured class is how a real oracle symbol looked absent.
    """
    s = strip_depth(sym)
    if not s:
        return None
    adj = 0
    m = ADJUSTOR.match(s)                    # "@396@__dt__10cLegoWheelFv" -- this-adjustor thunk
    if m:
        adj = int(m.group(1))                # decimal, per tools/vtable_folds.py t1314
        s = s[m.end():]
    m = _MANGLED.match(s)
    if not m:
        fm = _FREE.match(s)
        if fm:
            return Sym(None, fm.group(1), s[fm.end() - 1:], adj)
        if "__" not in s:
            return Sym(None, s, "", adj)     # plain C symbol, no class, no args
        return None
    meth, n, rest = m.group(1), int(m.group(2)), m.group(3)
    if len(rest) < n:
        return None                          # length prefix lies -> refuse to guess a class
    cls = rest[:n]
    if meth == _VT:                          # __vt__9cRenderer is a symbol, not a method
        return Sym(cls, _VT, rest[n:], adj)
    return Sym(cls, meth, rest[n:], adj)


def sym_key(sym):
    """The (class, method) key for an SN-mangled oracle symbol, or None if it has no class.

    Every tool that indexes the oracle by class should call THIS instead of re-matching, so the
    length-prefix rule (b) lives in exactly one place.  Free functions key on (None, name) in
    decode_mangled() and return None here -- a caller that wants those must use decode_mangled().

    A "@N@Method__..." name (MAP:1346 "@88@PreparePhysics__14cGeneralMobileFv (func,multidef)
    found in Car.cpp", and its 41 address-less twins such as MAP:10069
    ".mwcats_@88@CanBePutToSleep__4cCarFv (Lego Car.cpp )") is a this-adjustor THUNK: a separate
    symbol that tail-calls the body.  MEASURED: all 100 dep-tree thunk lines are
    "(func,multidef)" and NONE is "(...,global)" -- so a thunk has no ownership power even before
    this rule.  Folding a thunk onto its body's key would attribute the body to whichever TU the
    linker kept the THUNK in, so this returns None for them; that is the same conclusion
    tools/compiland_set.py reaches at t550 ("DO NOT drop the @N@ and join on the bare name").
    Thunks are kept and queryable, never dropped -- see MapOracle.thunks.  Do not confuse them with
    the OTHER "@"-prefixed family, 2,054 "(object,local)" file-scope statics spelled "@1104"
    (MAP:110 "5] @1104 (object,local) found in Visualization Objects Internal.cpp"): those are
    ordinary TU-local data and DO name their compiland.
    """
    d = decode_mangled(sym)
    if d is None or not d.cls or d.adjustor:
        return None
    return (d.cls, d.meth)


def class_of(sym):
    d = decode_mangled(sym)
    return d.cls if d else None


# ---------------------------------------------------------------- rule (c)
# scope -> what a "found in X" column is allowed to prove.
#   global   : one out-of-line definition in the whole program.  NAMES THE COMPILAND.
#   local    : TU-local symbol, emitted by exactly one compiland (MAP:129 __sinit_Models.cpp,
#              MAP:115 init$179).  NAMES THE COMPILAND, for its own TU only.
#   multidef : header-defined / COMDAT.  ONE COPY OF MANY -- ownership power: NONE.
SCOPE_ASSERTS_TU = {"global": True, "local": True, "multidef": False}


def ownership_bearing(kind, scope):
    """Can an R1 line with this kind/scope assert that `found in X` owns the TU?  Rule (c)."""
    return bool(SCOPE_ASSERTS_TU.get(str(scope or "").strip()))


def scope_of_symbol_is_multidef(scope):
    return str(scope or "").strip() == "multidef"

# ---------------------------------------------------------------- the oracle
Row = collections.namedtuple("Row", "line sym kind scope comp")
Entry = collections.namedtuple("Entry", "line sym comp mwcats")
Layout = collections.namedtuple("Layout", "line addr size section name comp")


class MapOracle(object):
    """Queryable index over all three halves of LR2.MAP, with the four rules baked in.

    Nothing is silently dropped: `counts` reports how many lines landed in each bucket and
    `unmatched` keeps anything that looked like a symbol row but did not parse.
    """

    def __init__(self, path=None):
        self.path = path or MAP_PATH
        self.rows = []        # R1 dep-tree (has the ownership column)
        self.entries = []     # R2 name-only / .mwcats_ (no address, no kind)
        self.layout = []      # R3 addressed layout table
        self.unmatched = []
        self.counts = collections.Counter()
        self.thunks = []       # @N@ this-adjustor thunks -- kept here, never folded onto a body
        self._parse()
        self._idx = {}

    # ---- parsing
    def _parse(self):
        with open(self.path, "rb") as fh:
            raw = fh.read().decode("latin-1")
        for lineno, raw_line in enumerate(raw.split("\n"), 1):
            line = raw_line.rstrip("\r")
            if not line.strip():
                self.counts["blank"] += 1
                continue
            if line.lstrip().startswith("#"):
                self.counts["comment"] += 1
                continue
            m = ROW.match(line)
            if m:
                sym, kind, scope, comp = (m.group(1).strip(), m.group(2), m.group(3),
                                          m.group(4).strip())
                self.rows.append(Row(lineno, sym, kind, scope, comp))
                self.counts["R1"] += 1
                continue
            m = ROW_NOKIND.match(line)
            if m:                                  # section rows; no kind column exists
                self.rows.append(Row(lineno, m.group(1).strip(), "section", "", m.group(2).strip()))
                self.counts["R1_nokind"] += 1
                continue
            m = LAYOUT.match(line)
            if m:
                self.layout.append(Layout(lineno, int(m.group(1), 16), int(m.group(2), 16),
                                          m.group(3), m.group(4).strip(), m.group(5).strip()))
                self.counts["R3"] += 1
                continue
            stripped = line.strip()
            if "found in" in stripped:
                self.unmatched.append((lineno, line))
                self.counts["R1_unmatched"] += 1
                continue
            m = NAMEONLY.match(line) or ALESS.match(line)
            if m:
                sym = strip_depth(m.group(1))
                self.entries.append(Entry(lineno, sym, m.group(2).strip(),
                                          ".mwcats_" in line))
                self.counts["R2"] += 1
                continue
            self.counts["other"] += 1

    # ---- indexes (built on first use)
    def _key(self, sym):
        """(cls, meth) index key, or None.  Thunks decode to None and land in self.thunks."""
        d = decode_mangled(sym)
        if d is None or d.adjustor:
            return None
        return (d.cls, d.meth) if d.cls else (None, d.meth)

    def _build(self):
        if self._idx:
            return
        tu = collections.defaultdict(set)         # rule (c): ownership-bearing R1 lines ONLY
        att = collections.defaultdict(set)        # existence/attestation: ANY scope + R2
        methods = collections.defaultdict(set)    # class -> {method} incl __vt__ and .mwcats_
        classes = set()
        symbols = set()
        comps = collections.defaultdict(set)      # compiland -> keys asserted to it
        vt_lines = 0
        mwcats_lines = 0
        thunks = []
        for r in self.rows:
            if r.kind == "section":
                continue
            symbols.add(r.sym)
            if decode_mangled(r.sym) is not None and decode_mangled(r.sym).adjustor:
                thunks.append(Entry(r.line, r.sym, r.comp, False))
            if _VT in r.sym:
                vt_lines += 1
            k = self._key(r.sym)
            if k:
                methods[k[0]].add(k[1])
                classes.add(k[0])
            else:
                k = (None, r.sym.split("__")[0])
            if ownership_bearing(r.kind, r.scope):
                tu[k].add(r.comp)
                comps[r.comp].add(k)
            att[k].add(r.comp)                    # existence holds for multidef too
        for e in self.entries:
            symbols.add(e.sym)
            if decode_mangled(e.sym) is not None and decode_mangled(e.sym).adjustor:
                thunks.append(e)
            if e.mwcats:
                mwcats_lines += 1
            if _VT in e.sym:
                vt_lines += 1
            k = self._key(e.sym)
            if k:
                methods[k[0]].add(k[1])
                classes.add(k[0])
            else:
                k = (None, e.sym.split("__")[0])
            att[k].add(e.comp)                    # R2 is a USE list -- never a TU assertion
        self.thunks = thunks
        self._idx = dict(tu=tu, att=att, methods=methods,
                         classes=classes, symbols=symbols, comps=comps,
                         vt_lines=vt_lines, mwcats_lines=mwcats_lines)
        self._idx["compilands"] = (set(comps) | {r.comp for r in self.rows}
                                   | {e.comp for e in self.entries} | {l.comp for l in self.layout})

    # ---- queries
    def compilands(self):
        """Every compiland string the oracle names, from ALL THREE halves.

        Measured here: the R2/R1-only halves add no compiland name that R3 lacks (465 either way),
        so including them is hygiene, not a verdict change -- but a future compiland that appears
        ONLY as a .mwcats_ line would otherwise read as "not an oracle compiland".
        """
        self._build()
        return self._idx["compilands"]

    def tu_of(self, sym):
        """The compiland(s) the oracle may use to ASSERT a TU for this symbol.  Rule (c).

        Returns () for a multidef symbol and for a symbol no ownership-bearing line names.  Use
        `inlined_in()` for what a multidef / R2 line DOES tell you.
        """
        self._build()
        k = self._key(sym) or (None, strip_depth(sym).split("__")[0])
        return frozenset(self._idx["tu"].get(k) or ())

    def inlined_in(self, sym):
        """Every compiland the oracle lists for this symbol regardless of scope -- a USE list.

        One entry per TU that inlined a COMDAT copy, so membership means "this TU references it",
        never "this TU owns it".  Answers "does this name exist in the oracle at all?", which is
        the question a zero answer would otherwise get wrong.
        """
        self._build()
        k = self._key(sym) or (None, strip_depth(sym).split("__")[0])
        return frozenset(self._idx["att"].get(k) or ())

    def methods_of(self, cls):
        self._build()
        return frozenset(self._idx["methods"].get(cls) or ())

    def has_method(self, cls, meth):
        self._build()
        return meth in (self._idx["methods"].get(cls) or ())

    def thunks_of(self, cls, meth):
        """The @N@ this-adjustor thunk symbols the oracle lists for cls::meth (never dropped,
        never used as a TU assertion -- see sym_key)."""
        self._build()
        return [t for t in self.thunks
                if decode_mangled(t.sym) and (decode_mangled(t.sym).cls,
                                              decode_mangled(t.sym).meth) == (cls, meth)]

    def has_vtable(self, cls):
        """Does the oracle carry a __vt__ (vtable) symbol for this class?

        The vtable line is the oracle's STRONGEST ownership statement for a class -- MAP:137
        "__vt__22cLegoRacer2Application (object,global) found in Load World.cpp" -- so a matcher
        that skips __vt__ lines throws away the best evidence it has.  Never filter them out.
        """
        return self.has_method(cls, "__vt")

    def class_exists(self, cls):
        self._build()
        return cls in self._idx["classes"]

    def symbol_exists(self, sym):
        self._build()
        return strip_depth(sym) in self._idx["symbols"]

    def scope_of(self, sym):
        """The scope column(s) the oracle uses for this symbol (set; usually one)."""
        k = self._key(sym)
        out = set()
        for r in self.rows:
            if (self._key(r.sym) or (None, r.sym.split("__")[0])) == k:
                out.add(r.scope)
        return frozenset(out)

    def lines_for(self, sym):
        """Every MAP line (line_no, text-ish Row/Entry) naming this exact symbol string."""
        s = strip_depth(sym)
        out = [(r.line, "%s (%s,%s) found in %s" % (r.sym, r.kind, r.scope, r.comp))
               for r in self.rows if r.sym == s]
        out += [(e.line, "%s (%s)" % (e.sym, e.comp)) for e in self.entries if e.sym == s]
        return sorted(out)

    def stats(self):
        self._build()
        i = self._idx
        return {
            "R1 rows": len(self.rows), "R2 entries": len(self.entries),
            "R3 layout": len(self.layout), "unmatched": len(self.unmatched),
            "compilands": len(i["compilands"]), "classes": len(i["classes"]),
            "mangled symbols": len(i["symbols"]),
            "__vt__ lines indexed": i["vt_lines"], ".mwcats_ lines indexed": i["mwcats_lines"],
            "ownership-bearing (cls,meth) keys": len(i["tu"]),
            "this-adjustor thunks (kept, never folded onto a body)": len(self.thunks),
        }

# ---------------------------------------------------------------- rule (d): controls
class ControlFailure(Exception):
    """A matcher control misbehaved -- any zero/contradiction count from this run is untrustworthy."""


class Controls(object):
    """Rule (d).  A positive control that scores ZERO and a negative control that scores NONZERO
    are the two ways a matcher lies.  Both are checked before any zero is allowed out."""

    def __init__(self, oracle=None):
        self.oracle = oracle or get_oracle()

    def run(self):
        o = self.oracle
        comps = o.compilands()
        res = []

        def add(kind, cid, ok, detail, line):
            res.append({"kind": kind, "id": cid, "ok": bool(ok), "detail": detail,
                        "map_line": line})

        # ---- POSITIVE
        add("positive", "depth-marker-strip",
            strip_depth("          9] GetvizMaxIndices__12cApplicationCFv")
            == "GetvizMaxIndices__12cApplicationCFv",
            "MAP:7891 symbol does not start at column 0", 7891)
        d = decode_mangled("SetAxis__12cControlDataFif")
        add("positive", "sn-length-prefix", d is not None and d.cls == "cControlData"
            and d.meth == "SetAxis", "MAP:1570 decoded to %r" % (d,), 1570)
        add("positive", "compiland-Menu.cpp", "Menu.cpp" in comps,
            "MAP:2463 ModeShutDown__12cMenuManagerF9eMenuMode (func,global) found in Menu.cpp",
            2463)
        add("positive", "compiland-Lego Car.cpp", "Lego Car.cpp" in comps,
            "MAP:1247 __ct__7MatDiagFfff (func,multidef) found in Lego Car.cpp", 1247)
        add("positive", "class-cControlData", o.class_exists("cControlData"),
            "MAP:1570 -- the length prefix, not a greedy capture, bounds the class", 1570)
        add("positive", "vtable-symbol-indexed",
            o.symbol_exists("__vt__9cRenderer") and o.has_vtable("cRenderer"),
            "MAP:333 __vt__9cRenderer (object,multidef) found in PS2 Rendering.cpp", 333)
        add("positive", "vtable-ownership-global",
            "Load World.cpp" in o.tu_of("__vt__22cLegoRacer2Application"),
            "MAP:137 __vt__22cLegoRacer2Application (object,global) found in Load World.cpp", 137)
        add("positive", "mwcats-indexed",
            o.stats()[".mwcats_ lines indexed"] >= 3570,
            "MAP:8863 onward -- %d .mwcats_ lines indexed"
            % o.stats()[".mwcats_ lines indexed"], 8863)
        add("positive", "global-owns-tu",
            o.tu_of("Shutdown__17cExplosionManagerFv") == frozenset(["Explosion Manager.cpp"]),
            "MAP:3042 (func,global) found in Explosion Manager.cpp", 3042)
        add("positive", "global-owns-tu-water",
            "Water.cpp" in o.tu_of("__ct__11cWaterSheetFP15sInitWaterSheet"),
            "MAP:1375 (func,global) found in Water.cpp", 1375)
        add("positive", "local-owns-its-own-tu",
            "Models.cpp" in o.tu_of("__sinit_Models.cpp"),
            "MAP:129 (func,local) is emitted by exactly one compiland", 129)
        add("positive", "multidef-use-list",
            "Car.cpp" in o.inlined_in("SetAxis__12cControlDataFif"),
            "MAP:9391 .mwcats_SetAxis__12cControlDataFif (Car.cpp ) is a USE record", 9391)
        add("positive", "free-symbol-indexed", o.symbol_exists("init$179"),
            "MAP:115 init$179 (object,local) found in Memory.cpp", 115)

        # ---- NEGATIVE
        add("negative", "artifact-SN-greedy-name",
            not o.symbol_exists("SetAxis__11cControlDataFv")
            and not o.tu_of("SetAxis__11cControlDataFv"),
            "the name the greedy decoder invents for MAP:1570 must score ZERO", 1570)
        add("negative", "artifact-SN-greedy-class",
            not o.class_exists("cControlDataFif") and not o.class_exists("cControlDataFv"),
            "the CLASS a greedy capture invents for MAP:1570 must not exist", 1570)
        add("negative", "invented-compiland",
            "NotARealCompiland99.cpp" not in comps, "no such compiland", 0)
        add("negative", "invented-symbol",
            not o.symbol_exists("ZzzFake__9NoSuchClassFv")
            and not o.has_method("NoSuchClass", "ZzzFake"), "no such symbol", 0)
        add("negative", "invented-method",
            not o.has_method("cMenuManager", "NoSuchMethodZz"),
            "cMenuManager exists (MAP:2463); this method must not", 2463)
        return res

    def report(self, res=None):
        res = res if res is not None else self.run()
        bad = [r for r in res if not r["ok"]]
        return bad


_controls_cache = {}


def run_controls(oracle=None, raise_on_failure=True):
    """Run the rule-(d) controls.  Returns (all_green, results).  Raises ControlFailure by default."""
    o = oracle or get_oracle()
    key = id(o)
    if key not in _controls_cache:
        _controls_cache[key] = Controls(o).run()
    res = _controls_cache[key]
    bad = [r for r in res if not r["ok"]]
    if bad and raise_on_failure:
        raise ControlFailure("MAP matcher controls FAILED: "
                             + "; ".join("%s (%s, MAP:%s)" % (b["id"], b["detail"], b["map_line"])
                                         for b in bad))
    return not bad, res


def guard_zero(count, subject, oracle=None):
    """Call immediately before printing a ZERO or a CONTRADICTION count.  Rule (d).

    A zero from an unvalidated parser is what produced 107 phantom contradictions.  This makes a
    zero cost a control run, so a tool cannot report absence without proving it can see presence.
    """
    if count:
        return True
    run_controls(oracle=oracle)          # raises ControlFailure if any control misbehaved
    return True

# ---------------------------------------------------------------- policy hooks
# Coordinator adjudication 2026-10-17: these two checks are what the OWNER-side gates do.  The
# marker check is a WARNING with a count (a gate that is always red gets ignored); the promotion
# freeze is a real check because 0 derived rows are DONE today and that is the state worth keeping.
OWNER_MARKERS = ("[pc-only-name]", "[repo-name]", "[vendor]")
_PAREN_COMP = re.compile(r"\(([^()]*\.cpp)\)\s*$")
_BARE_COMP = re.compile(r"^([^()]*\.cpp)\s*$")
# An owner string that merely TALKS ABOUT a compiland is not claiming it as its owner.  This list
# is not invented here -- it is the hand-verified classifier already in tools/audit_owner_field.py
# ("any of these means the string is TALKING ABOUT a compiland, not naming its owner", incl. the
# `span` catch).  Keeping it identical here stops two tools counting the same bucket twice.
OWNER_DISCLAIM = re.compile(r"twin of|PS2 owner|unattributed|ambiguous|\?|neighbourhood|boundary|"
                            r"\barea\b|\bspan\b|NOT established|multi-class|third-party|"
                            r"compiler-emitted", re.I)
# The two UNATTESTED ownership classes the freeze covers, spelled as the ledger actually
# writes them.  MEASURED over status.json: 169 rows carry "[derived: nearest preceding row]"
# and 152 carry a bracket marker, with no overlap (321 total).  The bracket family is NOT one
# string: [bracket, NOT an attestation] x110, [bracket: X rows on both sides] x23,
# [bracket + caller], [exclusive pool + right bracket; NOT an LR2.MAP attestation],
# [bracketed neighbourhood evidence], and bare "Pause.cpp bracket" all occur -- so the
# pattern keys on the word, which every spelling contains.  Widening it is what makes the
# freeze cover all 321 rows instead of 170.
DERIVED_RE = re.compile(r"\[derived:|\bbracket", re.I)
# --- hk-fix-disclaim-bracket-blindspot (2026-10-17): THE ONE "this owner text REFUSES
# attestation" TEST, shared by the gate and by the recoverable classifier.
#
# WHY A UNION AND NOT JUST MORE TOKENS IN OWNER_DISCLAIM:  OWNER_DISCLAIM feeds the gate's
# `prose` bucket, and `prose` is EXCLUDED from the gate.  Folding the derived/bracket family into
# OWNER_DISCLAIM would therefore WIDEN the gate -- a row spelling itself
# `cFoo (NotAReal.cpp) [derived: nearest preceding row]` would stop being a CLAIM and become an
# excused mention.  That is the one direction this gate is never allowed to move ("never widen the
# gate"), so the two families stay NAMED SEPARATELY and this UNION is what a classifier reads when
# the question is "may I treat this row's own text as an attestation?" -- where over-strict is the
# safe direction.  Two fabricated controls in ATTEST_SELFTEST pin that the gate stays red for an
# ASSERTION carrying refusal wording, so this cannot be "fixed" back into a widening.
#
# It is BUILT FROM the two constants above rather than typed a third time: a token added to either
# list is in here automatically, which is what stops the two copies drifting apart again.
# MEASURED 2026-10-17 on the live ledger (181cfef9448a): the recoverable pass counted 27 rows and
# ALL 27 are DERIVED_RE refusals.  On the pre-repair ledger (6013f11b53cd) it counted 43 = 16
# legitimately recoverable + the same 27 refusals.
# --- hk-widen-refusal-re-flags-109 (2026-10-18, ownerre2): the THIRD family.  ownerre1's
# blind-spot sweep (docs/evidence/_audit/ownerre-widen-blindspot-2026-10-18.md) measured refusal
# wording that belongs to NEITHER family above, so owner_refuses_attestation() was blind to it:
# `[vtable attestation only; PC compiland NOT attested]`, `[PC compiland B -- name TODO]`,
# `NOT an LR2.MAP attestation`, `[inferred]` / `[repo-name]`, `NOT a reconstruction target`,
# `compiler-generated (...)`.  Same direction of error as DERIVED_RE and the same reason it is a
# UNION: this constant only ever answers "may I treat this row's OWN TEXT as an attestation?",
# where over-strict is the safe direction.  It is NOT folded into OWNER_DISCLAIM, so the gate's
# `prose` bucket and every ATTEST_SELFTEST control are unaffected (verified: selftest still green).
# Deliberately NOT in here: `[pc-only-name]` (96 rows) -- a legitimate PC-SIDE domain that already
# has its own named gate bucket (`marked`); flagging those would be 96 FALSE POSITIVES, not refusals.
# MEASURED 2026-10-18 on the live ledger (mtime 2026-10-18 09:06:01, 6238 rows / 959 owners):
# flagged 608 -> 717 (+109 rows, 68 distinct owner values); FALSE POSITIVES on the clean-spelling
# domain (bare `X.cpp` + `Class (Compiland.cpp)`, 5549 rows) = 0.
REFUSAL_RE = re.compile(r"NOT an LR2\.MAP attestation|attestation only|unattested|\bname TODO\b|"
                        r"reconstruction target|not a LR2 compiland|\[inferred\]|\[repo-name\]|"
                        r"\binferred\b|name is ours|\[no owner\]|compiler-generated|"
                        r"oracle name, unreferenced block", re.I)
UNATTESTED_OWNER_RE = re.compile(r"(?:%s)|(?:%s)|(?:%s)"
                                 % (OWNER_DISCLAIM.pattern, DERIVED_RE.pattern, REFUSAL_RE.pattern),
                                 re.I)


def owner_refuses_attestation(owner):
    """True when an owner string's OWN WORDING refuses to attest an owning compiland.

    Covers all three refusal families: OWNER_DISCLAIM (wording that is TALKING ABOUT a compiland --
    "twin of", "unattributed", "neighbourhood", "X.cpp span", ...), DERIVED_RE ("[derived: nearest
    preceding row]" and the `[bracket ...]` idiom -- positional evidence whose text says plainly it
    is NOT an attestation), and REFUSAL_RE (explicit refusals the first two cannot spell --
    "NOT an LR2.MAP attestation", "attestation only", "[inferred]", "name TODO", ...).

    Read by the recoverable pass in tools/audit_owner_field.py: a row whose text refuses
    attestation is NOT a formatting victim, and "cleaning it up" MANUFACTURES an attestation the
    evidence does not support.  The gate itself still uses OWNER_DISCLAIM alone for its `prose`
    bucket -- see the comment on UNATTESTED_OWNER_RE for why widening the gate was refused.
    """
    return bool(UNATTESTED_OWNER_RE.search(str(owner or "")))


PROMOTION_STATES = ("DONE", "REIMPLEMENTED")


def strip_owner_markers(owner):
    """Drop every OWNER_MARKERS tag from an owner string.

    The convention baked into the ledger's 86 marked rows is: the marker goes BEFORE a trailing
    "(X.cpp)", or is PREFIXED on a bare owner -- never appended after the paren.  On the 52 prefixed
    rows owner_compiland() therefore returns the MARKER-PREFIXED string, so anything that buckets or
    counts by parsed compiland must come through here first or the same compiland splits into two
    buckets ("[pc-only-name] DirectInput.cpp" vs "DirectInput.cpp").
    """
    o = str(owner or "")
    for mk in OWNER_MARKERS:
        o = o.replace(mk, " ")
    return re.sub(r"\s+", " ", o).strip()


def owner_compiland(owner):
    """The compiland an `owner` string CLAIMS, or None when it claims none.

    "cGameManager (Game Control.cpp)" and bare "Game Control.cpp" claim one; prose that merely
    mentions a compiland does not (OWNER_DISCLAIM above is the ONE list of "talking ABOUT a
    compiland" wordings -- tools/audit_owner_field.py reads it from here as of 2026-10-17;
    it used to keep a hand-copied duplicate, and that duplicate is how the
    derived/bracket family went missing there).

    NOTE: on a marker-PREFIXED bare owner the returned string still carries the marker (the
    measurement the ledger convention was written down to describe).  Callers that GROUP by the
    result must pass it through strip_owner_markers() first.
    """
    o = str(owner or "").strip()
    m = _PAREN_COMP.search(o) or _BARE_COMP.match(o)
    return m.group(1).strip() if m else None


def _owner_of(row):
    """Read the owner string out of EITHER a status.json row dict or a bare owner string.

    WHY THIS EXISTS: both callers of owner_claims()/format_policy_lines() passed (key, owner-string)
    PAIRS, while derived_owner_conflicts() reads row.get("state") -- a string has no state column,
    so the promotion freeze silently reported 0 conflicts no matter what the ledger said.  A check
    that cannot see its own input is the same class of defect as a green zero from a dead parser.
    Passing the whole ["functions"] dict is now the correct call shape for BOTH checks; pairs still
    work for the owner-only checks."""
    return ((row.get("owner") if hasattr(row, "get") else row) or "")


def owner_claims(rows, oracle=None, markers=OWNER_MARKERS):
    """Split ledger owner strings against the oracle compiland set.

    rows: the status.json ["functions"] dict (preferred -- it is all the fields the policy checks
    need), or an iterable of (key, owner) pairs / owner strings.
    Returns (claims, prose, marked):
      claims -- owner ASSERTS a compiland (paren or bare ".cpp" shape, no disclaimer wording) that
                LR2.MAP does not name and that carries none of `markers`.  THIS is the count the
                policy warning reports.
      prose -- owner only MENTIONS a compiland inside disclaimer wording.  Reported separately,
               never folded into the count: "X.cpp span" names a place, not an owner.
      marked -- same shape but already carrying a marker (i.e. already handled).
    """
    o = oracle or get_oracle()
    comps = o.compilands()
    items = rows.items() if hasattr(rows, "items") else rows
    claims, prose, marked = [], [], []
    for key, row in items:
        owner = str(_owner_of(row))
        c = owner_compiland(owner)
        if not c or c in comps:
            continue
        if any(mk in owner for mk in markers):
            marked.append((key, owner, c))
        elif OWNER_DISCLAIM.search(owner):
            prose.append((key, owner, c))
        else:
            claims.append((key, owner, c))
    return claims, prose, marked


def owner_marker_warnings(rows, oracle=None, markers=OWNER_MARKERS):
    """The hard-gate failure set: owner rows that ASSERT a compiland the oracle does not name and
    carry none of OWNER_MARKERS.  Returns the list; it is EMPTY today and non-empty is a GATE FAIL.

    HISTORY (do not re-litigate it): this was a NON-BLOCKING warning while the baseline was 129 and
    then 86, because a gate that is always red gets ignored.  The count reached 0 on 2026-10-17 and
    ops_queue hk-promote-owner-attestation-gate promoted it to a hard failure, which is what stops
    NEW rows re-introducing unattested compiland claims.  The MENTION bucket is still NOT here --
    see owner_attestation_category() for why a mention is not a claim.
    """
    return owner_claims(rows, oracle, markers)[0]


# keep the old name working, it is referenced in packets
owner_unmarked_warnings = owner_marker_warnings


# ------------------------------------------------------------------ the attestation GATE
# Categories an `owner` string can fall into.  Exactly ONE per row, and only CLAIMS fail the gate.
#   claim    ASSERTS a compiland LR2.MAP does not name, carries no OWNER_MARKERS  -> HARD FAIL
#   marked   same assertion but already tagged [pc-only-name]/[repo-name]/[vendor] -> handled
#   prose    only MENTIONS a compiland inside disclaimer wording                   -> NOT a claim
#   attested asserts a compiland LR2.MAP DOES name                                -> the clean case
#   silent   asserts no compiland at all (pure prose / empty)                      -> out of scope
ATTEST_CATEGORIES = ("claim", "marked", "prose", "attested", "silent")


def owner_attestation_category(row, oracle=None, markers=OWNER_MARKERS, comps=None):
    """One owner string (or row dict) -> one ATTEST_CATEGORIES value.  The single source of truth
    both the gate and its selftest read, so the selftest cannot pass by testing a different rule
    than the one that actually gates."""
    o = str(_owner_of(row)).strip()
    if comps is None:
        comps = (oracle or get_oracle()).compilands()
    c = owner_compiland(o)
    if c is None:
        return "silent"
    if c in comps:
        return "attested"
    if any(mk in o for mk in markers):
        return "marked"
    if OWNER_DISCLAIM.search(o):
        return "prose"
    return "claim"


# The gate's OWN controls (rule (d) aimed at a GATE instead of a parser).  A green gate means
# nothing unless it is OBSERVABLELY capable of going red, and a green zero from a reader that
# cannot see presence is the retracted-107 failure shape.  Every row is synthetic -- these are
# never written to the ledger -- and each is pinned to the category the gate must put it in.
#
# The two that would catch the real failure modes:
#   FAB#claim-*  a DEAD owner_compiland()/regex returns None for everything -> every row reads
#                "silent" -> the fabricated claim is NOT flagged -> this control fails -> exit 2.
#   FAB#attest-* if the oracle compiland set is EMPTY or the MAP path is wrong, "Menu.cpp" stops
#                resolving and reads as a CLAIM -> this positive control fails -> exit 2.  That is
#                exactly the "broken parser reports a green zero" case the brief demands a guard
#                for, and it is why a known-attested owner must be re-checked on every run.
ATTEST_SELFTEST = (
    ("FAB#claim-paren",        "cGhostThing (NotARealCompiland99.cpp)", "claim",
     "the gate MUST be able to fail: asserts a compiland LR2.MAP does not name, unmarked"),
    ("FAB#claim-bare",         "NotARealCompiland99.cpp", "claim",
     "same, in the bare-`X.cpp` spelling -- this is the shape the 86 marked rows used"),
    ("FAB#attest-paren",       "cMenuManager (Menu.cpp)", "attested",
     "POSITIVE CONTROL: a known-attested owner must PASS (MAP:2463 Menu.cpp)"),
    ("FAB#attest-bare",        "Menu.cpp", "attested",
     "same attested compiland, bare spelling (t1140: the key reader dropped exactly these)"),
    ("FAB#mark-prefixed",      "[pc-only-name] NotARealCompiland99.cpp", "marked",
     "marker PREFIXED on a bare owner -- the convention baked into the ledger's 86 marked rows"),
    ("FAB#mark-before-paren",  "cGhostThing [repo-name] (NotARealCompiland99.cpp)", "marked",
     "marker BEFORE a trailing (X.cpp) -- the other legal placement"),
    ("FAB#mention-twin",       "src/x/Rendering.cpp (PC/DX8 backend twin of PS2 Rendering.cpp)",
     "prose",
     "a MENTION is not a claim: the 122 disclaimer rows must stay OUT of the gate or the gate "
     "becomes 122 permanent reds and gets ignored, which is the failure this promotion escaped"),
    ("FAB#mention-unattributed",
     "unattributed (boundary gap between Menu.cpp and NetworkControl.cpp)", "prose",
     "second real disclaimer spelling, so the exclusion cannot depend on one string matching"),
    ("FAB#silent-empty",       "", "silent",
     "an absent owner is out of scope for THIS gate (audit_owner_field counts it as EMPTY)"),
    ("FAB#silent-no-comp",     "TU NOT established, region unmapped", "silent",
     "prose that names no compiland is not an attestation claim either"),
    ("FAB#claim-derived-bracket",
     "[derived: nearest preceding row] cGhostThing (NotARealCompiland99.cpp)", "claim",
     "hk-fix-disclaim-bracket-blindspot: refusal wording must NOT excuse an ASSERTION.  If anyone "
     "'fixes' the recoverable over-count by putting the derived/bracket family into OWNER_DISCLAIM, "
     "these two rows flip to `prose`, this control goes RED and the run exits 2 -- that is a gate "
     "widening, not a fix.  The refusal is spelled BEFORE the paren because _PAREN_COMP is "
     "end-anchored: `Foo (X.cpp) [bracket...]` asserts nothing to owner_compiland() and reads "
     "`silent`, which is why all 27 ledger bracket rows are silent and none of them was ever red"),
    ("FAB#claim-bracket-idiom",
     "[bracket, NOT an attestation] cGhostThing (NotARealCompiland99.cpp)", "claim",
     "the same guard on the ledger's real bracket spelling, so the claim bucket cannot be closed by "
     "an exact-string special case either"),
)


def attestation_selftest(oracle=None, markers=OWNER_MARKERS):
    """(ok, lines, results) -- run the GATE on fabricated inputs BEFORE letting it report a verdict.

    Returns ok=False when any synthetic row lands in the wrong category, or when the LR2.MAP rule-(d)
    controls are not green (a gate whose oracle is broken must not print a green zero).  A caller
    that ignores this return is what turns the gate back into a decoration.
    """
    o = oracle or get_oracle()
    comps = o.compilands()
    res, lines = [], []
    for cid, owner, want, why in ATTEST_SELFTEST:
        got = owner_attestation_category(owner, o, markers, comps=comps)
        res.append((cid, owner, want, got, got == want, why))
    green, cres = run_controls(o, raise_on_failure=False)
    ncomp = len(comps)
    res.append(("FAB#oracle-loaded", "compilands=%d" % ncomp, ">0",
                ">0" if ncomp else "0", bool(ncomp) and green,
                "LR2.MAP must name compilands and the matcher controls must be green (rule (d))"))
    ok = all(r[4] for r in res)
    nfail = sum(1 for r in res if not r[4])
    lines.append("attestation selftest (fabricated inputs, never written to the ledger): "
                 "%d/%d behaved as required -- %s"
                 % (len(res) - nfail, len(res),
                    "the gate CAN fail and CAN pass" if ok else
                    "GATE NOT TRUSTWORTHY -- %d control(s) misbehaved" % nfail))
    for cid, owner, want, got, good, why in res:
        if not good:
            lines.append("    FAIL %-24s want=%-9s got=%-9s  %s" % (cid, want, got, why))
    return ok, lines, res


def policy_verdict(rows, oracle=None, markers=OWNER_MARKERS):
    """-> (lines, exit_code).  THE gate both policy callers must use; do not re-word it.

    0 = PASS, 1 = GATE FAIL (>=1 unmarked asserting owner row), 2 = the gate itself is not
    trustworthy (its fabricated controls or the LR2.MAP matcher controls are red) -- 2 outranks 1
    because a red control run makes the FAILURE COUNT meaningless too.
    """
    o = oracle or get_oracle()
    st_ok, st_lines, _res = attestation_selftest(o, markers)
    lines, n_unmarked, n_conflicts = format_policy_lines(rows, o, markers)
    lines = lines + st_lines
    if not st_ok:
        lines.append("GATE: NOT TRUSTWORTHY -- the owner-attestation gate failed its own fabricated "
                     "controls, so its PASS/FAIL count may not be used.  Exit 2.")
        return lines, 2
    if n_unmarked:
        lines.append("GATE: FAIL -- %d owner row(s) ASSERT a compiland LR2.MAP does not name with no "
                     "%s marker.  Exit 1.  Mark them (before a trailing (X.cpp), or PREFIXED on a "
                     "bare owner) or correct the owner; never widen the gate to the MENTION rows."
                     % (n_unmarked, "/".join(OWNER_MARKERS)))
        return lines, 1
    if n_conflicts:
        # The promotion freeze is REPORTED by this gate but is NOT in its exit code: the item that
        # promoted the marker check (hk-promote-owner-attestation-gate) covers the unmarked-ASSERT
        # case only.  A non-zero freeze is still a red the coordinator must read -- it used to be
        # structurally unable to appear at all, because both callers passed owner-string pairs and
        # the check reads row["state"].
        lines.append("NOTE: %d promotion conflict(s) above are REPORTED, not exit-coded here -- "
                     "promoting the freeze to a hard failure is a separate decision." % n_conflicts)
    _claims, prose, marked = owner_claims(rows, o, markers)
    lines.append("GATE: PASS -- 0 unmarked asserting owner rows, %d MENTION rows excluded by design "
                 "(a mention is not a claim), %d already marked, %d promotion conflict(s), and the "
                 "fabricated controls above prove this gate CAN fail.  Exit 0."
                 % (len(prose), len(marked), n_conflicts))
    return lines, 0


def derived_owner_conflicts(rows, states=PROMOTION_STATES):
    """Rows whose owner is DERIVED evidence ([derived: nearest preceding row] / bracketed
    neighbourhood) yet which claim a PROMOTED state.  Must be empty -- promotion freeze."""
    items = rows.items() if hasattr(rows, "items") else rows
    out_list = []
    for key, row in items:
        owner = str(_owner_of(row))
        if not DERIVED_RE.search(owner):
            continue
        state = (row.get("state") if hasattr(row, "get") else "") or ""
        if state in states:
            out_list.append((key, state, owner.strip()[:90]))
    return out_list


def _counter(it):
    return collections.Counter(it)


def format_policy_lines(rows, oracle=None, markers=OWNER_MARKERS):
    """The policy counts, pre-worded so no caller can re-invent a weaker (or accidentally
    over-broad) version.  Returns (lines, n_unmarked, n_promotion_conflicts).

    HARD GATE since 2026-10-17: the unmarked-ASSERT bucket is a failure, not a warning.  The
    MENTION bucket is printed as an EXPLICIT NON-COUNT so nobody "helpfully" folds it in -- 122
    permanent reds is how a gate gets ignored, and a mention is not a claim.  Call the exit code
    through policy_verdict(), which also runs the gate's own fabricated controls."""
    o = oracle or get_oracle()
    unmarked, prose, marked = owner_claims(rows, o, markers)
    conflicts = derived_owner_conflicts(rows)
    lines = [""]
    if unmarked:
        lines.append("GATE FAIL (HARD): %d owner row(s) ASSERT a compiland LR2.MAP does not name "
                     "and carry none of %s" % (len(unmarked), "/".join(markers)))
        lines.append("  distinct compilands: %d -- the count was driven 129 -> 86 -> 0, so a "
                     "non-zero count is now a REGRESSION, not a backlog"
                     % len({c for _k, _o, c in unmarked}))
        for c, n in sorted(_counter(strip_owner_markers(c) for _k, _o, c in unmarked).most_common(8)):
            lines.append("    %3d rows  %s" % (n, c))
        for key, owner, c in unmarked[:10]:
            lines.append("    e.g. %s  %s" % (key, owner[:86]))
    else:
        lines.append("owner attestation: every owner compiland resolves to the oracle or carries a "
                     "%s marker (0 unmarked asserts)" % "/".join(markers))
    lines.append("  plus %d row(s) only MENTION a compiland in disclaimer prose -- NOT CLAIMS, "
                 "EXCLUDED FROM THE GATE BY DESIGN (putting them in would restore %d permanent "
                 "reds and the gate would get ignored)" % (len(prose), len(prose)))
    if marked:
        lines.append("  %d row(s) already carry a marker" % len(marked))
    lines.append("promotion freeze (derived/bracket owner vs DONE): %d conflict(s)%s"
                 % (len(conflicts), "" if not conflicts else "  <== MUST be 0"))
    for key, state, owner in conflicts[:10]:
        lines.append("    %s  %-13s %s" % (key, state, owner))
    return lines, len(unmarked), len(conflicts)


# ---------------------------------------------------------------- module cache
_ORACLES = {}


def get_oracle(path=None):
    """One parsed oracle per path per process -- parsing is pure text and costs ~0.4 s."""
    key = path or MAP_PATH
    if key not in _ORACLES:
        _ORACLES[key] = MapOracle(key)
    return _ORACLES[key]

# ---------------------------------------------------------------- selftest / CLI
class _SabotagedOracle(MapOracle):
    """Parser with rule (b) removed, used ONLY by selftest to prove rule (d) fires."""

    def class_exists(self, cls):
        return False


def _greedy_class(sym):
    """What a hand-rolled matcher does: capture the class greedily.  Kept here so the selftest can
    show the wrong answer, not just assert the right one."""
    m = re.match(r"^([A-Za-z_][A-Za-z0-9_$]*)__(\d+)([A-Za-z_][A-Za-z0-9_$]*)", sym)
    return m.group(3) if m else None


def selftest(argv=None):
    o = get_oracle()
    ok_all = True

    def emit(line=""):
        sys.stdout.buffer.write((line + "\n").encode("utf-8", "replace"))

    emit("map_oracle selftest -- the four rules, each against a quoted LR2.MAP line")
    emit("counts: " + ", ".join("%s=%s" % kv for kv in sorted(o.stats().items())))
    emit()
    emit("=== rule (d) CONTROLS (positive = oracle demonstrably contains it; negative = fake) ===")
    green, res = run_controls(o, raise_on_failure=False)
    for r in res:
        emit("  %-8s %-26s %-4s %s" % (r["kind"], r["id"], "OK" if r["ok"] else "FAIL",
                                       r["detail"]))
        ok_all = ok_all and r["ok"]
    emit("  -> controls %s" % ("ALL GREEN" if green else "FAILED"))
    ok_all = ok_all and green

    emit()
    emit("=== rule (b) REGRESSION: the artifact that produced the retracted 107 ===")
    sym = "SetAxis__12cControlDataFif"
    d = decode_mangled(sym)
    emit("  MAP:1570  %s" % sym)
    emit("    correct length-prefix decode : class=%s method=%s args=%s" % (d.cls, d.meth, d.args))
    emit("    greedy capture (the bug)     : class=%s   <-- scores ZERO against the oracle"
         % _greedy_class(sym))
    emit("    class_exists(cControlData)      = %s" % o.class_exists("cControlData"))
    emit("    class_exists(%s) = %s" % (_greedy_class(sym), o.class_exists(_greedy_class(sym))))
    ok_all = ok_all and d.cls == "cControlData" and o.class_exists("cControlData") \
        and not o.class_exists(_greedy_class(sym))

    emit()
    emit("=== rule (c) REGRESSION: why a (func,multidef) line cannot own a TU ===")
    for ln, txt in o.lines_for(sym)[:11]:
        emit("    MAP:%-6s %s" % (ln, txt))
    emit("    tu_of()       = %s   <- ownership power: NONE (multidef)" % (sorted(o.tu_of(sym)),))
    emit("    inlined_in()  = %d compilands list a copy (a USE list)" % len(o.inlined_in(sym)))
    g = decode_mangled("Shutdown__17cExplosionManagerFv")
    emit("    contrast MAP:3042 (func,global) %s.%s -> tu_of = %s"
         % (g.cls, g.meth, sorted(o.tu_of("Shutdown__17cExplosionManagerFv"))))
    ok_all = ok_all and not o.tu_of(sym) and len(o.inlined_in(sym)) >= 8 \
        and o.tu_of("Shutdown__17cExplosionManagerFv") == frozenset(["Explosion Manager.cpp"])

    emit()
    emit("=== rule (a): the depth marker is not part of the symbol ===")
    emit("    %r -> %r" % ("          9] GetvizMaxIndices__12cApplicationCFv",
                           strip_depth("          9] GetvizMaxIndices__12cApplicationCFv")))
    ok_all = ok_all and o.symbol_exists("GetvizMaxIndices__12cApplicationCFv")

    emit()
    emit("=== rule (d) proves itself: a parser with rule (b) removed MUST fail loudly ===")
    try:
        run_controls(_SabotagedOracle(), raise_on_failure=True)
        emit("    FAIL: sabotaged parser passed the controls -- the guard is decorative")
        ok_all = False
    except ControlFailure as exc:
        emit("    OK: ControlFailure raised as designed:")
        emit("        %s" % str(exc)[:180])

    emit()
    emit("=== zero-guard: a reported zero costs a control run ===")
    guard_zero(0, "class index", oracle=o)
    emit("    guard_zero(0) passed because the controls are green")
    try:
        guard_zero(0, "class index", oracle=_SabotagedOracle())
        emit("    FAIL: guard let a zero through from a broken parser")
        ok_all = False
    except ControlFailure:
        emit("    OK: guard_zero(0) refuses to bless a zero from a broken parser")

    emit()
    emit("=== the POLICY GATE proves it can fail (same rule, aimed at a gate not a parser) ===")
    g_ok, g_lines, g_res = attestation_selftest(o)
    for ln in g_lines:
        emit(ln)
    for cid, owner, want, got, good, why in g_res:
        emit("    %-8s %-24s want=%-9s got=%-9s" % ("OK" if good else "FAIL", cid, want, got))
    ok_all = ok_all and g_ok
    # sabotage: a parser that resolves NOTHING (dead owner_compiland) must turn the gate red,
    # and a parser that resolves EVERYTHING (empty oracle) must turn the positive control red.
    class _DeadOracle(type(o)):
        def compilands(self):
            return frozenset()
    try:
        s_ok, _sl, _sr = attestation_selftest(_DeadOracle(MAP_PATH))
        emit("    %s: a dead compiland set must NOT be able to produce a green gate"
             % ("OK" if not s_ok else "FAIL -- the gate went green on a dead oracle"))
        ok_all = ok_all and not s_ok
    except Exception as exc:
        emit("    OK: a dead compiland set raised instead of reporting green (%s)"
             % type(exc).__name__)

    emit()
    emit("SELFTEST: %s" % ("PASS" if ok_all else "FAIL"))
    return 0 if ok_all else 1


def policy(argv=None):
    """THE owner-attestation gate, over a ledger.  READ-ONLY: it reads and prints, writes nothing.

    Exit codes (this is a GATE -- it was a printout until 2026-10-17):
      0  PASS   -- 0 owner rows assert an unattested compiland, and the gate's own fabricated
                   controls behaved, so the zero is a real zero.
      1  FAIL   -- at least one owner row ASSERTS a compiland LR2.MAP does not name and carries
                   none of OWNER_MARKERS.  Fix the row; do not widen the gate.
      2  BROKEN -- the gate's fabricated controls or the LR2.MAP matcher controls are red, so
                   NEITHER verdict can be trusted.  This outranks 1 on purpose.

    Pass a ledger path to run it against a COPY (that is how the fabricated-failure proof is
    demonstrated without touching docs/evidence/_audit/status.json).
    """
    import json
    ledger = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")
    for a in (argv or []):
        if a.endswith(".json"):
            ledger = a
    st = json.loads(open(ledger, "rb").read().decode("latin-1"))["functions"]
    lines, code = policy_verdict(st, get_oracle())
    lines.append("  ledger: %s  (%d rows)" % (ledger, len(st)))
    sys.stdout.buffer.write(("\n".join(lines) + "\n").encode("utf-8", "replace"))
    return code


def main(argv=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    cmd = argv[0] if argv else "stats"
    o = get_oracle()
    if cmd == "selftest":
        return selftest(argv[1:])
    if cmd == "policy":
        return policy(argv[1:])
    if cmd == "stats":
        run_controls(o)
        for k, v in sorted(o.stats().items()):
            print("%-36s %s" % (k, v))
        return 0
    if cmd == "controls":
        green, res = run_controls(o, raise_on_failure=False)
        for r in res:
            print("  %-8s %-26s %-4s %s" % (r["kind"], r["id"], "OK" if r["ok"] else "FAIL",
                                            r["detail"]))
        return 0 if green else 1
    if cmd in ("sym", "tu", "class"):
        if len(argv) < 2:
            print("usage: map_oracle.py %s <name>" % cmd)
            return 2
        arg = argv[1]
        if cmd == "sym":
            print("decode  : %r" % (decode_mangled(arg),))
            print("exists  : %s" % o.symbol_exists(arg))
            for ln, txt in o.lines_for(arg)[:20]:
                print("  MAP:%-6s %s" % (ln, txt))
            return 0
        if cmd == "tu":
            guard_zero(len(o.tu_of(arg)), "tu_of", oracle=o)
            print("tu_of      : %s" % sorted(o.tu_of(arg)))
            print("inlined_in : %s" % sorted(o.inlined_in(arg))[:400])
            print("scope      : %s" % sorted(o.scope_of(arg)))
            return 0
        guard_zero(len(o.methods_of(arg)), "methods_of", oracle=o)
        print("class %s exists=%s, %d method symbol(s)"
              % (arg, o.class_exists(arg), len(o.methods_of(arg))))
        for m in sorted(o.methods_of(arg))[:80]:
            print("   ", m)
        return 0
    print("usage: map_oracle.py [selftest|controls|stats|policy|sym <m>|tu <m>|class <C>]")
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
