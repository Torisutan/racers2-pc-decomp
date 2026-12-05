// Car AI.cpp - cCarAIObject. PS2 twin Car AI.cpp / cCarAIObject. Backend base.

#include "CarAI.h"
#include "AISystem.h"   // cAISupervisor::FindWhereIAm (cross-TU call target)
#include "Maths.h"      // Vector, Quaternion::CreateLineOfSightOri
#include "Random.h"     // cRandomWrapper::GetRandomWrapper (UseNemesis inlines its LCG)
#include "LegoCar.h"    // cLegoCar -- the driven mobile (racer back-link @+0x1bc, MrHatesHatesYouAll)
#include "LegoRacer.h"
#include "RaceData.h"
#include <math.h>
// Local externs rather than IntConstants.h / WeaponNemesis.h: a same-name/same-type declaration
// mangles identically, so it costs no symbol and avoids a header that redefines placement new here.
extern int   DAT_005320b4;   // 0x005320b4 = 0.1f as a bit pattern (IntConstants.cpp)
extern float m_GrowTime;     // 0x00533838  cWeaponNemesis::m_GrowTime (PoolConstants.cpp)

// cCarAIObject::InitialiseObject (OG 0x00455d60): initialise the engine object, then reset this AI.
void cCarAIObject::objSlot4()
{
    cObject::InitialiseObject();
    ResetObject();
}

// One entry of the heading triple-array the sub-object's slot 6 returns. Layout INFERRED from the two
// call sites only (TODO T1 -- no oracle name for the class or the fields): UpdateObject reads dwords
// +0x04/+0x10/+0x1c from one entry and +0x08/+0x14/+0x20 from the next, i.e. three 12-byte records of
// {int, float, float} (a quad per axis). Stride is NOT exercised -- only the two offsets are.
struct sCarAIHeading {
    int   _00;
    float f04, f08;
    int   _0C;
    float f10, f14;
    int   _18;
    float f1c, f20;
};

// Polymorphic sub-object embedded at (mobile + 0x58); vtable slot 5 (@+0x14) returns the world position.
// Placeholder-virtual view -- slots 5/6/7 are exercised (position, heading triple array, orientation).
// [inferred method names]
struct cCarAIPerceptionView {
    virtual void vs0(); virtual void vs1(); virtual void vs2();
    virtual void vs3(); virtual void vs4();
    virtual const Vector &GetPosition();            // slot 5 (byte offset 0x14)
    virtual const sCarAIHeading *GetHeading();      // slot 6 (byte offset 0x18)
    virtual const Quaternion *GetOri();             // slot 7 (byte offset 0x1c)
};
// The mobile object (this->m58): a 0x58-byte head then the perception view as a secondary base, so a virtual
// call through the mobile pointer dispatches via base+0x58 -- matching the OG's `[d+0x58]` addressing.
struct sCarAIMobileHead { virtual void h0(); char _pad[0x54]; };   // own vtable@0 + pad => 0x58 bytes
struct cCarAIMobile : sCarAIMobileHead, cCarAIPerceptionView {};    // perception secondary base @ +0x58

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

// AI tuning globals (PC reads these; the PS2 build folds them into the literal `x + 0.75`). [inferred names]
extern float g_one532084;   // scale factor (== 1.0 at runtime)  [inferred]
extern float g_pt75_52f498;   // corkscrew lead offset (== 0.75 at runtime)  [inferred]
extern float g_pt05_52fae0;   // rage-decay step (== 0.05 at runtime)  [inferred]
#include "BuilderCommon.h"   // g_one52f2d0 @0x0052f2d0 (same float; DAT_ was a dup)
extern int   DAT_005320b4;   // stealth power value (float bits 0.1f; copied as a 4-byte int store)  [inferred]
extern float g_two52f8a4;   // stuck-recovery height offset (== 2.0 at runtime)  [inferred]
#include "RaceControl.h"   // cRaceManager @0x00554474 -- CarAI called it a "session object
                          // pointer (state @+0x58)", which is cRaceManager's own +0x58 state.

// The 0x005544a4 singleton is cWeaponsManager (see WeaponsManager.h). Slot 15 (byte 0x3c) is the
// cObject virtual ProcessMessage(String24&, void*) -- ATTESTED by LR2.MAP as
// cWeaponsManager::ProcessMessage (PS2 0x002e15e0). The old reading here called it a debug `Print`
// with `format string` globals; both globals are in fact runtime-constructed String24 message names
// (0x00576ff8 is also referenced from cWeaponsManager's own code at 0x00490009), and the packet is
// the message payload. A cast-only slot view -- it declares no global, so it adds no symbol.
struct cWeaponsMgrMsgView {
    virtual void s0() {}  virtual void s1() {}  virtual void s2() {}  virtual void s3() {}
    virtual void s4() {}  virtual void s5() {}  virtual void s6() {}  virtual void s7() {}
    virtual void s8() {}  virtual void s9() {}  virtual void s10() {} virtual void s11() {}
    virtual void s12() {} virtual void s13() {} virtual void s14() {}
    virtual void ProcessMessage(const String24 *msg, void *payload);   // slot 15 (0x3c)
};
#include "String24.h"   // the attested first parameter type
#include "WeaponsManager.h"   // cWeaponsManager + g_weaponsManager @0x005544a4
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)
extern String24 DAT_00576ff8;   // runtime-constructed message name [name unattested]
extern String24 DAT_00577010;   // runtime-constructed message name [name unattested]

// cCarAIObject::GetObjectSize()  (OG 0x00455ce0; PS2 cCarAIObject::GetObjectSize) -- the object size.
int cCarAIObject::GetObjectSize()
{
    return 0x32c;
}

// cRegisterCarAIObject::MakeGameObj(int, void*)  (OG 0x00455c70, 0x25 bytes) — allocate a cCarAIObject (0x32c
// = its GetObjectSize) and construct from init data; null on alloc fail. Correlated to PS2 by unique size 0x32c.
void *cRegisterCarAIObject::MakeGameObj(int version, void *initData)
{
    cCarAIObject *obj = (cCarAIObject *)::operator new(0x32c);
    if (obj != 0)
        return new (obj) cCarAIObject(*(sInitCarAIObject *)initData);
    return 0;
}

// cCarAIObject::IsTrackAIIsCrapAt()  (OG 0x00458680, 0x2b bytes; PS2 0x27fc30) -- static; true only when the
// story session (the pointer @0x53e3c0) reports mode +8==6, sub-mode +0xc in {2,4}, and stage +0x10==5.
// Body-confirmed == PS2 cCarAIObject::IsTrackAIIsCrapAt (PS2 reads the object gp-relative; PC via the pointer).
int cCarAIObject::IsTrackAIIsCrapAt()
{
    sRaceData *g = RaceData();
    if (g->m_gameMode != 6)
        return 0;
    if (g->m_world != 2 && g->m_world != 4)
        return 0;
    return g->m_track == 5;
}

// cCarAIObject::UseCorkscrew(int)  (OG 0x00458fe0, 0x56 bytes; PS2 0x280960) -- fire the standard projectile
// bookkeeping, then (when `use` set and the corkscrew flag bit 8 clear) if the AI is far enough ahead of its
// target (scaled distance + lead < limit) latch flag bit 8 and store 1.0f at +0x2e4. Body-confirmed == PS2.
// FLOOR (REIMPLEMENTED, no golden): 87.5% skeleton, 100% control-flow, FP correct. Residual is a reg-alloc
// artifact -- the OG hoists the mask 8 into CL (survives the `fnstsw ax` clobber) and reloads the flag byte into
// AL; no source shape or backend (base/sp5/rtm/pack) reproduces the cross-block constant-in-register hoist.
void cCarAIObject::UseCorkscrew(int use)
{
    StandardProjectileUsage();
    if (use != 0 && (*(unsigned char *)((char *)this + 0x5d) & 8) == 0 &&
        g_one532084 * *(float *)((char *)this + 0x244) + g_one532084 * g_pt75_52f498 <
            *(float *)((char *)this + 0x2e0)) {
        *(unsigned char *)((char *)this + 0x5d) |= 8;
        *(unsigned int *)((char *)this + 0x2e4) = 0x3f800000;
    }
}

// cCarAIObject::SwitchingToAIControl()  (OG 0x00458cf0, 0x7d bytes; PS2 0x280500) -- when the AI supervisor
// (@+0x60) has registered sections and a current section (@+0x68) exists, snapshot the section/index into
// +0x270/+0x274, re-localise via cAISupervisor::FindWhereIAm using the mobile's perception position, then
// reset the AI-control latches (+0x2c8/+0x2b0 = 1, +0x26c = 0) and zero the +0x74..+0x1f4 path buffer.
// Body-confirmed == PS2 SwitchingToAIControl (PC vtable/slot offsets differ from PS2; PC wins).
void cCarAIObject::SwitchingToAIControl()
{
    if (0 < m_supervisor->m_i58 && m_section != 0) {
        m_prevSection = m_section;
        m_prevSectionNode = m_sectionNode;
        cCarAIMobile *mobile = (cCarAIMobile *)m_mobile;
        const Vector &pos = mobile->GetPosition();
        m_supervisor->FindWhereIAm(&m_section, &m_sectionNode, pos);
    }
    m_state = 1;
    m_forwards = 1;
    m_cutSceneState = 0;
    for (sAITargetSlot *p = m_targets; p != &m_targets[32]; p++) {
        p->a = 0;
        p->b = 0;
        p->c = 0;
    }
    m_numTargets = 0;
}

