#!/usr/bin/env python3
"""ps2_correlate.py -- find the PS2 body-twin of a PC function (mechanized body-correlation).

WHY: the name/home of a PC function come from the PS2 function whose BODY matches it (see
docs/ai/naming.md "HOW to establish correspondence: BODY-CORRELATION"). This tool automates that
by fingerprinting function bodies straight from the two RAW binaries and ranking candidate PS2
twins -- turning a manual guess into a verifiable, ranked shortlist with the LR2.MAP name+owner.

It works because the discriminating signals are HARD DATA that survive the MIPS->x86 port:
  * struct FIELD OFFSETS  -- `sw a1,0x240(a0)` (PS2) == `mov [ecx+0x240],eax` (PC): same 0x240.
  * IMMEDIATE CONSTANTS   -- buffer sizes (0x277c), caps (10), string-table ids.
  * CONTROL-FLOW SHAPE    -- #calls, #branches, indirect(v)calls (via capstone insn groups).
Call-target *names* differ across the port, so they are NOT used for cross-ISA scoring. Offsets
dominate (they are the ABI-shared struct layout), then constants, then shape. Ranking is IDF-
weighted cosine over the token bags: IDF is learned from the corpus, so ubiquitous offsets
(0x4/0x8) auto-down-weight and rare ones (0x240/0x277c) auto-up-weight -- no hand-tuned weights.

INPUTS (all already in-tree):
  PC  : docs/reference/LR2/LEGO Racers 2.exe   (PE/x86)   boundaries <- function_census.json
  PS2 : docs/reference/LR2/SLES_504.43         (ELF/MIPS) boundaries+names+owners <- tools/ps2_symbols.json

USAGE:
  python tools/ps2_correlate.py build-db                 # disasm all PS2 fns -> tools/ps2_fingerprints.json (cache)
  python tools/ps2_correlate.py rank --pc 0x004293f0     # rank PS2 twins for a PC function
  python tools/ps2_correlate.py rank --pc 0x004293f0,0x00406d60,... --top 5
  python tools/ps2_correlate.py sweep --conf HIGH --out ps2_sweep.json   # propose names for ALL untracked PC fns

SCORE = 0.65*cosine + 0.35*containment. Cosine (IDF-weighted) gives precision; CONTAINMENT (IDF-
weighted fraction of the PC's strong tokens present in the candidate, asymmetric PC⊆PS2) rescues
size-diluted / PC-truncated twins whose big PS2 body drowns the cosine -- e.g. it lifts the real
cSecondaryManager::SaveGame (PC drops its memcard UI) back into the top-2 next to its LoadGame sibling.
`sweep` tiers each proposal HIGH/MED/LOW/NONE from (score, margin-over-#2); NONE ~= no PS2 twin
(genuinely PC-only -> legitimate [inferred]).

Limits (honest): treat output as a ranked SHORTLIST to confirm, not an oracle. Exact METHOD can tie
among structural siblings (walk-the-stack getters; Save/LoadGame; Sleep/StartTimer) -- but the owning
CLASS + .cpp home is reliably #1. Float/large consts loaded from rodata on PC but materialized via lui
on PS2 don't always transfer -- field OFFSETS carry it.
"""
import argparse
import json
import math
import os
import re
import sys
from collections import Counter

import capstone
import pefile
from elftools.elf.elffile import ELFFile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
PC_EXE = os.path.join(ROOT, "docs", "reference", "LR2", "LEGO Racers 2.exe")
PS2_ELF = os.path.join(ROOT, "docs", "reference", "LR2", "SLES_504.43")
CENSUS = os.path.join(ROOT, "docs", "evidence", "_audit", "function_census.json")
PS2_SYMS = os.path.join(HERE, "ps2_symbols.json")
DB_OUT = os.path.join(HERE, "ps2_fingerprints.json")

_TRIVIAL = {0x0, 0x1, 0x2, 0x3, 0x4, 0x8, 0xc}       # ubiquitous offsets/consts: drop pre-IDF
OFF_MAX = 0x100000                                   # displacements >= this are absolute addrs, not fields


# ---- binary loaders ------------------------------------------------------------------------

