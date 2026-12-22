"""variant_search.py - score source VARIANTS of one function, or hill-climb behaviour-preserving mutations.

Ported 2026-11-30 from the Rayman 2 toolset (D:\\tools\\dllmatch\\vt.py + vscore.py, D:\\tools\\exe_idiff.py,
exe_parenknob.py, exe_permute.py), re-based on LR2's strict matcher: every variant is scored by
tools/match_function_2.py --json (strict skeleton + byte layer + reloc-field verify) against the OG slice,
so a score of 0 means match_function_2 PASS, nothing weaker.

    score = changed_insns (sum of the DIFF COMPOSITION buckets) + byte-layer mismatches
            (+1000 when the variant does not compile / the label vanished)

The source file is NEVER written. Each variant is compiled from a scratch COPY of the whole TU (the rest of
the TU stays, so the compiler context is the real one) with `--inc <source dir>` so "" includes resolve.
Parallel slots get their own LR2_AGENT, i.e. their own match_function_2 build dir.

MODES
  --variants FILE   blocks headed `//==== <label>`, each a FULL definition of the function; each replaces
                    the definition and is scored ("current" = the source as it is). --show LABEL prints
                    that variant's match_function_2 report.
  --permute         greedy hill-climb over single mutations (each one keeps behaviour; lever ids as in the
                    Rayman lever table):
                      paren  wrap one operand in redundant (...)              x87 tie-break knob
                      decl   swap two adjacent local declarations             decl-order
                      cmp    a == b -> b == a  (also !=)                       first-use
                      rel    a < b  -> b > a   (also <=, >, >=)                first-use
                      comm   a + b  -> b + a,  a * b -> b * a                  x87-order
                      zero   !x <-> x == 0 in conditions                       first-use
                    Each round scores every mutation of the current best (or --sample N of them) and keeps
                    the best STRICT improvement. The winner is written to --out (default: next to the
                    matcher cache) and printed as a unified diff -- apply it by hand, then re-run
                    match_function_2 / the gate as usual.
  --list            print the mutations of the current definition and exit.

Mutations are textual; rules that keep them behaviour-preserving (side-effect-free, bounded operands)
are the Rayman ones. Floating-point `comm` is NOT bit-exact-safe in general (x87 is, for two operands of
+/* -- commutative and IEEE-exact; reassociation is never generated). Review the winning diff before
applying: the matcher proves bytes, not intent.

  python tools/variant_search.py --pc 0x4a3f30 --permute [--families paren,cmp] [--rounds 4] [-j 4]
  python tools/variant_search.py --src F --func LABEL --og-va 0x.. --og-size 0x.. --variants V.txt
--pc fills src/backend/flags/size from the index and finds the label (single obj function whose
qualified name matches the source annotation); --func overrides the label, --def-line the definition.
Exit: 0 when the best score is 0, 1 otherwise, 2 usage/compile error.
"""
from __future__ import annotations

import argparse
import difflib
import json
import os
import random
import re
import shutil
import sqlite3
import subprocess
import sys
import tempfile
import threading
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DB = os.path.join(ROOT, "docs", "evidence", "_db", "lr2.sqlite")
MF2 = os.path.join(HERE, "match_function_2.py")
WORK = os.path.join(tempfile.gettempdir(), "lr2_match", "variant_search")
FAIL_SCORE = 1000


# ------------------------------------------------------------------ locating the definition

OPERATORS = {"4": "=", "8": "==", "9": "!=", "A": "[]", "D": "*", "G": "-", "H": "+", "K": "/", "R": "()",
             "X": "*=", "Y": "+=", "Z": "-=", "_0": "/="}


def demangle_simple(label: str):
    """(class or None, name) of an MSVC label: ?F@C@@..., ?F@@..., ??0C@@ (ctor), ??1C@@ (dtor), ??XC@@ (operator)."""
    m = re.match(r"\?\?(_0|[489ADGHKRXYZ])(\w*)@@", label)
    if m:
        return m.group(2) or None, "operator" + OPERATORS[m.group(1)]
    m = re.match(r"\?\?([01])(\w+)@", label)
    if m:
        return m.group(2), (m.group(2) if m.group(1) == "0" else "~" + m.group(2))
    m = re.match(r"\?(\w+)@(\w+)@@", label)
    if m:
        return m.group(2), m.group(1)
    m = re.match(r"\?(\w+)@@", label)
    if m:
        return None, m.group(1)
    return None, label.lstrip("_").split("@")[0]


