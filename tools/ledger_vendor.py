"""ledger_vendor.py - one place that knows which status.json row states are VENDORED.

A row whose state is VENDORED is ledger bookkeeping for statically-linked third-party code (MSVC 6.0
CRT, DXSDK strmbase baseclasses, Xiph libogg/libvorbis, DX8-SDK DSUTIL). It is ROWED so no census pass
re-discovers it, and it is NOT game work: it must never enter a remaining-work denominator, a worklist,
or a matcher (no golden, no backend, no flags). Spec:
docs/evidence/_audit/vendored-tool-support-spec-2026-10-16.md. Bands:
docs/evidence/_audit/vendored-region-census-2026-10-16.md.

Pure and stdlib-only: it never reads the image and never opens status.json itself.

WHY THIS MODULE EXISTS: the state vocabulary used to be duplicated per tool
(coverage_dashboard.COVERED_STATES, check_dup_addr.MATCHED_STATES, pick_next_tu.MATCHED), which is
exactly how one new ledger state silently miscounted in eight tools at once. Define it here once.
"""
import re

VENDORED = "VENDORED"          # rowed third-party code: excluded from remaining work
UNATTRIBUTED = "UNATTRIBUTED"  # rowed but unexplained: STILL game work, stays in the denominator

# Work that is banked -- a row in one of these states is not part of the reconstruction frontier.
# (The three tools that used to define this set locally now alias these names.)
COVERED_STATES = frozenset({"DONE", "REIMPLEMENTED", "DECOMPILED"})
MATCHED_STATES = COVERED_STATES   # alias: tools/check_dup_addr.py
MATCHED = COVERED_STATES          # alias: tools/pick_next_tu.py

# PE .text section table of docs/reference/LR2/LEGO Racers 2.exe. Same constants as
# tools/audit_unrowed_entries.py:192 (TVA, TRO, TLEN = 0x00401000, 0x1000, 0x12DA08).
TEXT_VA = 0x00401000
TEXT_VSIZE = 0x12DA08
TEXT_HI = TEXT_VA + TEXT_VSIZE      # 0x0052EA08 = VIRTUAL end; ..0x0052F000 is raw file PADDING
GAP_MIN = 0x200                     # the desert-census threshold used by every pass since t1048

_HEX = re.compile(r"^(?:0x)?([0-9A-Fa-f]{1,8})$")


def is_vendor(row) -> bool:
    """True if this status.json row is vendor bookkeeping."""
    return isinstance(row, dict) and str(row.get("state") or "").strip().upper() == VENDORED


def is_covered(row) -> bool:
    """True if this row is banked work (DONE / REIMPLEMENTED / DECOMPILED)."""
    return isinstance(row, dict) and str(row.get("state") or "").strip() in COVERED_STATES


def row_extent(row):
    """(start, end_exclusive) clipped into .text, or None if the row has no usable extent."""
    if not isinstance(row, dict):
        return None
    m_a, m_s = _HEX.match(str(row.get("pc_addr") or "").strip()), \
               _HEX.match(str(row.get("pc_size") or "").strip())
    if not m_a or not m_s:
        return None
    a, n = int(m_a.group(1), 16), int(m_s.group(1), 16)
    if n <= 0:
        return None
    lo, hi = max(a, TEXT_VA), min(a + n, TEXT_HI)
    return (lo, hi) if hi > lo else None


def text_census(rows, treat_vendor_as_gap=False):
    """Measure .text ownership straight from the ledger rows (an iterable of row dicts).

    treat_vendor_as_gap=True answers the counterfactual "what if vendored bytes were game work?",
    which is the ONLY number the reports printed until now. Call it twice and show both: that is what
    makes the vendor exclusion visible instead of buried.
    """
    rows = [r for r in rows if isinstance(r, dict)]
    iv = []
    for r in rows:
        if treat_vendor_as_gap and is_vendor(r):
            continue
        ext = row_extent(r)
        if ext:
            iv.append(ext)
    iv.sort()
    owned = []
    for s, e in iv:
        if owned and s <= owned[-1][1]:
            owned[-1][1] = max(owned[-1][1], e)
        else:
            owned.append([s, e])
    gaps, cur = [], TEXT_VA
    for s, e in owned:
        if s > cur:
            gaps.append(s - cur)
        cur = max(cur, e)
    if cur < TEXT_HI:
        gaps.append(TEXT_HI - cur)
    big = [g for g in gaps if g >= GAP_MIN]
    vendor = sum((e - s) for s, e in (row_extent(r) or (0, 0) for r in rows if is_vendor(r)))
    return {"text_bytes": TEXT_HI - TEXT_VA,
            "owned_bytes": sum(e - s for s, e in owned),
            "owned_vendor_bytes": vendor,
            "gap_count": len(gaps), "gap_bytes": sum(gaps),
            "big_gap_count": len(big), "big_gap_bytes": sum(big)}

# --- ledger key spellings ------------------------------------------------------
# status.json["functions"] is keyed by an ADDRESS STRING, and TWO spellings are live in the same file
# (measured 2026-10-19, no uppercase-hex key exists): 5,372 keys `0x` + 8 lowercase hex, and 910 BARE
# 8-hex keys -- the CRT dynamic-initializer thunks. So `st.get('0x%08x' % a)` cannot reach 910 of
# 6,282 rows (14.5%), and because `.get()` returns None instead of raising, the caller silently reads
# a rowed address as UNROWED: phantom work in a census, a real owner attributed to nobody. (The 826
# "uppercase-looking" keys are digit-only; `str.islower()` is False for a string with no cased
# characters, which is what made a first pass of this measurement report a third spelling that does
# not exist.) Use the helpers below instead of formatting a key by hand; the uppercase pair is kept as
# cheap insurance against a future writer. tools/check_ledger_key_forms.py gates the raw lookups.

def key_forms(addr):
    """Every ledger key spelling that could name `addr`, most-canonical first (int or any hex string)."""
    if isinstance(addr, int):
        a = addr
    elif isinstance(addr, str):
        s = addr.strip()
        if s[:2].lower() == "0x":
            s = s[2:]
        try:
            a = int(s, 16)
        except ValueError:
            return ()
    else:
        return ()
    return ("0x%08x" % a, "0x%08X" % a, "%08x" % a, "%08X" % a)


def ledger_key(by_key, addr):
    """The key actually present in the ledger for `addr`, or None. An exact string match wins."""
    if isinstance(addr, str) and addr in by_key:
        return addr
    for k in key_forms(addr):
        if k in by_key:
            return k
    return None


def ledger_get(by_key, addr, default=None):
    """Row for `addr` under ANY live key spelling; `default` when the address is genuinely unrowed."""
    k = ledger_key(by_key, addr)
    return default if k is None else by_key[k]


def ledger_has(by_key, addr) -> bool:
    """True when `addr` is rowed under ANY live key spelling (the rowed/unrowed test done right)."""
    return ledger_key(by_key, addr) is not None


def iter_rows(by_key):
    """Yield (addr_int, key, row) for every row, so a pass never has to re-parse key spellings itself."""
    for k, v in by_key.items():
        m = _HEX.match(str(k).strip())
        if m:
            yield int(m.group(1), 16), k, v