class PCBinary:
    def __init__(self, path):
        self.pe = pefile.PE(path, fast_load=True)
        self.base = self.pe.OPTIONAL_HEADER.ImageBase
        self.size = self.pe.OPTIONAL_HEADER.SizeOfImage
        self.img = self.pe.get_memory_mapped_image()
        self.md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        self.md.detail = True
        self.md.skipdata = True   # skip-and-continue past any undecodable byte (don't truncate the fn)

    def in_addr_range(self, v):
        return self.base <= v < self.base + self.size

    def read(self, va, n):
        rva = va - self.base
        return self.img[rva:rva + n]

    def disasm(self, va, size):
        # id==0 are SKIPDATA '.byte' pseudo-insns (undecodable bytes); drop them (detail attrs raise on them)
        return [i for i in self.md.disasm(self.read(va, size), va) if i.id != 0]


class PS2Binary:
    def __init__(self, path):
        self.elf = ELFFile(open(path, "rb"))
        self.segs = [s for s in self.elf.iter_segments()
                     if s["p_type"] == "PT_LOAD" and s["p_filesz"] > 0]
        self.lo = min(s["p_vaddr"] for s in self.segs)
        self.hi = max(s["p_vaddr"] + s["p_memsz"] for s in self.segs)
        self.md = capstone.Cs(capstone.CS_ARCH_MIPS,
                              capstone.CS_MODE_MIPS32 + capstone.CS_MODE_LITTLE_ENDIAN)
        self.md.detail = True
        self.md.skipdata = True   # PS2 has COP1/VU insns capstone can't decode; skip, don't truncate

    def in_addr_range(self, v):
        return self.lo <= v < self.hi

    def read(self, va, n):
        for s in self.segs:
            if s["p_vaddr"] <= va < s["p_vaddr"] + s["p_filesz"]:
                o = s["p_offset"] + (va - s["p_vaddr"])
                self.elf.stream.seek(o)
                return self.elf.stream.read(n)
        return b""

    def disasm(self, va, size):
        return [i for i in self.md.disasm(self.read(va, size), va) if i.id != 0]


# ---- fingerprint extraction (ISA-specific operands, ISA-agnostic shape via groups) ---------

def _shape_tokens(insns, toks):
    ncall = nbr = 0
    for ins in insns:
        g = set(ins.groups)
        is_call = capstone.CS_GRP_CALL in g
        is_jump = capstone.CS_GRP_JUMP in g
        if is_call:
            ncall += 1
            # indirect (vtable) call: target operand is not a bare immediate (type 2 == IMM in
            # both x86 and MIPS capstone); REG/MEM target => indirect vcall.
            if ins.operands and ins.operands[0].type != 2:
                toks["vcall"] += 1
        elif is_jump:
            nbr += 1
    toks["ncall:%d" % min(ncall, 8)] += 1
    toks["nbr:%d" % min(nbr, 8)] += 1


def tokens_x86(insns, binobj):
    toks = Counter()
    SP = {"esp"}   # only stack pointer; ebp kept (holds `this` in frame-pointer-omitted fns)
    for ins in insns:
        # skip frame-adjust immediates: sub/add esp, N
        frame = (ins.mnemonic in ("sub", "add") and ins.operands
                 and ins.operands[0].type == capstone.x86.X86_OP_REG
                 and ins.reg_name(ins.operands[0].reg) == "esp")
        for op in ins.operands:
            if op.type == capstone.x86.X86_OP_MEM:
                base = ins.reg_name(op.mem.base) if op.mem.base else None
                d = op.mem.disp
                if base and base not in SP and 0 < d < OFF_MAX:
                    toks["off:0x%x" % d] += 1
            elif op.type == capstone.x86.X86_OP_IMM and not frame:
                v = op.imm & 0xffffffff
                if v not in _TRIVIAL and not binobj.in_addr_range(v) and v not in (0xffffffff,):
                    toks["imm:0x%x" % v] += 1
    _shape_tokens(insns, toks)
    return toks


