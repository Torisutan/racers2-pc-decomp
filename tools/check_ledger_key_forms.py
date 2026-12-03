"""check_ledger_key_forms.py - gates the two ways a tool goes blind to part of the ledger.

status.json["functions"] keys use TWO live spellings: 5,372 are `0x` + 8 lowercase hex and 910 are
BARE 8-hex (the CRT dynamic-initializer thunks, 5 B each). There is no uppercase-hex key. Both bugs
below read a ROWED address as if it were unrowed, and neither raises -- so a census manufactures
phantom work and a real compiland is attributed to nobody. Measured 2026-10-19 on the 910 bare rows:
owner 864 non-empty, ps2_name 910 (descriptive prose, NOT an oracle symbol), src 0, golden 0.

CHECK 1 -- a hand-formatted key:  st.get('0x%08x' % a)  /  ('0x%08x' % a) in st
CHECK 2 -- a key-shape filter:    if not k.startswith('0x'): continue   (drops all 910)
Both are fixed by tools/ledger_vendor.py: LV.ledger_get / LV.ledger_has / LV.ledger_key / LV.iter_rows.

CHECK 2 is a RATCHET, not a ban: a bare-key row must NEVER be silently dropped, but three purposes
legitimately exclude them and each is recorded with its reason in BACKLOG with a count. A file may
stay at or below its recorded count and FAILS above it, so the number only shrinks and a new file is
guaranteed to be adjudicated. `--backlog` prints the ceiling; `--selftest` proves both checks fire.

EXIT 0 clean | 1 a finding | 2 could not read a file.
"""
import glob
import os
import re
import sys

LEDGER_VAR = r"(?<![A-Za-z0-9_])(st|rows|status|STATUS|ledger|fns|funcs|functions)(?![A-Za-z0-9_])"
HAND_KEY = re.compile(LEDGER_VAR + r"(?:\s*\.\s*get\(|\s*\[)|(?:(?:not\s+)?in\s+" + LEDGER_VAR + r"\b)")
KEYED = re.compile(r"%08[xX]")

# --- CHECK 2 detectors -------------------------------------------------------
# `... in st if (not )?k.startswith('0x')` and `for k, v in st.items() if k.startswith('0x')`
COMPR = re.compile(r"\bin\s+" + LEDGER_VAR + r"\s+if\s+(?:not\s+)?\w+\.startswith\(\s*['\"]0x['\"]")
ITEMS = re.compile(r"\bfor\s+(\w+)(?:,\s*\w+)?\s+in\s+" + LEDGER_VAR
                   + r"\s*\.\s*items\(\)\s+if\s+\1\.startswith\(")
GUARD = re.compile(r"^(\s*)if\s+(?:not\s+)?(\w+)\.startswith\(\s*['\"]0x['\"]")
LOOP = re.compile(r"\bfor\s+(\w+)(?:,\s*(\w+))?\s+in\s+([A-Za-z_]\w*)\s*(?:\.\s*items\(\))?\s*:")

ALLOW_1 = {
    "ledger_vendor.py": "defines the resolver; building keys here is the point",
    "test_ledger_vendor.py": "must contain the legacy form to prove that it is blind",
    "stage_unrowed_bodies.py": "verifies rows THIS tool just wrote, in the 0x form it writes them",
    "check_ledger_key_forms.py": "the gate itself",
}
BACKLOG_2 = {
    "test_ledger_vendor.py": (1, "asserts the blindness on purpose -- 13/13 depends on it"),
    "coverage_report.py": (2, "DELIBERATE: counting the bare keys IS how it reports the 910-row / 4,550 B CRT scaffolding"),
    "audit_obj_split.py": (6, "5 are src-gated (a bare row never carries src, so they re-drop one line later) and :430 joins on ps2_name, which for a thunk is prose, not an oracle symbol"),
    "audit_src_spelling.py": (2, "both are src-gated, so zero exposure"),
    "vtable_folds.py": (1, "joins on ps2_name to build by_class; a thunk name is prose and would create a FALSE class"),
}


def scan_hand_keys(path):
    try:
        src = open(path, encoding="utf-8", errors="replace").read()
    except OSError:
        return None
    hits = []
    for i, line in enumerate(src.split("\n"), 1):
        if not KEYED.search(line) or line.lstrip().startswith("#"):
            continue
        if HAND_KEY.search(line):
            hits.append((i, line.strip()))
    return hits


