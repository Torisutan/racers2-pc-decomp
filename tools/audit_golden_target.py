#!/usr/bin/env python3
r"""audit_golden_target.py - is a blessed golden's TARGET still the retail bytes?  (ZERO compilation)

WHAT THIS PROVES
  Every byte a golden claims about the ORIGINAL game is the byte actually present in
  docs/reference/LR2/LEGO Racers 2.exe at that row's pc_addr:
    * v2 golden (first line "#match-v2", then "<hexbytes> <text> |<len>" per instruction):
      sum(len) must equal the row's pc_size, and every FULLY-RENDERED instruction's bytes (the ones
      whose hex field is exactly len bytes wide) must equal the PE bytes at that instruction's own
      running VA.  An instruction whose hex field is NARROWER than len carries a masked immediate
      (the strict skeleton renders "...,#"): it is counted as PART and deliberately NOT compared,
      because the golden holds no bytes for the masked part.
    * v1 golden (masked skeleton text, no per-instruction length field): the sidecar
      "<golden>.match.bytes" is HEX-ASCII (2 chars per byte, so the file size is 2 x pc_size).
      Decode it, require the decoded length to equal pc_size, and compare the WHOLE thing to the PE.

WHAT THIS DOES NOT PROVE
  It does NOT prove our SOURCE reproduces the golden -- that is tools/audit_bytematch.py /
  tools/verify_tu.py, which COMPILE. A row can be OK here and still be wrong code in src/.
  Conversely, a row that FAILS here has a broken TARGET (a stale bless, or a wrong pc_addr/pc_size in
  the ledger): no amount of source work can ever match it, so fix the golden/row, not the C++.

WHY IT EXISTS (the lock blind spot)
  audit_bytematch is bound to the build lock (python tools/ops_queue.py lock status) and to the
  shared object cache %TEMP%\lr2_match\build\<basename>.obj, so while an implementer compiles nobody
  can check a bless. THIS TOOL COMPILES NOTHING: it starts no cl/dumpbin/link/cvtres, touches no
  object cache, and opens status.json READ-ONLY. It is safe while the lock is held by someone else,
  which is exactly when it is useful.

ARTIFACTS IT READS (it never writes any of them)
  docs/evidence/_audit/status.json  the ONLY source of addresses. A golden is resolved BY ADDRESS
                                    from a row's "golden" key -- never by filename matching and
                                    never by scanning a goldens/ directory, so sibling accessors,
                                    recurring basenames (GetObjectSize.match, ...) and orphan
                                    goldens can neither sneak in nor be silently skipped.
                                    status.json is CRLF, has no trailing newline and is ~14.7 MB:
                                    this tool only ever reads it.
  src/**/goldens/*.match[.bytes]    the golden and its optional HEX-ASCII sidecar.
  docs/reference/LR2/LEGO Racers 2.exe  the retail bytes, mapped through headers parsed from THAT
                                    file. The working assumption (image base 0x400000, .text VA
                                    0x00401000 at raw 0x1000, so file_off = va - 0x401000 + 0x1000)
                                    is NOT hardcoded: RetailPE parses the section table and then
                                    ASSERTS its derived mapping reproduces that formula, and aborts
                                    with exit 2 if it does not.

VERDICTS  ("bad" counts DIFFERING UNITS: instructions for v2, BYTES for v1)
  OK            the target bytes are retail-true (v2: every fully-rendered insn; v1: the whole block)
  BYTES-DIFF    the golden's bytes are NOT the retail bytes             -> FAILURE
  SIZE-FAIL     sum(insn len) or the decoded sidecar length != pc_size  -> FAILURE
  MISSING       the row's "golden" path is not on disk                  -> FAILURE
  NOINFO        the row has a golden but no usable pc_addr/pc_size      -> FAILURE
  OUT-OF-RANGE  [pc_addr, pc_addr+pc_size) is not file-backed in the PE -> FAILURE
  BAD-SIDECAR   the .match.bytes sidecar is not decodable HEX-ASCII     -> FAILURE
  UNVERIFIABLE  neither a v2 length field nor a sidecar. NOT a pass and NOT a failure: it gets its
                own summary column and is never folded into OK. Do NOT invent a length to close one.
  A v2 golden may still carry a sidecar from an earlier v1 bless; it is not the authoritative
  artifact for a v2, so a disagreement there is reported as a NOTE, not a verdict.

Exit codes: 0 = nothing failed; 1 = at least one FAILURE (with --strict, also any UNVERIFIABLE);
2 = bad usage, an unparseable ledger, or a failed PE header self-check.

Usage:
  python tools/audit_golden_target.py 0x00422b30                        # one address
  python tools/audit_golden_target.py --src src/brick/BrickBuilder.cpp  # every row of one TU
  python tools/audit_golden_target.py --all [--quiet]                   # every row that has a golden
  python tools/audit_golden_target.py --golden <path> --at 0x00401b80   # check a COPY, off-ledger
"""
from __future__ import annotations
import argparse, json, os, re, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ledger_vendor as LV   # row-state + ledger key-spelling resolver (stdlib-only)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEF_STATUS = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")
DEF_EXE = os.path.join(ROOT, "docs", "reference", "LR2", "LEGO Racers 2.exe")

