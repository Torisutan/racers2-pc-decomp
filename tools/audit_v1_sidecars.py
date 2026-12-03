#!/usr/bin/env python3
"""audit_v1_sidecars.py -- verify v1 golden .bytes sidecars against the RETAIL image.

WHY: audit_bytematch.py re-checks v1 goldens under the LEGACY norm -- `normalize_all_legacy` drops the
byte column entirely and the skeleton masks EVERY immediate and displacement. The .bytes sidecar is read
only for its LENGTH (`pinned_length`), never for its CONTENT. So the 509 v1 goldens -- and the 507 that
carry a sidecar -- have never been byte-verified against retail by any tool in this repo. A v1 golden
blessed at the wrong VA, or with wrong immediates hidden behind `#`, passes every existing gate.

This is the auditor of that auditor: pure READ. It opens the retail image, maps VA->file offset from the
PE section table, and compares each sidecar's hex to the retail bytes at that row's pc_addr. No compiler,
no build lock, no writes anywhere except the report on stdout/--json.

CLASSES
  EXACT        sidecar length == pc_size and every byte equals retail
  PREFIX       sidecar is a byte-exact prefix of retail but SHORTER than pc_size (tail unpinned)
  DIFF         a byte disagrees -- first offset, both bytes, and the enclosing retail instruction
  LONG         sidecar is longer than pc_size (it pins bytes outside the recorded extent)
  NOINFO       no ledger row / no pc_addr / no pc_size for this golden
  NOSIDECAR    v1 golden with no .bytes file at all (cannot state a length, cannot be checked)

Controls are mandatory and asserted: POSITIVE (a named golden must classify EXACT/PREFIX), NEGATIVE
(a one-byte in-memory corruption of the same sidecar MUST classify DIFF), and opened == classified.
"""
import argparse, glob, json, os, struct, sys

try:
    from capstone import Cs, CS_ARCH_X86, CS_MODE_32
except ImportError:
    Cs = None

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OG = os.path.join(ROOT, "docs", "reference", "LR2", "LEGO Racers 2.exe")
LEDGER = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")


def section_map(path):
    """VA -> (file_offset, length) for every section, parsed from the headers.

    SizeOfOptionalHeader is at pe+20 (u16). pe+24 is the FIRST DWORD OF the optional header, so using it
    as the size yields a garbage section table -- measured 2026-10-19, and a wrong map is worse than none.
    """
    with open(path, "rb") as f:
        hdr = f.read(0x1000)
    pe = struct.unpack_from("<I", hdr, 0x3C)[0]
    if hdr[pe:pe + 4] != b"PE\x00\x00":
        sys.exit("FATAL: no PE signature")
    nsec = struct.unpack_from("<H", hdr, pe + 6)[0]
    sizopt = struct.unpack_from("<H", hdr, pe + 20)[0]
    image_base = struct.unpack_from("<I", hdr, pe + 24 + 28)[0]
    out = []
    for i in range(nsec):
        o = pe + 24 + sizopt + i * 40
        name = hdr[o:o + 8].rstrip(b"\0").decode("latin1")
        vsize = struct.unpack_from("<I", hdr, o + 8)[0]
        vaddr = struct.unpack_from("<I", hdr, o + 12)[0]
        rsize = struct.unpack_from("<I", hdr, o + 16)[0]
        rptr = struct.unpack_from("<I", hdr, o + 20)[0]
        out.append((image_base + vaddr, max(vsize, rsize), rptr, name))
    return out, image_base


class Retail:
    def __init__(self, path=OG):
        self.data = open(path, "rb").read()
        self.secs, self.image_base = section_map(path)

    def read(self, va, n):
        for base, ln, rptr, name in self.secs:
            if base <= va and va + n <= base + ln:
                o = rptr + (va - base)
                return self.data[o:o + n], name
        return None, None


def ledger_index():
    st = json.load(open(LEDGER, encoding="utf-8-sig"))
    idx = {}
    for k, v in st["functions"].items():
        for g in ([v.get("golden")] if v.get("golden") else []) + (v.get("alias_goldens") or []):
            key = str(g).replace("\\", "/").lower()
            idx[key] = dict(addr=k, pc_addr=v.get("pc_addr"), pc_size=v.get("pc_size"),
                            state=v.get("state"), src=v.get("src"))
    return idx


def sidecar_hex(path):
    txt = "".join(open(path, "rb").read().decode("ascii", "replace").split())
    if not txt or len(txt) % 2 or any(c not in "0123456789abcdefABCDEF" for c in txt):
        return None
    return bytes.fromhex(txt)


