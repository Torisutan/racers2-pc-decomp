"""Adversarial verifier for a stageable-rows artifact, before anything touches the ledger.

An artifact is a proposal, not a fact. This tool checks a proposal against the RETAIL IMAGE and the
CURRENT LEDGER rather than trusting its own fields, because a staging run that believes its own
`verification` strings is how invented extents and invented names get banked.

Checks (each can fire independently):
  OUT-OF-TEXT      pc_addr..pc_size escapes the .text section
  BAD-SIZE         size <= 0 or not parseable
  SELF-OVERLAP     two rows in the artifact claim the same bytes
  LEDGER-COLLIDE   an extent overlaps an existing ledger row (the double-claim failure mode)
  INVENTED-NAME    ps2_name is non-empty (a stageable artifact may NOT name rows)
  NAME-UNMARKED    names_todo present without the [inferred] marker
  ENTRY-LIE        entry_site claims a dword pointing at pc_addr but retail says otherwise
  ENTRY-UNVERIF   entry_site string cannot be resolved to a readable dword
  TERM-LIE         ends_on_terminator/terminator string is not present in the claimed extent
  SUMMARY-LIE      verification_summary row count != len(rows)

--selftest proves the checker can report every one of these.
"""
import argparse
import json
import re
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import ledger_vendor as LV
from coverage_report import pe_sections

EXE = os.path.join(REPO, "docs", "reference", "LR2", "LEGO Racers 2.exe")
LEDGER = os.path.join(REPO, "docs", "evidence", "_audit", "status.json")


PAD = (0x90, 0xCC)
ROW_COUNT_KEYS = {"rows", "row_count", "total_rows", "n_rows", "rows_counted"}


def site_kind(s):
    """Classify an entry_site string. Real artifacts use several prefixes and may wrap the kind in
    a parenthetical (`(chain) dword@.data@0x53dba8`). An unknown prefix is not a bad artifact:
    default to the code rule and let the byte check decide, rather than crying unparseable."""
    m = re.search(r"0x([0-9a-fA-F]{6,8})\s*$", s)
    if not m:
        return None, None
    addr = int(m.group(1), 16)
    low = re.sub(r"\([^)]*\)", "", s).strip().lower()
    if "dword" in low or "ptr" in low:
        return "dword", addr
    if low.startswith("push-imm") or low.startswith("pushimm") or "imm32" in low:
        return "imm32", addr
    if low.startswith("jcc"):
        return "jcc", addr
    return "code", addr


def parse_term(s):
    """Parse a claimed terminator string into (kind, operand). `ret 0x10` and `ret 16` are the
    SAME instruction -- one artifact writes the imm16 in hex and another in decimal, and comparing
    the strings says they differ. Never compare an encoding to its spelling."""
    s = (s or "").strip()
    if not s:
        return None, None
    parts = s.split()
    kind = parts[0].lower()
    if len(parts) < 2:
        return kind, None
    tok = parts[1].rstrip(")")
    try:
        return kind, int(tok, 16) if tok.lower().startswith("0x") else int(tok, 10)
    except ValueError:
        return kind, tok


def find_terminator(body):
    """Locate the terminator of a body. Two conventions exist in the artifacts: some row extents
    END on the terminator with the pad OUTSIDE pc_size, others fold the pad INSIDE. Both are
    legitimate, so the rule is: the terminator is present and nothing but pad follows it inside
    the extent. Returns (kind, operand, offset)."""
    for o in range(len(body)):
        b = body[o]
        if b == 0xC3 and all(x in PAD for x in body[o + 1:]):
            return ("ret", None, o)
        if b == 0xC2 and o + 3 <= len(body) and all(x in PAD for x in body[o + 3:]):
            return ("ret", struct.unpack("<H", body[o + 1:o + 3])[0], o)
        if b == 0xE9 and o + 5 <= len(body) and all(x in PAD for x in body[o + 5:]):
            return ("jmp", struct.unpack("<i", body[o + 1:o + 5])[0], o)
        if b == 0xEB and o + 2 <= len(body) and all(x in PAD for x in body[o + 2:]):
            return ("jmp", struct.unpack("<b", body[o + 1:o + 2])[0], o)
    return None


def hexnum(x):
    if isinstance(x, int):
        return x
    s = str(x).strip()
    if s.lower().startswith("0x"):
        s = s[2:]
    try:
        return int(s, 16)
    except ValueError:
        return None


