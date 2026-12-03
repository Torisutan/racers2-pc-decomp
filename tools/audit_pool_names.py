"""audit_pool_names.py -- verify that pool-constant NAMES and value COMMENTS agree with retail bytes.

audit_pool_constants.py checks the DEFINITIONS in src/data. This checks the other half: the
extern declarations and comments spread across every TU, where a name like g_pt029_532728 asserts
"0.029 at 0x00532728". A wrong value at a right address is invisible to an instruction-skeleton
gate, and a lying NAME is how a wrong value gets copied forward (found this way 2026-10-16:
0x00532728 is 0.009f in retail, not 0.029f, and the symbol has no definition at all).

Two checks per symbol occurrence:
  NAME    -- a numeric token in the identifier (g_pt01_, g_neg005_, g_1e11_) vs the retail dword
  COMMENT -- a lone literal in a parenthetical, "(= 0.029f)" or "(bits 0x3c23d70a)"
Names are rounded by convention, so NAME uses a tolerance (default 2%); comments assert exact
literals, so COMMENT must match bit-for-bit.

Usage:  python tools/audit_pool_names.py [--tree src] [--tol 0.02] [--quiet]
Exit 0 clean, 1 on any mismatch or unparsable definition. Verify it can FAIL before trusting it.
"""
import argparse
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from read_data_consts import EXE, load_sections, read  # noqa: E402

NAME_RE = re.compile(r"\b(g_[A-Za-z0-9]*?_)(5[0-9a-f]{5})\b")
# "(= 0.029f)" / "(= 0x3c23d70a)" / "(bits 0x3c23d70a)" -- a lone literal, no operators, no prose.
COMMENT_RE = re.compile(r"\(\s*(?:=|bits)\s*(-?(?:0x[0-9a-fA-F]{1,8}|[0-9]+(?:\.[0-9]+)?(?:e[+-]?[0-9]+)?)f?)\s*\)")
NONNUMERIC = re.compile(r"(pi|pi2|half|zero|one|neg1$|recip|inv|ct|max|min|eps|two|three|null)", re.I)


def f32(x):
    return struct.unpack("<I", struct.pack("<f", x))[0]


def name_value(name):
    """Value a symbol name asserts, or None when the name is not a numeric one."""
    core = name[2:-7]                       # strip "g_" and "_5xxxxx"
    if not core or NONNUMERIC.search(core):
        return None
    neg = core.startswith("neg")
    if neg:
        core = core[3:]
    core = core.replace("pt", ".")
    if re.fullmatch(r"[0-9]+e[0-9]+", core):
        core = core.replace("e", "e+")
    if re.fullmatch(r"0[0-9]+", core):       # "005" is the fraction 0.05, not the integer 5
        core = "0." + core[1:]
    if not re.fullmatch(r"[0-9]*(\.[0-9]+)?(e\+[0-9]+)?", core):
        return None
    try:
        x = float(core)
    except ValueError:
        return None
    return -x if neg else x


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tree", default="src")
    ap.add_argument("--tol", type=float, default=0.02, help="relative tolerance for NAME-implied values")
    ap.add_argument("--quiet", action="store_true")
    args = ap.parse_args()

    buf = open(EXE, "rb").read()
    _, secs = load_sections(buf)

    # Self-test: the reader and the comparison must be able to disagree with a wrong value.
    probe = read(buf, secs, 0x0052F3BC, 4)
    if probe is None or struct.unpack("<I", probe)[0] != 0x3C23D70A:
        print("SELF-TEST FAILED: retail reader desynced at 0x0052F3BC -- refusing to report clean")
        return 1

    problems = []
    notes = []
    checked = 0
    for root, _dirs, files in os.walk(args.tree):
        for fn in sorted(files):
            if not fn.endswith((".cpp", ".h")):
                continue
            path = os.path.join(root, fn)
            try:
                lines = open(path, "r", errors="replace").read().splitlines()
            except OSError as exc:
                problems.append((path, 0, "-", "UNREADABLE: %s" % exc))
                continue
            for lineno, line in enumerate(lines, 1):
                for m in NAME_RE.finditer(line):
                    addr = int(m.group(2), 16)
                    raw = read(buf, secs, addr, 4)
                    name = m.group(1) + m.group(2)
                    if raw is None:
                        notes.append((path, lineno, name,
                                      "0x%08x is not raw-backed (zero at load): a value in the name is "
                                      "a RUNTIME observation, unverifiable from the image -- the "
                                      "definition must stay 0.0f and the name should say [runtime]" % addr))
                        continue
                    checked += 1
                    og = struct.unpack("<I", raw)[0]
                    ogf = struct.unpack("<f", struct.pack("<I", og))[0]
                    v = name_value(name)
                    if v is not None:
                        denom = abs(ogf) or 1.0
                        if abs(f32(v) - og) and abs(v - ogf) / denom > args.tol:
                            problems.append((path, lineno, name,
                                             "NAME implies %r but retail dword 0x%08x = %r" % (v, og, ogf)))
                    cm = COMMENT_RE.search(line)
                    if cm:
                        tok = cm.group(1)
                        if not tok.lower().startswith("0x"):
                            tok = tok.rstrip("fF")   # a bits literal may legitimately end in f
                        try:
                            want = int(tok, 16) if tok.lower().startswith("0x") else f32(float(tok))
                        except ValueError:
                            problems.append((path, lineno, name, "COMMENT literal %r unparsable" % cm.group(1)))
                        else:
                            if want != og:
                                problems.append((path, lineno, name,
                                                 "COMMENT says %s but retail dword is 0x%08x (%r)"
                                                 % (cm.group(1), og, ogf)))

    print("retail reader self-test: OK (0x0052F3BC = 0x3c23d70a = 0.01f)")
    print("occurrences cross-checked: %d" % checked)
    print("MISMATCHES: %d" % len(problems))
    print("UNVERIFIABLE (not raw-backed, informational): %d" % len(notes))
    if problems and not args.quiet:
        for path, lineno, name, why in problems:
            print("  %s:%d  %s\n      %s" % (path, lineno, name, why))
    if notes and not args.quiet:
        seen = set()
        for path, lineno, name, why in notes:
            if name in seen:
                continue
            seen.add(name)
            print("  ~ %s:%d  %s\n      %s" % (path, lineno, name, why))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
