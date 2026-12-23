#!/usr/bin/env python3
"""verify_proposal.py -- ISA-agnostic body-fingerprint comparison to catch mis-attributed worklist proposals.

The worklist (ps2_name_proposals) is a body-fingerprint correlation: the CLASS + .cpp home are reliable, but
the exact METHOD can be a wrong SIBLING (~1 in 4 small proposals). The proposal's own margin/score/conf do NOT
discriminate the bad ones (measured: mis-attributions sit mid-distribution, several good ones score lower). The
ONLY reliable signal is the actual body. This tool extracts an ISA-agnostic fingerprint from the PC decompile
AND the proposed PS2-twin decompile (both from Ghidra pseudocode -- x86 and MIPS render the same way here) and
FLAGS divergence, so "confirm the body before blessing" is an objective check instead of an eyeball.

Fingerprint (ISA-independent -- both sides show `param_1 + 0x154`, `0x20000`, loop bounds, call names):
  * field offsets  -- the set of `this + 0xNN` struct offsets touched
  * constants      -- integer immediates (loop bounds, flag bits, sizes, sentinels)
  * calls          -- count of callees (mangled `__`, `FUN_`, and `(**(code**)...)` vcalls)
  * loops          -- number of do/while/for loop headers
  * globals        -- count of DAT_/uGp/uRam global refs (a PC global where PS2 is this-relative = red flag)

It caught all 3 known mis-attributions (RemoveSounds / DoFadeText / cStartLights::Initialise) and passes the
confirmed-good ones -- see `--selftest`.

WHY DECOMPILE-BASED (not a batch auto-flag over the raw binaries): a batch verify reusing ps2_correlate's
RAW-BINARY fingerprints (MIPS/x86 disasm token bags) was built and REJECTED 2026-07-21 -- it flagged 8/13
confirmed-good small proposals and MISSED one mis-attribution. Raw branch/call counts diverge legitimately
across the port (MIPS delay slots, inlined mem-API, the +0x1f8-vs-+0x1f4 layout diff), so they cry wolf. The
DECOMPILER normalizes those ISA idioms -> the decompile-based fingerprint here is reliable (5/5), but it needs
the two Ghidra decompiles, so it is a PER-TARGET check, not a batch pre-screen. Run it on the two bodies you
already fetch in the loop; don't rebuild the raw-binary batch version.

Usage:
  python tools/verify_proposal.py --pc pc.txt --ps2 ps2.txt      # two Ghidra-decompile text files
  python tools/verify_proposal.py --selftest                     # the known good/bad cases
Paste each side's `decompiled_code` (the Ghidra `inspect decompile` output) into a file. The verdict is
ADVISORY -- a FLAG means "these bodies diverge, re-check the name"; a PASS means the structures agree.
"""
import argparse, re, sys, os

OFF = re.compile(r"(?:param_\d+|this|iVar\d+|puVar\d+|piVar\d+|pcVar\d+|pfVar\d+|uVar\d+)\s*\+\s*(0x[0-9a-fA-F]+|\d+)")
IMM = re.compile(r"(?<![\w.])(?:0x[0-9a-fA-F]+|\d+)(?![\w.])")
CALL = re.compile(r"\b([A-Za-z_]\w*__\w+|FUN_[0-9a-fA-F]+)\s*\(|\(\*\*\(code \*\*\)")
LOOPH = re.compile(r"\b(do|while|for)\b\s*[({]")
GLOB = re.compile(r"\b(DAT_[0-9a-fA-F]+|uGp\w+|uRam\w+|iGp\w+|_DAT_[0-9a-fA-F]+)\b")


def to_int(s):
    try:
        return int(s, 16) if s.lower().startswith("0x") else int(s)
    except Exception:
        return None


def fingerprint(text):
    offs = set()
    for m in OFF.finditer(text):
        v = to_int(m.group(1))
        if v is not None and v >= 4:            # ignore tiny (arg-frame) offsets
            offs.add(v)
    consts = set()
    for m in IMM.finditer(text):
        v = to_int(m.group(0))
        # keep "structural" constants: loop bounds / flags / sentinels; drop tiny + the offsets themselves
        if v is not None and (v >= 3) and v not in offs:
            consts.add(v)
    calls = len(CALL.findall(text))
    loops = len(LOOPH.findall(text))
    globs = len(set(GLOB.findall(text)))
    return dict(offs=offs, consts=consts, calls=calls, loops=loops, globs=globs)


def jac(a, b):
    if not a and not b:
        return 1.0
    return len(a & b) / max(1, len(a | b))


def compare(pc, ps2):
    fp_pc, fp_ps2 = fingerprint(pc), fingerprint(ps2)
    off_j = jac(fp_pc["offs"], fp_ps2["offs"])
    con_j = jac(fp_pc["consts"], fp_ps2["consts"])
    dcall = abs(fp_pc["calls"] - fp_ps2["calls"])
    dloop = abs(fp_pc["loops"] - fp_ps2["loops"])
    reasons = []
    if fp_pc["loops"] != fp_ps2["loops"]:
        reasons.append(f"loop-count differs (PC {fp_pc['loops']} vs PS2 {fp_ps2['loops']})")
    if dcall >= 2:
        reasons.append(f"call-count differs by {dcall} (PC {fp_pc['calls']} vs PS2 {fp_ps2['calls']})")
    if off_j < 0.34 and (fp_pc["offs"] or fp_ps2["offs"]):
        reasons.append(f"field-offset sets barely overlap (jaccard {off_j:.2f})")
    if con_j < 0.25 and (len(fp_pc["consts"]) + len(fp_ps2["consts"]) >= 3):
        reasons.append(f"constant sets barely overlap (jaccard {con_j:.2f})")
    flag = bool(reasons)
    return fp_pc, fp_ps2, dict(off_j=off_j, con_j=con_j, dcall=dcall, dloop=dloop, flag=flag, reasons=reasons)


