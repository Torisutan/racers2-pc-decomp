// Berg AI.cpp - cBergAIObject. PS2 twin Berg AI.cpp / cBergAIObject. Anchored by GetObjectSize = `mov eax,0x2e8; ret`
// (unique @0x004534d0, single vtable ref -> no ICF fold). GetObjectSize sweep. See [[legoweapons-subsystem]].

#ifndef BERGAI_H
#define BERGAI_H

// (the ctor takes the plain sInitCObject: LR2.MAP __ct__13cBergAIObjectFR12sInitCObject)

// Pool float constants (bit patterns, stored via integer moves): 0.8f and 2.0f.
extern float DAT_00531edc;   // 0x00531edc  (= 0.8f, bits 0x3f4ccccd)
extern float DAT_00531f00;   // 0x00531f00  (= 2.0f, bits 0x40000000)

#include "CarAI.h"   // cLegoAIObject -- the real base (PS2 chain cBergAIObject : cLegoAIObject : cAIObject : cObject)

// Own fields from StartSequenceInitiated / BergSMASH (names [inferred]). Size 0x2e8 = GetObjectSize.
struct cBergAIObject : cLegoAIObject {
    float m_windUpTimer;           // +0x2a8  start-sequence wind-up (0.8)
    int   _unk2ac;                 // +0x2ac  not yet modelled
    int   m_state;                 // +0x2b0  PinkMe sets 1 (the same slot as cMechAIObject::m_state) [inferred]
    int   _unk2b4;                 // +0x2b4  not yet modelled
    float m_directionTime;         // +0x2b8  accumulated disagreement in CheckpointTest
    char  _unk2bc[0x2d4 - 0x2bc];  // +0x2bc..+0x2d3 not yet modelled
    int   m_lineDirection;         // +0x2d4  direction passed to IsPointInFront (as cMechAIObject)
    char  _unk2d8[0x2e0 - 0x2d8];  // +0x2d8..+0x2df not yet modelled
    int   m_smashing;              // +0x2e0  cleared by BergSMASH
    float m_smashCooldown;         // +0x2e4  start 2.0; BergSMASH winds it down by 0.05, clamped at 1.0

    cBergAIObject(sInitCObject &init);   // 0x00453480 (PS2 __ct__13cBergAIObjectFR12sInitCObject)
    int  GetObjectSize();          // 0x004534d0 (PS2 cBergAIObject::GetObjectSize) -- return 0x2e8
    void StartSequenceInitiated(); // 0x00453620 (PS2 0x35e100)  arm start-sequence timers @+0x2a8=0.8f, +0x2e4=2.0f
    void CheckpointTest(float dt); // 0x00454990 (PS2 CheckpointTest__13cBergAIObjectFf)
    void BergSMASH();              // 0x00454b00 (PS2 BergSMASH__13cBergAIObjectFv 0x35ff30)
    void ExaminePerception();      // 0x00454070 (PS2 ExaminePerception__13cBergAIObjectFv)
    virtual void PinkMe();         // 0x00454790 (PS2 PinkMe__13cBergAIObjectFv; cLegoAIObject slot 24)
    int  DoObstacleAvoid();        // 0x004541f0 [declared-only]
    int  DoCheckpointInteraction(); // 0x004544a0 [declared-only]
};
typedef char _chk_cBergAIObject_size[(sizeof(cBergAIObject) == 0x2e8) ? 1 : -1];

// cRegisterBergAIObject — object-registry factory for cBergAIObject (PS2 cRegisterBergAIObject, Berg AI.cpp).
struct cRegisterBergAIObject {
    void *MakeGameObj(int version, void *initData);   // 0x00453450  new(0x2e8) + cBergAIObject ctor
};

// Registration pointer(s) the link pass calls GetVersionNum (vtable slot 2) through. NAMES ATTESTED:
// LR2.MAP .sdata of this compiland; the PC slot holds the registration object whose ctor registers
// the class named in the comment.
struct cClassRegistration;
extern cClassRegistration *pBergAIObj;   // 0x00543560  (Berg AI.cpp, "cBergAIObject")

#endif // BERGAI_H
