#!/usr/bin/env python3
"""User rulings that tools ENFORCE: decisions only the repo owner may change.

Each ruling pins text that must stay in a file. It is checked in three places:
  - audit_no_asm_raw.py (the ratchet: gate, session end, publish) fails with RULING FAIL;
  - publish_all.gate_ok refuses to publish while a ruling is violated;
  - fetch_repos.py never applies an incoming change that would violate a ruling (it keeps the local copy and
    reports `RULING-KEPT`), so a collaborator's revert cannot land in this tree by sync.

A ruling is changed ONLY by the repo owner (Torisutan), never by an agent: if a ruling blocks your work, stop and
ask the owner; do not edit, weaken or route around this file, the files it pins, or the checks that call it.

    python tools/user_rulings.py          # check; exit 1 on a violation
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

RULINGS = [
    {
        "id": "floattoint-asm-helper",
        "date": "06.12.2026, re-confirmed 07.12.2026 (twice, after collaborator reverts)",
        "ruling": "FloatToInt (LR2.MAP FloatToInt__Ff, multidef header inline) keeps its inline-asm body "
                  "`fld f / fistp i`: the PC sites are a bare fld/fistp that no compiler switch reproduces. "
                  "It is the one approved asm exception; calls to it are dev source, not MACRO-ASM. "
                  "Restore, never drop.",
        "pins": {
            "include/FloatToInt.h": ["__asm", "fld   f", "fistp i"],
            "tools/audit_no_asm_raw.py": ["'include/FloatToInt.h':"],
            "tools/demote_asm_raw.py": ["('include/' + f) in A.APPROVED_ASM"],
            "tools/user_rulings.py": ['"id": "floattoint-asm-helper"'],
        },
    },
    {
        "id": "fmemcpy-asm-helper",
        "date": "07.12.2026 (\"do fmemcpy if the evidence points in that direction\")",
        "ruling": "fmemcpy (LR2.MAP fmemcpy__FPvPCvi, multidef header inline in 11 TUs) keeps its inline-asm "
                  "body `shr ecx,2 / jecxz / rep movsd / and ecx,3 / jz / rep movsb`: every PC site is that "
                  "hand-asm copy, which no memcpy spelling reproduces. Second approved asm exception.",
        "pins": {
            "include/FMemcpy.h": ["__asm", "jecxz", "rep   movsd", "rep   movsb"],
            "tools/audit_no_asm_raw.py": ["'include/FMemcpy.h':"],
            "tools/user_rulings.py": ['"id": "fmemcpy-asm-helper"'],
        },
    },
    {
        "id": "fmemset-asm-helper",
        "date": "15.12.2026 (\"fmemset: yes, same rules as fmemcpy\")",
        "ruling": "fmemset (LR2.MAP fmemset__FPvii, multidef header inline) keeps its inline-asm body: byte spread "
                  "over a dword, then `shr ecx,2 / jecxz / rep stosd / and ecx,3 / jz / rep stosb`. Third approved "
                  "asm exception, same rules as fmemcpy. fmemclear has its own ruling below.",
        "pins": {
            "include/FMemset.h": ["__asm", "jecxz", "rep   stosd", "rep   stosb"],
            "tools/audit_no_asm_raw.py": ["'include/FMemset.h':"],
            "tools/user_rulings.py": ['"id": "fmemset-asm-helper"'],
        },
    },
    {
        "id": "fmemclear-asm-helper",
        "date": "17.12.2026 (\"fmemclear approved helper\")",
        "ruling": "fmemclear (LR2.MAP fmemclear__FPvi, multidef header inline) keeps its inline-asm body: "
                  "`mov edx,n / mov eax,0 / mov ecx,edx / mov edi,dst / shr ecx,2 / jecxz / rep stosd / and ecx,3 / "
                  "jz / rep stosb`. Fourth approved asm exception, same rules as fmemcpy/fmemset.",
        "pins": {
            "include/FMemclear.h": ["__asm", "jecxz", "rep   stosd", "rep   stosb"],
            "tools/audit_no_asm_raw.py": ["'include/FMemclear.h':"],
            "tools/user_rulings.py": ['"id": "fmemclear-asm-helper"'],
        },
    },
    {
        "id": "scsphere-copy-asm",
        "date": "22.12.2026 (\"if evidence points, yes\")",
        "ruling": "scSphere::operator= keeps its inline-asm body `mov ecx,5 / mov edi,this / mov esi,other / rep movsd`: "
                  "scShape::Intersect(scShape*) 0x004f96a0 is byte-identical with it and 37% without. PS2 has a counted "
                  "five-word loop at the same statement. Fifth approved asm exception; it covers this one operator only. "
                  "An ebp frame alone is no evidence for asm in the other sc* rows: each needs its own proof and ruling.",
        "pins": {
            "include/ScSphereCopy.h": ["__asm", "mov   ecx, 5", "rep   movsd"],
            "tools/audit_no_asm_raw.py": ["'include/ScSphereCopy.h':"],
            "tools/user_rulings.py": ['"id": "scsphere-copy-asm"'],
        },
    },
    {
        "id": "rdtsc-asm-timer",
        "date": "22.12.2026 (\"do it, asm helper?\")",
        "ruling": "ReadTSC 0x004b2c00, cMDTimer::StartTiming 0x004b2b90 and cMDTimer::StopTiming 0x004b2bc0 keep their "
                  "inline-asm bodies: they read the x86 cycle counter (rdtsc), which VC6 C++ cannot express, and all three "
                  "are byte-identical with it. Each retail body has its own rdtsc block (StartTiming and StopTiming do not "
                  "call ReadTSC), so there is no single shared helper. Sixth approved asm exception; it covers these three "
                  "functions only, not the rest of Timing.cpp.",
        "pins": {
            "src/timing/Timing.cpp": ["__asm", "rdtsc", "unsigned __int64 ReadTSC()", "void cMDTimer::StartTiming()",
                                      "unsigned __int64 cMDTimer::StopTiming()"],
            "tools/audit_no_asm_raw.py": ["'src/timing/Timing.cpp': ('rdtsc',"],
            "tools/user_rulings.py": ['"id": "rdtsc-asm-timer"'],
        },
    },
    {
        "id": "commit-world-matrix-asm",
        "date": "22.12.2026 (journal wave15-offers: \"as long as the text is 2003-style and evidence based\"); function renamed 24.12.2026 (\"yes rename\")",
        "ruling": "cPS2Renderer::SetNoWorldMatrix 0x004de110 keeps its inline-asm copy `mov ecx,10h / mov edi,dest / "
                  "mov esi,source / rep movsd`: retail keeps both pointers in an ebp frame and reloads them, which VC6 does "
                  "not generate for an assignment or memcpy, and fmemcpy has guards and a byte tail that are missing here. "
                  "Byte-identical with it. Seventh approved asm exception; it covers this one function only, not the rest "
                  "of Rendering.cpp.",
        "pins": {
            "src/render/Rendering.cpp": ["void cPS2Renderer::SetNoWorldMatrix()", "mov   ecx, 10h", "rep   movsd"],
            "tools/audit_no_asm_raw.py": ["'src/render/Rendering.cpp': ('movsd',"],
            "tools/user_rulings.py": ['"id": "commit-world-matrix-asm"'],
        },
    },
    {
        "id": "timer-ctor-asm-loop",
        "date": "23.12.2026 (\"1. yes\", to: may the cMDTimer constructor's small float loop be inline assembly?)",
        "ruling": "cMDTimer::cMDTimer 0x004b29b0 keeps its float loop as inline asm (`mov ecx,100000 / fld a / fmul b / fadd c / "
                  "fsub d / fstp result / dec ecx / jnz`): it is byte-identical with it and 74% as a C++ loop. Eighth approved "
                  "asm exception; it covers this one loop only.",
        "pins": {
            "src/timing/Timing.cpp": ["cMDTimer::cMDTimer()", "mov  ecx, 100000", "fmul b"],
            "tools/audit_no_asm_raw.py": ["'fmul', ('cMDTimer::cMDTimer',)"],
            "tools/user_rulings.py": ['"id": "timer-ctor-asm-loop"'],
        },
    },
    {
        "id": "int3-break-helper",
        "date": "23.12.2026 (\"do everything which works towards the goal\", the answer to seven numbered questions; no. 2: "
                "one inline-asm int 3 helper for exactly the five functions below?)",
        "ruling": "DebugBreakpoint keeps its inline-asm body `int 3`: 0x004f2110, 0x004f2270, 0x004f2450, 0x004f2740 and "
                  "0x004f2ec0 (sound engine) each have a bare int 3 after a failed check, which VC6 C++ cannot express. Ninth "
                  "approved asm exception; it covers these five functions only (0x004e7b80 also has an int 3 and is NOT covered).",
        "pins": {
            "include/DebugBreak.h": ["__asm", "int   3"],
            "tools/audit_no_asm_raw.py": ["'include/DebugBreak.h':"],
            "tools/user_rulings.py": ['"id": "int3-break-helper"'],
        },
    },
    {
        "id": "decode-block-asm",
        "date": "23.12.2026 (journal assembler-rows: \"use the tracer before deciding; if all the evidence points in the direction that ATD used asm, you may do it\")",
        "ruling": "0x004f1d70 cStreamingMusic::DecodeBlock: only the loop that splits each byte into two samples (37 bytes). Inline asm for this and nothing else.",
        "pins": {
            "src/sound/StreamingMusic.cpp": ["movzx eax, byte ptr [ebx]"],
            "tools/audit_no_asm_raw.py": ["'movzx', ('cStreamingMusic::DecodeBlock',)"],
            "tools/user_rulings.py": ['"id": "decode-block-asm"'],
        },
    },
    {
        "id": "sound-dot-asm",
        "date": "23.12.2026 (journal assembler-rows: \"use the tracer before deciding; if all the evidence points in the direction that ATD used asm, you may do it\")",
        "ruling": "0x004f0730 cSoundOutputStereo::UpdateEffect: only its dot product helper SoundDot (41 bytes, used three times). Inline asm for this and nothing else.",
        "pins": {
            "src/sound/SoundOutputStereo.cpp": ["faddp st(2), st"],
            "tools/audit_no_asm_raw.py": ["'faddp', ('SoundDot',)"],
            "tools/user_rulings.py": ['"id": "sound-dot-asm"'],
        },
    },
    {
        "id": "skeletal-prerender-asm",
        "date": "23.12.2026 (journal assembler-rows: \"use the tracer before deciding; if all the evidence points in the direction that ATD used asm, you may do it\")",
        "ruling": "0x004f5dd0 SkeletalPreRender: only the blend of one vertex and the copy-out loop. Inline asm for this and nothing else.",
        "pins": {
            "src/platform/PlatformSpecificAccelerator.cpp": ["faddp st(5), st"],
            "tools/audit_no_asm_raw.py": ["'imul', ('cPCPlatformSpecificAccelerator::SkeletalPreRender',)"],
            "tools/user_rulings.py": ['"id": "skeletal-prerender-asm"'],
        },
    },
    {
        "id": "viz-cube-asm",
        "date": "23.12.2026 (journal assembler-rows: \"use the tracer before deciding; if all the evidence points in the direction that ATD used asm, you may do it\")",
        "ruling": "0x00501e70 VizCubeGeneric: only the dword copy of the index table (14 bytes). Inline asm for this and nothing else.",
        "pins": {
            "src/viz/VisualizationObjectsInternal.cpp": ["mov   esi, offset I"],
            "tools/audit_no_asm_raw.py": ["'movsd', ('VizCubeGeneric',)"],
            "tools/user_rulings.py": ['"id": "viz-cube-asm"'],
        },
    },
    {
        "id": "fpu-control-asm",
        "date": "23.12.2026 (journal assembler-rows: \"use the tracer before deciding; if all the evidence points in the direction that ATD used asm, you may do it\")",
        "ruling": "0x004e7b10, 0x004e7b30 and 0x004e7b40: the bodies of the three FPU control word functions. Inline asm for this and nothing else.",
        "pins": {
            "src/platform/FPUControl.cpp": ["finit", "fstcw", "fldcw"],
            "tools/audit_no_asm_raw.py": ["'finit', ('FPUSetLowPrecisionMode',)"],
            "tools/user_rulings.py": ['"id": "fpu-control-asm"'],
        },
    },
    {
        "id": "break-asm",
        "date": "23.12.2026 (journal assembler-rows: \"use the tracer before deciding; if all the evidence points in the direction that ATD used asm, you may do it\")",
        "ruling": "0x004e7b80 __break: its int 3. Inline asm for this and nothing else.",
        "pins": {
            "src/debug/DebugHandling.cpp": ["int   3"],
            "tools/audit_no_asm_raw.py": ["'int', ('__break',)"],
            "tools/user_rulings.py": ['"id": "break-asm"'],
        },
    },
    {
        "id": "transform-vector-asm",
        "date": "23.12.2026 (journal assembler-rows: \"use the tracer before deciding; if all the evidence points in the direction that ATD used asm, you may do it\")",
        "ruling": "0x004ddb70 cPS2Renderer::TransformVector: its body. Inline asm for this and nothing else.",
        "pins": {
            "src/render/Rendering.cpp": ["faddp st(5), st"],
            "tools/audit_no_asm_raw.py": ["'fxch', ('cPS2Renderer::TransformVector',)"],
            "tools/user_rulings.py": ['"id": "transform-vector-asm"'],
        },
    },
    {
        "id": "copy-bitmap-asm",
        "date": "23.12.2026 (journal assembler-rows: \"use the tracer before deciding; if all the evidence points in the direction that ATD used asm, you may do it\")",
        "ruling": "0x004d8c90 cPS2Renderer::CopyBitmap: only the colour table loop and the six row and texel loops. Inline asm for this and nothing else.",
        "pins": {
            "src/render/PCTextures.cpp": ["push  edx", "movzx ebx, byte ptr [esi+2]"],
            "tools/audit_no_asm_raw.py": ["'movzx', ('cPS2Renderer::CopyBitmap',)"],
            "tools/user_rulings.py": ['"id": "copy-bitmap-asm"'],
        },
    },
    {
        "id": "prepare-bitmap-asm",
        "date": "24.12.2026 (asked for assembler in the two pixel loops of PrepareBitmap: \"yes to both\")",
        "ruling": "0x004d9b70 cPS2Renderer::PrepareBitmap: only the 24 bit and the 16 bit pixel loop. Inline asm for this and nothing else.",
        "pins": {
            "src/render/PCTextures.cpp": ["or   eax, 0xff000000", "movsx eax, word ptr [esi]"],
            "tools/audit_no_asm_raw.py": ["'sub', ('cPS2Renderer::PrepareBitmap',)"],
            "tools/user_rulings.py": ['"id": "prepare-bitmap-asm"'],
        },
    },
    {
        "id": "terrain-grid-asm",
        "date": "23.12.2026 (owner: if all the evidence points to asm, you may do it) and 24.12.2026 09:17 (lead agent, naming this function: evidence written up, land it); evidence: journal assembler-rows",
        "ruling": "0x004eb530 cPS2Renderer::AddTerrainGrid: only the two row sums, the two vertices and the strip without holes. Inline asm for this and nothing else.",
        "pins": {
            "src/render/TerrainRendering.cpp": ["fild  word ptr [ecx]", "mov   dword ptr [edi+2], ebx"],
            "tools/audit_no_asm_raw.py": ["'fxch', ('cPS2Renderer::AddTerrainGrid',)"],
            "tools/user_rulings.py": ['"id": "terrain-grid-asm"'],
        },
    },
    {
        "id": "render-terrain-asm",
        "date": "24.12.2026 (about the three assembler pieces of RenderTerrain: \"do the asm if the evidence is there\"); evidence: journal render-terrain-4ea690",
        "ruling": "0x004ea690 cPS2Renderer::RenderTerrain: only the depth of a grid (0x4eaaf6) and the layer weight as a grey level (0x4eaf97) and as an alpha value (0x4eb1fc). Inline asm for this and nothing else.",
        "pins": {
            "src/render/TerrainRendering.cpp": ["fadd nearDepth", "mov  eax, s_layerColours[eax * 4]", "mov  byte ptr [edx + 0x13], al"],
            "tools/audit_no_asm_raw.py": ["'fxch', ('cPS2Renderer::RenderTerrain',)", "'shr', ('SetLayerColour', 'SetLayerAlpha')"],
            "tools/user_rulings.py": ['"id": "render-terrain-asm"'],
        },
    },
    {
        "id": "movie-sample-asm",
        "date": "25.12.2026 (asked whether the two pixel loops of DoRenderSample may be assembler; owner: \"do what you would suggest, evidence based, atd code style\"; the lead decided yes under that); evidence: journal movie-sample-asm",
        "ruling": "0x00499d30 CTextureRenderer::DoRenderSample: only the 32 bit and the 16 bit pixel loop. Inline asm for this and nothing else.",
        "pins": {
            "src/video/MovieTextureRenderer.cpp": ["mov  al, [esi + 2]", "movzx ebx, byte ptr [esi]"],
            "tools/audit_no_asm_raw.py": ["'movzx', ('CTextureRenderer::DoRenderSample',)"],
            "tools/user_rulings.py": ['"id": "movie-sample-asm"'],
        },
    },
]


def violations_for(path, data):
    """Ruling ids violated if repo-relative `path` had content `data` (bytes or str; None = deleted)."""
    if isinstance(data, bytes):
        data = data.decode("utf-8", errors="replace")
    out = []
    for r in RULINGS:
        need = r["pins"].get(path)
        if need is None:
            continue
        if data is None or any(n not in data for n in need):
            out.append(r["id"])
    return out


def protected(path):
    return any(path in r["pins"] for r in RULINGS)


def check():
    """[(ruling_id, path, missing_text)] for the working tree."""
    bad = []
    for r in RULINGS:
        for path, need in r["pins"].items():
            p = os.path.join(ROOT, path)
            t = open(p, encoding="utf-8", errors="replace").read() if os.path.exists(p) else None
            for n in need:
                if t is None or n not in t:
                    bad.append((r["id"], path, n))
    return bad


def report(bad, out=sys.stdout):
    if not bad:
        return
    print("RULING FAIL (user ruling violated - restore it; only the owner may change a ruling):", file=out)
    for rid, path, n in bad:
        r = next(x for x in RULINGS if x["id"] == rid)
        print(f"  {rid}: {path} must contain {n!r}", file=out)
    for rid in sorted({b[0] for b in bad}):
        r = next(x for x in RULINGS if x["id"] == rid)
        print(f"  [{rid}] {r['date']}: {r['ruling']}", file=out)


def main():
    bad = check()
    if bad:
        report(bad)
        return 1
    print(f"RULINGS PASS ({len(RULINGS)} pinned)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
