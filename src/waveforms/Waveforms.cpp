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
// PS2 twin shape: one `new <Shape>(init)` per arm. The inline cWaveForm ctor copies init +4..+0x10 by
// mem-initializers and the empty shape ctor installs the vtable; MSVC drops the dead base vptr store, which
// leaves the OG's "copy four dwords, then one vtable store" arm and the in-arm return of the new-expression.
cWaveForm *cWaveForm::Factory(const sInitWaveForm &init)
{
    switch (init.type) {
    case 1:  return new cWaveFormTriangle(init);
    case 2:  return new cWaveFormSquare(init);
    case 3:  return new cWaveFormSaw(init);
    case 4:  return new cWaveFormInvSaw(init);
    case 5:  return new cWaveFormNoise(init);
    default: return new cWaveFormSin(init);
    }
}

// --- PhaseEvaluate bodies (impl-tier1-waveforms-4rows-87b, 2026-10-18) ---------------------------------
// Every body read from the retail image (bytes in the per-row comments). The shape classes are the real
// cWaveForm subclasses in include/Waveforms.h (04.12.2026; were TU-local non-virtual views).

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




// cWaveForm::~cWaveForm() [scalar deleting destructor]  (OG 0x0047aed0, 0x20; PS2 twin 0x0035C560)
// The base dtor body is empty: restore the cWaveForm base vtable (0x00533174) and free on bit0 of the
// hidden flag. Modelled on a TU-local view (cWaveForm itself is the shared spine type and stays
// non-polymorphic in include/Waveforms.h).
// Body: `virtual ~cWaveForm() {}` in include/Waveforms.h; MSVC emits ??_GcWaveForm (and the five
// shape ??_G twins the OG linker folded onto it) from the real declarations.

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