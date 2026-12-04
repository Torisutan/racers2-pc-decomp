// Berg AI.cpp - cBergAIObject. PS2 twin Berg AI.cpp / cBergAIObject. Backend base.

#include "BergAI.h"

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

// cBergAIObject::GetObjectSize()  (OG 0x004534d0; PS2 cBergAIObject::GetObjectSize) -- the object size.
int cBergAIObject::GetObjectSize()
{
    return 0x2e8;
}

// cRegisterBergAIObject::MakeGameObj(int, void*)  (OG 0x00453450, 0x25 bytes) — allocate a cBergAIObject (0x2e8
// = its GetObjectSize) and construct from init data; null on alloc fail. Correlated to PS2 by unique size 0x2e8.
void *cRegisterBergAIObject::MakeGameObj(int version, void *initData)
{
    cBergAIObject *obj = (cBergAIObject *)::operator new(0x2e8);
    if (obj != 0)
        return new (obj) cBergAIObject(*(sInitBergAIObject *)initData);
    return 0;
}

// cBergAIObject::StartSequenceInitiated()  (OG 0x00453620, 0x18 bytes; PS2 0x0035e100) — arm the Berg's start-of-
// sequence timers: the wind-up time (@+0x2a8 = 0.8f) and the release time (@+0x2e4 = 2.0f), both pooled float consts.
void cBergAIObject::StartSequenceInitiated()
{
    m_windUpTimer = DAT_00531edc;
    m_smashCooldown = DAT_00531f00;
}

#include "RaceControl.h"      // g_raceMgr @0x00554474 -- its +0x64 is the race context
#include "WeaponsManager.h"   // g_weaponsManager @0x005544a4
#include "PoolConstants.h"    // g_pt05_52fae0 (= 0.05f), g_one52f2d0
#include "LegoBergRacer.h"   // cBergSkeleton::m_racer (+0x39c)
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)

// The two script-event name blocks BergSMASH fires. Content-independent for the match (masked relocs).
extern int DAT_00576ff8;   // 0x00576ff8
extern int DAT_00577010;   // 0x00577010

// [inferred] the weapons-manager leg BergSMASH uses: slot 15 (vtable +0x3c) posts a scripted event.
struct cBergEventSink {
    virtual void v00() {} virtual void v01() {} virtual void v02() {} virtual void v03() {}
    virtual void v04() {} virtual void v05() {} virtual void v06() {} virtual void v07() {}
    virtual void v08() {} virtual void v09() {} virtual void v10() {} virtual void v11() {}
    virtual void v12() {} virtual void v13() {} virtual void v14() {}
    virtual void PostEvent(void *name, void *payload);   // slot 15 (vtable +0x3c)
};

// cBergAIObject::BergSMASH()  (OG 0x00454b00, 0xdb; PS2 BergSMASH__13cBergAIObjectFv 0x35ff30) --
// body-confirmed. The iceberg's smash attack. During an actual race (g_quitState == 4) with a live race
// context (g_raceMgr+0x64), it first looks this berg's racer (+0x58) up in the context's 0x44-stride
// entry table (base +0x140, count +0x138); if that entry is found and its +0x2c still exceeds its +0x30,
// the smash is SUPPRESSED and the call returns. Otherwise it fires two scripted events through the
// weapons manager (slot 15) -- the first carrying a two-dword payload of the racer's +0x39c handle and
// the literal 9 -- then clears +0x2e0 and winds the cooldown at +0x2e4 down by 0.05, clamped at 1.0.
// 2026-12-04: rewritten on real members (cCheckPointSupervisor::m_objects, cBergSkeleton::m_racer); the plain
// indexed lookup loop (PS2 shape) is what matches -- the old char* walk was the raw form. Keep the +0x2e0 clear
// BETWEEN the cooldown subtraction and its store-back (the OG's order).
void cBergAIObject::BergSMASH()
{
    if (gTheGameManager.m_gameMode == 4) {
        cCheckPointSupervisor *cps = gTheGameManager.m_raceMgr->m_checkPoints;
        if (cps != 0) {
            cCheckPointObjectInfo *found = 0;
            int i = 0;
            for (; i < cps->m_numObjects; i++) {
                if (cps->m_objects[i].m_mobile == m_mobile) {
                    found = &cps->m_objects[i];
                    break;
                }
            }
            if (found != 0 && found->m_lap > found->m_numLaps)
                return;
        }
    }
    cBergSkeleton *skel = (cBergSkeleton *)m_mobile;
    int payload[2];
    payload[0] = (int)skel->m_racer;
    payload[1] = 9;
    ((cBergEventSink *)gTheGameManager.m_weaponsMgr)->PostEvent(&DAT_00576ff8, payload);
    ((cBergEventSink *)gTheGameManager.m_weaponsMgr)->PostEvent(&DAT_00577010,
        ((cBergSkeleton *)m_mobile)->m_racer);
    float c = m_smashCooldown - g_pt05_52fae0;
    m_smashing = 0;
    m_smashCooldown = c;
    if (c < g_one52f2d0)
        m_smashCooldown = 1.0f;
}