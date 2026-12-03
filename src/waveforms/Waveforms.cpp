// Waveforms.cpp — cWaveForm and its six shape subclasses. PS2 twin Waveforms.cpp. Backend base.

#include <math.h>   // sin -- VC6 /O2 implies /Oi, so this inlines to the OG bare fsin (precedent
                    // src/weapons/WeaponStealth.cpp:3)
#include "PoolConstants.h"   // g_one52f2d0 @ 0x0052f2d0 (= 1.0f), the shared 1.0f pool scalar
#include "Waveforms.h"

extern void *operator new(unsigned int size);   // engine op-new wrapper (OG 0x004a4190)

// cWaveForm::Factory(const sInitWaveForm &)  (OG 0x0047ad80, 0x13c; PS2
// Factory__9cWaveFormFRC13sInitWaveForm 0x35cc60) -- body-confirmed. Allocate the waveform subclass the
// init record selects and hand it back; null when the allocation fails.
//
// Every arm is the same shape -- allocate 0x18, copy the four parameter dwords across, install the shape's
// vtable -- differing only in which vtable goes in. The construction is INLINE on PC: the twin stores the
// cWaveForm base vtable and then overwrites it with the derived one (two stores, a base ctor followed by a
// derived ctor), while the PC build collapses that to the single derived store, so there is no ctor call
// to reproduce here.
//
// Note the ORDER within each arm: the four fields are copied BEFORE the vtable goes in, and the pointer is
// returned from inside the null check rather than falling out at the bottom.
cWaveForm *cWaveForm::Factory(const sInitWaveForm &init)
{
    int *w;
    switch (init.type) {
    case 1:
        w = (int *)::operator new(0x18);
        if (w != 0) {
            w[1] = init.f04;
            w[2] = init.f08;
            w[3] = init.f0c;
            w[4] = init.f10;
            *w = (int)&cWaveFormTriangle_vt;
            return (cWaveForm *)w;
        }
        break;
    case 2:
        w = (int *)::operator new(0x18);
        if (w != 0) {
            w[1] = init.f04;
            w[2] = init.f08;
            w[3] = init.f0c;
            w[4] = init.f10;
            *w = (int)&cWaveFormSquare_vt;
            return (cWaveForm *)w;
        }
        break;
    case 3:
        w = (int *)::operator new(0x18);
        if (w != 0) {
            w[1] = init.f04;
            w[2] = init.f08;
            w[3] = init.f0c;
            w[4] = init.f10;
            *w = (int)&cWaveFormSaw_vt;
            return (cWaveForm *)w;
        }
        break;
    case 4:
        w = (int *)::operator new(0x18);
        if (w != 0) {
            w[1] = init.f04;
            w[2] = init.f08;
            w[3] = init.f0c;
            w[4] = init.f10;
            *w = (int)&cWaveFormInvSaw_vt;
            return (cWaveForm *)w;
        }
        break;
    case 5:
        w = (int *)::operator new(0x18);
        if (w != 0) {
            w[1] = init.f04;
            w[2] = init.f08;
            w[3] = init.f0c;
            w[4] = init.f10;
            *w = (int)&cWaveFormNoise_vt;
            return (cWaveForm *)w;
        }
        break;
    default:
        w = (int *)::operator new(0x18);
        if (w != 0) {
            w[1] = init.f04;
            w[2] = init.f08;
            w[3] = init.f0c;
            w[4] = init.f10;
            *w = (int)&cWaveFormSin_vt;
            return (cWaveForm *)w;
        }
    }
    return 0;
}

// --- shape views + PhaseEvaluate (impl-tier1-waveforms-4rows-87b, 2026-10-18) ----------------------
// The three shape view structs below and their PhaseEvaluate members: every body read from the retail
// image this run (Ghidra disassemble_bytes on the four OG addresses; bytes in the per-row comments).
//
// LAYOUT: LISTING-DERIVED ONLY -- no PS2 struct dump exists; do NOT promote these views to include/ on
// this evidence. +0x04/+0x08/+0x0c/+0x10 are copied verbatim by Factory (0x0047ad80, DONE, in this
// file) from sInitWaveForm; +0x14 is read as the phase argument addend by all three PhaseEvaluate
// bodies. cWaveForm is a SHARED spine type -- a second declaration of it here would be a dup-type
// collision (docs/ai/autonomous-ops.md, 2026-10-18), so each view carries its own plain-data members
// and NON-virtual member functions: MSVC emits no vtable from this file, and the DONE Factory golden,
// which installs vtables through the extern *_vt symbols, cannot move. The TU-local-view idiom is
// cLegoTyreMarks in src/car/LegoWheel.cpp:63 and the cSpline views in src/splines/Splines.cpp:26-45.