def skip_ws_comments(t: str, i: int) -> int:
    while i < len(t):
        if t.startswith("//", i):
            i = t.find("\n", i)
            i = len(t) if i < 0 else i
        elif t.startswith("/*", i):
            i = t.find("*/", i)
            i = len(t) if i < 0 else i + 2
        elif t[i].isspace():
            i += 1
        else:
            break
    return i


def match_brace(t: str, i: int) -> int:
    """t[i] == '{' -> index just past its matching '}' (strings, chars and comments skipped)."""
    depth = 0
    while i < len(t):
        c = t[i]
        if t.startswith("//", i):
            i = t.find("\n", i)
            if i < 0:
                return -1
            continue
        if t.startswith("/*", i):
            i = t.find("*/", i) + 2
            continue
        if c in "\"'":
            j = i + 1
            while j < len(t) and t[j] != c:
                j += 2 if t[j] == "\\" else 1
            i = j + 1
            continue
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1
    return -1


def own_block(text: str, start: int) -> str:
    """The definition's OWN annotation + header: back to the previous top-level `}` / `;` line (the end of
    the preceding definition or declaration, at most 2500 chars), forward to its opening `{`."""
    lo = max(0, start - 2500)
    prev = max(text.rfind("\n}", lo, start), text.rfind(";\n", lo, start))
    if prev >= 0:
        # a `;` inside the comment block itself must not cut it: only accept a `;` line that is code
        line = text[text.rfind("\n", 0, prev) + 1:prev + 1].lstrip()
        if text[prev] == "\n" or not line.startswith(("//", "/*", "*")):
            lo = prev + 1
    return text[lo:text.find("{", start) + 1]


def _msvc_type(s: str, i: int) -> int:
    """Index past one MSVC-mangled type starting at s[i] (subset: builtins, pointers/refs, UDTs, enums,
    back-references). Raises ValueError on anything else."""
    c = s[i]
    if c in "CDEFGHIJKMNOX" or c.isdigit():
        return i + 1
    if c == "_":
        return i + 2
    if c in "PQRSA":                              # pointer / reference + cv qualifier + pointee
        return _msvc_type(s, i + 2)
    if c in "UVT":                                # struct / class / union NAME@@
        j = s.index("@@", i)
        return j + 2
    if c == "W":                                  # enum: W4NAME@@
        return s.index("@@", i) + 2
    raise ValueError(s[i:])


_BUILTIN = {"C": "char", "D": "char", "E": "char", "F": "short", "G": "short", "H": "int", "I": "int",
            "J": "long", "K": "long", "M": "float", "N": "double", "_N": "bool"}


def msvc_param_names(label: str):
    """Per declared parameter, the word that must appear in its source text (builtin keyword or UDT name),
    or None when the mangling is outside the decoded subset. Back-references resolve to earlier params."""
    m = re.match(r"\?\?[01]\w+@@Q[A-Z]E@?(.*)$|\?\w+@\w+@@[A-Z][A-Z]E(.*)$|\?\w+@@[YZ]A(.*)$", label)
    if not m:
        return None
    rest = next(g for g in m.groups() if g is not None)
    try:
        i = 0 if label.startswith("??") else _msvc_type(rest, 0)
        if rest[i:].startswith("XZ") or rest[i:] == "Z":
            return []
        names, seen = [], []
        while i < len(rest) and rest[i] not in "@Z":
            j = _msvc_type(rest, i)
            t = rest[i:j]
            core = t.lstrip("PQRSA")                 # drop pointer/ref + its cv letter
            if t[:1] in "PQRSA":
                core = t[2:]
            if t.isdigit():
                names.append(seen[int(t)] if int(t) < len(seen) else None)
            else:
                if core[:1] in "UVT" or core[:1] == "W":
                    nm = re.match(r"W?\d?[UVT]?(\w+?)@", core)
                    names.append(nm.group(1) if nm else None)
                else:
                    names.append(_BUILTIN.get(core) or _BUILTIN.get(core[:2]))
                if len(t) > 1:
                    seen.append(names[-1])
            i = j
        return names
    except (ValueError, IndexError):
        return None


def _decl_param_texts(text: str, paren: int) -> list:
    j, depth, cur, out = paren, 0, "", []
    while j < len(text):
        ch = text[j]
        if ch == "(":
            depth += 1
            if depth == 1:
                j += 1
                continue
        elif ch == ")":
            depth -= 1
            if depth == 0:
                break
        if depth == 1 and ch == ",":
            out.append(cur)
            cur = ""
        else:
            cur += ch
        j += 1
    if cur.strip() not in ("", "void"):
        out.append(cur)
    return out


