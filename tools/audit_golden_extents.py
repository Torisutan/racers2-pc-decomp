#!/usr/bin/env python
"""Do every golden still pin the exact byte extent its status.json row claims? Compile-free.

Why this exists: audit_bytematch.py --all is the real gate, but it COMPILES every (backend,flags)
variant into the SHARED obj cache, so it cannot run while another agent holds the build lock -- which
is most of the day. The coordinator therefore repeated a headline number for cycle after cycle
without re-measuring anything. This tool re-checks one whole axis of the gate with pure file I/O:
the pinned byte EXTENT of all 2,132 goldens. It cannot substitute for the strict skeleton or the byte
layer, and it must never be reported as if it did -- it is one axis, checked loudly, every cycle.

Verdicts (names match audit_bytematch.py so a reader is not surprised):
  pinned == pc_size   the golden pins exactly the row's extent.
  TARGET-SHORT        the golden pins FEWER bytes than the row claims -- a golden blessed from a cut
                      disassembly. Never allowlistable.
  TARGET-LONG         the golden pins MORE bytes than the row.
  v1, no sidecar      the golden cannot state a pinned length (the legitimate UNVERIF class).
  format UNREADABLE   the file does not parse; reported by name, never skipped silently.

Format facts this tool encodes, both of which cost a wrong first answer:
  * A v2 golden line is `HEX mnemonic |N`. Where an operand is MASKED to `#`, only the UNMASKED bytes
    appear, so len(HEX) may be SHORTER than 2*N. The `|N` annotation is the authoritative length.
  * A v1 golden's sidecar keeps `.match` in its name: `Foo.match` -> `Foo.match.bytes`.
"""
import argparse, io, json, os, re, sys
from collections import Counter

DEFAULT_STATUS = os.path.join("docs", "evidence", "_audit", "status.json")
LINE = re.compile(r"^([0-9a-fA-F]*)\s+(.*?)\s*\|\s*(\d+)\s*$")
HEXONLY = re.compile(r"^[0-9a-fA-F]*$")


def row_index(status_path):
    """golden path -> (pc_addr, pc_size). Honours BOTH ownership keys: `golden` and `alias_goldens`."""
    st = json.loads(open(status_path, "rb").read().decode("utf-8-sig"))
    out = {}
    for k, v in (st.get("functions") or {}).items():
        if not isinstance(v, dict):
            continue
        addr = v.get("pc_addr") or k
        try:
            size = int(str(v.get("pc_size") or "0"), 16)
        except ValueError:
            size = None
        for p in ([v.get("golden")] if v.get("golden") else []) + list(v.get("alias_goldens") or []):
            out[p] = (addr, size)
    return out


def pinned_length(path):
    """Bytes the golden pins, or (None, reason). Never raises, never guesses."""
    if not os.path.exists(path):
        return None, "golden file missing"
    text = io.open(path, encoding="utf-8", errors="replace").read()
    if text.startswith("#match-v2"):
        total = 0
        seen = 0
        for raw in text.split("\n", 1)[1].split("\n"):
            ln = raw.strip()
            if not ln or ln.startswith("#"):
                continue
            m = LINE.match(ln)
            if not m:
                return None, "v2 line does not parse: %r" % (ln[:60],)
            hx, _txt, n = m.group(1), m.group(2), int(m.group(3))
            if len(hx) > 2 * n or len(hx) % 2:
                return None, "v2 line records more bytes than it claims: %r" % (ln[:60],)
            total += n
            seen += 1
        if not seen:
            return None, "v2 golden has no instruction lines"
        return total, "v2"
    side = path + ".bytes"
    if not os.path.exists(side):
        return None, "v1, no sidecar -> length UNVERIF"
    h = io.open(side, encoding="ascii", errors="replace").read().strip()
    if not HEXONLY.match(h) or len(h) % 2:
        return None, "v1 sidecar is not clean hex: %r" % (side,)
    return len(h) // 2, "v1 sidecar"


def audit(status_path):
    idx = row_index(status_path)
    counts = Counter()
    problems = []
    for path, (addr, size) in sorted(idx.items()):
        pinned, why = pinned_length(path)
        if pinned is None:
            counts[why if "UNVERIF" in why else "format UNREADABLE"] += 1
            if "UNVERIF" not in why:
                problems.append((path, why))
            continue
        if size is None:
            counts["row lacks pc_size"] += 1
            problems.append((path, "row %s has no pc_size" % addr))
            continue
        if pinned == size:
            counts["pinned == pc_size"] += 1
        elif pinned < size:
            counts["TARGET-SHORT"] += 1
            problems.append((path, "%s pinned 0x%x < pc_size 0x%x (short by %d B)" % (addr, pinned, size, size - pinned)))
        else:
            counts["TARGET-LONG"] += 1
            problems.append((path, "%s pinned 0x%x > pc_size 0x%x (extra %d B)" % (addr, pinned, size, pinned - size)))
    return counts, problems, len(idx)


