#!/usr/bin/env python3
"""tools/nosrc_triage.py -- generator for the no-src IDENTIFIED triage packet.

Reads docs/evidence/_audit/status.json (READ-ONLY) and regenerates
docs/evidence/_audit/nosrc-triage-2026-10-18.json: the population of ledger rows that are
state=IDENTIFIED with no src, bucketed by the published rules and aggregated per compiland.

WHY THIS FILE EXISTS. The packet shipped 2026-10-18 by nosrctriage1 came from a scratch script that
was deleted at housekeeping, and two of its derived per-compiland fields were computed under a
DIFFERENT grouping key than every other number in the same entry: they aggregated a single raw
`owner` string per compiland instead of every row whose normalized `compiland` matched. Every row of
a compiland whose owner text differed from that one winning string was silently dropped from
`bytes_real_code_only`, and its 1-byte rows were dropped from `one_byte_rows` with it. Both feed the
standing planning rule (batch size = bytes_real_code_only MINUS one_byte_rows) and both were wrong in
the same direction, so every batch planned from that file was planned short. Here the aggregates come
from the same row list the packet publishes, and verify_packet() asserts the arithmetic instead of
trusting it.

Hard rules honored: reads only. No compile, no build cache, no status.json/src/include/golden write.
"""
import argparse, collections, glob, io, json, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STATUS = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")
BUCKETS = ("INIT", "PLACEHOLDER", "REAL_CODE", "THIRD_PARTY")
EVAL_ORDER = ["THIRD_PARTY", "PLACEHOLDER", "INIT", "REAL_CODE"]


# ---------------------------------------------------------------- selection
def is_placed(row):
    """This population is rows whose ledger `src` is empty/absent. Measured forms in the live
    ledger: 'src/<dir>/<file>.cpp' (3021), '' (2138), absent (147). Non-blank = placed."""
    return bool(str(row.get("src") or "").strip())


def load_status(path=STATUS):
    with io.open(path, encoding="utf-8-sig") as fh:
        return json.load(fh)


def population(status):
    return {a: r for a, r in status["functions"].items()
            if r.get("state") == "IDENTIFIED" and not is_placed(r)}


# ---------------------------------------------------------------- normalization
CPP_TOKEN = re.compile(r"[A-Za-z0-9_ ]*\.cpp")

# Two owner strings whose derived key in the shipped packet is the whole prose phrase rather than
# the last .cpp token. Kept verbatim so regeneration reproduces the shipped rows[]; both are
# documented in the packet as keys that must NOT be used for batching.
COMPILAND_KEY_OVERRIDES = {
    "unattributed (boundary gap between Menu.cpp and NetworkControl.cpp)":
        "boundary gap between Menu.cpp and NetworkControl.cpp",
    "none (Play Movie.cpp AND Renderer.cpp callers)":
        "Play Movie.cpp AND Renderer.cpp",
}


def compiland_of(owner):
    """"the .cpp named in owner (last .cpp token outside a src/ path), else owner verbatim". The
    char class deliberately keeps the leading space and any hex neighbourhood prefix, which is what
    the shipped packet stored (' 0x4b14e0 Network.cpp' for an unattributed-bracket owner)."""
    if owner in COMPILAND_KEY_OVERRIDES:
        return COMPILAND_KEY_OVERRIDES[owner]
    hits = [h for h in CPP_TOKEN.findall(owner or "") if not h.strip().startswith("src/")]
    return hits[-1] if hits else (owner or "")


def parse_size(value):
    """Ledger pc_size is a STRING ('0x1e'); 32 rows in the shipped packet spell it with uppercase
    letters. Parse defensively; None when the field is not a size at all."""
    if isinstance(value, bool):
        return None
    if isinstance(value, int):
        return value
    s = str(value or "").strip()
    if not s:
        return None
    try:
        return int(s, 16) if s.lower().startswith("0x") else int(s, 0)
    except ValueError:
        return None


# ------------------------------------------- accounted spans / nested-row accounting
# .text of the retail PE, from its own section table (measured 2026-10-18 through
# tools/audit_golden_target.RetailPE on docs/reference/LR2/LEGO Racers 2.exe): va 0x00401000,
# hi 0x0052fa00, VIRTUAL size 1,235,464. The RAW size (1,236,992) covers file padding past the last
# virtual byte, so the VIRTUAL size is the one used here -- ledger rows are virtual-address spans.
TEXT_START, TEXT_END, TEXT_VSIZE = 0x00401000, 0x0052fa00, 1235464

# Ledger states whose BYTES are already accounted for: they are attributed to a vendor blob, so no
# remaining-work total may count them a second time.
ACCOUNTED_STATES = ("VENDORED",)
HEXKEY = re.compile(r"^0[xX][0-9a-fA-F]+$")


def key_addr(key):
    """'0x004a2360#sFileName' -> 0x4a2360. Ledger keys are addresses but some carry a '#' annotation;
    a key whose base is not an address has no span. Measured: 2 such keys in the 2026-10-18 ledger
    (0x004a2320#sFileName, 0x004a2360#sFileName), both DONE duplicates of their plain key."""
    base = str(key).split("#")[0].strip()
    return int(base, 16) if HEXKEY.match(base) else None


def span_of(key, size):
    a, s = key_addr(key), parse_size(size)
    if a is None or s is None or s <= 0:
        return None
    return (a, a + s)


def is_work_row(row):
    """A ledger row is REMAINING WORK iff it is in this packet's population: state IDENTIFIED with no
    src. Everything else (DONE / REIMPLEMENTED / VENDORED / IDENTIFIED-with-src) is accounted for
    somewhere else already."""
    return str(row.get("state") or "") == "IDENTIFIED" and not is_placed(row)


def ledger_spans(status):
    out = []
    for k, r in status["functions"].items():
        sp = span_of(k, r.get("pc_size"))
        if sp:
            out.append({"addr": k, "state": str(r.get("state") or ""), "start": sp[0],
                        "end": sp[1], "bytes": sp[1] - sp[0], "vendor": str(r.get("vendor") or ""),
                        "work": is_work_row(r)})
    out.sort(key=lambda d: (d["start"], -d["bytes"]))
    return out


def accounted_spans(status):
    """Ledger spans whose bytes are ALREADY accounted for, so they can never be remaining work:
      (a) every row whose state is VENDORED -- a vendor blob (e.g. the static CRT at 0x0051a098), and
      (b) every "blob" row -- a row that strictly encloses at least one other ledger row -- whose own
          state is not remaining work.
    (b) is what generalizes the rule beyond the VENDORED spelling: a span that owns other rows and is
    itself not work has already had those bytes attributed."""
    spans = ledger_spans(status)
    enclosed = collections.Counter()
    for i, a in enumerate(spans):
        for j, b in enumerate(spans):
            if i != j and a["start"] <= b["start"] and b["end"] <= a["end"] and a["bytes"] > b["bytes"]:
                enclosed[i] += 1
    out = []
    for i, a in enumerate(spans):
        kinds = [k for k, hit in (("VENDORED", a["state"] in ACCOUNTED_STATES),
                                  ("BLOB", enclosed[i] > 0 and not a["work"])) if hit]
        if kinds:
            d = dict(a)
            d["kind"] = "+".join(kinds)
            d["covers_rows"] = enclosed[i]
            out.append(d)
    out.sort(key=lambda d: (d["start"], -d["bytes"]))
    return out


def nesting_map(status, spans=None):
    """{ledger key (lowercased): the tightest accounted span that FULLY contains that row's span}.
    Overlap-without-containment is NOT nesting; it is reported separately by nesting_census()."""
    spans = accounted_spans(status) if spans is None else spans
    nest = {}
    for r in ledger_spans(status):
        best = None
        for s in spans:
            if s["addr"] == r["addr"]:
                continue
            if s["start"] <= r["start"] and r["end"] <= s["end"] and s["bytes"] > r["bytes"]:
                if best is None or s["bytes"] < best["bytes"]:
                    best = s
        if best is not None:
            nest[r["addr"].lower()] = best
    return nest


def packet_nesting(rows, spans):
    """{row addr key: the tightest accounted span that fully contains that row's own span}, judged
    from each row's address + pc_size. This is deliberately NOT the ledger-keyed nesting_map(): a
    published row must be caught sitting inside an accounted span even when the ledger has no row at
    its address (an injected or newly-added row), which is exactly the case a ledger-keyed lookup
    cannot see."""
    out = {}
    for r in rows:
        sp = span_of(r.get("addr"), r.get("pc_size"))
        if sp is None:
            continue
        a, end = sp
        best = None
        for s in spans:
            if str(s["addr"]).lower() == str(r["addr"]).lower():
                continue
            if s["start"] <= a and end <= s["end"] and s["bytes"] > (end - a):
                if best is None or s["bytes"] < best["bytes"]:
                    best = s
        if best is not None:
            out[r["addr"]] = best
    return out