// cCarAIObject::MrHatesHatesYouAll()  (OG 0x00459460, 0x8d bytes; PS2 0x280f30) -- when the mobile's state
// bitfield (@+8, bits [13..] == 3) marks the "nemesis" case, emit two debug messages, then decay the rage
// timer (@+0x320) by 0.05 and clamp it up to 1.0 (also clearing @+0x31c). Body-confirmed == PS2.
void cCarAIObject::MrHatesHatesYouAll()
{
    // The driven mobile is the AI's cLegoCar (racer back-link @+0x1bc); the type test reads the cObject
    // control word's bits 13.. (object category 3).
    cLegoCar *mobile = (cLegoCar *)m_mobile;
    if ((unsigned char)(mobile->m_objControl >> 0xd) == 3) {
        void *packet[2];
        packet[0] = mobile->racer;
        packet[1] = (void *)8;
        ((cWeaponsMgrMsgView *)gTheGameManager.m_weaponsMgr)->ProcessMessage(&DAT_00576ff8, (void *)packet);
        ((cWeaponsMgrMsgView *)gTheGameManager.m_weaponsMgr)->ProcessMessage(&DAT_00577010,
                            ((cLegoCar *)m_mobile)->racer);
    }
    float x = m_rageLimit - g_pt05_52fae0;
    m_rageBits = 0;
    m_rageLimit = x;
    if (x < g_one52f2d0)
        m_rageLimitBits = 0x3f800000;
}

// cCarAIObject::UseStealth(int)  (OG 0x00459040, 0x70 bytes; PS2 0x2809f0) -- when `use` is clear just latch
// the stealth flag (bit 8) + store the stealth power (@+0x2e4). Otherwise scan the current section list
// (@+0x1f4 count, elements @+0x74 stride 0xc) and, on the first entry whose state bitfield ((.+8 >> 0xd) & 0xff)
// is 3 or 4, latch + store and break out. Body-confirmed == PS2.
// FLOOR (REIMPLEMENTED, no golden): 98.6% skeleton, 100% control-flow. The only residual is a single redundant
// `mov esi,[this+0x1f4]` reload the OG keeps in the found branch; every source shape (cached local / PS2-style
// member reads / volatile) and backend (base/sp5/rtm/pack) has MSVC CSE it away against the loop-entry read.
void cCarAIObject::UseStealth(int use)
{
    if (use == 0) {
        *(unsigned char *)((char *)this + 0x5d) |= 8;
        *(int *)((char *)this + 0x2e4) = DAT_005320b4;
        return;
    }
    int i = 0;
    if (0 < *(int *)((char *)this + 0x1f4)) {
        do {
            unsigned int v = *(unsigned int *)(*(int *)(*(int *)((char *)this + 0x7c + i * 0xc) + 4) + 8)
                             >> 0xd & 0xff;
            if (v == 3 || v == 4) {
                *(unsigned char *)((char *)this + 0x5d) |= 8;
                *(int *)((char *)this + 0x2e4) = DAT_005320b4;
                i = *(int *)((char *)this + 0x1f4);
            }
            i = i + 1;
        } while (i < *(int *)((char *)this + 0x1f4));
    }
}

// cCarAIObject::UpdateLockedState()  (OG 0x00458d70, 0x4d bytes; PS2 0x2805b0) -- while the AI is in a locked
// path-follow state (@+0x2c8 == 1 or 3), scan the section list (@+0x74 stride 0xc) for the target section
// (@+0x284); if it is NOT present, drop back to state 1 and clear @+0x26c. Body-confirmed == PS2.
void cCarAIObject::UpdateLockedState()
{
    int notFound = 1;
    int n;
    if ((m_state == 1 || m_state == 3) && (n = m_numTargets - 1) > 0) {
        cAtomPhysics *target = m_tracked;
        sAITargetSlot *p = m_targets;
        do {
            if (p->c == target)
                notFound = 0;
            p++;
            n = n - 1;
        } while (n != 0);
        if (notFound == 0) {
            m_cutSceneState = 0;
            m_state = 1;
        }
    }
}

// cCarAIObject::IAmStuckHelpMe()  (OG 0x00458540, 0x131 bytes; PS2 0x27fae0) -- in campaign mode (global
// @0x554450 == 4) with a valid supervisor/section and the session state (@0x554474 +0x58) in [2,6], teleport
// the car onto the current section node: copy its position (@+0x1fc, raised 2.0 in Y), build a line-of-sight
// orientation from the node's direction (negated when @+0x2b0 clear) into the quaternion @+0x208, flag the
// snap (@+0x318), issue the "start following" virtual (slot 24), and lock state (@+0x2c8=1, @+0x2d8=0).
// Body-confirmed == PS2.
void cCarAIObject::IAmStuckHelpMe()
{
    int a = gTheGameManager.m_raceMgr->m_state;
    if (gTheGameManager.m_gameMode == 4 && 0 < m_supervisor->m_i58 &&
        m_section != 0 && a >= 2 && a <= 6) {
        cAISection::sAINode *node = &m_section->m_nodes[m_sectionNode];
        m_spawnPos = node->pos;
        float y = m_spawnPos.y;
        m_spawnPos.y = y + g_two52f8a4;
        Vector dir = node->dir;
        if (m_forwards == 0) {
            dir.x = -dir.x;
            dir.y = -dir.y;
            dir.z = -dir.z;
        }
        Vector up(0.0f, 1.0f, 0.0f);
        Vector zero(0.0f, 0.0f, 0.0f);
        m_spawnOri.CreateLineOfSightOri(dir, zero, up, 0);
        m_snapped = 1;
        PinkMe();
        m_state = 1;
        m_stuckTimerBits = 0;
    }
}

// cCarAIObject::EndCutScene()  (OG 0x00455cf0, 0x15 bytes; PS2 `EndCutScene__12cCarAIObjectFv` 0x281400,
// 16B; vtable slot 6 at 0x005321e8) -- leave the cut-scene: set +0x2c8 and clear the shared cut-scene
// sub-state +0x26c.
//
// **THIS IS NOT A DUPLICATE OF cLegoAIObject::EndCutScene 0x004534b0 BELOW.** The two are the same shape
// and the same 0x15 bytes, which is exactly why the distinction has to be stated: this one stores to
// **+0x2c8**, the other to **+0x260**, and both clear +0x26c. They are two separate PS2 symbols at two
// separate addresses (0x281400 vs 0x281490) on two different classes, so this is a genuine sibling pair,
// NOT an ICF alias.
//
// ANCHOR: PS2 address order is 1:1 with the PC here -- GetObjectSize (0x2813f0 / 0x00455ce0) ->
// EndCutScene (0x281400 / 0x00455cf0) -> HasAIReachedTarget (0x281410 / 0x00455d10). Containment holds
// too: both rowed neighbours are src/ai/CarAI.cpp.
//
// EXTENT: NO leading filler (GetObjectSize ends exactly at 0x00455cf0); ends `c3` at +0x14; 11 bytes of
// 0x90 follow before HasAIReachedTarget at 0x00455d10.
void cCarAIObject::EndCutScene()
{
    m_state = 1;
    m_cutSceneState = 0;
}

// cLegoAIObject::EndCutScene()  (OG 0x004534b0, 0x15 bytes; PS2 0x00281490) — leave the AI cut-scene: mark it
// finished (+0x260 = 1) and clear the cut-scene sub-state (+0x26c = 0).
void cLegoAIObject::EndCutScene()
{
    m_cutSceneDone = 1;
    m_cutSceneState = 0;
}

// cLegoAIObject::HasAIReachedTarget()  (OG 0x00455d10, 0x7 bytes; PS2 0x002814a0) — return the "AI reached its
// target" flag stored @+0x2a4.
int cLegoAIObject::HasAIReachedTarget()
{
    return m_reachedTarget;
}

// cCarAIObject::UseBloodhound(int use)  (OG 0x00458fc0, 0x16 bytes; PS2 0x00280940) — flag the bloodhound weapon
// as in-use (state bit @+0x5d |= 8) and arm its 0.1s usage timer (@+0x2e4). The `use` arg is unused.
void cCarAIObject::UseBloodhound(int use)
{
    m_control.m_buttons[1] |= 8;
    m_weaponTimerBits = DAT_005320b4;
}

// cCarAIObject::UseNemesis(int)  (OG 0x004590b0, 0xa2 bytes; PS2 0x280aa0 UseNemesis__12cCarAIObjectFi)
// Arm the nemesis weapon when the AI holds one (+0x308): set bit 3 of the flag byte @+0x5d, then schedule
// the release time into +0x2e4. With `fire` clear that is a flat 0.1f; otherwise it is
// (m_GrowTime - 1.0f) + v*4.0f, where v is a random value in [-range, +range] and range = 1.0f - (+0x24c).
// BODY-CONFIRMED vs the PS2 twin, which also shows what the PC INLINES: the twin calls
// rand__11cRandqfloatFv, while the PC expands the LCG in place -- state = mult*state + inc, then the
// mantissa trick (mask & state) | bias reinterpreted as a float in [1,2). Reproduced with the same
// unsigned-int indexing + union idiom Random.h prescribes and cScriptActor::SetNextExpression already uses.
// The 0.1f store is an INTEGER move of the bit pattern (IntConstants' DAT_005320b4), matching the OG.
// CONSTANT NOTE: the OG loads 0x00533838, which is cWeaponNemesis::m_GrowTime. The PS2 twin renders that
// operand as m_ReleaseTime, but the PC mapping is PINNED BY A BYTE-MATCH -- cWeaponNemesis::
// GetTotalWeaponEffectTime (0x00486c40, DONE) is `m_FadeTime + m_GrowTime + m_ReleaseTime` and its OG
// encoding loads 0x53383c, 0x533838, 0x533834 in that order. So m_GrowTime it is; the twin differs.
void cCarAIObject::UseNemesis(int fire)
{
    if (*(int *)((char *)this + 0x308) != 0) {
        *(unsigned char *)((char *)this + 0x5d) |= 8;
        if (fire == 0) {
            *(int *)((char *)this + 0x2e4) = DAT_005320b4;   // 0.1f, stored as its bit pattern
            return;
        }
        float hi = 1.0f - *(float *)((char *)this + 0x24c);
        unsigned int *c = (unsigned int *)cRandomWrapper::GetRandomWrapper();
        float v = -hi;
        if (c[0x12] != 0) {
            unsigned int s = c[0] * c[4] + c[1];
            c[4] = s;
            union { unsigned int u; float f; } bits;
            bits.u = (c[3] & s) | c[2];
            v = (bits.f - 1.0f) * (hi - v) + v;
        }
        *(float *)((char *)this + 0x2e4) = v * 4.0f + (m_GrowTime - 1.0f);
    }
}
#include "WeaponsManager.h"   // cWeaponsManager::DoesRacerHaveAWeapon + g_weaponsManager @0x005544a4
#include "PoolConstants.h"   // g_one532084 (rage threshold, 1.0f), g_half52f408, g_one52f2d0, g_fifth52f6e4