FAILURES = ("BYTES-DIFF", "SIZE-FAIL", "MISSING", "NOINFO", "OUT-OF-RANGE", "BAD-SIDECAR")
HEXDIGITS = set("0123456789abcdefABCDEF")


class Abort(Exception):
    """Fatal setup problem (unusable PE, unusable ledger, bad CLI): exit 2, never a verdict."""


# ---------------------------------------------------------------- the retail image, by its headers
class RetailPE:
    """Retail image mapped through its OWN headers -- nothing about this binary is hardcoded.

    probe_formula() is the self-check: the derived section map must reproduce
    file_off(va) == va - 0x401000 + 0x1000 over .text, which is the project's working assumption.
    If the parser cannot reproduce it, every byte compare this tool does would be a lie, so abort.
    """

    def __init__(self, path: str):
        self.path = path
        with open(path, "rb") as f:
            self.blob = f.read()
        b = self.blob
        if len(b) < 0x100 or b[:2] != b"MZ":
            raise Abort("%s: not an MZ image" % path)
        pe = struct.unpack_from("<I", b, 0x3C)[0]
        if b[pe:pe + 4] != b"PE\x00\x00":
            raise Abort("%s: no PE signature at e_lfanew 0x%x" % (path, pe))
        machine, nsec, _ts, _psym, _nsym, optsz, _chars = struct.unpack_from("<HHIIIHH", b, pe + 4)
        if machine != 0x14C:
            raise Abort("%s: machine 0x%x is not i386; x86 goldens cannot be checked against it"
                        % (path, machine))
        opt = pe + 4 + 20
        if opt + optsz > len(b):
            raise Abort("%s: optional header runs past the file" % path)
        magic = struct.unpack_from("<H", b, opt)[0]
        if magic == 0x10B:
            self.image_base = struct.unpack_from("<I", b, opt + 28)[0]
        elif magic == 0x20B:
            self.image_base = struct.unpack_from("<Q", b, opt + 24)[0]
        else:
            raise Abort("%s: unknown optional-header magic 0x%x" % (path, magic))
        self.sections = []
        tbl = opt + optsz
        for i in range(nsec):
            o = tbl + i * 40
            if o + 40 > len(b):
                raise Abort("%s: section table runs past the file" % path)
            name = b[o:o + 8].rstrip(b"\x00").decode("ascii", "replace")
            vsize, vaddr, rsize, raw = struct.unpack_from("<IIII", b, o + 8)
            if rsize == 0:
                continue                       # no file backing -> nothing to compare against
            self.sections.append(dict(name=name, va=self.image_base + vaddr,
                                      hi=self.image_base + vaddr + max(vsize, rsize),
                                      raw=raw, rsize=rsize, vsize=vsize))
        if not self.sections:
            raise Abort("%s: no file-backed section" % path)
        self.probe_formula()

    def section(self, va: int):
        for s in self.sections:
            if s["va"] <= va < s["hi"]:
                return s
        return None

    def file_off(self, va: int):
        s = self.section(va)
        return None if s is None else s["raw"] + (va - s["va"])

    def read(self, va: int, n: int):
        """n bytes at absolute VA, or None when the range is not file-backed."""
        if n < 0:
            return None
        if n == 0:
            return b""
        s = self.section(va)
        if s is None:
            return None
        delta = va - s["va"]
        if delta + n > s["rsize"]:
            return None
        o = s["raw"] + delta
        return self.blob[o:o + n]

    def probe_formula(self) -> None:
        text = next((s for s in self.sections if s["name"] == ".text"), None)
        if text is None:
            raise Abort("%s: no .text section" % self.path)
        formula = lambda va: va - 0x401000 + 0x1000        # the project's working assumption
        probes = [text["va"], text["va"] + 1, text["va"] + text["rsize"] // 2,
                  text["va"] + text["rsize"] - 1, self.image_base + 0x1000]
        bad = [(p, self.file_off(p), formula(p)) for p in probes if self.file_off(p) != formula(p)]
        if bad:
            raise Abort("%s: header-derived mapping does NOT reproduce file_off = va - 0x401000 + "
                        "0x1000; refusing to compare anything. probes: %s"
                        % (self.path, ["va=%#x derived=%s formula=%#x" % b for b in bad]))
        self.check_line = ("PE %s: imagebase %#x, .text va %#08x -> raw %#x, raw size %#x "
                           "(header-derived mapping reproduces file_off = va - 0x401000 + 0x1000 "
                           "on %d probes)"
                           % (os.path.relpath(self.path, ROOT).replace(os.sep, "/"),
                              self.image_base, text["va"], text["raw"], text["rsize"], len(probes)))