extern float g_pi533120;   // 0x00533120 (= 3.14159274f, bits 0x40490fdb read from the PE this run).
                           // Waveforms own pooled PI, NOT in include/PoolConstants.h -- declared
                           // TU-local, the established convention for a non-shared pool slot
                           // (src/splines/Splines.cpp:23, g_three52f440).

// 2*PI file-scope global with a DYNAMIC initializer  (OG 0x0047ad70, 0xf bytes:
// fld [0x00533120]; fadd st,st; fstp [0x00572734]; ret; NO PS2 twin -- name absence MEASURED, ledger
// row evidence t1119). Same 3-insn shape, same size, and byte-DONE precedent as src/car/Wheel.cpp:22
// (gWheelTwoPi, 0x004cc810): the externness of the PI operand is what forces the doubling to run at
// load time instead of folding to a literal. The name is [inferred] -- LR2.MAP does not name the
// object. Destination 0x00572734; the object is READ back by cWaveFormSin::PhaseEvaluate below.
float gWaveTwoPi = g_pi533120 + g_pi533120;   // 0x00572734

struct cWaveFormSin {
    float PhaseEvaluate(float phase);   // 0x0047af30 (PS2 PhaseEvaluate__12cWaveFormSinFf 0x0035CF80)
    float Evaluate(float t);            // 0x0047aef0 (PS2 Evaluate__ twin 0x0035CEB0)

    int   vt;      // +0x00  shape vtable (0x0053312c), installed by Factory
    float f04;     // +0x04  verbatim from sInitWaveForm.f04; added last -> output offset [inferred]
    float f08;     // +0x08  verbatim from sInitWaveForm.f08; multiplied before f04 -> amplitude [inferred]
    float f0c;     // +0x0c  verbatim from sInitWaveForm.f0c; added after the f10 scale in Evaluate -> phase offset [inferred]
    float f10;     // +0x10  verbatim from sInitWaveForm.f10; scales Evaluate's time argument -> frequency [inferred]
    float f14;     // +0x14  added to the phase argument before shaping (role read off all three bodies)
};

struct cWaveFormSaw {
    float PhaseEvaluate(float phase);   // 0x0047b0d0 (PS2 PhaseEvaluate__12cWaveFormSawFf 0x0035D380)
    float Evaluate(float t);            // 0x0047b090 (PS2 Evaluate__ twin 0x0035D2C0)

    int   vt;      // +0x00  shape vtable (0x00533150), installed by Factory
    float f04;     // +0x04  output offset [inferred]
    float f08;     // +0x08  amplitude [inferred]
    float f0c;     // +0x0c  phase offset [inferred]
    float f10;     // +0x10  frequency [inferred]
    float f14;     // +0x14  phase addend
};

struct cWaveFormInvSaw {
    float PhaseEvaluate(float phase);   // 0x0047b130 (PS2 PhaseEvaluate__15cWaveFormInvSawFf 0x0035D480)
    float Evaluate(float t);            // 0x0047b0f0 (PS2 Evaluate__ twin 0x0035D3C0)

    int   vt;      // +0x00  shape vtable (0x00533144), installed by Factory
    float f04;     // +0x04  output offset [inferred]
    float f08;     // +0x08  amplitude [inferred]
    float f0c;     // +0x0c  phase offset [inferred]
    float f10;     // +0x10  frequency [inferred]
    float f14;     // +0x14  phase addend
};

// cWaveFormSin::PhaseEvaluate(float)  (OG 0x0047af30, 0x18 bytes; PS2 0x0035CF80, size 0x4C) --
//   return sin((phase + f14) * 2*PI) * f08 + f04;
// OG instruction order measured this run: FLD [ESP+4] / FADD [ECX+0x14] / FMUL [0x00572734] / FSIN /
// FMUL [ECX+8] / FADD [ECX+4] / RET 4. The operand of FMUL is the dynamic-initialized 2*PI global
// above, not a literal. fsin comes from the VC6 /Oi intrinsic of sin() (proven byte-DONE:
// src/weapons/WeaponStealth.cpp:23, src/bonusgame/BonusGamePickups.cpp:359/405). Argument shape is
// (t + f14) * twoPi -- writing it as f14 + t * twoPi changes the FLD/FADD order and diverges first.
float cWaveFormSin::PhaseEvaluate(float phase)
{
    return (float)sin((phase + f14) * gWaveTwoPi) * f08 + f04;
}