// cCarAIObject::DoRageUsage()  (OG 0x00458be0, 0x108; PS2 DoRageUsage__12cCarAIObjectFv 0x280350)
// -- body-confirmed. Two independent decisions per frame, both writing bits of the AI intent byte @+0x5d.
//
// FIRST: if this racer is holding a weapon that has reached state 4 AND the "fire it" bit (8) is already
// set, roll a random unit value and CLEAR the bit when it comes in under 0.2 -- i.e. a one-in-five chance
// each frame of changing its mind about firing. The RNG's enable flag (+0x48) short-circuits to 0.0, which
// is below the threshold, so a disabled RNG always clears.
//
// SECOND: a hysteresis latch at +0x2bc on whether to rage. It arms when the rage meter (+0x2e0) exceeds
// half the threshold plus the accumulated value at +0x244 AND the racer's own speed (+0x190) beats half of
// +0x24c; it disarms only once the meter falls below the full threshold. The latch then drives bit 0x10.
//
// NOTE the threshold global g_one532084 is 1.0f, so PS2 folds it out entirely (its decompile shows a bare
// `+ 0.5` and `< 1.0`). The PC build keeps both multiplications, which is what tells us the source names the
// constant rather than writing literals.
void cCarAIObject::DoRageUsage()
{
    char *t = (char *)this;
    // NOT hoisted into a local: the OG reloads the racer pointer at each use (mov eax,[eax+444] / push eax).
    // Caching it costs a callee-saved push.
    cLegoWeapon *w = gTheGameManager.m_weaponsMgr->DoesRacerHaveAWeapon(
        *(cLegoRacer **)(*(char **)(t + 0x58) + 0x1bc));
    if (w != 0 && *(int *)((char *)w + 0x180) == 4 && (*(unsigned char *)(t + 0x5d) & 8) != 0) {
        unsigned int *r = (unsigned int *)cRandomWrapper::GetRandomWrapper();
        if (r[0x12] != 0) {
            // increment as the LEFT operand, so it is loaded before the multiply (the FireWorks lever)
            unsigned int v = r[1] + r[4] * r[0];
            r[4] = v;
            unsigned int bits = (r[3] & v) | r[2];
            if (g_fifth52f6e4 <= *(float *)&bits - g_one52f2d0)
                goto done;
        }
        *(unsigned char *)(t + 0x5d) = *(unsigned char *)(t + 0x5d) & 0xf7;
    }
done:
    if (*(int *)(t + 0x2bc) == 0) {
        if (g_one532084 * g_half52f408 + g_one532084 * *(float *)(t + 0x244) < *(float *)(t + 0x2e0)
            && *(float *)(t + 0x24c) * g_half52f408 <
               *(float *)(*(char **)(*(char **)(t + 0x58) + 0x1bc) + 0x190))
            *(int *)(t + 0x2bc) = 1;
    } else if (*(float *)(t + 0x2e0) < g_one532084) {
        *(int *)(t + 0x2bc) = 0;
    }
    if (*(int *)(t + 0x2bc) != 0) {
        *(unsigned char *)(t + 0x5d) = *(unsigned char *)(t + 0x5d) | 0x10;
        return;
    }
    *(unsigned char *)(t + 0x5d) = *(unsigned char *)(t + 0x5d) & 0xef;
}

// cCarAIObject::UseThunderball(int)  (OG 0x00458e70, 0x14d; PS2 UseThunderball__12cCarAIObjectFi 0x280710)
// -- body-confirmed. Decide whether to fire the thunderball, and when.
//
// Scores the perception list (base +0x74, stride 0xc, count +0x1f4): every entry whose target carries type
// 3 in the 8-bit field at bit 13 of its flags word contributes 10 if it is nearer than 4096 and 5 if it is
// further. Firing is worthwhile when that score, scaled by 1/70, beats a quarter of the sum of +0x240 and
// +0x250.
//
// On a yes it sets the fire bit (8) at +0x5d and schedules the release into +0x2e4: normally a flat 0.1s,
// but when `allowRandomDelay` is set there is a 70% chance (random >= 0.3) of a randomised 1.0-2.0s delay
// instead -- TWO separate RNG draws, the first choosing whether to delay and the second sizing it.
void cCarAIObject::UseThunderball(int allowRandomDelay)
{
    char *t = (char *)this;
    float nCount = g_zero52f2f0;
    float fCount = g_zero52f2f0;
    // Count NOT hoisted into a local: the OG keeps it in a scratch register (eax) and copies it to the
    // loop counter, where a named local burns a callee-saved register instead (we were pushing ebx+edi).
    if (0 < *(int *)(t + 0x1f4)) {
        float *e = (float *)(t + 0x74);
        int n = *(int *)(t + 0x1f4);
        do {
            if ((char)(*(unsigned *)(*(int *)((int)e[2] + 4) + 8) >> 0xd) == 3) {
                // constant on the LEFT, matching the OG's compare
                if (g_4096_5320b0 <= *e)
                    fCount = fCount + g_one52f2d0;
                else
                    nCount = nCount + g_one52f2d0;
            }
            e = e + 3;
            n--;
        } while (n != 0);
    }

    if (*(float *)(t + 0x240) * g_quarter52f49c + *(float *)(t + 0x250) * g_quarter52f49c
        < (nCount * g_ten52f3e4 + fCount * g_five530930) * g_seventieth532208) {
        *(unsigned char *)(t + 0x5d) = *(unsigned char *)(t + 0x5d) | 8;
        if (allowRandomDelay != 0) {
            unsigned int *r = (unsigned int *)cRandomWrapper::GetRandomWrapper();
            if (r[0x12] != 0) {
                unsigned int v = r[1] + r[4] * r[0];
                r[4] = v;
                unsigned int bits = (r[3] & v) | r[2];
                if (g_pt3_52fa18 <= *(float *)&bits - g_one52f2d0) {
                    r = (unsigned int *)cRandomWrapper::GetRandomWrapper();
                    if (r[0x12] == 0) {
                        *(float *)(t + 0x2e4) = g_zero52f2f0 + g_one52f2d0;
                        return;
                    }
                    v = r[1] + r[4] * r[0];
                    r[4] = v;
                    unsigned int b2 = (r[3] & v) | r[2];
                    *(float *)(t + 0x2e4) = (*(float *)&b2 - g_one52f2d0) + g_one52f2d0;
                    return;
                }
            }
        }
        *(int *)(t + 0x2e4) = DAT_005320b4;
    }
}

struct cRaceManager;                // full def: RaceControl.h
// g_raceMgr: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)
                                    // declaration, so this mangles identically and adds no symbol.

// Placeholder-virtual view of the checkpoint object's +0x58 sub-object; only slot 5 is vcalled, handing
// back its world position. PS2 reaches the same method at slot 7 (the documented PS2 = PC + 8).
struct cCPPosSource {
    virtual void q0(); virtual void q1(); virtual void q2();
    virtual void q3(); virtual void q4();
    virtual Vector *GetPos();   // slot 5 (vtable+0x14)
};

// cCarAIObject::CheckpointTest(float)  (OG 0x00458a70, 0x166; PS2 CheckpointTest__12cCarAIObjectFf 0x280170)
// -- body-confirmed. Decide, with hysteresis, whether this AI thinks it is heading the WRONG way round.
//
// Bails unless the supervisor (+0x60) has sections (+0x58 > 0), this racer has a current section (+0x68),
// and the race manager owns a checkpoint set (+0x64). It then linear-searches that set (records at +0x140,
// stride 0x44, count +0x138) for the entry belonging to this racer's mobile (+0x58).
//
// A checkpoint whose reached-count (+0x30) is short of its required count (+0x2c) forces the "wrong way"
// flag at +0x2b0 straight to 1. Otherwise, if the checkpoint names a target object (+0x14), it locates that
// object's world position on the racing line via FindWhereIAm and asks IsPointInFront whether it lies ahead
// in the direction the AI currently believes in.
//
// THE HYSTERESIS: the timer at +0x2d0 accumulates only while the belief and the test DISAGREE -- i.e. it is
// zeroed whenever (wrongWay == 0) matches (inFront == 0), and advanced otherwise. Once the disagreement has
// persisted past 1.5s the belief is INVERTED and the timer reset. Note the flag is read into a local BEFORE
// the branch and that local is what the final inversion uses.
void cCarAIObject::CheckpointTest(float dt)
{
    char *t = (char *)this;
    int nsec = *(int *)(*(char **)(t + 0x60) + 0x58);
    if (nsec <= 0)
        return;
    cAISection *sec = *(cAISection **)(t + 0x68);
    if (sec == 0)
        return;
    char *cps = *(char **)((char *)gTheGameManager.m_raceMgr + 0x64);
    if (cps == 0)
        return;
    int n = *(int *)(cps + 0x138);
    int i = 0;
    if (n <= 0)
        return;
    int mob = *(int *)(t + 0x58);
    int *rec = (int *)(cps + 0x140);
    // Match test at the TOP, count test at the BOTTOM, falling straight into the epilogue -- the OG's
    // own shape. A `while (...) { ...; if (n <= i) return; }` says the same thing but VC6 rotates it.
    do {
        if (*rec == mob)
            goto found;
        i++;
        rec = rec + 0x11;
    } while (i < n);
    return;
found:
    char *cp = cps + 0x140 + i * 0x44;
    if (cp == 0)
        return;
    if (*(int *)(cp + 0x30) < *(int *)(cp + 0x2c)) {
        *(int *)(t + 0x2b0) = 1;
        return;
    }
    if (*(int *)(cp + 0x14) == 0)
        return;

    // FRESH locals for the by-address call: taking the address of the GUARD variable `sec` would force
    // it onto the stack for the whole function and cost the callee-saved register the OG keeps it in.
    cAISection *fsec = sec;
    int fidx = *(int *)(t + 0x6c);
    char *obj = *(char **)(cps + 0x68 + *(int *)(cp + 0x14) * 4);
    Vector *p = ((cCPPosSource *)(obj + 0x58))->GetPos();
    Vector at;
    at.x = p->x;
    at.y = p->y;
    at.z = p->z;
    ((cAISupervisor *)*(char **)(t + 0x60))->FindWhereIAm(&fsec, &fidx, at);
    int inFront = ((cAISupervisor *)*(char **)(t + 0x60))->IsPointInFront(
        *(cAISection **)(t + 0x68), *(int *)(t + 0x6c), fsec, fidx, *(int *)(t + 0x2b0), 0);

    int wrong = *(int *)(t + 0x2b0);
    // Zeroed when the belief and the test AGREE, advanced when they disagree -- an OR of two ANDs, which
    // is what the OG's interleaved branches decode to.
    if ((wrong == 0 && inFront == 0) || (wrong != 0 && inFront != 0))
        *(int *)(t + 0x2d0) = 0;
    else
        *(float *)(t + 0x2d0) = dt + *(float *)(t + 0x2d0);
    if (g_onehalf532074 < *(float *)(t + 0x2d0)) {
        *(unsigned *)(t + 0x2b0) = (unsigned)(wrong == 0);
        *(int *)(t + 0x2d0) = 0;
    }
}