# ------------------------------------------------------------------------ ledger (READ-ONLY) rows
def norm_addr(s: str) -> str:
    t = str(s).strip().lower()
    if t.startswith("0x"):
        t = t[2:]
    if not re.fullmatch(r"[0-9a-f]{1,8}", t):
        raise Abort("not a hex address: %r" % s)
    return "0x%08x" % int(t, 16)


def norm_src(s: str) -> str:
    return (s or "").replace("\\", "/").strip().lower()


def load_rows(path: str) -> dict:
    """status.json -> the `functions` dict. READ ONLY: this tool never writes the ledger."""
    if not os.path.exists(path):
        raise Abort("no ledger at %s" % path)
    try:
        with open(path, "rb") as f:
            raw = f.read()
        data = json.loads(raw.decode("utf-8"))
    except Exception as e:                                   # noqa: BLE001 - report and abort
        raise Abort("cannot parse %s: %s" % (path, e))
    rows = data.get("functions")
    if not isinstance(rows, dict) or not rows:
        raise Abort("%s: no non-empty 'functions' dict" % path)
    return rows


def hex_or_none(v):
    """A ledger hex/dec scalar -> int, or None when absent or not plain-hex-parsable."""
    if v is None:
        return None
    try:
        return int(str(v), 16)
    except ValueError:
        return None


# ------------------------------------------------------------------------- the two check paths
def split_lines(raw: bytes) -> list:
    return [l for l in raw.decode("utf-8", "replace").splitlines()
            if l.strip() and not l.lstrip().startswith("#")]


def parse_v2(lines: list):
    """#match-v2 body -> [(bytes_field, declared_len)] or None if any line carries no length.

    None means the artifact does not actually carry per-instruction lengths, so the caller must fall
    back to the sidecar path (or report UNVERIFIABLE). It is NEVER a licence to guess a length.
    """
    out = []
    for l in lines:
        parts = l.split(" |")
        if len(parts) < 2:
            return None
        try:
            ln = int(parts[-1].strip())
        except ValueError:
            return None
        field = l.split(" ")[0]
        try:
            bb = bytes.fromhex(field)
        except ValueError:
            bb = b""                       # a non-hex bytes field renders nothing comparable
        out.append((bb, ln))
    return out


def decode_sidecar(path: str):
    """HEX-ASCII sidecar -> bytes, or raises ValueError."""
    txt = "".join(open(path, "rb").read().decode("ascii", "replace").split())
    if not txt or len(txt) % 2 or any(c not in HEXDIGITS for c in txt):
        raise ValueError("not HEX-ASCII (file size must be 2 x the byte count)")
    return bytes.fromhex(txt)