def nesting_census(status, spans=None):
    """Tree-wide measurement, every ledger row regardless of state -- the census the accounting rule
    is based on. Returns counts only, no row list."""
    spans = accounted_spans(status) if spans is None else spans
    rows = ledger_spans(status)
    nested = {}
    partial = []
    for r in rows:
        encl = [s for s in spans if s["addr"] != r["addr"] and s["start"] <= r["start"]
                and r["end"] <= s["end"] and s["bytes"] > r["bytes"]]
        if encl:
            nested[r["addr"]] = min(encl, key=lambda s: s["bytes"])
        else:
            for s in spans:
                if s["addr"] == r["addr"]:
                    continue
                if s["start"] < r["end"] and r["start"] < s["end"]:
                    partial.append((r["addr"], s["addr"],
                                    min(r["end"], s["end"]) - max(r["start"], s["start"])))
    work = [k for k in nested if is_work_row(status["functions"][k])]
    return {
        "rows_with_spans": len(rows),
        "accounted_spans": len(spans),
        "accounted_span_bytes": sum(s["bytes"] for s in spans),
        "rows_nested_in_an_accounted_span": len(nested),
        "rows_nested_in_an_accounted_span_bytes": sum(
            parse_size(status["functions"][k].get("pc_size")) or 0 for k in nested),
        "nested_work_rows": len(work),
        "nested_work_bytes": sum(parse_size(status["functions"][k].get("pc_size")) or 0 for k in work),
        "partial_overlaps_with_accounted_spans": len(partial),
        "partial_overlap_bytes": sum(b for _, _, b in partial),
        "blob_spans_outside_text": sum(1 for s in spans
                                       if s["start"] < TEXT_START or s["end"] > TEXT_END),
    }


def row_work_bytes(r):
    """Remaining-work bytes of a packet row. A row whose WHOLE span sits inside an already-accounted
    span (a `nested_in` label) is a LABEL on those bytes, not new work: it stays in rows[] so its
    name/owner/vendor stay attributable, and contributes 0 to every remaining-work total."""
    return 0 if str(r.get("nested_in") or "").strip() else (parse_size(r["pc_size"]) or 0)


def is_nested_row(r):
    return bool(str(r.get("nested_in") or "").strip())


# ---------------------------------------------------------------- classifier
TP_TOKENS = ("strmbase", "directshow baseclasses", "dxsdk", "xiph libogg", "libvorbis",
             "third-party static lib", "msvc 6.0 crt", "widestring lib", "_purecall")
I2_TOKENS = ("load-time", "dynamic-initial", "dynamic initial", "__sinit", "__global__i",
             "initterm", "static-init", "static init", "_$e<", "init = sinit", "sinitcobject")
I3_TOKENS = ("crt dynamic-initial", "dynamic-initializer body", "dynamic initializer",
             "__sinit_", "initterm", "static-initializer stub")
I4_TOKEN = "class-registration constructor"
ASSIGN_INIT = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*\s*=")
# The identity guard for I3. Evidence routinely describes a NEIGHBOURING initializer, so an INIT
# filing that rests on evidence alone requires a ps2_name that is NOT a function signature.
SIGNATURE = re.compile(r"^(?:[A-Za-z_~][A-Za-z0-9_]*::)?~?[A-Za-z_~][A-Za-z0-9_]*(?:<[^>]*>)?\s*\(")


def is_init_record(name):
    """Assignment-shaped initializer record: begins 'init', or '<ident> = ... load-time initializer'."""
    n = (name or "").strip()
    if n.lower().startswith("init"):
        return True
    return bool(ASSIGN_INIT.match(n)) and "load-time initializer" in n.lower()


def classify(owner, ps2_name, evidence):
    """Returns (bucket, rule). Fixed evaluation order: THIRD_PARTY, PLACEHOLDER, INIT, REAL_CODE."""
    o = (owner or "").lower()
    n = ps2_name or ""
    nl = n.lower()
    ev = (evidence or "").lower()

    # T1: an affirmative third-party attribution. "unattributed ..." / "NOT an attestation" is a
    # band or bracket inference, never an attribution, and is excluded.
    if not (o.startswith("unattributed") or "not an attestation" in o):
        if any(t in o for t in TP_TOKENS):
            return "THIRD_PARTY", "T1"

    # P1, with its two suppressions (an assignment-shaped init record, or a placeholder NAME).
    if ("noname" in nl or "placeholder" in nl
            or "pad (alignment filler" in o or "not a function" in o):
        if not (is_init_record(n) or "[local placeholder" in nl):
            return "PLACEHOLDER", "P1"

    if is_init_record(n):
        return "INIT", "I1"
    if any(t in nl for t in I2_TOKENS):
        return "INIT", "I2"
    if I4_TOKEN in ev:
        return "INIT", "I4"
    if any(t in ev for t in I3_TOKENS) and not SIGNATURE.match(n.strip()):
        return "INIT", "I3"
    return "REAL_CODE", "R1"




# ---------------------------------------------------------------- src/ cross-check
ADDR_LITERAL = re.compile(r"0x00[0-9a-fA-F]{6}")


def harvest_src_mentions():
    """address -> set of src/*.cpp that carry a DEFINITION marker for it (via check_dup_addr, the
    sanctioned harvester), and address -> set of src/*.cpp that mention the literal in prose only."""
    sys.path.insert(0, os.path.join(ROOT, "tools"))
    import check_dup_addr
    def_marked = {a: set(v) for a, v in check_dup_addr.harvest_src().items()}
    mentions = collections.defaultdict(set)
    src_root = os.path.join(ROOT, "src")
    for path in glob.glob(os.path.join(src_root, "**", "*.cpp"), recursive=True):
        rel = path[len(ROOT) + 1:].replace(os.sep, "/")
        try:
            with io.open(path, encoding="utf-8", errors="replace") as fh:
                text = fh.read()
        except OSError:
            continue
        for lit in set(ADDR_LITERAL.findall(text)):
            mentions[lit.lower()].add(rel)
    for a, files in def_marked.items():
        mentions[a] -= files
    return def_marked, mentions


def tu_homes(status):
    """compiland name -> the src file that already holds a PLACED row of the same compiland name.
    Repo filenames do not match oracle compiland names, so this ledger-derived map is the only
    reliable mapping; where placed rows of one compiland sit in several files the most common wins."""
    tally = collections.defaultdict(collections.Counter)
    for addr, row in status["functions"].items():
        src = str(row.get("src") or "").strip()
        if not src:
            continue
        tally[compiland_of(row.get("owner", ""))][src] += 1
    return {cu: files.most_common(1)[0][0] for cu, files in tally.items()}


# ---------------------------------------------------------------- build
def build_rows(status, pop=None):
    pop = population(status) if pop is None else pop
    nest = nesting_map(status)
    def_marked, mentions = harvest_src_mentions()
    homes = tu_homes(status)
    rows = []
    for addr in sorted(pop, key=lambda a: a.split("#")[0].lower()):
        row = pop[addr]
        owner = row.get("owner", "")
        cu = compiland_of(owner)
        bucket, rule = classify(owner, row.get("ps2_name", ""), row.get("evidence", ""))
        rows.append({
            "addr": addr,
            "owner": owner,
            "bucket": bucket,
            "rule": rule,
            "pc_size": row.get("pc_size", ""),
            "has_ps2_twin": bool(str(row.get("ps2_addr") or "").strip()),
            "compiland": cu,
            "tu_home": homes.get(cu, ""),
            "ps2_name": row.get("ps2_name", ""),
            "def_marked_in": sorted(def_marked.get(addr.lower(), ())),
            "mentioned_in": sorted(mentions.get(addr.lower(), ())),
            # nested_in: the ledger key of the accounted span that already owns this row's bytes,
            # "" when the row stands on unaccounted bytes. See row_work_bytes().
            "nested_in": nest[addr.lower()]["addr"] if addr.lower() in nest else "",
            "nested_in_kind": nest[addr.lower()]["kind"] if addr.lower() in nest else "",
            "nested_in_vendor": nest[addr.lower()]["vendor"] if addr.lower() in nest else "",
        })
    return rows


