#!/usr/bin/env python
"""ledger_row_guard.py -- one OG address, exactly ONE status.json row. PURE + READ-ONLY.

WHY (docs/evidence/_audit/dup-addr-adjudication-2026-10-18.md, M1 / point 7):
the ledger is keyed by PC-address string and one OG address must own exactly one
row (one OG .obj = one src/ file; audit BY ADDRESS). Rows 0x004a2320 and
0x004a2320#sFileName coexisted for months -- 5306 rows over 5304 distinct
pc_addr -- and every int-keyed instrument silently picked one of the two.
check_dup_addr compares KEYS (with a src suffix), never the pc_addr FIELD, so it
cannot see this class. Row creation must therefore REFUSE an address that already
has a row instead of silently making a second one.

WHAT "SAME ADDRESS" MEANS (measured, not guessed):
  * every reader in tools/ recovers the address the same way -- split at the FIRST
    '#' then parse hex (e.g. tools/callers_of.py:53, tools/audit_row_fields.py:34,
    tools/check_staged_sizes.py:112 parse_addr), so a key is `<addr>` or `<addr>#<identity>`;
  * each row ALSO carries a pc_addr FIELD, and that field is what an int-keyed
    instrument reads. Both are indexed here, so a `#suffix` row at an already-owned
    base is a duplicate -- it is not a second identity.

This module NEVER writes: it has no open(..., "w") and no os.replace anywhere.
CLI (read-only):
  python tools/ledger_row_guard.py --check [--status PATH]   # duplicate addresses -> exit 1
  python tools/ledger_row_guard.py --addr 0x004a2320         # which key(s) own it
Exit codes: 0 clean / query answered, 1 duplicates found, 2 usage or unreadable ledger.
"""
import argparse
import collections
import io
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_STATUS = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")
HEXADDR = re.compile(r"^(?:0x)?([0-9a-fA-F]+)")
# The keys a staged row may use to say "this CREATES a ledger row" rather than
# "this fixes a field of a row that exists". Measured over the pending ledger
# (docs/evidence/_audit/ledger-fixes-pending.json, 172 rows, read 2026-10-18):
# every existing row is a field fix keyed by {id,addr,field,wrong,correct,evidence,ts};
# none carries pc_addr/row/new_row, so these markers are unambiguous.
CREATION_KEYS = ("pc_addr", "row", "new_row")


def base_addr(token):
    """Canonical base address of a ledger key or an addr field, or None.

    Splits at the first '#' exactly like every reader, then parses hex and
    zero-pads to 8, so '0x4a2320', '0x004a2320#sFileName' and '4A2320' all give
    '004a2320'.
    """
    if not isinstance(token, str):
        return None
    head = token.split("#", 1)[0].strip()
    m = HEXADDR.match(head)
    if not m:
        return None
    try:
        return "%08x" % int(m.group(1), 16)
    except ValueError:
        return None


def load_rows(path):
    """Read-only load of the ledger's `functions` dict. Raises on any problem."""
    with io.open(path, "rb") as handle:
        doc = json.loads(handle.read().decode("utf-8"))
    rows = doc.get("functions")
    if not isinstance(rows, dict):
        raise ValueError("%s has no `functions` object" % path)
    return rows


def address_index(rows):
    """base address -> sorted keys that own it, from the KEY and from pc_addr FIELD."""
    index = collections.defaultdict(set)
    for key, row in rows.items():
        base = base_addr(key)
        if base:
            index[base].add(key)
        if isinstance(row, dict):
            field = base_addr(row.get("pc_addr"))
            if field:
                index[field].add(key)
    return dict((b, sorted(ks)) for b, ks in index.items())


def duplicate_addresses(rows):
    """[(base, keys)] owned by more than one row. Empty list = ledger is clean."""
    index = address_index(rows)
    return sorted((b, ks) for b, ks in index.items() if len(ks) > 1)


def is_creation(row):
    """True when a staged row wants to CREATE a ledger row (not fix an existing one)."""
    if not isinstance(row, dict):
        return False
    if any(k in row for k in CREATION_KEYS):
        return True
    field = row.get("field")
    return isinstance(field, str) and field.strip().upper().startswith("NEW ROW")