def check_golden(gpath: str, va, size, pe: RetailPE) -> dict:
    """One golden -> {kind, insns, sumlen, compared, partial, bad, verdict, note}."""
    r = dict(path=gpath, kind="-", insns=0, sumlen=0, compared=0, partial=0, bad=0,
             verdict="UNVERIFIABLE", note="")
    if va is None or size is None:
        r["verdict"] = "NOINFO"
        r["note"] = "row lacks a usable pc_addr/pc_size (got %r / %r)" % (va, size)
        return r
    if not os.path.exists(gpath):
        r["verdict"] = "MISSING"
        r["note"] = "golden path from the ledger is not on disk"
        return r
    raw = open(gpath, "rb").read()
    kind = "v2" if raw.startswith(b"#match-v2") else "v1"
    insns = parse_v2(split_lines(raw)) if kind == "v2" else None
    if insns is None and kind == "v2":
        r["kind"] = "v2(no-len)"
    else:
        r["kind"] = kind

    if insns:                                             # ---------- v2: per-instruction path
        r["insns"] = len(insns)
        r["sumlen"] = sum(ln for _b, ln in insns)
        if pe.read(va, size) is None:
            r["verdict"] = "OUT-OF-RANGE"
            r["note"] = "[%#x,+ %#x) is not file-backed in the PE" % (va, size)
            return r
        # Beyond the recorded extent the running VA is meaningless, so the walk stops at pc_size.
        a, limit = va, va + size
        for bb, ln in insns:
            if len(bb) == ln and ln:
                if a + ln > limit:
                    break
                r["compared"] += 1
                ref = pe.read(a, ln)
                if ref != bb:
                    r["bad"] += 1
                    if r["note"] == "":
                        r["note"] = "at %#x golden=%s pe=%s" % (a, bb.hex(), ref.hex())
            else:
                r["partial"] += 1          # masked immediate: the golden holds no bytes here
            a += ln
        if r["sumlen"] != size:
            r["verdict"] = "SIZE-FAIL"
            r["note"] = ("sum(insn len) %d != pc_size %d (0x%x); byte compares after the "
                         "divergence are unreliable" % (r["sumlen"], size, size))
        elif r["bad"]:
            r["verdict"] = "BYTES-DIFF"
        else:
            r["verdict"] = "OK"
        return r

    # ------------------------------------------ v1 (or a header-only v2): the sidecar path, if any
    spath = gpath + ".bytes"
    if not os.path.exists(spath):
        r["verdict"] = "UNVERIFIABLE"
        r["note"] = "no per-instruction lengths and no %s sidecar" % os.path.basename(spath)
        return r
    try:
        blob = decode_sidecar(spath)
    except ValueError as e:
        r["verdict"] = "BAD-SIDECAR"
        r["note"] = "sidecar: %s" % e
        return r
    r["kind"] = "v1"
    r["sumlen"] = len(blob)
    if pe.read(va, size) is None:
        r["verdict"] = "OUT-OF-RANGE"
        r["note"] = "[%#x,+ %#x) is not file-backed in the PE" % (va, size)
        return r
    n = min(len(blob), size)
    ref = pe.read(va, n)
    r["compared"] = n
    r["bad"] = sum(1 for x, y in zip(ref, blob[:n]) if x != y)
    if r["bad"]:
        first = next(i for i in range(n) if ref[i] != blob[i])
        r["note"] = "at %#x golden=%02x pe=%02x" % (va + first, blob[first], ref[first])
    if r["sumlen"] != size:
        r["verdict"] = "SIZE-FAIL"
        r["note"] = ("sidecar decodes to %d B != pc_size %d (0x%x); %s"
                     % (len(blob), size, size, r["note"] or "bytes agreed over the overlap"))
    elif r["bad"]:
        r["verdict"] = "BYTES-DIFF"
    else:
        r["verdict"] = "OK"
    return r