def aggregate(rows):
    """Per-compiland entries. EVERY number here is a sum or a count over the same `rows` list the
    packet publishes -- that is the whole point of this rewrite."""
    by_cu = collections.defaultdict(list)
    for r in rows:
        by_cu[r["compiland"]].append(r)
    entries = []
    for cu, group in by_cu.items():
        work = [r for r in group if not is_nested_row(r)]
        e = {"compiland": cu, "total": len(group)}
        for b in BUCKETS:
            e[b] = sum(1 for r in group if r["bucket"] == b)
        # COUNTS stay gross (a nested row is still a labeled row); BYTES go net (see row_work_bytes).
        e["work_rows"] = len(work)
        e["nested_rows"] = len(group) - len(work)
        e["bytes"] = sum(row_work_bytes(r) for r in group)
        e["bucket_bytes"] = {b: sum(row_work_bytes(r) for r in group if r["bucket"] == b)
                             for b in BUCKETS}
        e["bucket_bytes_gross"] = {b: sum(parse_size(r["pc_size"]) or 0 for r in group
                                          if r["bucket"] == b) for b in BUCKETS}
        rc = [r for r in group if r["bucket"] == "REAL_CODE"]
        rc1 = [r for r in rc if not is_nested_row(r) and (parse_size(r["pc_size"]) or 0) == 1]
        e["bytes_all_rows"] = sum(parse_size(r["pc_size"]) or 0 for r in group)
        e["bytes_nested_excluded"] = e["bytes_all_rows"] - e["bytes"]
        e["bytes_real_code_only"] = sum(row_work_bytes(r) for r in rc)
        # one_byte_rows keeps its published meaning (1-byte rows anywhere in the compiland); the
        # REAL_CODE-only pair is what the planning rule actually wants, spelled out so the two are
        # never conflated again.
        e["one_byte_rows"] = sum(1 for r in group if (parse_size(r["pc_size"]) or 0) == 1)
        e["one_byte_rows_real_code"] = len(rc1)
        e["bytes_real_code_only_minus_one_byte"] = e["bytes_real_code_only"] - len(rc1)
        e["existing_tu_home"] = next((r["tu_home"] for r in group if r["tu_home"]), None)
        entries.append(e)
    entries.sort(key=lambda e: (-e["total"], -e["bytes"], e["compiland"]))
    return entries


# ---------------------------------------------------------------- verification
class PacketAssert(Exception):
    pass


def verify_packet(packet):
    """Re-derive every aggregate from packet['rows'] and refuse to ship a packet whose own numbers
    do not add up. This is the assertion the shipped file lacked: the derived fields were computed
    from a different row set than the one published alongside them, and nothing noticed."""
    rows = packet["rows"]
    fails = []

    def need(cond, msg):
        if not cond:
            fails.append(msg)

    sizes = {}
    for r in rows:
        s = parse_size(r["pc_size"])
        sizes[r["addr"]] = s
        need(s is not None, "row %s has unparseable pc_size %r" % (r["addr"], r["pc_size"]))

    # 1. population level
    bc = collections.Counter(r["bucket"] for r in rows)
    for b in BUCKETS:
        need(packet["bucket_counts"].get(b) == bc[b],
             "bucket_counts[%s] %s != row count %s" % (b, packet["bucket_counts"].get(b), bc[b]))
    need(sum(packet["bucket_counts"].values()) == len(rows),
         "bucket_counts sum %s != %d rows" % (sum(packet["bucket_counts"].values()), len(rows)))
    rc = collections.Counter(r["rule"] for r in rows)
    for k, v in rc.items():
        need(packet["rule_counts"].get(k) == v,
             "rule_counts[%s] %s != row count %s" % (k, packet["rule_counts"].get(k), v))
    # Every remaining-work total is NET of nested bytes: a row whose whole span sits inside an
    # already-accounted span is a label on those bytes, not work (row_work_bytes). GROSS row sums
    # stay published next to them so nothing is silently lost. A v1 packet whose rows carry no
    # nested_in reduces to net == gross, so this stays backward compatible.
    bt = {k: parse_size(v) for k, v in packet["bucket_byte_totals"].items()}
    bg = packet.get("bucket_bytes_gross", {})
    for b in BUCKETS:
        net = sum(row_work_bytes(r) for r in rows if r["bucket"] == b)
        gross = sum(sizes[r["addr"]] or 0 for r in rows if r["bucket"] == b)
        need(bt.get(b) == net,
             "bucket_byte_totals[%s] %s != remaining-work (net) row sum %s: %s of nested bytes are "
             "being counted as new work although an accounted span already owns them"
             % (b, packet["bucket_byte_totals"].get(b), "0x%x" % net, "0x%x" % (gross - net)))
        if bg:
            need(parse_size(bg.get(b)) == gross,
                 "bucket_bytes_gross[%s] %s != gross row sum %s" % (b, bg.get(b), "0x%x" % gross))
    total_net = sum(row_work_bytes(r) for r in rows)
    need(bt.get("TOTAL") == total_net,
         "bucket_byte_totals[TOTAL] %s != remaining-work (net) row sum %s"
         % (packet["bucket_byte_totals"].get("TOTAL"), "0x%x" % total_net))
    need(bt["TOTAL"] == sum(bt[b] for b in BUCKETS),
         "bucket_byte_totals TOTAL != sum of the four bucket totals")
    if bg:
        need(parse_size(bg.get("TOTAL")) == sum(sizes[r["addr"]] or 0 for r in rows),
             "bucket_bytes_gross[TOTAL] != gross row sum")
        need(parse_size(bg["TOTAL"]) - bt["TOTAL"]
             == sum(sizes[r["addr"]] or 0 for r in rows if is_nested_row(r)),
             "gross minus net != bytes of the nested rows")
    wrc = packet.get("bucket_work_row_counts")
    if wrc:
        for b in BUCKETS:
            need(wrc.get(b) == sum(1 for r in rows if r["bucket"] == b and not is_nested_row(r)),
                 "bucket_work_row_counts[%s] != net row count" % b)

    # 2. per-compiland level, over ALL compilands (not just the published top 20)
    by_cu = collections.defaultdict(list)
    for r in rows:
        by_cu[r["compiland"]].append(r)
    all_entries = {e["compiland"]: e for e in packet["all_compilands"]}
    need(len(all_entries) == len(by_cu),
         "all_compilands has %d entries for %d distinct compiland keys" % (len(all_entries), len(by_cu)))
    for cu, group in by_cu.items():
        e = all_entries.get(cu)
        need(e is not None, "compiland %r missing from all_compilands" % cu)
        if e is None:
            continue
        need(e["total"] == len(group), "%s total %s != %d rows" % (cu, e["total"], len(group)))
        for b in BUCKETS:
            need(e[b] == sum(1 for r in group if r["bucket"] == b),
                 "%s %s count != row count" % (cu, b))
        # THE assertion this item exists to add: bytes == the sum of the per-bucket row sums.
        need(e["bytes"] == sum(e["bucket_bytes"][b] for b in BUCKETS),
             "%s bytes %s != sum of bucket row sums %s"
             % (cu, hex(e["bytes"]), {b: hex(e["bucket_bytes"][b]) for b in BUCKETS}))
        need(e["bytes"] == e["bytes_all_rows"] - e.get("bytes_nested_excluded", 0),
             "%s bytes %s != bytes_all_rows %s minus bytes_nested_excluded %s"
             % (cu, hex(e["bytes"]), hex(e["bytes_all_rows"]),
                hex(e.get("bytes_nested_excluded", 0))))
        need(e.get("bytes_nested_excluded", 0)
             == sum(sizes[r["addr"]] or 0 for r in group if is_nested_row(r)),
             "%s bytes_nested_excluded %s != bytes of its nested rows" % (cu,
              hex(e.get("bytes_nested_excluded", 0))))
        need(e.get("work_rows", e["total"]) + e.get("nested_rows", 0) == e["total"],
             "%s work_rows + nested_rows != total" % cu)
        for b in BUCKETS:
            if "bucket_bytes_gross" in e:
                need(e["bucket_bytes_gross"][b]
                     == sum(sizes[r["addr"]] or 0 for r in group if r["bucket"] == b),
                     "%s bucket_bytes_gross[%s] != gross row sum" % (cu, b))
                need(e["bucket_bytes_gross"][b] >= e["bucket_bytes"][b],
                     "%s bucket_bytes_gross[%s] < net bucket_bytes[%s]" % (cu, b, b))
        need(e["bytes_real_code_only"] == e["bucket_bytes"]["REAL_CODE"],
             "%s bytes_real_code_only %s != REAL_CODE row sum %s"
             % (cu, hex(e["bytes_real_code_only"]), hex(e["bucket_bytes"]["REAL_CODE"])))
        need(e["one_byte_rows"] == sum(1 for r in group if (sizes[r["addr"]] or 0) == 1),
             "%s one_byte_rows %s != row count with pc_size==1" % (cu, e["one_byte_rows"]))
        need(e["one_byte_rows_real_code"]
             == sum(1 for r in group if r["bucket"] == "REAL_CODE" and not is_nested_row(r)
                    and (sizes[r["addr"]] or 0) == 1),
             "%s one_byte_rows_real_code != REAL_CODE work rows with pc_size==1" % cu)
        need(e["bytes_real_code_only_minus_one_byte"]
             == e["bytes_real_code_only"] - e["one_byte_rows_real_code"],
             "%s bytes_real_code_only_minus_one_byte != bytes_real_code_only - one_byte_rows_real_code" % cu)
        # 3. the cross-check that would have caught the shipped defect outright: a derived field may
        #    never be smaller than the bucket it claims to summarize.
        need(e["bytes_real_code_only"] <= e["bytes"], "%s bytes_real_code_only > bytes" % cu)

    # 4. top20 is a slice of all_compilands, not a second computation
    for t in packet["top20_compilands"]:
        a = all_entries[t["compiland"]]
        for k in ("total", "bytes", "bytes_all_rows", "bytes_real_code_only", "one_byte_rows",
                  "one_byte_rows_real_code", "bytes_real_code_only_minus_one_byte"):
            need(t[k] == a[k], "top20 %s: %s disagrees with all_compilands" % (t["compiland"], k))
    if fails:
        raise PacketAssert("%d assertion(s) failed:\n  " % len(fails) + "\n  ".join(fails[:40]))
    return len(fails)



