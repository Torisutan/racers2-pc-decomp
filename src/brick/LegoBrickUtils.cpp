// LegoBrick Utils.cpp - the brick create/destroy free functions. PS2 twin LegoBrick Utils.cpp.
// Backend base.
//
// OPENED AT t1240. The compiland's PC TU starts at the shared-header 2*PI constant 0x00403fc0 and
// runs 0x00403fd0..0x004042a0 -- cLegoBrickUtils::CreateALegoBrick and DestroyALegoBrick --
// ending where Unique Blocks.cpp's marker opens at 0x004042d0.
//
// DestroyALegoBrick moved here from src/brick/BrickBuilder.cpp at t1240; its sole in-tree caller
// (cBrickManager's brick-list teardown) stays there and reaches it across the TU boundary, which
// is what the OG does too -- it is a __cdecl free function, not a member.
// Found by tools/audit_obj_split.py --by-owner.

#include "BrickBuilder.h"
#include "LegoBrickUtils.h"   // cLegoBrickUtils::DestroyALegoBrick
#include "LegoBricks.h"       // cLegoBrickObject (virtual ShutDownObject slot 7, virtual dtor slot 0)
#include "MathsConstants.h"

// cLegoBrickUtils::DestroyALegoBrick(cLegoBrickObject*)  (OG 0x004042a0, 0x1a bytes; __cdecl) — shut the brick
// down (vtable slot 7) then delete it (virtual dtor via `delete`, i.e. ??_G with 1). The unconditional ShutDownObject
// call precedes the null-check, matching the OG (which derefs the brick before testing it).
void cLegoBrickUtils::DestroyALegoBrick(cLegoBrickObject *brick)
{
    brick->ShutDownObject();
    delete brick;
}

// ---------------------------------------------------------------------------------------------
// cObjectControl::cObjectControl(...) MOVED HERE FROM src/car/LegoWheel.cpp AT t1298.
//
// WHY THIS TU: the marker wall places it. The 2*PI marker at 0x00403fc0 opens this compiland and
// the next opens Unique Blocks.cpp at 0x004042d0; inside that wall this body is BRACKETED by
// cLegoBrickUtils::CreateALegoBrick (0x00403fd0) below and DestroyALegoBrick (0x004042a0) above,
// both (func,global) -- out-of-line, one compiland each -- and both attesting LegoBrick Utils.cpp.
// This file's own header comment has recorded the extent 0x00403fd0..0x004042a0 since t1240, and
// 0x00404150 lies inside it; nothing joined on that sentence until now.
//
// WHY ITS OWN ATTESTATION DOES NOT OVERRIDE THAT: `__ct__14cObjectControlFiiiiUciUciii` is
// **(func,multidef)** -- a COMDAT. `found in Object Control.cpp` names the .obj the linker took
// one copy from; it is the thing being PLACED, not evidence of where this wall's TU is. Letting
// it vote is what made --wall return SPLIT until t1298 taught the sweep to silence COMDATs.
//
// NOT CLAIMED: this places the BODY, it does not say cObjectControl is this file's class. The
// class is header-defined (that is what multidef means) and every TU using it emits a copy;
// this is the copy the OG linker kept. The TU-local view below is unchanged from LegoWheel.cpp.
// ---------------------------------------------------------------------------------------------
// TU-local model of the object whose single packed state dword lives at +0x00.
//
// 2026-09-03: this carried `struct cWheelStateWord { void Fn404150(...); }` under the note "**the class
// and the method name are NOT recovered and are deliberately not guessed** ... nothing attests a real
// name". **THAT CLAIM HAD EXPIRED, AND THE FUNCTION IS A CONSTRUCTOR.** The row already carried
// `cObjectControl::cObjectControl(int,int,int,int,unsigned char,int,unsigned char,int,int,int)`, and the
// oracle mangling `__ct__14cObjectControlFiiiiUciUciii` (Object Control.cpp, multidef) decodes to exactly
// those TEN parameters -- `iiii` `Uc` `i` `Uc` `iii` -- which matches `ret 0x28` (40 bytes = ten dwords).
// **THE TWO `Uc` PARAMETERS LAND EXACTLY ON THE TWO 8-BIT FIELDS** the body masks with 0xff (p5 and p7),
// the other eight being the 1-bit flags: an independent corroboration the address alone could not give.
// The earlier disproof of `cLegoTyreMarks::AddSkidding` stands and is unrelated.
//
// ⚠ include/Object.h:56 describes this same ctor as a "SEVEN-argument ctor" and says "the PC never builds
// it at runtime ... TODO if that ctor is ever needed out-of-line". **BOTH ARE WRONG**: the mangling gives
// TEN arguments, and 0x00404150 IS that out-of-line body. Not corrected there in this tick -- Object.h is
// a very wide header and the fix belongs with the next edit that already pays its gate.
struct cObjectControl {
    unsigned int word;                                        // +0x00 the packed state dword
    cObjectControl(int p1, int p2, int p3, int p4, unsigned char p5,
                   int p6, unsigned char p7, int p8, int p9, int p10);   // 0x00404150 (`ret 0x28`)
};