def tokens_mips(insns, binobj):
    toks = Counter()
    SP = {"sp", "gp", "zero", "$sp", "$gp", "$zero"}
    hi = {}  # reg -> lui upper value, for 32-bit const reconstruction
    for ins in insns:
        m = ins.mnemonic
        for op in ins.operands:
            if op.type == capstone.mips.MIPS_OP_MEM:
                base = ins.reg_name(op.mem.base) if op.mem.base else None
                d = op.mem.disp
                if base and base not in SP and 0 < d < OFF_MAX:
                    toks["off:0x%x" % d] += 1
        if m == "lui" and len(ins.operands) == 2:
            hi[ins.reg_name(ins.operands[0].reg)] = (ins.operands[1].imm & 0xffff) << 16
            continue
        # skip stack-frame adjust: addiu sp, sp, -N
        dst0 = ins.reg_name(ins.operands[0].reg) if (ins.operands and ins.operands[0].type == capstone.mips.MIPS_OP_REG) else None
        if dst0 == "sp":
            continue
        if m in ("addiu", "ori", "addi") and len(ins.operands) == 3:
            src = ins.reg_name(ins.operands[1].reg)
            imm = ins.operands[2].imm & 0xffff
            if src in hi:                      # lui+addiu/ori -> full 32-bit constant
                full = (hi.pop(src) | imm) & 0xffffffff
                if not binobj.in_addr_range(full) and (full & 0xffff) not in _TRIVIAL:
                    toks["imm:0x%x" % full] += 1
                continue
        # standalone 16-bit immediate constants
        if m in ("addiu", "slti", "sltiu", "andi", "ori", "xori", "li"):
            for op in ins.operands:
                if op.type == capstone.mips.MIPS_OP_IMM:
                    v = op.imm & 0xffffffff
                    if v not in _TRIVIAL and v not in (0xffffffff,) and not binobj.in_addr_range(v):
                        toks["imm:0x%x" % v] += 1
    _shape_tokens(insns, toks)
    return toks


# ---- true function boundary (census `size` is a delta -> UPPER BOUND; trims over-read) ------
# A census/map size is the gap to the next listed symbol; when boundaries are missing it spans
# several functions, so a small fn (e.g. a 21B stub) gets read as ~1KB and false-matches a big
# PS2 fn. Recover the real end via linear sweep: the function ends at the first RET that no
# forward intra-function branch jumps past (early `if(x)return` is safe -- the skip-branch targets
# code beyond that ret, so max_target > ret and we keep going). Only TRIMS, never extends -> can
# turn an over-read false-positive into a (safe) miss, never the reverse.

def _is_ret(ins, is_mips):
    if is_mips:
        return ins.mnemonic == "jr" and ins.operands and ins.reg_name(ins.operands[0].reg) == "ra"
    return capstone.CS_GRP_RET in ins.groups


def _branch_target(ins):
    g = set(ins.groups)
    if (capstone.CS_GRP_JUMP in g or capstone.CS_GRP_CALL in g) and ins.operands:
        op = ins.operands[-1]        # branch target is the last operand (MIPS beq rs,rt,TGT)
        if op.type == 2:             # IMM (direct target)
            return op.imm
    return None


def true_end(insns, entry, hi, is_mips):
    max_t = entry
    for ins in insns:
        t = _branch_target(ins)
        if t is not None and entry < t < hi and t > max_t:
            max_t = t
        if _is_ret(ins, is_mips) and ins.address >= max_t:
            return ins.address + (8 if is_mips else ins.size)   # +delay slot on MIPS
    return hi


def fingerprint(binobj, va, size, is_mips):
    """Disassemble [va, va+size), trim to the true function boundary, tokenize. Returns
    (tokens, true_size)."""
    insns = binobj.disasm(va, size)
    end = true_end(insns, va, va + size, is_mips)
    insns = [i for i in insns if i.address < end]
    toks = (tokens_mips if is_mips else tokens_x86)(insns, binobj)
    return toks, end - va


# ---- corpus IDF + cosine ranker ------------------------------------------------------------

_WEAK = ("call:",)          # (reserved) cross-ISA-unreliable namespaces
_STRONG = ("off:", "imm:", "vcall")   # port-surviving, discriminative tokens
# blend of cosine (precision) and containment (rescues size-diluted / PC-truncated twins).
COS_W, CONT_W = 0.65, 0.35


def compute_idf(db):
    n = len(db)
    df = Counter()
    for rec in db.values():
        for t in rec["tokens"]:
            df[t] += 1
    return {t: math.log((n + 1) / (c + 0.5)) for t, c in df.items()}, n


def _vec(tokens, idf):
    return {t: c * idf.get(t, math.log(3.0)) for t, c in tokens.items()
            if not t.startswith(_WEAK)}