# ------------------------------------------- nested-row accounting (the cross-bucket rule)
NESTING_RULE = (
    "A ledger row whose WHOLE span sits inside a span that is already accounted for (a VENDORED "
    "blob, or any blob row that owns other rows and is not itself remaining work) is a LABEL on "
    "those bytes, not new work. The row stays published -- rows[], bucket_counts, its compiland "
    "entry and every name/owner/vendor field -- so attribution is untouched; its bytes leave every "
    "remaining-work total (bucket_byte_totals, TOTAL, per-compiland bytes / bucket_bytes / "
    "bytes_real_code_only / bytes_real_code_only_minus_one_byte). The gross row sums stay published "
    "next to the net totals (bucket_bytes_gross, bytes_all_rows, bytes_nested_excluded), and "
    "check_nesting_accounting() re-derives the whole thing from the LEDGER so a packet cannot hide "
    "nesting by omitting the metadata.")


def build_nested_accounting(status):
    """What the rule did to this population, measured against the ledger: which rows are labels, how
    many bytes left the totals, and the tree-wide census the rule is derived from."""
    spans = accounted_spans(status)
    nest = nesting_map(status, spans)
    pop = population(status)
    labeled = []
    for k in sorted(pop, key=lambda a: (key_addr(a) or 0, a)):
        if k.lower() in nest:
            s = nest[k.lower()]
            labeled.append({"addr": k, "pc_size": pop[k].get("pc_size", ""),
                            "bytes_excluded": parse_size(pop[k].get("pc_size")) or 0,
                            "nested_in": s["addr"], "nested_in_kind": s["kind"],
                            "nested_in_state": s["state"],
                            "nested_in_span": "%s..%s" % (hex(s["start"]), hex(s["end"])),
                            "nested_in_vendor": s["vendor"],
                            "nested_in_covers_rows": s["covers_rows"]})
    return {
        "rule": NESTING_RULE,
        "nested_work_rows": len(labeled),
        "nested_work_bytes": "0x%x" % sum(r["bytes_excluded"] for r in labeled),
        "rows": labeled,
        "accounted_span_count": len(spans),
        "accounted_span_bytes": "0x%x" % sum(s["bytes"] for s in spans),
        "accounted_spans": [{"addr": s["addr"], "kind": s["kind"], "state": s["state"],
                             "span": "%s..%s" % (hex(s["start"]), hex(s["end"])),
                             "bytes": "0x%x" % s["bytes"], "covers_rows": s["covers_rows"],
                             "vendor": s["vendor"]} for s in spans],
        "tree_wide_census": nesting_census(status, spans),
        "text_reference": {"section": ".text", "start": hex(TEXT_START), "end": hex(TEXT_END),
                           "virtual_size": TEXT_VSIZE,
                           "note": "the PE section table's VIRTUAL size is used, not the raw size "
                                   "(raw 1,236,992 includes file padding past the last virtual byte)"},
    }


def check_nesting_accounting(packet, status):
    """The check the per-bucket arithmetic cannot be. verify_packet() asserts each bucket's bytes
    equal the sum of its OWN rows -- and that stays true when a row's bytes also live inside a
    VENDORED blob, because the row is counted in exactly one bucket. The double count is CROSS
    bucket: work totals and accounted totals cover the same bytes. So this check takes the LEDGER as
    ground truth, re-derives nesting itself, and fails when (a) a packet hides or invents a nested
    label, (b) any remaining-work total includes bytes an accounted span already owns, or (c) a row
    only PARTIALLY overlaps an accounted span (those bytes need a human split, never auto-exclusion).
    Returns a list of failure strings; empty means PASS."""
    rows = packet["rows"]
    spans = accounted_spans(status)
    nest = packet_nesting(rows, spans)
    sizes = {}
    for r in rows:
        sizes[r["addr"]] = parse_size(r["pc_size"])
    fails = []

    def nested_bytes(sub):
        return sum(sizes[r["addr"]] or 0 for r in sub if r["addr"] in nest)

    # (a) the packet must declare exactly what the ledger says
    for r in rows:
        want = nest.get(r["addr"])
        declared = str(r.get("nested_in") or "").strip()
        if want is not None and declared != want["addr"]:
            fails.append("NESTING HIDDEN: row %s (0x%x) sits entirely inside accounted span %s "
                         "[%s, 0x%x..0x%x] but declares nested_in=%r; 0x%x of its bytes are being "
                         "counted as remaining work"
                         % (r["addr"], sizes[r["addr"]] or 0, want["addr"], want["kind"],
                            want["start"], want["end"], declared, sizes[r["addr"]] or 0))
        elif want is None and declared:
            fails.append("NESTING INVENTED: row %s declares nested_in=%s but no accounted span "
                         "contains its span" % (r["addr"], declared))

    # (b1) population byte totals
    bt = packet.get("bucket_byte_totals", {})
    for b in BUCKETS:
        sub = [r for r in rows if r["bucket"] == b]
        nb = nested_bytes(sub)
        exp = sum(sizes[r["addr"]] or 0 for r in sub) - nb
        if parse_size(bt.get(b)) != exp:
            fails.append("DOUBLE-COUNT bucket_byte_totals[%s] = %s, expected net 0x%x (gross 0x%x "
                         "minus 0x%x of bytes already inside an accounted span: %s)"
                         % (b, bt.get(b), exp, sum(sizes[r["addr"]] or 0 for r in sub), nb,
                            ",".join(r["addr"] for r in sub
                                     if str(r["addr"]).lower() in nest) or "-"))
    nb_all = nested_bytes(rows)
    exp_all = sum(sizes[r["addr"]] or 0 for r in rows) - nb_all
    if parse_size(bt.get("TOTAL")) != exp_all:
        fails.append("DOUBLE-COUNT bucket_byte_totals[TOTAL] = %s, expected net 0x%x (gross 0x%x "
                     "minus 0x%x nested)" % (bt.get("TOTAL"), exp_all,
                                             sum(sizes[r["addr"]] or 0 for r in rows), nb_all))

    # (b2) per-compiland remaining-work totals
    by_cu = collections.defaultdict(list)
    for r in rows:
        by_cu[r["compiland"]].append(r)
    for e in packet.get("all_compilands", []):
        group = by_cu.get(e["compiland"])
        if group is None:
            continue
        nb = nested_bytes(group)
        if parse_size(e.get("bytes")) != sum(sizes[r["addr"]] or 0 for r in group) - nb:
            fails.append("DOUBLE-COUNT %s: bytes %s != net row sum 0x%x (0x%x of it is nested in an "
                         "accounted span)" % (e["compiland"], e.get("bytes"),
                                              sum(sizes[r["addr"]] or 0 for r in group) - nb, nb))
        rc = [r for r in group if r["bucket"] == "REAL_CODE"]
        if parse_size(e.get("bytes_real_code_only")) != (sum(sizes[r["addr"]] or 0 for r in rc)
                                                        - nested_bytes(rc)):
            fails.append("DOUBLE-COUNT %s: bytes_real_code_only %s != net REAL_CODE row sum"
                         % (e["compiland"], e.get("bytes_real_code_only")))

    # (c) partial overlap is NOT a label -- it needs a human split, so it must be loud
    census = nesting_census(status, spans)
    if census["partial_overlaps_with_accounted_spans"]:
        fails.append("PARTIAL OVERLAP: %d rows overlap an accounted span without being inside it "
                     "(0x%x bytes); they stay counted, and need a human extent split"
                     % (census["partial_overlaps_with_accounted_spans"],
                        census["partial_overlap_bytes"]))
    if census["blob_spans_outside_text"]:
        fails.append("%d accounted spans lie outside .text %s..%s -- a data blob must not be used "
                     "to exclude work bytes" % (census["blob_spans_outside_text"],
                                                hex(TEXT_START), hex(TEXT_END)))
    return fails