def stale_sidecar_note(gpath: str, va, size, pe: RetailPE):
    """A v2 golden with a leftover v1-era sidecar: report it, do not gate on it."""
    spath = gpath + ".bytes"
    if not os.path.exists(spath):
        return None
    try:
        blob = decode_sidecar(spath)
    except ValueError as e:
        return "leftover sidecar undecodable (%s)" % e
    if len(blob) == size and pe.read(va, size) == blob:
        return None
    n = min(len(blob), size or 0)
    ref = pe.read(va, n) if n else None
    return ("leftover sidecar is NOT authoritative for a v2 golden: decodes %d B vs pc_size %s, "
            "agrees with the PE over the overlap: %s"
            % (len(blob), size, ref == blob[:n]))


# -------------------------------------------------------------------------------- reporting
COLS = ("%-10s  %-13s  %-10s  %5s  %6s  %6s  %6s  %5s  %4s  %-12s  %s"
        % ("ADDR", "STATE", "KIND", "INSN", "SUMLEN", "OG_SIZE", "CMP/PART", "BAD", "VERDICT", "", "GOLDEN"))


def report_line(addr: str, state: str, res: dict) -> str:
    cp = "%d/%d" % (res["compared"], res["partial"])
    return ("%-10s  %-13s  %-10s  %5d  %6d  %6s  %8s  %4d  %-12s  %s"
            % (addr, state, res["kind"], res["insns"], res["sumlen"],
               res.get("og_size", "-"), cp, res["bad"], res["verdict"],
               res["path"].replace(os.sep, "/")))


