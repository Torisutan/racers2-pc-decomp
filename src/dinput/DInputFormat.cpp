// DInputFormat.cpp [inferred] — PC DirectInput 8 per-kind force-feedback parameter-block builders.
// CORRECTED 10.12.2026: the buffers are DIEFFECT blocks, not DIDATAFORMATs -- +0 dwSize 0x38, +4 dwFlags 0x12
// (DIEFF_CARTESIAN|DIEFF_OBJECTOFFSETS), +8 INFINITE, +0x10 DI_FFNOMINALMAX, +0x14 DIEB_NOTRIGGER, +0x2c 0x18 =
// sizeof(DICONDITION), and ForceEffect.cpp hands the result to IDirectInputEffect::SetParameters as LPCDIEFFECT.
// No PS2 twin. Byte-match target. Backend sp5/8966 /O2.
//
// Each builder owns a static descriptor buffer (pointer @PTR, once-init guard bitmask + init flag)
// and, on the first call, fills the DIDATAFORMAT header + object-format array; every call then
// writes the FP-scaled/rounded axis range into the object array and returns the buffer pointer.
//
// The rounding is the dev inline FloatToInt (include/FloatToInt.h): round-to-nearest fld/fistp.
#include "FloatToInt.h"
#include <dinput.h>   // DIEFFECT (the buffers are force-feedback effect parameter blocks)

// ---- Curve builder (OG FUN_00473140, 0x00473140, 3B; [inferred]) ----
// Stub: ignores its args and returns 0 (null descriptor). `xor eax,eax; ret`.
char *BuildCurveFormat()
{
    return 0;
}

// ---- Button builder (OG FUN_004ecbe0, 0x004ecbe0, 400B; [inferred]) ----
extern "C" DIEFFECT      *gBtnBuf;     // PTR @0x0054b114 (DIEFFECT + DICONDITION + direction block)
extern "C" int            gBtnInit;    // DAT @0x0054b118 (once-init flag)
extern "C" unsigned char  gBtnGuard;   // DAT @0x006e46ac (derived-pointer init bitmask)
extern "C" int           *gBtnObj;     // DAT @0x006e4628 (object-format array)
extern "C" int           *gBtnObj2;    // DAT @0x006e4698 (second object pointer)
extern "C" char           gFmtSpec;    // DAT @0x0054b0fc (format-spec / GUID)
extern "C" float          gAxisScale;  // DAT @0x0053165c (axis range scale const)
extern "C" float          gClampHi;    // DAT @0x00536e6c
extern float g_one52f2d0;   // 0x0052f2d0 (= 1.0f; shared pool constant, see PoolConstants.h)
extern "C" float          gScaleC;     // DAT @0x00532c1c
extern "C" float          gC533c9c;    // DAT @0x00533c9c
extern "C" float          gC531678;    // DAT @0x00531678
extern "C" float          gC5314b4;    // DAT @0x005314b4