// cWaveFormSaw::PhaseEvaluate(float)  (OG 0x0047b0d0, 0x18 bytes; PS2 0x0035D380, size 0x34) --
//   return (((phase + f14) * 2.0f) - 1.0f) * f08 + f04;
// OG measured: FLD [ESP+4] / FADD [ECX+0x14] / FADD ST,ST / FSUB [0x0052f2d0] / FMUL [ECX+8] /
// FADD [ECX+4] / RET 4. FADD ST,ST is VC6 folding * 2.0f (documented in
// src/bonusgame/BonusGamePickups.cpp). FSUB computes ST(0)-mem, so the 1.0f (shared pool scalar
// g_one52f2d0, include/PoolConstants.h:37) sits on the RIGHT: x*2 - 1.
float cWaveFormSaw::PhaseEvaluate(float phase)
{
    return ((phase + f14) * 2.0f - g_one52f2d0) * f08 + f04;
}

// cWaveFormInvSaw::PhaseEvaluate(float)  (OG 0x0047b130, 0x18 bytes; PS2 0x0035D480, size 0x34) --
//   return (1.0f - ((phase + f14) * 2.0f)) * f08 + f04;
// Byte-identical to cWaveFormSaw::PhaseEvaluate EXCEPT one instruction: FSUBR [0x0052f2d0] (d82d)
// for FSUB (d825) at +9 (measured this run). FSUBR computes mem-ST(0): the inverted saw is 1 - x*2.
// Put 1.0f on the wrong side in either function and the first divergence is 0x0047b0d9 / 0x0047b139.
float cWaveFormInvSaw::PhaseEvaluate(float phase)
{
    return (g_one52f2d0 - (phase + f14) * 2.0f) * f08 + f04;
}

// --- Evaluate members, the three remaining shapes, ~cWaveForm (matcher-2 tier-1 batch, 2026-11-27) ------
// Every body below was read off the OG this run (match_function_2 --dump-og over 0x0047aed0..0x0047b210)
// and cross-read against the PS2 twins named per row.
//
// EVALUATE SHAPE (all five Evaluate bodies share the same 13-instruction head):
//   f14 = t * f10 + f0c;                 // advance the phase accumulator
//   f14 -= (float)round(f14 - 0.5f);     // wrap to [0,1): the PS2 twin spells it as +-0.49999 rounding,
//                                        // the PC as a hand-written FLD/FISTP (round-to-nearest) -> floor
//   return <shape>(f14);                 // the PhaseEvaluate body without the +f14 addend
// The PC head is FLD [EBP+8] / FISTP [EBP-4] / FILD [EBP-4] inside an EBP frame: that is the tree's FTOI
// `__asm` macro (include/LightTable.h), which forces the frame pointer and needs no /QIfist. The
// (f14 - 0.5f) temporary is stored back into the dead `t` argument slot ([EBP+8]) because __asm reads it
// from memory. 0.5f is the shared pool scalar g_half52f408 (0x0052f408).
#include "LightTable.h"   // FTOI(I, F) -- inline-asm round-to-int

extern float g_neg1_52f2d4;   // 0x0052f2d4 (= -1.0f), TU-local per the non-shared pool convention
                              // (src/circularthing/CircularThing.cpp:23)

struct cWaveFormTriangle {
    float PhaseEvaluate(float phase);   // 0x0047afb0 (PS2 PhaseEvaluate__17cWaveFormTriangleFf 0x0035D0F0)

    int   vt;      // +0x00  shape vtable (0x00533168)
    float f04;     // +0x04  output offset [inferred]
    float f08;     // +0x08  amplitude [inferred]
    float f0c;     // +0x0c  phase offset [inferred]
    float f10;     // +0x10  frequency [inferred]
    float f14;     // +0x14  phase accumulator / addend
};

struct cWaveFormSquare {
    float Evaluate(float t);            // 0x0047aff0 (PS2 Evaluate__15cWaveFormSquareFf 0x0035D1A0)
    float PhaseEvaluate(float phase);   // 0x0047b050 (PS2 PhaseEvaluate__15cWaveFormSquareFf 0x0035D270)

    int   vt;      // +0x00  shape vtable (0x0053315c)
    float f04;
    float f08;
    float f0c;
    float f10;
    float f14;
};

struct cWaveFormNoise {
    float PhaseEvaluate(float phase);   // 0x0047b1c0 (PS2 PhaseEvaluate__14cWaveFormNoiseFf 0x0035D5E0)

    int   vt;      // +0x00  shape vtable (0x00533138)
    float f04;
    float f08;
    float f0c;
    float f10;
    float f14;
};

// cWaveForm::~cWaveForm() [scalar deleting destructor]  (OG 0x0047aed0, 0x20; PS2 twin 0x0035C560)
// The base dtor body is empty: restore the cWaveForm base vtable (0x00533174) and free on bit0 of the
// hidden flag. Modelled on a TU-local view (cWaveForm itself is the shared spine type and stays
// non-polymorphic in include/Waveforms.h).
extern int cWaveForm_vt;   // 0x00533174
extern void operator delete(void *p);
struct cWaveFormBaseView {
    void *ScalarDeletingDtor(char flags);
};
void *cWaveFormBaseView::ScalarDeletingDtor(char flags)
{
    *(int **)this = &cWaveForm_vt;
    if (flags & 1) operator delete(this);
    return this;
}

