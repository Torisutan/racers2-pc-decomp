#!/usr/bin/env python
"""collapse_view.py -- safely delete a per-TU VIEW struct/class and retarget its users.

WHY THIS EXISTS: the link-closure phase collapses dozens of per-TU view types onto their real
classes, and I kept re-implementing the "delete the struct" step ad hoc in each batch script. It
went wrong three times (iters 19, 31, 32):
  * iter 19 -- terminator found with `line.endswith("};")`, so a closing brace with a TRAILING
    COMMENT was missed and the search ran on, SILENTLY DELETING THE NEXT STRUCT.
  * iter 31 -- searched for the file's next `};` instead of the TARGET class's, inserting text
    before the class it was supposed to follow.
  * iter 32 -- a bare `continue` skipped only the struct's OPENING line, orphaning a multi-line
    `class X { public: ... };` body.
This module is the one correct implementation. USE IT; do not hand-roll the shape again.

Every file operation is LINE-ENDING-EXACT (this tree has mixed CRLF/LF files, iter 4).

API
  find_struct(lines, name)  -> (start, end) inclusive span of `struct|class NAME ... };`
  drop_struct(path, name, replacement_lines) -> deletes the span, splicing in replacement text
  count_calls(path, needle) -> occurrences outside pure-comment lines (assert BEFORE you write)

CLI (dry-run by default; --apply to write)
  python tools/collapse_view.py src/foo/Bar.cpp cMyView
  python tools/collapse_view.py src/foo/Bar.cpp cMyView --apply --replace '#include "Real.h"'
"""
import argparse, re, sys

CLOSE = re.compile(r"^\s*\};")


def rd(p):
    return open(p, "rb").read().decode("utf-8").split("\n")


def wr(p, lines):
    open(p, "wb").write("\n".join(lines).encode("utf-8"))


def _body(l):
    return l[:-1] if l.endswith("\r") else l


def _cr(l):
    return "\r" if l.endswith("\r") else ""


def find_struct(lines, name):
    """Inclusive (start, end) of the `struct|class NAME` definition. Raises if ambiguous/unsafe."""
    opens = [i for i, l in enumerate(lines)
             if re.match(r"^\s*(struct|class)\s+" + re.escape(name) + r"\b", _body(l))
             and not _body(l).rstrip().endswith(";")]          # skip forward declarations
    if len(opens) != 1:
        raise ValueError("%s: expected 1 definition, found %d" % (name, len(opens)))
    s = opens[0]

    def _code(l):
        """Line with any trailing // comment removed -- a `};` is routinely followed by one, and
        testing the raw line was the ORIGINAL iter-19 bug. It bit again here (2026-07-30) in the
        ONE-LINER check, so both tests now go through this."""
        return _body(l).split("//")[0].rstrip()

    if _code(lines[s]).endswith("};"):        # one-line `struct X { ... };  // comment`
        return s, s
    end = None
    for j in range(s + 1, len(lines)):
        if CLOSE.match(_code(lines[j])) or _code(lines[j]).endswith("};"):
            end = j
            break
    if end is None:
        raise ValueError("%s: no closing brace found" % name)
    span = "\n".join(_body(x) for x in lines[s + 1:end])
    if re.search(r"^\s*(struct|class)\s+\w", span, re.M):
        raise ValueError("%s: span would swallow another struct/class -- refusing" % name)
    return s, end


def drop_struct(path, name, replacement_lines=()):
    lines = rd(path)
    s, e = find_struct(lines, name)
    c = _cr(lines[s])
    lines[s:e + 1] = [x + c for x in replacement_lines]
    wr(path, lines)
    return e - s + 1


def count_calls(path, needle):
    return sum(1 for l in rd(path)
               if needle in _body(l) and not _body(l).lstrip().startswith("//"))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("path")
    ap.add_argument("name")
    ap.add_argument("--apply", action="store_true")
    ap.add_argument("--replace", action="append", default=[])
    a = ap.parse_args()
    lines = rd(a.path)
    s, e = find_struct(lines, a.name)
    print("%s: %s spans lines %d..%d (%d lines)" % (a.path, a.name, s + 1, e + 1, e - s + 1))
    for l in lines[s:e + 1]:
        print("   | " + _body(l)[:110])
    if a.apply:
        n = drop_struct(a.path, a.name, a.replace)
        print("removed %d lines, spliced %d" % (n, len(a.replace)))
    else:
        print("(dry run -- pass --apply to write)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
