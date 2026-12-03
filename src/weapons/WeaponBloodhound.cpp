// Weapon Bloodhound.cpp — cWeaponBloodhound. PS2 twin Weapon Bloodhound.cpp / cWeaponBloodhound. Backend base.

#include "WeaponBloodhound.h"
#include "LegoRacer.h"   // cLegoRacer::GetEdgeControlData (0x44a520) + IsStealthy (0x44b0a0)
#include "GameData.h"    // gpRaceData @0x0053e3c0 (player list: count @+0x18, racer* array @+0x28, stride 4)

extern char *g_effectsManager;   // 0x0055449c  [class cEffectsManager attested, Effects Manager.cpp]

// cWeaponBloodhound::CheckForTargettingChange(int)  (OG 0x004827c0, 295B; PS2 0x003235b0) -- retarget the
// bloodhound at the racer in the next occupied lane. Determine a scan direction (`a`): forced to -1 when there
// is no current target or the caller passed non-zero or the launcher's edge-control has the reverse bit (0x80);
// forced to +1 only when the forward bit (0x100) is set; else (control neutral) abort. Then, starting from the
// current lane (target's, or the launcher's, +0x120->+0x3c), step lane by `a` (wrapping 1..playerCount) and, for
// each stepped-to lane, scan the race's racer array (@gpRaceData+0x28, count @+0x18) for the racer in that lane;
// the first one that is not the launcher, is targettable (+0xdc==1) and is not stealthy becomes the new target
// (+0x4cc). Bounded by two counters so it never loops past the racer count.
//
// REIMPLEMENTED (not blessed): behaviourally exact and BYTE-IDENTICAL for the ~37-instruction prologue+filter
// (verified by hand: dumpbin of our obj matches the Ghidra listing 0x4827c0..0x482852 exactly). The residual is
// a register-COLOURING cascade in the lane-scan loop: the OG keeps the outer countdown in ECX and the reloaded
// player-count in EAX; MSVC here colours the countdown into EAX and the count into EDX (reordering `lane+=a`
// ahead of the count read already flipped the direction reg `a` into EDX to match).
// TOOL-VERIFIABLE SINCE 2026-10-20 -- this paragraph's earlier "CANNOT be tooling-verified" claim is
// SUPERSEDED. The whole-exe sweep slice for this entry IS still misaligned (the switch table at 0x004827a8
// eats the entry byte 0x83), but the sanctioned NON-SWEEP slice source now exists:
// src/weapons/goldens/cWeaponBloodhound.CheckForTargettingChange.og.lst -- 94 insns, 0x004827c0..0x004828e7,
// retail bytes, re-phased by nop-filling the DATA gap OUTSIDE the body. Measured against it at the pinned
// base + "/nologo /c /O2 /Gd /Gy- /GF- /Zl": og=94 ours=90 counts-agree=no, skeleton 78.3%,
// register-normalized 78.3%, control-flow 90.2%, FIRST DIVERGENCE = OG #43 `mov ecx,eax`. Read that pair
// together: the register-normalized score does NOT beat the skeleton score, so the residual is NOT pure
// register colouring -- the countdown/player-count register ROLES and the lane-scan loop SHAPE both differ.
// No golden, no bless. Packet:
// docs/evidence/Weapon Bloodhound.cpp/evidence-004827c0-og-lst-slice-2026-10-20.md
void cWeaponBloodhound::CheckForTargettingChange(int a)
{
    char *t = (char *)this;
    int dir;
    if (*(int *)(t + 0x4cc) == 0) {
        dir = 1;
    } else {
        dir = a;
        if (a == 0 && gpRaceData->m_numRacers <= 2)
            return;
    }
    int flags = *(int *)((char *)((cLegoRacer *)*(void **)(t + 0x190))->GetEdgeControlData(0) + 4);
    if (dir != 0 || (flags & 0x80))
        a = -1;
    else if ((flags & 0x100) == 0)
        return;
    else
        a = 1;

    int lane;
    if (*(int *)(t + 0x4cc) != 0)
        lane = *(int *)(*(int *)(*(int *)(t + 0x4cc) + 0x120) + 0x3c);
    else
        lane = *(int *)(*(int *)(*(int *)(t + 0x190) + 0x120) + 0x3c);

    int local_c = gpRaceData->m_numRacers;
    int cnt = gpRaceData->m_numRacers;
    do {
        lane += a;
        int pc = gpRaceData->m_numRacers;
        if (lane < 1)
            lane = pc;
        else if (lane > pc)
            lane = 1;
        cnt--;
        int i = 0;
        if (pc > 0) {
            int *racers = (int *)gpRaceData->m_racers;
            do {
                int racer = racers[i];
                if (*(int *)(*(int *)(racer + 0x120) + 0x3c) == lane) {
                    if (racer != *(int *)(t + 0x190) && *(int *)(racer + 0xdc) == 1
                        && ((cLegoRacer *)racer)->IsStealthy() == 0) {
                        *(int *)(t + 0x4cc) = racer;
                        return;
                    }
                    local_c--;
                    break;
                }
                i++;
            } while (i < pc);
        }
    } while (local_c >= 0 && cnt >= 0);
}

