#!/usr/bin/env python3
"""Harvest PS2 vtable blobs from SLES_504.43 + LR2.MAP and name every slot.

METHOD (proven one-off on cNetworkManager, docs/evidence/network/
evidence-cNetworkManager-vtable-2026-10-16.md; this tool makes it repeatable):

  SLES_504.43 is ONE flat ELF section named "main" (VA base 0x00200000, file
  offset 0x100 -- verified from the ELF section/program headers at load time and
  re-asserted unless --no-verify). LR2.MAP carries the oracle's own ".vtables"
  symbols (e.g. cNetworkManager::__vt @0x0039F420 size 0x90), which give the
  authoritative blob address (symbol+8: dword[0]=offset-to-top, dword[1]=
  type_info) and slot count ((size-8)/4). Every slot dword is then resolved to
  an LR2.MAP .text symbol (name + compiland + map line).

  Blobs are therefore ANCHORED on the oracle symbol (345 of them) -- that is
  what makes the extents right. A second, oracle-free pointer scan finds
  maximal runs of code pointers anywhere in the image; runs that are not covered
  by a .vtables symbol are reported too (flagged no_vtbl_symbol -- most are
  switch JUMP TABLES in .rodata, which the "region" field classifies).

  A slot may be named (resolves to a .text symbol), pure_virtual_zero (the dword
  is 0 -- unimplemented/pure slot, an observed fact, not a gap in the tool), or
  unexplained. Nothing is ever guessed: an unexplained slot gets name:null and
  the blob is flagged partial with confidence low. cRenderer::__vt, for example,
  has 90 zero slots of 103 -- that is reported, not hidden.

  PC side (optional --pc-* commands, read-only) -- a singleton class's global
  holds the static-init address of its static object; one scan of .text for
  "c7 05 <obj> <vptr>" gives the ctor that installs the vtable; the .rdata
  dwords there are the PC slot map. ARITY checks that a PC slot and the oracle
  signature are the same function: PC "ret N" means N/4 stack args, which must
  equal the oracle signature's parameter count (thiscall "this" is in ECX, so it
  is NOT a stack arg).

Examples:
  python tools/ps2_vtables.py                       # harvest + write JSON
  python tools/ps2_vtables.py --selftest            # cNetworkManager assertions
  python tools/ps2_vtables.py --blob 0x39F428       # print one blob
  python tools/ps2_vtables.py --class cNetworkManager
  python tools/ps2_vtables.py --unexplained         # blobs with slots that did not name in
  python tools/ps2_vtables.py --pc-global 0x00549fbc         # resolve vtable
  python tools/ps2_vtables.py --pc-vtable 0x00535BE8         # PC slot map + arity
  python tools/ps2_vtables.py --pc-arity 0x004B2830,0x004B27D0

Writes ONLY docs/evidence/_audit/ps2-vtables.json (or --out). Reads everything
else. Does not compile, does not annotate Ghidra, does not touch status.json.
"""
import argparse
import collections
import datetime
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
MAP_PATH = os.path.join(ROOT, "docs", "reference", "LR2.MAP")
ELF_PATH = os.path.join(ROOT, "docs", "reference", "LR2", "SLES_504.43")
EXE_PATH = os.path.join(ROOT, "docs", "reference", "LR2", "LEGO Racers 2.exe")
STATUS_PATH = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")
DEFAULT_OUT = os.path.join(ROOT, "docs", "evidence", "_audit", "ps2-vtables.json")

VTBL_REGION = ".vtables"
CODE_SECTIONS = {".text"}
# One row of the LR2.MAP ".main" symbol table:
#   "  00322100 00000008 .text   cNetworkManager::GetLocalPlayerGameID()	(Network.cpp)"
SYM_RX = re.compile(r"^ +([0-9A-Fa-f]{8}) +([0-9A-Fa-f]{8}) +(\S+) +(\S.*?)\t\((.*?)\) *$", re.M)


def hx(v):
    return "0x%08X" % v


# ---------------------------------------------------------------- PS2 oracles
def parse_map(path=MAP_PATH):
    """Every LR2.MAP symbol row -> {addr,size,section,name,compiland,line}."""
    txt = open(path, "r", encoding="utf-8", errors="replace").read()
    syms = []
    for m in SYM_RX.finditer(txt):
        addr, size, sec, name, comp = m.groups()
        syms.append({
            "addr": int(addr, 16),
            "size": int(size, 16),
            "section": sec,
            "name": name,
            "compiland": comp.strip(),
            "line": txt.count("\n", 0, m.start()) + 1,
            "is_section_sym": name.startswith(".") or name == sec,
        })
    return syms


def section_extents(syms):
    """MAP section -> (lo, hi); the link is one flat image so extents are real."""
    ext = collections.defaultdict(lambda: [1 << 30, 0])
    for s in syms:
        e = ext[s["section"]]
        e[0] = min(e[0], s["addr"])
        e[1] = max(e[1], s["addr"] + max(s["size"], 4))
    return {k: (v[0], v[1]) for k, v in ext.items()}


def make_region_lookup(ext):
    def region(va):
        hits = [k for k, (lo, hi) in ext.items() if lo <= va < hi]
        if not hits:
            return "unknown"
        return min(hits, key=lambda k: ext[k][1] - ext[k][0])
    return region


class Elf(object):
    """The flat-`main` PS2 ELF. Verifies base/offset before anything trusts it."""

    def __init__(self, path=ELF_PATH, verify=True):
        self.data = open(path, "rb").read()
        if self.data[:4] != b"\x7fELF":
            raise SystemExit("not an ELF: %s" % path)
        e_phoff, = struct.unpack_from("<I", self.data, 0x1C)
        e_phentsize, = struct.unpack_from("<H", self.data, 0x2A)
        e_phnum, = struct.unpack_from("<H", self.data, 0x2C)
        e_shoff, = struct.unpack_from("<I", self.data, 0x20)
        e_shentsize, = struct.unpack_from("<H", self.data, 0x2E)
        e_shnum, = struct.unpack_from("<H", self.data, 0x30)
        e_shstrndx, = struct.unpack_from("<H", self.data, 0x32)
        segs = []
        for i in range(e_phnum):
            p = struct.unpack_from("<8I", self.data, e_phoff + i * e_phentsize)
            segs.append({"type": p[0], "off": p[1], "vaddr": p[2],
                         "filesz": p[4], "memsz": p[5]})
        shstr = struct.unpack_from("<10I", self.data,
                                   e_shoff + e_shstrndx * e_shentsize)[4]
        secs = []
        for i in range(e_shnum):
            a = struct.unpack_from("<10I", self.data, e_shoff + i * e_shentsize)
            nm = self.data[shstr + a[0]:self.data.index(b"\x00", shstr + a[0])]
            secs.append({"name": nm.decode("utf-8", "replace"), "type": a[1],
                         "off": a[4], "addr": a[3], "size": a[5]})
        mains = [s for s in secs if s["name"] == "main"]
        if len(mains) != 1:
            raise SystemExit("expected exactly one main section, got %d" % len(mains))
        self.sections, self.segments = secs, segs
        self.base, self.off = mains[0]["addr"], mains[0]["off"]
        self.filesz = mains[0]["size"]
        self.vaddr_end = self.base + self.filesz
        if verify and (self.base != 0x200000 or self.off != 0x100):
            raise SystemExit("unexpected main base/off %s/%s (expected 0x200000/0x100)"
                             % (hx(self.base), hx(self.off)))
        load = [s for s in segs if s["type"] == 1]
        self.note = {
            "main_addr": hx(self.base), "main_off": hx(self.off),
            "main_filesz": hx(self.filesz),
            "largest_segment_memsz": hx(max(s["memsz"] for s in load)),
            "elf_sections": [s["name"] for s in secs if s["type"] == 1],
            "note": "one flat PT_LOAD/PROGBITS main carries text+rodata+data+bss; "
                    "LR2.MAP section names are logical, not ELF sections",
        }

    def dword(self, va):
        o = self.off + (va - self.base)
        if o < 0 or o + 4 > len(self.data):
            return None
        return struct.unpack_from("<I", self.data, o)[0]


