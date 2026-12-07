// Weapon CorkScrew.cpp — cWeaponCorkScrew. PS2 twin Weapon CorkScrew.cpp / cWeaponCorkScrew. Backend base.

#include "CollisionSystem.h"   // cCollisionSystem::Enable/DisableCollisions @0x004b9850/0x004b9830
#include "WeaponCorkScrew.h"
#include "LegoWeapon.h"       // DisableCollisions (0x4b9830, __cdecl)
#include "SoundInterface.h"   // cSoundInterface::GetSoundSystem + StopSound (slot 15)
#include "Renderer.h"         // cRenderer::UnloadTexture (0x4c0ee0)
extern cRenderer *gpRenderer; // *(cRenderer**)0x00549dfc

#include "RenderContext.h"   // sRenderContext::DrawBatch (slot 0) -- the shared effect-batch entry
#include "Maths.h"           // complete Vector -- GetZOrder takes const Vector*

// cWeaponCorkScrew::Render()  (OG 0x00485110, 0x4d bytes; PS2 0x31d180, primary slot 12) -- run the cObject
// base render unconditionally, then, only while the weapon is in state 3, draw the eight 0x70-byte corkscrew
// segments starting at +0x22c, each depth-sorted by cRenderer::GetZOrder on the position at segment+0x10.
//
// *** THE ROW'S pc_size 0x4e IS OFF BY ONE; THE REAL SIZE IS 0x4d. *** The `ret` is at 0x0048515c, then
// three `90` bytes to the 16-byte-aligned next function at 0x00485160. The row's own pc_size_note says
// "Ends `c3` at 0x0048515d", which is the first PADDING byte, not the `ret`. An over-long size would have
// disassembled that `90` as a spurious trailing `nop` in the OG stream. Second bad size in two ticks.
//
// ONE WALKING POINTER, NOT TWO. The OG advances BOTH esi and edi by 0x70 each iteration, which looks like
// two source pointers. The PS2 twin has a single `iVar3` and passes `iVar3 + 0x10` to GetZOrder -- so the
// second register is VC6 STRENGTH-REDUCING the `+0x10` sub-expression into its own induction variable.
// Writing two pointers in source would be copying the optimiser.
//
// `seg` IS DECLARED BEFORE THE BASE CALL because the OG computes `lea esi,[edi+0x22c]` before
// `call cObject::Render` and keeps it in a callee-saved register across that call -- the twin declares it
// first too.
//
// gpRenderer IS RE-READ TWICE PER ITERATION (once for GetZOrder, once for the device) -- the OG reloads
// 0x00549dfc both times, so neither read is hoisted.
void cWeaponCorkScrew::Render()
{
    sRenderQuad *seg = m_quads;
    cObject::Render();                    // cObject::Render 0x004aa790
    if (m_phase == 3) {
        int i = 0;
        do {
            int z = gpRenderer->GetZOrder(&seg->v[0].pos);
            gpRenderer->device->DrawBatch(3, 0, seg, z);
            i++;
            seg++;
        } while (i < 8);
    }
}
// cWeaponCorkScrew::~cWeaponCorkScrew()  (OG 0x00483b00, 0x12 bytes) — restore both vtables (primary
// 0x005336b4 @+0, secondary 0x00533664 @+0x58) then tail-call (jmp) the cGeneralMobile base dtor 0x004bcea0.
// The body is EMPTY on purpose: all 0x12 bytes are compiler-generated from the class shape, and MSVC
// derives ??_G (0x00483ae0) and the adjustor{88} thunk (0x00485a00) from this one definition.
// auto_inline(off) keeps it out-of-line so ??_G emits a real masked-reloc CALL.
#pragma auto_inline(off)
cWeaponCorkScrew::~cWeaponCorkScrew()
{
}
#pragma auto_inline(on)