// Placeholder-virtual view of the mobile's +0x58 sub-object. Slot 5 hands back its world position and
// slot 6 its orientation matrix; PS2 reaches the same two at slots 7 and 8 (the documented PS2 = PC + 8).
struct cPathMobileView {
    virtual void m0(); virtual void m1(); virtual void m2();
    virtual void m3(); virtual void m4();
    virtual Vector *GetPos();      // slot 5 (vtable+0x14)
    virtual float  *GetMatrix();   // slot 6 (vtable+0x18)
};

// Placeholder-virtual view of a perceived object; slot 5 hands back its world position.
struct cPerceivedView {
    virtual void p0(); virtual void p1(); virtual void p2();
    virtual void p3(); virtual void p4();
    virtual Vector *GetPos();      // slot 5 (vtable+0x14)
};

// cCarAIObject::UpdateDesiredPathOffset()  (OG 0x00457260, 0x1cd; PS2
// UpdateDesiredPathOffset__12cCarAIObjectFv 0x27e0d0) -- body-confirmed. Ease the actual lateral path
// offset (+0x310) toward the desired one (+0x314), unless doing so would steer into a nearby car.
//
// The desired offset is first clamped to +/-0.9. The easing is SKIPPED entirely when the gap between
// desired and actual is inside +/-0.05 -- and note the two bounds are separate pooled constants, not one
// value negated.
//
// Otherwise it takes the mobile's orientation basis (rows 2 and 1 of the matrix at slot 6 -- the right and
// forward vectors, read as three strided dwords each) and scans the perception list for cars (type 3 in the
// 8-bit field at bit 13) closer than the squared cutoff. For each, it classifies the relative position into
// a quadrant via cAIObject::FindQuadrant and BAILS -- leaving the offset untouched this frame -- if the car
// sits in the quadrant we would be steering toward: quadrant 1 when moving right (desired >= actual),
// quadrant 3 when moving left.
void cCarAIObject::UpdateDesiredPathOffset()
{
    char *t = (char *)this;
    int  i = 0;
    int  blocked = 0;

    if (g_pt9_532068 < *(float *)(t + 0x314))
        *(float *)(t + 0x314) = g_pt9_532068;
    else if (*(float *)(t + 0x314) < -g_pt9_532068)
        *(float *)(t + 0x314) = -g_pt9_532068;

    float want = *(float *)(t + 0x314);
    float have = *(float *)(t + 0x310);
    if (g_pt05_52fae0 < want - have || want - have < g_negpt05_5321f8) {
        cPathMobileView *mob = (cPathMobileView *)(*(char **)(t + 0x58) + 0x58);
        float *m = mob->GetMatrix();
        Vector right;
        right.x = m[2];
        right.y = m[5];
        right.z = m[8];
        m = mob->GetMatrix();
        Vector fwd;
        fwd.x = m[1];
        fwd.y = m[4];
        fwd.z = m[7];
        while (i < *(int *)(t + 0x1f4) && blocked == 0) {
            char *e = t + 0x74 + i * 0xc;
            if ((char)(*(unsigned *)(*(int *)(*(int *)(e + 8) + 4) + 8) >> 0xd) == 3
                && *(float *)e < g_aiPerceptRangeSq56f7c8) {
                Vector *op = ((cPerceivedView *)*(char **)(e + 8))->GetPos();
                Vector at;
                at.x = op->x;
                at.y = op->y;
                at.z = op->z;
                Vector *mp = mob->GetPos();
                at.x = at.x - mp->x;
                at.y = at.y - mp->y;
                at.z = at.z - mp->z;
                int q = ((cAIObject *)this)->FindQuadrant(right, at, fwd);
                if (have <= want) {
                    if (q == 1)
                        blocked = 1;
                } else if (q == 3) {
                    blocked = 1;
                }
            }
            i++;
        }
    }
    if (blocked == 0)
        *(float *)(t + 0x310) = *(float *)(t + 0x310)
                              - (*(float *)(t + 0x310) - *(float *)(t + 0x314)) * g_pt05_53205c;
}

// cCarAIObject::DoCheckpointInteraction()  (OG 0x00458160, 0x1d9; PS2
// DoCheckpointInteraction__12cCarAIObjectFv 0x27f570) -- body-confirmed. Decide whether to commit to the
// checkpoint currently tracked at +0x284. Returns 1 on commit, 0 otherwise.
//
// TWO quadrant gates, each of which must come back 0 (dead ahead):
//   1. Is the checkpoint ahead of US? Takes our own basis (rows 2 and 1 of the mobile's matrix, read as
//      strided dwords) and the vector from us to it.
//   2. Are WE ahead of IT? Takes the CHECKPOINT's basis the same way -- negated when the wrong-way flag
//      (+0x2b0) is set, so a reversed racer tests against the reversed gate -- and the vector from it to
//      us, which is just the first vector negated.
// Only then does it ask ApproxCollisionPredict for a time-to-impact, clamp that to 1.0, and reject when it
// lands under 0.8. On commit it clears the desired path offset (+0x314) and raises the commit flag
// (+0x308) -- in that order, which is the PC's, not the twin's.
int cCarAIObject::DoCheckpointInteraction()
{
    char *t = (char *)this;
    int   commit = 0;

    // The OG RE-READS the mobile out of this+0x58 at every use (mov eax,[esi+88] before each vcall)
    // rather than holding it in a register. Hoisting it into a local costs two extra callee-saved
    // registers -- the OG saves only ESI and EDI, a hoisted version saves EBX, EBP, ESI and EDI.
    // The standing read-more-than-once-is-a-LOCAL lever runs the OTHER WAY here; the OG is the arbiter.
    // FALSIFIED 2026-09-04 (tick 169): constructing these from three float args --
    // `Vector myRight(m[2], m[5], m[8]);` -- to force the components through the FPU made things WORSE,
    // 64.2 -> 58.9 percent, and broke control flow from a perfect 100 to 65.1. The member-by-member
    // assignment below is the shape that keeps the branch spine exact. Do not re-try the ctor form.
    float *m = ((cPathMobileView *)(*(char **)(t + 0x58) + 0x58))->GetMatrix();
    // FIXED 2026-09-02 (tick 187), from a BANKED instance rather than a guess: copying through a NAMED
    // FLOAT LOCAL is what makes VC6 route a float assignment through the FPU (fld/fstp) instead of an
    // integer bit-copy. Found in the byte-matched cSplineSkeleton::SetSplineAndSkeleton 0x004d64d0, and
    // proved on cWalkerSkeleton::SetForwardDirFromQuat 0x00452a40, which went 62.5% -> BYTE-IDENTICAL.
    Vector myRight;
    float rx = m[2];
    myRight.x = rx;
    float ry = m[5];
    myRight.y = ry;
    float rz = m[8];
    myRight.z = rz;
    m = ((cPathMobileView *)(*(char **)(t + 0x58) + 0x58))->GetMatrix();
    Vector fwd;
    float fx = m[1];
    fwd.x = fx;
    float fy = m[4];
    fwd.y = fy;
    float fz = m[7];
    fwd.z = fz;

    // The OG re-reads the checkpoint out of this+0x284 at EVERY use -- five `mov ecx,[esi+644]` in the
    // body -- and pushes only ESI and EDI. Holding it in a local costs a third callee-saved register.
    Vector *p = ((cPathMobileView *)*(char **)(t + 0x284))->GetPos();
    Vector toCp;
    // A WHOLE-STRUCT COPY, and that is the simple explanation for the integer movs. Tick 187 recorded
    // this as "matrix-element copies use the FPU, Vector-component copies do not"; tick 188 refines it.
    // Writing the three components through named float locals emits fld/fstp and is WRONG here -- the OG
    // uses mov ecx,[eax] at [#28]. Writing `toCp = *p` gives byte-identical output to three plain member
    // assignments and says what the code MEANS: a Vector copy, which VC6 does with integer moves.
    // The matrix-column extractions above are NOT struct copies -- they gather a stride-3 column -- which
    // is why they need the named float local to reach the FPU.
    toCp = *p;
    p = ((cPathMobileView *)(*(char **)(t + 0x58) + 0x58))->GetPos();
    toCp.x = toCp.x - p->x;
    toCp.y = toCp.y - p->y;
    toCp.z = toCp.z - p->z;

    if (((cAIObject *)this)->FindQuadrant(myRight, toCp, fwd) == 0) {
        float *cm = ((cPathMobileView *)*(char **)(t + 0x284))->GetMatrix();
        Vector cpRight;
        float crx = cm[2];
        cpRight.x = crx;
        float cry = cm[5];
        cpRight.y = cry;
        float crz = cm[8];
        cpRight.z = crz;
        cm = ((cPathMobileView *)*(char **)(t + 0x284))->GetMatrix();
        float cfx = cm[1];
        fwd.x = cfx;
        float cfy = cm[4];
        fwd.y = cfy;
        float cfz = cm[7];
        fwd.z = cfz;
        if (*(int *)(t + 0x2b0) != 0) {
            cpRight.x = -cpRight.x;
            cpRight.y = -cpRight.y;
            cpRight.z = -cpRight.z;
        }
        Vector toMe;
        toMe.x = -toCp.x;
        toMe.y = -toCp.y;
        toMe.z = -toCp.z;
        if (((cAIObject *)this)->FindQuadrant(cpRight, toMe, fwd) == 0) {
            // PARKED AT 99.3% (149 v 149, CF 100%, LOGIC 0). The only residual is ONE INSTRUCTION OF
            // SCHEDULING: the OG issues the checkpoint re-load mov ecx,[esi+644] between the at.x store
            // and the at.y load, filling the slot the moment ecx frees; ours issues mov edx,[eax+4]
            // there and the re-load one instruction later.
            // FALSIFIED 2026-09-02 (tick 189), both measured, both left it at exactly 99.3% with an
            // identical composition: (1) copy-INITIALISATION `Vector at = *p;` instead of default-construct
            // then assign -- kept anyway, it is the clearer spelling; (2) a FRESH variable for this
            // GetPos result instead of reusing `p`. Source-level shape does not move this schedule.
            p = ((cPathMobileView *)*(char **)(t + 0x284))->GetPos();
            Vector at = *p;
            // The OG both PUSHES the radius and stores it to a stack slot (mov eax,edx / push eax with
            // mov [esp+8],edx alongside) -- that spare slot is the one 4-byte local our frame lacks
            // (ours sub esp,72 vs the OG's 76). A named local gives it a home; passing the read
            // inline as an rvalue does not. NB the returned float is NOT spilled: the OG keeps it on
            // the x87 stack across both compares and drops it with fstp st(0).
            // FOUR pointer hops, not three. The OG chain is mov ecx,[esi+644] / mov edx,[ecx+4] /
            // mov eax,[edx+72] / mov ecx,[eax+8] / mov edx,[ecx+8] -- an extra deref at the end that an
            // earlier reading of this row missed, and which only showed up once everything ahead of it
            // matched and the diff pointer moved this far down.
            float radius = *(float *)(*(char **)(*(char **)(*(char **)(*(char **)(t + 0x284) + 4)
                                                            + 0x48) + 8) + 8);
            float v = ((cAIObject *)this)->ApproxCollisionPredict(at, radius);
            if (v <= g_one52f2d0 && v < g_pt8_52f3f8)
                return 0;
            commit = 1;
            *(int *)(t + 0x314) = 0;
            *(int *)(t + 0x308) = 1;
        }
    }
    return commit;
}