def params_match(text: str, paren: int, label: str) -> bool:
    names = msvc_param_names(label)
    decl = _decl_param_texts(text, paren)
    if names is None:
        return True                                # undecodable mangling: no evidence either way
    if len(names) != len(decl):
        return False
    return all(n is None or re.search(r"\b%s\b" % re.escape(n), d) for n, d in zip(names, decl))


def msvc_param_count(label: str):
    """Number of declared parameters of a mangled member/free function, or None if not decodable."""
    m = re.match(r"\?\?[01]\w+@@Q[A-Z]E@?(.*)$|\?\w+@\w+@@Q[A-Z]E(.*)$|\?\w+@\w+@@[A-Z][A-Z]E(.*)$|\?\w+@@[YZ]A(.*)$",
                 label)
    if not m:
        return None
    rest = next(g for g in m.groups() if g is not None)
    try:
        i = 0
        if not label.startswith("??"):            # ctors/dtors have no return type
            i = _msvc_type(rest, 0)
        if rest[i:].startswith("XZ") or rest[i:] == "Z":
            return 0
        n = 0
        while i < len(rest) and rest[i] not in "@Z":
            i = _msvc_type(rest, i)
            n += 1
        return n
    except (ValueError, IndexError):
        return None


def _decl_param_count(text: str, paren: int) -> int:
    j, depth, commas, body = paren, 0, 0, ""
    while j < len(text):
        ch = text[j]
        depth += ch == "("
        depth -= ch == ")"
        if depth == 1 and ch == ",":
            commas += 1
        if depth >= 1 and not (depth == 1 and ch == "("):
            body += ch
        j += 1
        if depth == 0:
            break
    body = body.rstrip(")").strip()
    return 0 if body in ("", "void") else commas + 1


def find_definition(text: str, label: str, def_line: int | None = None, og_va: int | None = None):
    """(start, end) of the function definition: line start of its header .. past its closing brace."""
    if def_line:
        start = sum(len(l) for l in text.splitlines(True)[:def_line - 1])
        hdr = text.index("(", start)
    else:
        cls, name = demangle_simple(label)
        hits = _def_hits(text, (re.escape(cls) + r"\s*::\s*" if cls else r"(?<![\w:~])") + re.escape(name))
        if not hits and cls:
            # an in-class (inline) member definition: `void SetB(int a, int b) { ... }` inside struct cls
            hits = [h for h in _def_hits(text, r"(?<![\w:~])" + re.escape(name))
                    if re.search(r"\b(?:struct|class)\s+" + re.escape(cls) + r"\b[^;]*\{", text[:h[0]])]
        npar = msvc_param_count(label)
        if len(hits) > 1 and npar is not None:
            hits = [h for h in hits if _decl_param_count(text, h[1]) == npar] or hits
        if len(hits) > 1:                          # same arity: match parameter TYPES from the mangling
            hits = [h for h in hits if params_match(text, h[1], label)] or hits
        if len(hits) > 1 and re.search(r"@XZ$|@@[A-Z]+XZ$|@QAE@XZ$", label):
            # MSVC `...XZ`: an empty parameter list -> keep the `()` / `(void)` overload
            hits = [h for h in hits if re.match(r"\(\s*(void)?\s*\)", text[h[1]:])] or hits
        if len(hits) > 1 and og_va:
            pcpat = re.compile(r"(?:0x|FUN_)0*%x\b" % og_va, re.I)
            near = [h for h in hits if pcpat.search(own_block(text, h[0]))]
            hits = near or hits
        if len(hits) != 1:
            raise SystemExit(f"definition of {label} found {len(hits)}x in the source "
                             "(overload / macro?) -- pass --def-line N")
        start, hdr = hits[0]
    k = text.index("{", hdr)
    end = match_brace(text, k)
    if end < 0:
        raise SystemExit("unbalanced braces after the definition header")
    return start, end


def _def_hits(text: str, q: str):
    """[(line start, index of '(')] of every DEFINITION of the name pattern `q`."""
    hits = []
    # the name may follow a `{` on the same line (one-line inline member inside a struct body)
    for m in re.finditer(r"^(?![ \t]*(?://|/\*|\*|#))[^\n;]*?\b" + q + r"\s*\(", text, re.M):
        # a definition: balanced (...) then optional const / initializer list, then '{'
        j, depth = m.end() - 1, 0
        while j < len(text):
            depth += text[j] == "("
            depth -= text[j] == ")"
            j += 1
            if depth == 0:
                break
        k = skip_ws_comments(text, j)
        if text.startswith("const", k):
            k = skip_ws_comments(text, k + 5)
        if k < len(text) and text[k] in "{:":
            hits.append((m.start(), m.end() - 1))
    return hits