char *BuildButtonFormat(int kind, float range)
{
    if ((gBtnGuard & 1) == 0) {
        gBtnGuard |= 1;
        gBtnObj = (int *)&gBtnBuf[1];
    }
    if ((gBtnGuard & 2) == 0) {
        gBtnGuard |= 2;
        gBtnObj2 = gBtnObj + 6;
    }
    if (gBtnInit != 0) {
        gBtnInit = 0;
        // Hand-written generic inline-asm zero-fill (direct-0 variant, size 0x38), dst = the
        // global buffer pointer loaded straight into edi (no homed local).
        __asm {
            mov edx, 0x38
            mov eax, 0
            mov ecx, edx
            mov edi, gBtnBuf
            shr ecx, 2
            jecxz zd
            rep stosd
        zd:
            mov ecx, edx
            and ecx, 3
            jz  zb
            rep stosb
        zb:
        }
        gBtnBuf->dwSize = sizeof(DIEFFECT);
        gBtnBuf->dwFlags = DIEFF_CARTESIAN | DIEFF_OBJECTOFFSETS;
        gBtnBuf->dwDuration = INFINITE;
        gBtnBuf->dwSamplePeriod = 0;
        gBtnBuf->dwGain = DI_FFNOMINALMAX;
        gBtnBuf->dwTriggerButton = DIEB_NOTRIGGER;
        gBtnBuf->dwTriggerRepeatInterval = 0;
        gBtnBuf->rglDirection = (LONG *)gBtnObj2;
        gBtnBuf->rgdwAxes = (DWORD *)&gFmtSpec;
        gBtnBuf->cAxes = kind;
        gBtnBuf->lpEnvelope = 0;
        gBtnBuf->dwStartDelay = 0;
        gBtnBuf->lpvTypeSpecificParams = gBtnObj;
        gBtnBuf->cbTypeSpecificParams = sizeof(DICONDITION);
        gBtnObj[0] = 0;
        gBtnObj[5] = 0;
        gBtnObj[1] = 0;
        gBtnObj[2] = 0;
        gBtnObj[3] = 10000;
        gBtnObj[4] = 10000;
    }
    // range *= scale; obj[1] = obj[2] = round-to-nearest(range). The exact FST/FSTP/FLD/FISTP
    // idiom: prod ([ebp-4]) keeps the product live for the 2nd round; the param slots (type=[ebp+8]
    // float scratch, range=[ebp+0Ch] int result) are reused as the OG does.
    float prod;
    __asm {
        fld   range
        fmul  gAxisScale
        fst   prod
        fstp  kind
        fld   kind
        fistp range
        mov   edx, gBtnObj
        mov   eax, range
        mov   ecx, prod
        mov   dword ptr [edx+4], eax
        mov   kind, ecx
        fld   kind
        fistp range
    }
    gBtnObj[2] = *(int *)&range;   // C store: lets the compiler schedule the epilogue pop mid-tail
    return (char *)gBtnBuf;
}

// ---- POV builder (OG FUN_004eca50, 0x004eca50, 400B; [inferred]) ----
// Structural twin of BuildButtonFormat with its own descriptor globals.
extern "C" DIEFFECT          *gPovBuf;     // PTR @0x0054b10c
extern "C" int            gPovInit;    // DAT @0x0054b110
extern "C" unsigned char  gPovGuard;   // DAT @0x006e46b4
extern "C" int           *gPovObj;     // DAT @0x006e4630
extern "C" int           *gPovObj2;    // DAT @0x006e47c8

char *BuildPovFormat(int kind, float range)
{
    if ((gPovGuard & 1) == 0) {
        gPovGuard |= 1;
        gPovObj = (int *)&gPovBuf[1];
    }
    if ((gPovGuard & 2) == 0) {
        gPovGuard |= 2;
        gPovObj2 = gPovObj + 6;
    }
    if (gPovInit != 0) {
        gPovInit = 0;
        __asm {
            mov edx, 0x38
            mov eax, 0
            mov ecx, edx
            mov edi, gPovBuf
            shr ecx, 2
            jecxz zd
            rep stosd
        zd:
            mov ecx, edx
            and ecx, 3
            jz  zb
            rep stosb
        zb:
        }
        gPovBuf->dwSize = 0x38;
        gPovBuf->dwFlags = 0x12;
        gPovBuf->dwDuration = -1;
        gPovBuf->dwSamplePeriod = 0;
        gPovBuf->dwGain = 10000;
        gPovBuf->dwTriggerButton = -1;
        gPovBuf->dwTriggerRepeatInterval = 0;
        gPovBuf->rglDirection = (LONG *)gPovObj2;
        gPovBuf->rgdwAxes = (DWORD *)&gFmtSpec;
        gPovBuf->cAxes = kind;
        gPovBuf->lpEnvelope = 0;
        gPovBuf->dwStartDelay = 0;
        gPovBuf->lpvTypeSpecificParams = gPovObj;
        gPovBuf->cbTypeSpecificParams = 0x18;
        gPovObj[0] = 0;
        gPovObj[5] = 0;
        gPovObj[1] = 0;
        gPovObj[2] = 0;
        gPovObj[3] = 10000;
        gPovObj[4] = 10000;
    }
    float prod;
    __asm {
        fld   range
        fmul  gAxisScale
        fst   prod
        fstp  kind
        fld   kind
        fistp range
        mov   edx, gPovObj
        mov   eax, range
        mov   ecx, prod
        mov   dword ptr [edx+4], eax
        mov   kind, ecx
        fld   kind
        fistp range
    }
    gPovObj[2] = *(int *)&range;
    return (char *)gPovBuf;
}