// cCarAIObject::DoPowerupCollect()  (OG 0x00458340, 0x1fb; PS2 DoPowerupCollect__12cCarAIObjectFv 0x27f840)
// -- body-confirmed. Steer toward the tracked pickup at +0x284 when we are not already carrying a weapon.
// Returns 1 when a steer was committed.
//
// Bails immediately if the racer already holds a weapon. Otherwise it locates the pickup on the racing line
// (FindWhereIAm seeded from our own section/index) and bails again unless IsPointInFront says it lies ahead
// -- note the final argument is 1 here where CheckpointTest passes 0, i.e. a different search mode.
//
// The steer itself: take the section node's tangent (+0xb4/+0xb8/+0xbc), negated when the wrong-way flag
// (+0x2b0) is CLEAR, and cross it with world up (0,1,0) to get the lateral axis. The cross is written
// longhand -- the *1.0 and *0.0 terms are what the twin shows and what MSVC then folds away. A degenerate
// result (length squared under 0.001) falls back to a fixed axis rather than normalising.
// Projecting the offset-to-pickup onto that axis gives the lateral distance, which is divided by whichever
// of the node's two half-widths (+0xc0 / +0xc4) lies on that side -- the side selection depending on BOTH
// the sign of the projection AND the wrong-way flag.
int cCarAIObject::DoPowerupCollect()
{
    char *t = (char *)this;
    if (gTheGameManager.m_weaponsMgr->DoesRacerHaveAWeapon(
            *(cLegoRacer **)(*(char **)(t + 0x58) + 0x1bc)) != 0)
        return 0;

    cAISection *sec = *(cAISection **)(t + 0x68);
    int idx = *(int *)(t + 0x6c);
    Vector *p = ((cPerceivedView *)*(char **)(t + 0x284))->GetPos();
    Vector at;
    at.x = p->x;
    at.y = p->y;
    at.z = p->z;
    ((cAISupervisor *)*(char **)(t + 0x60))->FindWhereIAm(&sec, &idx, at);
    if (((cAISupervisor *)*(char **)(t + 0x60))->IsPointInFront(
            *(cAISection **)(t + 0x68), *(int *)(t + 0x6c), sec, idx, *(int *)(t + 0x2b0), 1) == 0)
        return 0;

    float *node = (float *)((char *)sec + 0xa8 + idx * 0x24);
    float dx = node[0] - at.x;
    float dz = node[2] - at.z;
    float tx = node[3];
    float tz = node[5];
    if (*(int *)(t + 0x2b0) == 0) {
        tx = -tx;
        tz = -tz;
    }
    // cross((tx, node[4], tz), (0,1,0)) written longhand; MSVC folds the zero terms.
    Vector axis;
    axis.x = tz * 1.0f - node[4] * 0.0f;
    axis.y = tx * 0.0f - tz * 0.0f;
    axis.z = node[4] * 0.0f - tx * 1.0f;
    if (axis.x * axis.x + axis.y * axis.y + axis.z * axis.z < g_thousandth530658) {
        axis.x = 0.0f;
        axis.y = 1.0f;
        axis.z = 0.0f;
    } else {
        axis.Normalise();
    }

    float lateral = axis.z * dz + axis.x * dx + axis.y * 0.0f;
    if (lateral < g_zero52f2f0) {
        if (*(int *)(t + 0x2b0) != 0)
            lateral = lateral / node[7];
        else
            lateral = lateral / node[6];
    } else if (*(int *)(t + 0x2b0) == 0) {
        lateral = lateral / node[7];
    } else {
        lateral = lateral / node[6];
    }
    *(float *)(t + 0x314) = lateral;
    *(int *)(t + 0x26c) = 1;
    return 1;
}

// Corner speed limits from the Car AI.cpp read-only constant pool. Names [inferred].
static const float DefaultCoastSpeed = 20.0f;   // 0x00532090
static const float DefaultBrakeSpeed = 35.0f;   // 0x00532094
static const float WorldOneCoastSpeed = 15.0f;  // 0x00532098
static const float WorldOneBrakeSpeed = 25.0f;  // 0x0053209c
static const float MaxCornerSpeed = 60.0f;      // 0x005320a0

