// Weapon Oilslick.cpp — cWeaponOilslick. PS2 twin Weapon Oilslick.cpp / cWeaponOilslick. Backend base.

#include "FloatToInt.h"   // FloatToInt (attested header inline)
#include "WeaponOilslick.h"
#include "MathsConstants.h"
#include "MiniFigConstants.h"

// Reach of the slick, squared. Names [inferred].
const float OilslickRadius = 3.5f;                                           // 0x00533918
static const float OilslickRadiusSquared = OilslickRadius * OilslickRadius;  // 0x005758d8

// cWeaponOilslick::cWeaponOilslick(sInitLegoWeapon*)  (OG 0x00488970, 0x61 bytes)
cWeaponOilslick::cWeaponOilslick(sInitLegoWeapon *init) : cLegoWeapon(init)
{
    m_kind = 8;
}

// cWeaponOilslick::DeactivateWeapon()  (OG 0x00488b70, 0x3a bytes) -- stop the weapon, then freeze and hide it.
void cWeaponOilslick::DeactivateWeapon()
{
    cLegoWeapon::DeactivateWeapon();
    unsigned int *pf = &m_objControl;
    unsigned int f = *pf;
    if ((f & 4) != 4) {
        f |= 4;
        *pf = f;
    }
    f = *pf;
    if ((f & 8) != 8) {
        f |= 8;
        *pf = f;
        if ((f & 8) == 0)
            *pf = f | 0x2000000;
    }
}

// cWeaponOilslick::GetObjectSize()  (OG 0x004889e0; PS2 cWeaponOilslick::GetObjectSize) -- the object size.
int cWeaponOilslick::GetObjectSize()
{
    return 0x220;
}

// cWeaponOilslick::ShutDownObject()  (OG 0x00485f90, **0x1e bytes** -- was recorded as 0x18; PS2 0x00361330,
// vtable slot 7) — run the cLegoWeapon base teardown, then unload the oilslick's texture (@+0x194).
//
// **SIZE CORRECTED 0x18 -> 0x1e IN TICK 38l, AND THE WAY IT HID IS THE LESSON.** The ten instructions are
// `56` push esi / `8b f1` mov esi,ecx / `e8` call 0x00451be0 / `8b 86 94 01 00 00` mov eax,[esi+0x194] /
// `8b 0d fc 9d 54 00` mov ecx,[0x00549dfc] / `6a 01` push 1 / `50` push eax / `e8` call
// cRenderer::UnloadTexture / `5e` pop esi / `c3` ret == 1+2+5+6+6+2+1+5+1+1 == 0x1e
// (0x00485f90..0x00485fad, then two `90`). The old 0x18 cut the slice mid-`call`, and the matcher
// responded by reporting `OG insns: 8 ours: 8` and a clean PASS -- **an UNDER-long --og-size silently
// compares a PREFIX of both sides. The documented trap was that an OVER-long size corrupts the score;
// this is the mirror case, and it is worse because it reads as success.** Re-verified at 0x1e: 10 vs 10,
// byte-identical.
//
// This address is a documented **ICF FOLD** with cWeaponIcespikes::ShutDownObject (see the row's
// `icf_fold` field, resolved 2026-08-07): it occupies slot 7 of BOTH classes' primary vtables and LR2.MAP
// attests both symbols separately. That is why `tools/ps2_order_audit.py` flags this pair as an
// interleave -- **an ICF fold legitimately places one address inside another TU's run, so it is a FALSE
// POSITIVE for that tool, not a mis-attribution.**
void cWeaponOilslick::ShutDownObject()
{
    cLegoWeapon::ShutDownObject();   // cLegoWeapon::ShutDownObject 0x00451be0 (PS2 0x002e7a40)
    gpRenderer->UnloadTexture(m_texture, 1);
}

#include "Renderer.h"   // sRenderContext (device @+0x7c) + DrawBatch slot 0
extern cRenderer *gpRenderer;   // *(cRenderer**)0x00549dfc  (same local-extern form as ShootingStars.cpp)

// cWeaponOilslick::Render()  (OG 0x00488d60, 0x2e bytes) -- enqueue the oil-slick decal, but only while the
// slick is in state 4 and its +0x188 flag is not 1.
//
// SIZE RE-DERIVED before matching: `ret` at 0x00488d8d, padding at 0x00488d8e..0x00488d8f, next function at
// 0x00488d90 -- exactly 0x2e, so the recorded size is right.
//
// SAME DrawBatch FAMILY as cShootingStars::Render and src/effects/FlameTrail.cpp, but THREE things differ
// and none of them are guessable from the family: mode is 3, the effect argument is `this + 0x198` rather
// than `this`, and the mask is the LITERAL 0x64 -- not the `(field1c - 1) << field14` expression the other
// two compute. Reading the listing rather than assuming the family shape is what catches that.
//
// BRANCH-ARM ORDER: `cmp [+0x184],4 / jnz end` falls through on ==4, and `cmp [+0x188],1 / jz end` falls
// through on !=1, so the guard is the natural `if (state == 4 && flag != 1)`.
void cWeaponOilslick::Render()
{
    if (state == 4 && f188 != 1)
        gpRenderer->device->DrawBatch(3, 0, &m_decal, 0x64);
}

