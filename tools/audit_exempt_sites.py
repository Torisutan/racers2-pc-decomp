#!/usr/bin/env python3
"""audit_exempt_sites.py -- lock-free byte auditor for goldens vs the retail image. NO COMPILER.

Because it never compiles our side, it needs NO build lock and can run beside a sweep -- which is exactly
what audit_bytematch.py cannot do. It complements rather than replaces it: audit_bytematch compares OUR
code to retail; this compares the BANKED GOLDENS to retail.

  --scope all     every golden the ledger binds (row `golden` + `alias_goldens`). A compile-free
                  regression gate over the whole banked corpus.
  --scope exempt  docs/evidence/_audit/strict_exempt.json, the allowlist that tells audit_bytematch.py
                  to SKIP a golden. An over-broad exemption auto-hides a real byte bug, so every entry
                  must be provably addressing-only.

SAFETY PROPERTY (learned the hard way -- see docs/evidence/_audit/golden-site-audit-2026-10-19.md)
    The golden bytes must sit AT the address the ledger binds, and must cover its full pc_size.
    UNIQUENESS IN .text IS NOT THE CRITERION: a 7-byte body such as `fld [pool]; ret` legitimately occurs
    6 times, and demanding uniqueness fails a CORRECT bless of a CORRECT ICF fold. Occurrences are
    reported (SITE-OK vs AT-PC-DUPLICATED) so duplication stays visible without being an alarm.

BYTE SOURCE, best available first
    1. <golden>.bytes sidecar -- the FULL UNMASKED stream as a bare hex string. Strongest evidence.
    2. the golden text's own hex column. Where the writer masked an operand it DROPS that instruction
       trailing bytes, so the hex is a PREFIX of an instruction whose length is the declared number after
       the final '|'; only the dropped tail is wildcarded.
    3. neither present -> UNVERIFIABLE-MNEMONIC-ONLY (a capture gap, NOT a bug).

VERDICTS  (FAIL unless marked otherwise)
    SITE-OK                 bytes at a bound pc_addr, and occur exactly once in .text
    AT-PC-DUPLICATED        bytes at a bound pc_addr, and occur more than once      [PASS]
    NOT-AT-PC               bytes do not sit at the bound address, but exist elsewhere -> mis-bless
    NOT-IN-TEXT             those bytes are nowhere in .text                        -> bad capture
    EXTENT-MISMATCH         byte total != pc_size of every bound row                -> partial golden
    MISSING-FILE            the ledger names a golden that is not on disk
    UNBOUND                 an exemption no ledger row names                        -> dead exemption
    UNVERIFIABLE-MNEMONIC-ONLY                                                        [WARN]

Read-only: opens the retail PE, status.json and strict_exempt.json, writes nothing.
"""
import argparse, collections, json, os, struct, sys

AUD = os.path.join("docs", "evidence", "_audit")
DEFAULT_PE = os.path.join("docs", "reference", "LR2", "LEGO Racers 2.exe")
DEFAULT_STATUS = os.path.join(AUD, "status.json")
DEFAULT_EXEMPT = os.path.join(AUD, "strict_exempt.json")

FAIL_VERDICTS = ("MISSING-FILE", "UNBOUND", "NOT-AT-PC", "NOT-IN-TEXT", "EXTENT-MISMATCH")
PASS_VERDICTS = ("SITE-OK", "AT-PC-DUPLICATED")
WARN_VERDICTS = ("UNVERIFIABLE-MNEMONIC-ONLY",)
SITE_CAP = 8


def num(v):
    s = (v or "0").strip()
    try:
        return int(s, 16) if s.lower().startswith("0x") else int(s or 0)
    except ValueError:
        return None


def norm(p):
    return p.replace("\\\\", "/").lower()


class Retail(object):
    def __init__(self, pe_path):
        raw = open(pe_path, "rb").read()
        lf = struct.unpack_from("<I", raw, 0x3C)[0]
        soph = struct.unpack_from("<H", raw, lf + 20)[0]
        nsec = struct.unpack_from("<H", raw, lf + 6)[0]
        self.ib = struct.unpack_from("<I", raw, lf + 24 + 28)[0]
        sec = lf + 24 + soph
        for i in range(nsec):
            o = sec + i * 40
            if raw[o:o + 8].rstrip(b"\x00") == b".text":
                rva = struct.unpack_from("<I", raw, o + 12)[0]
                vs = struct.unpack_from("<I", raw, o + 8)[0]
                rp = struct.unpack_from("<I", raw, o + 20)[0]
                self.raw = raw
                self.start = self.ib + rva          # NOTE: the header VA field is an RVA, not an image VA
                self.vs = vs
                self.base = rp - self.start         # so file offset = image VA - ImageBase here
                self.blob = raw[rp:rp + vs]
                return
        raise SystemExit("no .text section in %s" % pe_path)

    def read(self, va, n):
        p = va + self.base
        return self.raw[p:p + n] if 0 <= p and p + n <= len(self.raw) else None

    def occurrences(self, probe, cap=SITE_CAP):
        out, i = [], 0
        while len(out) < cap:
            j = self.blob.find(probe, i)
            if j < 0:
                break
            i = j + 1
            out.append(self.start + j)
        return out