// cCarAIObject::DecideWhereToGo(float) (OG 0x00456a00, 0x852 bytes; PAL 0x0027d600).
void cCarAIObject::DecideWhereToGo(float dt)
{
    const cAISection::sAINode *node = 0;
    if (m_supervisor->m_i58 > 0 && m_section)
        node = &m_section->m_nodes[m_sectionNode];

    Vector direction;
    if (m_state == 1) {
        Vector heading;
        if (m_velocity.x == 0.0f && m_velocity.z == 0.0f) {
            const Matrix *matrix = m_mobile->GetRotationMat();
            heading = Vector(matrix->m[2], matrix->m[5], matrix->m[8]);
        } else {
            heading = m_velocity;
        }
        if (m_supervisor->m_i58 > 0 && m_section) {
            m_supervisor->GetAverageCurve(&m_section, &m_sectionNode, *m_mobile->GetPosition(),
                                          m_forwards, direction, m_i2ac, heading);
        } else {
            direction = m_steeringDirection;
        }
    } else {
        direction = m_steeringDirection;
    }

    const Matrix *matrix = m_mobile->GetRotationMat();
    Vector axis(matrix->m[2], matrix->m[5], matrix->m[8]);
    if (direction.GetLengthSquared() < 0.001f)
        direction = Vector(0.0f, 0.0f, 1.0f);
    if (axis.GetLengthSquared() < 0.001f)
        axis = Vector(0.0f, 0.0f, 1.0f);
    axis.Normalise();
    direction.Normalise();

    float alignment = axis.y * direction.y + axis.z * direction.z + axis.x * direction.x;
    if (alignment > 1.0f)
        alignment = 1.0f;
    else if (alignment < -1.0f)
        alignment = -1.0f;
    float steer = (float)sqrt(1.0f - alignment);

    matrix = m_mobile->GetRotationMat();
    Vector right(matrix->m[0], matrix->m[3], matrix->m[6]);
    axis = right;
    if (axis.GetLengthSquared() < 0.001f)
        axis = Vector(1.0f, 0.0f, 0.0f);
    axis.Normalise();
    float side = axis.y * direction.y + axis.z * direction.z + axis.x * direction.x;
    if (steer < 0.2f)
        m_aheadDist += dt;
    else
        m_aheadDist = 0.0f;
    if (side < 0.0f)
        steer = -steer;

    if (m_state == 1 && node) {
        axis = node->pos;
        const Vector *position = m_mobile->GetPosition();
        axis.x -= position->x;
        axis.y -= position->y;
        axis.z -= position->z;

        matrix = m_mobile->GetRotationMat();
        Vector up(matrix->m[1], matrix->m[4], matrix->m[7]);
        Vector tangent = node->dir;
        if (!m_forwards) {
            tangent.x = -tangent.x;
            tangent.z = -tangent.z;
        }
        Vector lateral;
        lateral.z = up.x * tangent.y - up.y * tangent.x;
        lateral.x = up.y * tangent.z - up.z * tangent.y;
        lateral.y = up.z * tangent.x - up.x * tangent.z;
        if (lateral.GetLengthSquared() < 0.001f)
            lateral = Vector(0.0f, 1.0f, 0.0f);
        else
            lateral.Normalise();

        float distance = axis.y * lateral.y + axis.z * lateral.z + axis.x * lateral.x;
        float leftWidth = node->leftWidth;
        float rightWidth = node->rightWidth;
        float distanceFromLine;
        if (distance >= 0.0f) {
            distanceFromLine = distance;
            if (m_forwards)
                m_trackOffset = distance / leftWidth;
            else
                m_trackOffset = distance / rightWidth;
        } else {
            distanceFromLine = -distance;
            if (m_forwards)
                m_trackOffset = distance / rightWidth;
            else
                m_trackOffset = distance / leftWidth;
        }
        if (m_pathOffset > 5.0f) {
            m_pathOffsetStart = *m_mobile->GetPosition();
            m_pathOffset = m_trackOffset;
        }
        steer -= (m_pathOffset - m_trackOffset) * 0.6f;
        UpdateDesiredPathOffset();

        float offset = m_trackOffset;
        if (offset < 0.0f)
            offset = -offset;
        if (distanceFromLine < 10.0f && offset > 0.9f && m_speed > DefaultCoastSpeed) {
            m_control.m_driving.brake = 1;
            steer *= 1.0f + m_targetDist;
            m_stateTimer += dt;
        } else if (offset > 1.0f) {
            m_control.m_driving.accelerate = 0;
            steer *= 1.0f + m_targetDist;
            m_stateTimer += dt;
        } else {
            m_control.m_driving.brake = 0;
            m_control.m_driving.accelerate = 1;
            m_control.m_driving.reverse = 0;
            m_stateTimer = 0.0f;
        }
        if (offset > 0.5f)
            m_aheadDist = 0.0f;

        unsigned short slowdown = node->slowdown;
        float corner = slowdown * 0.01f;
        if ((unsigned char)(m_mobile->m_objControl >> 13) == 3)
            corner *= 1.0f + static_cast<cLegoCar *>(m_mobile)->racer->m_cornerSpeedBias;
        corner = 1.0f - corner;
        float coastSpeed;
        float brakeSpeed;
        if (gpRaceData->m_world == 1) {
            coastSpeed = (MaxCornerSpeed - WorldOneCoastSpeed) * corner + WorldOneCoastSpeed;
            brakeSpeed = (MaxCornerSpeed - WorldOneBrakeSpeed) * corner + WorldOneBrakeSpeed;
        } else {
            coastSpeed = (MaxCornerSpeed - DefaultCoastSpeed) * corner + DefaultCoastSpeed;
            brakeSpeed = (MaxCornerSpeed - DefaultBrakeSpeed) * corner + DefaultBrakeSpeed;
        }
        if (slowdown > 0) {
            if (slowdown > 50)
                m_aheadDist = 0.0f;
            if (brakeSpeed < m_speed)
                m_control.m_driving.brake = 1;
            else if (coastSpeed < m_speed)
                m_control.m_driving.accelerate = 0;
        }
        if ((unsigned char)(m_mobile->m_objControl >> 13) == 3 && coastSpeed < m_speed &&
            static_cast<cLegoCar *>(m_mobile)->bestSlip > 4.0f)
            m_control.m_driving.accelerate = 0;
        if (!m_control.m_driving.flag4 && m_speed > m_speedThreshold)
            m_control.m_driving.accelerate = 0;

        if (m_stateTimer > 1.5f) {
            m_prevSection = m_section;
            m_prevSectionNode = m_sectionNode;
            m_supervisor->FindWhereIAm(&m_section, &m_sectionNode, *m_mobile->GetPosition());
            m_state = 7;
        }
    }

    if ((unsigned char)(m_mobile->m_objControl >> 13) != 3) {
        if (steer > 0.1f)
            steer = 1.0f;
        else if (steer < -0.1f)
            steer = -1.0f;
        m_control.m_driving.brake = 0;
        m_control.m_driving.accelerate = 1;
        m_desiredPathOffset = 0.0f;
    }

    // Both builds inline the clamp and scale used by cControlData::SetAxis.
    float axisValue = steer;
    if (steer < -1.0f)
        axisValue = -1.0f;
    else if (steer > 1.0f)
        axisValue = 1.0f;
    m_control.m_axis[0] = (signed char)(axisValue * 127.0f);
}

// cCarAIObject::Following(float) (OG 0x00457670, 0x140 bytes; PAL 0x0027e630).
void cCarAIObject::Following(float dt)
{
    Vector &direction = m_steeringDirection;
    direction = *m_tracked->GetPosition();
    const Vector &position = *m_mobile->GetPosition();
    direction.x -= position.x;
    direction.y -= position.y;
    direction.z -= position.z;
    if (direction.GetLengthSquared() < 0.001f)
        direction = Vector(0.0f, 0.0f, 1.0f);

    float distance = direction.Normalise();
    if (distance > m_lastFollowDistance || m_fireAfterFollowing)
        m_stateTimer -= dt;
    m_lastFollowDistance = distance;
    if (m_stateTimer < 0.0f) {
        m_state = 1;
        m_cutSceneState = 0;
        if (m_fireAfterFollowing) {
            m_control.m_driving.useWeapon = 1;
            m_weaponTimerBits = DAT_005320b4;
            m_fireAfterFollowing = 0;
        }
    }
    m_control.m_buttons[1] |= 1;
    m_control.m_buttons[1] &= ~2;
    m_control.m_buttons[1] &= ~4;
}

// cCarAIObject::~cCarAIObject() [scalar deleting destructor]  (OG 0x00455d20, 0x33 bytes) -- MSVC ??_G.
// ANCHORED BY THE .rdata VTABLE: it is slot 0 of 0x00532180, and that vtable is provably cCarAIObject's
// (slot 4 = InitialiseObject 0x00455d60, slot 21 = GetObjectSize 0x00455ce0, slot 22 =
// SwitchingToAIControl, slot 26 = EndCutScene -- all attested cCarAIObject rows; the table ends at slot 27
// and slot 28 is already a float). That vtable entry is the ONLY dword in the entire image pointing at
// 0x00455d20, so nothing else reaches it.
//
// **THE CLASS'S OWN ~cCarAIObject IS INLINED INTO THE ??_G** -- there is no call to a separate real dtor,
// only the base one. So the three teardown steps are written out here, in OG order: restore the vptr,
// decrement the live-instance counter, then chain the cObject base dtor 0x004a2ed0 (resolved by
// arithmetic; already a byte-DONE row). The counter is the SAME global the ctor 0x00455ca0 increments
// (`a1 18 f8 56 00 / 40 / a3 18 f8 56 00`, then stores the new value into +0x2a8 as the instance index),
// which is what ties it to this class rather than to a base.
// NEITHER GLOBAL IS ORACLE-NAMED -- both names below are our address-anchored placeholders.
extern int cCarAIObject_vt;   // 0x00532180  the class vtable
extern int DAT_0056f818;      // 0x0056f818  live-instance counter (ctor increments, dtor decrements)

void *cCarAIObject::ScalarDeletingDtor(char flags)
{
    *(int **)this = &cCarAIObject_vt;
    --DAT_0056f818;
    ((cObject *)this)->RealDtor();   // cObject::~cObject 0x004a2ed0 (real base destructor)
    if (flags & 1) operator delete(this);
    return this;
}

// cCarAIObject::UpdateObject(float)  (OG 0x004560f0, 0x8e2 bytes; PS2 UpdateObject__12cCarAIObjectFf
// 0x0027cac0 0xB40, MAP:16245) -- cCarAIObject vtable 0x00532180 SLOT 6 (0x00532198).
//
// SOLE REFERENCE: a scan of all 1,236,992 B of .text for E8/E9 rel32 -> 0x004560f0 finds ZERO direct call
// sites, and an absolute-dword scan of every file-backed section finds exactly one hit, the vtable slot.
// The slot read IS the call graph (evidence-004560f0 s6).
//
// EXTENT: `sub esp,0x28` at 0x004560f0 .. `ret 4` at 0x004569cf; the 2-byte `mov edi,edi` filler at
// 0x004569d2 and the 9-dword SWITCH JUMP TABLE at 0x004569d4 are OUTSIDE pc_size (in-gap), so the table
// neither inflates the span nor needs a row of its own.
//
// SHAPE NOTES (all measured, all re-verifiable from the retail bytes):
//   * Single exit at 0x004569c3, `EAX = 1` scheduled BETWEEN the third and the fourth POP -- MSVC only
//     puts it there when `return 1` is the plain tail of a non-void function.
//   * `dt` is never kept in a register: every use re-loads [ESP+0x3c] (the by-value float arg slot), which
//     is what a `float` parameter used in ten places costs. EDI latches it only for the three float callees
//     inside/after the switch.
//   * Callee-clean thiscall everywhere (no `add esp,N` anywhere in the body): the callees end
//     `ret 0x1C` (FindNextPoint, 7 args) / `ret 0x10` (CreateLineOfSightOri, 4) / `ret 0xC` (3) /
//     `ret 4` (1 float or 1 ptr) / `ret` (0).
//   * The switch is a 9-entry JUMP TABLE (cases 2..10, biased -2). Cases 4 and 8 have NO statements: they
//     are absent from the source so MSVC folds their table entries onto the post-switch address, which is
//     exactly what the two repeated `d0664500` table dwords mean.
//   * `+0x2d8 = 4.0f + 1.0f` is TWO pool loads with NO constant folding (FLD [0x0053207c]; FADD
//     [0x0052f2d0]); a literal 5.0f FAILS the strict skeleton.
//   * The `+0x5d` bit-twiddle chains in the state-0 block are three / two SEPARATE read-modify-writes, not
//     one expression: the net mask is identical but the bytes are not.
//   * PC-vs-PS2 conflicts (PC wins, recorded not resolved silently): the mobile mode bitfield is at +0x8 on
//     PC (+4 on PS2); the sub-object vptr is at [mobile+0x58] on PC ([mobile+0xb0] on PS2); the 0.95 test is
//     a direct Y compare on PC (a dot product on PS2). See evidence-004560f0 s4.
//
// UNRESOLVED (carried from the evidence packet, do NOT "fix" by inventing):
//   T1 the class of the sub-object at [mobile+0x58] and the role of its slots 5/6/7 -- no oracle name.
//   T2 no field NAMES exist for any cCarAIObject member; every offset below is attested by USE only.
//   T6 [0x00572f94] is cEventList::m_bAnyScriptActive (LR2.MAP static; mapped 02.12.2026 via PS2 DeActivate).
extern float g_four53207c;    // 0x0053207c  (= 4.0f)  [no oracle name; value read from retail]
extern float g_pt6_532080;    // 0x00532080  (= 0.6f)  [no oracle name; value read from retail]
extern float g_ten532088;     // 0x00532088  (= 10.0f) [no oracle name; value read from retail]
extern float g_pt95_5321f0;   // 0x005321f0  (= 0.95f) [no oracle name; the first dword after the vtable]
extern float g_100_52f4a0;    // 0x0052f4a0  (= 100.0f) defined in src/data/PoolConstants.cpp
#include "EventList.h"   // cEventList::m_bAnyScriptActive (LR2.MAP static; address on the declaration)