def _norm(v):
    return math.sqrt(sum(x * x for x in v.values()))


def _cos(a, na, b, nb):
    if not na or not nb:
        return 0.0
    return sum(v * b.get(t, 0.0) for t, v in a.items()) / (na * nb)


def _containment(qtoks, rec_tokens, idf):
    """IDF-weighted fraction of the PC's STRONG tokens present in the candidate (asymmetric,
    PC ⊆ PS2). Rewards a big PS2 twin that CONTAINS the small/truncated PC body's features."""
    strong = [t for t in qtoks if t.startswith(_STRONG)]
    if not strong:
        return 0.0
    tot = sum(idf.get(t, math.log(3.0)) for t in strong)
    got = sum(idf.get(t, math.log(3.0)) for t in strong if t in rec_tokens)
    return got / tot if tot else 0.0


def prepare_db(db, idf):
    """Precompute (vec, norm) per PS2 fn once, for fast repeated ranking (sweep)."""
    prep = {}
    for addr, rec in db.items():
        v = _vec(rec["tokens"], idf)
        prep[addr] = (rec, v, _norm(v))
    return prep


def rank(qtoks, prep, idf, top=5):
    qv = _vec(qtoks, idf)
    qn = _norm(qv)
    out = []
    for addr, (rec, v, nb) in prep.items():
        cos = _cos(qv, qn, v, nb)
        cont = _containment(qtoks, rec["tokens"], idf)
        s = COS_W * cos + CONT_W * cont
        shared = sorted(t for t in qtoks if t in rec["tokens"] and t.startswith(_STRONG))
        out.append((s, cos, cont, addr, rec["name"], rec["owner"], shared))
    out.sort(key=lambda x: -x[0])
    return out[:top]


# ---- data plumbing -------------------------------------------------------------------------

def load_ps2_syms():
    d = json.load(open(PS2_SYMS, encoding="utf-8"))["functions"]
    # keep real, sized game functions with a demangled name (skip section/label symbols)
    out = {}
    for f in d:
        nm = f.get("name") or ""
        if f.get("size", 0) >= 8 and "::" in nm:      # methods; covers the vast majority
            out[f["addr"]] = f
    return out


def build_db():
    ps2 = PS2Binary(PS2_ELF)
    syms = load_ps2_syms()
    db = {}
    for addr, f in syms.items():
        toks, tsize = fingerprint(ps2, addr, f["size"], True)
        if not toks:
            continue
        db["0x%08x" % addr] = {"name": f["name"], "owner": f.get("owner", "?"),
                               "size": tsize, "tokens": dict(toks)}
    json.dump({"functions": db}, open(DB_OUT, "w", encoding="utf-8"))
    print("built PS2 DB: %d functions -> %s" % (len(db), DB_OUT))


def load_db():
    raw = json.load(open(DB_OUT, encoding="utf-8"))["functions"]
    for rec in raw.values():
        rec["tokens"] = Counter(rec["tokens"])
    return raw


def pc_census():
    d = json.load(open(CENSUS, encoding="utf-8"))["functions"]
    return {int(f["addr"], 16): f for f in d}


def cmd_build(args):
    build_db()


def cmd_rank(args):
    db = load_db()
    idf, n = compute_idf(db)
    prep = prepare_db(db, idf)
    pc = PCBinary(PC_EXE)
    census = pc_census()
    addrs = [int(a, 16) for a in args.pc.replace(" ", "").split(",") if a]
    for va in addrs:
        f = census.get(va)
        size = f["size"] if f else args.size
        if not size:
            print("0x%08x: unknown size (not in census); pass --size" % va)
            continue
        qtoks, tsize = fingerprint(pc, va, size, False)
        noff = sum(1 for t in qtoks if t.startswith("off:"))
        nimm = sum(1 for t in qtoks if t.startswith("imm:"))
        tw = "" if tsize == size else " [true 0x%x of census 0x%x]" % (tsize, size)
        print("\nPC 0x%08x (size 0x%x%s; %d off, %d imm)  vs %d PS2 fns:" % (va, tsize, tw, noff, nimm, n))
        for i, (s, cos, cont, addr, nm, ow, shared) in enumerate(rank(qtoks, prep, idf, args.top), 1):
            print("  %d. %.3f (cos %.2f cont %.2f)  %-46s %-16s" % (i, s, cos, cont, nm[:46], ow[:16]))
            if shared and i <= 2:
                print("        shared: %s" % " ".join(shared))