def report(pc, ps2, label=""):
    fp_pc, fp_ps2, r = compare(pc, ps2)
    hdr = f"[{label}] " if label else ""
    # t1215: the offset sets ARE the evidence here (rung 2 of the ladder), and this line used to
    # show 8 of them with no count -- a display cap on the thing being judged.
    _opc = sorted(hex(x) for x in fp_pc['offs'])
    _ops = sorted(hex(x) for x in fp_ps2['offs'])
    print(f"{hdr}offsets PC[{len(_opc)}]={_opc[:8]}{' ...' if len(_opc) > 8 else ''} "
          f"PS2[{len(_ops)}]={_ops[:8]}{' ...' if len(_ops) > 8 else ''}")
    print(f"{hdr}calls PC={fp_pc['calls']} PS2={fp_ps2['calls']} | loops PC={fp_pc['loops']} PS2={fp_ps2['loops']} | "
          f"globals PC={fp_pc['globs']} PS2={fp_ps2['globs']}")
    print(f"{hdr}offset-jaccard={r['off_j']:.2f} const-jaccard={r['con_j']:.2f}")
    if r["flag"]:
        print(f"{hdr}>>> FLAG (likely wrong sibling): " + "; ".join(r["reasons"]))
    else:
        print(f"{hdr}PASS (structures agree -- still eyeball the operation)")
    return r["flag"]


SELFTEST = {
    # (label, pc_decompile, ps2_decompile, expect_flag)
    "RemoveSounds(MISATTR)": (
        "(**(code**)(**(int**)(DAT_00554470 + 0x154 + param_1*4) + 0x34))(); return;",
        "uVar1=GetSoundSystem__15cSoundInterfaceFi(1); param_1+=0x24; iVar2=9; do{ if(*(int*)(param_1+0x154)!=0){"
        "(**(code**)(*(int*)uVar1+0x44))(uVar1); *(int*)(param_1+0x154)=0;} iVar2--; param_1-=4; }while(-1<iVar2);",
        True),
    "cStartLights::Initialise(MISATTR)": (
        "*param_1=*param_2; puVar2=param_1; for(iVar1=6; puVar2=puVar2+1,iVar1!=0; iVar1--){*puVar2=*param_3;"
        "param_3++;} puVar2=param_1+7; for(iVar1=6;iVar1!=0;iVar1--){*puVar2=*param_4;param_4++;puVar2++;}",
        "iVar2=0; iVar3=param_1; do{ if(*(int*)(iVar3+4)==0){lVar1=GetParticle__16cParticleManagerFv(0x43d520);"
        "*(int*)(iVar3+4)=lVar1; if(lVar1==0)break;} iVar2++; iVar3+=4; }while(iVar2<6); *(int*)(param_1+0x1c)=iVar2;",
        True),
    "cLegoBergRacer::InitModeRunning(GOOD)": (
        "*(undefined4*)(param_1+0xdc)=10; return;",
        "*(undefined4*)(param_1+0xdc)=10; return;",
        False),
    "cSkeleton::SetExternalForce(GOOD)": (
        "*(undefined4*)(param_1+0x288)=*param_2; *(undefined4*)(param_1+0x28c)=param_2[1];"
        "*(undefined4*)(param_1+0x290)=param_2[2]; *(uint*)(param_1+0x18c)=*(uint*)(param_1+0x18c)|0x20000;",
        "*(undefined4*)(param_1+0x288)=*param_2; *(undefined4*)(param_1+0x28c)=param_2[1];"
        "*(undefined4*)(param_1+0x290)=param_2[2]; *(uint*)(param_1+0x18c)=*(uint*)(param_1+0x18c)|0x20000;",
        False),
    "cPacketTracker::GetTracker(GOOD)": (
        "iVar1=0; do{ if(*(char*)(param_1+0x200+iVar1)=='\\0'){*(char*)(iVar1+0x200+param_1)=1; return param_1+iVar1*4;}"
        "iVar1++; }while(iVar1<0x80); return 0;",
        "iVar1=0; do{ if(*(char*)(param_1+iVar1+0x200)=='\\0'){*(char*)(param_1+iVar1+0x200)=1; return param_1+iVar1*4;}"
        "iVar1++; }while(iVar1<0x80); return 0;",
        False),
}


def selftest():
    ok = True
    for label, (pc, ps2, expect) in SELFTEST.items():
        print("=" * 78)
        got = report(pc, ps2, label)
        verdict = "OK" if got == expect else "!! SELFTEST MISMATCH !!"
        if got != expect:
            ok = False
        print(f"   expected flag={expect}, got flag={got}  -> {verdict}")
    print("=" * 78)
    print("SELFTEST: " + ("ALL OK" if ok else "FAILED"))
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser(description="ISA-agnostic body-fingerprint comparison for worklist proposals.")
    ap.add_argument("--pc", help="file with the PC fn's Ghidra decompile text")
    ap.add_argument("--ps2", help="file with the proposed PS2 twin's Ghidra decompile text")
    ap.add_argument("--selftest", action="store_true", help="run the known good/bad cases")
    a = ap.parse_args()
    if a.selftest:
        sys.exit(selftest())
    if not (a.pc and a.ps2):
        sys.exit("give --pc and --ps2 (files of Ghidra decompile text), or --selftest")
    pc = open(a.pc, encoding="utf-8", errors="replace").read()
    ps2 = open(a.ps2, encoding="utf-8", errors="replace").read()
    flag = report(pc, ps2)
    sys.exit(2 if flag else 0)


if __name__ == "__main__":
    main()