// cWeaponBloodhound::ActivateWeapon(cLegoRacer*)  (OG 0x00482180, 0x47 bytes; PS2 0x00322d80) — run the
// cLegoWeapon base activate, cache the launcher object's collision handle (@+0x190 ->+0x60) into @+0xf4,
// clear @+0x4cc, arm the targetting flag @+0x188 = 1, kick a targetting-change check, then reset @+0x1e8 = -1.
// Body-confirmed == PS2 ActivateWeapon (identical stores + order; PC offsets == PS2, no ABI shift).
void cWeaponBloodhound::ActivateWeapon(cLegoRacer *racer)
{
    cLegoWeapon::ActivateWeapon(racer);
    *(int *)((char *)this + 0xf4) = *(int *)(*(char **)((char *)this + 0x190) + 0x60);
    *(int *)((char *)this + 0x4cc) = 0;
    *(int *)((char *)this + 0x188) = 1;
    CheckForTargettingChange(1);
    *(int *)((char *)this + 0x1e8) = -1;
}

// cWeaponBloodhound::DeactivateWeapon()  (OG 0x00482380, 0x78; PS2 DeactivateWeapon__17cWeaponBloodhoundFv) --
// set the two weapon flags, stop the trail effect (slot 14), free the tracked particle if any, clear +0x4cc,
// then run the cLegoWeapon base deactivate.
void cWeaponBloodhound::DeactivateWeapon()
{
    // THE FLAG PROLOGUE MUST GO THROUGH A CACHED LOCAL, NOT THE MEMORY LVALUE. The previous body wrote
    // `if ((*f & 8) != 8) { *f |= 8; if ((*f & 8) != 8) *f |= 0x2000000; }` and scored 69.4%, with the note
    // blaming the vendored VC6 for eliminating the inner branch as provably false. It is not the toolchain:
    // reading and writing through `*f` lets VC6 track the value in memory and fold the re-test, while a
    // cached `unsigned int f` reproduces the OG's `or al,8; test al,8; mov [esi+8],eax; jnz` exactly.
    // Same correction as ticks 13v/13w/13x -- fourth instance of this floor class, fourth byte match.
    // Note the SECOND block carries NO re-test (`or al,2; mov [esi+8],eax`, fall through): per-block, always.
    unsigned int *pf = (unsigned int *)((char *)this + 8);
    unsigned int f = *pf;
    if ((f & 8) != 8) {
        f |= 8;
        *pf = f;
        if ((f & 8) == 0)
            *pf = f | 0x2000000;
    }
    f = *pf;
    if ((f & 2) != 2) {
        f |= 2;
        *pf = f;
    }
    ((cBHEffect *)*(void **)((char *)this + 0x4e8))->Stop();
    if (*(int *)((char *)this + 0x1e8) != -1) {
        ((cBHParticleMgr *)*(void **)(g_effectsManager + 0x84))->FreeParticleSlot(*(int *)((char *)this + 0x1e8));
        *(int *)((char *)this + 0x1e8) = -1;
    }
    *(int *)((char *)this + 0x4cc) = 0;
    cLegoWeapon::DeactivateWeapon();
}