# ------------------------------------------------------------- name parsing
def class_of(name):
    """cNetworkManager::Foo(int) -> cNetworkManager; plain C function -> None."""
    head = name.split("(")[0]
    if "::" not in head:
        return None
    return head.split("::")[0].strip()


def params_of(name):
    """'(int*,int&)' from 'cFoo::Bar(int*,int&)'; None if unparseable."""
    i = name.find("(")
    if i < 0 or not name.rstrip().endswith(")"):
        return None
    inner = name[i + 1:name.rstrip().rfind(")")].strip()
    if inner in ("", "void"):
        return []
    depth, cur, out = 0, "", []
    for ch in inner:
        if ch in "(<[":
            depth += 1
        elif ch in ")>]":
            depth -= 1
        if ch == "," and depth == 0:
            out.append(cur.strip())
            cur = ""
        else:
            cur += ch
    if cur.strip():
        out.append(cur.strip())
    return out


def n_params(name):
    ps = params_of(name)
    return None if ps is None else len(ps)


# ------------------------------------------------------------------- harvest
class Ctx(object):
    """Resolved oracles shared by both harvest passes."""

    def __init__(self, syms):
        self.code_starts = collections.defaultdict(list)
        for s in syms:
            if s["section"] in CODE_SECTIONS and not s["is_section_sym"]:
                self.code_starts[s["addr"]].append(s)
        addrs = sorted(self.code_starts)
        if not addrs:
            raise SystemExit("no .text symbols parsed -- LR2.MAP format changed?")
        self.code_lo = addrs[0]
        self.code_hi = max(a + max(s["size"], 4) for a in addrs for s in self.code_starts[a])
        self.n_text = len(addrs)
        self.ext = section_extents(syms)
        self.region = make_region_lookup(self.ext)
        self.vt_syms = sorted([s for s in syms if s["section"] == VTBL_REGION],
                              key=lambda s: s["addr"])
        self.n_vt = len(self.vt_syms)

    def slot(self, elf, sva, i):
        tgt = elf.dword(sva)
        hits = self.code_starts.get(tgt, []) if tgt is not None else []
        if hits:
            kind = "named"
        elif tgt == 0:
            kind = "pure_virtual_zero"
        elif tgt is not None and (tgt % 4) == 0 and self.code_lo <= tgt < self.code_hi:
            kind = "unnamed_code_target"
        else:
            kind = "non_code_value"
        nm = hits[0]["name"] if hits else None
        return {
            "index": i,
            "offset": "0x%02X" % (4 * i),
            "slot_va": hx(sva),
            "ps2_addr": hx(tgt) if tgt is not None else None,
            "slot_kind": kind,
            "name": nm,
            "class": class_of(nm) if nm else None,
            "compiland": hits[0]["compiland"] if hits else None,
            "ps2_size": hits[0]["size"] if hits else None,
            "map_line": hits[0]["line"] if hits else None,
            "aliases": [h["name"] for h in hits[1:]] if len(hits) > 1 else None,
            "in_params": n_params(nm) if nm else None,
            "named": bool(hits),
        }


def _classes_of(slots):
    c = collections.Counter()
    for s in slots:
        if s["class"]:
            c[s["class"]] += 1
    return c


def _finish(blob, slots, classes, named, count, reg, conf, reason, extra_flags):
    zero = sum(1 for s in slots if s["slot_kind"] == "pure_virtual_zero")
    unexplained = sum(1 for s in slots if s["slot_kind"] in
                      ("unnamed_code_target", "non_code_value"))
    flags = list(extra_flags)
    if zero:
        flags.append("has_zero_slots_%d" % zero)
    if unexplained:
        flags.append("has_unexplained_slots_%d" % unexplained)
    if len(classes) > 1:
        flags.append("mixed_class")
    blob.update({
        "region": reg,
        "is_vtable": reg == VTBL_REGION,
        "slot_count": count,
        "named_slots": named,
        "zero_slots": zero,
        "unexplained_slots": unexplained,
        "named_ratio": round(named / float(count), 4) if count else 0.0,
        "partial": (named != count),
        "confidence": conf,
        "confidence_reason": reason,
        "flags": flags,
        "compilands": sorted(set(s["compiland"] for s in slots if s["compiland"])),
        "member_class_prefixes": dict(classes),
        "slots": slots,
    })
    return blob