def main() -> int:
    ap = argparse.ArgumentParser(description="verify a golden's TARGET against the retail PE, "
                                             "with zero compilation (safe while the build lock is "
                                             "held by someone else)",
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("addresses", nargs="*", help="one or more OG addresses (0x...)")
    ap.add_argument("--src", action="append", default=[],
                    help="every row of this TU (repeatable); matched against status.json 'src'")
    ap.add_argument("--all", action="store_true", help="every row that has a golden")
    ap.add_argument("--golden", action="append", default=[],
                    help="OFF-LEDGER: check this golden FILE (a copy in a scratch dir is fine) "
                         "instead of the ledger path; combine with --at")
    ap.add_argument("--at", default=None, help="address for --golden; pc_size comes from that row "
                                              "if it exists, else --size is required")
    ap.add_argument("--size", default=None, help="explicit extent for --golden when the row is absent")
    ap.add_argument("--status", default=DEF_STATUS, help="ledger (READ ONLY)")
    ap.add_argument("--exe", default=DEF_EXE, help="retail PE")
    ap.add_argument("--quiet", action="store_true", help="print only rows that are not OK")
    ap.add_argument("--strict", action="store_true",
                    help="make UNVERIFIABLE fail the run too (default: reported, not failed)")
    a = ap.parse_args()

    pe = RetailPE(a.exe)
    print(pe.check_line)
    print("NOTE: this proves the golden's TARGET is retail-true. It does NOT prove our source "
          "reproduces it (that is audit_bytematch/verify_tu, which compile). Nothing was compiled "
          "here.")

    rows = load_rows(a.status)

    todo = []                       # (row_key_or_None, state, gpath, va, size, label)
    seen = set()

    def add(key, row, gpath):
        if key in seen:
            return
        seen.add(key)
        todo.append((key, row.get("state") or "-", gpath,
                     hex_or_none(row.get("pc_addr")), hex_or_none(row.get("pc_size")),
                     (row.get("src") or "-")))

    if a.all:
        for k, row in rows.items():
            if row.get("golden"):
                add(k, row, row["golden"].replace("/", os.sep))
    if a.src:
        want = [norm_src(s) for s in a.src]
        hit = {s: 0 for s in want}
        for k, row in rows.items():
            if row.get("golden") and norm_src(row.get("src")) in want:
                hit[norm_src(row.get("src"))] += 1
                add(k, row, row["golden"].replace("/", os.sep))
        for s in want:
            if not hit[s]:
                print("ERROR: no row in status.json attributes a golden to src=%s "
                      "(rows are selected by the ledger's 'src' field, never by scanning a "
                      "goldens/ directory)" % s, file=sys.stderr)
                return 2
    for arg in a.addresses:
        key = norm_addr(arg)
        row = rows.get(key)
        if row is None:
            print("ERROR: %s is not a row in the ledger (checked the exact address key)" % key,
                  file=sys.stderr)
            return 2
        if not row.get("golden"):
            print("ERROR: %s has no 'golden' in the ledger (state=%s) -- nothing to verify"
                  % (key, row.get("state")), file=sys.stderr)
            return 2
        add(key, row, row["golden"].replace("/", os.sep))
    for gpath in a.golden:
        va = hex_or_none(norm_addr(a.at)) if a.at else None
        size = hex_or_none(a.size)
        if size is None and va is not None and LV.ledger_has(rows, va):
            size = hex_or_none(LV.ledger_get(rows, va).get("pc_size"))
        todo.append(("--golden:" + gpath, "off-ledger", gpath.replace("/", os.sep), va, size, "-"))
        if va is None or size is None:
            print("ERROR: --golden needs --at <addr> and a pc_size (from that row, or --size)",
                  file=sys.stderr)
            return 2

    if not todo:
        print("nothing selected: give an address, --src <file>, --all or --golden/--at",
              file=sys.stderr)
        return 2

    # Report by ascending OG address: a sweep must be scannable and stable across runs.
    def sort_key(item):
        try:
            return (0, int(item[0], 16), "")
        except ValueError:
            return (1, 0, str(item[0]))          # off-ledger --golden rows go last
    todo.sort(key=sort_key)

    print()
    print(COLS)
    counts = {"OK": 0, "UNVERIFIABLE": 0}
    kinds = {}
    notes = []
    failed = []
    for key, state, gpath, va, size, src in todo:
        label = key if not str(key).startswith("--golden:") else "--golden"
        res = check_golden(gpath, va, size, pe)
        res["og_size"] = size if size is not None else "-"
        kinds[res["kind"]] = kinds.get(res["kind"], 0) + 1
        counts[res["verdict"]] = counts.get(res["verdict"], 0) + 1
        if res["verdict"] in FAILURES:
            failed.append((label, res, src))
        if res["kind"].startswith("v2") and res["verdict"] != "MISSING":
            n = stale_sidecar_note(gpath, va, size, pe) if va is not None else None
            if n:
                notes.append("%s: %s" % (label, n))
        if not (a.quiet and res["verdict"] == "OK"):
            print(report_line(label, state, res))
            if res["note"] and res["verdict"] != "OK":
                print("           %s" % res["note"])

    fails = sum(counts.get(v, 0) for v in FAILURES)
    unv = counts.get("UNVERIFIABLE", 0)
    kinds_txt = " ".join("%s=%d" % kv for kv in sorted(kinds.items()))
    print()
    print("SUMMARY  goldens=%d  OK=%d  FAILURES=%d  UNVERIFIABLE=%d  (%s)"
          % (len(todo), counts.get("OK", 0), fails, unv, kinds_txt))
    for v in FAILURES:
        if counts.get(v):
            print("  %-12s %d" % (v, counts[v]))
    if failed:
        print("FAILURES:")
        for key, res, src in failed:
            print("  %-12s %-12s %s  [%s]  %s" % (key, res["verdict"], src, res["kind"], res["path"]))
    if notes:
        print("NOTES (%d) -- a v2 golden carrying a stale sidecar; reported, never gated:" % len(notes))
        for n in notes:
            print("  %s" % n)
    if unv:
        print("UNVERIFIABLE=%d: no per-instruction length field AND no sidecar, so the target could "
              "not be checked. Not counted as OK, not a failure. Do not fabricate a length." % unv)
    if fails:
        print("RESULT: FAIL -- %d golden(s) do not match the retail target." % fails)
        return 1
    if a.strict and unv:
        print("RESULT: FAIL (--strict) -- %d golden(s) could not be checked." % unv)
        return 1
    print("RESULT: PASS -- every checkable golden's target is retail-true (%d unverifiable)." % unv)
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except Abort as e:
        print("ABORT: %s" % e, file=sys.stderr)
        raise SystemExit(2)