// cWeaponBloodhound::GetObjectSize()  (OG 0x004819d0; PS2 cWeaponBloodhound::GetObjectSize) -- the object size.
int cWeaponBloodhound::GetObjectSize()
{
    return 0x4f0;
}

// cWeaponBloodhound::GetTotalWeaponEffectTime()  (OG 0x004819e0; PS2 cWeaponBloodhound::GetTotalWeaponEffectTime) -- sum of the effect-time
// components (1 static float). Names from SLES; addresses are relocs (masked).
float cWeaponBloodhound::GetTotalWeaponEffectTime()
{
    return m_LaunchTime;
}

// cWeaponBloodhound::ShutDownObject()  (OG 0x00482100, PS2 0x00322cd0, vtable slot 7) — un-shadow the weapon's
// render object (@+0x48), run the cLegoWeapon base teardown, stop the 3 tracking sounds (@+0x4ec/+0x4e8/+0x4e4),
// then unload the 3 tracking textures (@+0x4c0/+0x4bc/+0x4b8, high index first).
void cWeaponBloodhound::ShutDownObject()
{
    ((cRenderObject *)((void *)this->cObject::m_renderObject))->SetShadowable(0, 0, 1);
    ((cLegoWeapon *)this)->ShutDownObject();   // cLegoWeapon::ShutDownObject 0x00451be0 (PS2 0x002e7a40)
    cSoundInterface *ss = cSoundInterface::GetSoundSystem(1);
    ss->StopSound(*(int *)((char *)this + 0x4ec));
    ss->StopSound(*(int *)((char *)this + 0x4e8));
    ss->StopSound(*(int *)((char *)this + 0x4e4));
    int *p = (int *)((char *)this + 0x4c0);
    int i = 3;
    do {
        gpRenderer->UnloadTexture(*p, 1);
        --p;
        --i;
    } while (i != 0);
}

#include "Maths.h"   // Vector

extern float g_1pt5_52fa70;    // 0x0052fa70 (= 1.5f) -- how far ABOVE the target to aim
extern float g_three52f440;   // 0x0052f440 (= 3.0f) -- squared hit radius
extern int   DAT_00576fe0;    // 0x00576fe0 -- passed to the target on impact

// [inferred] the targeted racer's position source: an MI secondary base embedded at +0x58 of the
// object at target+0x1e8 (its own vptr lives there); slot 5 (vtable +0x14) returns the position.
struct cBhPosSource {
    virtual void v0() {}
    virtual void v1() {}
    virtual void v2() {}
    virtual void v3() {}
    virtual void v4() {}
    virtual float *GetPosition();   // slot 5 (vtable +0x14)
};

// [inferred] the target itself (+0x4cc): slot 15 (vtable +0x3c) takes the hit.
struct cBhTarget {
    virtual void v00() {}
    virtual void v01() {}
    virtual void v02() {}
    virtual void v03() {}
    virtual void v04() {}
    virtual void v05() {}
    virtual void v06() {}
    virtual void v07() {}
    virtual void v08() {}
    virtual void v09() {}
    virtual void v10() {}
    virtual void v11() {}
    virtual void v12() {}
    virtual void v13() {}
    virtual void v14() {}
    virtual void TakeHit(void *what, void *from);   // slot 15 (vtable +0x3c)
};