# ------------------------------------------------------------------ scoring

class Slot:
    """One scratch copy of the TU + its own matcher build dir."""

    def __init__(self, k: int, cfg: dict):
        self.cfg = cfg
        self.dir = os.path.join(WORK, f"slot{os.getpid()}_{k}")
        os.makedirs(self.dir, exist_ok=True)
        self.dst = os.path.join(self.dir, os.path.basename(cfg["src"]))
        self.env = dict(os.environ, LR2_AGENT=f"vs{os.getpid()}_{k}")

    def run(self, text: str, as_json: bool = True):
        with open(self.dst, "w", encoding="latin-1", newline="") as f:
            f.write(text)
        c = self.cfg
        cmd = [sys.executable, MF2, "--src", self.dst, "--func", c["func"], "--og-va", c["og_va"],
               "--og-size", c["og_size"], "--backend", c["backend"], "--flags", c["flags"],
               "--inc", os.path.dirname(os.path.abspath(c["src"]))] + sum((["--inc", i] for i in c.get("inc", [])), []) + [
               "--match-file", os.path.join(self.dir, "none.match")] + (["--json"] if as_json else [])
        return subprocess.run(cmd, capture_output=True, text=True, env=self.env, cwd=ROOT)

    def score(self, text: str):
        r = self.run(text)
        try:
            d = json.loads(r.stdout)
        except ValueError:
            return FAIL_SCORE, (r.stdout + r.stderr).strip().splitlines()[-1:] or ["no output"]
        s = d["counts"]["changed_insns"] + len(d.get("byte_mismatches") or [])
        if d.get("pass"):
            s = 0
        elif s == 0:
            s = 1          # not PASS for a reason outside the diff (e.g. reloc FAIL): never report 0
        return s, d

    def close(self):
        shutil.rmtree(self.dir, ignore_errors=True)


# ------------------------------------------------------------------ mutations (Rayman exe_permute port)

OPND = r"(?:[A-Za-z_]\w*(?:\s*(?:->|\.)\s*\w+|\s*\[[^\[\]\n()]*\])*|\d+(?:\.\d*)?[fFlLuU]*)"
LEFT_OK = r"(?:[(,=?:]|\breturn|&&|\|\||\[)\s*$"
RIGHT_OK = r"^\s*(?:[),;?:\]]|&&|\|\|)"
ATOM = re.compile(r"(?<![\w.>:])[A-Za-z_]\w*(?:\s*(?:->|\.)\s*\w+|\s*\[[^\[\]\n]*\])*")
KEYWORDS = {"if", "else", "for", "while", "do", "return", "switch", "case", "break", "continue", "goto",
            "sizeof", "unsigned", "signed", "int", "long", "short", "char", "float", "double", "void",
            "struct", "union", "const", "volatile", "register", "static", "default", "typedef", "enum",
            "this", "new", "delete", "class", "bool", "true", "false", "inline", "operator", "template"}
DECL = re.compile(r"^[ \t]+(?:(?:unsigned|signed|const|struct|register)\s+)*[A-Za-z_][\w:]*[\s*&]+[A-Za-z_]\w*"
                  r"(?:\s*\[[^\]]*\])?(?:\s*=\s*[^;()]*)?\s*;[ \t]*(?://[^\n]*)?\n", re.M)
MIRROR = {"<": ">", ">": "<", "<=": ">=", ">=": "<="}


def code_mask(defn: str) -> list[bool]:
    """True for characters inside comments / string or char literals (never mutated)."""
    m, i = [False] * len(defn), 0
    while i < len(defn):
        if defn.startswith("//", i):
            j = defn.find("\n", i)
            j = len(defn) if j < 0 else j
        elif defn.startswith("/*", i):
            j = defn.find("*/", i)
            j = len(defn) if j < 0 else j + 2
        elif defn[i] in "\"'":
            j = i + 1
            while j < len(defn) and defn[j] != defn[i]:
                j += 2 if defn[j] == "\\" else 1
            j += 1
        else:
            i += 1
            continue
        for k in range(i, min(j, len(defn))):
            m[k] = True
        i = j
    return m


def _ok(mask, s, e):
    return not any(mask[s:e])


def _bounded(defn, s, e):
    return re.search(LEFT_OK, defn[max(0, s - 12):s]) and re.search(RIGHT_OK, defn[e:e + 4])