# ---------------------------------------------------------------- packet
FIELD_SEMANTICS = {
    "has_ps2_twin": "true iff the row carries a non-empty ps2_addr (a measured PS2 oracle address). A "
                    "ps2_name alone is NOT a twin: for these rows ps2_name is often a prose description.",
    "compiland": "the .cpp named in owner (last .cpp token outside a src/ path), else owner verbatim. "
                 "For unattributed-bracket owners the key is a prose fragment (e.g. ' 0x4b14e0 "
                 "Network.cpp') and must NOT be used for batching.",
    "def_marked_in": "src/*.cpp whose definition marker carries this address, via tools/check_dup_addr.py "
                     "harvest_src(). Non-empty means the body is already written -> the row is misrouted.",
    "mentioned_in": "other src/*.cpp mentioning the literal 0x00...... in prose only. Prose is not a "
                    "definition, so these need a human pass and are NOT counted as misrouted.",
    "tu_home": "the src/ file that already holds a placed (src-assigned) row for this same compiland "
               "name; \"\" means no row of this compiland is placed anywhere in the ledger.",
    "pc_size": "copied verbatim from the ledger row; some rows spell the hex with uppercase letters, "
               "no normalization applied. Aggregate code must parse it (see parse_size).",
    "nested_in": "the ledger key of an ALREADY ACCOUNTED span (state VENDORED, or a blob row that "
                 "owns other rows and is not itself work) that fully contains this row's span; \"\" "
                 "means the row stands on unaccounted bytes. A nested row is a LABEL on accounted "
                 "bytes, not new work: it stays in rows[] and in every COUNT, and contributes 0 to "
                 "every byte total. See nested_accounting and row_work_bytes.",
    "net_vs_gross": "COUNTS are gross (labels), BYTES are net (remaining work). The gross byte sums "
                    "stay published as bucket_bytes_gross / bytes_all_rows / bucket_bytes_gross, and "
                    "bytes_nested_excluded is exactly gross minus net. bucket_work_row_counts is the "
                    "net row count that matches the net byte totals.",
    "top20_bytes": "\"bytes\" and \"bytes_all_rows\" are the sum of pc_size over ALL rows of that "
                   "compiland. \"bytes_real_code_only\" is the sum over its REAL_CODE rows only. "
                   "Size a batch from bytes_real_code_only_minus_one_byte, NEVER from \"bytes\".",
    "one_byte_rows": "rows in that compiland with pc_size == 1, over ALL buckets. 1-byte 0xc3 rows are "
                     "the MSVC-6 atexit-terminator population (queue item "
                     "hk-decide-int3-terminator-stubs-217); they are not implementable work. "
                     "one_byte_rows_real_code is the same count restricted to REAL_CODE, and "
                     "bytes_real_code_only_minus_one_byte is the planning quantity.",
    "fixed_2026-10-18": "bytes_real_code_only and one_byte_rows in the ORIGINAL file were aggregated "
                        "per raw `owner` string instead of per compiland, so every row of a compiland "
                        "whose owner text differed from one winning string was dropped from both. "
                        "Recomputed 2026-10-18 by tools/nosrc_triage.py (queue item "
                        "hk-fix-nosrc-triage-byte-arithmetic); verify_packet() now asserts "
                        "bytes == sum(bucket row sums) for every compiland and TOTAL == sum of bucket "
                        "totals for the population.",
}

BUCKET_RULES = {
    "THIRD_PARTY": "T1 - owner (for these rows the OG .obj/lib name, never a person) affirmatively "
                   "names a third-party static lib: strmbase | DirectShow baseclasses | DXSDK | Xiph "
                   "libogg | libvorbis | \"third-party static lib\" | MSVC 6.0 CRT | widestring lib | "
                   "_purecall. Rows whose owner starts with \"unattributed\" or contains \"NOT an "
                   "attestation\" are EXCLUDED (band/bracket inference is not an attribution).",
    "PLACEHOLDER": "P1 - ps2_name contains NoName or placeholder, or owner contains \"PAD (alignment "
                   "filler\"/\"not a function\". Suppressed when (a) ps2_name is an assignment-shaped "
                   "initializer record (begins \"init\", or \"<ident> = ... load-time initializer\"), "
                   "or (b) ps2_name says \"[LOCAL PLACEHOLDER\" -- that phrase marks a placeholder NAME, "
                   "not a placeholder construct.",
    "INIT": "I1 ps2_name is an assignment-shaped init record: begins with \"init\", or \"<ident> = ... "
            "load-time initializer\". I2 ps2_name contains load-time | dynamic-initial | dynamic initial "
            "| __sinit | __GLOBAL__I | initterm | static-init | static init | _$E< | init = sInit | "
            "sInitCObject. I4 evidence names THIS body a CRT-table class-registration ctor (beats the "
            "signature guard). I3 evidence quotes a dynamic-initializer body AND ps2_name is not a "
            "function signature (identity guard: evidence routinely describes a NEIGHBOURING initializer).",
    "REAL_CODE": "R1 - none of the above. Evaluated last.",
}


def build_packet(status, produced_by, generated):
    rows = build_rows(status)
    entries = aggregate(rows)
    top = entries[:20]
    pop_bytes = sum(parse_size(r["pc_size"]) or 0 for r in rows)   # GROSS: every published row
    work_bytes = sum(row_work_bytes(r) for r in rows)              # NET: remaining work
    rc_rows = [r for r in rows if r["bucket"] == "REAL_CODE"]
    packet = {
        "generated": generated,
        "producer": produced_by,
        "queue_item": "hk-fix-nosrc-triage-byte-arithmetic",
        "generator": "tools/nosrc_triage.py",
        "snapshot": {
            "source": "docs/evidence/_audit/status.json",
            "status_json_rows": len(status["functions"]),
            "rows_state_IDENTIFIED": sum(1 for r in status["functions"].values()
                                         if r.get("state") == "IDENTIFIED"),
            "population_state_identified_and_no_src": len(rows),
        },
        "bucket_counts": {b: sum(1 for r in rows if r["bucket"] == b) for b in BUCKETS},
        "rule_counts": dict(collections.Counter(r["rule"] for r in rows)),
        "bucket_rules": BUCKET_RULES,
        "evaluation_order": EVAL_ORDER,
        "field_semantics": FIELD_SEMANTICS,
        "misrouted": [{"addr": r["addr"], "owner": r["owner"], "bucket": r["bucket"],
                       "def_marked_in": r["def_marked_in"], "ps2_name": r["ps2_name"]}
                      for r in rows if r["def_marked_in"]],
        "top20_compilands": top,
        "all_compilands": entries,
        "rows": rows,
        # bucket_counts stay GROSS (a nested row is still a labeled, attributable row); the byte
        # totals are NET -- they are the remaining-work measure. bucket_work_row_counts and
        # bucket_bytes_gross publish the matching gross/net pair so no number is silently dropped.
        "bucket_byte_totals": dict(
            {b: "0x%x" % (sum(row_work_bytes(r) for r in rows if r["bucket"] == b))
             for b in BUCKETS},
            TOTAL="0x%x" % work_bytes),
        "bucket_bytes_gross": dict(
            {b: "0x%x" % (sum(parse_size(r["pc_size"]) or 0 for r in rows if r["bucket"] == b))
             for b in BUCKETS},
            TOTAL="0x%x" % pop_bytes),
        "bucket_work_row_counts": dict(
            (b, sum(1 for r in rows if r["bucket"] == b and not is_nested_row(r))) for b in BUCKETS),
        "ps2_twin_by_bucket": {b: sum(1 for r in rows if r["bucket"] == b and r["has_ps2_twin"])
                               for b in BUCKETS},
        "tu_placement": {
            "rows_whose_compiland_already_has_a_placed_src_file":
                sum(1 for r in rows if r["tu_home"]),
            "rows_whose_compiland_has_no_placed_src_file":
                sum(1 for r in rows if not r["tu_home"]),
            "real_code_existing_tu": sum(1 for r in rc_rows if r["tu_home"]),
            "real_code_new_tu": sum(1 for r in rc_rows if not r["tu_home"]),
            "distinct_compilands": len(entries),
            "method": "compiland name (from owner) matched against the src/ files that ALREADY hold "
                      "rows for that same compiland name anywhere in status.json; name-based TU->file "
                      "inference from the repo file layout is NOT reliable and is not used",
        },
        "nested_accounting": build_nested_accounting(status),
        "address_mentioned_only_count": sum(1 for r in rows if r["mentioned_in"] and not r["def_marked_in"]),
        "verification": {},
    }
    verify_packet(packet)
    packet["verification"] = {
        "verify_packet": "PASS",
        "checks": ["bucket_counts == row counts", "rule_counts == row counts",
                   "bucket_byte_totals per bucket == row sum", "TOTAL == sum of bucket totals",
                   "every compiland: bytes == sum of per-bucket row sums",
                   "every compiland: bytes_real_code_only == REAL_CODE row sum",
                   "every compiland: one_byte_rows == count of rows with pc_size == 1",
                   "top20_compilands == first 20 of all_compilands",
                   "every remaining-work byte total is NET of bytes inside an accounted span "
                   "(see nested_accounting; cross-oracle proof is --check-nesting)"],
    }
    return packet


