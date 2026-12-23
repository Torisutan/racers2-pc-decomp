#!/usr/bin/env python3
"""audit_vtable_slot_claims.py -- REPORT-ONLY audit of vtable slot claims in include/*.h.

Queued item: hk-add-report-only-vtable-slot-claim-audit (owner huygens-ix, 2026-10-20).

Queued item: hk-add-report-only-vtable-slot-claim-audit (owner huygens-ix, 2026-10-20).
Rewritten by hk-fix-vtable-slot-checker-secondary-tables (owner ohm-ix, 2026-10-20) after
docs/evidence/_audit/vtable-slot-fail-adjudication-vtslot1-2026-10-20.md showed 30 of the
38 FAILs were the checker's OWN blind spot: it resolved ONE table per class while these
classes carry several -- multiple inheritance stores a SECOND vtable at this+0x58 whose
slots 11/12 mirror the primary's 8/9 for SOME families and not others (measured per table
in the report, never assumed).

WHAT IT CHECKS
  include/*.h carries slot-asserting comment lines ("vtable slot 6", "slot 5 (+0x14)",
  "vtable index ..."). For every claim that pairs a PC code address with a slot number,
  this tool resolves EVERY code-attested table of the owning class -- the primary plus
  every table a ctor or dtor provably stores -- and requires
  dword[table + 4*N] == asserted_address for at least one of them, reading only the
  retail image docs/reference/LR2/LEGO Racers 2.exe. It reports WHICH table satisfied
  the claim and at which object offset (this+0x00 primary, this+0x58 secondary, ...).

ATTESTATION -- what "a table of this class" means (a table is never invented):
  A resyncing capstone sweep of .text collects every `mov [reg+disp], imm32` (and
  `mov [disp32], imm32` global store) whose imm32 is a file-backed .rdata/.data VA. That
  site STORES the value into an object slot, so the value is a vtable the code really
  installs, and the object offset (disp) says WHICH interface it is. Each site is
  attributed to the ledger function that contains it
  (docs/evidence/_audit/status.json, read-only, both key forms) and thence to that
  function's class. Tables stored by the same function are siblings: they belong to one
  object under construction. A value is a table only if it is table-shaped -- a maximal
  code-pointer run START (never an interior entry) with >= 3 code-pointer entries.
  If capstone is unavailable NOTHING is attested and every claim that would need
  attestation becomes a named GAP; the tool never falls back to a byte-pattern scan.

THE ABI RULE (never averaged):
  PC (MSVC): NO header dwords. Slot N is at table + 4*N, slot 0 is the first entry.
  PS2 (__vt): carries TWO header dwords, so an oracle table needs +8. This tool measures
  the PC side only; every finding states that it was measured PC-side. A --selftest
  mutation (MUT-HEADER-SWAP) proves applying the PS2 +8 rule to a PC table FAILS a true
  claim, so a wrong-convention checker cannot pass silently.

RESOLUTION (per claim; the basis is recorded on every finding). Candidates are the union
of, and only of:
  A1 HEADER ANCHOR  every vtable address the header anchors to the claim's class (any
                    number is allowed -- several anchors no longer SKIP the claim).
  A2 LINE-NAMED     the table address named on the claim line itself.
  A3 CLASS STORE    every table a ledger function of the claim's class stores.
  A4 SIBLING        every table stored by a function that stores one of the above (this
                    is where the this+0x58 secondary of the same object lives).
  A5 CONSENSUS      bases pinned by SLOT ARITHMETIC from >= 2 claims of the class
                    (addr_i at data hit p_i and addr_j at hit p_j agree:
                    p_i - 4*N_i == p_j - 4*N_j).
  Every candidate must pass the table-shape test, so an interior entry of a table or a
  .data self-pointer can never be measured as if it were a vtable.

VERDICTS (the point of the rewrite: a correct verdict, not a smaller FAIL count):
  PASS / PASS-VIA-THUNK / PASS-VIA-ADJUSTOR-THUNK
                  an attested table of the class holds the asserted address at the
                  claimed slot. WHICH table, its object offset and the attesting store
                  site are named. ADJUSTOR means the entry is the `sub ecx,0x58; jmp
                  body` MI thunk for the asserted body -- how MSVC puts one virtual on a
                  second interface.
  FAIL-SLOT-MISMATCH / FAIL-SLOT-BEYOND-TABLE-END
                  at least one attested table of the class exists and NONE of them holds
                  the asserted address at the claimed slot.
  GAP-CROSS-CLASS-ATTESTED
                  no table of the claim's class satisfies it, but a table code attests to
                  a DIFFERENT class does at the claimed slot: the comment is not
                  contradicted and this tool cannot say which class it meant, so it is a
                  named GAP -- never a PASS, never a FAIL.
  GAP-NO-ATTESTED-TABLE / GAP-CAPSTONE-UNAVAILABLE
                  the claim would need a table this tool cannot attest. Named, never
                  guessed, never failed.

REPORT-ONLY: wired into NO gate. Exit codes: 0 = ran (findings may exist),
1 = --selftest failed, 2 = reader controls OR attestation-sweep controls failed (the tool
is broken and no verdict it printed is trustworthy).

Hard rules honored: reads only docs/reference + include/; writes nothing except the
--report file (os.O_BINARY semantics, ASCII, LF, no BOM, no tabs); .bss (VA >=
0x00554000) is never "read"; unresolved cases are named gaps.
"""

import argparse
import bisect
import glob
import json
import os
import re
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RETAIL = os.path.join(ROOT, "docs", "reference", "LR2", "LEGO Racers 2.exe")
INCLUDE_DIR = os.path.join(ROOT, "include")
# The pre-rewrite report is SUPERSEDED, not amended: rewriting it in place would shrink a
# packet this tool's author does not own (dispatch card: never repair bytes you do not
# own). --report-default therefore writes a NEW dated file and the old one stays readable.
DEFAULT_REPORT = os.path.join(ROOT, "docs", "evidence", "_audit",
                              "vtable-slot-claim-audit-2026-10-20-post-vtsc1.md")

BSS_FLOOR = 0x00554000  # .bss: file-backed reads REFUSED, never reported as values
IMAGE_BASE = 0x00400000
MIN_TABLE_ENTRIES = 3   # a candidate must hold >= 3 code pointers to be a vtable
MIN_ENTRY_CLASS = 2     # entries needed before the entry plurality may name a class
LEDGER = os.path.join(ROOT, "docs", "evidence", "_audit", "status.json")


class ReaderBroken(Exception):
    pass


class PeReader:
    """Minimal VA-addressed reader over the retail PE with mandatory controls."""

    def __init__(self, path):
        with open(path, "rb") as f:
            self.blob = f.read()
        self.path = path
        e_lfanew = struct.unpack_from("<I", self.blob, 0x3C)[0]
        nsec = struct.unpack_from("<H", self.blob, e_lfanew + 6)[0]
        sizeopt = struct.unpack_from("<H", self.blob, e_lfanew + 20)[0]
        sec = e_lfanew + 24 + sizeopt
        self.sections = {}
        for i in range(nsec):
            off = sec + 40 * i
            name = self.blob[off:off + 8].rstrip(b"\x00").decode("latin1")
            vsize = struct.unpack_from("<I", self.blob, off + 8)[0]
            va = struct.unpack_from("<I", self.blob, off + 12)[0]
            rawsize = struct.unpack_from("<I", self.blob, off + 16)[0]
            rptr = struct.unpack_from("<I", self.blob, off + 20)[0]
            va_abs = IMAGE_BASE + va
            self.sections[name] = {
                "va": va_abs, "vsize": vsize,
                # file-backed extent only: rawsize < vsize means the tail is .bss-style
                "backed_end": va_abs + min(vsize, rawsize),
                "end": va_abs + vsize, "rptr": rptr,
            }
        self.text = self.sections.get(".text")
        if not self.text:
            raise ReaderBroken("no .text section")
        self.data_sections = [n for n in (".rdata", ".data") if n in self.sections]

    def section_of(self, va):
        for n, s in self.sections.items():
            if s["va"] <= va < s["end"]:
                return n, s
        return None, None

    def read(self, va, ln):
        n, s = self.section_of(va)
        if s is None:
            raise ValueError("VA 0x%08x is not in any section" % va)
        if va >= BSS_FLOOR or va + ln > s["backed_end"]:
            raise ValueError("VA 0x%08x is .bss/unbacked -- extern, never a read value" % va)
        # verified mapping (dispatch card): off = rptr + (va_abs - base - VirtualAddress)
        off = s["rptr"] + (va - s["va"])
        return self.blob[off:off + ln]

    def dword(self, va):
        return struct.unpack("<I", self.read(va, 4))[0]

    def is_code(self, v):
        """A plausible MSVC function entry: inside .text AND 4-byte aligned. The alignment
        test is not decoration -- dwords INSIDE a vtable are frequently float constants or
        member pointers, and an odd address such as 0x0051a08f cannot be an entry point.
        Without it the pointer-run geometry walks on through that data and calls a data
        block a vtable (measured 2026-10-20: 92 of 506 attested bases hold an unaligned
        dword, 4168 entries in total, and 121 bases are table-shaped only because of it)."""
        t = self.text
        return t["va"] <= v < t["end"] and v % 4 == 0

    def jmp_target(self, va):
        """If [va] begins a 1-hop jump thunk, return its target, else None."""
        try:
            b = self.read(va, 6)
        except ValueError:
            return None
        if b[0] == 0xE9:
            rel = struct.unpack("<i", b[1:5])[0]
            return va + 5 + rel
        if b[0:2] == b"\xFF\x25":
            cell = struct.unpack("<I", b[2:6])[0]
            try:
                return struct.unpack("<I", self.read(cell, 4))[0]
            except ValueError:
                return None
        return None

    def entry_matches(self, entry, addr):
        if entry == addr:
            return "exact"
        if self.is_code(entry):
            if self.jmp_target(entry) == addr:
                return "via-jmp-thunk"
        return None

    def count_dword_image(self, value):
        """Unaligned dword occurrences across the WHOLE file (the 'image bytes' count)."""
        pat = struct.pack("<I", value)
        n = 0
        i = self.blob.find(pat)
        while i != -1:
            n += 1
            i = self.blob.find(pat, i + 1)
        return n

    def call_sites(self, target):
        t = self.text
        out = []
        va = t["va"]
        seg = self.blob[t["rptr"]:t["rptr"] + t["vsize"]]
        i = seg.find(b"\xE8")
        while i != -1:
            if i + 5 <= t["vsize"]:
                if struct.unpack_from("<i", seg, i + 1)[0] + va + i + 5 == target:
                    out.append(va + i)
            i = seg.find(b"\xE8", i + 1)
        return out

    def controls(self):
        checks = []
        ok = True
        c1 = self.read(0x00446790, 6) == bytes.fromhex("81ecb8000000")
        checks.append(("C1 prologue 0x00446790 == 81 ec b8 00 00 00", c1))
        sites = sorted(self.call_sites(0x0045A4E0))
        c2 = sites == [0x0045390E, 0x00459D7A]
        checks.append(("C2 E8 calls to 0x0045a4e0 are exactly 0x45390e+0x459d7a", c2))
        c3 = self.count_dword_image(0x00DEADBEE) == 0
        checks.append(("C3 dword 0x00deadbe occurs 0 times in the image", c3))
        try:
            self.read(BSS_FLOOR, 4)
            c4 = False
        except ValueError:
            c4 = True
        checks.append(("C4 .bss (0x00554000) refused, never read", c4))
        c5 = (self.dword(0x00532930) == 0x00467DB0
              and self.dword(0x00532948) == 0x00403900
              and self.dword(0x00532984) == 0x40C00000)
        checks.append(("C5 vtable witnesses 0x00532930/48/84 (slot0 ??_G thunk, "
                       "slot6 0x00403900, +0x54 float 6.0f)", c5))
        c6 = self.count_dword_image(0x00403900) == 97
        checks.append(("C6 dword 0x00403900 occurs 97 times in the image", c6))
        for _, okc in checks:
            ok = ok and okc
        return ok, checks