def selftest():
    import tempfile
    fails = []
    with tempfile.TemporaryDirectory() as td:
        def w(rel, text):
            p = os.path.join(td, rel)
            io.open(p, "w", encoding="ascii", newline="\n").write(text)
            return p
        # A masked operand: hex is SHORTER than 2*N. The |N is authoritative -- the first version of
        # this tool required len(hex)==2*N and called 589 legitimate goldens unparseable.
        a = w("a.match", "#match-v2\n8b4164 mov eax,dword ptr [ecx+100] |3\nc74158050000 mov dword ptr [ecx+88],# |7\nc3 ret |1\n")
        p, why = pinned_length(a)
        fails += [] if (p, why) == (11, "v2") else ["masked-length: got %r %r" % (p, why)]
        b = w("b.match", "#match-v2\nc3 ret |1\nzz ret |1\n")
        p, _ = pinned_length(b)
        fails += [] if p is None else ["non-hex must not parse, got %r" % p]
        c = w("c.match", "#match-v2\nc3c3 ret |1\n")
        p, _ = pinned_length(c)
        fails += [] if p is None else ["hex longer than claimed must fail, got %r" % p]
        d = w("d.match", "mov ecx,dword ptr [ecx+#]\njmp #\n")
        p, why = pinned_length(d)
        fails += [] if p is None and "UNVERIF" in why else ["v1 without sidecar must be UNVERIF, got %r" % why]
        e = w("e.match", "mov ecx,dword ptr [ecx+#]\n")
        w("e.match.bytes", "8b4164")
        p, why = pinned_length(e)
        fails += [] if (p, why) == (3, "v1 sidecar") else ["sidecar pairing failed, got %r %r" % (p, why)]
        # The empty golden must be refused, not scored as pinning zero bytes.
        f = w("f.match", "#match-v2\n")
        p, why = pinned_length(f)
        fails += [] if p is None else ["empty v2 golden must not read as 0 bytes, got %r" % p]

    # End-to-end on a synthetic status.json, including the alias_goldens key.
    with tempfile.TemporaryDirectory() as td:
        g_ok = os.path.join(td, "ok.match")
        io.open(g_ok, "w", encoding="ascii").write("#match-v2\nc3 ret |1\n")
        g_short = os.path.join(td, "short.match")
        io.open(g_short, "w", encoding="ascii").write("#match-v2\nc3 ret |1\n")
        g_alias = os.path.join(td, "alias.match")
        io.open(g_alias, "w", encoding="ascii").write("#match-v2\nc3 ret |1\nc3 ret |1\n")
        st = {"functions": {
            "0x00400000": {"pc_addr": "0x00400000", "pc_size": "0x1", "golden": g_ok},
            "0x00400100": {"pc_addr": "0x00400100", "pc_size": "0x40", "golden": g_short},
            "0x00400200": {"pc_addr": "0x00400200", "pc_size": "0x1", "alias_goldens": [g_alias]},
        }}
        sp = os.path.join(td, "status.json")
        io.open(sp, "w", encoding="ascii").write(json.dumps(st))
        counts, problems, n = audit(sp)
        fails += [] if n == 3 else ["row_index must see the alias key, saw %d" % n]
        fails += [] if counts["pinned == pc_size"] == 1 else ["expected 1 exact, got %r" % counts]
        fails += [] if counts["TARGET-SHORT"] == 1 else ["expected 1 TARGET-SHORT, got %r" % counts]
        fails += [] if counts["TARGET-LONG"] == 1 else ["expected 1 TARGET-LONG via alias_goldens, got %r" % counts]
    print("SELFTEST " + ("FAIL " + repr(fails) if fails else "ALL ASSERTIONS HOLD"))
    return 1 if fails else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--status", default=DEFAULT_STATUS)
    ap.add_argument("--quiet", action="store_true")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    counts, problems, n = audit(a.status)
    total = sum(counts.values())
    assert total == n, "only %d of %d goldens were accounted for -- refusing to report" % (total, n)
    if not a.quiet:
        print("GOLDEN EXTENT AUDIT -- %d goldens (keys: golden + alias_goldens)" % n)
        for k, v in counts.most_common():
            print("  %-24s %5d" % (k, v))
    bad = [p for p in problems]
    if bad:
        print("PROBLEMS (%d):" % len(bad))
        for path, why in bad[:40]:
            print("   %s | %s" % (path, why))
        print("GATE: FAIL -- the byte extent of at least one golden disagrees with its row")
        return 1
    print("VERDICT: PASS -- every goldens length is either exact or a named UNVERIF v1 with no sidecar")
    return 0


if __name__ == "__main__":
    sys.exit(main())