def compare_to_prior(packet, prior_path):
    """Row-level diff against the shipped packet, so a regeneration can state which change came from
    the classifier, which from ledger drift, and which from the aggregation fix."""
    prior = json.load(io.open(prior_path, encoding="utf-8-sig"))
    prows = {r["addr"]: r for r in prior["rows"]}
    nrows = {r["addr"]: r for r in packet["rows"]}
    out = {
        "prior_rows": len(prows), "new_rows": len(nrows),
        "dropped_rows": sorted(set(prows) - set(nrows)),
        "added_rows": sorted(set(nrows) - set(prows)),
        "bucket_changed": [], "rule_changed": [], "size_changed": [], "compiland_changed": [],
        "prior_stored_aggregates_wrong": 0, "prior_brc_understated_bytes": 0,
        "prior_one_byte_rows_understated": 0,
    }
    for a in sorted(set(prows) & set(nrows)):
        o, n = prows[a], nrows[a]
        if o["bucket"] != n["bucket"]:
            out["bucket_changed"].append([a, o["bucket"], n["bucket"]])
        if o["rule"] != n["rule"]:
            out["rule_changed"].append([a, o["rule"], n["rule"]])
        if str(o["pc_size"]).lower() != str(n["pc_size"]).lower():
            out["size_changed"].append([a, o["pc_size"], n["pc_size"]])
        if o["compiland"] != n["compiland"]:
            out["compiland_changed"].append([a, o["compiland"], n["compiland"]])
    # how bad was the shipped arithmetic, measured against its own published rows?
    for t in prior["top20_compilands"]:
        grp = [r for r in prior["rows"] if r["compiland"] == t["compiland"]]
        rowsum_rc = sum(parse_size(r["pc_size"]) or 0 for r in grp if r["bucket"] == "REAL_CODE")
        ones = sum(1 for r in grp if (parse_size(r["pc_size"]) or 0) == 1)
        if (parse_size(t["bytes_real_code_only"]) or 0) != rowsum_rc:
            out["prior_stored_aggregates_wrong"] += 1
            out["prior_brc_understated_bytes"] += rowsum_rc - (parse_size(t["bytes_real_code_only"]) or 0)
        if t["one_byte_rows"] != ones:
            out["prior_one_byte_rows_understated"] += 1
    return out



def prior_fix_effect(packet, prior_path):
    """Per compiland: what the shipped file stored, what its OWN rows[] add up to, and what the
    regenerated packet says. This is the justification table for every changed number."""
    prior = json.load(io.open(prior_path, encoding="utf-8-sig"))
    fixed_on_prior = {e["compiland"]: e for e in aggregate(prior["rows"])}
    now = {e["compiland"]: e for e in packet["all_compilands"]}
    rows_out = []
    for t in prior["top20_compilands"]:
        cu = t["compiland"]
        f = fixed_on_prior.get(cu)
        n = now.get(cu)
        rows_out.append({
            "compiland": cu,
            "stored_bytes_real_code_only": t["bytes_real_code_only"],
            "rowsum_real_code_over_prior_rows": "0x%x" % f["bytes_real_code_only"],
            "stored_one_byte_rows": t["one_byte_rows"],
            "rowsum_one_byte_over_prior_rows": f["one_byte_rows"],
            "stored_bytes": t["bytes"],
            "rowsum_bytes_over_prior_rows": "0x%x" % f["bytes"],
            "regenerated_bytes_real_code_only": ("0x%x" % n["bytes_real_code_only"]) if n else None,
            "regenerated_one_byte_rows": n["one_byte_rows"] if n else None,
            "regenerated_one_byte_rows_real_code": n["one_byte_rows_real_code"] if n else None,
            "regenerated_bytes_real_code_only_minus_one_byte":
                ("0x%x" % n["bytes_real_code_only_minus_one_byte"]) if n else None,
            "regenerated_total_rows": n["total"] if n else None,
        })
    return rows_out


def audit_prior(path):
    """Re-derive the per-compiland aggregates from the PRIOR packet's own rows[] and report every
    stored field that disagrees with it. This is the control of the control: it is the same
    computation verify_packet() runs, pointed at the shipped file, and it FAILS there."""
    prior = json.load(io.open(path, encoding="utf-8-sig"))
    rows = prior["rows"]
    bad = []
    for t in prior["top20_compilands"]:
        grp = [r for r in rows if r["compiland"] == t["compiland"]]
        size = lambda r: parse_size(r["pc_size"]) or 0
        rowsum = sum(size(r) for r in grp)
        rowsum_rc = sum(size(r) for r in grp if r["bucket"] == "REAL_CODE")
        ones = sum(1 for r in grp if size(r) == 1)
        d = {}
        if (parse_size(t.get("bytes")) or 0) != rowsum:
            d["bytes"] = (t.get("bytes"), "0x%x" % rowsum)
        if (parse_size(t.get("bytes_real_code_only")) or 0) != rowsum_rc:
            d["bytes_real_code_only"] = (t.get("bytes_real_code_only"), "0x%x" % rowsum_rc)
        if t.get("one_byte_rows") != ones:
            d["one_byte_rows"] = (t.get("one_byte_rows"), ones)
        if d:
            bad.append({"compiland": t["compiland"], "fields": d})
    return bad


def owner_group_proof(path):
    """Mechanism evidence for the shipped defect: for every published bucket, list the row sums of
    each raw `owner` string inside that compiland and show that the stored derived fields equal the
    sums of ONE such group. That is what a per-owner aggregation instead of a per-compiland
    aggregation looks like from the outside, and it reproduces 20/20 buckets on the shipped file."""
    prior = json.load(io.open(path, encoding="utf-8-sig"))
    out = []
    for t in prior["top20_compilands"]:
        grp = [r for r in prior["rows"] if r["compiland"] == t["compiland"]]
        groups = collections.OrderedDict()
        for r in grp:
            groups.setdefault(r["owner"], []).append(r)
        per = []
        hit_b = hit_o = None
        for owner, rs in groups.items():
            b = sum(parse_size(r["pc_size"]) or 0 for r in rs if r["bucket"] == "REAL_CODE")
            o = sum(1 for r in rs if (parse_size(r["pc_size"]) or 0) == 1)
            per.append({"owner": owner, "rows": len(rs), "real_code_bytes": "0x%x" % b,
                        "one_byte_rows": o})
            if b == (parse_size(t["bytes_real_code_only"]) or 0) and o == t["one_byte_rows"]:
                if hit_b is None:
                    hit_b = hit_o = owner
        out.append({"compiland": t["compiland"],
                    "stored_bytes_real_code_only": t["bytes_real_code_only"],
                    "stored_one_byte_rows": t["one_byte_rows"],
                    "owner_groups": per,
                    "stored_fields_match_this_single_group": hit_b})
    return out


def hand_verify(status_path, target):
    """Print every population row whose derived compiland key is exactly `target`, straight out of
    status.json, so a human can add the column by hand. Selection is done here with its own read and
    its own int() -- this is the printout a bucket claim has to be checked against."""
    status = load_status(status_path)
    rows, excluded = [], collections.Counter()
    for addr, r in status["functions"].items():
        if r.get("state") != "IDENTIFIED" or is_placed(r):
            continue
        owner = r.get("owner", "")
        hits = CPP_TOKEN.findall(owner)
        key = hits[-1] if hits else owner
        if key == target:
            ps = str(r.get("pc_size", "")).strip()
            rows.append((addr, ps, int(ps, 16), owner, (r.get("ps2_name") or "")))
        elif target in owner:
            excluded[key] += 1
    rows.sort()
    for a, ps, v, o, n in rows:
        print("   %-18s %-6s(%6d)  owner=%r" % (a, ps, v, o[:60]))
    total = sum(x[2] for x in rows)
    ones = [x for x in rows if x[2] == 1]
    print("%s: %d rows, all-rows bytes %d = 0x%x, one-byte rows %d (%s)"
          % (target, len(rows), total, total, len(ones), " ".join(x[0] for x in ones)))
    print("   owner groups:", dict(collections.Counter(x[3] for x in rows)))
    print("   owner contains the name but the KEY differs (correctly excluded):", dict(excluded))
    return rows


