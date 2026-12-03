#ifndef LR2_COLLISIONEFFECTSPAWNER_H
#define LR2_COLLISIONEFFECTSPAWNER_H

// The shared collision-effect spawn declarations, PROMOTED here 2026-08-14 from src/car/LegoWheel.cpp and
// src/minifigs/Minifigs.cpp, which carried byte-identical copies. Both TUs already stated the intent --
// "Mirrored verbatim in src/minifigs/Minifigs.cpp -- one type, one spelling" and "deliberately spelled the
// same in both TUs so they name ONE type and ONE function, not two" -- so this header makes that structural
// rather than a convention two files had to keep in step by hand.
//
// NEITHER type is in the oracle: both are ADDRESS-NAMED. LR2.MAP has no symbol for 0x004403d0 or 0x004403f0
// under any permutation of their mangled signatures.

struct Vector;

// fwd-declared only: a reference to it is all these declarations need, and pulling in Overlay.h for a
// 4-byte colour would widen every consumer's include graph for nothing. (Kept from Minifigs.cpp, which made
// this choice deliberately; LegoWheel.cpp includes Overlay.h for its own reasons and is unaffected.)
struct cBGRA;

// 0x004403d0 -- reverses the first three bytes of a 4-byte colour and copies the fourth, returning `this`:
// dst[2]=src[0], dst[1]=src[1], dst[0]=src[2], dst[3]=src[3], i.e. BGR from RGB on a {b,g,r,a} quad.
// NO ORACLE NAME EXISTS: LR2.MAP (including .mwcats) has no `__ct__5cBGRA` and no `__as__5cBGRA`; the only
// cBGRA operator anywhere in the map is `__amu__5cBGRAFf`. It is modelled as a converting constructor
// because that is what BOTH call sites prove: the caller reserves four bytes with `push ecx`, points ECX at
// that outgoing argument slot, and constructs in place -- the by-value class argument shape. Declared-only,
// so MSVC emits the call and nothing else.
struct sReorderedColour {
    unsigned char c0, c1, c2, c3;
    sReorderedColour(const cBGRA &src);   // 0x004403d0
    // LEVER UNDER TEST (20c): a declared-only copy ctor makes the class non-trivially-copyable, which is
    // the documented switch for MSVC to construct a by-value argument IN the outgoing slot instead of
    // building it elsewhere and pushing the loaded 4 bytes. Kept/reverted on the measurement, not on
    // plausibility. LOAD-BEARING -- do not remove it to "simplify" this header.
    sReorderedColour(const sReorderedColour &other);
};

// [ADDRESS-NAMED.] 0x004403f0, 471 bytes, `ret 0x10`, __thiscall on the global at 0x005430f8. The
// signature is DERIVED, not guessed: tracing esp push-by-push across 0x0044c71a..0x0044c742 gives four
// dwords -- (const Vector&, float, 4-byte colour BY VALUE, float) -- which is exactly the 16 bytes `ret
// 0x10` cleans, and the callee's own body independently reads [ebp+0xc] and [ebp+0x14] as floats. Attested
// a second time from the Minifigs call site (19w derived it, 19y confirmed it).
// It is shared by exactly three callers (0x0044038c, 0x0044c742, 0x00451730 -- the three
// CollisionEffectCallBacks) and has no oracle symbol under any permutation of its mangled signature.
// NOT `cEffectSkidmarks::StartSkidmark` despite being 471 bytes against that function's 468 with the same
// arity: the caller set contains nothing from Skidmark.cpp, arg2 here is a float where StartSkidmark's is
// a `const Vector&`, and StartSkidmark is separately rowed at 0x0047a780.
struct sCollisionEffectSpawner {
    void Fn4403f0(const Vector &pos, float mag, sReorderedColour col, float t);   // 0x004403f0
};
extern sCollisionEffectSpawner *g_collisionEffectSpawner5430f8;   // 0x005430f8

#endif // LR2_COLLISIONEFFECTSPAWNER_H