// cWeaponCorkScrew::ShutDownObject()  (OG 0x004845b0, 0x10e; slot 7) -- disable this weapon's collision object
// and the +0x208 sub-object's, stop all three sub-objects (slot 7), run the cLegoWeapon base teardown, unload
// the four textures (+0x224..+0x218), scalar-delete the three sub-objects (+0x208/+0x1f8/+0x1f4) if present,
// then stop the four active sounds (+0x5b8..+0x5ac) via the sound system.
void cWeaponCorkScrew::ShutDownObject()
{
    cCollisionSystem::DisableCollisions((cCollisionObject *)m_collObj);
    cCollisionSystem::DisableCollisions((cCollisionObject *)sub208->coll60);
    sub1f8->Stop();
    sub1f4->Stop();
    sub208->Stop();
    ((cLegoWeapon *)this)->cLegoWeapon::ShutDownObject();   // cLegoWeapon::ShutDownObject 0x00451be0 (PS2 0x002e7a40)
    gpRenderer->UnloadTexture(tex224, 1);
    gpRenderer->UnloadTexture(tex220, 1);
    gpRenderer->UnloadTexture(tex21c, 1);
    gpRenderer->UnloadTexture(tex218, 1);
    if (sub208 != 0)
        sub208->Dtor(1);
    if (sub1f8 != 0)
        sub1f8->Dtor(1);
    if (sub1f4 != 0)
        sub1f4->Dtor(1);
    cSoundInterface *snd = cSoundInterface::GetSoundSystem(1);
    snd->SfxRemoveSound((cSoundEffect *)snd5b8);
    snd->SfxRemoveSound((cSoundEffect *)snd5b4);
    snd->SfxRemoveSound((cSoundEffect *)snd5b0);
    snd->SfxRemoveSound((cSoundEffect *)snd5ac);
}

// cWeaponCorkScrew::GetObjectSize()  (OG 0x00483ac0; PS2 cWeaponCorkScrew::GetObjectSize) -- the object size.
int cWeaponCorkScrew::GetObjectSize()
{
    return 0x5bc;
}

// cWeaponCorkScrew::GetTotalWeaponEffectTime()  (OG 0x00483ad0; PS2 cWeaponCorkScrew::GetTotalWeaponEffectTime)
// -- total on-screen time = build-up time + fire time. PS2 returns m_CorkBuildTime + m_CorkFireTime.
float cWeaponCorkScrew::GetTotalWeaponEffectTime()
{
    return g_corkBuildTime + g_corkFireTime;
}

#include "Maths.h"   // Vector::operator*=(const Matrix&) 0x004a4e00, Matrix

extern "C" int rand(void);   // CRT rand (PC 0x0052xxxx thunk)

// The corkscrew's MI SECONDARY base at +0x58. Only slot 6 is vcalled here; it hands back the object's
// current orientation as a Matrix*. Uniquely named so it cannot collide with the other per-TU
// secondary-base views.
struct cCorkSecBase {
    virtual void p00(); virtual void p01(); virtual void p02();
    virtual void p03(); virtual void p04(); virtual void p05();
    virtual Matrix *GetOrientation();   // slot 6 (vtable+0x18)
};

// cWeaponCorkScrew::UpdateEngineEffect()  (OG 0x004852e0, 0x236; PS2
// UpdateEngineEffect__16cWeaponCorkScrewFv 0x31d3c0) -- body-confirmed. Rebuild the eight quads of the
// corkscrew's drill trail.
//
// The trail is a stack of 8 quads (base +0x238, stride 0x70) that taper and recede: the half-width starts
// at 0.75 and shrinks by 0.09 per quad, while the depth starts at -2.0 and recedes by a RANDOMISED step --
// ((rand() & 31) + 16) / 256, drawn ONCE before the loop so every quad in a rebuild shares it.
//
// Each quad writes its texture handle (picked from the +0x218 table by the ring counter >> 1) then four
// corners in the order (-w,+w), (+w,+w), (-w,-w), (+w,-w). Every corner is built in ONE reused stack
// Vector, transformed in place by the object's orientation matrix, and then offset by the object's world
// position (+0x78..+0x80) -- so the transform applies to the local corner offset, not the final point.
//
// LAYOUT NOTE: the quads are reached through a walking float pointer rather than a declared array member.
// 8 * 0x70 from +0x238 would run to +0x5b8, which overlaps the sound handles WeaponCorkScrew.h records at
// +0x5ac..+0x5b8 (from the ShutDownObject reconstruction). Only +0x238..+0x5a0 is actually written here, so
// the two readings are not necessarily in conflict -- but declaring the array would assert a layout this
// function does not prove. Left as offsets; see status.json.
void cWeaponCorkScrew::UpdateEngineEffect()
{
    char *t = (char *)this;
    Matrix m = *((cCorkSecBase *)(t + 0x58))->GetOrientation();

    // SIGNED int, not unsigned: the OG converts with `fild dword`. An unsigned source makes MSVC
    // zero-extend through a 64-bit temp (`fild qword`) and costs 4 bytes of frame with it.
    int r = rand();
    float w = 0.75f;
    int   n = 8;
    float step = (float)((r & 0x1f) + 0x10) * 0.00390625f;
    float *q = (float *)(t + 0x23c);
    float z = -2.0f;
    do {
        float nw = -w;
        q[-1] = *(float *)(t + 0x218 + (*(int *)(t + 0x228) >> 1) * 4);

        Vector v = Vector(nw, w, z);
        v *= m;
        q[0] = v.x + *(float *)(t + 0x78);
        q[1] = v.y + *(float *)(t + 0x7c);
        q[2] = v.z + *(float *)(t + 0x80);

        v = Vector(w, w, z);
        v *= m;
        q[6] = v.x + *(float *)(t + 0x78);
        q[7] = v.y + *(float *)(t + 0x7c);
        q[8] = v.z + *(float *)(t + 0x80);

        v = Vector(nw, nw, z);
        v *= m;
        q[0xc] = v.x + *(float *)(t + 0x78);
        q[0xd] = v.y + *(float *)(t + 0x7c);
        q[0xe] = v.z + *(float *)(t + 0x80);

        v = Vector(w, nw, z);
        v *= m;
        n--;
        q[0x12] = v.x + *(float *)(t + 0x78);
        q[0x13] = v.y + *(float *)(t + 0x7c);
        z = z - step;
        q[0x14] = v.z + *(float *)(t + 0x80);
        w = w - 0.09f;
        q = q + 0x1c;
    } while (n != 0);

    int idx = *(int *)(t + 0x228) + 1;
    *(int *)(t + 0x228) = idx;
    if (idx == 8)
        *(int *)(t + 0x228) = 0;
}