def row_address(row):
    """The address a staged row talks about: pc_addr for a creation, else addr."""
    if not isinstance(row, dict):
        return None
    for key in ("pc_addr", "addr"):
        base = base_addr(row.get(key))
        if base:
            return base
    return None


def payload_conflicts(rows, ledger_rows, path="<ledger>"):
    """Refusals for a payload about to become ledger row(s). Returns [message, ...]."""
    problems = []
    index = address_index(ledger_rows) if ledger_rows is not None else None
    mine = collections.defaultdict(list)
    for num, row in enumerate(rows):
        base = row_address(row)
        if base is None:
            continue
        mine[base].append(num)
    for base, nums in sorted(mine.items()):
        if len(nums) > 1:
            problems.append(
                "this payload carries %d rows for address 0x%s (row #%s) -- one OG address "
                "takes exactly one ledger row; merge them into one row."
                % (len(nums), base, ", #".join(str(n) for n in nums)))
    if ledger_rows is None:
        for num, row in enumerate(rows):
            if is_creation(row):
                problems.append(
                    "row #%d CREATES a ledger row but the ledger could not be read, so the "
                    "address cannot be proved free. Point --status at the real status.json "
                    "(it is only ever READ) or pass --allow-dup-addr." % num)
        return problems
    for num, row in enumerate(rows):
        base = row_address(row)
        if base is None:
            continue
        owners = index.get(base, [])
        if len(owners) > 1:
            problems.append(
                "row #%d targets address 0x%s, which %d ledger rows already share: %s. The "
                "address is AMBIGUOUS -- the duplicate rows have to be merged by hand first "
                "(see docs/evidence/_audit/dup-addr-adjudication-2026-10-18.md)."
                % (num, base, len(owners), ", ".join(owners)))
            continue
        if owners and is_creation(row):
            problems.append(
                "row #%d CREATES a ledger row at address 0x%s, which status.json already owns "
                "under key %s (%s). One OG address = one row: edit THAT row, or pass "
                "--allow-dup-addr for an intentional fold."
                % (num, base, owners[0],
                   (ledger_rows[owners[0]].get("ps2_name") or "no ps2_name")
                   if isinstance(ledger_rows[owners[0]], dict) else "no ps2_name"))
    return problems


def main(argv=None):
    ap = argparse.ArgumentParser(prog="ledger_row_guard.py",
                                 description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--status", default=DEFAULT_STATUS,
                    help="ledger to read (READ ONLY; default the live status.json)")
    ap.add_argument("--check", action="store_true",
                    help="report every address owned by more than one row; exit 1 if any")
    ap.add_argument("--addr", action="append", default=[],
                    help="print which key(s) own this address (repeatable)")
    a = ap.parse_args(argv)
    try:
        rows = load_rows(a.status)
    except (OSError, ValueError, UnicodeDecodeError) as exc:
        print("ledger_row_guard: cannot read %s: %s" % (a.status, exc), file=sys.stderr)
        return 2
    index = address_index(rows)
    if a.addr:
        for want in a.addr:
            base = base_addr(want)
            owners = index.get(base, []) if base else []
            print("0x%s  %s" % (base, ", ".join(owners) if owners else "NO ROW"))
    dups = duplicate_addresses(rows)
    if a.check:
        print("rows %d   distinct addresses %d   SHARED %d"
              % (len(rows), len(index), len(dups)))
        for base, keys in dups[:40]:
            print("  DUP 0x%s  %s" % (base, ", ".join(keys)))
        if len(dups) > 40:
            print("  ... %d more" % (len(dups) - 40))
        if dups:
            print("GATE: FAIL -- %d address(es) hold more than one row" % len(dups))
            return 1
        print("GATE: PASS -- every address owns exactly one row")
    elif not a.addr:
        print("rows %d   distinct addresses %d   SHARED %d"
              % (len(rows), len(index), len(dups)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