# --------------------------------------------------------- vtable ATTESTATION
#
# "A table of this class" is a claim about CODE, not about a comment. The only honest
# evidence is a store: MSVC writes a vtable pointer into an object with
# `mov [reg+disp], imm32` in the ctor/dtor (disp is the sub-object offset: 0x00 primary,
# 0x58 the cMobilePhysics secondary, 0x18c a third base, ...), or into a global with
# `mov [disp32], imm32` for a singleton. So: sweep .text once, collect those stores,
# attribute each store to the ledger function that contains it, and group.

LEDGER_CLASS_RE = re.compile(r"^([cCsS][A-Za-z0-9_]+)::")
OWNER_CLASS_RE = re.compile(r"^([cCsS][A-Z][A-Za-z0-9_]+) \(")
# One ledger row owns a whole class by CLASS-level attribution rather than a single
# function: {"pc_addr": "0x004ab9e0", "owner": "class cRenderer at CLASS level (oracle:
# __vt__9cRenderer, PS2 Rendering.cpp) ..."}. Reading only the two shapes above made
# cRenderer's own ctor store UNNAMED, so A3 could not see the class's own table and the
# resolver fell back to a consensus base. Measured: 1 such row in the ledger.
OWNER_CLASS_LEVEL_RE = re.compile(r"^class ([cCsS][A-Z][A-Za-z0-9_]+) at CLASS level")


def ledger_functions(path=LEDGER):
    """(rows, note) from status.json READ-ONLY: [(start, end, class, name)].
    Both ledger key forms are consumed -- the 0x-prefixed 8-hex keys AND the 910 bare
    8-hex CRT-thunk keys -- by iterating the keys as they are. Reconstructing a key
    instead would miss every bare row, which is the defect tools/check_ledger_key_forms.py
    exists to catch. A row with no pc_size contributes nothing: an unknown extent is
    never guessed at."""
    try:
        with open(path, "rb") as f:
            st = json.loads(f.read().decode("utf-8-sig"))
    except Exception as e:
        return [], "ledger unread (%s): NO class attribution is possible" % e
    rows = []
    for k, v in st.get("functions", {}).items():
        try:
            start = int(v.get("pc_addr") or k, 16)
            size = int(v.get("pc_size") or "0", 16)
        except (TypeError, ValueError):
            continue
        if size <= 0:
            continue
        nm = (v.get("ps2_name") or v.get("name") or "").strip()
        m = LEDGER_CLASS_RE.match(nm)
        cls = m.group(1) if m else None
        if not cls:
            ow = (v.get("owner") or "").strip()
            mo = OWNER_CLASS_RE.match(ow) or OWNER_CLASS_LEVEL_RE.match(ow)
            cls = mo.group(1) if mo else None
        rows.append((start, start + size, cls, nm))
    rows.sort()
    return rows, "%d ledger rows carry an extent (read-only, both key forms)" % len(rows)


