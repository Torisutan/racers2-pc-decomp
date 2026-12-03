#!/usr/bin/env python3
"""Regenerate the _audit file-index block of docs/evidence/_index.md from a directory scan.

The block is the single contiguous run of "- `_audit/<name>` (<size>B) -- <head>"
lines that follows the one and only "### _audit" heading. Convention, taken from
the lines already in the journal (this tool invents no prose):

  - `_audit/<name>` (<size>B) -- <the doc's own first non-blank line, stripped>

Entries are sorted by basename. Docs are read with encoding="utf-8-sig" (22 of
them carry a BOM) and errors="replace" (function_census.md is cp1252; the
2026-10-15 generator produced U+FFFD for its 0x97 byte and a regenerated line
must stay byte-identical to the line already there).

Everything outside the block is coordinator-owned journal text and is never
modified: the new text is spliced in and asserted line-by-line against the old.

Usage:
  python tools/index_evidence.py            regenerate, write if changed
  python tools/index_evidence.py --check    verify only; rc 1 if the block is stale
  python tools/index_evidence.py --dry-run  report, write nothing

Exit codes: 0 up to date or written, 1 stale (--check), 2 assertion failed
(nothing written), 3 block boundary ambiguous (nothing written).
A SECOND JOB (added 2026-10-20): `--find <addr>` / `--selftest`.

The block above indexes `_audit/` ONLY, while packets are written to compiland-named directories
(`docs/evidence/<Compiland>.cpp/`). So a fresh packet is INVISIBLE to the index and `--check` still
says byte-identical. Proof: an open item on 0x0040bb20 was dispatched while a complete 14,302 B
packet for that address sat in `_audit/`, and the run wrote a second packet the index never listed.
Before working ANY address, `python tools/index_evidence.py --find 0x0040bb20` scans every .md under
docs/evidence by NAME and BODY in all spellings. Inherit or correct prior findings; never silently
overwrite a measurement, and never re-derive settled work.
"""
import argparse
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
INDEX_REL = os.path.join("docs", "evidence", "_index.md")
AUDIT_REL = "_audit"
MARKER = "### _audit"
PREFIX = "- `_audit/"
H2 = re.compile(r"^## ")


class Ambiguous(Exception):
    """The block boundaries are not unambiguously identifiable."""


def read_index(path):
    with open(path, "rb") as fh:
        raw = fh.read()
    return raw.decode("utf-8-sig"), raw


def doc_head(path):
    """The doc's own first heading line: first non-blank line, CR/edges stripped.

    One doc starts with a blank line, hence first NON-BLANK rather than first.
    """
    with open(path, "rb") as fh:
        raw = fh.read()
    text = raw.decode("utf-8-sig", errors="replace")
    for line in text.split("\n"):
        head = line.strip()
        if head:
            return head
    return ""


def build_block(audit_dir):
    """Scan the audit dir and emit one index line per .md doc, sorted by basename."""
    names = sorted(
        n for n in os.listdir(audit_dir)
        if n.endswith(".md") and os.path.isfile(os.path.join(audit_dir, n))
    )
    block = []
    for name in names:
        path = os.path.join(audit_dir, name)
        head = doc_head(path)
        if "\r" in head or "\n" in head:
            raise Ambiguous("doc %s first line still carries a CR/LF" % name)
        block.append("- `%s/%s` (%dB) -- %s" % (AUDIT_REL, name, os.path.getsize(path), head))
    return block, names


def locate_block(lines):
    """Return [start, end) indices of the entry run. Raises Ambiguous if not unique."""
    heads = [i for i, line in enumerate(lines) if line == MARKER]
    if len(heads) != 1:
        raise Ambiguous("expected exactly one %r line, found %d" % (MARKER, len(heads)))
    start = heads[0] + 1
    end = start
    while end < len(lines) and lines[end].startswith(PREFIX):
        end += 1
    if end == start:
        raise Ambiguous("no entries directly under %r (line %d)" % (MARKER, heads[0] + 1))
    stray = [i for i, line in enumerate(lines)
             if line.startswith(PREFIX) and not start <= i < end]
    if stray:
        raise Ambiguous("%d %r line(s) live outside the block at lines %s"
                        % (len(stray), PREFIX, [i + 1 for i in stray][:10]))
    if lines[end] != "":
        raise Ambiguous("entry run does not end on a blank line (line %d: %r)"
                        % (end + 1, lines[end][:60]))
    return start, end