// ---- Scaled builder (OG FUN_004ed030, 0x004ed030, 531B; [inferred]) ----
// Adds a two-sided FP clamp of p2 into [g_one52f2d0, gClampHi] whose result stays live on the x87
// stack across the divide (FDIV ST0,ST1), then obj[3]=round((g_one52f2d0/clamped)*gScaleC*gAxisScale),
// obj[0]=round(p3*gAxisScale). FP tail kept in one __asm block to reproduce the x87 stack usage.
extern "C" DIEFFECT          *gScaledBuf;   // PTR @0x0054b124
extern "C" int            gScaledInit;  // DAT @0x0054b128
extern "C" unsigned char  gScaledGuard; // DAT @0x006e4569
extern "C" int           *gScaledObj;   // DAT @0x006e4638
extern "C" int           *gScaledObj2;  // DAT @0x006e462c

char *BuildScaledFormat(int kind, float p2, float p3)
{
    if ((gScaledGuard & 1) == 0) {
        gScaledGuard |= 1;
        gScaledObj = (int *)&gScaledBuf[1];
    }
    if ((gScaledGuard & 2) == 0) {
        gScaledGuard |= 2;
        gScaledObj2 = gScaledObj + 4;
    }
    if (gScaledInit != 0) {
        gScaledInit = 0;
        __asm {
            mov edx, 0x38
            mov eax, 0
            mov ecx, edx
            mov edi, gScaledBuf
            shr ecx, 2
            jecxz zd
            rep stosd
        zd:
            mov ecx, edx
            and ecx, 3
            jz  zb
            rep stosb
        zb:
        }
        gScaledBuf->dwSize = 0x38;
        gScaledBuf->dwFlags = 0x12;
        gScaledBuf->dwDuration = -1;
        gScaledBuf->dwSamplePeriod = 0;
        gScaledBuf->dwGain = 10000;
        gScaledBuf->dwTriggerButton = -1;
        gScaledBuf->dwTriggerRepeatInterval = 0;
        gScaledBuf->rglDirection = (LONG *)gScaledObj2;
        gScaledBuf->rgdwAxes = (DWORD *)&gFmtSpec;
        gScaledBuf->cAxes = kind;
        gScaledBuf->lpEnvelope = 0;
        gScaledBuf->dwStartDelay = 0;
        gScaledBuf->lpvTypeSpecificParams = gScaledObj;
        gScaledBuf->cbTypeSpecificParams = 0x10;
        gScaledObj2[2] = 1;
        gScaledObj2[1] = 1;
        gScaledObj2[0] = 1;
        __asm {
            mov edx, 0x10
            mov ecx, 0
            and ecx, 0ffh
            mov eax, ecx
            shl ecx, 8
            or  eax, ecx
            shl ecx, 8
            or  eax, ecx
            shl ecx, 8
            or  eax, ecx
            mov ecx, edx
            mov edi, gScaledObj
            shr ecx, 2
            jecxz zd2
            rep stosd
        zd2:
            mov ecx, edx
            and ecx, 3
            jz  zb2
            rep stosb
        zb2:
        }
        gScaledObj[3] = 0;
        gScaledObj[0] = 0;
        gScaledObj[1] = 0;
        gScaledObj[2] = 0;
    }
    // FP clamp: assign fVar1 in each branch (no upfront init) so p2 loads once and stays on the x87
    // stack, compared with non-popping fcom. Inlined FloatToInt -> pure-C scheduling interleaves pop-esi.
    float fVar1 = p2;
    if (fVar1 > gClampHi)
        fVar1 = gClampHi;
    else if (fVar1 < g_one52f2d0)
        fVar1 = g_one52f2d0;
    p3 = p3 * gAxisScale;
    gScaledObj[3] = FloatToInt((g_one52f2d0 / fVar1) * gScaleC * gAxisScale);
    gScaledObj[0] = FloatToInt(p3);
    return (char *)gScaledBuf;
}