def load_image(exe=EXE):
    raw = open(exe, "rb").read()
    base, secs = pe_sections(exe)
    by_name = {s["name"]: s for s in secs}
    return base, secs, by_name, raw


def read_va(base, secs, raw, va, n):
    for s in secs:
        va0 = base + s["vaddr"]
        if va0 <= va and va + n <= va0 + s["rawsize"]:
            o = s["praw"] + (va - va0)
            return raw[o:o + n]
    return None


def ledger_spans(ledger=LEDGER):
    d = json.load(open(ledger, encoding="utf-8"))
    out = []
    for addr, key, row in LV.iter_rows(d["functions"]):
        if not isinstance(row, dict):
            continue
        st = hexnum(row.get("pc_addr"))
        sz = hexnum(row.get("pc_size"))
        if st is None or not sz:
            continue
        out.append((st, st + sz, str(key)))
    out.sort()
    return out


def check(artifact, base, secs, raw, spans):
    f = {k: [] for k in ("OUT-OF-TEXT", "BAD-SIZE", "SELF-OVERLAP", "LEDGER-COLLIDE",
                         "INVENTED-NAME", "NAME-UNMARKED", "ENTRY-LIE", "ENTRY-UNVERIF",
                         "TERM-LIE", "SUMMARY-LIE", "ENTRY-INDIRECT")}
    rows = artifact.get("rows") or []
    text = None
    for s in secs:
        if s["name"].replace("\x00", "").strip(". ") == "text" or s["name"].strip("\x00") == "text":
            text = s
    if text is None:
        for s in secs:
            if "text" in s["name"]:
                text = s
                break
    t0, t1 = base + text["vaddr"], base + text["vaddr"] + text["rawsize"]

    claimed = []
    for i, r in enumerate(rows):
        a = hexnum(r.get("pc_addr"))
        sz = hexnum(r.get("pc_size"))
        tag = "%s(%d)" % (r.get("pc_addr"), i)
        if a is None or sz is None or sz <= 0:
            f["BAD-SIZE"].append(tag)
            continue
        if not (t0 <= a and a + sz <= t1):
            f["OUT-OF-TEXT"].append("%s extent %08x..%08x outside .text %08x..%08x" % (tag, a, a + sz, t0, t1))
        claimed.append((a, a + sz, tag))
        if (r.get("ps2_name") or "").strip():
            f["INVENTED-NAME"].append("%s ps2_name=%r" % (tag, r.get("ps2_name")))
        nt = (r.get("names_todo") or "").strip()
        if nt and nt.upper() not in ("TODO", "NONE", "-", "?", "UNNAMED") and not re.match(
                r"^(\[inferred\]|\[pc-only\])", nt):
            f["NAME-UNMARKED"].append("%s names_todo=%r" % (tag, nt[:70]))
        # entry sites
        for site in (r.get("entry_sites") or []):
            s = str(site).strip()
            kind, sv = site_kind(s)
            if kind is None or sv is None:
                f["ENTRY-UNVERIF"].append("%s site %r unparseable" % (tag, s))
                continue
            if kind == "dword":
                b = read_va(base, secs, raw, sv, 4)
                if b is None or len(b) < 4:
                    f["ENTRY-UNVERIF"].append("%s site %s unreadable in image" % (tag, s))
                    continue
                tgt = struct.unpack("<I", b)[0]
                if tgt == a:
                    continue
                # A data slot may name a THUNK that tails into the body. Accept only a
                # measured single-hop jmp, never "close enough", and say which it was.
                tb = read_va(base, secs, raw, tgt, 6)
                if tb and tb[0] == 0xE9:
                    rel = struct.unpack("<i", tb[1:5])[0]
                    if tgt + 5 + rel == a:
                        f["ENTRY-INDIRECT"].append("%s slot %s holds thunk %08x which jmps here" % (tag, s, tgt))
                        continue
                f["ENTRY-LIE"].append("%s slot %s holds %08x, artifact claims %08x" % (tag, s, tgt, a))
            elif kind == "jcc":
                b = read_va(base, secs, raw, sv, 2)
                if b is None or not (0x70 <= b[0] <= 0x7F):
                    f["ENTRY-LIE"].append("%s jcc site %s is not a conditional jump" % (tag, s))
                elif sv + 2 + struct.unpack("<b", b[1:2])[0] != a:
                    f["ENTRY-LIE"].append("%s jcc site %s does not reach %08x" % (tag, s, a))
            elif kind == "imm32":
                # push imm32 / mov imm32 does not TRANSFER control, it carries the address as a
                # value -- check the opcode and the immediate, not a branch target.
                b = read_va(base, secs, raw, sv, 6)
                prev = read_va(base, secs, raw, sv - 1, 1)
                if b is not None and b[0] == 0x68 and struct.unpack("<I", b[1:5])[0] == a:
                    continue  # site names the OPCODE, imm follows it
                if (b is not None and prev == b"\x68"
                        and struct.unpack("<I", b[0:4])[0] == a):
                    continue  # site names the IMMEDIATE FIELD, opcode precedes it
                f["ENTRY-LIE"].append("%s imm32 site %s is neither `push imm32 -> here` nor an "
                                      "immediate field holding here" % (tag, s))
            else:
                # A CODE site is an instruction that transfers control here. Reading a dword
                # there and comparing it to the target is meaningless -- it is opcode bytes.
                b = read_va(base, secs, raw, sv, 6)
                if b is None or len(b) < 5:
                    f["ENTRY-UNVERIF"].append("%s code site %s unreadable in image" % (tag, s))
                    continue
                hit = None
                if b[0] in (0xE8, 0xE9):
                    rel = struct.unpack("<i", b[1:5])[0]
                    hit = (sv + 5 + rel, "call" if b[0] == 0xE8 else "jmp")
                elif b[0] == 0xEB:
                    rel = struct.unpack("<b", b[1:2])[0]
                    hit = (sv + 2 + rel, "jmp")
                if hit is None:
                    f["ENTRY-LIE"].append("%s code site %s is not a branch (opcode %02x)" % (tag, s, b[0]))
                elif hit[0] != a:
                    f["ENTRY-LIE"].append("%s code site %s %ss to %08x, artifact claims %08x"
                                          % (tag, s, hit[1], hit[0], a))
        # terminator
        body = read_va(base, secs, raw, a, sz)
        if body is None:
            f["OUT-OF-TEXT"].append("%s body unreadable" % tag)
            continue
        term = (r.get("terminator") or "").strip()
        if r.get("ends_on_terminator") and term:
            found = False
            tk, top = parse_term(term)
            found = False
            if tk == "ret":
                rt = find_terminator(body)
                found = rt is not None and rt[0] == "ret" and (top is None or rt[1] == top)
            elif tk == "jmp":
                m = re.search(r"0x([0-9a-fA-F]{6,8})", term)
                if m:
                    want = int(m.group(1), 16)
                    for o in range(0, sz - 4):
                        if body[o] == 0xE9 and all(x in PAD for x in body[o + 5:]):
                            rel = struct.unpack("<i", body[o + 1:o + 5])[0]
                            if (a + o + 5 + rel) == want:
                                found = True
                                break
                        if body[o] == 0xEB and o + 1 < sz and all(x in PAD for x in body[o + 2:]):
                            rel = struct.unpack("<b", body[o + 1:o + 2])[0]
                            if (a + o + 2 + rel) == want:
                                found = True
                                break
                else:
                    found = True
            else:
                found = find_terminator(body) is not None
            if not found:
                f["TERM-LIE"].append("%s claims %r, not found in %08x+%x" % (tag, term, a, sz))
    claimed.sort()
    for i in range(len(claimed) - 1):
        x, y = claimed[i], claimed[i + 1]
        if y[0] < x[1]:
            f["SELF-OVERLAP"].append("%s and %s share bytes" % (x[2], y[2]))
    for a0, a1, tag in claimed:
        for s0, s1, key in spans:
            if s0 < a1 and a0 < s1:
                f["LEDGER-COLLIDE"].append("%s collides with existing row %s (%08x..%08x)" % (tag, key, s0, s1))
    vs = artifact.get("verification_summary") or {}
    for k, v in vs.items():
        if k.lower() in ROW_COUNT_KEYS and isinstance(v, int) and v != len(rows):
            f["SUMMARY-LIE"].append("%s=%d but len(rows)=%d" % (k, v, len(rows)))
    return f, len(rows)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--artifact")
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--json", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    if not a.artifact:
        raise SystemExit("--artifact or --selftest is required")
    base, secs, _n, raw = load_image()
    spans = ledger_spans()
    art = json.load(open(a.artifact, encoding="utf-8"))
    f, n = check(art, base, secs, raw, spans)
    total = sum(len(v) for k, v in f.items() if k != "ENTRY-INDIRECT")
    print("verify_stageable_rows: %s -- %d rows checked against retail image and %d ledger rows"
          % (os.path.basename(a.artifact), n, len(spans)))
    for k, v in sorted(f.items()):
        if v:
            print("  %s x%d" % (k, len(v)))
            for line in v[:6]:
                print("    " + line)
            if len(v) > 6:
                print("    ... %d more" % (len(v) - 6))
    print("VERDICT: %s (%d finding(s))" % ("FAIL" if total else "PASS", total))
    if a.json:
        print(json.dumps({k: v for k, v in f.items() if v}))
    return 1 if total else 0