// cWaveFormSin::Evaluate(float)  (OG 0x0047aef0, 0x3c; PS2 0x0035CEB0)
float cWaveFormSin::Evaluate(float t)
{
    int i;
    f14 = t * f10 + f0c;
    t = f14 - g_half52f408;
    FTOI(i, t)
    f14 = f14 - (float)i;
    return (float)sin(f14 * gWaveTwoPi) * f08 + f04;
}

// cWaveFormSaw::Evaluate(float)  (OG 0x0047b090, 0x3c; PS2 0x0035D2C0) -- tail = Saw::PhaseEvaluate shape.
float cWaveFormSaw::Evaluate(float t)
{
    int i;
    f14 = t * f10 + f0c;
    t = f14 - g_half52f408;
    FTOI(i, t)
    f14 = f14 - (float)i;
    return (f14 * 2.0f - g_one52f2d0) * f08 + f04;
}

// cWaveFormInvSaw::Evaluate(float)  (OG 0x0047b0f0, 0x3c; PS2 0x0035D3C0) -- FSUBR: 1 - 2x.
float cWaveFormInvSaw::Evaluate(float t)
{
    int i;
    f14 = t * f10 + f0c;
    t = f14 - g_half52f408;
    FTOI(i, t)
    f14 = f14 - (float)i;
    return (g_one52f2d0 - f14 * 2.0f) * f08 + f04;
}

// cWaveFormTriangle::PhaseEvaluate(float)  (OG 0x0047afb0, 0x34; PS2 0x0035D0F0)
// Compared against a DOUBLE 0.5 (fcom qword [0x00533180] = 0x3fe0000000000000, read this run) before the
// doubling: below the midpoint 2x-1 (FSUB), else 1-2x (FSUBR).
float cWaveFormTriangle::PhaseEvaluate(float phase)
{
    float x = phase + f14;
    if (x < 0.5)
        return (x * 2.0f - g_one52f2d0) * f08 + f04;
    return (g_one52f2d0 - x * 2.0f) * f08 + f04;
}

// cWaveFormSquare::PhaseEvaluate(float)  (OG 0x0047b050, 0x32; PS2 0x0035D270)
// fcomp float 0.5f (0x0052f408); low half -1.0f (0x0052f2d4), high half 1.0f (0x0052f2d0).
float cWaveFormSquare::PhaseEvaluate(float phase)
{
    if (phase + f14 < g_half52f408)
        return g_neg1_52f2d4 * f08 + f04;
    return g_one52f2d0 * f08 + f04;
}

// cWaveFormSquare::Evaluate(float)  (OG 0x0047aff0, 0x59; PS2 0x0035D1A0)
float cWaveFormSquare::Evaluate(float t)
{
    int i;
    f14 = t * f10 + f0c;
    t = f14 - g_half52f408;
    FTOI(i, t)
    f14 = f14 - (float)i;
    if (f14 < g_half52f408)
        return g_neg1_52f2d4 * f08 + f04;
    return g_one52f2d0 * f08 + f04;
}

// cWaveFormNoise::PhaseEvaluate(float)  (OG 0x0047b1c0, 0x4f; PS2 0x0035D5E0)
// Sine envelope times a uniform draw from the SECOND full RNG stream (cRandomWrapper +0x14), inlined LCG:
// state(+0x10) = state * mult(+0) + inc(+4); bits = (state & mask(+0xc)) | bias(+8) -> float in [1,2).
#include "Random.h"   // cRandomWrapper::GetRandomWrapper() @0x004b99b0
// OPEN FLOOR (91.7% skeleton, control flow 100%, all backends identical): the OG loads the MULTIPLIER
// through the unbiased wrapper pointer (mov ecx,[eax+0x14]; add eax,0x14; imul ecx,[eax+0x10]) where VC6
// here loads the STATE first (mov ecx,[eax+0x24]; add eax,0x14; imul ecx,[eax]). Tried: operand order both
// ways, unbiased-mult local (FlareFX idiom), unbiased-state local (ScriptActor idiom), base-indexed, inline
// stream member, signed types -- the operand pick never moves. Note the OG's own Noise::Evaluate (0x0047b150)
// shows the STATE-first form this source produces, so it is the same expression under different allocation.
float cWaveFormNoise::PhaseEvaluate(float phase)
{
    float v = (float)sin((phase + f14) * gWaveTwoPi) * f08 + f04;
    unsigned *s = (unsigned *)((char *)cRandomWrapper::GetRandomWrapper() + 0x14);
    s[4] = s[4] * s[0] + s[1];
    unsigned bits = (s[4] & s[3]) | s[2];
    return (*(float *)&bits - g_one52f2d0) * v;
}