def parse_golden(path):
    """-> ([(known_hex, declared_length)], total_bytes). Empty list when the golden has no hex column."""
    ins = []
    data = open(path, "rb").read().replace(b"\r\n", b"\n")
    for ln in data.split(b"\n"):
        ln = ln.strip()
        if not ln or ln.startswith(b"#"):
            continue
        head = ln.split(b" ")[0].split(b"|")[0].decode("ascii", "replace")
        parts = ln.split(b"|")
        declared = int(parts[-1]) if len(parts) > 1 and parts[-1].strip().isdigit() else None
        if not head or any(c not in "0123456789abcdefABCDEF" for c in head):
            return [], 0
        try:
            hb = bytes.fromhex(head)
        except ValueError:
            return [], 0
        length = max(declared or 0, len(hb))
        if not length:
            return [], 0
        ins.append((hb, length))
    return ins, sum(n for _, n in ins)


def read_sidecar(path):
    sp = path + ".bytes"
    if not os.path.exists(sp):
        return None
    h = open(sp, "rb").read().strip().replace(b"\r", b"").replace(b"\n", b"").replace(b" ", b"")
    if not h or len(h) % 2 or any(c not in b"0123456789abcdefABCDEF" for c in h):
        return None
    try:
        return bytes.fromhex(h.decode("ascii"))
    except ValueError:
        return None


def match_at(rt, va, ins):
    off = va
    for idx, (hb, n) in enumerate(ins):
        got = rt.read(off, n)
        if got is None or got[:len(hb)] != hb:
            return False, idx, hb.hex(), (got.hex() if got is not None else "OUT-OF-FILE")
        off += n
    return True, len(ins), "", ""


def contiguous_sites(rt, ins, cap=SITE_CAP):
    """Addresses where the WHOLE sequence matches contiguously. Never trust a single short insn for this."""
    out, i = [], 0
    first = ins[0][0]
    while len(out) < cap:
        j = rt.blob.find(first, i)
        if j < 0:
            break
        i = j + 1
        ok, off = True, rt.start + j
        for hb, n in ins:
            got = rt.read(off, n)
            if got is None or got[:len(hb)] != hb:
                ok = False
                break
            off += n
        if ok:
            out.append(rt.start + j)
    return out