// ---- Dual builder (OG FUN_004ed250, 0x004ed250, 717B; [inferred]) ----
// NEAR-MATCH (documented floor) -- same x87 clamp floor class as BuildScaledFormat, but with 3 obj
// arrays and 5 FP rounds. Reconstructed behaviorally-exact via FloatToInt.
extern "C" DIEFFECT          *gDualBuf;     // PTR @0x0054b12c
extern "C" int            gDualInit;    // DAT @0x0054b130
extern "C" unsigned char  gDualGuard;   // DAT @0x006e45d8 (bits 1,2,4)
extern "C" int           *gDualObj;     // DAT @0x006e47cc
extern "C" int           *gDualObj2;    // DAT @0x006e4770
extern "C" int           *gDualObj3;    // DAT @0x006e45dc

char *BuildDualFormat(int kind, float p2, float p3, float p4)
{
    if ((gDualGuard & 1) == 0) {
        gDualGuard |= 1;
        gDualObj = (int *)&gDualBuf[1];
    }
    if ((gDualGuard & 2) == 0) {
        gDualGuard |= 2;
        gDualObj2 = gDualObj + 4;
    }
    if ((gDualGuard & 4) == 0) {
        gDualGuard |= 4;
        gDualObj3 = gDualObj2 + 5;
    }
    if (gDualInit != 0) {
        gDualInit = 0;
        __asm {
            mov edx, 0x38
            mov eax, 0
            mov ecx, edx
            mov edi, gDualBuf
            shr ecx, 2
            jecxz zd
            rep stosd
        zd:
            mov ecx, edx
            and ecx, 3
            jz  zb
            rep stosb
        zb:
        }
        gDualBuf->dwSize = 0x38;
        gDualBuf->dwFlags = 0x12;
        gDualBuf->dwDuration = -1;
        gDualBuf->dwSamplePeriod = 0;
        gDualBuf->dwGain = 10000;
        gDualBuf->dwTriggerButton = -1;
        gDualBuf->dwTriggerRepeatInterval = 0;
        gDualBuf->rglDirection = (LONG *)gDualObj3;
        gDualBuf->rgdwAxes = (DWORD *)&gFmtSpec;
        gDualBuf->cAxes = kind;
        gDualBuf->dwStartDelay = 0;
        gDualBuf->lpEnvelope = 0;
        gDualBuf->lpvTypeSpecificParams = gDualObj;
        gDualBuf->cbTypeSpecificParams = 0x10;
        gDualObj3[2] = 1;
        gDualObj3[1] = 1;
        gDualObj3[0] = 1;
        __asm {
            mov edx, 0x10
            mov ecx, 0
            and ecx, 0ffh
            mov eax, ecx
            shl ecx, 8
            or  eax, ecx
            shl ecx, 8
            or  eax, ecx
            shl ecx, 8
            or  eax, ecx
            mov ecx, edx
            mov edi, gDualObj
            shr ecx, 2
            jecxz zd2
            rep stosd
        zd2:
            mov ecx, edx
            and ecx, 3
            jz  zb2
            rep stosb
        zb2:
        }
        gDualObj[3] = 0;
        gDualObj[0] = 0;
        gDualObj[1] = 0;
        gDualObj[2] = 0;
        gDualBuf->lpEnvelope = (LPDIENVELOPE)gDualObj2;
        gDualObj2[0] = 0x14;
        gDualObj2[1] = 100;
        gDualObj2[2] = 100000;
        gDualObj2[4] = 300000;
        gDualObj2[3] = 100;
    }
    float fVar1 = p2;
    if (fVar1 > gClampHi)
        fVar1 = gClampHi;
    else if (fVar1 < g_one52f2d0)
        fVar1 = g_one52f2d0;
    p3 = p3 * gAxisScale;
    gDualObj[3] = FloatToInt((g_one52f2d0 / fVar1) * gScaleC * gAxisScale);
    p4 = p4 * gC533c9c;
    gDualObj[0] = FloatToInt(p3);
    fVar1 = p4 * gC531678;
    gDualBuf->dwDuration = FloatToInt(p4);
    p4 = p4 * gC5314b4;
    gDualObj2[2] = FloatToInt(fVar1);
    gDualObj2[4] = FloatToInt(p4);
    return (char *)gDualBuf;
}

