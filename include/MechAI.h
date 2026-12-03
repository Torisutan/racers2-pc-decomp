// Mech AI.cpp - cMechAIObject. PS2 twin Mech AI.cpp / cMechAIObject. Anchored by GetObjectSize = `mov eax,0x2e0; ret`
// (unique @0x00459940, single vtable ref -> no ICF fold). GetObjectSize sweep. See [[legoweapons-subsystem]].

#ifndef MECHAI_H
#define MECHAI_H

#include "Object.h"   // cObject spine -- the real base method (InitialiseObject 0x004a2f10)

struct sInitMechAIObject;

// Two float constants multiplied (x87, not folded) to seed the start-sequence timer (product = 3.2f).
extern float g_pt8_53221c;   // base value
extern float g_four5303a4;   // scale

struct cMechAIObject {
    cMechAIObject(sInitMechAIObject &init);   // 0x00459910 [declared-only ctor; masked reloc]
    int  GetObjectSize();          // 0x00459940 (PS2 cMechAIObject::GetObjectSize) -- return 0x2e0
    // 0x00459950 (cObject vtable slot 4; PS2 InitialiseObject__13cMechAIObjectFv 0x00331800).
    // ICF FOLD: this one PC address is BOTH cMechAIObject slot 4 (vtable 0x0053227c) and
    // cBergAIObject slot 4 (vtable 0x00531f40) -- the two bodies are byte-identical, so the linker
    // folded them. It is defined here because the ORACLE names this address's PS2 twin
    // cMechAIObject::InitialiseObject and puts it in Mech AI.cpp; cBergAIObject shares the code, not
    // the ownership. Do NOT also define it in BergAI.cpp (that would be a real duplicate address).
    void InitialiseObject();
    void StartSequenceInitiated(); // 0x00459ab0 (PS2 0x331980)  timer @+0x2a8 = base*scale (3.2f)
    // 0x0045b060 (PS2 CheckpointTest__13cMechAIObjectFf @0x0033dbc0) -- ORACLE-ATTESTED. Decide, with
    // hysteresis, whether this AI thinks it is heading the wrong way round. Structurally identical to
    // cCarAIObject::CheckpointTest(float) 0x00458a70 (the parallel AI class); only two member offsets
    // differ -- the wrong-way flag is at +0x2d4 here (cCarAIObject: +0x2b0) and the hysteresis timer at
    // +0x2b8 (cCarAIObject: +0x2d0).
    void CheckpointTest(float dt);
};

// cRegisterMechAIObject — object-registry factory for cMechAIObject (PS2 cRegisterMechAIObject, Mech AI.cpp).
struct cRegisterMechAIObject {
    void *MakeGameObj(int version, void *initData);   // 0x004598e0  new(0x2e0) + cMechAIObject ctor
};

#endif // MECHAI_H