int cCarAIObject::UpdateObject(float dt)
{
    float nodeY;                    // F+0x00 -- the section-node Y, held across the vcalls below
    Vector dir;                     // F+0x04 -- the direction triple every block shares
    // F+0x10 and F+0x1c are the CreateLineOfSightOri `up`/`zero` temporaries. They are declared INSIDE the
    // C2 block below because that is where the OG initialises them (the six `mov [esp+..],imm32` stores sit
    // immediately before the call at 0x0045631e, not in the prologue); declaring them at function scope makes
    // MSVC hoist the initialisation to the top of the frame, which is the first divergence.

    // A -- clear the four per-frame flags and latch "this is not session type 2" for the early exit in G.
    // ORDER IS THE OG'S: the four byte stores come FIRST (OG 0x004560f9..0x0045610d) and are emitted with an
    // IMMEDIATE 0, which is what leaves EBX free to hold `notSession2` across the calls below. Hoisting the
    // mobile load above them makes MSVC spend EBX on the zero stores instead and spill the flag to the
    // frame -- a 44-byte frame where the OG has 40.
    *(unsigned char *)((char *)this + 0x5e) = 0;
    *(unsigned char *)((char *)this + 0x5f) = 0;
    *(unsigned char *)((char *)this + 0x5d) = 0;
    *(unsigned char *)((char *)this + 0x5c) = 0;
    // The mode ternary is DUPLICATED into both arms instead of written as one `sess = a ? b : c` local, because
    // that is what the OG does (0x00456100..0x0045611d: arm 1 = `mov edx,[eax+1bc] / mov eax,[edx+68]`, arm 2 =
    // `mov eax,[eax+39c] / mov ecx,[eax+5c] / mov eax,[ecx+68]`, both ending `xor ebx,ebx`, converging on
    // EAX = the session type with NO `sess` temporary at the merge). A single `sess` local forces MSVC to keep
    // a value live across the branch, which costs a frame slot -- 44-byte frame vs the OG's 40.
    // The same inline spelling reappears in block P, which is what a #define/macro accessors would give.
    int notSession2;
    if ((unsigned char)(*(unsigned int *)(*(char **)((char *)this + 0x58) + 8) >> 0xd) == 3)
        notSession2 = (*(int *)(*(char **)(*(char **)((char *)this + 0x58) + 0x1bc) + 0x68) != 2);
    else
        notSession2 = (*(int *)(*(char **)(*(char **)(*(char **)((char *)this + 0x58) + 0x39c) + 0x5c) + 0x68) != 2);

    // A2 -- while the rage accumulator is armed (@+0x324), decay it and hate everyone when it overruns.
    if (*(int *)((char *)this + 0x324)) {
        float rage = dt + *(float *)((char *)this + 0x31c);
        *(float *)((char *)this + 0x31c) = rage;
        if (rage > *(float *)((char *)this + 0x320))
            MrHatesHatesYouAll();
    }

    // B -- wrong-way accumulator.
    *(float *)((char *)this + 0x2d4) += dt;

    // C -- re-aim every 2.0 s: only while the timer has run out, only in the nemesis mode, only when the
    // racer is not in the "locked" session state, and only once per session type.
    float gate = *(float *)((char *)this + 0x23c) - dt;
    *(float *)((char *)this + 0x23c) = gate;
    if (gate < g_zero52f2f0) {
        char *m = *(char **)((char *)this + 0x58);
        int racerState = *(int *)(m + 0x1d8);
        int locked = *(int *)(*(int *)(m + 0x1bc) + 0xd8) & 4;
        if ((unsigned char)(*(unsigned int *)(m + 8) >> 0xd) == 3 && racerState == 4 && locked == 0) {
            if (gTheGameManager.m_gameMode == racerState) {
                // C2 -- aim at the CURRENT section node, flipping the direction when running the track
                // backwards, and build the line-of-sight orientation into the quaternion at +0x208.
                char *node = *(char **)((char *)this + 0x68)
                             + *(int *)((char *)this + 0x6c) * 0x24 + 0xa8;
                *(Vector *)((char *)this + 0x1fc) = *(Vector *)node;
                dir = *(Vector *)(node + 0xc);
                if (*(int *)((char *)this + 0x2b0) == 0) {
                    dir.x = -dir.x;
                    dir.y = -dir.y;
                    dir.z = -dir.z;
                }
                Vector up(0.0f, 1.0f, 0.0f);    // CreateLineOfSightOri arg 3
                Vector zero(0.0f, 0.0f, 0.0f);  // its arg 2
                ((Quaternion *)((char *)this + 0x208))->CreateLineOfSightOri(dir, zero, up, 0);
            } else {
                // C1 -- otherwise aim where the mobile is heading; only commit if that heading is
                // essentially straight up (y > 0.95 after normalising).
                const sCarAIHeading *hd =
                    ((cCarAIMobile *)*(char **)((char *)this + 0x58))->GetHeading();
                dir.x = hd->f04;
                dir.y = hd->f10;
                dir.z = hd->f1c;
                dir.Normalise();
                if (dir.y > g_pt95_5321f0) {
                    cCarAIMobile *mob = (cCarAIMobile *)*(char **)((char *)this + 0x58);
                    *(Vector *)((char *)this + 0x1fc) = mob->GetPosition();
                    *(Quaternion *)((char *)this + 0x208) = *mob->GetOri();
                }
            }
        }
        *(float *)((char *)this + 0x23c) = 2.0f;
    }

    // D -- on ODD frames, re-project the velocity onto the heading and ask the supervisor for the next
    // point on the racing line.
    int frame = *(int *)((char *)this + 0x1f8) + 1;
    *(int *)((char *)this + 0x1f8) = frame;
    if ((frame & 1) != 0) {
        const sCarAIHeading *hd = ((cCarAIMobile *)*(char **)((char *)this + 0x58))->GetHeading();
        dir.x = hd->f08;
        dir.y = hd->f14;
        dir.z = hd->f20;
        Vector *vel = (Vector *)((char *)this + 0x2ec);
        *vel = *(Vector *)(*(char **)((char *)this + 0x58) + 0x118);
        float sq = vel->z * vel->z + vel->y * vel->y + vel->x * vel->x;
        if (sq < gRepeatWidthThreshold) {
            *(float *)((char *)this + 0x2cc) = 0.0f;
        } else {
            float n = vel->Normalise();
            dir = *vel;
            *(float *)((char *)this + 0x2cc) = n;
        }
        if (0 < *(int *)(*(char **)((char *)this + 0x60) + 0x58) &&
            *(char **)((char *)this + 0x68) != 0) {
            cCarAIMobile *mob = (cCarAIMobile *)*(char **)((char *)this + 0x58);
            *(int *)((char *)this + 0x270) = *(int *)((char *)this + 0x68);
            *(int *)((char *)this + 0x274) = *(int *)((char *)this + 0x6c);
            (*(cAISupervisor **)((char *)this + 0x60))
                ->FindNextPoint((cAISection **)((char *)this + 0x68),
                                (int *)((char *)this + 0x6c),
                                mob->GetPosition(), dir,
                                *(int *)((char *)this + 0x2b0),
                                *(int *)((char *)this + 0x2ac),
                                *(cGeneralMobile **)((char *)this + 0x328));
        }
    }

    // E -- wrap the frame counter at 25.
    if (*(int *)((char *)this + 0x1f8) == 0x19)
        *(int *)((char *)this + 0x1f8) = 0;

    // F -- where am I on the current section? If I am below the node height, re-find it; if I have come
    // out 100.0 BELOW the node, I am off the track -- pink me.
    if (0 < *(int *)(*(char **)((char *)this + 0x60) + 0x58) &&
        *(char **)((char *)this + 0x68) != 0) {
        cCarAIMobile *mob = (cCarAIMobile *)*(char **)((char *)this + 0x58);
        nodeY = *(float *)(*(int *)((char *)this + 0x68) + 0xa4);
        if (mob->GetPosition().y < nodeY) {
            *(int *)((char *)this + 0x270) = *(int *)((char *)this + 0x68);
            *(int *)((char *)this + 0x274) = *(int *)((char *)this + 0x6c);
            (*(cAISupervisor **)((char *)this + 0x60))
                ->FindWhereIAm((cAISection **)((char *)this + 0x68),
                               (int *)((char *)this + 0x6c), mob->GetPosition());
        }
        nodeY = *(float *)(*(int *)((char *)this + 0x68) + 0xa4);
        if (nodeY - g_100_52f4a0 > mob->GetPosition().y)
            PinkMe();   // cCarAIObject::PinkMe (vtable slot 24, 0x004586b0)
    }

    // G -- the two early exits. `notSession2` is still the value latched in A: nothing writes EBX again
    // until the rage block below.
    if (gpRaceData->m_gameMode == 3)
        return 1;
    if (notSession2 != 0)
        return 1;

    // H1 -- full perception sweep once every 250 frames... (frame 1).
    if (*(int *)((char *)this + 0x1f8) == 1)
        ((cAIObject *)this)->PerceiveEnvironment();

    // H2 -- every 2250 frames (frame 9) re-decide the direction of travel, then restart the accumulator.
    if (*(int *)((char *)this + 0x1f8) == 9) {
        if (gTheGameManager.m_gameMode == 4)
            CheckpointTest(*(float *)((char *)this + 0x2d4));
        *(int *)((char *)this + 0x2d4) = 0;
    }

    // H3 -- frame 17 is the weapon/rage frame.
    if (*(int *)((char *)this + 0x1f8) == 0x11) {
        char *m = *(char **)((char *)this + 0x58);
        if ((unsigned char)(*(unsigned int *)(m + 8) >> 0xd) == 3 &&
            *(int *)((char *)this + 0x26c) == 0) {
            cLegoWeapon *w = gTheGameManager.m_weaponsMgr->DoesRacerHaveAWeapon(*(cLegoRacer **)(m + 0x1bc));
            if (w != 0)
                DoWeaponUsage(w);
        }
        DoRageUsage();
        if ((unsigned char)(*(unsigned int *)(m + 8) >> 0xd) != 3)
            *(int *)((char *)this + 0x2ac) = 1;
        else if (g_half52f408 * *(float *)((char *)this + 0x244) >
                 (*(float *)(m + 0x2bc) / *(float *)(m + 0x2b0)))
            *(int *)((char *)this + 0x2ac) = 1;
        else
            *(int *)((char *)this + 0x2ac) = 0;
    }

    // I -- drive the perception state.
    if (*(int *)((char *)this + 0x26c) == 0)
        ExaminePerception();
    else
        UpdateLockedState();

    // J -- the driving state machine (@+0x2c8). Cases 4 and 8 have NO statements: MSVC folds their jump
    // table entries onto the post-switch address (the two `d0664500` dwords at 0x004569e4/0x004569f0).
    switch (*(int *)((char *)this + 0x2c8)) {
    case 2:
    case 6:
        gate = *(float *)((char *)this + 0x2c0) - dt;
        *(float *)((char *)this + 0x2c0) = gate;
        if (gate < g_zero52f2f0) {
            *(int *)((char *)this + 0x2c8) = 1;
            *(int *)((char *)this + 0x26c) = 0;
        }
        break;
    case 3:
        Following(dt);
        break;
    case 5:
        gate = *(float *)((char *)this + 0x2c0) - dt;
        *(float *)((char *)this + 0x2c0) = gate;
        if (gate < g_zero52f2f0) {
            *(float *)((char *)this + 0x2d8) = g_four53207c + g_one52f2d0;   // NOT folded to 5.0f
            if (IsTrackAIIsCrapAt() != 0)
                IAmStuckHelpMe();
        }
        break;
    case 7:
        Recovering();
        break;
    case 9:
        DoMoveToPoint(dt);
        break;
    case 10:
        gate = *(float *)((char *)this + 0x2c0) - dt;
        *(float *)((char *)this + 0x2c0) = gate;
        if (gate < g_zero52f2f0)
            *(int *)((char *)this + 0x2c8) = 9;
        break;
    }

    // K -- more than one wrong-way event in a row means we are stuck.
    if (*(int *)((char *)this + 0x238) > 1) {
        IAmStuckHelpMe();
        *(int *)((char *)this + 0x238) = 0;
    }
    int state = *(int *)((char *)this + 0x2c8);
    if (state == 5)
        *(float *)((char *)this + 0x2d8) += dt;

    // L -- the idle/lost states. One DecideWhereToGo call site (0x00456738) serves BOTH the expired-idle
    // timer and the "wrong-way accumulator is over 4.0 s" path, which is why this is a goto and not a
    // duplicated call: a second call site would emit a second `call rel32`.
    if (state == 0) {
        gate = *(float *)((char *)this + 0x2c0) - dt;
        *(float *)((char *)this + 0x2c0) = gate;
        if (gate >= g_zero52f2f0)
            goto atM;
        *(int *)((char *)this + 0x2c8) = 1;
        *(int *)((char *)this + 0x26c) = 0;
    } else if (*(float *)((char *)this + 0x2d8) <= g_four53207c) {
        unsigned char *flags = (unsigned char *)((char *)this + 0x5d);
        *(unsigned char *)((char *)this + 0x5e) = 0;
        if (state == 5) {
            *flags &= ~0x02;
            *flags &= ~0x01;
            *flags |= 0x04;
            *(int *)((char *)this + 0x238) = *(int *)((char *)this + 0x238) + 1;
            *(int *)((char *)this + 0x2c8) = 6;
            *(int *)((char *)this + 0x2c0) = g_pt6_532080;
            *(int *)((char *)this + 0x26c) = 1;
            *(int *)((char *)this + 0x2d8) = 0;
        } else if (state == 6) {
            IAmStuckHelpMe();
        } else {
            *flags |= 0x02;
            *flags &= ~0x02;
            *flags |= 0x04;
            *(int *)((char *)this + 0x2c8) = 5;
            *(int *)((char *)this + 0x2c0) = 0x3f800000;   // 1.0f as an IMMEDIATE, not a pool load
            *(int *)((char *)this + 0x26c) = 1;
            *(int *)((char *)this + 0x2d8) = 0;
        }
        goto atM;
    }
    DecideWhereToGo(dt);
atM:

    // M -- accumulate the wrong-way timer only while we are still driving toward the saved section.
    state = *(int *)((char *)this + 0x2c8);
    if (state != 0 && state != 7 &&
        0 < *(int *)(*(char **)((char *)this + 0x60) + 0x58) &&
        *(char **)((char *)this + 0x68) != 0) {
        if (*(int *)((char *)this + 0x270) == *(int *)((char *)this + 0x68) &&
            *(int *)((char *)this + 0x274) == *(int *)((char *)this + 0x6c))
            *(float *)((char *)this + 0x2d8) += dt;
        else
            *(int *)((char *)this + 0x2d8) = 0;
    }

    // N -- the weapon idle timer: hold the trigger down for 10 s with nothing to shoot and it fires.
    cLegoWeapon *w = gTheGameManager.m_weaponsMgr->DoesRacerHaveAWeapon(
        *(cLegoRacer **)(*(char **)((char *)this + 0x58) + 0x1bc));
    if (w != 0 && *(float *)((char *)this + 0x2e4) > g_zero52f2f0)
        *(float *)((char *)this + 0x2e8) += dt;
    else
        *(int *)((char *)this + 0x2e8) = 0;
    if (*(float *)((char *)this + 0x2e8) > g_ten532088) {
        *(int *)((char *)this + 0x2e8) = 0;
        *(int *)((char *)this + 0x2e4) = DAT_005320b4;    // 0.1f as a bit pattern
        *(unsigned char *)((char *)this + 0x5d) |= 8;
    }
    if (*(float *)((char *)this + 0x2e4) > g_zero52f2f0)
        *(float *)((char *)this + 0x2e4) -= dt;
    else
        *(unsigned char *)((char *)this + 0x5d) &= ~8;

    // O -- in story mode, a racer that has lapped the field loses its "locked" flag.
    if (gTheGameManager.m_gameMode == 4) {
        char *mgr = *(char **)((char *)gTheGameManager.m_raceMgr + 0x64);
        if (mgr != 0) {
            int n = *(int *)(mgr + 0x138);
            int i = 0;
            while (i < n &&
                   *(int *)(mgr + 0x140 + i * 0x44) != (int)*(char **)((char *)this + 0x58))
                i = i + 1;
            if (i < n) {
                char *e = mgr + 0x140 + i * 0x44;
                if (e != 0 && *(int *)(e + 0x2c) > *(int *)(e + 0x30)) {
                    *(int *)((char *)this + 0x218) = 0;
                    *(unsigned char *)((char *)this + 0x5d) &= ~0x10;
                    *(unsigned char *)((char *)this + 0x5d) &= ~8;
                }
            }
        }
    }

    // P -- the OG's own words: if the racer's session flag bit 0 is set and we are not idle, or a script
    // is active, drop all four per-frame flags. [0x00572f94] = cEventList::m_bAnyScriptActive (a scripted event list is running).
    char *m2 = *(char **)((char *)this + 0x58);
    int sessFlag;
    if ((unsigned char)(*(unsigned int *)(m2 + 8) >> 0xd) == 3)
        sessFlag = *(int *)(*(char **)(m2 + 0x1bc) + 0xd8);
    else
        sessFlag = *(int *)(*(char **)(*(char **)(m2 + 0x39c) + 0x5c) + 0xd8);
    if ((((sessFlag & 1) == 1 && *(int *)((char *)this + 0x2c8) != 0) ||
         cEventList::m_bAnyScriptActive != 0)) {
        *(unsigned char *)((char *)this + 0x5e) = 0;
        *(unsigned char *)((char *)this + 0x5f) = 0;
        *(unsigned char *)((char *)this + 0x5c) = 0;
        *(unsigned char *)((char *)this + 0x5d) = 0;
    }
    return 1;
}