def harvest(elf, syms, min_slots=2):
    ctx = Ctx(syms)
    blobs = []
    covered = set()

    # ---- pass 1: anchored on the oracle .vtables symbols (authoritative extent)
    for idx, s in enumerate(ctx.vt_syms):
        addr = s["addr"] + 8
        count = (max(s["size"], 8) - 8) // 4
        for i in range(count):
            covered.add(addr + 4 * i)
        slots = [ctx.slot(elf, addr + 4 * i, i) for i in range(count)]
        named = sum(1 for x in slots if x["named"])
        classes = _classes_of(slots)
        sym_cls = s["name"].replace("::__vt", "").strip()
        ott = elf.dword(s["addr"])
        ti = elf.dword(s["addr"] + 4)
        extra = []
        if ott not in (0, None):
            extra.append("offset_to_top_nonzero_%d" % ott)
        if ti:
            extra.append("type_info_nonzero")
        nxt = ctx.vt_syms[idx + 1]["addr"] if idx + 1 < len(ctx.vt_syms) else None
        if nxt is not None and addr + 4 * count > nxt:
            extra.append("symbol_span_overlaps_next_symbol")
        if classes and sym_cls not in classes and named:
            extra.append("no_member_matches_symbol_class")
        guess = sym_cls or (max(classes, key=lambda k: (classes[k], k)) if classes else None)
        basis = ("oracle_vtbl_symbol" if sym_cls else
                 ("common-member-prefix" if len(classes) == 1 else
                  ("majority-member-prefix" if classes else None)))
        unexplained = sum(1 for x in slots if not x["named"]
                          and x["slot_kind"] != "pure_virtual_zero")
        if count and named == count:
            conf = "high"
        elif count and not unexplained:
            conf = "medium"
        else:
            conf = "low"
        reason = ("%d/%d slots named, %d pure-virtual-zero, %d unexplained; anchored on %s "
                  "size %s (LR2.MAP:%d)" % (named, count, sum(1 for x in slots
                  if x["slot_kind"] == "pure_virtual_zero"), unexplained, s["name"],
                  hx(s["size"]), s["line"]))
        b = {"addr": hx(addr), "end_exclusive": hx(addr + 4 * count), "origin": "map_vtables_symbol",
             "class_guess": guess, "class_guess_basis": basis,
             "vtbl_symbol": {"name": s["name"], "addr": hx(s["addr"]), "size": hx(s["size"]),
                             "compiland": s["compiland"], "map_line": s["line"],
                             "expected_slots": count, "offset_to_top": hx(ott) if ott is not None
                             else None, "type_info": hx(ti) if ti is not None else None},
             "header_dwords": [hx(ott) if ott is not None else None,
                               hx(ti) if ti is not None else None]}
        blobs.append(_finish(b, slots, classes, named, count, ctx.region(addr), conf,
                             reason, extra))

    # ---- pass 2: oracle-free maximal code-pointer runs (jump tables, unnamed tables)
    runs, start = [], None
    va, end = elf.base, elf.vaddr_end - ((elf.vaddr_end - elf.base) % 4)
    while va < end:
        v = elf.dword(va)
        if v is not None and (v % 4) == 0 and ctx.code_lo <= v < ctx.code_hi:
            if start is None:
                start = va
            va += 4
            continue
        if start is not None and (va - start) // 4 >= min_slots:
            runs.append((start, (va - start) // 4))
        start = None
        va += 4
    if start is not None and (end - start) // 4 >= min_slots:
        runs.append((start, (end - start) // 4))

    for addr, count in runs:
        inside = [a for a in range(addr, addr + 4 * count, 4) if a in covered]
        if len(inside) * 2 >= count:      # mostly already anchored -- skip the duplicate
            continue
        slots = [ctx.slot(elf, addr + 4 * i, i) for i in range(count)]
        named = sum(1 for x in slots if x["named"])
        classes = _classes_of(slots)
        reg = ctx.region(addr)
        guess = (max(classes, key=lambda k: (classes[k], k)) if classes else None)
        basis = ("common-member-prefix" if len(classes) == 1 else
                 ("majority-member-prefix" if classes else None))
        unexplained = sum(1 for x in slots if not x["named"]
                          and x["slot_kind"] != "pure_virtual_zero")
        conf = "low" if unexplained else ("medium" if named else "low")
        reason = ("pointer scan only (no LR2.MAP .vtables symbol covers it); %d/%d named; "
                  "region %s%s" % (named, count, reg,
                  " -- switch jump table / function-pointer data, not a vtable"
                  if reg != VTBL_REGION else ""))
        b = {"addr": hx(addr), "end_exclusive": hx(addr + 4 * count), "origin": "pointer_scan",
             "class_guess": guess, "class_guess_basis": basis, "vtbl_symbol": None,
             "header_dwords": [hx(elf.dword(addr - 8)) if addr >= elf.base + 8 else None,
                               hx(elf.dword(addr - 4)) if addr >= elf.base + 4 else None]}
        blobs.append(_finish(b, slots, classes, named, count, reg, conf, reason,
                             ["no_vtbl_symbol"] + (["not_in_vtables_region"]
                                                   if reg != VTBL_REGION else [])))
    blobs.sort(key=lambda b: int(b["addr"], 16))
    info = {"code_lo": hx(ctx.code_lo), "code_hi": hx(ctx.code_hi),
            "text_symbols": ctx.n_text, "vtable_symbols": ctx.n_vt,
            "map_line_format": "addr size section name<TAB>(compiland)"}
    return blobs, info


def status_names():
    try:
        st = json.load(open(STATUS_PATH, "r", encoding="utf-8"))
    except Exception:
        return set()
    return set((row.get("ps2_name") or "").strip()
               for row in st.get("functions", {}).values()) - {""}


def summarize(blobs):
    names, vnames = set(), set()
    for b in blobs:
        for s in b["slots"]:
            if s["named"]:
                names.add(s["name"])
                if b["is_vtable"]:
                    vnames.add(s["name"])
    att = status_names()
    anch = [b for b in blobs if b["origin"] == "map_vtables_symbol"]
    scan = [b for b in blobs if b["origin"] == "pointer_scan"]
    vt = [b for b in blobs if b["is_vtable"]]
    return {
        "blobs": len(blobs),
        "anchored_vtables_from_map_symbols": len(anch),
        "pointer_scan_only_runs": len(scan),
        "pointer_scan_runs_named_zero_probable_jump_tables":
            sum(1 for b in scan if b["named_slots"] == 0),
        "blobs_in_vtables_region": len(vt),
        "blobs_fully_named": sum(1 for b in vt if not b["partial"]),
        "blobs_partial": sum(1 for b in vt if b["partial"]),
        "blobs_high_confidence": sum(1 for b in vt if b["confidence"] == "high"),
        "blobs_with_unexplained_slots": sum(1 for b in vt if b["unexplained_slots"]),
        "classes": len(set(b["class_guess"] for b in anch if b["class_guess"])),
        "slots_vtables": sum(b["slot_count"] for b in vt),
        "named_slots_vtables": sum(b["named_slots"] for b in vt),
        "zero_slots_vtables": sum(b["zero_slots"] for b in vt),
        "unexplained_slots_vtables": sum(b["unexplained_slots"] for b in vt),
        "slots_all_runs": sum(b["slot_count"] for b in blobs),
        "distinct_oracle_names_all_runs": len(names),
        "distinct_oracle_names_from_vtables": len(vnames),
        "oracle_names_already_in_status_json": len(vnames & att) if att else None,
        "oracle_names_NOT_in_status_json": len(vnames - att) if att else None,
    }


# ------------------------------------------------------------------- PC side
class Pe(object):
    def __init__(self, path=EXE_PATH):
        self.data = open(path, "rb").read()
        pe, = struct.unpack_from("<I", self.data, 0x3C)
        if self.data[pe:pe + 4] != b"PE\0\0":
            raise SystemExit("not a PE: %s" % path)
        nsec, = struct.unpack_from("<H", self.data, pe + 6)
        opt, = struct.unpack_from("<H", self.data, pe + 20)
        self.image_base, = struct.unpack_from("<I", self.data, pe + 52)
        self.secs, self.order = {}, []
        for i in range(nsec):
            o = pe + 24 + opt + i * 40
            nm = self.data[o:o + 8].rstrip(b"\x00").decode()
            vsz, va, rsz, raw = struct.unpack_from("<4I", self.data, o + 8)
            self.secs[nm] = {"va": self.image_base + va, "vsz": vsz, "rsz": rsz, "raw": raw}
            self.order.append(nm)

    def section_of(self, va):
        for nm in self.order:
            s = self.secs[nm]
            span = max(s["vsz"], s["rsz"])
            if s["raw"] and s["va"] <= va < s["va"] + span:
                return nm, s["raw"] + (va - s["va"])
        return None, None

    def read(self, va, n):
        nm, off = self.section_of(va)
        return None if nm is None else self.data[off:off + n]

    def dword(self, va):
        b = self.read(va, 4)
        return struct.unpack("<I", b)[0] if b else None

    def function_starts(self):
        """Every address some vtable points at, sorted -- a free function-start index.

        Scanning .rdata/.data for code-pointer runs yields thousands of real
        function entries. Used only to BOUND the arity scan: a function cannot
        run past the entry of another known function.
        """
        if getattr(self, "_starts", None) is not None:
            return self._starts
        t = self.secs[".text"]
        lo, hi = t["va"], t["va"] + max(t["vsz"], t["rsz"])
        found = set()
        # (a) every pointer that lives in a data section and lands in .text:
        #     vtable slots, callback tables, WORKAROUND thunks -- real entries.
        for nm in self.order:
            if nm in (".text", ".rsrc"):
                continue
            sec = self.secs[nm]
            if not sec["raw"]:
                continue
            blob = self.read(sec["va"], sec["rsz"] - 4) or b""
            for i in range(0, len(blob) - 3, 4):
                v, = struct.unpack_from("<I", blob, i)
                if lo <= v < hi and (v % 4) == 0:
                    found.add(v)
        # (b) every direct-call target (E8 rel32) -- MSVC only calls entries, and
        #     without this the index misses ~40%% of the functions, which let a
        #     tail scan run past the real epilogue into a neighbour (0x004F4710).
        tb = self.read(t["va"], t["rsz"]) or b""
        i = 0
        while True:
            i = tb.find(b"\xe8", i)
            if i < 0:
                break
            rel, = struct.unpack_from("<i", tb, i + 1) if i + 5 <= len(tb) else (0,)
            tgt = t["va"] + i + 5 + rel
            # 4-alignment filter: a 0xE8 byte inside an immediate/displacement is
            # a false call, and every real entry in this image is 4-aligned.
            if lo <= tgt < hi and (tgt % 4) == 0:
                found.add(tgt)
            i += 1
        # (c) MSVC pads between functions: after "ret"/"ret N" + NOP/INT3 padding
        #     the next byte begins a function.
        run = 0
        for i in range(2, len(tb) - 1):
            b0, b1 = tb[i - 1], tb[i]
            if b1 in (0x90, 0xCC) and b0 in (0x90, 0xCC):
                run += 1
            else:
                if run >= 1 and (tb[i - 1 - run] == 0xC3 or tb[i - 1 - run] == 0xC2):
                    v = t["va"] + i
                    if lo <= v < hi and (v % 4) == 0:
                        found.add(v)
                run = 0
        self._starts = sorted(found)
        return self._starts

    def next_start_after(self, va):
        import bisect
        st = self.function_starts()
        i = bisect.bisect_right(st, va)
        return st[i] if i < len(st) else None


def pc_find_writers(pe, obj_va, want_vptr=None):
    """Every "c7 05 <obj_va> <imm32>" = mov dword ptr [obj_va], imm32 in .text."""
    s = pe.secs[".text"]
    blob = pe.read(s["va"], s["rsz"])
    pat = b"\xc7\x05" + struct.pack("<I", obj_va)
    out, i = [], 0
    while True:
        j = blob.find(pat, i)
        if j < 0:
            break
        imm, = struct.unpack_from("<I", blob, j + len(pat))
        va = s["va"] + j
        if want_vptr is None or imm == want_vptr:
            out.append({"at": hx(va), "imm32": hx(imm),
                        "imm32_section": pe.section_of(imm)[0]})
        i = j + 1
    return out


def pc_vtable(pe, vaddr, max_slots=256):
    t = pe.secs[".text"]
    lo, hi = t["va"], t["va"] + max(t["vsz"], t["rsz"])
    slots = []
    for i in range(max_slots):
        v = pe.dword(vaddr + 4 * i)
        if v is None or not (lo <= v < hi):
            break
        slots.append({"index": i, "offset": "0x%02X" % (4 * i),
                      "pc_addr": hx(vaddr + 4 * i), "target": hx(v)})
    return slots


# pop reg / leave / the E5 of "mov esp,ebp" / jmp / nop -- what MSVC puts before a ret
_PAD = (0x90, 0xCC)          # MSVC pads function tails with NOP / INT3


def pc_ret_arity(pe, target_va, window=0x800):
    """Stack-arg count of a PC function, read off its TAIL "ret N".

    The function is bounded by the next known function entry (see
    Pe.function_starts), the tail is scanned BACKWARD, and padding is skipped:
    every function in this image ends in "ret" (C3) or "ret N" (C2 imm16)
    followed by NOP/INT3 padding. Backward, not forward, because a forward linear
    scan has no instruction boundaries -- it overran into the next function and
    reported a stranger's ret 8 for a nullary slot (seen on 0x004B27D0).
    Returns (stack_args, note); stack_args is None when nothing tail-shaped fits.
    """
    nxt = pe.next_start_after(target_va)
    if nxt is not None:
        window = min(window, nxt - target_va)
    if window < 3:
        return None, "no room before the next known function at %s" % hx(nxt or 0)
    buf = pe.read(target_va, window)
    if not buf:
        return None, "unreadable"
    for i in range(len(buf) - 1, -1, -1):
        b = buf[i]
        if b == 0xC3:
            return 0, "ret at %s (tail scan)" % hx(target_va + i)
        if b == 0xC2 and i + 3 <= len(buf):
            n, = struct.unpack_from("<H", buf, i + 1)
            if n % 4 == 0 and n <= 0x400:
                return n, "ret 0x%X at %s (tail scan)" % (n, hx(target_va + i))
    return None, "no ret-shaped tail in 0x%X bytes" % len(buf)


# --------------------------------------------------------------------- main
def build(min_slots, verify):
    elf = Elf(verify=verify)
    syms = parse_map()
    blobs, info = harvest(elf, syms, min_slots)
    totals = summarize(blobs)
    return elf, blobs, totals, info


def write_json(path, blobs, totals, info, elf_note):
    doc = {
        "generated": datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S"),
        "tool": "tools/ps2_vtables.py",
        "sources": {
            "map": os.path.relpath(MAP_PATH, ROOT).replace("\\", "/"),
            "elf": os.path.relpath(ELF_PATH, ROOT).replace("\\", "/"),
            "elf_main": elf_note,
        },
        "conventions": {
            "blob_addr": "address of slot 0. The LR2.MAP .vtables symbol sits at "
                         "blob_addr-8: dword[0]=offset-to-top, dword[1]=type_info.",
            "origin": "map_vtables_symbol = anchored on the oracle symbol (authoritative "
                      "extent). pointer_scan = maximal code-pointer run the oracle does not "
                      "name; those in .rodata are switch jump tables, not vtables.",
            "slot_kind": "named = the dword resolves to a LR2.MAP .text symbol. "
                         "pure_virtual_zero = the dword is 0 (pure/unimplemented slot; a "
                         "measured fact, not a tool gap). unnamed_code_target = points into "
                         "code but not on a symbol start. non_code_value = anything else.",
            "confidence": "high = every slot named. medium = every slot explained (named or "
                          "zero) but not all named. low = PARTIAL: at least one slot is "
                          "unexplained, and those slots carry name:null -- never guessed.",
            "displacement_rule": "PS2 vcall disp = PC vcall disp + 8: the SN build keeps the "
                         "vptr at the vtable SYMBOL base so its displacement counts the two "
                         "header dwords. Resolve by address: ps2 target = (__vt addr)+ps2_disp, "
                         "pc target = (pc vtable)+pc_disp; index = pc_disp/4 = (ps2_disp-8)/4.",
            "arity": "in_params = parameter count of the oracle signature. On PC under "
                     "thiscall, stack args == in_params (this is in ECX), so a PC ret N "
                     "must equal 4*in_params.",
        },
        "totals": totals,
        "code_space": info,
        "blobs": blobs,
    }
    os.makedirs(os.path.dirname(path), exist_ok=True)
    tmp = path + ".tmp"
    with open(tmp, "w", encoding="utf-8", newline="\n") as fh:
        json.dump(doc, fh, indent=1, ensure_ascii=False)
        fh.write("\n")
    os.replace(tmp, path)
    return doc


def find_blob(blobs, addr):
    return [b for b in blobs if int(b["addr"], 16) == addr]


def print_blob(b):
    vts = b["vtbl_symbol"]
    print("blob %s  region=%s  origin=%s  slots=%d  class_guess=%s (%s)"
          % (b["addr"], b["region"], b["origin"], b["slot_count"], b["class_guess"],
             b["class_guess_basis"]))
    print("  confidence=%s partial=%s named=%d zero=%d unexplained=%d"
          % (b["confidence"], b["partial"], b["named_slots"], b["zero_slots"],
             b["unexplained_slots"]))
    print("  reason=%s" % b["confidence_reason"])
    print("  flags=%s" % (",".join(b["flags"]) or "-"))
    if vts:
        print("  oracle symbol: %s @ %s size %s (%s) offset_to_top=%s"
              % (vts["name"], vts["addr"], vts["size"], vts["compiland"],
                 vts["offset_to_top"]))
    print("  idx off   ps2        n  kind                name | compiland")
    for s in b["slots"]:
        print("  %3d %-5s %-10s %-2s %-19s %s | %s"
              % (s["index"], s["offset"], s["ps2_addr"],
                 "-" if s["in_params"] is None else s["in_params"], s["slot_kind"],
                 s["name"] or "(not guessed)", s["compiland"] or "-"))


def selftest(blobs):
    """The facts proven by hand on 2026-10-16 -- the tool must reproduce them."""
    checks = []
    hits = find_blob(blobs, 0x39F428)
    checks.append(("blob 0x39F428 exists", bool(hits), "found %d" % len(hits)))
    if hits:
        b = hits[0]
        s24 = b["slots"][24] if len(b["slots"]) > 24 else {}
        checks += [
            ("region == .vtables", b["region"] == VTBL_REGION, b["region"]),
            ("origin == map_vtables_symbol", b["origin"] == "map_vtables_symbol", b["origin"]),
            ("slot_count == 34", b["slot_count"] == 34, str(b["slot_count"])),
            ("all slots named", b["named_slots"] == 34, str(b["named_slots"])),
            ("confidence == high", b["confidence"] == "high", b["confidence"]),
            ("slot 24 name == GetLocalPlayerGameID",
             s24.get("name") == "cNetworkManager::GetLocalPlayerGameID()", s24.get("name")),
            ("slot 24 ps2_addr == 0x00322100", s24.get("ps2_addr") == "0x00322100",
             s24.get("ps2_addr")),
            ("class_guess == cNetworkManager", b["class_guess"] == "cNetworkManager",
             b["class_guess"]),
            ("oracle symbol cNetworkManager::__vt",
             bool(b["vtbl_symbol"]) and b["vtbl_symbol"]["name"] == "cNetworkManager::__vt",
             b["vtbl_symbol"]["name"] if b["vtbl_symbol"] else None),
            ("slot 12 == CloseSession (ledger says CloseServer)",
             "CloseSession" in (b["slots"][12]["name"] or ""), b["slots"][12]["name"]),
            ("slot 14 == CloseServer (ledger says CloseSession)",
             "CloseServer" in (b["slots"][14]["name"] or ""), b["slots"][14]["name"]),
            ("slot 30 == IsFrameAvailable",
             "IsFrameAvailable" in (b["slots"][30]["name"] or ""), b["slots"][30]["name"]),
            ("slot 31 == StopForData",
             "StopForData" in (b["slots"][31]["name"] or ""), b["slots"][31]["name"]),
        ]
    fails = [c for c in checks if c[1] is not True]
    for nm, got, detail in checks:
        print("  [%s] %s  (%s)" % ("PASS" if got is True else "FAIL", nm, detail))
    print("SELFTEST %s (%d/%d)" % ("PASS" if not fails else "FAIL",
                                   len(checks) - len(fails), len(checks)))
    return 1 if fails else 0


def main(argv=None):
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    ap = argparse.ArgumentParser(description="PS2 vtable blob harvest (LR2.MAP + SLES_504.43)")
    ap.add_argument("--out", default=DEFAULT_OUT)
    ap.add_argument("--min-slots", type=int, default=2, help="min length of a pointer-scan run")
    ap.add_argument("--no-verify", action="store_true",
                    help="skip the main-section base/offset assertion (not recommended)")
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--blob", help="print one blob (by slot-0 address)")
    ap.add_argument("--class", dest="klass", help="print blobs whose class guess matches")
    ap.add_argument("--unexplained", action="store_true",
                    help="list vtable blobs with slots that did not name in")
    ap.add_argument("--quiet", action="store_true")
    ap.add_argument("--corroborate", nargs=2, metavar=("PS2_BLOB", "PC_VTABLE"),
                    help="attach a pc_slot_map to the blob if the PC side matches by arity")
    ap.add_argument("--ps2-vcalls", metavar="PS2_FN",
                    help="decode lw t9,disp(rs) vcalls in a PS2 function (applies +8 rule)")
    ap.add_argument("--vtbl", help="with --ps2-vcalls: the __vt symbol or blob address")
    ap.add_argument("--pair-check", action="store_true",
                    help="test the +8 rule on PC/PS2 function twins rowed in status.json")
    ap.add_argument("--limit", type=int, default=400)
    ap.add_argument("--pc-global", help="resolve a PC singleton global -> object -> vtable")
    ap.add_argument("--pc-vtable", help="dump a PC vtable slot map + arity per slot")
    ap.add_argument("--pc-arity", help="comma list of PC targets -> ret N arity")
    ap.add_argument("--ps2-json", default=DEFAULT_OUT,
                    help="harvest JSON to align --pc-vtable against")
    args = ap.parse_args(argv)

    if args.pc_arity:
        pe = Pe()
        for t in args.pc_arity.split(","):
            va = int(t, 16)
            n, why = pc_ret_arity(pe, va)
            print("%s ret=%s (%s)" % (hx(va), n if n is not None else "?", why))
        return 0

    if args.pc_vtable:
        pe = Pe()
        va = int(args.pc_vtable, 16)
        slots = pc_vtable(pe, va)
        print("PC vtable %s  slots=%d" % (hx(va), len(slots)))
        ref = None
        try:
            doc = json.load(open(args.ps2_json, encoding="utf-8"))
            for b in doc["blobs"]:
                if b["is_vtable"] and b["slot_count"] == len(slots):
                    ref = b
                    break
        except Exception as e:
            print("  (ps2 json unavailable: %s)" % e)
        bad = 0
        for s in slots:
            n, _ = pc_ret_arity(pe, int(s["target"], 16))
            extra = ""
            if ref:
                r = ref["slots"][s["index"]]
                exp = r["in_params"]
                ok = "?" if (n is None or exp is None) else ("OK" if n == exp else "MISMATCH")
                if ok == "MISMATCH":
                    bad += 1
                extra = " | ps2 %-10s %-46s stack=%s pc_ret_args=%s %s" % (
                    r["ps2_addr"], (r["name"] or "*UNNAMED*")[:46], exp, n, ok)
            print("  %3d %-5s -> %-10s%s" % (s["index"], s["offset"], s["target"], extra))
        if ref:
            print("  aligned against PS2 blob %s class=%s ; arity mismatches=%d"
                  % (ref["addr"], ref["class_guess"], bad))
        else:
            print("  (no PS2 vtable with %d slots in %s)" % (len(slots), args.ps2_json))
        return 0

    if args.pc_global:
        pe = Pe()
        g = int(args.pc_global, 16)
        obj = pe.dword(g)
        if obj is None:
            print("global %s unreadable" % hx(g))
            return 1
        print("global %s static-init dword = %s (section %s)"
              % (hx(g), hx(obj), pe.section_of(obj)[0]))
        w = pc_find_writers(pe, obj)
        print("c7 05 <%s> writers in .text: %d" % (hx(obj), len(w)))
        for x in w:
            print("   at %s: mov dword ptr [%s], %s   (target section %s)"
                  % (x["at"], hx(obj), x["imm32"], x["imm32_section"]))
        vts = [x for x in w if x["imm32_section"] == ".rdata"]
        if len(vts) == 1:
            v = int(vts[0]["imm32"], 16)
            print("-> PC vtable = %s  slots=%d" % (hx(v), len(pc_vtable(pe, v))))
        elif not w:
            print("-> no static writer: this method does not apply (the vptr may be set by a "
                  "base ctor, a placement new, or the global may not be a static object)")
        else:
            print("-> ambiguous: %d writers whose imm32 is in .rdata" % len(vts))
        return 0

    if args.pair_check:
        pair_check(limit=args.limit)
        return 0

    if args.corroborate:
        _elf, blobs, _t, _i = build(2, True)
        return corroborate(blobs, int(args.corroborate[0], 16), int(args.corroborate[1], 16))

    if args.ps2_vcalls:
        elf = Elf()
        syms = parse_map()
        vt = None
        if args.vtbl:
            v = int(args.vtbl, 16)
            for srow in syms:
                if srow["section"] == VTBL_REGION and srow["addr"] in (v, v - 8):
                    vt = srow["addr"]
                    break
            if vt is None:
                print("no .vtables symbol at %s (pass the symbol address or the blob address)"
                      % args.vtbl)
                return 1
        print(json.dumps(ps2_vcalls(elf, syms, int(args.ps2_vcalls, 16), vt), indent=1))
        return 0

    elf, blobs, totals, info = build(args.min_slots, not args.no_verify)

    if args.selftest:
        return selftest(blobs)
    if args.unexplained:
        rows = [b for b in blobs if b["is_vtable"] and b["unexplained_slots"]]
        for b in sorted(rows, key=lambda x: -x["unexplained_slots"]):
            print("%s %-28s slots=%-4d named=%-4d zero=%-4d unexplained=%-4d %s"
                  % (b["addr"], b["class_guess"], b["slot_count"], b["named_slots"],
                     b["zero_slots"], b["unexplained_slots"],
                     (b["vtbl_symbol"] or {}).get("compiland", "")))
            kinds = collections.Counter(s["slot_kind"] for s in b["slots"])
            print("     %s" % dict(kinds))
        print("%d vtable blobs with unexplained slots" % len(rows))
        return 0
    if args.blob:
        for b in find_blob(blobs, int(args.blob, 16)):
            print_blob(b)
        return 0
    if args.klass:
        hits = [b for b in blobs if b["class_guess"] == args.klass]
        if not hits:
            hits = [b for b in blobs if b["vtbl_symbol"]
                    and args.klass.lower() in b["vtbl_symbol"]["name"].lower()]
        for b in hits:
            print_blob(b)
        if not hits:
            print("no blob for %s" % args.klass)
            return 1
        return 0

    write_json(args.out, blobs, totals, info, elf.note)
    if not args.quiet:
        print("harvest -> %s" % os.path.relpath(args.out, ROOT).replace("\\", "/"))
        for k, v in totals.items():
            print("  %-50s %s" % (k, v))
        print("  code space %s..%s (.text syms=%d, .vtables syms=%d)"
              % (info["code_lo"], info["code_hi"], info["text_symbols"],
                 info["vtable_symbols"]))
    return 0


# ------------------------------------------------- PC<->PS2 displacement rule
# Measured 2026-10-16 (appended to docs/ai/autonomous-ops.md): a PS2 vcall
# displacement is the PC displacement PLUS 8, because the SN build keeps the
# vptr at the vtable SYMBOL base and its displacement counts the two header
# dwords (offset-to-top + type_info). Work in addresses, not slot numbers:
#     PS2 slot target = (__vt symbol addr) + ps2_disp
#     PC  slot target = (PC vtable addr)   + pc_disp
#     ps2_disp == pc_disp + 8   and   index == pc_disp/4 == (ps2_disp-8)/4
# Proven on cNetworkManager TransmitMessage: PC call [EDX+0x48] vs PS2
# 0x003057C0 lw t9,0x50(t9), same five args.
LW_T9_MASK = 0xFC1F0000
LW_T9_BITS = (0x23 << 26) | (25 << 16)   # lw t9, imm(rs)
MIPS_GPR = ["zero", "at", "v0", "v1", "a0", "a1", "a2", "a3", "t0", "t1", "t2", "t3",
            "t4", "t5", "t6", "t7", "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7",
            "t8", "t9", "k0", "k1", "gp", "sp", "fp", "ra"]


def slot_index_from_pc_disp(disp):
    return disp // 4


def slot_index_from_ps2_disp(disp):
    return None if disp < 8 else (disp - 8) // 4


def ps2_slot_target(vtbl_symbol_addr, ps2_disp):
    """The +8 rule as one address computation."""
    return vtbl_symbol_addr + ps2_disp


def ps2_vcalls(elf, syms, fn_addr, vtbl_symbol_addr=None):
    """Decode every "lw t9, disp(rs)" in a PS2 function and resolve the slot.

    The function extent comes from LR2.MAP (the ELF's stored function extents are
    stubs), so sizes are never trusted from the image. With vtbl_symbol_addr each
    displacement becomes an address by the +8 rule and is looked up in LR2.MAP --
    that is corroboration, not a guess.
    """
    by_addr = {}
    for s in syms:
        if s["section"] in CODE_SECTIONS and not s["is_section_sym"]:
            by_addr.setdefault(s["addr"], s)
    sym = by_addr.get(fn_addr)
    if sym is None:
        return {"ps2_fn": hx(fn_addr), "error": "no LR2.MAP .text symbol at that address"}
    out = []
    for off in range(0, max(sym["size"], 4), 4):
        w = elf.dword(fn_addr + off)
        if w is None or (w & LW_T9_MASK) != LW_T9_BITS:
            continue
        rs = (w >> 21) & 31
        imm = w & 0xFFFF
        disp = imm - 0x10000 if imm >= 0x8000 else imm
        rec = {"at": hx(fn_addr + off), "disp": "0x%X" % disp, "base_reg": MIPS_GPR[rs]}
        if vtbl_symbol_addr is not None:
            # symbol + disp is the SLOT ADDRESS; the slot's CONTENT is the function.
            slot = vtbl_symbol_addr + disp
            fn = elf.dword(slot) if slot >= elf.base else None
            ts = by_addr.get(fn) if fn is not None else None
            rec["slot_addr"] = hx(slot)
            rec["slot_index"] = slot_index_from_ps2_disp(disp)
            rec["slot_target"] = hx(fn) if fn is not None else None
            rec["oracle_name"] = ts["name"] if ts else None
            rec["in_params"] = n_params(ts["name"]) if ts else None
            rec["equivalent_pc_disp"] = ("0x%X" % (disp - 8)) if disp >= 8 else None
        out.append(rec)
    return {"ps2_fn": hx(fn_addr), "ps2_name": sym["name"], "ps2_size": hx(sym["size"]),
            "compiland": sym["compiland"], "map_line": sym["line"],
            "vtbl_symbol": hx(vtbl_symbol_addr) if vtbl_symbol_addr else None,
            "vcall_count": len(out), "vcalls": out}


_REG = {0: "eax", 1: "ecx", 2: "edx", 3: "ebx", 4: "esp", 5: "ebp", 6: "esi", 7: "edi"}


def pc_writers_of_vtable(pe, vptr_va):
    """Every .text site that STORES this vtable pointer as an immediate.

    MSVC writes a vptr with "C7 /0 imm32" in three modrm shapes; only the first
    has a constant object address, so the static leg of the method does not
    always apply. Decoding all three is what makes "sole installer" mean
    something for classes that are not file-scope statics:
      c7 05 <obj32> <vptr>      mov dword ptr [obj], vptr      -> store_form
                                "static": obj IS the object address.
      c7 <mod00 rm!=5> <vptr>   mov dword ptr [reg], vptr      -> "this_ptr"
      c7 4x+disp8 / 8x+disp32   mov dword ptr [reg+disp], vptr -> "this_plus_disp"
    SIB-encoded stores (rm=4) are reported as "undecoded" rather than guessed.
    """
    s = pe.secs[".text"]
    blob = pe.read(s["va"], s["rsz"])
    pat = struct.pack("<I", vptr_va)
    out, i = [], 0
    while True:
        j = blob.find(pat, i)
        if j < 0:
            break
        form, obj, sec, reg = "immediate_not_a_store", None, None, None
        for disp in (4, 1, 0):
            k = j - disp - 1                    # index of the modrm byte
            if k < 1 or blob[k - 1] != 0xC7:
                continue
            modrm = blob[k]
            mod, rm = modrm >> 6, modrm & 7
            if rm == 4:
                form = "undecoded_sib"
                break
            if mod == 0 and rm == 5 and disp == 4:
                o, = struct.unpack_from("<I", blob, k + 1)
                form, obj, sec = "static", hx(o), pe.section_of(o)[0]
                break
            if (mod == 2 and disp == 4) or (mod == 1 and disp == 1) or (mod == 0 and disp == 0):
                form, reg = ("this_ptr" if mod == 0 else "this_plus_disp"), _REG[rm]
                break
        out.append({"at": hx(s["va"] + j), "store_form": form, "obj": obj,
                    "obj_section": sec, "reg": reg,
                    "bytes": blob[max(0, j - 7):j + 4].hex()})
        i = j + 1
    return out


def is_dtor(name):
    """True for an oracle method name whose member token starts with '~'."""
    if not name:
        return False
    head = name.split("(")[0].strip()
    return head.split("::")[-1].startswith("~")


def corroborate(blobs, blob_addr, pc_vptr, verbose=True):
    """Attach a pc_slot_map to a blob ONLY when the PC side corroborates by arity."""
    hits = [b for b in blobs if int(b["addr"], 16) == blob_addr]
    if not hits:
        print("no blob at %s" % hx(blob_addr))
        return 1
    b = hits[0]
    pe = Pe()
    pc = pc_vtable(pe, pc_vptr)
    writers = pc_writers_of_vtable(pe, pc_vptr)
    print("blob %s (%d slots)  vs  PC vtable %s (%d slots)"
          % (b["addr"], b["slot_count"], hx(pc_vptr), len(pc)))
    for w in writers:
        if w["store_form"] == "static":
            print("  installer: at %s mov dword ptr [%s], %s   (STATIC object in %s)"
                  % (w["at"], w["obj"], hx(pc_vptr), w["obj_section"]))
        elif w["store_form"] == "immediate_not_a_store":
            print("  immediate %s used at %s but NOT by a store (bytes %s)"
                  % (hx(pc_vptr), w["at"], w["bytes"]))
        else:
            print("  installer: at %s mov dword ptr [%s], %s   (%s: no constant object addr)"
                  % (w["at"], w["reg"], hx(pc_vptr), w["store_form"]))
    if len(pc) != b["slot_count"]:
        print("  REJECT: slot count differs (%d PC vs %d PS2); nothing written"
              % (len(pc), b["slot_count"]))
        return 1
    rows, checked, ok, mismatch, dtor = [], 0, 0, 0, 0
    for s in pc:
        r = b["slots"][s["index"]]
        n, anote = pc_ret_arity(pe, int(s["target"], 16))
        n_args = None if n is None else n // 4      # ret N cleans N/4 dwords
        exp = r["in_params"]
        if is_dtor(r["name"]):
            # MSVC slot 0 on PC is the DELETING destructor: it takes a delete-flag
            # byte as a stack arg (measured at 0x004534E0: mov esi,ecx / call dtor /
            # test byte ptr [ESP+8],1 / optional call operator delete / ret 4), while
            # the oracle spells it "~cParticleManager()" with zero declared params.
            # Not an arity comparison -- recorded, never counted as a mismatch.
            verdict, dtor = "dtor_form_not_comparable", dtor + 1
        elif n is None or exp is None:
            verdict = "unchecked"
        elif n_args == exp:
            verdict, ok = "OK", ok + 1
        else:
            verdict, mismatch = "MISMATCH", mismatch + 1
        if verdict == "OK":
            checked += 1
        rows.append({"index": s["index"], "offset": s["offset"], "pc_addr": s["pc_addr"],
                     "pc_target": s["target"], "pc_ret_bytes": None if n is None
                     else "0x%X" % n,
                     "pc_stack_args": n_args, "ps2_stack_args": exp, "arity": verdict,
                     "arity_note": None if verdict == "OK" else anote,
                     "ps2_addr": r["ps2_addr"], "ps2_name": r["name"],
                     "pc_disp": "0x%X" % (4 * s["index"]),
                     "ps2_disp": "0x%X" % (8 + 4 * s["index"])})
        if verbose and verdict == "MISMATCH":
            print("  MISMATCH slot %d: pc %s ret 0x%X = %s stack args, oracle %s expects %s"
                  % (s["index"], s["target"], n or 0, n_args, r["name"], exp))
    print("  arity: %d OK, %d MISMATCH, %d destructor-slot(excluded), %d unchecked (of %d)"
          % (ok, mismatch, dtor, len(pc) - ok - mismatch - dtor, len(pc)))
    if mismatch or not ok:
        print("  REJECT: %d arity mismatches; nothing written" % mismatch)
        return 1
    # How many OTHER same-length blobs are equally consistent? If more than one,
    # the PC->class identity is NOT proven by arity (the 21-slot manager shape is
    # shared by dozens of classes), so the attribution is flagged provisional.
    alts = []
    for b2 in blobs:
        if not b2["is_vtable"] or b2 is b or b2["slot_count"] != b["slot_count"]:
            continue
        bad2 = ok2 = 0
        for s2, x2 in zip(pc, b2["slots"]):
            if is_dtor(x2["name"]):
                continue
            m, _ = pc_ret_arity(pe, int(s2["target"], 16))
            m2 = None if m is None else m // 4
            if m2 is None or x2["in_params"] is None:
                continue
            if m2 == x2["in_params"]:
                ok2 += 1
            else:
                bad2 += 1
                break
        if bad2 == 0 and ok2 >= max(4, checked // 2):
            alts.append(b2["class_guess"])
    unique = not alts
    print("  identity %s (%d other same-length blobs are arity-consistent: %s)"
          % ("UNIQUE" if unique else "NOT UNIQUE", len(alts), ", ".join(alts[:6]) or "-"))
    doc = json.load(open(DEFAULT_OUT, encoding="utf-8"))
    tgt = None
    for x in doc["blobs"]:
        if int(x["addr"], 16) == blob_addr:
            tgt = x
    if tgt is None:
        print("  %s is not in %s -- run the harvest first"
              % (hx(blob_addr), os.path.relpath(DEFAULT_OUT, ROOT)))
        return 1
    tgt["pc_slot_map"] = {
        "pc_vtable": hx(pc_vptr),
        "installer": writers[0]["at"] if len(writers) == 1 else None,
        "installer_count": len(writers),
        "installer_form": writers[0]["store_form"] if len(writers) == 1 else None,
        "static_object": writers[0]["obj"] if (len(writers) == 1
                                               and writers[0]["store_form"] == "static") else None,
        "slot_count": len(pc),
        "arity_ok": ok, "arity_mismatch": mismatch, "arity_dtor_excluded": dtor,
        "displacement_rule": "ps2_disp = pc_disp + 8 (slot i: pc 4*i, ps2 8+4*i)",
        "corroborated_by": "arity: PC ret N stack args equals the oracle signature "
                           "parameter count for every checked slot (thiscall this is ECX); "
                           "destructor slots excluded (MSVC deleting-dtor flag arg)",
        "identity_unique": unique,
        "identity_basis": (("sole .text store of the vtable immediate (%s form)"
                            % writers[0]["store_form"]) if len(writers) == 1 else
                           ("%d .text stores of the vtable immediate -- installer not unique"
                            % len(writers)))
                          + " + same slot count as the PS2 blob + zero arity mismatch"
                          + (" + no other named PS2 blob carries this arity fingerprint"
                             if unique else " (arity-degenerate: not class-unique)"),
        "arity_consistent_alternative_classes": alts or None,
        "attribution": "attested" if unique else "provisional",
        "slots": rows,
    }
    tgt["pc_corroborated"] = True
    doc["totals"]["blobs_with_pc_slot_map"] = sum(1 for x in doc["blobs"]
                                                  if x.get("pc_slot_map"))
    doc["regenerated_by_corroborate"] = datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")
    tmp = DEFAULT_OUT + ".tmp"
    with open(tmp, "w", encoding="utf-8", newline="\n") as fh:
        json.dump(doc, fh, indent=1, ensure_ascii=False)
        fh.write("\n")
    os.replace(tmp, DEFAULT_OUT)
    print("  pc_slot_map written (blobs_with_pc_slot_map=%d)"
          % doc["totals"]["blobs_with_pc_slot_map"])
    return 0


def pc_vcalls(pe, fn_va, size=None):
    """Displacement of every "call dword ptr [reg + disp]" in a PC function.

    Decodes only the MSVC vcall forms: FF /2 with mod=01 (disp8) and mod=10
    (disp32), i.e. FF 5x dd and FF 9x dd dd dd dd. Returns sorted (at, reg, disp).
    """
    buf = pe.read(fn_va, size or 0x800)
    if not buf:
        return []
    stop = buf.find(b"\xcc\xcc")
    if stop > 8:
        buf = buf[:stop]
    out = []
    i = 0
    while i + 2 < len(buf):
        if buf[i] == 0xFF and (buf[i + 1] & 0xC0) in (0x40, 0x80) \
                and ((buf[i + 1] >> 3) & 7) == 2:
            mod = buf[i + 1] & 0xC0
            rm = buf[i + 1] & 7
            if mod == 0x40:
                d = buf[i + 2]
                d = d - 0x100 if d >= 0x80 else d
                out.append({"at": hx(fn_va + i), "reg": X86_RM[rm], "disp": d})
                i += 3
                continue
            if mod == 0x80 and i + 6 <= len(buf):
                d, = struct.unpack_from("<i", buf, i + 2)
                out.append({"at": hx(fn_va + i), "reg": X86_RM[rm], "disp": d})
                i += 6
                continue
        i += 1
    return out


X86_RM = ["EAX", "ECX", "EDX", "EBX", "ESP", "EBP", "ESI", "EDI"]


def pair_check(limit=400, verbose=12):
    """Test the +8 rule on PC/PS2 function twins already rowed in the ledger.

    For every status.json row that has BOTH a pc_addr and a ps2_addr, take the
    PC vcall displacements and the PS2 lw t9 displacements: the rule predicts
    multiset(ps2) == multiset(pc + 8). Class-agnostic, so it cannot be fooled by a
    wrong class guess; where it holds and the PS2 slot resolves through that
    class's __vt symbol, the slot gets an oracle name for free.
    """
    st = json.load(open(STATUS_PATH, "r", encoding="utf-8"))["functions"]
    elf = Elf()
    syms = parse_map()
    pe = Pe()
    vt = {s["name"].replace("::__vt", "").strip(): s["addr"]
          for s in syms if s["section"] == VTBL_REGION}
    rows = [(a, r) for a, r in st.items()
            if r.get("pc_addr") and r.get("ps2_addr") and r.get("ps2_name")]
    rows = rows[:limit]
    stats = collections.Counter()
    hits = []
    for _a, r in rows:
        try:
            pc = int(r["pc_addr"], 16)
            ps2 = int(r["ps2_addr"], 16)
        except ValueError:
            continue
        pcv = pc_vcalls(pe, pc)
        if not pcv:
            stats["pc_no_vcall"] += 1
            continue
        psv = ps2_vcalls(elf, syms, ps2).get("vcalls", [])
        if not psv:
            stats["ps2_no_vcall"] += 1
            continue
        pc_disp = sorted(x["disp"] for x in pcv)
        ps2_disp = sorted(int(x["disp"], 16) for x in psv)
        shifted = sorted(d + 8 for d in pc_disp)
        stats["checked"] += 1
        if shifted == ps2_disp:
            stats["plus8_exact"] += 1
        elif all(d >= 8 for d in ps2_disp) and len(ps2_disp) == len(pc_disp) and \
                all(abs(a - (b + 8)) <= 8 for a, b in zip(ps2_disp, pc_disp)):
            stats["plus8_near"] += 1
        else:
            stats["plus8_fail"] += 1
            continue
        owner = (r.get("owner") or "").split("(")[0].strip()
        cls = P_CLASS = class_of((r.get("ps2_name") or "").split("[")[0]) or owner
        sym = vt.get(cls)
        named = []
        if sym:
            for x in psv:
                d = int(x["disp"], 16) if isinstance(x["disp"], str) else x["disp"]
                t = vt.get(cls) + d
                for s in syms:
                    if s["addr"] == t and s["section"] in CODE_SECTIONS:
                        named.append((x["at"], d, s["name"]))
                        break
        hits.append({"pc_fn": r["pc_addr"], "ps2_fn": r["ps2_addr"],
                     "ps2_name": r.get("ps2_name"), "pc_vcalls": [x["disp"] for x in pcv],
                     "ps2_vcalls": [int(x["disp"], 16) for x in psv], "class_hint": cls,
                     "named_slots": named})
    print("pair-check rows=%d %s" % (len(rows), dict(stats)))
    for h in hits[:verbose]:
        print("  pc=%s ps2=%s  pc_disp=%s ps2_disp=%s  class=%s"
              % (h["pc_fn"], h["ps2_fn"], h["pc_vcalls"], h["ps2_vcalls"], h["class_hint"]))
        for at, d, nm in h["named_slots"]:
            print("      ps2 vcall at %s disp %s -> %s" % (at, hex(d), nm))
    return hits


if __name__ == "__main__":
    sys.exit(main())