# ---------------------------------------------------------------- selftest
def _mini_packet():
    rows = [
        {"addr": "0x00400000", "owner": "A.cpp", "bucket": "REAL_CODE", "rule": "R1",
         "pc_size": "0x10", "has_ps2_twin": False, "compiland": "A.cpp", "tu_home": "",
         "ps2_name": "Foo()", "def_marked_in": [], "mentioned_in": []},
        {"addr": "0x00400010", "owner": "cA (A.cpp) [derived]", "bucket": "REAL_CODE", "rule": "R1",
         "pc_size": "0x1", "has_ps2_twin": False, "compiland": "A.cpp", "tu_home": "",
         "ps2_name": "", "def_marked_in": [], "mentioned_in": []},
        {"addr": "0x00400020", "owner": "A.cpp", "bucket": "INIT", "rule": "I2",
         "pc_size": "0x20", "has_ps2_twin": False, "compiland": "A.cpp", "tu_home": "",
         "ps2_name": "x [load-time initializer]", "def_marked_in": [], "mentioned_in": []},
        {"addr": "0x00400030", "owner": "B.cpp", "bucket": "REAL_CODE", "rule": "R1",
         "pc_size": "0x1F8", "has_ps2_twin": True, "compiland": "B.cpp", "tu_home": "",
         "ps2_name": "Bar()", "def_marked_in": [], "mentioned_in": []},
    ]
    entries = aggregate(rows)
    return {
        "bucket_counts": {b: sum(1 for r in rows if r["bucket"] == b) for b in BUCKETS},
        "rule_counts": dict(collections.Counter(r["rule"] for r in rows)),
        "bucket_byte_totals": dict(
            {b: "0x%x" % sum((parse_size(r["pc_size"]) or 0) for r in rows if r["bucket"] == b)
             for b in BUCKETS},
            TOTAL="0x%x" % sum((parse_size(r["pc_size"]) or 0) for r in rows)),
        "all_compilands": entries,
        "top20_compilands": entries[:20],
        "rows": rows,
    }


def _mini_status():
    """Synthetic ledger for the nesting controls: VENDORED blob 0x0051a098..0x0051a198 that already
    owns the IDENTIFIED row 0x0051a0a0 (0x10), plus two rows standing on unaccounted bytes."""
    return {"functions": {
        "0x00400000": {"state": "IDENTIFIED", "pc_size": "0x10", "src": "", "owner": "A.cpp"},
        "0x0051a098": {"state": "VENDORED", "pc_size": "0x100", "src": "", "owner": "CRT",
                       "vendor": "MSVC 6.0 CRT (static LIBC)"},
        "0x0051a0a0": {"state": "IDENTIFIED", "pc_size": "0x10", "src": "", "owner": "CRT strncpy"},
        "0x0051a200": {"state": "IDENTIFIED", "pc_size": "0x8", "src": "", "owner": "A.cpp"},
    }}


def _mini_packet_nested():
    """A packet over _mini_status() in which the nested row is accounted for: it is still a row and
    still a label, but its 0x10 bytes are in no remaining-work total."""
    rows = [
        {"addr": "0x00400000", "owner": "A.cpp", "bucket": "REAL_CODE", "rule": "R1",
         "pc_size": "0x10", "has_ps2_twin": False, "compiland": "A.cpp", "tu_home": "",
         "ps2_name": "Foo()", "def_marked_in": [], "mentioned_in": [], "nested_in": ""},
        {"addr": "0x0051a0a0", "owner": "CRT strncpy", "bucket": "THIRD_PARTY", "rule": "T1",
         "pc_size": "0x10", "has_ps2_twin": False, "compiland": "MSVC 6.0 CRT", "tu_home": "",
         "ps2_name": "_strncpy", "def_marked_in": [], "mentioned_in": [],
         "nested_in": "0x0051a098"},
    ]
    entries = aggregate(rows)
    return {
        "bucket_counts": {b: sum(1 for r in rows if r["bucket"] == b) for b in BUCKETS},
        "bucket_work_row_counts": {b: sum(1 for r in rows if r["bucket"] == b and not is_nested_row(r))
                                   for b in BUCKETS},
        "rule_counts": dict(collections.Counter(r["rule"] for r in rows)),
        "bucket_byte_totals": dict(
            {b: "0x%x" % sum(row_work_bytes(r) for r in rows if r["bucket"] == b) for b in BUCKETS},
            TOTAL="0x%x" % sum(row_work_bytes(r) for r in rows)),
        "bucket_bytes_gross": dict(
            {b: "0x%x" % sum(parse_size(r["pc_size"]) or 0 for r in rows if r["bucket"] == b)
             for b in BUCKETS},
            TOTAL="0x%x" % sum(parse_size(r["pc_size"]) or 0 for r in rows)),
        "all_compilands": entries,
        "top20_compilands": entries[:20],
        "rows": rows,
    }