def mut_paren(defn, body, mask):
    for mm in ATOM.finditer(defn, body):
        w = mm.group(0)
        if w.split()[0].rstrip("[") in KEYWORDS or not _ok(mask, mm.start(), mm.end()):
            continue
        if defn[mm.end():mm.end() + 2].lstrip().startswith(("(", "::")) or defn[mm.end():mm.end() + 1] == ":":
            continue   # callee / qualifier / label
        pre = defn[max(0, mm.start() - 16):mm.start()]
        if re.search(r"(\b[A-Za-z_]\w*|\*|&)\s*$", pre) and \
                not re.search(r"(return|case|[=(,+\-/&|<>!?:~*\[])\s*\**\s*$", pre):
            continue   # declaration: a type name precedes the atom
        yield "paren " + w[:40], defn[:mm.start()] + "(" + w + ")" + defn[mm.end():]


def mut_decl(defn, body, mask):
    ms = [m for m in DECL.finditer(defn, body) if _ok(mask, m.start(), m.start() + 1)]
    for a, b in zip(ms, ms[1:]):
        if a.end() == b.start() and not re.match(r"\s*(return|delete|goto)\b", a.group(0)):
            yield ("decl swap %s / %s" % (a.group(0).strip()[:30], b.group(0).strip()[:30]),
                   defn[:a.start()] + b.group(0) + a.group(0) + defn[b.end():])


def _binary(defn, body, mask, ops, tag):
    pat = re.compile(r"(%s)\s*(%s)\s*(%s)" % (OPND, ops, OPND))
    for m in pat.finditer(defn, body):
        if m.group(1) in ("return", "case", "delete") or not _bounded(defn, m.start(), m.end()) \
                or not _ok(mask, m.start(), m.end()):
            continue
        yield "%s %s" % (tag, m.group(0)[:40]), defn[:m.start()] + "%s %s %s" % (
            m.group(3), m.group(2), m.group(1)) + defn[m.end():]


def mut_cmp(defn, body, mask):
    yield from _binary(defn, body, mask, r"==|!=", "cmp")


def mut_comm(defn, body, mask):
    yield from _binary(defn, body, mask, r"\+(?![+=])|\*(?!=)", "comm")


def mut_rel(defn, body, mask):
    pat = re.compile(r"(%s)\s*(<=|>=|<(?![<=])|>(?![>=]))\s*(%s)" % (OPND, OPND))
    for m in pat.finditer(defn, body):
        if m.group(1) in ("return", "case") or not _bounded(defn, m.start(), m.end()) \
                or not _ok(mask, m.start(), m.end()):
            continue
        if defn[max(0, m.start() - 1):m.start()] in "-<>" or defn[m.end():m.end() + 1] in "-<>=":
            continue
        yield "rel %s" % m.group(0)[:40], defn[:m.start()] + "%s %s %s" % (
            m.group(3), MIRROR[m.group(2)], m.group(1)) + defn[m.end():]


def mut_zero(defn, body, mask):
    for m in re.finditer(r"(?<![!=<>])!\s*(%s)(?=\s*(?:\)|&&|\|\|))" % OPND, defn[body:]):
        s, e = body + m.start(), body + m.end()
        if _ok(mask, s, e):
            yield "zero !%s" % m.group(1)[:30], defn[:s] + "%s == 0" % m.group(1) + defn[e:]
    for m in re.finditer(r"(%s)\s*==\s*0(?![\w.x])(?=\s*(?:\)|&&|\|\|))" % OPND, defn[body:]):
        s, e = body + m.start(), body + m.end()
        if _bounded(defn, s, e) and _ok(mask, s, e):
            yield "zero %s == 0" % m.group(1)[:30], defn[:s] + "!" + m.group(1) + defn[e:]


FAMILIES = dict(paren=mut_paren, decl=mut_decl, cmp=mut_cmp, rel=mut_rel, comm=mut_comm, zero=mut_zero)


def mutations(defn, fams):
    body = defn.index("{") + 1
    mask = code_mask(defn)
    seen = set()
    for f in fams:
        for lab, d in FAMILIES[f](defn, body, mask):
            if d != defn and d not in seen:
                seen.add(d)
                yield f, lab, d


# ------------------------------------------------------------------ main

def read_variants(path):
    blocks, label = [], None
    for line in open(path, encoding="latin-1").read().splitlines(True):
        m = re.match(r"^//====\s*(\S+)", line)
        if m:
            label = m.group(1)
            blocks.append([label, ""])
        elif label:
            blocks[-1][1] += line
    return [(k, v.strip("\n") + "\n") for k, v in blocks]