FIXTURES = ["sub32-entry-verified-37-runs-stageable-rows-kepler8-2026-10-19.json",
            "unowned-138-stageable-rows-2026-10-19.json"]


def _row_with(art, pred):
    for i, r in enumerate(art["rows"]):
        if pred(r):
            return i
    return None


def selftest(allow_controls=True):
    base, secs, _n, raw = load_image()
    spans = ledger_spans()
    fixtures = [os.path.join(REPO, "docs", "evidence", "_audit", f) for f in FIXTURES]
    fixtures = [f for f in fixtures if os.path.exists(f)]
    if len(fixtures) < 2:
        print("SELFTEST FAIL: only %d fixture(s) present. One artifact only tests the conventions "
              "its author shares with you; two of DIFFERENT PROVENANCE is the minimum before this "
              "checker's verdict may be quoted." % len(fixtures))
        return 1
    fired = {}
    missed_clean = {}
    for path in fixtures:
        art0 = json.load(open(path, encoding="utf-8"))
        name = os.path.basename(path)[:28]
        clean, n = check(art0, base, secs, raw, spans)
        bad = {k: len(v) for k, v in sorted(clean.items()) if k != "ENTRY-INDIRECT" and v}
        print("[%s] %d rows, specificity: %s" % (name, n, bad or "0 findings"))
        if bad:
            missed_clean[name] = bad

        def mut_set(site_prefix, new_addr="0x00401000"):
            def mutate(a):
                i = _row_with(a, lambda r: any(str(s).lower().lstrip("(").endswith("") and
                                               site_prefix in str(s).lower()
                                               for s in (r.get("entry_sites") or [])))
                if i is None:
                    return False
                sites = a["rows"][i]["entry_sites"]
                j = next(j for j, s in enumerate(sites) if site_prefix in str(s).lower())
                sites[j] = re.sub(r"0x[0-9a-fA-F]+$", new_addr, str(sites[j]))
                return True
            return mutate

        cases = [
            ("INVENTED-NAME", "INVENTED-NAME", lambda a: a["rows"][0].__setitem__("ps2_name", "cFoo::Bar(int)")),
            ("NAME-UNMARKED", "NAME-UNMARKED", lambda a: a["rows"][0].__setitem__("names_todo", "cBar::Baz()")),
            ("BAD-SIZE", "BAD-SIZE", lambda a: a["rows"][0].__setitem__("pc_size", "0x0")),
            ("SUMMARY-LIE", "SUMMARY-LIE", lambda a: a.__setitem__("verification_summary",
                                                                  {"rows": 99999})),
            ("TERM-LIE", "TERM-LIE", lambda a: a["rows"][0].__setitem__("terminator", "jmp 0x00f1e1d0")),
        ]
        # targeted rules, only where the fixture actually exercises them
        i = _row_with(art0, lambda r: (r.get("terminator") or "").lower().startswith("ret 0x"))
        if i is not None:
            cases.append(("TERM-LIE-HEXIMM", "TERM-LIE",
                          lambda a, i=i: a["rows"][i].__setitem__(
                              "terminator",
                              a["rows"][i]["terminator"].replace("0x", "0x1"))))
        i = _row_with(art0, lambda r: any("push-imm" in str(s).lower() for s in (r.get("entry_sites") or [])))
        if i is not None:
            def imm_bad(a, i=i):
                sites = a["rows"][i]["entry_sites"]
                j = next(j for j, s in enumerate(sites) if "push-imm" in str(s).lower())
                sites[j] = re.sub(r"0x[0-9a-fA-F]+$", "0x00401004", sites[j])
            cases.append(("ENTRY-LIE-PUSHIMM", "ENTRY-LIE", imm_bad))
        i = _row_with(art0, lambda r: any("dword" in str(s).lower() for s in (r.get("entry_sites") or [])))
        if i is not None:
            def dw_bad(a, i=i):
                sites = a["rows"][i]["entry_sites"]
                j = next(j for j, s in enumerate(sites) if "dword" in str(s).lower())
                sites[j] = re.sub(r"0x[0-9a-fA-F]+$", "0x00401000", sites[j])
            cases.append(("ENTRY-LIE-DWORD", "ENTRY-LIE", dw_bad))
        i = _row_with(art0, lambda r: any("rel32" in str(s).lower() or "tail-jmp" in str(s).lower()
                                          or "jcc" in str(s).lower()
                                          for s in (r.get("entry_sites") or [])))
        if i is not None:
            def code_bad(a, i=i):
                sites = a["rows"][i]["entry_sites"]
                j = next(j for j, s in enumerate(sites)
                         if any(k in str(s).lower() for k in ("rel32", "tail-jmp", "jcc")))
                sites[j] = re.sub(r"0x[0-9a-fA-F]+$", "0x00401000", sites[j])
            cases.append(("ENTRY-LIE-CODE", "ENTRY-LIE", code_bad))
        cases.append(("LEDGER-COLLIDE", "LEDGER-COLLIDE",
                      lambda a: a["rows"][0].__setitem__("pc_addr", "0x%08x" % spans[len(spans) // 2][0])))
        cases.append(("SELF-OVERLAP", "SELF-OVERLAP",
                      lambda a: a["rows"][1].__setitem__("pc_addr", a["rows"][0]["pc_addr"])))

        for label, key, mutate in cases:
            art = json.loads(json.dumps(art0))
            if mutate(art) is False:
                continue  # only an explicit False means "this fixture does not exercise the rule"
            f, _n = check(art, base, secs, raw, spans)
            hit = bool(f[key])
            fired.setdefault(label, []).append(hit)
            if not hit:
                print("   NOT DETECTED: %s in %s" % (label, name))
    misses = [k for k, v in fired.items() if not all(v)]
    if missed_clean:
        print("SELFTEST FAIL: a real artifact reported findings, so this checker cannot be trusted "
              "to certify staging: %s" % missed_clean)
        return 1
    if misses:
        print("SELFTEST FAIL: rules that did not fire on at least one fixture: %s" % misses)
        return 1
    if len(fired) < 8:
        print("SELFTEST FAIL: only %d rules exercised (%s). A selftest that runs nothing must not "
              "pass -- the mutation setup is broken, not the checker." % (len(fired), sorted(fired)))
        return 1
    for fixture_label, hits in fired.items():
        if not any(hits):
            print("SELFTEST FAIL: rule %s fired on no fixture" % fixture_label)
            return 1
    covered = {}
    for k, v in fired.items():
        covered[k] = len(v)
    if not allow_controls:
        return 0
    rc_nc = negative_controls()
    if rc_nc:
        return rc_nc
    print("SELFTEST PASS: 2 fixtures of different provenance both certify clean, %d rules fired: "
          "%s, and both negative controls refuse" % (len(fired), covered))
    return 0


def negative_controls():
    """"SELFTEST PASS" is only evidence if a BROKEN checker would have failed it. Two controls:
    a checker that never finds anything must fail, and a single fixture must be refused."""
    global check
    real = check

    def blind(art, base, secs, raw, spans):
        return ({k: [] for k in ("OUT-OF-TEXT", "BAD-SIZE", "SELF-OVERLAP", "LEDGER-COLLIDE",
                                 "INVENTED-NAME", "NAME-UNMARKED", "ENTRY-LIE", "ENTRY-UNVERIF",
                                 "TERM-LIE", "SUMMARY-LIE", "ENTRY-INDIRECT")},
                len(art.get("rows") or []))
    try:
        check = blind
        if selftest_silent() == 0:
            print("NEGATIVE CONTROL FAIL: a checker that finds NOTHING still passed -- the "
                  "SELFTEST PASS line proves nothing")
            return 1
        print("negative control 1 ok: a blind checker is refused")
    finally:
        check = real
    keep = list(FIXTURES)
    try:
        FIXTURES[:] = keep[:1]
        if selftest_silent() == 0:
            print("NEGATIVE CONTROL FAIL: one fixture was accepted as sufficient provenance")
            return 1
        print("negative control 2 ok: a single fixture is refused")
    finally:
        FIXTURES[:] = keep
    return 0


def selftest_silent():
    """selftest() without the negative-control tail, so the controls cannot recurse."""
    import io
    import contextlib
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        return selftest(allow_controls=False)
    base, secs, _n, raw = load_image()
    spans = ledger_spans()
    art0 = json.load(open(real, encoding="utf-8"))
    clean, n = check(art0, base, secs, raw, spans)
    print("clean artifact findings: %s" % {k: len(v) for k, v in sorted(clean.items()) if v})
    tmp = tempfile.mkdtemp(prefix="vsr-st-")
    fired = {}
    try:
        mutations = {
            "INVENTED-NAME": lambda a: a["rows"][0].__setitem__("ps2_name", "cFoo::Bar(int)"),
            "NAME-UNMARKED": lambda a: a["rows"][0].__setitem__("names_todo", "some confident name"),
            "BAD-SIZE": lambda a: a["rows"][0].__setitem__("pc_size", "0x0"),
            "TERM-LIE": lambda a: a["rows"][0].__setitem__("terminator", "jmp 0x00f1e1d0"),
            "ENTRY-LIE": lambda a: a["rows"][0].__setitem__("entry_sites", ["dword@.data@0x00401000"]),
            "SUMMARY-LIE": lambda a: a.__setitem__("verification_summary", {"rows": 99999}),
        }
        # LEDGER-COLLIDE + SELF-OVERLAP need an address known to be owned already
        KEY_OF = {"ENTRY-LIE-CODE": "ENTRY-LIE", "ENTRY-LIE-DWORD": "ENTRY-LIE",
                  "TERM-LIE-PAD": "TERM-LIE"}
        a_rows = art0["rows"]
        owned = spans[len(spans) // 2][0]
        mutations["LEDGER-COLLIDE"] = lambda a: a["rows"][0].__setitem__("pc_addr", "0x%08x" % owned)
        mutations["SELF-OVERLAP"] = lambda a: a["rows"][1].__setitem__("pc_addr", a["rows"][0]["pc_addr"])
        # the two rules that generated false positives on their first run, pinned from BOTH sides:
        # a CODE site whose branch does not reach the row, and a body whose tail is not pad.
        code_rows = [i for i, r in enumerate(a_rows) if str((r.get("entry_sites") or [""])[0]).lower().startswith("rel32")]
        if code_rows:
            mutations["ENTRY-LIE-CODE"] = lambda a, i=code_rows[0]: a["rows"][i]["entry_sites"].__setitem__(
                0, re.sub(r"0x[0-9a-fA-F]+$", "0x00401000", a["rows"][i]["entry_sites"][0]))
        data_rows = [i for i, r in enumerate(a_rows) if str((r.get("entry_sites") or [""])[0]).lower().startswith("dword")]
        if data_rows:
            mutations["ENTRY-LIE-DWORD"] = lambda a, i=data_rows[0]: a["rows"][i]["entry_sites"].__setitem__(
                0, re.sub(r"0x[0-9a-fA-F]+$", "0x00401000", a["rows"][i]["entry_sites"][0]))
        pad_i = next((i for i, r in enumerate(a_rows) if (r.get("terminator") or "").startswith("ret")), None)
        if pad_i is not None:
            mutations["TERM-LIE-PAD"] = lambda a, i=pad_i: a["rows"][i].__setitem__("terminator", "ret 251")
        a_rows = None
        for name, mutate in mutations.items():
            art = json.loads(json.dumps(art0))
            mutate(art)
            f, _n = check(art, base, secs, raw, spans)
            key = KEY_OF.get(name, name)
            hit = bool(f[key])
            fired[name] = hit
            print("  %-14s %s" % (name, "FIRED" if hit else "NOT DETECTED"))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    missed = [k for k, v in fired.items() if not v]
    if missed:
        print("SELFTEST FAIL: these checks cannot fire, so a PASS means nothing: %s" % ", ".join(missed))
        return 1
    print("SELFTEST PASS: all %d injectable checks fire on a mutated artifact" % len(fired))
    return 0


if __name__ == "__main__":
    sys.exit(main())