def evaluate(rt, path, pcs, extent):
    rec = dict(verdict=None)
    if not os.path.exists(path):
        rec["verdict"] = "MISSING-FILE"
        return rec
    if not pcs:
        rec["verdict"] = "UNBOUND"
        return rec

    stream = read_sidecar(path)
    if stream is not None:
        rec["source"] = "sidecar"
        rec["bytes"] = len(stream)
        rec["masked_bytes"] = 0
        good = [a for a in sorted(pcs) if rt.read(int(a, 16), len(stream)) == stream]
        sites = rt.occurrences(stream)
    else:
        ins, total = parse_golden(path)
        if not ins:
            rec["verdict"] = "UNVERIFIABLE-MNEMONIC-ONLY"
            return rec
        rec["source"] = "golden-hex"
        rec["insns"] = len(ins)
        rec["bytes"] = total
        rec["masked_bytes"] = sum(n - len(h) for h, n in ins)
        good = []
        for a in sorted(pcs):
            ok, idx, exp, got = match_at(rt, int(a, 16), ins)
            if ok:
                good.append(a)
            else:
                rec.update(bad_at=a, bad_insn=idx, expected=exp, got=got)
        sites = contiguous_sites(rt, ins)

    rec["matched_rows"] = good
    rec["occurrences"] = len(sites)
    if len(sites) >= SITE_CAP:
        rec["occurrences_note"] = ">= %d (capped)" % SITE_CAP
    if sites:
        rec["sites"] = ["0x%08x" % x for x in sites]

    if not good:
        rec["verdict"] = "NOT-IN-TEXT" if not sites else "NOT-AT-PC"
        return rec
    if extent:
        ok_rows = [a for a in sorted(pcs) if extent.get(a) is not None and extent[a] == rec["bytes"]]
        if ok_rows:
            rec["extent_ok_rows"] = ok_rows
        else:
            rec["extent_expected"] = {a: extent.get(a) for a in sorted(pcs)}
            rec["verdict"] = "EXTENT-MISMATCH"
            return rec
    rec["verdict"] = "SITE-OK" if len(sites) == 1 else "AT-PC-DUPLICATED"
    if len(sites) == 1:
        rec["site"] = rec["sites"][0]
    return rec


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pe", default=DEFAULT_PE)
    ap.add_argument("--status", default=DEFAULT_STATUS)
    ap.add_argument("--exempt", default=DEFAULT_EXEMPT)
    ap.add_argument("--scope", choices=("exempt", "all"), default="exempt")
    ap.add_argument("--json")
    a = ap.parse_args()

    rt = Retail(a.pe)
    st = json.load(open(a.status, encoding="utf-8-sig"))["functions"]

    bound = collections.defaultdict(list)
    extent = {}
    fold = collections.defaultdict(bool)
    for addr, row in st.items():
        extent[addr] = num(row.get("pc_size"))
        for p, alias in [(row.get("golden"), False)] + [(x, True) for x in (row.get("alias_goldens") or [])]:
            if not p:
                continue
            key = norm(p)
            bound[key].append(addr + ("|alias" if alias else ""))
            if row.get("icf_fold") or row.get("attribution_suspect"):
                fold[key] = True

    work = []
    if a.scope == "exempt":
        ex = json.load(open(a.exempt, encoding="utf-8"))
        ex.pop("_README", None)
        for key, reason in sorted(ex.items()):
            pcs = bound.get(norm(key)) or []
            work.append((key.replace("\\\\", "/"), pcs, reason, {p.split("|")[0]: extent.get(p.split("|")[0]) for p in pcs}))
    else:
        seen = {}
        for addr, row in sorted(st.items()):
            for p, alias in [(row.get("golden"), False)] + [(x, True) for x in (row.get("alias_goldens") or [])]:
                if not p:
                    continue
                e = seen.setdefault(norm(p), dict(path=p.replace("\\\\", "/"), pcs=[], states=set()))
                e["pcs"].append(addr + ("|alias" if alias else ""))
                e["states"].add(row.get("state"))
        for key, e in sorted(seen.items()):
            work.append((e["path"], e["pcs"], ",".join(sorted(s for s in e["states"] if s)) or "?",
                         {p.split("|")[0]: extent.get(p.split("|")[0]) for p in e["pcs"]}))

    tally = collections.Counter()
    rows_out = []
    for path, pcs, note, ext in work:
        rec = dict(key=path, note=note, rows=pcs)
        rec.update(evaluate(rt, path.replace("/", os.sep), {p.split("|")[0] for p in pcs}, ext))
        tally[rec["verdict"]] += 1
        rows_out.append(rec)

    tot_b = sum(r.get("bytes", 0) or 0 for r in rows_out)
    tot_w = sum(r.get("masked_bytes", 0) or 0 for r in rows_out)
    fails = [r for r in rows_out if r["verdict"] in FAIL_VERDICTS]
    warns = [r for r in rows_out if r["verdict"] in WARN_VERDICTS]
    dups = [r for r in rows_out if r["verdict"] == "AT-PC-DUPLICATED"]

    print("SITE AUDIT scope=%s  (retail %s  .text 0x%x+0x%x  ImageBase 0x%x)"
          % (a.scope, os.path.basename(a.pe), rt.start, rt.vs, rt.ib))
    print("  goldens %d   byte evidence %s B, masked (wildcarded) %d B = %.2f%%"
          % (len(rows_out), format(tot_b, ","), tot_w, (100.0 * tot_w / tot_b) if tot_b else 0.0))
    for v, c in sorted(tally.items()):
        print("  %-28s %d" % (v, c))
    for r in fails:
        print("  FAIL %-22s %s  rows=%s  %s" % (r["verdict"], r["key"], r["rows"],
              ("expected=%s got=%s at insn %s" % (r.get("expected"), r.get("got"), r.get("bad_insn")))
              if r.get("expected") else ("" if "sites" not in r else "sites=%s" % r["sites"][:4])))
    for r in warns[:40]:
        print("  WARN %-22s %s  rows=%s" % (r["verdict"], r["key"], r["rows"]))
    if len(warns) > 40:
        print("  ... %d more WARN suppressed" % (len(warns) - 40))
    if dups:
        big = [r for r in dups if (r.get("bytes") or 0) > 32]
        print("  dup class: %d goldens occur >1x; %d of them are >32 B (large duplicated bodies are the suspicious ones)"
              % (len(dups), len(big)))
        for r in sorted(big, key=lambda x: -(x.get("bytes") or 0))[:6]:
            print("    %6d B  %s  occ=%s rows=%s" % (r["bytes"], r["key"], r["occurrences"], r["rows"]))
    print("%s -- %d failure(s), %d warning(s)" % ("GATE FAIL" if fails else "GATE PASS", len(fails), len(warns)))
    if a.json:
        json.dump(dict(scope=a.scope, pe=a.pe, tally=dict(tally), items=rows_out), open(a.json, "w"), indent=1)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