// cWeaponOilslick::InitialiseObject()  (OG 0x004889f0, 0x103 bytes; PS2 0x3610e0, vtable slot 4) -- first
// time through, load the slick decal texture into +0x194; chain cLegoWeapon::InitialiseObject; then fill the
// four decal-corner records (+0x1b4/+0x1cc/+0x1e4/+0x1fc colour, +0x1d0/+0x1ec/+0x200/+0x204 scales) and
// raise three render-flag bits on the flags word @+8.
//
// SIZE 0x103 RE-DERIVED AND CONFIRMED (the recorded value was right): `ret` at 0x00488af2, thirteen `90`
// bytes, next function at the 16-byte-aligned 0x00488b00.
//
// NOT the sInitCObject vein: an EBP frame with only 8 bytes of locals, no String24 constructor, no
// operator new. Those 8 bytes are the float->int scratch and the cRGBA, and they SHARE space -- the float
// temp at [ebp-4] dies and the colour takes the same slot.
//
// FLOAT->INT IS INLINED HERE. The PS2 twin calls a helper (`FloatToInt__Ff(255.0f)`); the PC emits
// `mov [ebp-4],0x437f0000; fld [ebp-4]; fistp [ebp-8]; mov al,[ebp-8]` -- the same bare inline fld/fistp
// idiom already used by cTimerText::ConvertTimeToText and cCharacterBuilderManager. A `__ftol` call would
// be wrong.
//
// THE COLOUR SPLAT IS FOUR BYTE-STORES THAT VC6 COALESCES. The twin writes sixteen individual byte fields
// (+0x1b4..+0x1b7 and so on); the PC builds the 4-byte pattern ONCE in the stack local and then does four
// DWORD stores. Assigning a whole cRGBA value reproduces that; writing the object's bytes one at a time
// would not.
//
// THREE FLAG BLOCKS, AND THEY DIFFER -- read each one: bit 3 carries the never-taken re-test and the
// 0x2000000 follow-up; bits 2 and 1 do not. Same per-block asymmetry as 13w/13x/13y.
void cWeaponOilslick::InitialiseObject()
{
    if ((m_objControl & 0x800000) == 0)
        m_texture = gpRenderer->LoadTexture(
            "game data\\common\\effects\\common\\textures\\oilslick.tga", 0, -1, 1, 1);

    cLegoWeapon::InitialiseObject();   // cLegoWeapon::InitialiseObject 0x00481410

    unsigned char v = (unsigned char)FloatToInt(255.0f);   // PS2 twin: FloatToInt__Ff(255.0f)

    cBGRA c;
    c.a = v;   // byte 3, then bytes 0, 1, 2 -- the OG store order (cBGRA is b,g,r,a)
    c.b = v;
    c.g = v;
    c.r = v;

    // The four records at +0x1b4/+0x1cc/+0x1e4/+0x1fc are a textured quad -- stride 0x18, each
    // `{ cRGBA colour; float u; float v; }`, UVs (0,0) (1,0) (0,1) (1,1). WRITING THEM IN THAT NATURAL
    // PER-VERTEX ORDER SCORES 82.4%: it defeats the zero register and the shared 1.0f constant, costing
    // seven extra instructions. VC6 only groups by value when the source already groups by value, so the
    // stores have to be written grouped -- zeros together, 1.0f together. Measured both ways.
    m_decal.m_material = m_texture;
    m_decal.v[0].m_uv[0].u = 0;
    m_decal.v[1].m_uv[0].u = 1.0f;
    m_decal.v[3].m_uv[0].u = 1.0f;
    m_decal.v[2].m_uv[0].v = 1.0f;
    m_decal.v[3].m_uv[0].v = 1.0f;
    m_decal.v[2].m_uv[0].u = 0;
    m_decal.v[0].m_uv[0].v = 0;
    m_decal.v[1].m_uv[0].v = 0;
    m_decal.m_mode = 5;
    m_decal.v[0].m_colour = c;
    m_decal.v[1].m_colour = c;
    m_decal.v[2].m_colour = c;
    m_decal.v[3].m_colour = c;

    unsigned int *pf = &m_objControl;
    unsigned int fl = *pf;
    if ((fl & 8) != 8) {
        fl |= 8;
        *pf = fl;
        if ((fl & 8) == 0)
            *pf = fl | 0x2000000;
    }
    fl = *pf;
    if ((fl & 4) != 4) {
        fl |= 4;
        *pf = fl;
    }
    fl = *pf;
    if ((fl & 2) != 2) {
        fl |= 2;
        *pf = fl;
    }
}

// cWeaponOilslick::UseWeapon()  (OG 0x00488b20, 0x4f; PS2 0x003613a0) -- wake the object and leave the slick
// behind the racer; nothing to drop it on ends the weapon.
void cWeaponOilslick::UseWeapon()
{
    state = 4;
    f188 = 1;
    unsigned int *ctl = &m_objControl;
    if (*ctl & 4)
        *ctl &= ~4;
    if (*ctl & 8) {
        *ctl &= ~8;
        if ((*ctl & 8) == 0)
            *ctl |= 0x2000000;
    }
    if (DropASplat() == 0)
        DeactivateWeapon();
}