def selftest():
    """The check must be observed to FAIL. A gate that cannot fail is not a gate."""
    ok = True

    def report(name, fired, detail):
        nonlocal ok
        print("%-58s %s  %s" % (name, "ok" if fired else "FAIL", detail))
        ok = ok and fired

    report("positive control: a correct packet passes",
           (verify_packet(_mini_packet()) == 0), "")
    def entry_a(pkt):
        return [e for e in pkt["all_compilands"] if e["compiland"] == "A.cpp"][0]

    def m_bucket_bytes(pkt):
        e = entry_a(pkt)
        e["bucket_bytes"]["INIT"] += 1

    def m_brc(pkt):
        entry_a(pkt)["bytes_real_code_only"] = 0x10   # what the shipped file effectively stored

    def m_ones(pkt):
        entry_a(pkt)["one_byte_rows"] = 0

    def m_bucket_counts(pkt):
        pkt["bucket_counts"]["REAL_CODE"] = 99

    def m_total(pkt):
        pkt["bucket_byte_totals"]["TOTAL"] = "0x1"

    for name, mutate, canary in [
        ("negative: bytes != sum of per-bucket row sums", m_bucket_bytes, "bytes"),
        ("negative: bytes_real_code_only under-counted (the shipped defect)", m_brc,
         "bytes_real_code_only"),
        ("negative: one_byte_rows = 0 on a compiland that has one", m_ones, "one_byte_rows"),
        ("negative: bucket_counts disagrees with rows[]", m_bucket_counts, "bucket_counts"),
        ("negative: TOTAL disagrees with the bucket totals", m_total, "TOTAL"),
    ]:
        pkt = _mini_packet()
        mutate(pkt)
        try:
            verify_packet(pkt)
            report(name, False, "verify_packet accepted a corrupt packet")
        except PacketAssert as exc:
            first = [ln for ln in str(exc).splitlines() if canary in ln]
            report(name, bool(first), (first[0].strip()[:68] if first else "fired, wrong reason"))
    # nested-row accounting: a cross-bucket double count must be observable as a FAILURE here, and
    # the check must also be observed to ACCEPT the same packet once the bytes are excluded.
    try:
        report("nesting control: verify_packet accepts a net-of-nested packet",
               verify_packet(_mini_packet_nested()) == 0, "")
    except PacketAssert as exc:
        report("nesting control: verify_packet accepts a net-of-nested packet", False,
               str(exc).splitlines()[0][:68])
    report("nesting control: the ledger-derived check accepts the net packet",
           check_nesting_accounting(_mini_packet_nested(), _mini_status()) == [], "")

    def m_recount(pkt):
        """What the producer did before this fix: the nested row's bytes go into the totals."""
        pkt["bucket_byte_totals"]["THIRD_PARTY"] = "0x10"
        pkt["bucket_byte_totals"]["TOTAL"] = "0x20"
        for e in pkt["all_compilands"]:
            if e["compiland"] == "MSVC 6.0 CRT":
                e["bytes"] = 0x10
                e["bytes_all_rows"] = 0x10
                e["bytes_nested_excluded"] = 0
                e["bucket_bytes"]["THIRD_PARTY"] = 0x10

    def m_hide(pkt):
        pkt["rows"][1]["nested_in"] = ""

    for name, mutate, canary in [
        ("negative: nested bytes counted as remaining work (the shipped defect)", m_recount,
         "DOUBLE-COUNT"),
        ("negative: a nested row that hides its nesting", m_hide, "NESTING HIDDEN"),
    ]:
        pkt = _mini_packet_nested()
        mutate(pkt)
        fl = check_nesting_accounting(pkt, _mini_status())
        hit = [f for f in fl if canary in f]
        report(name, bool(hit), (hit[0].strip()[:68] if hit else "did not fire: %r" % (fl[:1],)))
    def m_inject(pkt):
        """A row the LEDGER has no entry for, sitting inside the VENDORED blob, counted as work --
        the case a ledger-keyed lookup is blind to."""
        row = dict(pkt["rows"][1])
        row.update({"addr": "0x0051a0c0", "pc_size": "0x20", "compiland": "SYNTHETIC",
                    "owner": "SYNTHETIC", "nested_in": ""})
        pkt["rows"].append(row)
        pkt["bucket_counts"]["THIRD_PARTY"] += 1
        pkt["bucket_byte_totals"]["THIRD_PARTY"] = "0x20"
        pkt["bucket_byte_totals"]["TOTAL"] = "0x30"

    pkt = _mini_packet_nested()
    m_inject(pkt)
    fl = check_nesting_accounting(pkt, _mini_status())
    hit = [f for f in fl if "0x0051a0c0" in f]
    report("negative: a nested row the ledger has no entry for is still caught", bool(hit),
           (hit[0].strip()[:68] if hit else "VACUOUS: the check cannot fail"))
    cen = nesting_census(_mini_status())
    report("census control: the synthetic nested row and blob are measured",
           cen["nested_work_rows"] == 1 and cen["nested_work_bytes"] == 0x10
           and cen["accounted_spans"] == 1, str(cen))
    # classifier controls
    for owner, name, ev, want in [
        ("DirectShow baseclasses (DXSDK strmbase) -- third-party static lib", "", "", "THIRD_PARTY"),
        ("unattributed (DirectShow baseclasses neighbourhood) [bracket, NOT an attestation]",
         "Foo()", "", "REAL_CODE"),
        ("A.cpp", 'NoName placeholder: String24("noname")', "", "PLACEHOLDER"),
        ("A.cpp", 'init = sInitCObject { 10, String24("NoName") } [load-time initializer]',
         "", "INIT"),
        ("A.cpp", "[LOCAL PLACEHOLDER name only]", "", "REAL_CODE"),
        ("A.cpp", "cRegisterFoo::cRegisterFoo()", "0x1a CLASS-REGISTRATION CONSTRUCTOR ...", "INIT"),
        ("A.cpp", "cBone::CalcBonePos()", "16-byte CRT dynamic-initializer body at 0x004f62f0",
         "REAL_CODE"),
        ("A.cpp", "", "16-byte CRT dynamic-initializer body", "INIT"),
    ]:
        got, _ = classify(owner, name, ev)
        report("classifier control: %s -> %s" % ((owner[:26] or name[:26]) , want),
               got == want, "got %s" % got)
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--status", default=STATUS)
    ap.add_argument("--out", help="write the regenerated packet here")
    ap.add_argument("--write", action="store_true", help="actually write --out (else dry run)")
    ap.add_argument("--check", help="run verify_packet() on an existing generated packet")
    ap.add_argument("--audit-prior", help="re-derive aggregates from a prior packet's own rows and "
                                          "report every stored field that disagrees (this FAILS on "
                                          "the 2026-10-18 shipped file, by design)")
    ap.add_argument("--compare", help="diff the regenerated rows against a prior packet")
    ap.add_argument("--generated", default="2026-10-18")
    ap.add_argument("--producer", default="netfix1")
    ap.add_argument("--owner-group-proof", help="for a prior packet, show that its "
                                          "derived fields equal the row sums of ONE "
                                          "raw owner group per compiland")
    ap.add_argument("--dump-proof", help="where --owner-group-proof writes its JSON")
    ap.add_argument("--hand-verify", help="print every population row whose compiland key is exactly this string, straight from --status")
    ap.add_argument("--check-nesting", help="re-derive nested-row accounting from the LEDGER and "
                                          "fail if any remaining-work total counts bytes an "
                                          "accounted (VENDORED/blob) span already owns")
    ap.add_argument("--nesting-census", action="store_true", help="print the tree-wide nesting "
                                          "census measured over every ledger row")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()

    if a.nesting_census:
        stt = load_status(a.status)
        c = nesting_census(stt)
        print("tree-wide nesting census over all %d addressable ledger rows:" % c["rows_with_spans"])
        for k, v in c.items():
            print("  %-42s %s" % (k, v))
        for s in accounted_spans(stt):
            if s["covers_rows"]:
                print("  blob %-16s %-10s %s..%s 0x%x covers %d row(s)  %s"
                      % (s["addr"], s["kind"], hex(s["start"]), hex(s["end"]), s["bytes"],
                         s["covers_rows"], s["vendor"][:48]))
        return 0
    if a.check_nesting:
        stt = load_status(a.status)
        pkt = json.load(io.open(a.check_nesting, encoding="utf-8-sig"))
        fails = check_nesting_accounting(pkt, stt)
        if fails:
            print("check_nesting_accounting: FAIL on %s (%d problem(s))" % (a.check_nesting, len(fails)))
            for f in fails[:12]:
                print("  " + f)
            return 1
        na = pkt.get("nested_accounting", {})
        print("check_nesting_accounting: PASS on %s (%d nested label row(s), %s bytes excluded from "
              "every remaining-work total)" % (a.check_nesting, na.get("nested_work_rows", 0),
                                               na.get("nested_work_bytes", "0x0")))
        return 0
    if a.selftest:
        return selftest()
    if a.owner_group_proof:
        proof = owner_group_proof(a.owner_group_proof)
        matched = sum(1 for p in proof if p["stored_fields_match_this_single_group"])
        print("%d of %d published buckets have derived fields that equal ONE owner "
              "group of the same compiland" % (matched, len(proof)))
        for p in proof:
            print("  %-38s stored brc=%s 1b=%s  groups=%d  matches=%r"
                  % (p["compiland"][:38], p["stored_bytes_real_code_only"],
                     p["stored_one_byte_rows"], len(p["owner_groups"]),
                     (p["stored_fields_match_this_single_group"] or "")[:34]))
        if a.dump_proof:
            with io.open(a.dump_proof, "w", encoding="ascii", newline="\n") as fh:
                fh.write(json.dumps(proof, indent=1) + "\n")
            print("wrote", a.dump_proof)
        return 0
    if a.audit_prior:
        bad = audit_prior(a.audit_prior)
        print("prior file %s: %d of the published compiland buckets disagree with their own rows[]"
              % (a.audit_prior, len(bad)))
        for b in bad:
            print("  %-38s %s" % (b["compiland"][:38],
                                  "; ".join("%s stored=%s rowsum=%s" % (k, v[0], v[1])
                                            for k, v in b["fields"].items())))
        return 1 if bad else 0
    if a.hand_verify:
        hand_verify(a.status, a.hand_verify)
        return 0
    status = load_status(a.status)
    if a.check:
        pkt = json.load(io.open(a.check, encoding="utf-8-sig"))
        verify_packet(pkt)
        print("verify_packet: PASS on %s (%d rows, %d compilands)"
              % (a.check, len(pkt["rows"]), len(pkt["all_compilands"])))
        return 0
    pkt = build_packet(status, a.producer, a.generated)
    if a.compare:
        pkt["regeneration_delta"] = compare_to_prior(pkt, a.compare)
        pkt["prior_fix_effect"] = prior_fix_effect(pkt, a.compare)
        pkt["prior_audit_before_replacement"] = audit_prior(a.compare)
        d = pkt["regeneration_delta"]
        print("compare vs %s: rows %d -> %d (added %d, dropped %d); bucket %d, rule %d, size %d, "
              "compiland %d row diffs" % (a.compare, d["prior_rows"], d["new_rows"],
                                          len(d["added_rows"]), len(d["dropped_rows"]),
                                          len(d["bucket_changed"]), len(d["rule_changed"]),
                                          len(d["size_changed"]), len(d["compiland_changed"])))
    print("rows=%d compilands=%d bytes=%s buckets=%s"
          % (len(pkt["rows"]), len(pkt["all_compilands"]), pkt["bucket_byte_totals"]["TOTAL"],
             pkt["bucket_counts"]))
    if a.out and a.write:
        import safe_write
        backup = os.environ["TEMP"] + os.sep + "lr2_backups"
        safe_write.write_text_atomic(a.out, json.dumps(pkt, indent=1) + "\n",
                                     encoding="utf-8", backup_dir=backup)
        verify_packet(json.load(io.open(a.out, encoding="utf-8-sig")))
        print("wrote %s and re-verified the bytes on disk" % a.out)
    elif a.out:
        print("dry run: pass --write to write %s" % a.out)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