def spellings(addr):
    """Every way an address gets typed in this project, so a lookup cannot miss a spelling."""
    a = int(addr, 16)
    return {"%08x" % a, "0x%08x" % a, "0x%X" % a, "0x%x" % a, "%06x" % a}


def find_packets(root, addr):
    """(relpath, bytes, hits) for every docs/evidence/*.md naming the address in name or body."""
    sp = spellings(addr)
    base = os.path.join(root, "docs", "evidence")
    hits = []
    for dirpath, _dirs, files in os.walk(base):
        for fn in files:
            if not fn.lower().endswith(".md"):
                continue
            fp = os.path.join(dirpath, fn)
            try:
                raw = open(fp, "rb").read()
            except OSError:
                continue
            low = fn.lower()
            body = raw.decode("latin-1").lower()
            n_name = sum(1 for s in sp if s in low)
            n_body = body.count("%08x" % int(addr, 16)) + sum(
                body.count(s) for s in sp if s.startswith("0x") and len(s) < 10)
            if n_name or n_body:
                tag = "%s%s" % (("name " if n_name else ""), ("body x%d" % n_body if n_body else ""))
                hits.append((os.path.relpath(fp, root), len(raw), tag.strip(), doc_head(fp)))
    hits.sort(key=lambda h: (not h[0].startswith("docs" + os.sep + "evidence" + os.sep + AUDIT_REL), h[0]))
    return hits


def run_find(args):
    for addr in ([args.find] if args.find else []) + (["0x0040bb20"] if args.selftest else []):
        hits = find_packets(args.root, addr)
        outside = [h for h in hits if (AUDIT_REL + os.sep) not in h[0]]
        print("--find %s: %d packet(s) mention it -- %d in _audit, %d in compiland dirs (index-invisible)"
              % (addr, len(hits), len(hits) - len(outside), len(outside)))
        for rel, size, tag, head in hits:
            print("  %-96s %8d B  [%s]  %s" % (rel, size, tag, head[:96]))
        if not hits:
            print("  NO PRIOR PACKET -- this address has never been written up.")
        if args.selftest:
            assert hits, "SELFTEST FAILED: 0x0040bb20 has packets and --find missed them all"
            assert any((AUDIT_REL + os.sep) in h[0] for h in hits), \
                "SELFTEST FAILED: the _audit packet for 0x0040bb20 was not found"
            assert outside, ("SELFTEST FAILED: the fix exists to surface compiland-dir packets; none "
                            "found for 0x0040bb20")
            # NEGATIVE CONTROL. NOT 0x00deadbe -- that sentinel is quoted in 35 of our own packets,
            # so it is a POSITIVE case here. 0x0041c3d7 sits mid-instruction inside .text and has
            # never been written up; if a future packet names it, this control fires and says so.
            neg = find_packets(args.root, "0x0041c3d7")
            assert neg == [], ("SELFTEST FAILED: the negative control address is now named by %d "
                               "packet(s): %s" % (len(neg), [h[0] for h in neg][:3]))
            print("SELFTEST: PASS (a known double-packeted address is found in BOTH directories, "
                  "including the index-invisible one; the never-written-up control finds nothing)")
    return 0