def _conf(score, margin):
    if score >= 0.60 and margin >= 0.15:
        return "HIGH"
    if score >= 0.45 and margin >= 0.07:
        return "MED"
    if score >= 0.30:
        return "LOW"
    return "NONE"   # likely PC-only -> legitimate [inferred]


def cmd_sweep(args):
    db = load_db()
    idf, n = compute_idf(db)
    prep = prepare_db(db, idf)
    pc = PCBinary(PC_EXE)
    census = json.load(open(CENSUS, encoding="utf-8"))["functions"]
    rows = []
    done = skipped = 0
    for f in census:
        va = int(f["addr"], 16)
        size = f.get("size", 0)
        if f.get("thunk") or f.get("matched") or f.get("state") in ("DONE", "REIMPLEMENTED"):
            skipped += 1
            continue
        if size < args.min_size or size > args.max_size:
            skipped += 1
            continue
        if args.limit and done >= args.limit:
            break
        try:
            qtoks, tsize = fingerprint(pc, va, size, False)
        except Exception:
            continue
        res = rank(qtoks, prep, idf, top=2)
        if not res:
            continue
        s1 = res[0]
        margin = s1[0] - (res[1][0] if len(res) > 1 else 0.0)
        conf = _conf(s1[0], margin)
        if args.conf and conf not in args.conf.split(","):
            done += 1
            continue
        rows.append({"pc": "0x%08x" % va, "size": tsize, "census_size": size, "score": round(s1[0], 3),
                     "margin": round(margin, 3), "conf": conf,
                     "ps2": s1[4], "owner": s1[5], "ps2_2": res[1][4] if len(res) > 1 else ""})
        done += 1
    order = {"HIGH": 0, "MED": 1, "LOW": 2, "NONE": 3}
    rows.sort(key=lambda r: (order[r["conf"]], -r["score"]))
    if args.out:
        json.dump(rows, open(args.out, "w", encoding="utf-8"), indent=1)
        print("swept %d untracked fns (skipped %d) -> %d proposals -> %s" %
              (done, skipped, len(rows), args.out))
    tally = Counter(r["conf"] for r in rows)
    print("swept %d untracked fns (skipped %d). confidence: %s" %
          (done, skipped, dict(tally)))
    for r in rows[:args.show]:
        print("  %-5s %.3f m%.3f  %-11s -> %-46s %-16s" %
              (r["conf"], r["score"], r["margin"], r["pc"], r["ps2"][:46], r["owner"][:16]))


STATUS = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")
PROPOSALS = os.path.join(ROOT, "docs", "evidence", "_audit", "ps2_name_proposals.json")


def _naddr(a):
    # status.json keys may carry a "#<suffix>" disambiguator (e.g. "0x004a2360#sFileName"
    # for ICF folds / same-addr type contexts); parse only the address part.
    a = str(a).split("#", 1)[0].strip()
    return "0x%08x" % int(a, 16)