#include "CollisionSystem.h"   // cCollisionInfo / cAtomPhysics::m_owner
#include "String24.h"
extern String24 LRMSG_HitByCorkScrew;   // 0x00576fc8 "HIT BY CORK SCREW" (LegoObjectMessages.cpp)

// cWeaponCorkScrew::CollisionCallBack(cCollisionInfo*, cPhysicsCollInfo&)
//   (OG 0x00485980, 0xd bytes; PS2 0x0031dbf0, 12 bytes)
//
// Override of cMobilePhysics slot 15, so `this` arrives as the +0x58 subobject: the retail store at
// [ecx+0x14c] is m_collided (+0x1a4), immediately after the state field @+0x1a0 that Render keys off.
// BOTH PARAMETERS ARE UNREAD by the OG -- `ret 8` is the whole arity evidence, and it matches the
// oracle's FP14cCollisionInfoR16cPhysicsCollInfo (pointer + reference).
void cWeaponCorkScrew::CollisionCallBack(cCollisionInfo *, cPhysicsCollInfo &)
{
    m_collided = 1;
}

// cWeaponCorkScrew::PreventCollisionImpulse(cCollisionInfo*)
//   (OG 0x00485990, 0x4d bytes; PS2 0x0031dc00, 132 bytes)
//
// Override of cMobilePhysics slot 13 (`this` = +0x58 subobject; the retail `-0x58`s are the conversions
// of `this` to the weapon object). Of the two colliding bodies take the owner that is NOT this weapon and
// send it LRMSG_HitByCorkScrew; then, if that owner's physics body is mobile, let the impulse through
// unless its immobile bit (cAtomPhysics::flags bit 0) is set.
//
// ORDER DIFFERS FROM THE ICESPIKES TWIN: that one gates FIRST and notifies second; this one notifies
// unconditionally and gates after. The physics pointer is RE-READ for the flag test (the OG loads it
// twice). `ret 4`; both exits set eax explicitly, so the return is int.
int cWeaponCorkScrew::PreventCollisionImpulse(cCollisionInfo *info)
{
    cObject *other = info->bodyA->m_owner;
    if (this == other)
        other = info->bodyB->m_owner;

    other->ProcessMessage(LRMSG_HitByCorkScrew, this);

    // RESIDUAL (91.8%, 30.11.2026): retail tests the flag as `mov edx,[ecx+12]; not dl; movsx eax,dl;
    // and eax,1` -- a dword load whose low BYTE is inverted. Every spelling tried (casts to signed char,
    // by-value inline helpers, the PS2 twin's `bool r = false; if (..) r = (flags & 1) == 0`) makes VC6
    // narrow to a byte load or use sete. Likely a bitfield or char-returning accessor not yet modelled.
    if (other->m_physics->IsMobile(0))
        return !(other->m_physics->flags & 1);
    return 0;
}