def config_from_db(pc: int) -> dict:
    con = sqlite3.connect(f"file:{DB}?mode=ro", uri=True)
    r = con.execute("select src, size, backend, flags from fn where pc=?", (pc,)).fetchone()
    con.close()
    if not r or not r[0]:
        raise SystemExit(f"no ledger row with a src at 0x{pc:x}")
    sys.path.insert(0, HERE)
    import verify_tu as VT
    import match_function_2 as M
    return dict(src=r[0].replace("/", os.sep), og_va=f"0x{pc:x}", og_size=f"0x{r[1]:x}",
                backend=VT.clean_backend(r[2]) or "sp5", flags=VT.clean_flags(r[3]) or M.DEFAULT_FLAGS)


def stored_label(pc: int) -> str | None:
    """A label already resolved for this row: fn_field obj_label, else near_batch's measured label."""
    con = sqlite3.connect(f"file:{DB}?mode=ro", uri=True)
    r = con.execute("select x.json from fn f join fn_field x on x.key = f.key "
                    "where f.pc = ? and x.field = 'obj_label'", (pc,)).fetchone()
    con.close()
    if r and r[0]:
        try:
            v = json.loads(r[0])
        except ValueError:
            v = r[0]
        if isinstance(v, str) and v:
            return v
    p = os.path.join(ROOT, "scratch", "baseline", "near_batch_results.json")
    if os.path.exists(p):
        for rec in json.load(open(p, encoding="utf-8")):
            if rec.get("label") and int(rec.get("pc", "0"), 16) == pc:
                return rec["label"]
    return None


def label_fits_source(cfg: dict, label: str) -> bool:
    """A stored label is trusted only if its definition is annotated with THIS row's OG address
    (near_batch pinned some overloads to the wrong definition, e.g. 0x4fb4f0)."""
    text = open(cfg["src"], encoding="latin-1", newline="").read()
    pc = int(cfg["og_va"], 16)
    try:
        s, _e = find_definition(text, label, None, pc)
    except SystemExit:
        return False
    return bool(re.search(r"(?:0x|FUN_)0*%x\b" % pc, own_block(text, s), re.I))


def label_contradicted(cfg: dict, label: str) -> bool:
    """True when the label's definition block is annotated with ANOTHER ledger row's address and not with
    this row's -- positive evidence the label belongs elsewhere. No annotation at all is not a contradiction
    (inline in-class members often carry none)."""
    text = open(cfg["src"], encoding="latin-1", newline="").read()
    pc = int(cfg["og_va"], 16)
    try:
        s, _e = find_definition(text, label, None, pc)
    except SystemExit:
        return False        # no single definition in the .cpp (header inline): nothing to contradict
    block = own_block(text, s)
    # the annotation CLOSEST to the header owns the definition: `(OG 0x0041b840 ...` right above Helper_41b840
    # beats a detached `(OG 0x0041ba30)` further up the same comment block
    og = re.findall(r"\bOG\s+(?:FUN_|0x)(00[4-5][0-9a-fA-F]{5})\b", block)
    if og:
        last = int(og[-1], 16)
        if last == pc:
            return False
        con = sqlite3.connect(f"file:{DB}?mode=ro", uri=True)
        hit = con.execute("select 1 from fn where pc=?", (last,)).fetchone()
        con.close()
        return bool(hit)
    # no `OG <addr>` ownership annotation: bare addresses in prose are callees/xrefs, not a claim
    return False


