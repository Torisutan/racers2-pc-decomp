#!/usr/bin/env python3
"""Invariant check: the two machine ledgers are byte-canonical.

Added 2026-10-17 after a write path re-serialised status.json with LF endings and
silently dropped 69,763 CR bytes. Every content-level gate still passed, because they
all parse JSON -- line endings are invisible to a parser and therefore invisible to a
gate that only parses. That is the gap this closes.

Canonical forms (asserted, not assumed):
  status.json     json.dumps(obj, indent=1, ensure_ascii=False) with "\n" -> "\r\n",
                  NO trailing newline.
  ops_queue.json  json.dumps(obj, indent=1, ensure_ascii=False) + "\n", zero CR.

Exit 0 = canonical. Exit 1 = drift (prints the exact mismatch). Never rewrites anything:
a form repair is a deliberate act, not something a checker should do silently.
"""
import json, os, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
AUD = os.path.join(ROOT, "docs", "evidence", "_audit")


def check(rel, crlf, trailing_nl):
    path = os.path.join(AUD, rel)
    raw = open(path, "rb").read()
    try:
        obj = json.loads(raw.decode("utf-8"))
    except Exception as e:
        return ["%s: NOT PARSEABLE (%s)" % (rel, e)]
    lf = json.dumps(obj, indent=1, ensure_ascii=False)
    want = lf.replace("\n", "\r\n") if crlf else lf
    if trailing_nl:
        want += "\n"
    want = want.encode("utf-8")
    if raw == want:
        return []
    bad = []
    if crlf and raw.count(b"\r") == 0 and want.count(b"\r") > 0:
        bad.append("%s: LINE ENDINGS LOST -- file has 0 CR, canonical has %d (LF-only rewrite)"
                   % (rel, want.count(b"\r")))
    if (not crlf) and raw.count(b"\r") > 0:
        bad.append("%s: CR PRESENT -- file must be 0 CR, has %d" % (rel, raw.count(b"\r")))
    if raw.endswith(b"\n") != want.endswith(b"\n"):
        bad.append("%s: trailing-newline mismatch (file endswith NL=%s, canonical endswith NL=%s)"
                   % (rel, raw.endswith(b"\n"), want.endswith(b"\n")))
    if not bad:
        bad.append("%s: not byte-canonical though CR and trailing-newline match -- "
                   "key order, indent, or non-ASCII escaping drifted (file %d B vs canonical %d B)"
                   % (rel, len(raw), len(want)))
    return bad


def main():
    bad = []
    bad += check("status.json", crlf=True, trailing_nl=False)
    bad += check("ops_queue.json", crlf=False, trailing_nl=True)
    if bad:
        print("LEDGER FORM: FAIL")
        for b in bad:
            print("  " + b)
        print("  Repair deliberately with a round-trip assert (re-dump must equal current bytes),")
        print("  back up first, then re-verify the row count. Never let a checker rewrite silently.")
        return 1
    print("LEDGER FORM: OK -- status.json CRLF/no-trailing-NL, ops_queue.json LF/trailing-NL, both byte-canonical")
    return 0


if __name__ == "__main__":
    sys.exit(main())