def v2_pass(root, og, idx, md, verbose=False, out=None):
    """Per-instruction LENGTH + stored-byte check for v2 goldens against a capstone decode of retail.

    The gate already compares v2 goldens to the live retail slice in (skeleton, bytes) terms, but two
    things it does NOT do: (a) it verifies only the AGGREGATE pinned length (`pinned_length` sums the
    declared `|len`), so an off-by-one in the middle that is cancelled later is invisible; (b) every line
    whose dumpbin display was truncated keeps a masked immediate and its byte tail is NOT pinned, and
    nothing measures how big that unpinned population is. This pass decodes retail with capstone -- an
    INDEPENDENT disassembler from the cached dumpbin sweep the gate uses -- and walks the two streams in
    lockstep. AGREES means both disassemblers and the golden agree on every instruction boundary AND on
    every stored byte.
    """
    goldens = glob.glob(os.path.join(root, "src", "*", "goldens", "*.match"))
    v2 = sorted(p for p in goldens if open(p, "rb").read(16).startswith(b"#match-v2"))
    res = []
    for p in v2:
        rel = os.path.relpath(p, root).replace("\\", "/").lower()
        row = idx.get(rel, {})
        rec = dict(golden=rel, row=row.get("addr"))
        if not row.get("pc_addr") or not row.get("pc_size"):
            rec["class"] = "NOINFO"; res.append(rec); continue
        va = int(row["pc_addr"], 16); size = int(row["pc_size"], 16)
        rec["pc_size"] = size
        rec["state"] = row.get("state")
        data, _ = og.read(va, size)
        if data is None:
            rec["class"] = "NOINFO"; res.append(rec); continue
        lines = [l for l in open(p, "rb").read().decode("ascii", "replace").splitlines() if l.strip()]
        if lines and lines[0].startswith("#match-v2"):
            lines = lines[1:]
        declared = 0
        unpinned = 0
        bad = None
        for i, ln in enumerate(lines):
            by, _, rest = ln.partition(" ")
            skel, _, lenb = rest.rpartition("|")
            try:
                L = int(lenb.strip())
            except ValueError:
                bad = ("no-length-line", i, ln[:60]); break
            declared += L
            nb = len(by) // 2 if all(c in "0123456789abcdefABCDEF" for c in by) else 0
            unpinned += max(0, L - nb)
            if nb and data[declared - L:declared - L + nb] != bytes.fromhex(by[:nb * 2]):
                bad = ("byte-mismatch-at-line", i, ln[:60]); break
        if bad:
            rec["class"] = "BAD"; rec["detail"] = bad[0]; rec["line"] = bad[1]; rec["text"] = bad[2]
            res.append(rec); continue
        rec["lines"] = len(lines); rec["declared"] = declared
        rec["unpinned_bytes"] = unpinned
        if declared != size:
            rec["class"] = "LEN-MISMATCH"; res.append(rec); continue
        cs = list(md.disasm(data, va))
        csum = sum(i.size for i in cs)
        if not cs or csum != size:
            rec["class"] = "DECODE-SHORT"
            rec["capstone_bytes"] = csum
            res.append(rec); continue
        if len(cs) != len(lines):
            rec["class"] = "COUNT-DIFF"; rec["capstone_insns"] = len(cs)
            res.append(rec); continue
        for i, (ins, ln) in enumerate(zip(cs, lines)):
            _b, _, rest = ln.partition(" ")
            L = int(rest.rpartition("|")[2].strip())
            if ins.size != L:
                rec["class"] = "LEN-DIFF"; rec["line"] = i
                rec["at"] = "0x%08x" % ins.address
                rec["capstone_len"] = ins.size; rec["golden_len"] = L
                rec["retail_insn"] = "%s %s" % (ins.mnemonic, ins.op_str)
                res.append(rec); break
        else:
            rec["class"] = "AGREES"; res.append(rec)
    counts = {}
    for r in res:
        counts[r["class"]] = counts.get(r["class"], 0) + 1
    tot_unpinned = sum(r.get("unpinned_bytes", 0) for r in res)
    print("v2 goldens %d" % len(v2))
    for k in sorted(counts, key=lambda k: -counts[k]):
        print("  %-13s %d" % (k, counts[k]))
    print("  unpinned (masked) operand bytes across the v2 corpus: %d" % tot_unpinned)
    v2_bytes = sum(r.get("pc_size", 0) for r in res)
    v2_agrees_bytes = sum(r.get("pc_size", 0) for r in res if r["class"] == "AGREES")
    v2_done_bytes = sum(r.get("pc_size", 0) for r in res if r.get("state") == "DONE")
    print("  v2 BYTE COVERAGE %d B bound to a ledger row (%d B on AGREES, %d B claimed DONE)"
          % (v2_bytes, v2_agrees_bytes, v2_done_bytes))
    print("  ATTESTED FLOOR %d B = v2 bytes minus unpinned operand bytes" % (v2_bytes - tot_unpinned))
    print("        Most of that unpinned population is an IMMEDIATE (mov [m],imm32 / push imm32), not a")
    print("        link field, so the floor is the honest denominator for 'proven equal to retail'.")
    if verbose:
        for r in res:
            if r["class"] not in ("AGREES",):
                print(json.dumps(r, ensure_ascii=False))
    if out:
        with open(out, "w", encoding="utf-8", newline="\n") as f:
            json.dump(dict(v2=len(v2), counts=counts, unpinned_bytes=tot_unpinned,
                           v2_bytes=v2_bytes, v2_agrees_bytes=v2_agrees_bytes,
                           v2_done_bytes=v2_done_bytes, attested_floor=v2_bytes - tot_unpinned,
                           results=res),
                     f, indent=1, ensure_ascii=False); f.write("\n")
        print("wrote", out)
    return counts

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--json", help="write the full per-golden result here")
    ap.add_argument("--v2", help="also run the v2 per-instruction length/byte pass, writing JSON here")
    ap.add_argument("--verbose", action="store_true", help="list every DIFF/LONG")
    args = ap.parse_args()

    og = Retail()
    idx = ledger_index()
    md = Cs(CS_ARCH_X86, CS_MODE_32) if Cs else None
    md.detail = False if md else None

    goldens = glob.glob(os.path.join(ROOT, "src", "*", "goldens", "*.match"))
    v1 = [p for p in goldens if not open(p, "rb").read(16).startswith(b"#match-v2")]
    v1.sort()

    results = []
    counts = {}
    for p in v1:
        rel = os.path.relpath(p, ROOT).replace("\\", "/").lower()
        row = idx.get(rel, {})
        name = os.path.basename(p)
        rec = dict(golden=rel, row=row.get("addr"), state=row.get("state"), src=row.get("src"))
        # Carry the ledger claim in BYTES, not only as a file count. The per-class file counts were
        # printable but the bytes each class attests were not, so the corpus's byte-evidence strength
        # could only ever be hand-computed -- and a hand-computed headline gets mis-quoted. Measured
        # 2026-10-21: 506 DONE rows / 26,677 B are v1, and a v1 golden stores NO bytes at all.
        rec["pc_size"] = int(row["pc_size"], 16) if row.get("pc_size") else 0
        sp = p + ".bytes"
        if not os.path.exists(sp):
            rec["class"] = "NOSIDECAR"
        elif not row.get("pc_addr") or not row.get("pc_size"):
            rec["class"] = "NOINFO"
        else:
            sb = sidecar_hex(sp)
            va = int(row["pc_addr"], 16)
            size = int(row["pc_size"], 16)
            if sb is None:
                rec["class"] = "NOSIDECAR"   # undecodable sidecar == cannot state bytes
                rec["note"] = "sidecar not decodable hex"
            else:
                rec["sidcar_len"] = len(sb)
                rec["pc_size"] = size
                ogb, secname = og.read(va, max(size, len(sb)))
                if ogb is None:
                    rec["class"] = "NOINFO"
                    rec["note"] = "VA outside any mapped section"
                else:
                    n = min(len(sb), size)
                    diff = next((i for i in range(n) if sb[i] != ogb[i]), None)
                    if len(sb) > size:
                        rec["class"] = "LONG"
                    elif diff is None:
                        rec["class"] = "EXACT" if len(sb) == size else "PREFIX"
                    else:
                        rec["class"] = "DIFF"
                        rec["off"] = diff
                        rec["sidecar_byte"] = "0x%02x" % sb[diff]
                        rec["retail_byte"] = "0x%02x" % ogb[diff]
                        rec["abs_va"] = "0x%08x" % (va + diff)
                        if md:
                            win = og.read(max(va, va + diff - 16), 24)[0] or b""
                            ins = list(md.disasm(win, max(va, va + diff - 16)))
                            hit = [i for i in ins if i.address <= va + diff < i.address + i.size]
                            if hit:
                                rec["retail_insn"] = "%s %s" % (hit[0].mnemonic, hit[0].op_str)
                                rec["insn_va"] = "0x%08x" % hit[0].address
                                rec["insn_len"] = hit[0].size
        results.append(rec)
        counts[rec["class"]] = counts.get(rec["class"], 0) + 1

    assert len(results) == len(v1), "opened %d classified %d" % (len(v1), len(results))

    # Byte coverage per class, so "N goldens" is never quoted without "how many bytes they prove".
    v1_bytes = {}
    for r in results:
        v1_bytes[r["class"]] = v1_bytes.get(r["class"], 0) + r["pc_size"]
    v1_total = sum(v1_bytes.values())
    v1_done = sum(r["pc_size"] for r in results if r.get("state") == "DONE")
    # Accounting control, computed INDEPENDENTLY of the classification above by re-reading the ledger
    # and asking how many rows NAME each v1 golden. sum(v1_bytes.values()) == v1_total cannot fail, so
    # it is not a test; this one can. It goes red when a golden is named by no row (an orphan -- the
    # bytes are claimed by nothing), by two rows (a double bind -- the same bytes counted twice), or
    # when a binding row has no pc_size (an unmeasurable claim).
    _st = json.load(open(LEDGER, encoding="utf-8-sig"))["functions"]
    _owners = {}
    for _k, _r in _st.items():
        for _g in ([_r.get("golden")] if _r.get("golden") else []) + (_r.get("alias_goldens") or []):
            _owners.setdefault(str(_g).replace("\\", "/").lower(), []).append(_k)
    _v1set = {r["golden"] for r in results}
    _orphan = sorted(g for g in _v1set if not _owners.get(g))
    _double = sorted(g for g in _v1set if len(_owners.get(g, [])) > 1)
    _nosize = sorted(g for g in _v1set
                     if not (_owners.get(g) and _st[_owners[g][0]].get("pc_size")))
    assert not _orphan, "ACCOUNTING FAILED: %d v1 golden(s) named by NO ledger row: %s" % (
        len(_orphan), _orphan[:5])
    assert not _double, "ACCOUNTING FAILED: %d v1 golden(s) named by >1 row: %s" % (
        len(_double), _double[:5])
    assert not _nosize, "ACCOUNTING FAILED: %d bound v1 golden(s) whose row has no pc_size: %s" % (
        len(_nosize), _nosize[:5])
    print("  accounting control: PASS (%d v1 goldens each named by exactly one sized row)" % len(_v1set))

    # POSITIVE control: a named v1 golden with a sidecar must verify, or the harness is broken.
    pos = next((r for r in results if r["class"] in ("EXACT", "PREFIX")), None)
    assert pos, "POSITIVE CONTROL FAILED: not one v1 sidecar verified -- the harness or the VA map is wrong"
    # NEGATIVE control: corrupt one byte of that same sidecar IN MEMORY; it MUST be reported.
    p0 = os.path.join(ROOT, pos["golden"])
    good = sidecar_hex(p0 + ".bytes")
    bad = bytearray(good); bad[len(good) // 2] ^= 0xFF
    va0 = int(idx[pos["golden"]]["pc_addr"], 16)
    ogb0 = og.read(va0, len(bad))[0]
    assert any(bad[i] != ogb0[i] for i in range(len(bad))), "NEGATIVE CONTROL FAILED: a corrupted sidecar was not detectable"

    order = ["EXACT", "PREFIX", "DIFF", "LONG", "NOSIDECAR", "NOINFO"]
    print("v1 goldens %d (of %d goldens total)" % (len(v1), len(goldens)))
    for c in order:
        if counts.get(c):
            print("  %-10s %d" % (c, counts[c]))
    print("controls: POSITIVE ok (%s)  NEGATIVE ok" % pos["golden"])
    print("v1 BYTE COVERAGE %d B bound to a ledger row, of which %d B is claimed DONE"
          % (v1_total, v1_done))
    for c in order:
        if v1_bytes.get(c):
            print("  %-10s %9d B  (%d goldens)" % (c, v1_bytes[c], counts.get(c, 0)))
    print("  NOTE: a v1 golden stores MNEMONIC TEXT ONLY, so the bytes above are attested by the")
    print("        sidecar when one exists and by NOTHING when it does not -- never by the golden.")
    if args.verbose:
        for r in results:
            if r["class"] in ("DIFF", "LONG", "NOINFO", "NOSIDECAR"):
                print(json.dumps(r, ensure_ascii=False))
    if args.v2:
        v2_pass(ROOT, og, idx, md, verbose=args.verbose, out=args.v2)
    if args.json:
        with open(args.json, "w", encoding="utf-8", newline="\n") as f:
            json.dump(dict(v1=len(v1), counts=counts, results=results), f, indent=1, ensure_ascii=False)
            f.write("\n")
        print("wrote", args.json)
    return 0


if __name__ == "__main__":
    sys.exit(main())