// ---- Axis builder (OG FUN_004ec820, 0x004ec820, 555B; [inferred]) ----
// case0 default; clamps p2/p3 to +/-0.99 (popping fcomp -- NOT the fcom-keep floor) then either a
// magnitude path (kind!=1: obj = round(sqrt(p2^2+p3^2)*scale), obj2 = rounded components) or a
// single-axis path (kind==1). Reconstructed via FloatToInt + SqrtF.
extern "C" DIEFFECT          *gAxisBuf;     // PTR @0x0054b104
extern "C" int            gAxisInit;    // DAT @0x0054b108
extern "C" unsigned char  gAxisGuard;   // DAT @0x006e4568
extern "C" int           *gAxisObj;     // DAT @0x006e456c
extern "C" int           *gAxisObj2;    // DAT @0x006e46a4
extern "C" float          gC536e68;     // DAT @0x00536e68
extern "C" float          gC5309d4;     // DAT @0x005309d4

char *BuildAxisFormat(int kind, float p2, float p3)
{
    if ((gAxisGuard & 1) == 0) {
        gAxisGuard |= 1;
        gAxisObj = (int *)&gAxisBuf[1];
    }
    if ((gAxisGuard & 2) == 0) {
        gAxisGuard |= 2;
        gAxisObj2 = gAxisObj + 1;
    }
    if (p2 < gC536e68)
        p2 = -0.99f;
    else if (p3 > gC5309d4)
        p2 = 0.99f;
    if (p3 < gC536e68)
        p3 = -0.99f;
    else if (p3 > gC5309d4)
        p3 = 0.99f;
    if (gAxisInit != 0) {
        gAxisInit = 0;
        __asm {
            mov edx, 0x38
            mov eax, 0
            mov ecx, edx
            mov edi, gAxisBuf
            shr ecx, 2
            jecxz zd
            rep stosd
        zd:
            mov ecx, edx
            and ecx, 3
            jz  zb
            rep stosb
        zb:
        }
        gAxisBuf->dwSize = 0x38;
        gAxisBuf->dwFlags = 0x12;
        gAxisBuf->dwDuration = -1;
        gAxisBuf->dwSamplePeriod = 0;
        gAxisBuf->dwGain = 10000;
        gAxisBuf->dwTriggerButton = -1;
        gAxisBuf->dwTriggerRepeatInterval = 0;
        gAxisBuf->lpEnvelope = 0;
        gAxisBuf->dwStartDelay = 0;
        gAxisBuf->lpvTypeSpecificParams = gAxisObj;
        gAxisBuf->cbTypeSpecificParams = 4;
        gAxisBuf->rgdwAxes = (DWORD *)&gFmtSpec;
        gAxisBuf->cAxes = 0;
        gAxisBuf->rglDirection = (LONG *)gAxisObj2;
    }
    if (kind == 1) {
        float t = p2 * gAxisScale;
        gAxisBuf->cAxes = 1;
        *gAxisBuf->rglDirection = 0;
        *gAxisObj = FloatToInt(t);
        return (char *)gAxisBuf;
    }
    gAxisBuf->cAxes = kind;
    float fVar1 = p2 * gAxisScale;
    float mag;
    __asm {
        fld  p2
        fmul p2
        fld  p3
        fmul p3
        faddp st(1), st(0)
        fsqrt
        fmul gAxisScale
        fstp mag
    }
    *gAxisObj = FloatToInt(mag);
    p3 = p3 * gAxisScale;
    gAxisBuf->rglDirection[0] = FloatToInt(fVar1);
    gAxisBuf->rglDirection[1] = FloatToInt(p3);
    return (char *)gAxisBuf;
}