def guess_label(cfg: dict) -> str:
    """Stored label (stored_label) if it sits on this row's annotation, else the obj label whose
    qualified name appears in the source annotation `(OG ... 0x<pc> ...)`."""
    sys.path.insert(0, HERE)
    import match_function_2 as M
    obj = M.compile_obj(cfg["src"], cfg["backend"], cfg["flags"], cfg.get("inc", []))
    coff = M.coff_obj(open(obj, "rb").read())
    labels = sorted({n for fl in coff["funcs_by_sec"].values() for _v, n in fl})
    lab = stored_label(int(cfg["og_va"], 16))
    if lab and lab in labels and not label_contradicted(cfg, lab):
        return lab
    if lab:
        why = "is not in the compiled obj (stale)" if lab not in labels else \
              "sits on ANOTHER row's OG-address annotation"
        print(f"note: stored label {lab} {why} -- re-resolving", file=sys.stderr)
    text = open(cfg["src"], encoding="latin-1").read()
    pc8 = "%08x" % int(cfg["og_va"], 16)
    near, ann_lines = [], []
    for m in re.finditer(r"(?:0x|FUN_)0*" + pc8.lstrip("0") + r"\b", text, re.I):
        line_end = text.find("\n", m.end())
        line_start = text.rfind("\n", 0, m.start()) + 1
        ann_lines.append(text[line_start:line_end])
        window = text[m.start():text.find("{", m.end()) if "{" in text[m.end():] else line_end]
        near.append(text[max(0, line_start - 1):m.start()] + window[:4000])

    def named_in(lab, chunks):
        cls, name = demangle_simple(lab)
        q = (cls + "::" if cls else "") + name
        return [c for c in chunks if re.search(r"(?<![\w:~])" + re.escape(q) + r"\s*\(", c)]

    # STRONG: the qualified name written on the annotation LINE itself (`// cX::F(int a)  (OG 0x00..)`).
    # A detached annotation (another definition placed between it and the body, e.g. cNumberSelect::Update
    # 0x41ba30 / Helper_41b840) made the old "next definition after the address" rule pick the wrong one.
    cands = [lab for lab in labels if named_in(lab, ann_lines)]
    if len(cands) > 1:                             # overloads named on the line: match parameter types
        typed = []
        for lab in cands:
            for ln in named_in(lab, ann_lines):
                cls, name = demangle_simple(lab)
                p = re.search(re.escape(name) + r"\s*\(", ln)
                if p and params_match(ln, p.end() - 1, lab):
                    typed.append(lab)
                    break
        cands = typed or cands
    if not cands:
        cands = [lab for lab in labels if named_in(lab, near)]
    if len(cands) > 1:                             # overloads: keep the one sitting on this row's annotation
        cands = [c for c in cands if label_fits_source(cfg, c)] or cands
    if len(cands) != 1:
        raise SystemExit(f"could not pin the label from the source annotation of {cfg['og_va']} "
                         f"({len(cands)} candidates: {cands[:6]}) -- pass --func LABEL")
    return cands[0]


# Resolver regression set: row -> the label hand-verified against its definition (2026-11-30). Each one
# was a failure of an earlier resolver: stale mangling, overloads of equal arity, swapped ctor labels,
# a detached annotation, an inline in-class member, `FUN_` annotations.
RESOLVE_GOLD = {
    0x41ba30: "?Update@cNumberSelect@@UAEHAAHABUsEdgeControlData@@@Z",   # virtual override since MenuItems.h slot 4 (08.12.2026)
    0x445990: "?CollisionEffectCallBack@cLegoCar@@UAEXPAUcCollisionInfo@@@Z",
    0x4b3b10: "?SetText@cTextString@@QAEXHHM@Z",
    0x4b3cc0: "?CatText@cTextString@@QAEXHH@Z",
    0x4fb4f0: "??0scPartitionerInfo@@QAE@PAUcCollisionObject@@@Z",
    0x4fb550: "??0scPartitionerInfo@@QAE@ABUVector@@0@Z",
    0x4fb610: "??0scPartitionerInfo@@QAE@ABUVector@@M@Z",
    0x4154d0: "??0sKeyLabelChar@@QAE@XZ",
    0x5077e0: "??0scTest@@QAE@HH@Z",
    0x47a990: "?GetTextureAspectRatio@cEffectSkidmarks@@QBEMXZ",
    0x476d40: "?IsFlameVertical@cEffectFlameTrails@@QAEHUVector@@@Z",
    0x4ab1c0: "?GetNumWorldCameras@cObjectList@@QAEHXZ",
}


def selftest_resolve() -> int:
    bad = 0
    for pc, want in RESOLVE_GOLD.items():
        try:
            cfg = config_from_db(pc)
            got = guess_label(cfg)
            text = open(cfg["src"], encoding="latin-1", newline="").read()
            s, _e = find_definition(text, got, None, pc)
            ok = got == want
        except SystemExit as ex:
            got, ok = f"ERROR {ex}", False
        bad += not ok
        print(f"{'ok ' if ok else 'BAD'} 0x{pc:x} {got[:70]}")
    print(f"RESOLVE SELFTEST: {len(RESOLVE_GOLD) - bad}/{len(RESOLVE_GOLD)}", "PASS" if not bad else "FAIL")
    return 1 if bad else 0