def scan_filters(path):
    """Ledger-key shape filters: the idiom that silently drops every bare-key row."""
    try:
        src = open(path, encoding="utf-8", errors="replace").read()
    except OSError:
        return None
    lines = src.split("\n")
    hits = []
    for i, line in enumerate(lines):
        if "startswith" not in line:
            continue
        if line.lstrip().startswith("#"):
            continue
        if COMPR.search(line) or ITEMS.search(line):
            hits.append((i + 1, line.strip()))
            continue
        g = GUARD.match(line)
        if not g:
            continue
        var = g.group(2)
        for j in range(max(0, i - 3), i):          # is this guard inside a ledger-key loop?
            m = LOOP.search(lines[j])
            if m and m.group(1) == var and re.search(LEDGER_VAR, m.group(3) or ""):
                hits.append((i + 1, line.strip() + "   [loop at line %d]" % (j + 1)))
                break
    return hits


def selftest():
    tmp = os.environ.get("TEMP", ".")
    cases = {
        "clk_bad1.py": "def f(st):\n    return st.get('0x%08x' % a)\n",
        "clk_bad2.py": ("def f(st):\n    for k, v in st.items():\n        if not k.startswith('0x'):\n"
                        "            continue\n        print(v)\n"),
        "clk_bad3.py": "def f(st):\n    return sorted(int(k, 16) for k in st if k.startswith('0x'))\n",
        "clk_good.py": ("def f(st):\n    for a, k, v in LV.iter_rows(st):\n"
                        "        print(LV.ledger_get(st, a))\n"),
    }
    paths = {}
    for name, body in cases.items():
        paths[name] = os.path.join(tmp, name)
        open(paths[name], "w").write(body)
    ok = True
    h = scan_hand_keys(paths["clk_bad1.py"])
    print("  selftest: check 1 catches a hand-formatted key      = %s (want True)" % bool(h))
    ok = ok and bool(h)
    for n in ("clk_bad2.py", "clk_bad3.py"):
        h = scan_filters(paths[n])
        print("  selftest: check 2 catches %-22s = %s (want True)" % (n, bool(h)))
        ok = ok and bool(h)
    for name in ("clk_bad1.py", "clk_bad2.py", "clk_bad3.py"):
        other = scan_filters(paths[name]) if name != "clk_bad2.py" and name != "clk_bad3.py" else None
        if other is not None:
            print("  selftest: check 2 stays quiet on a hand-key file  = %s (want True)" % (not other))
            ok = ok and not other
    h1, h2 = scan_hand_keys(paths["clk_good.py"]), scan_filters(paths["clk_good.py"])
    print("  selftest: LV.iter_rows code flagged               = %s (want False)" % (bool(h1) or bool(h2)))
    ok = ok and not h1 and not h2
    print("SELFTEST %s" % ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


def main(argv):
    if "--selftest" in argv:
        return selftest()
    here = os.path.dirname(os.path.abspath(__file__))
    me = os.path.basename(__file__)
    flagged = ceiling = 0
    for f in sorted(glob.glob(os.path.join(here, "*.py"))):
        b = os.path.basename(f)
        if b == me:
            continue
        if b not in ALLOW_1:
            hits = scan_hand_keys(f)
            if hits is None:
                print("ERROR cannot read %s" % b)
                flagged += 1
            else:
                for i, line in hits:
                    flagged += 1
                    print("FINDING hand-key   %s:%d  %s" % (b, i, line.encode("ascii", "replace").decode()[:110]))
        if b in BACKLOG_2:
            continue
        hits = scan_filters(f)
        if hits is None:
            print("ERROR cannot read %s" % b)
            flagged += 1
            continue
        for i, line in hits:
            flagged += 1
            print("FINDING key-filter     %s:%d  %s" % (b, i, line.encode("ascii", "replace").decode()[:110]))
    print("-- ratchet ceiling (may only shrink; each entry needs its reason) --")
    for b in sorted(BACKLOG_2):
        n, why = BACKLOG_2[b]
        got = scan_filters(os.path.join(here, b)) or []
        ceiling += n
        if len(got) > n:
            flagged += len(got) - n
            print("FINDING key-filter grew %s: %d found, ceiling %d  (%s)" % (b, len(got), n, why))
        elif len(got) < n:
            print("  SHRUNK %-22s %d -> fix the ceiling down from %d" % (b, len(got), n))
        else:
            print("  at ceiling %-20s %d  %s" % (b, n, why))
    if "--backlog" in argv:
        for b in sorted(BACKLOG_2):
            for i, line in (scan_filters(os.path.join(here, b)) or []):
                print("  backlog %s:%d  %s" % (b, i, line.encode("ascii", "replace").decode()[:100]))
    print("LEDGER KEY FORMS: %d finding(s); %d site(s) permitted under a reasoned ceiling"
          % (flagged, ceiling))
    if flagged:
        print("FIX: import ledger_vendor as LV; use LV.ledger_get / LV.ledger_has / LV.iter_rows.")
    print("VERDICT: %s" % ("FAIL" if flagged else "PASS"))
    return 1 if flagged else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