def main():
    try:
        sys.stdout.reconfigure(errors="replace")
    except Exception:
        pass
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true", help="verify only, never write")
    ap.add_argument("--dry-run", action="store_true", help="report only, never write")
    ap.add_argument("--root", default=ROOT, help="project root (default: repo of this script)")
    ap.add_argument("--find", metavar="ADDR",
                    help="list every docs/evidence packet (ANY directory) naming this address")
    ap.add_argument("--selftest", action="store_true",
                    help="run the --find controls: a known address must be found in BOTH directories")
    args = ap.parse_args()

    if args.find or args.selftest:
        return run_find(args)

    index_path = os.path.join(args.root, INDEX_REL)
    audit_dir = os.path.join(os.path.dirname(index_path), AUDIT_REL)
    if not os.path.isfile(index_path) or not os.path.isdir(audit_dir):
        print("ERROR: missing %s or %s" % (index_path, audit_dir))
        return 2

    old_text, old_raw = read_index(index_path)
    old_lines = old_text.split("\n")
    try:
        start, end = locate_block(old_lines)
        new_block, names = build_block(audit_dir)
    except Ambiguous as exc:
        print("BOUNDARY AMBIGUOUS -- not writing: %s" % exc)
        return 3

    new_lines = old_lines[:start] + new_block + old_lines[end:]
    new_text = "\n".join(new_lines)
    new_raw = new_text.encode("utf-8")

    print("block: %s lines %d-%d (%d entries) -> %d entries from %d .md docs"
          % (INDEX_REL, start + 1, end, end - start, len(new_block), len(names)))

    checks = []
    old_h2 = sum(1 for line in old_lines if H2.match(line))
    new_h2 = sum(1 for line in new_lines if H2.match(line))
    checks.append(("a h2-count-unchanged", old_h2 == new_h2, "%d -> %d" % (old_h2, new_h2)))
    tail_new = start + len(new_block)
    outside_old = [l.encode("utf-8") for l in old_lines[:start] + old_lines[end:]]
    outside_new = [l.encode("utf-8") for l in new_lines[:start] + new_lines[tail_new:]]
    delta = sum(1 for a, b in zip(outside_old, outside_new) if a != b)
    checks.append(("b outside-block-identical",
                   outside_old == outside_new,
                   "%d lines, %d changed" % (len(outside_old), delta)))
    checks.append(("c lf-only-trailing-newline",
                   b"\r" not in new_raw and new_raw.endswith(b"\n"),
                   "CR=%d trailing_lf=%s" % (new_raw.count(b"\r"), new_raw.endswith(b"\n"))))
    re_start, re_end = locate_block(new_lines)
    again, _ = build_block(audit_dir)
    reparse = (new_lines[re_start:re_end] == again
               and new_raw.decode("utf-8-sig") == new_text)
    checks.append(("d parses-and-reparses", reparse,
                   "block re-locates at lines %d-%d" % (re_start + 1, re_end)))

    rc = 0
    for name, ok, detail in checks:
        print("ASSERT %s: %s (%s)" % (name, "PASS" if ok else "FAIL", detail))
        if not ok:
            rc = 2
    if rc != 0:
        print("rc=%d ASSERTIONS FAILED -- file NOT written" % rc)
        return rc

    if new_raw == old_raw:
        print("NO-OP: file already byte-identical to the generated block")
        print("rc=0")
        return 0
    if args.check or args.dry_run:
        old_set, new_set = set(old_lines[start:end]), set(new_block)
        print("STALE: kept=%d rewritten=%d added=%d removed=%d (check/dry-run: not written)"
              % (len(old_set & new_set),
                 len({l.split("` (")[0] for l in old_set - new_set}
                     & {l.split("` (")[0] for l in new_set - old_set}),
                 len(new_set - old_set), len(old_set - new_set)))
        print("rc=%d" % (1 if args.check else 0))
        return 1 if args.check else 0

    with open(index_path, "wb") as fh:
        fh.write(new_raw)
    verify, _ = read_index(index_path)
    if verify != new_text:
        print("ASSERT write-roundtrip: FAIL")
        print("rc=2 WRITE VERIFICATION FAILED")
        return 2
    print("WROTE %s (%d -> %d bytes)" % (INDEX_REL, len(old_raw), len(new_raw)))
    print("rc=0")
    return 0


if __name__ == "__main__":
    sys.exit(main())