class Attestor:
    """Which vtables the retail code installs, at which object offset, in whom."""

    def __init__(self, reader):
        self.reader = reader
        self.available = False
        self.stores = []
        self.note = "attestation not built"
        self.n_insns = 0
        self.n_resync = 0
        self._rows = []
        self._starts = []
        self._by_value = {}
        self._by_fn = {}
        self._cls = {}
        self._shape = {}
        self._geom = {}
        self._cap = {}
        self._ecls = {}
        self._att_bases = []
        self._md = None
        self.OP_REG = self.OP_IMM = None

    # ---- build ------------------------------------------------------------
    def build(self):
        try:
            from capstone import Cs, CS_ARCH_X86, CS_MODE_32
            from capstone.x86 import X86_OP_IMM, X86_OP_MEM, X86_OP_REG
        except ImportError as e:
            self.available = False
            self.note = ("capstone UNAVAILABLE (%s): no vtable is attested, so every "
                         "claim is a named GAP. This tool does NOT fall back to a "
                         "byte-pattern scan for instructions." % e)
            return self
        self._md = Cs(CS_ARCH_X86, CS_MODE_32)
        self._md.detail = True
        self.OP_REG, self.OP_IMM = X86_OP_REG, X86_OP_IMM
        self._rows, self.note = ledger_functions()
        self._starts = [r[0] for r in self._rows]
        t = self.reader.text
        seg = self.reader.blob[t["rptr"]:t["rptr"] + t["vsize"]]
        pos, size = 0, len(seg)
        while pos < size:
            produced = False
            for ins in self._md.disasm(seg[pos:pos + 16], t["va"] + pos):
                produced = True
                self.n_insns += 1
                self._collect(ins, X86_OP_MEM, X86_OP_IMM)
                pos += ins.size
                break
            if not produced:                 # undecodable byte: step 1 and resync
                pos += 1
                self.n_resync += 1
        for s in self.stores:
            self._by_value.setdefault(s["value"], []).append(s)
            if s["fn"] is not None:
                self._by_fn.setdefault(s["fn"], []).append(s)
            if s["cls"]:
                self._cls.setdefault(s["cls"], set()).add(s["value"])
        self._att_bases = sorted({s["value"] for s in self.stores if self.usable(s)})
        self.available = True
        return self

    def _collect(self, ins, OP_MEM, OP_IMM):
        if ins.mnemonic != "mov":
            return
        ops = ins.operands
        if len(ops) != 2 or ops[0].type != OP_MEM or ops[1].type != OP_IMM:
            return
        value = ops[1].imm & 0xffffffff
        sec, _ = self.reader.section_of(value)
        if sec not in (".rdata", ".data") or value >= BSS_FLOOR:
            return
        m = ops[0].mem
        base = self._md.reg_name(m.base) if m.base else None
        fn = self.enclosing(ins.address)
        self.stores.append({
            "site": ins.address, "value": value, "sec": sec,
            "off": m.disp if base else None,
            "global": None if base else m.disp,
            "reg": base, "indexed": bool(m.index),
            "fn": fn[0] if fn else None, "cls": fn[2] if fn else None,
            "fn_name": fn[3] if fn else None})

    def enclosing(self, va):
        i = bisect.bisect_right(self._starts, va) - 1
        if i < 0:
            return None
        row = self._rows[i]
        return row if row[0] <= va < row[1] else None

    # ---- queries ----------------------------------------------------------
    def usable(self, store):
        return not store["indexed"]

    def stores_of(self, base):
        return [s for s in self._by_value.get(base, ()) if self.usable(s)]

    def is_attested(self, base):
        return bool(self.stores_of(base))

    def classes_of(self, base):
        return sorted({s["cls"] for s in self.stores_of(base) if s["cls"]})

    def class_tables(self, cls):
        return set(self._cls.get(cls or "", ()))

    def siblings(self, base):
        """Tables stored by ANY function that stores `base`: one object, several
        interfaces. This is the rung that finds the this+0x58 secondary."""
        out = set()
        for s in self.stores_of(base):
            if s["fn"] is None:
                continue
            for s2 in self._by_fn.get(s["fn"], ()):
                if self.usable(s2) and s2["value"] != base:
                    out.add(s2["value"])
        return out

    def role(self, base):
        offs = set()
        for s in self.stores_of(base):
            offs.add("global[0x%08x]" % s["global"] if s["global"] is not None
                     else "this+0x%x" % s["off"])
        return ",".join(sorted(offs)) if offs else "NOT code-attested"

    # ---- WHICH CLASS does an attested table belong to? ----------------------
    # Two measured signals, neither of which may look at the claim:
    #   E1 STORE-CLASS  the ledger class of the function that holds the store. Exact for
    #                   a class's own ctor, and the ONLY signal for a this+0x58 secondary,
    #                   whose entries belong to the BASE sub-object (measured: 0x00531a38
    #                   holds 10 cMobilePhysics functions and 6 cLegoWheel ones).
    #   E2 ENTRY-CLASS  the plurality class of the table's own entries, counted over an
    #                   extent bounded by the NEXT attested base. This is what recovers a
    #                   ctor INLINED into its owner (0x00532cd8: the cEffectFlares ctor is
    #                   inlined into cEffectsManager::InitialiseObject, so E1 says
    #                   cEffectsManager while all 4 named entries are cEffectFlares;
    #                   likewise 0x00532de0, installed inside cExplosionManager::Initialise
    #                   but filled with cExplosionFireball functions).
    # E2 needs >= MIN_ENTRY_CLASS named entries and must not be beaten by another class.
    def cap_geom(self, base):
        """Entries of `base` up to the NEXT attested table base. MSVC emits .rdata vtables
        back to back, so the next table the code installs is a measured end for THIS one.
        This bound is used ONLY for class attribution, never to read a claimed slot."""
        if base not in self._cap:
            run = self.geom(base)
            i = bisect.bisect_right(self._att_bases, base)
            nxt = self._att_bases[i] if i < len(self._att_bases) else None
            self._cap[base] = (run if nxt is None or nxt <= base
                               else max(1, min(run, (nxt - base) // 4)))
        return self._cap[base]

    def entry_classes(self, base):
        """(counts, plurality_set) over cap_geom: the ledger class of every entry that is
        a known function. Claim-independent -- it never sees the asserted address."""
        if base not in self._ecls:
            c = {}
            for i in range(self.cap_geom(base)):
                try:
                    v = self.reader.dword(base + 4 * i)
                except ValueError:
                    break
                if not self.reader.is_code(v):
                    break
                row = self.enclosing(v)
                if row and row[2]:
                    c[row[2]] = c.get(row[2], 0) + 1
            top = max(c.values()) if c else 0
            self._ecls[base] = (c, {k for k, n in c.items()
                                    if n >= MIN_ENTRY_CLASS and n >= top})
        return self._ecls[base]

    def owns(self, cls, base):
        """Does class `cls` own table `base` on measured evidence (E1 or E2)?"""
        if not cls:
            return False
        return cls in self.classes_of(base) or cls in self.entry_classes(base)[1]

    def owner_note(self, base):
        """How the tables' ownership reads, for the report."""
        cnt, plural = self.entry_classes(base)
        store = set(self.classes_of(base))
        return "store-class=%s entry-class=%s%s" % (
            ",".join(sorted(store)) or "-",
            ",".join(sorted(cnt, key=lambda k: (-cnt[k], k))[:3]) or "-",
            " PLURALITY=%s" % ",".join(sorted(plural)) if plural else "")

    def geom(self, base):
        if base not in self._geom:
            self._geom[base] = table_geometry(self.reader, base)[0]
        return self._geom[base]

    def shape_ok(self, base):
        """Is `base` a vtable we may measure?

        ATTESTED bases (some `mov [reg+disp],imm32` in .text stores it): code installs it
        as a vptr, which is the strongest evidence available, so the ONLY further test is
        that it actually holds >= MIN_TABLE_ENTRIES code pointers. The run-start test is
        deliberately NOT applied to them: MSVC emits .rdata vtables BACK TO BACK, so
        `run_base` (which walks back over any code pointer) merges every adjacent pair and
        would reject almost every real table -- measured 2026-10-20, the cLegoWheel
        secondary 0x00531a38 has run_base 0x00531a34 (its sibling @+0x18c table) and the
        cAIQuad table 0x00535dc0 has run_base 3 addresses earlier. Requiring a run start
        is what made the pre-fix resolver report 134 FAILs.
        UNATTESTED bases keep the strict test (maximal run start + >= MIN entries), so an
        interior entry of a table or a .data self-pointer still cannot pose as a vtable.
        """
        if base not in self._shape:
            ok = base % 4 == 0 and self.geom(base) >= MIN_TABLE_ENTRIES
            if ok and not self.is_attested(base):
                ok = run_base(self.reader, base) == base
            self._shape[base] = ok
        return self._shape[base]

    def containing(self, base):
        """Nearest ATTESTED table whose entry range covers `base`, or None. This is how an
        anchor that printed a slot ENTRY address (include/Explosion.h:214 0x00532ea0,
        include/MechAI.h:19-20, include/Snow.h:48) is resolved to the table that contains
        it instead of being measured as a table of its own."""
        if base % 4:
            return None
        try:
            if not self.reader.is_code(self.reader.dword(base)):
                return None
        except ValueError:
            return None
        i = bisect.bisect_right(self._att_bases, base) - 1
        if i < 0:
            return None
        b = self._att_bases[i]
        return b if b <= base < b + 4 * self.geom(b) else None

    # ---- entry equivalence (measured, with capstone-true instruction lengths) --
    def thunk_step(self, addr):
        """(target, adjust, kind) if `addr` is a jmp thunk or an MI this-adjustor thunk.
        The rel32 base is the REAL next instruction: the 3-byte `sub ecx,0x58` in front
        of the jmp shifts it (0x004964b0 -> 0x004961b0, not the naive +5)."""
        try:
            raw = self.reader.read(addr, 12)
        except ValueError:
            return None
        insns = list(self._md.disasm(raw, addr))
        if not insns:
            return None
        i0 = insns[0]
        if i0.mnemonic == "jmp" and i0.op_str.startswith("0x"):
            return int(i0.op_str, 16), 0, "jmp"
        if (i0.mnemonic in ("sub", "add") and len(insns) > 1
                and i0.operands and i0.operands[0].type == self.OP_REG
                and self._md.reg_name(i0.operands[0].reg) == "ecx"
                and i0.operands[1].type == self.OP_IMM):
            delta = i0.operands[1].imm if i0.mnemonic == "sub" else -i0.operands[1].imm
            i1 = insns[1]
            if i1.mnemonic == "jmp" and i1.op_str.startswith("0x"):
                return int(i1.op_str, 16), int(delta), "adjust"
        return None

    def entry_match(self, entry, addr, max_hops=3):
        """None | (kind, hops, total_adjust). Adjustor chains may be two hops deep
        (0x00433490 -> 0x004bcf20 -> 0x004a6620), which is how a secondary-interface
        call reaches a shared base body."""
        if entry == addr:
            return "exact", 0, 0
        if not self.reader.is_code(entry):
            return None, 0, 0
        cur, adjust = entry, 0
        for hops in range(1, max_hops + 1):
            step = self.thunk_step(cur)
            if step is None:
                return None, 0, 0
            tgt, delta, kind = step
            adjust += delta
            if tgt == addr:
                if hops == 1 and kind == "jmp":
                    return "via-jmp-thunk", hops, 0
                return "via-adjustor-thunk", hops, adjust
            cur = tgt
        return None, 0, 0


# ---------------------------------------------------------------- header parsing

CORPUS_RE = re.compile(r"vtable slot|vtable index|slot \d", re.I)  # the 713-line corpus
SLOT_RE = re.compile(r"\bslot\s+(\d+)\b", re.I)                    # covers "vtable slot N"
# "slot 11/12" names TWO slots in one token. It is prose about a pair (the cObject 8/9 =
# cMobilePhysics 11/12 convention), not a claim about slot 11, so pairing it with the
# nearest address on the line invents a claim. Repo-wide exactly one line matches this
# singular form (include/MobilePhysics.h:186); the plural "slots 11/12" form was already
# skipped by PLURAL_RE.
SLOT_SLASH_RE = re.compile(r"\bslot\s+\d+\s*/\s*\d+", re.I)
# "cSkeleton::SetExternalForce 0x004c24b0": the address is bound to a NAMED method of a
# NAMED class. If that class is not the claim's class, the slot token on the line cannot
# be about this class's table, and the tool declines instead of guessing.
QUALIFIED_ADDR_RE = re.compile(r"\b([cCsS][A-Z]\w*)::[\w~_]+\s+(0x[0-9a-fA-F]{4,8})"
                               r"(?![0-9a-fA-F])")
VTIDX_RE = re.compile(r"\bvtable\s+index\s+(\d+)\b", re.I)
PLURAL_RE = re.compile(r"\bslots\s+\d", re.I)
ANCHOR_RE = re.compile(
    r"\b(?:vtables?|vftables?|__vt)\b\D{0,40}?0x([0-9a-fA-F]{5,8})(?![0-9a-fA-F])", re.I)
ADDR_RE = re.compile(r"0x([0-9a-fA-F]{4,8})(?![0-9a-fA-F])")
OFFSET_RE = re.compile(r"(?:\+0x|byte\s+0x)([0-9a-fA-F]{1,3})(?![0-9a-fA-F])")
CLASSDEF_RE = re.compile(r"^\s*(?:typedef\s+)?(?:struct|class)\s+([A-Za-z_]\w*)[^;{]*\{")
NAME_RE = re.compile(r"\b[cCsS][A-Z][A-Za-z0-9_]*\b")
PS2_PAREN_RE = re.compile(r"\((?:[^()]|\([^()]*\))*?\bPS2\b.*?\)", re.I)
PS2_BARE_RE = re.compile(r"\bPS2\s+(?:[\w:]+\s+)?0x[0-9a-fA-F]+", re.I)
ENUM_RE = re.compile(r"\[(\d+)\]\s*0x([0-9a-fA-F]{6,8})(?![0-9a-fA-F])")
SUBJ_RE = re.compile(r"([cCsS][A-Z]\w*)\s*:")
QUAL_RE = re.compile(r"\b([A-Z]\w{3,})\s+vtable\b")


class Claim:
    __slots__ = ("file", "line", "cls", "slot", "addr", "line_named_table",
                 "offset_hint", "in_ps2_paren", "text", "block")

    def __init__(self, **kw):
        for k in self.__slots__:
            setattr(self, k, kw.get(k))


def comment_block(lines, i):
    """The whole comment block a claim line sits in: the run of consecutive '//' lines
    above and below it. A class named anywhere in THAT block is a class the comment is
    talking about, which is what decides whether a table of another class may excuse a
    claim (see GAP-CROSS-CLASS-ATTESTED)."""
    lo = hi = i - 1
    while lo > 0 and lines[lo - 1].lstrip().startswith("//"):
        lo -= 1
    while hi + 1 < len(lines) and lines[hi + 1].lstrip().startswith("//"):
        hi += 1
    return "\n".join(lines[lo:hi + 1])


def ascii_safe(s):
    return s.encode("ascii", "replace").decode("ascii").replace("\t", " ")


def parse_header(path, reader):
    """Return (claims, anchors{name: set((va, line))}, skips[(file,line,cls,reason,text)])."""
    raw = open(path, "rb").read().decode("utf-8", "replace")
    lines = raw.replace("\r\n", "\n").replace("\r", "\n").split("\n")
    rel = os.path.relpath(path, ROOT).replace("\\", "/")

    # innermost class per line (brace-depth walk; declaration lines belong to the block)
    line_cls = {}
    stack = []
    depth = 0
    for i, line in enumerate(lines, 1):
        m = CLASSDEF_RE.match(line)
        if m:
            stack.append((m.group(1), depth))
        line_cls[i] = stack[-1][0] if stack else None
        depth += line.count("{") - line.count("}")
        while stack and depth <= stack[-1][1]:
            stack.pop()

    anchors = {}

    def bind_anchor(name, va, ln):
        anchors.setdefault(name, set()).add((va, ln))

    claims = []
    skips = []
    pending_anchor_lines = []  # (line_no, va) anchors with no same-line name

    for i, line in enumerate(lines, 1):
        if not line.strip():
            continue
        ps2_spans = [(m.start(), m.end()) for m in PS2_PAREN_RE.finditer(line)]
        ps2_spans += [(m.start(), m.end()) for m in PS2_BARE_RE.finditer(line)]
        for m in ANCHOR_RE.finditer(line):
            va = int(m.group(1), 16)
            n, _ = reader.section_of(va)
            if n in (".rdata", ".data") and va < BSS_FLOOR:
                # inherit subject ("cFoo : cBase (vtable 0x...)") beats nearest name;
                # nearest name otherwise, never the cObject spine (prose pollution).
                subj = [(sm.start(), sm.group(1)) for sm in SUBJ_RE.finditer(line)
                        if sm.start() < m.start()]
                names = [(nm.start(), nm.group(0)) for nm in NAME_RE.finditer(line)
                         if nm.start() < m.start() and nm.group(0) != "cObject"]
                bound = None
                if subj:
                    bound = max(subj, key=lambda t: t[0])[1]
                elif names:
                    bound = max(names, key=lambda t: t[0])[1]
                if bound:
                    bind_anchor(bound, va, i)
                else:
                    pending_anchor_lines.append((i, va))
        enum_claims = [(int(a), int(b, 16)) for a, b in ENUM_RE.findall(line)]
        enum_claims = [(n, va) for n, va in enum_claims if reader.is_code(va)]
        if enum_claims:
            # "[0] 0xADDR [1] 0xADDR ..." enumerations carry their OWN slot numbers:
            # those pairs are the claim; generic slot-token pairing on such a line
            # mispairs slot words with the wrong enumerated address (seen 2026-10-20).
            masked_e = line
            for a, b in sorted(ps2_spans, reverse=True):
                masked_e = masked_e[:a] + " " * (b - a) + masked_e[b:]
            tbls_e = sorted({int(m.group(1), 16) for m in ADDR_RE.finditer(masked_e)
                             if reader.section_of(int(m.group(1), 16))[0] in
                             (".rdata", ".data")
                             and int(m.group(1), 16) < BSS_FLOOR})
            for n, va in enum_claims:
                claims.append(Claim(file=rel, line=i, cls=line_cls[i], slot=n, addr=va,
                                    line_named_table=tbls_e[0] if len(tbls_e) == 1
                                    else None,
                                    offset_hint=None, in_ps2_paren=False,
                                    text=line.strip(),
                                    block=comment_block(lines, i)))
            continue
        slots = sorted({int(m.group(1)) for m in SLOT_RE.finditer(line)} |
                       {int(m.group(1)) for m in VTIDX_RE.finditer(line)})
        if SLOT_SLASH_RE.search(line):
            skips.append((rel, i, line_cls[i], "SKIP-AMBIG-SLOT-RANGE", line.strip()))
            continue
        if not slots:
            if PLURAL_RE.search(line):
                skips.append((rel, i, line_cls[i], "SKIP-PLURAL-SLOTS", line.strip()))
            continue
        masked = line
        for a, b in sorted(ps2_spans, reverse=True):
            masked = masked[:a] + " " * (b - a) + masked[b:]
        fns, tbls, bss_hits = [], [], False
        for m in ADDR_RE.finditer(masked):
            va = int(m.group(1), 16)
            n, _ = reader.section_of(va)
            if reader.is_code(va):
                fns.append(va)
            elif n in (".rdata", ".data") and va < BSS_FLOOR:
                tbls.append(va)
            elif n == ".data" and va >= BSS_FLOOR:
                bss_hits = True
        slot_ms = list(SLOT_RE.finditer(line)) + list(VTIDX_RE.finditer(line))
        in_ps2 = any(a <= ms.start() < b for ms in slot_ms for a, b in ps2_spans)
        off = None
        mo = OFFSET_RE.search(line)
        if mo:
            off = int(mo.group(1), 16)
        text = line.strip()
        fns, tbls = sorted(set(fns)), sorted(set(tbls))
        if len(slots) >= 2:
            skips.append((rel, i, line_cls[i], "SKIP-AMBIG-MULTI-SLOT", text))
            continue
        if len(fns) >= 2:
            skips.append((rel, i, line_cls[i], "SKIP-AMBIG-MULTI-FN-ADDR", text))
            continue
        if len(tbls) >= 2:
            skips.append((rel, i, line_cls[i], "SKIP-AMBIG-MULTI-TABLE", text))
            continue
        if not fns:
            reason = "SKIP-ADDR-IN-BSS-UNREADABLE" if bss_hits else "SKIP-NO-FN-ADDR"
            skips.append((rel, i, line_cls[i], reason, text))
            continue
        if line_cls[i]:
            qual = [(m.group(1), int(m.group(2), 16))
                    for m in QUALIFIED_ADDR_RE.finditer(masked)]
            if any(a == fns[0] and n != line_cls[i] for n, a in qual):
                skips.append((rel, i, line_cls[i], "SKIP-ADDR-QUALIFIED-OTHER-CLASS",
                              text))
                continue
        claims.append(Claim(file=rel, line=i, cls=line_cls[i], slot=slots[0],
                            addr=fns[0], line_named_table=tbls[0] if tbls else None,
                            offset_hint=off, in_ps2_paren=in_ps2, text=text,
                            block=comment_block(lines, i)))

    # proximity bind: an unbound anchor line within 8 lines above a classdef binds to it
    for ln, va in pending_anchor_lines:
        for j in range(ln + 1, min(ln + 9, len(lines) + 1)):
            m = CLASSDEF_RE.match(lines[j - 1])
            if m:
                bind_anchor(m.group(1), va, ln)
                break
    return claims, anchors, skips

# ---------------------------------------------------------------- verification

def table_geometry(reader, table, cap=256):
    """Walk entries from the table base while they point into .text."""
    entries = []
    for i in range(cap):
        try:
            v = reader.dword(table + 4 * i)
        except ValueError:
            break
        if not reader.is_code(v):
            break
        entries.append(v)
    return len(entries), entries


def verify_claim(reader, table, slot, addr, convention="pc", attestor=None):
    """Measure ONE table against ONE claim. `convention` is the ABI rule and is NEVER
    averaged: "pc" (no header dwords, slot 0 first) or "ps2" (+8 header). With an
    attestor the entry equivalence also walks MI this-adjustor thunks."""
    hdr = 8 if convention == "ps2" else 0
    entry_va = table + hdr + 4 * slot
    try:
        raw = reader.dword(entry_va)
    except ValueError as e:
        return {"verdict": "UNREADABLE", "detail": str(e)}
    ln, entries = table_geometry(reader, table)
    beyond = (hdr + 4 * slot) >= 4 * ln
    kind, hops, adjust = (None, 0, 0)
    if reader.is_code(raw):
        if attestor is not None and attestor.available:
            kind, hops, adjust = attestor.entry_match(raw, addr)
        else:
            m = reader.entry_matches(raw, addr)
            kind = m
    if kind and not beyond:
        verdict = {"exact": "PASS", "via-jmp-thunk": "PASS-VIA-THUNK"}.get(
            kind, "PASS-VIA-ADJUSTOR-THUNK")
    else:
        verdict = "FAIL-SLOT-BEYOND-TABLE-END" if beyond else "FAIL-SLOT-MISMATCH"
    return {"verdict": verdict, "table": table, "entry_va": entry_va, "raw": raw,
            "table_len": ln, "entries": entries, "match": kind, "hops": hops,
            "adjust": adjust, "convention": convention,
            "addr_image_count": reader.count_dword_image(addr),
            "measured_image_count": reader.count_dword_image(raw),
            "addr_data_hits": data_dword_index(reader, [addr])[addr]}


def candidate_tables(reader, attestor, claim, anchors, group):
    """Every table this tool may measure a claim against, with its provenance. Only
    attested / header-anchored / arithmetically pinned bases: nothing is invented, and a
    value that is not table-shaped (an interior entry, a .data self-pointer) is dropped
    rather than measured as if it were a vtable."""
    prov = {}

    def add(t, why):
        if t is None:
            return
        if why not in prov.setdefault(t, []):
            prov[t].append(why)

    if claim.line_named_table:
        add(claim.line_named_table, "A2 LINE-NAMED")
    if claim.cls:
        for va, _ in anchors.get(claim.cls, set()):
            add(va, "A1 HEADER ANCHOR")
    else:
        # The claim line sits outside any class body (a file-level comment block). There is
        # no class to attribute, so every table THIS FILE anchors is a candidate -- the
        # header itself named them, nothing is invented. Without this rung a file-level
        # comment can never be measured (include/Minifigs.h:42/:59 lost their verdicts to
        # it in the first post-fix run).
        for name, entries in anchors.items():
            for va, _ in entries:
                add(va, "A1b FILE-LEVEL ANCHOR (line is outside a class body; anchored to "
                        "%s)" % name)
    if attestor is not None and attestor.available:
        if claim.cls:
            for t in sorted(attestor.class_tables(claim.cls)):
                add(t, "A3 CLASS STORE (a function of %s stores it)" % claim.cls)
        # Siblings are reachable from ANY candidate, including a file-level anchor:
        # include/Minifigs.h:59's secondary 0x00531b40 is a sibling of the anchored primary
        # 0x00531b90, stored by the same cLegoSkeleton ctor at [esi+0x58].
        for t in sorted(prov):
            for s in sorted(attestor.siblings(t)):
                add(s, "A4 SIBLING of 0x%08x (same storing function)" % t)
    for base, agree in consensus_bases(reader, group):
        add(base, "A5 CONSENSUS (%d claims of the class agree)" % agree)
    keep, extra, rewrite = {}, {}, []
    for t, whys in list(prov.items()):
        sec, _ = reader.section_of(t)
        if t < IMAGE_BASE or t >= BSS_FLOOR or sec not in (".rdata", ".data"):
            continue
        if attestor is not None and attestor.available and not attestor.shape_ok(t):
            # An anchor may print a slot ENTRY address where the table BASE is meant
            # (include/Explosion.h:214 prints 0x00532ea0, which is slot 2 of the attested
            # table 0x00532e98). If an ATTESTED table contains the printed address, the
            # claim is measured against that table and the report says the printed address
            # was an entry. If none contains it, the value is dropped, never invented.
            host = attestor.containing(t)
            if host is not None and host != t:
                slot_here = (t - host) // 4
                add(host, "INTERIOR-ANCHOR: the address printed on the claim line is slot "
                          "%d of the code-attested table 0x%08x, not a table base"
                    % (slot_here, host))
                continue
            rb = run_base(reader, t)
            note = ("dropped: interior entry of the code-pointer run at 0x%08x and no "
                    "code-attested table contains it" % rb
                    if rb not in (None, t) else "dropped: not table-shaped")
            prov[t] = whys + [note]
            continue
        keep[t] = whys
    keep.update(extra)
    return keep


def cross_class_hits(reader, attestor, claim, already):
    """Attested, table-shaped bases of a DIFFERENT class that hold the asserted address
    at the claimed slot. Built only from where the address really sits in .rdata/.data
    (base = hit - 4*slot), never by scanning for a base that would make the claim true."""
    out = []
    for p in data_dword_index(reader, [claim.addr])[claim.addr]:
        b = p - 4 * claim.slot
        if b in already or b < IMAGE_BASE or b >= BSS_FLOOR:
            continue
        if not attestor.is_attested(b) or not attestor.shape_ok(b):
            continue
        out.append((b, attestor.classes_of(b), attestor.role(b)))
    return out


def resolve_and_verify(reader, claims, anchors, attestor=None):
    """Return [(claim, result-dict)] for one file. Tables are attested, never guessed."""
    results = []
    by_class = {}
    for c in claims:
        by_class.setdefault((c.file, c.cls), []).append(c)

    for c in claims:
        if attestor is None or not attestor.available:
            results.append((c, {"verdict": "GAP-CAPSTONE-UNAVAILABLE",
                                "detail": "no instruction-level vtable attestation, so "
                                          "no table can be named as THIS class's; the "
                                          "tool refuses to fall back to byte scanning"}))
            continue
        cands = candidate_tables(reader, attestor, c, anchors,
                                 by_class[(c.file, c.cls)])
        caveat = None
        qual = QUAL_RE.search(c.text)
        if qual and qual.group(1).lower() not in (c.cls or "").lower():
            caveat = ("claim text names '%s vtable' but no anchored class matches that "
                      "word; measured tables are the CLASS tables, which may not be the "
                      "table the prose meant" % qual.group(1))
        if not cands:
            results.append((c, {"verdict": "GAP-NO-ATTESTED-TABLE",
                                "detail": "class %s has no header anchor, no store by a "
                                          "function of that class, and no consensus base; "
                                          "the table the claim needs cannot be attested "
                                          "(data hits for the address: %s)"
                                          % (c.cls or "(file-level comment)",
                                             " ".join("0x%08x" % h for h in
                                                      data_dword_index(
                                                          reader, [c.addr])[c.addr][:6])
                                             or "none in backed .rdata/.data")}))
            continue
        per_table = []
        for t in sorted(cands):
            r = verify_claim(reader, t, c.slot, c.addr, attestor=attestor)
            r["why"] = cands[t]
            r["role"] = attestor.role(t)
            r["owner_classes"] = attestor.classes_of(t)
            r["attesting_sites"] = [s["site"] for s in attestor.stores_of(t)][:4]
            per_table.append((t, r))
        hits = [(t, r) for t, r in per_table if r["verdict"].startswith("PASS")]
        # THE MEASURED-STORE RULE. A PASS may rest only on a table some `mov
        # [reg+disp],imm32` in .text actually installs, so the storing function and object
        # offset can be named. A base that merely MAKES the claim true -- a header anchor or
        # a slot-arithmetic consensus base that no store ever installs -- is not evidence,
        # so it yields a named GAP instead of a PASS. Without this rung a wrong anchor in a
        # header could certify its own comment.
        att_hits = [(t, r) for t, r in hits if attestor.stores_of(t)]
        # THE OWNERSHIP RULE. A PASS may rest only on an attested table that the CODE says
        # belongs to the CLAIMED class: installed by a function of that class (E1), or
        # filled with that class's functions (E2). A table the ledger attributes to some
        # OTHER class -- another class's vtable, or a cRegisterX registry table parked in
        # a global -- says nothing about THIS class's comment, however neatly it holds the
        # asserted value at the asserted slot: these slots are dominated by shared stubs
        # (0x004038d0 occurs 724 times, 0x00403930 385, 0x00403900 97), so if you go
        # looking, some foreign table always agrees. Without this gate a PASS can be
        # manufactured out of any other class's vtable -- which is exactly what the
        # pre-gate run did 48 times (include/Renderer.h:79 was "proved" by cSoundEvent's
        # vtable; include/AISystem.h:156 by cRegisterKillSphere's registry table).
        # A file-level comment has no class to own anything: its candidates are tables the
        # header of THIS file anchored, so the store rule alone applies to it.
        if c.cls:
            own_att_hits = [(t, r) for t, r in att_hits if attestor.owns(c.cls, t)]
        else:
            own_att_hits = list(att_hits)
        own_cands = [p for p in per_table if not c.cls or attestor.owns(c.cls, p[0])]
        if own_att_hits:
            def rank(item):
                t, r = item
                own = (c.cls or "") in (r.get("owner_classes") or [])
                return (0 if r["role"].startswith("this+0x0") and own else
                        1 if r["role"].startswith("this+0x0") else
                        2 if own else 3, t)
            t, r = sorted(own_att_hits, key=rank)[0]
            r["basis"] = "; ".join(cands[t])
            r["ownership"] = attestor.owner_note(t)
            r["satisfied_by"] = t
            r["satisfied_by_all"] = [h[0] for h in own_att_hits]
            r["satisfied_foreign_skipped"] = [h[0] for h in att_hits if h[0] != t
                                              and h[0] not in own_att_hits]
            r["n_candidates"] = len(cands)
            if caveat:
                r["caveat"] = caveat
            results.append((c, r))
            continue
        # No table of THIS class satisfies the claim. What is said about it now depends
        # only on what the code can attest, never on which table happens to hold the value.
        # Foreign tables that hold the value: the ones reached through the candidate ladder
        # (a line-named or consensus-discovered base the class does NOT own) plus the ones
        # sitting elsewhere in .rdata/.data (base = where the dword really sits - 4*slot).
        cross = [(t, attestor.classes_of(t), attestor.role(t))
                 for t, r in att_hits if c.cls and not attestor.owns(c.cls, t)]
        cross += cross_class_hits(reader, attestor, c, set(cands) | {t for t, _ in att_hits})
        seen, uniq = set(), []
        for b, cl, ro in cross:
            if b not in seen:
                seen.add(b)
                uniq.append((b, cl, ro))
        cross = uniq
        block = c.block or c.text or ""
        named = [h for h in cross
                 if any(re.search(r"\b%s\b" % re.escape(k), block) for k in h[1])]
        att_own = [p for p in own_cands if attestor.stores_of(p[0])]
        if named:
            # An attested table of ANOTHER class holds the value AND the comment block NAMES
            # that class -- "slot 21 of cLegoCar's vtable 0x00531604" (include/Car.h:29),
            # "(cLegoCarBrick, cWheel, cWeaponBloodhound) ... slot 16" (include/Car.h:41).
            # The prose is then about THAT class, so this tool says nothing either way.
            # Without the name in the block the excuse is worthless: the values in these
            # slots are mostly shared defaults (0x004038d0 occurs 724 times in the image,
            # 0x00403900 97), so some attested table somewhere holds almost ANY asserted
            # address at SOME slot, and no wrong slot number could ever be reported.
            b, cls, role = named[0]
            results.append((c, {"verdict": "GAP-CROSS-CLASS-ATTESTED",
                                "detail": "no table of class %s holds 0x%08x at slot %d, "
                                          "but the code-attested table 0x%08x (%s, %s) "
                                          "does, and that class IS named in this claim's "
                                          "comment block; this tool cannot say which class "
                                          "the comment meant, so it neither passes nor "
                                          "fails the claim" % (c.cls or "(file-level "
                                          "comment)", c.addr, c.slot, b,
                                          ",".join(cls) or "class unnamed", role),
                                "cross": named,
                                "named": sorted({k for h in named for k in h[1]}),
                                "n_candidates": len(cands),
                                "per_table": per_table}))
            continue
        if hits and not att_own:
            # The claim is true of a table that is NOT this class's, and no table of this
            # class is attested at all. That is a gap in the evidence, not a defect of the
            # comment: the tool cannot name a table of this class to measure it against, and
            # it will not adopt another class's vtable to manufacture a verdict. Before the
            # ownership gate these produced 48 PASSes -- include/AISystem.h:156 was "proved"
            # by cRegisterKillSphere's registry table, include/Renderer.h:79 by cSoundEvent's
            # vtable. Neither says anything about the class the comment is about.
            results.append((c, {"verdict": "GAP-NO-CLASS-TABLE",
                                "detail": "class %s has no code-attested table of its own "
                                          "(%d candidate(s): %s), so the claim cannot be "
                                          "measured against this class. The asserted value "
                                          "does sit at slot %d of table(s) %s, but those "
                                          "belong to other classes (%s) and this tool will "
                                          "not borrow them"
                                          % (c.cls, len(cands),
                                             ", ".join("0x%08x" % t for t in sorted(cands)),
                                             c.slot,
                                             ", ".join("0x%08x" % h[0] for h in hits),
                                             "; ".join(attestor.owner_note(h[0])
                                                       for h in hits[:2])),
                                "cross": cross, "n_candidates": len(cands),
                                "per_table": per_table}))
            continue
        if hits and not attestor.stores_of(hits[0][0]):
            t, r = hits[0]
            results.append((c, {"verdict": "GAP-UNATTESTED-TABLE-SATISFIES",
                                "detail": "the value does sit at slot %d of 0x%08x and the "
                                          "header anchors it to this class (%s), but NO "
                                          "store in .text installs that address as a vptr, "
                                          "so this tool cannot attest the table and does "
                                          "not call the claim PASS. Either the store is "
                                          "made by a pattern this sweep does not model or "
                                          "the value is not a vptr at all."
                                          % (c.slot, t, "; ".join(cands[t])),
                                "n_candidates": len(cands), "per_table": per_table}))
            continue
        if not att_own:
            results.append((c, {"verdict": "GAP-NO-ATTESTED-TABLE",
                                "detail": "class %s has no code-attested table of its own "
                                          "(candidates: %s), nothing of the class holds the "
                                          "value and nothing of the class contradicts it "
                                          "either, so there is nothing to fail the claim "
                                          "against"
                                          % (c.cls or "(file-level comment)",
                                             ", ".join("0x%08x" % t for t in sorted(cands))),
                                "n_candidates": len(cands), "per_table": per_table}))
            continue
        # Contradicted by every attested table of the class. Report against the class's own
        # PRIMARY table so the dump shows the table a reader will look for: prefer the table
        # the class's OWN code installs at this+0x0 (E1 store-class), then any this+0x0
        # table, then the rest -- the same order the PASS path ranks in. Taking prim[0] in
        # candidate order reported include/Object.h:125 against 0x0052f444, whose measured
        # store sits in cBattleManager's ctor (0x00406062, c70644f45200) and which cObject
        # holds only through entry plurality, when cObject's own ctor stores 0x00535240 at
        # 0x004a2e70 (c74640525300). Both tables hold 0x00403930 at slot 19, so the VERDICT
        # is identical either way: this decides which table the FAIL NAMES, and a reader
        # goes to look at that address.
        own = [p for p in att_own if p[1]["role"].startswith("this+0x0")]
        prim = own or att_own

        def fail_rank(item):
            tb, rr = item
            store_own = (c.cls or "") in (rr.get("owner_classes") or [])
            return (0 if rr["role"].startswith("this+0x0") and store_own else
                    1 if rr["role"].startswith("this+0x0") else
                    2 if store_own else 3, tb)
        t, r = sorted(prim, key=fail_rank)[0]
        r["verdict"] = ("FAIL-SLOT-BEYOND-TABLE-END"
                        if all(x[1]["verdict"] == "FAIL-SLOT-BEYOND-TABLE-END"
                               for x in att_own) else "FAIL-SLOT-MISMATCH")
        r["basis"] = "; ".join(cands[t])
        r["ownership"] = attestor.owner_note(t)
        r["n_candidates"] = len(cands)
        r["candidates"] = [x[0] for x in per_table]
        r["per_table"] = per_table
        r["owner_classes"] = attestor.classes_of(t)
        # Every other attested table that DOES hold the value, printed as context. None of
        # them is allowed to change the verdict -- the comment block does not name them.
        r["cross_context"] = cross
        if caveat:
            r["caveat"] = caveat
        results.append((c, r))
    return results


def data_dword_index(reader, addrs):
    """VA list per target dword across file-backed .rdata/.data (unaligned scan)."""
    hits = {a: [] for a in addrs}
    pats = {struct.pack("<I", a): a for a in addrs}
    for n in reader.data_sections:
        s = reader.sections[n]
        seg = reader.blob[s["rptr"]:s["rptr"] + (s["backed_end"] - s["va"])]
        for pat, a in pats.items():
            i = seg.find(pat)
            while i != -1:
                hits[a].append(s["va"] + i)
                i = seg.find(pat, i + 1)
    return hits


def run_base(reader, p):
    """Start of the maximal 4-aligned code-pointer run containing hit p, or None."""
    if (p & 3) or not reader.is_code(reader.dword(p)):
        return None
    s = p
    while True:
        try:
            v = reader.dword(s - 4)
        except ValueError:
            break
        if not reader.is_code(v):
            break
        s -= 4
    try:
        if not reader.is_code(reader.dword(s + 4)):
            return None  # single-pointer run: not table-shaped evidence
    except ValueError:
        return None
    return s


def consensus_bases(reader, cgrp):
    """Bases pinned by >=2 agreeing claims. Return sorted [(base, agree_count)]."""
    addrs = sorted({x.addr for x in cgrp})
    hits = data_dword_index(reader, addrs)
    cand = {}
    for x in cgrp:
        for p in hits[x.addr]:
            base = p - 4 * x.slot
            n, _ = reader.section_of(base)
            if base < IMAGE_BASE or n not in (".rdata", ".data"):
                continue
            agree = 0
            for y in cgrp:
                try:
                    v = reader.dword(base + 4 * y.slot)
                except ValueError:
                    continue
                if reader.entry_matches(v, y.addr):
                    agree += 1
            if agree >= 2:
                cand[base] = max(cand.get(base, 0), agree)
    return sorted(cand.items(), key=lambda kv: (-kv[1], kv[0]))


# ---------------------------------------------------------------- report

# Positive/negative controls for the ATTESTATION sweep. Every row was byte-verified
# against the retail image on 2026-10-20; the last two rows are negative controls that
# must find nothing. If any row reads MISS the sweep is broken and no verdict below it
# can be trusted. (The adjudication packet cites a few of these sites a few bytes off;
# the sites below are the ones whose bytes actually decode to the store.)
WITNESS_STORES = (
    (0x0044b326, 0x00531A88, 0x00, None, "cLegoWheel ctor: PRIMARY @+0"),
    (0x0044b32c, 0x00531A38, 0x58, None, "cLegoWheel ctor: SECONDARY @+58"),
    (0x0044b333, 0x00531A34, 0x18C, None, "cLegoWheel ctor: third base @+18c"),
    (0x004cc90c, 0x00536864, 0x00, None, "cWheel ctor: PRIMARY @+0"),
    (0x004cc912, 0x00536814, 0x58, None, "cWheel ctor: SECONDARY @+58"),
    (0x0042f3a3, 0x005308D0, 0x00, None, "cGeneralMobileFadable: PRIMARY @+0"),
    (0x0042f3a9, 0x00530880, 0x58, None, "cGeneralMobileFadable: SECONDARY @+58"),
    (0x00485cd6, 0x005337B4, 0x00, None, "cWeaponIcespikes ctor: PRIMARY @+0"),
    (0x00485cdd, 0x00533764, 0x58, None, "cWeaponIcespikes ctor: SECONDARY @+58"),
    (0x00495b3d, 0x00534490, 0x58, None, "cBonusPickup ctor: SECONDARY @+58"),
)
WITNESS_GLOBALS = (
    (0x004cd73f, 0x005368BC, 0x0067B690, "cRegisterWheel registry table into a GLOBAL "
                                         "(it is NOT any cWheel vtable)"),
    (0x004d0aff, 0x005369BC, 0x0067B6B8, "cRegisterSteamPoint registry table into a GLOBAL"),
    (0x004bd2ac, 0x0053632C, 0x0067A318, "cParticleManager singleton vptr into a GLOBAL"),
)
# 0x005337a0 is named as "the primary vtable" in include/WeaponIcespikes.h:3 and is
# referenced by NO store anywhere in .text. A checker that trusts it measures nothing.
WITNESS_UNATTESTED = (0x005337A0,)


def attestation_rows(attestor):
    """(rows, all_ok) -- the sweep's positive and negative controls."""
    rows = []
    ok = True
    by_site = {s["site"]: s for s in attestor.stores}
    for site, val, off, _g, label in WITNESS_STORES:
        got = by_site.get(site)
        hit = bool(got and got["value"] == val and got["off"] == off)
        ok = ok and hit
        rows.append((hit, "store 0x%08x -> 0x%08x @+0x%x  %s" % (site, val, off, label)))
    by_site_g = {s["site"]: s for s in attestor.stores}
    for site, val, glob, label in WITNESS_GLOBALS:
        got = by_site_g.get(site)
        hit = bool(got and got["value"] == val and got["global"] == glob)
        ok = ok and hit
        rows.append((hit, "store 0x%08x -> 0x%08x into [0x%08x]  %s"
                     % (site, val, glob, label)))
    for val in WITNESS_UNATTESTED:
        n = len(attestor.stores_of(val))
        rows.append((n == 0, "negative control: 0x%08x has %d attesting stores (must be 0)"
                     % (val, n)))
        ok = ok and n == 0
    return rows, ok


def mirror_census(attestor):
    """MEASURED, per secondary table: do its slots 11/12 mirror the primary's 8/9?
    Never assumed -- some families mirror exactly, some hold an adjustor thunk for the
    primary entry, some are simply different slots. Returns (rows, summary dict)."""
    rows = []
    tally = {"SAME": 0, "THUNK": 0, "DIFFER": 0, "SHORT": 0}
    secondaries = sorted({s["value"] for s in attestor.stores
                          if s["off"] == 0x58 and not s["indexed"]})
    for sec in secondaries:
        if not attestor.shape_ok(sec):
            continue
        pri = set()
        for s in attestor.stores_of(sec):
            if s["fn"] is None:
                continue
            for s2 in attestor.stores:
                if s2["fn"] == s["fn"] and s2["off"] == 0 and not s2["indexed"]:
                    pri.add(s2["value"])
        if len(pri) != 1:
            rows.append((sec, None, "no single primary stored by the same function "
                         "(candidates: %d)" % len(pri), "", "", "", ""))
            continue
        p = pri.pop()
        n_s, _ = table_geometry(attestor.reader, sec)
        n_p, _ = table_geometry(attestor.reader, p)
        if max(11, 12) >= n_s or max(8, 9) >= n_p:
            tally["SHORT"] += 1
            rows.append((sec, p, "table too short to index 11/12 vs 8/9", "", "", "", ""))
            continue
        out = []
        for s_slot, p_slot in ((11, 8), (12, 9)):
            sv = attestor.reader.dword(sec + 4 * s_slot)
            pv = attestor.reader.dword(p + 4 * p_slot)
            if sv == pv:
                kind = "SAME"
            elif attestor.entry_match(sv, pv)[0] in ("via-jmp-thunk",
                                                     "via-adjustor-thunk"):
                kind = "THUNK"
            else:
                kind = "DIFFER"
            tally[kind] += 1
            out.append("%d/%d %s: sec=%08x pri=%08x" % (s_slot, p_slot, kind, sv, pv))
        rows.append((sec, p, "; ".join(out), "", "", "", ""))
    return rows, tally


def fmt_claim_results(results):
    order = ["FAIL", "UNREADABLE", "GAP", "SKIP", "PASS"]

    def rank(cr):
        v = cr[1]["verdict"]
        for i, k in enumerate(order):
            if v.startswith(k):
                return i
        return len(order)
    return sorted(results, key=lambda cr: (rank(cr), cr[0].file, cr[0].line))


def write_binary(path, text):
    data = text.encode("ascii", "replace")
    d = os.path.dirname(path)
    if d and not os.path.isdir(d):
        os.makedirs(d)
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o644)  # O_BINARY
    with os.fdopen(fd, "wb") as f:  # no newline translation
        f.write(data)


def build_report(reader, results, skips, corpus_lines, corpus_files, controls,
                 attestor=None):
    L = []
    A = L.append
    A("# VTABLE SLOT CLAIM AUDIT -- REPORT ONLY -- 2026-10-20 (secondary-table resolver)")
    A("")
    A("Tool: tools/audit_vtable_slot_claims.py (authored by huygens-ix under")
    A("hk-add-report-only-vtable-slot-claim-audit; resolver rewritten by ohm-ix under")
    A("hk-fix-vtable-slot-checker-secondary-tables after")
    A("docs/evidence/_audit/vtable-slot-fail-adjudication-vtslot1-2026-10-20.md). WIRED")
    A("INTO NO GATE. It modified no header; this file is the only thing it wrote.")
    A("")
    A("What changed: a claim is now measured against EVERY code-attested table of its")
    A("class (primary + every table a ctor/dtor provably stores + header anchors +")
    A("consensus bases), and the report says WHICH table satisfied it and at which object")
    A("offset. A claim that would need a table the code does not attest is a NAMED GAP,")
    A("never a FAIL and never an invented table.")
    A("")
    A("## Measurement side and ABI rule")
    A("")
    A("EVERY finding below was measured on the PC RETAIL side: docs/reference/LR2/LEGO")
    A("Racers 2.exe, image base 0x400000. PC MSVC vtables carry NO header dwords: slot")
    A("N is at table + 4*N and slot 0 is the first entry (witness: dword[0x00532930] is")
    A("the ??_G scalar-deleting thunk 0x00467db0, and the cBrickManager table ENDS at")
    A("+0x54 where the dword 0x40C00000 is the float 6.0f, not a pointer). PS2 __vt")
    A("tables carry TWO header dwords (+8); that rule is NEVER applied to a PC table")
    A("here, and the MUT-HEADER-SWAP selftest mutation proves a +8-on-PC check FAILS")
    A("true claims. PS2-side slot values were NOT re-measured (named gap G-PS2).")
    A("")
    A("## Reader controls (if any line reads FAIL, no number below is trustworthy)")
    A("")
    for label, okc in controls:
        A("- %s: %s" % (label, "PASS" if okc else "FAIL"))
    A("")
    A("## Vtable ATTESTATION (which tables the code installs, and where)")
    A("")
    if attestor is None or not attestor.available:
        A("- ATTESTATION UNAVAILABLE: %s" % (attestor.note if attestor else "not built"))
        A("- every claim in this run is therefore a named GAP, not a verdict.")
    else:
        n_reg = sum(1 for s in attestor.stores if s["reg"])
        n_glb = len(attestor.stores) - n_reg
        A("- resyncing capstone sweep of .text: %d instructions decoded, %d single-byte "
          "resync steps." % (attestor.n_insns, attestor.n_resync))
        A("- vptr stores found: %d (%d into an object slot `[reg+disp]`, %d into a global "
          "`[disp32]`); distinct stored bases: %d; of those %d are table-shaped (a "
          "maximal code-pointer run start with >= %d entries) and are the only values "
          "this tool will measure as a vtable."
          % (len(attestor.stores), n_reg, n_glb,
             len(set(s["value"] for s in attestor.stores)),
             sum(1 for v in set(s["value"] for s in attestor.stores)
                 if attestor.shape_ok(v)), MIN_TABLE_ENTRIES))
        A("- attribution: %s" % attestor.note)
        A("- sweep controls (a MISS here invalidates every verdict below):")
        rows, ok = attestation_rows(attestor)
        for hit, label in rows:
            A("  - [%s] %s" % ("PASS" if hit else "MISS", label))
        A("- sweep controls verdict: %s" % ("PASS" if ok else "FAIL"))
    A("")
    A("## Measured MIRROR census of the secondary (@+0x58) tables")
    A("")
    A("Slots 11/12 of a secondary interface mirror primary 8/9 for SOME families and not")
    A("others, so the mirror is MEASURED per table below and never assumed by the")
    A("resolver. SAME = the same entry address; THUNK = the secondary holds the")
    A("`sub ecx,0x58; jmp <primary entry>` MI adjustor for it; DIFFER = unrelated.")
    A("")
    if attestor is not None and attestor.available:
        mrows, mtally = mirror_census(attestor)
        for sec, pri, note, _a, _b, _c, _d in mrows:
            if pri is None:
                A("- sec 0x%08x: %s" % (sec, note))
            else:
                A("- sec 0x%08x vs pri 0x%08x [%s]: %s"
                  % (sec, pri, ",".join(attestor.classes_of(sec)) or "class unnamed",
                     note))
        A("- census tally: %s" % ", ".join("%s=%d" % kv for kv in sorted(mtally.items())))
    else:
        A("- not measured (no attestation).")
    A("")
    A("## Corpus")
    A("")
    A("- slot-asserting lines (pattern 'vtable slot | vtable index | slot <N>', any")
    A("  case): %d lines across %d files -- the dispatched 713/114 corpus." % (corpus_lines, corpus_files))
    verdicts = {}
    for c, r in results:
        verdicts[r["verdict"]] = verdicts.get(r["verdict"], 0) + 1
    A("- PAIRED claims checked (exactly one slot token + exactly one .text address on")
    A("  the line): %d" % len(results))
    A("- skipped lines by class:")
    sk = {}
    for f, ln, cls, reason, txt in skips:
        sk[reason] = sk.get(reason, 0) + 1
    for reason in sorted(sk):
        A("  - %s: %d" % (reason, sk[reason]))
    A("- verdict histogram:")
    for v in sorted(verdicts):
        A("  - %s: %d" % (v, verdicts[v]))
    A("")
    A("## FAILURES (claims contradicted by the retail image; PC-side reads throughout)")
    A("")
    fails = [cr for cr in fmt_claim_results(results) if cr[1]["verdict"].startswith("FAIL")]
    if not fails:
        A("(none)")
    for c, r in fails:
        A("### %s:%d  [%s]" % (c.file, c.line, c.cls or "file-level comment"))
        A("- claim text: %s" % ascii_safe(c.text))
        A("- asserted: slot %d holds 0x%08x" % (c.slot, c.addr))
        A("- EVERY attested table of this class was measured (n=%d):"
          % r.get("n_candidates", 0))
        for t, tr in r.get("per_table", []):
            A("    0x%08x [%s] slot %d = 0x%08x  (%d entries, stored by %s at %s)  <- %s"
              % (t, tr["role"], c.slot, tr.get("raw", 0), tr.get("table_len", 0),
                 ",".join(tr.get("owner_classes") or []) or "class unattributed",
                 ", ".join("0x%08x" % s for s in (tr.get("attesting_sites") or [])) or "-",
                 ascii_safe("; ".join(tr["why"]))[:150]))
        if not (r.get("addr_data_hits") or []):
            A("- the asserted address occurs as a dword NOWHERE in backed .rdata/.data: "
              "no retail vtable entry holds it at any slot, so the slot word may be prose "
              "or the address may be a direct-called member -- stated, not assumed.")
        A("- reported against 0x%08x (resolution basis: %s)"
          % (r.get("table", 0), r.get("basis")))
        if r.get("entry_va"):
            A("- retail dword[0x%08x + 4*%d] = dword[0x%08x] = 0x%08x"
              % (r["table"], c.slot, r["entry_va"], r["raw"]))
        tl = r.get("table_len")
        if tl is not None:
            A("- measured table contents (slot index: retail dword at table + 4*i):")
            show = max(c.slot + 2, 8)
            for i in range(min(tl, show)):
                A("    %d: 0x%08x" % (i, r["entries"][i]))
            try:
                beyond_val = reader.dword(r["table"] + 4 * tl)
                A("    %d: 0x%08x  <-- first NON-code entry (table-end basis, "
                  "pointer-run geometry)" % (tl, beyond_val))
            except ValueError:
                A("    (table end +%02x unreadable)" % (4 * tl))
        A("- retail occurrences (unaligned dword scan of all %d file bytes): asserted "
          "address 0x%08x appears %d time(s); measured entry 0x%08x appears %d time(s)."
          % (len(reader.blob), c.addr, r.get("addr_image_count", -1),
             r.get("raw", 0), r.get("measured_image_count", -1)))
        hits = r.get("addr_data_hits") or []
        if hits:
            hs = []
            observed_slot = None
            for h in hits[:8]:
                rb = run_base(reader, h)
                if rb is not None:
                    slot_here = (h - rb) // 4
                    hs.append("0x%08x = slot %d of code-pointer run at 0x%08x%s"
                              % (h, slot_here, rb,
                                 " [slot MATCHES the claim]" if slot_here == c.slot
                                 else ""))
                    if slot_here == c.slot:
                        observed_slot = rb
                else:
                    hs.append("0x%08x (not in a table-shaped run)" % h)
            if len(hits) > 8:
                hs.append("(+%d more)" % (len(hits) - 8))
            A("- the asserted address sits as a dword in backed .rdata/.data at: %s"
              % "; ".join(hs))
            if observed_slot is not None:
                att = (attestor is not None and attestor.available
                       and attestor.is_attested(observed_slot))
                A("- OBSERVED-ELSEWHERE: the asserted address IS retail dword[0x%08x + "
                  "4*%d], i.e. slot %d of the code-pointer run at 0x%08x -- %s"
                  % (observed_slot, c.slot, c.slot, observed_slot,
                     "code installs that address as a vptr, so the claim is true of a "
                     "table belonging to another class (%s); that is a named GAP, not a "
                     "verdict against this class"
                     % ",".join(attestor.classes_of(observed_slot)) if att else
                     "NO code store installs that address as a vptr anywhere in .text, so "
                     "it is an UNATTESTED table: named here as a lead for an evidence run, "
                     "never measured against, never invented into a PASS"))
        else:
            A("- the asserted address sits as a dword NOWHERE in backed .rdata/.data: "
              "no retail vtable entry holds it directly (a rel32 call encoding does "
              "not count as an entry).")
        own = r.get("owner_classes") or []
        if len(own) > 2:
            A("- SHARED-BASE WARNING: the table this is reported against is installed by "
              "functions of %d classes (%s), so it is a folded or shared table, not one "
              "class's private vtable. The FAIL is carried by the class's OWN tables too "
              "(see the list above); this base alone would not be enough to fail it."
              % (len(own), ", ".join(own)))
        for b, ccls, role in (r.get("cross_context") or [])[:6]:
            A("- CONTEXT ONLY: the asserted value IS retail dword[0x%08x + 4*%d], slot %d "
              "of the code-attested table 0x%08x (%s, %s) -- a class this claim's comment "
              "block does NOT name, so it does NOT excuse the claim. Re-scoping the comment "
              "to that class would be evidence work, not a slot fix."
              % (b, c.slot, c.slot, b, ", ".join(ccls) or "class unnamed", role))
        if r.get("caveat"):
            A("- RESOLVER CAVEAT: %s" % r["caveat"])
        if c.in_ps2_paren:
            A("- NOTE: the slot token sits inside a '(PS2 ...)' parenthetical; the PC "
              "table was measured anyway (PC wins for the PC deliverable).")
        if c.offset_hint is not None:
            note = "CONSISTENT" if c.offset_hint == 4 * c.slot else "INTERNAL MISMATCH"
            extra = ""
            if c.offset_hint == 4 * c.slot + 8:
                extra = " (+8 is the PS2 __vt header rule)"
            A("- line carries a byte-offset hint +0x%02x; PC rule puts slot %d at "
              "+0x%02x -- %s%s" % (c.offset_hint, c.slot, 4 * c.slot, note, extra))
        A("")
    A("## PASS (an attested table of the claim's class holds the asserted address at the")
    A("claimed slot; the table, its OBJECT OFFSET and the storing site are named)")
    A("")
    for c, r in fmt_claim_results(results):
        if r["verdict"].startswith("PASS"):
            extra = ""
            if r.get("match") == "via-jmp-thunk":
                extra = " via 1-hop jmp thunk 0x%08x" % r.get("raw", 0)
            elif r.get("match") == "via-adjustor-thunk":
                extra = (" via %d-hop MI this-adjustor thunk 0x%08x (ecx%+d) -- the slot "
                         "holds the thunk FOR this body, which is how MSVC puts one "
                         "virtual on a second interface"
                         % (r.get("hops", 1), r.get("raw", 0), r.get("adjust", 0)))
            A("- %s:%d %s slot %d -> 0x%08x at table 0x%08x [%s]%s%s"
              % (c.file, c.line, c.cls or "-", c.slot, c.addr, r.get("table", 0),
                 r.get("role", ""), r.get("basis"), extra))
    A("")
    A("## GAPS AND SKIPS (named, not guessed)")
    A("")
    A("- G-PS2: PS2-side slot values were NOT measured (SLES_504.43 __vt tables with")
    A("  their two header dwords were out of scope for this report-only run). Every")
    A("  finding above is PC-side.")
    gaps = {}
    for c, r in results:
        v = r["verdict"]
        if v.startswith("GAP") or v.startswith("SKIP") or v == "UNREADABLE":
            gaps.setdefault(v, []).append((c, r))
    for v in sorted(gaps):
        A("- %s: %d claim(s)" % (v, len(gaps[v])))
        for c, r in gaps[v][:25]:
            A("    %s:%d %s slot %d 0x%08x  %s" % (c.file, c.line, c.cls or "-",
              c.slot, c.addr, ascii_safe(str(r.get("detail", "")))))
        if len(gaps[v]) > 25:
            A("    ... %d more" % (len(gaps[v]) - 25))
    A("- G-UNPAIRED: slot words with no code address on the same line are skipped by")
    A("  class (see histogram) and NOT adjudicated: many are PS2-only prose ('PS2 slot")
    A("  = PC + 8') or multi-slot prose where pairing invites misattribution. The")
    A("  per-reason counts above are the honest denominator.")
    A("- G-MULTI-CLAIM-LINE: a line with 2+ slot tokens or 2+ code addresses is never")
    A("  paired down to one claim by guessing (SKIP-AMBIG-* above).")
    A("- G-SECONDARY-TABLE (CLOSED by the resolver rewrite): every table the code attests")
    A("  for the class is measured, so a claim about the this+0x58 secondary no longer")
    A("  fails against a primary-only measurement. The mirror between secondary 11/12 and")
    A("  primary 8/9 is MEASURED per table in the census section above, never assumed.")
    A("- G-UNATTESTED-TABLE: a claim whose truth requires a table no code store installs")
    A("  (an interior entry, a .data self-pointer, or an address no `mov [reg+disp],imm32`")
    A("  ever wrote) is GAP-NO-ATTESTED-TABLE. Naming such a base is a lead for an")
    A("  evidence run; this tool will not measure a claim against an unattested table.")
    A("- G-CROSS-CLASS: GAP-CROSS-CLASS-ATTESTED means the claim holds in a table the code")
    A("  attributes to a DIFFERENT class than the one the claim's line sits in. The tool")
    A("  cannot tell whether the comment means its own class or is prose about the other,")
    A("  so it neither passes nor fails: adjudicating WHICH class a comment means is")
    A("  evidence work, not this tool's call.")
    A("- G-INTERIOR-ANCHOR: where a claim line writes a slot ENTRY address where a table")
    A("  BASE is meant (include/Explosion.h:214, include/MechAI.h:19-20, include/Snow.h:48,")
    A("  include/WeaponIcespikes.h:3 per the adjudication packet), the slot claim is now")
    A("  measured against the attested base that contains the printed address. The slot")
    A("  verdict is then correct while the printed base is still wrong -- the printed base")
    A("  is a header-correction question already filed separately, not a slot FAIL.")
    A("")
    A("## Acceptance witness")
    A("")
    ab = [cr for cr in results if cr[0].file.endswith("include/BrickBuilder.h")
          and cr[0].line == 136]
    if ab:
        c, r = ab[0]
        A("- include/BrickBuilder.h:136 asserted slot 6 = 0x00401490. The table resolved")
        A("  to 0x%08x (%s); retail dword[0x%08x] = 0x%08x. VERDICT: %s."
          % (r.get("table", 0), r.get("basis"), r.get("entry_va", 0),
             r.get("raw", 0), r["verdict"]))
    else:
        A("- WARNING: include/BrickBuilder.h:136 did NOT produce a paired claim.")
    A("")
    return "\n".join(L) + "\n"

# ---------------------------------------------------------------- selftest

def selftest(reader):
    """Named mutations. PASS requires EVERY case to behave as stated. A checker that
    passes everything is worthless here: each MUT-* case must FAIL as named.

    The three named classes this rewrite is required to prove are MUT-SECONDARY-PASS (a
    true claim about a this+0x58 SECONDARY table must PASS), MUT-NO-ATTESTED-TABLE-STILL-
    FAIL (a claim no attested table satisfies must still FAIL) and MUT-UNATTESTED-TABLE-
    GAP (a claim that would need a table the code never installs must become GAP, never a
    FAIL and never an invented table). MUT-CROSS-CLASS-GAP, MUT-ADJUSTOR-THUNK-PASS,
    MUT-PRIMARY-NOT-SECONDARY, MUT-SLOT-RANGE-SKIP and MUT-QUALIFIED-OTHER-CLASS-SKIP
    cover the rest of the resolver. The five ORIGINAL mutations (WRONG-SLOT, WRONG-TABLE,
    HEADER-SWAP, BEYOND-END, NEGATIVE-ADDR) are kept verbatim and run on the single-table
    verify_claim path, so the resolver rewrite cannot weaken them by construction."""
    T = 0x00532930  # cBrickManager retail vtable (R3-consensus-proven base)
    cases = []

    def check(name, got, want_prefix, extra_ok=True):
        ok = str(got).startswith(want_prefix) and extra_ok
        cases.append((name, ok, got))

    check("CONTROL-TRUE-SLOT0 (??_G thunk at +0x00, no header dword)",
          verify_claim(reader, T, 0, 0x00467DB0)["verdict"], "PASS")
    check("CONTROL-TRUE-SLOT4", verify_claim(reader, T, 4, 0x004011B0)["verdict"], "PASS")
    check("CONTROL-TRUE-SLOT7", verify_claim(reader, T, 7, 0x00401420)["verdict"], "PASS")
    m1 = verify_claim(reader, T, 6, 0x004011B0)  # true slot-4 address, WRONG slot number
    check("MUT-WRONG-SLOT (slot 4's address asserted at slot 6 must FAIL)",
          m1["verdict"], "FAIL")
    m2 = verify_claim(reader, T + 4, 0, 0x00467DB0)  # true claim, table shifted +4
    check("MUT-WRONG-TABLE (true slot-0 claim on table+4 must FAIL)",
          m2["verdict"], "FAIL")
    m3a = verify_claim(reader, T, 4, 0x004011B0, convention="ps2")  # +8 rule on PC table
    m3b = verify_claim(reader, T, 4, 0x004011B0, convention="pc")
    check("MUT-HEADER-SWAP (PS2 +8 rule must FAIL a true PC claim, PC rule PASSes)",
          m3a["verdict"], "FAIL", extra_ok=(m3b["verdict"] == "PASS"))
    m4 = verify_claim(reader, T, 21, 0x00401490)  # +0x54 is the float 6.0f: beyond end
    check("MUT-BEYOND-END (slot 21 lands on float 0x40C00000, must FAIL)",
          m4["verdict"], "FAIL", extra_ok=(m4.get("raw") == 0x40C00000))
    m5 = verify_claim(reader, T, 0, 0x00DEADBEE)  # negative-control address
    check("MUT-NEGATIVE-ADDR (0x00deadbe must never PASS)",
          m5["verdict"], "FAIL")
    # ---- the ATTESTATION layer must be live, and provably live --------------
    att = Attestor(reader).build()
    if not att.available:
        cases.append(("CONTROL-ATTESTOR-BUILD (capstone sweep available)", False,
                      "attestation unavailable: %s -- the secondary-table mutations "
                      "cannot be exercised, so selftest FAILS instead of skipping them"
                      % att.note))
        srows, sok = [], False
    else:
        srows, sok = attestation_rows(att)
    print("ATTESTATION: %s (%d insns decoded, %d resync steps, %d vptr stores, %d "
          "distinct bases; %s)" % ("AVAILABLE" if att.available else "UNAVAILABLE",
                                   att.n_insns, att.n_resync, len(att.stores),
                                   len(set(s["value"] for s in att.stores)), att.note))
    for hit, label in srows:
        print("  [%s] %s" % ("PASS" if hit else "MISS", label))
    check("CONTROL-ATTESTATION-SWEEP (10 vptr-store + 3 global-store witnesses found; "
          "the unattested 0x005337a0 has 0 stores)",
          "PASS" if sok else "FAIL", "PASS")
    check("CONTROL-SWEEP-DEPTH (the sweep must really decode .text, not bail out)",
          "PASS" if att.n_insns > 300000 else "FAIL", "PASS",
          extra_ok=(len(att.stores) >= 600 and att.n_resync < 1000))

    resolved = {}

    def pipeline(rel):
        if rel not in resolved:
            cl, anc, sk = parse_header(os.path.join(INCLUDE_DIR, rel), reader)
            resolved[rel] = (resolve_and_verify(reader, cl, anc, att), sk)
        return resolved[rel]

    def one(rel, line, slot=None):
        res, _sk = pipeline(rel)
        hits = [r for c, r in res if c.line == line and (slot is None or c.slot == slot)]
        return hits[0] if len(hits) == 1 else {"verdict": "NOT-RESOLVED(%d)" % len(hits)}

    def skipped(rel, line):
        _res, sk = pipeline(rel)
        return [s[3] for s in sk if s[1] == line]

    # end-to-end: the real header claim must come out FAIL through the real pipeline
    acc = one("BrickBuilder.h", 136, 6)
    cases.append(("ACCEPTANCE BrickBuilder.h:136 FAILs vs table 0x00532930 measured "
                  "0x00403900",
                  (acc["verdict"].startswith("FAIL") and acc.get("table") == T
                   and acc.get("raw") == 0x00403900), acc["verdict"]))

    # ---- the three named mutation classes of this rewrite -------------------
    s1 = one("LegoWheel.h", 17, 11)
    check("MUT-SECONDARY-PASS (LegoWheel.h:17 slot 11 is true of the SECONDARY table "
          "0x00531a38 that the ctor stores at [esi+0x58]; must PASS and name that table)",
          s1["verdict"], "PASS",
          extra_ok=(s1.get("satisfied_by") == 0x00531A38 and s1.get("role") == "this+0x58"))
    s2 = one("Wheel.h", 45, 11)
    check("MUT-SECONDARY-PASS-WHEEL (Wheel.h:45 slot 11 -> secondary 0x00536814 @+0x58, "
          "NOT the registry table 0x005368bc the pre-fix anchor used)",
          s2["verdict"], "PASS", extra_ok=(s2.get("satisfied_by") == 0x00536814))
    s3 = one("WeaponBloodhound.h", 42, 7)
    check("MUT-PRIMARY-NOT-SECONDARY (WeaponBloodhound.h:42 is true of the PRIMARY "
          "0x005335e0; the resolver must not grab a +0x58 table just to win)",
          s3["verdict"], "PASS",
          extra_ok=(s3.get("satisfied_by") == 0x005335E0 and s3.get("role") == "this+0x0"))
    s4 = one("BonusGamePickups.h", 101, 11)
    check("MUT-ADJUSTOR-THUNK-PASS (secondary slot 11 holds `sub ecx,0x58; jmp 0x004961b0` "
          "at 0x004964b0: the thunk FOR the asserted body, so PASS-VIA-ADJUSTOR-THUNK)",
          s4["verdict"], "PASS-VIA-ADJUSTOR-THUNK",
          extra_ok=(s4.get("satisfied_by") == 0x00534490 and s4.get("adjust") == 0x58))

    f1, f2 = one("Particles.h", 49, 2), one("WeaponsManager.h", 53, 5)
    check("MUT-NO-ATTESTED-TABLE-STILL-FAIL (Particles.h:49 slot 2 and WeaponsManager.h:53 "
          "slot 5 are contradicted by the class's OWN attested tables: they must stay FAIL)",
          f1["verdict"], "FAIL", extra_ok=f2["verdict"].startswith("FAIL"))
    f3, f4, f5 = (one("BrickBuilder.h", 136, 6), one("Secondaries.h", 36, 16),
                  one("Explosion.h", 171, 5))
    check("MUT-PILE-A-STILL-FAIL (BrickBuilder.h:136 / Secondaries.h:36 / Explosion.h:171 "
          "stay FAIL: finding SOME other table that happens to hold the value may not "
          "rescue a wrong slot number)",
          f3["verdict"], "FAIL",
          extra_ok=(f4["verdict"].startswith("FAIL")
                    and f5["verdict"].startswith("FAIL")))

    g1 = one("Textures.h", 43, 4)
    check("MUT-UNATTESTED-TABLE-GAP (Textures.h:43: cTexture has no header anchor, no "
          "store by a function of that class and no consensus base, so the table the claim "
          "needs cannot be attested: GAP, never FAIL, never an invented table)",
          g1["verdict"], "GAP-NO-ATTESTED-TABLE")
    g2 = one("Car.h", 41, 16)
    check("MUT-CROSS-CLASS-GAP (Car.h:41 slot 16 is prose about sibling vtables; an "
          "attested table of ANOTHER class holds the value at that slot, so it is a named "
          "GAP and this tool does not call the comment wrong)",
          g2["verdict"], "GAP-CROSS-CLASS-ATTESTED",
          extra_ok=("cWheel" in (g2.get("named") or [])))
    x1 = one("Object.h", 125, 19)
    check("MUT-CROSS-CLASS-NEEDS-A-NAME (Object.h:125: cObject's own ctor-stored table "
          "0x00535240 holds 0x00403930 at slot 19, not the asserted 0x00403920; the value "
          "does sit at slot 19 of another class's attested table, but that class is NOT "
          "named in the block, so a coincidence may not excuse a contradiction)",
          x1["verdict"], "FAIL",
          extra_ok=(x1.get("table") == 0x00535240 and x1.get("raw") == 0x00403930
                    and bool(x1.get("cross_context"))))

    check("MUT-SLOT-RANGE-SKIP (MobilePhysics.h:186 'slot 11/12' names a PAIR in prose; "
          "pairing it with the tail-jmp target on the line would invent a claim)",
          "PASS" if (skipped("MobilePhysics.h", 186) == ["SKIP-AMBIG-SLOT-RANGE"]
                    and len([1 for c, r in pipeline("MobilePhysics.h")[0]
                             if c.line == 186]) == 0) else "FAIL", "PASS")
    check("MUT-QUALIFIED-OTHER-CLASS-SKIP (BonusGames.h:295 binds its address to "
          "cSkeleton::SetExternalForce, not the enclosing class, so the slot word cannot "
          "be a claim about that class)",
          "PASS" if (skipped("BonusGames.h", 295)
                     == ["SKIP-ADDR-QUALIFIED-OTHER-CLASS"]
                     and len([1 for c, r in pipeline("BonusGames.h")[0]
                              if c.line == 295]) == 0) else "FAIL", "PASS")

    i1 = one("Explosion.h", 214, 2)
    check("MUT-INTERIOR-ANCHOR (Explosion.h:214 prints the slot-2 ENTRY 0x00532ea0 where a "
          "base is meant; it must be measured against the attested table 0x00532e98 that "
          "contains it, and the report must say so)", i1["verdict"], "PASS",
          extra_ok=(i1.get("satisfied_by") == 0x00532E98
                    and "INTERIOR-ANCHOR" in str(i1.get("basis", ""))))

    check("CONTROL-NEGATIVE-UNATTESTED-TABLE (0x005337a0, named a 'primary vtable' in "
          "WeaponIcespikes.h:3, is installed by NO store in .text: attesting it would be "
          "inventing a table)",
          "PASS" if len(att.stores_of(0x005337A0)) == 0 else "FAIL", "PASS")
    allok = all(o for _, o, _ in cases)
    for name, o, v in cases:
        print("%-72s %s  (%s)" % (name, "ok" if o else "FAILED", v))
    print("SELFTEST:", "PASS" if allok else "FAIL")
    return 0 if allok else 1


def main():
    ap = argparse.ArgumentParser(
        description="REPORT-ONLY audit of vtable slot claims in include/*.h "
                    "(wired into no gate).")
    ap.add_argument("--exe", default=RETAIL)
    ap.add_argument("--include", default=INCLUDE_DIR)
    ap.add_argument("--report", default=None, help="write the findings report here")
    ap.add_argument("--report-default", action="store_true",
                    help="write the report to docs/evidence/_audit/"
                         "vtable-slot-claim-audit-2026-10-20.md")
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--verbose-skips", action="store_true")
    args = ap.parse_args()

    reader = PeReader(args.exe)
    ok, controls = reader.controls()
    print("CONTROLS:", "PASS" if ok else "FAIL")
    for label, okc in controls:
        print("  [%s] %s" % ("PASS" if okc else "FAIL", label))
    if not ok:
        print("READER BROKEN: reader controls failed; nothing from this tool is "
              "trustworthy.")
        return 2
    if args.selftest:
        return selftest(reader)

    # ONE attestation sweep for the whole run: it is what makes "a table of this class"
    # a measured fact instead of a comment. If it is unavailable every claim becomes a
    # named GAP; the tool never falls back to a byte-pattern scan and never invents a base.
    attestor = Attestor(reader).build()
    print("ATTESTATION: %s" % ("AVAILABLE" if attestor.available else "UNAVAILABLE"))
    if attestor.available:
        print("  %d insns decoded (%d resync steps), %d vptr stores, %d distinct bases, "
              "%s" % (attestor.n_insns, attestor.n_resync, len(attestor.stores),
                      len(set(s["value"] for s in attestor.stores)), attestor.note))
        srows, sok = attestation_rows(attestor)
        for hit, label in srows:
            print("  [%s] %s" % ("PASS" if hit else "MISS", label))
        print("  SWEEP CONTROLS: %s" % ("PASS" if sok else "FAIL"))
    else:
        print("  %s" % attestor.note)

    all_results, all_skips = [], []
    corpus_lines = corpus_files = 0
    files = sorted(glob.glob(os.path.join(args.include, "**", "*.h"), recursive=True))
    for f in files:
        claims, anchors, skips = parse_header(f, reader)
        raw = open(f, "rb").read().decode("utf-8", "replace")
        n = sum(1 for line in raw.split("\n") if CORPUS_RE.search(line))
        if n:
            corpus_lines += n
            corpus_files += 1
        all_results.extend(resolve_and_verify(reader, claims, anchors, attestor))
        all_skips.extend(skips)

    rep = build_report(reader, all_results, all_skips, corpus_lines, corpus_files,
                       controls, attestor)
    out = args.report or (DEFAULT_REPORT if args.report_default else None)
    if out:
        write_binary(out, rep)
        print("REPORT WRITTEN: %s (%d bytes)" % (out, os.path.getsize(out)))
    else:
        print(rep)
    if args.verbose_skips:
        for s in all_skips:
            print("SKIP %s:%d %s %s" % (s[0], s[1], s[3], ascii_safe(s[4])[:110]))
    hist = {}
    for _, r in all_results:
        hist[r["verdict"]] = hist.get(r["verdict"], 0) + 1
    fails = sum(v for k, v in hist.items() if k.startswith("FAIL"))
    print("VERDICT HISTOGRAM (PC side; slot N at table + 4*N, no header dword):")
    for k in sorted(hist):
        print("  %-32s %d" % (k, hist[k]))
    sk = {}
    for f, ln, cls, reason, txt in all_skips:
        sk[reason] = sk.get(reason, 0) + 1
    print("SKIP HISTOGRAM:")
    for k in sorted(sk):
        print("  %-32s %d" % (k, sk[k]))
    print("CLAIMS CHECKED: %d   FAIL: %d" % (len(all_results), fails))
    if attestor.available and not attestation_rows(attestor)[1]:
        print("ATTESTATION CONTROLS FAILED: the sweep missed a witness store, so no "
              "verdict above is trustworthy. Reporting rc=2 (tool broken).")
        return 2
    return 0



if __name__ == "__main__":
    sys.exit(main())