// ---- Rel builder (OG FUN_004ecd70, 0x004ecd70, 704B; [inferred]) ----
// Same clamp + magnitude/single-axis FP tail as BuildAxisFormat, with a 3rd obj array (obj3 at
// buf+0x24) and its own header/obj2 defaults. Same commutative-FP + round-slot floor as axis.
extern "C" DIEFFECT          *gRelBuf;      // PTR @0x0054b11c
extern "C" int            gRelInit;     // DAT @0x0054b120
extern "C" unsigned char  gRelGuard;    // DAT @0x006e469c (bits 1,2,4)
extern "C" int           *gRelObj;      // DAT @0x006e4564
extern "C" int           *gRelObj2;     // DAT @0x006e46a0
extern "C" int           *gRelObj3;     // DAT @0x006e46b0

char *BuildRelFormat(int kind, float p2, float p3)
{
    if ((gRelGuard & 1) == 0) {
        gRelGuard |= 1;
        gRelObj = (int *)&gRelBuf[1];
    }
    if ((gRelGuard & 2) == 0) {
        gRelGuard |= 2;
        gRelObj2 = gRelObj + 1;
    }
    if ((gRelGuard & 4) == 0) {
        gRelGuard |= 4;
        gRelObj3 = gRelObj2 + 5;
    }
    if (p2 < gC536e68)
        p2 = -0.99f;
    else if (p3 > gC5309d4)
        p2 = 0.99f;
    if (p3 < gC536e68)
        p3 = -0.99f;
    else if (p3 > gC5309d4)
        p3 = 0.99f;
    if (gRelInit != 0) {
        gRelInit = 0;
        __asm {
            mov edx, 0x38
            mov eax, 0
            mov ecx, edx
            mov edi, gRelBuf
            shr ecx, 2
            jecxz zd
            rep stosd
        zd:
            mov ecx, edx
            and ecx, 3
            jz  zb
            rep stosb
        zb:
        }
        gRelBuf->dwSize = 0x38;
        gRelBuf->dwFlags = 0x12;
        gRelBuf->dwDuration = 100000;
        gRelBuf->dwSamplePeriod = 0;
        gRelBuf->dwGain = 10000;
        gRelBuf->dwTriggerButton = -1;
        gRelBuf->dwTriggerRepeatInterval = 0;
        gRelBuf->lpEnvelope = 0;
        gRelBuf->dwStartDelay = 0;
        gRelBuf->lpvTypeSpecificParams = gRelObj;
        gRelBuf->cbTypeSpecificParams = 4;
        gRelBuf->rgdwAxes = (DWORD *)&gFmtSpec;
        gRelBuf->cAxes = 0;
        gRelBuf->rglDirection = (LONG *)gRelObj3;
        __asm {
            mov edx, 0x14
            mov ecx, 0
            and ecx, 0ffh
            mov eax, ecx
            shl ecx, 8
            or  eax, ecx
            shl ecx, 8
            or  eax, ecx
            shl ecx, 8
            or  eax, ecx
            mov ecx, edx
            mov edi, gRelObj2
            shr ecx, 2
            jecxz zd2
            rep stosd
        zd2:
            mov ecx, edx
            and ecx, 3
            jz  zb2
            rep stosb
        zb2:
        }
        gRelObj2[0] = 0x14;
        gRelObj2[1] = 10000;
        gRelObj2[2] = 100000;
        gRelObj2[4] = 300000;
        gRelObj2[3] = 100;
    }
    if (kind == 1) {
        float t = p2 * gAxisScale;
        gRelBuf->cAxes = 1;
        *gRelBuf->rglDirection = 0;
        *gRelObj = FloatToInt(t);
        return (char *)gRelBuf;
    }
    gRelBuf->cAxes = kind;
    float fVar1 = p2 * gAxisScale;
    float mag;
    __asm {
        fld  p2
        fmul p2
        fld  p3
        fmul p3
        faddp st(1), st(0)
        fsqrt
        fmul gAxisScale
        fstp mag
    }
    *gRelObj = FloatToInt(mag);
    p3 = p3 * gAxisScale;
    gRelBuf->rglDirection[0] = FloatToInt(fVar1);
    gRelBuf->rglDirection[1] = FloatToInt(p3);
    return (char *)gRelBuf;
}
