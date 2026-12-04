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
    *(int *)((char *)this + 0x2a8) = DAT_00531edc;
    *(int *)((char *)this + 0x2e4) = DAT_00531f00;
}

#include "RaceControl.h"      // g_raceMgr @0x00554474 -- its +0x64 is the race context
#include "WeaponsManager.h"   // g_weaponsManager @0x005544a4
#include "PoolConstants.h"    // g_pt05_52fae0 (= 0.05f), g_one52f2d0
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
// **BYTE MATCH (24x). TWO STATEMENT PLACEMENTS ARE LOAD-BEARING - DO NOT TIDY EITHER:**
//  1. The two loop bumps must BOTH sit in the `for` increment as `i++, e += 0x44`. Putting `e += 0x44`
//     at the body end emits the e-bump BEFORE the i-bump and costs 1.5 (97.0 vs 98.5).
//  2. The `+0x2e0` clear must sit BETWEEN the cooldown subtraction and the store-back - the OG emits
//     `fld [esi+740]` / `fsub [#]` / `mov [esi+736],0` / `fst [esi+740]`. Clearing before the whole
//     cooldown computation costs the last 1.5 (98.5 vs 100.0 byte-identical).
// A do-while with both bumps at the end was tried earlier and is markedly WORSE (81.5%) - do not retry.
void cBergAIObject::BergSMASH()
{
    char *t = (char *)this;
    if (gTheGameManager.m_gameMode == 4) {
        int ctx = *(int *)((char *)gTheGameManager.m_raceMgr + 100);
        if (ctx != 0) {
            int   found = 0;
            int   i     = 0;
            char *e     = (char *)ctx;
            for (; i < *(int *)(ctx + 0x138); i++, e += 0x44) {
                if (*(int *)(e + 0x140) == *(int *)(t + 0x58)) {
                    found = ctx + i * 0x44 + 0x140;
                    break;
                }
            }
            if (found != 0 && *(int *)(found + 0x2c) > *(int *)(found + 0x30))
                return;
        }
    }
    int payload[2];
    payload[0] = *(int *)(*(int *)(t + 0x58) + 0x39c);
    payload[1] = 9;
    ((cBergEventSink *)gTheGameManager.m_weaponsMgr)->PostEvent(&DAT_00576ff8, payload);
    ((cBergEventSink *)gTheGameManager.m_weaponsMgr)->PostEvent(&DAT_00577010,
        *(void **)(*(int *)(t + 0x58) + 0x39c));
    float c = *(float *)(t + 0x2e4) - g_pt05_52fae0;
    *(int *)(t + 0x2e0) = 0;
    *(float *)(t + 0x2e4) = c;
    if (c < g_one52f2d0)
        *(float *)(t + 0x2e4) = 1.0f;
}