def main() -> int:
    if sys.argv[1:] == ["--selftest-resolve"]:
        return selftest_resolve()
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--pc", help="ledger row address: fills src/backend/flags/og-size from the index")
    ap.add_argument("--src")
    ap.add_argument("--func", help="dumpbin/obj label of the function")
    ap.add_argument("--og-va")
    ap.add_argument("--og-size")
    ap.add_argument("--backend")
    ap.add_argument("--flags")
    ap.add_argument("--inc", action="append", default=[], help="extra include dir (a scratch copy of a TU)")
    ap.add_argument("--def-line", type=int, help="1-based line of the definition header (overloads)")
    ap.add_argument("--variants")
    ap.add_argument("--show")
    ap.add_argument("--permute", action="store_true")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--families", default="paren,decl,cmp,rel,comm,zero")
    ap.add_argument("--rounds", type=int, default=4)
    ap.add_argument("-j", type=int, default=4)
    ap.add_argument("--sample", type=int, default=0)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--out")
    a = ap.parse_args()

    cfg = config_from_db(int(a.pc, 16)) if a.pc else {}
    for k in ("src", "og_va", "og_size", "backend", "flags"):
        if getattr(a, k):
            cfg[k] = getattr(a, k)
    cfg["inc"] = [os.path.abspath(i) for i in a.inc]
    cfg.setdefault("backend", "sp5")
    cfg.setdefault("flags", "/nologo /c /O2 /Gd /Gy- /GF- /Zl")
    if not all(cfg.get(k) for k in ("src", "og_va", "og_size")):
        ap.error("need --pc, or --src --og-va --og-size")
    cfg["func"] = a.func or guess_label(cfg)
    fams = [f for f in a.families.split(",") if f]
    bad = [f for f in fams if f not in FAMILIES]
    if bad:
        ap.error(f"unknown families {bad}; known: {sorted(FAMILIES)}")

    text = open(cfg["src"], encoding="latin-1", newline="").read()
    s, e = find_definition(text, cfg["func"], a.def_line, int(cfg["og_va"], 16))
    orig = defn = text[s:e]
    splice = lambda d: text[:s] + d + text[e:]
    print(f"function {cfg['func']}  {cfg['src']}:{text.count(chr(10), 0, s) + 1}  "
          f"OG {cfg['og_va']}/{cfg['og_size']}  {cfg['backend']} {cfg['flags']}", flush=True)

    if a.list:
        for f, lab, _d in mutations(defn, fams):
            print(f"{f:<6} {lab}")
        return 0

    os.makedirs(WORK, exist_ok=True)
    slots = [Slot(k, cfg) for k in range(max(1, a.j))]
    free, lock = list(slots), threading.Lock()

    def trial(d):
        with lock:
            sl = free.pop()
        try:
            return sl.score(splice(d))
        finally:
            with lock:
                free.append(sl)

    try:
        if a.variants:
            best = None
            for label, body in [("current", defn)] + read_variants(a.variants):
                sc, det = trial(body)
                info = "" if sc >= FAIL_SCORE else (
                    f"skel {det['skeleton_similarity']:.3f} cf {det['controlflow_similarity']:.3f} "
                    f"og {det['og_insns']} ours {det['ours_insns']} comp {det['composition']}")
                print(f"{label:<20} score={sc:<5} {info if info else det}")
                if label == a.show:
                    print(slots[0].run(splice(body), as_json=False).stdout)
                best = sc if best is None else min(best, sc)
            return 0 if best == 0 else 1

        if not a.permute:
            ap.error("choose --variants FILE, --permute or --list")
        best, det = trial(defn)
        print(f"base score {best}" + ("" if best < FAIL_SCORE else f"  ({det})"), flush=True)
        if best >= FAIL_SCORE:
            return 2
        rnd, applied = random.Random(a.seed), []
        for r in range(a.rounds):
            if best == 0:
                break
            muts = list(mutations(defn, fams))
            if a.sample and len(muts) > a.sample:
                muts = rnd.sample(muts, a.sample)
            with ThreadPoolExecutor(len(slots)) as ex:
                res = sorted(((sc, m) for m, (sc, _d) in zip(muts, ex.map(lambda m: trial(m[2]), muts))),
                             key=lambda x: x[0])
            print(f"round {r}: {len(res)} mutations; top " +
                  ", ".join(f"{sc}:{m[1][:32]}" for sc, m in res[:5]), flush=True)
            if not res or res[0][0] >= best:
                break
            best, (fam, lab, defn) = res[0][0], res[0][1]
            applied.append(f"{lab} [{fam}]")
        out = a.out or os.path.join(WORK, "best_%s_%s" % (cfg["og_va"], os.path.basename(cfg["src"])))
        with open(out, "w", encoding="latin-1", newline="") as f:
            f.write(defn)
        sys.stdout.writelines(difflib.unified_diff(orig.splitlines(True), defn.splitlines(True),
                                                   cfg["src"], out, n=1))
        print("\napplied:", "; ".join(applied) or "none")
        print(f"final score {best} -> {out}")
        return 0 if best == 0 else 1
    finally:
        for sl in slots:
            sl.close()


if __name__ == "__main__":
    sys.exit(main())