// cObjectControl::cObjectControl(...)  (OG 0x00404150, 0x82; PS2 __ct__14cObjectControlFiiiiUciUciii) --
// fold ten arguments into the single dword at *this: eight 1-bit flags and two 8-bit fields, MSB-first.
//
// SIZE 0x82 CONFIRMED: `ret 0x28` at 0x004041cf, fourteen `90` bytes, next function at 0x004041e0.
// **`ret 0x28` is itself the parameter count** -- 40 bytes of stack args = TEN dwords, with `this` in ECX.
//
// THE BIT LAYOUT, read off the shift chain (each `shl` moves the accumulator up before the next OR):
//   bit 0 = p4, 1 = p1, 2 = p3, 3 = p2, 4 = p6, 5..12 = p5, 13..20 = p7, 22 = p8, 23 = p9, 25 = p10.
// Bits 21 and 24 are never written -- the `shl 2` at the head and the `shl 9`/`shl 8` pair leave two gaps.
// The ARGUMENT order and the FIELD order do not correspond (the chain consumes p10, p9, p8, p7, p5, p6,
// p2, p3, p1, p4), which is why this is written as an explicit accumulator rather than as a bitfield
// struct: no plausible field declaration order reproduces that consumption sequence.
cObjectControl::cObjectControl(int p1, int p2, int p3, int p4, unsigned char p5,
                               int p6, unsigned char p7, int p8, int p9, int p10)
{
    // *** UNRESOLVED, 4.7% -- THE ARITHMETIC IS RIGHT, THE PROLOGUE IS NOT. *** The OG opens
    // `push ecx; ... mov eax,ecx; mov ecx,[eax]; mov [esp],ecx` and closes `pop ecx` -- FIVE instructions
    // that copy the object's own dword into a 4-byte stack local which is then NEVER READ. Every bit of the
    // result comes from the arguments (the gaps at bits 21/24 fall out of the shift chain, not from
    // preserved state), so the copy really is dead, and nothing tried here makes VC6 emit it:
    //   * no local at all                    -> 45 vs 40 insns, the five are simply absent
    //   * `cWheelStateWord t = *this;`       -> BYTE-IDENTICAL output; VC6 eliminates the copy, because a
    //                                           one-member POD struct copy is just a dword move.
    // **The 4.7% score is misleading and should not be read as "nothing matches":** the body is a uniform
    // mov/and/shl/or pattern repeated ten times, so a five-instruction offset at the head misaligns every
    // subsequent instruction. CF is 100% and the counts differ by exactly those five.
    unsigned int v = p10 & 1;
    v = (v << 2) | (p9 & 1);
    v = (v << 1) | (p8 & 1);
    v = (v << 9) | (p7 & 0xff);
    v = (v << 8) | (p5 & 0xff);
    v = (v << 1) | (p6 & 1);
    v = (v << 1) | (p2 & 1);
    v = (v << 1) | (p3 & 1);
    v = (v << 1) | (p1 & 1);
    v = (v << 1) | (p4 & 1);
    word = v;
}