def cmd_stage(args):
    """Vet a sweep's proposals into a reviewed manifest: drop already-tracked PC addrs, drop
    many-to-one name collisions (same PS2 name proposed for several PC fns -> ambiguous) and
    proposals whose PS2 twin is already claimed by a tracked PC addr. Does NOT touch status.json;
    writes a separate proposals file for human review/promotion."""
    sweep = json.load(open(args.frm, encoding="utf-8"))
    status = json.load(open(STATUS, encoding="utf-8"))["functions"]
    tracked = {_naddr(k) for k in status}
    claimed = {}                       # ps2_name -> tracked pc addr
    for k, v in status.items():
        if v.get("ps2_name"):
            claimed.setdefault(v["ps2_name"], _naddr(k))

    tiers = set(args.conf.split(","))
    cand = [r for r in sweep if r["conf"] in tiers]
    by_name = Counter(r["ps2"] for r in cand)     # for many-to-one collision detection

    kept, dropped = [], []
    for r in cand:
        pc = _naddr(r["pc"])
        if pc in tracked:
            dropped.append({**r, "reason": "pc-already-tracked"}); continue
        if by_name[r["ps2"]] > 1:
            dropped.append({**r, "reason": "name-collision(%dx)" % by_name[r["ps2"]]}); continue
        if r["ps2"] in claimed:
            dropped.append({**r, "reason": "ps2-twin-already-claimed@" + claimed[r["ps2"]]}); continue
        kept.append({
            "pc_addr": pc, "pc_size": r["size"],
            "proposed_ps2_name": r["ps2"], "owner": r["owner"],
            "score": r["score"], "margin": r["margin"], "conf": r["conf"],
            "runner_up": r.get("ps2_2", ""),
            "evidence": "ps2_correlate body-fingerprint (offsets+consts+shape)",
            "note": "CLASS+home reliable; confirm exact METHOD (sibling-tie risk) before promoting to status.json IDENTIFIED",
        })
    kept.sort(key=lambda x: (-{"HIGH": 2, "MED": 1}.get(x["conf"], 0), -x["score"]))
    out = {"generated_by": "tools/ps2_correlate.py stage", "source_sweep": os.path.basename(args.frm),
           "readme": ("PROPOSALS ONLY -- NOT blessed status.json entries. Each is a body-fingerprint "
                      "correlation (ps2_correlate) for an UNTRACKED PC fn: the owning CLASS + .cpp home "
                      "is reliable, the exact METHOD can be a structural sibling. To promote: confirm the "
                      "PC body vs the proposed PS2 twin (docs/ai/naming.md body-correlation), then add an "
                      "IDENTIFIED status.json entry (state=IDENTIFIED, no golden). Already cross-checked: "
                      "PC not already tracked, PS2 name not many-to-one, PS2 twin not already claimed."),
           "kept": kept, "dropped_count": len(dropped),
           "dropped_reasons": dict(Counter(d["reason"].split("@")[0].split("(")[0] for d in dropped)),
           "dropped": dropped if args.keep_dropped else []}
    json.dump(out, open(args.out, "w", encoding="utf-8"), indent=1)
    print("staged %d proposals (%s); dropped %d %s -> %s" % (
        len(kept), dict(Counter(k["conf"] for k in kept)), len(dropped),
        out["dropped_reasons"], args.out))
    for k in kept[:args.show]:
        print("  %-5s %.3f m%.3f  %-11s -> %-46s %-16s" % (
            k["conf"], k["score"], k["margin"], k["pc_addr"],
            k["proposed_ps2_name"][:46], k["owner"][:16]))


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("build-db", help="disasm all PS2 functions -> fingerprint cache").set_defaults(func=cmd_build)
    r = sub.add_parser("rank", help="rank PS2 twins for one or more PC addresses")
    r.add_argument("--pc", required=True, help="comma-separated PC VAs, e.g. 0x004293f0,0x00406d60")
    r.add_argument("--size", type=lambda x: int(x, 0), default=0, help="override size if not in census")
    r.add_argument("--top", type=int, default=5)
    r.set_defaults(func=cmd_rank)
    s = sub.add_parser("sweep", help="propose PS2 names for every UNTRACKED PC function")
    s.add_argument("--min-size", type=lambda x: int(x, 0), default=0x10, dest="min_size")
    s.add_argument("--max-size", type=lambda x: int(x, 0), default=0x2000, dest="max_size")
    s.add_argument("--conf", default="", help="only emit these tiers, e.g. HIGH,MED")
    s.add_argument("--limit", type=int, default=0, help="cap fns processed (0=all)")
    s.add_argument("--show", type=int, default=40, help="rows to print")
    s.add_argument("--out", default="", help="write all proposals to JSON")
    s.set_defaults(func=cmd_sweep)
    st = sub.add_parser("stage", help="vet a sweep JSON into a reviewed proposals manifest")
    st.add_argument("--from", dest="frm", required=True, help="sweep JSON (from `sweep --out`)")
    st.add_argument("--conf", default="HIGH", help="tiers to keep, e.g. HIGH or HIGH,MED")
    st.add_argument("--out", default=PROPOSALS)
    st.add_argument("--show", type=int, default=30)
    st.add_argument("--keep-dropped", action="store_true", dest="keep_dropped",
                    help="include dropped proposals (with reasons) in the manifest")
    st.set_defaults(func=cmd_stage)
    args = ap.parse_args()
    args.func(args)


if __name__ == "__main__":
    main()