// **`Vector d = aim;` PLUS COMPOUND `-=` IS LOAD-BEARING — DO NOT REWRITE IT COMPONENT-WISE.** The OG
// STRUCT-COPIES aim into a second stack Vector (`mov eax,[esp+8]`/`mov ecx,[esp+12]`/`mov edx,[esp+4]` ->
// `[esp+20]`/`[esp+24]`/`[esp+16]`) and subtracts in place; that copy IS the second of the OG's two stack
// Vectors (24 bytes of frame). Building `d` component-wise from `aim - field` keeps it in registers and
// scores 76.8 against 90.1 for this form (measured 24s, base). A NAMED Vector for the DIFFERENCE does not
// work — the copy must be OF `aim`.
// cWeaponBloodhound::AttackTarget()  (OG 0x00483030, 0xd2; PS2 AttackTarget__17cWeaponBloodhoundFv
// 0x3240a0) -- body-confirmed. With no target, report done (1). Otherwise aim 1.5 units above the
// target's position, steer there via FlyTowardsPoint, and if the bloodhound is now within a squared
// distance of 3.0 of that aim point, switch to state 5 and deliver the hit. Returns 0 while flying.
int cWeaponBloodhound::AttackTarget()
{
    if (*(int *)((char *)this + 0x4cc) == 0)
        return 1;
    int    obj = *(int *)(*(int *)((char *)this + 0x4cc) + 0x1e8);
    float *tp  = ((cBhPosSource *)(obj + 0x58))->GetPosition();
    Vector aim = *(const Vector *)tp;
    aim.y = aim.y + g_1pt5_52fa70;
    FlyTowardsPoint(aim, 1);
    Vector d = aim;
    d.x -= *(float *)((char *)this + 0x78);
    d.y -= *(float *)((char *)this + 0x7c);
    d.z -= *(float *)((char *)this + 0x80);
    if (d.x * d.x + d.y * d.y + d.z * d.z < g_three52f440) {
        *(int *)((char *)this + 0x188) = 5;
        (*(cBhTarget **)((char *)this + 0x4cc))->TakeHit(&DAT_00576fe0, this);
    }
    return 0;
}


// cWeaponBloodhound::cWeaponBloodhound(sInitLegoWeapon*) -- DOCUMENTED FLOOR, models no reconstructed OG
// body. Its only job is to force MSVC to emit cWeaponBloodhound's vtable so the two `@88@` adjustor thunks
// (0x00483510 / 0x00483520) exist to be matched; a converted base class alone emits nothing.
// Arg form ATTESTED by LR2.MAP: __ct__17cWeaponBloodhoundFP15sInitLegoWeapon (a POINTER).
// auto_inline(off) keeps /O2 from folding it into anything byte-matched in this TU.
#pragma auto_inline(off)
cWeaponBloodhound::cWeaponBloodhound(sInitLegoWeapon *init)
    : cLegoWeapon(init)
{
}
#pragma auto_inline(on)

// ---- cWeaponBloodhound's SECONDARY collision interface ------------------------------------------
// OG 0x00483460 (0x60, `ret 8`); PS2 cWeaponBloodhound::CollisionCallBack(cCollisionInfo*,cPhysicsCollInfo&).
// Override of the cMobilePhysics slot-15 virtual, so `this` is the +0x58 subobject: the retail
// `-0x58`s are `this` as the weapon, and `[this+0x130]` is cLegoWeapon::f188 (+0x188).
// Unless the other party is the current terrain, a body in physics group 1..1023 is ignored; otherwise
// latch f188 = 5 and tell the party it was HIT BY BLOODHOUND. GetPhysicsGroup is cAtomPhysics slot 1,
// called twice (retail re-dispatches; it is not CSE-able across a virtual call).
#include "CollisionSystem.h"   // cCollisionInfo / cAtomPhysics::m_owner
#include "StoryControl.h"      // sRaceData::m_terrain (gpRaceData+0x48)
extern String24 LRMSG_HitByBloodhound;   // 0x00576fe0 "HIT BY BLOODHOUND"

void cWeaponBloodhound::CollisionCallBack(cCollisionInfo *info, cPhysicsCollInfo &)
{
    cObject *other = info->bodyA->m_owner;
    if (this == other)
        other = info->bodyB->m_owner;
    if (other != RaceData()->m_terrain) {
        if (other->m_physics->GetPhysicsGroup() != 0) {
            if (other->m_physics->GetPhysicsGroup() < 1024)
                return;
        }
    }
    f188 = 5;
    other->ProcessMessage(LRMSG_HitByBloodhound, this);
}
