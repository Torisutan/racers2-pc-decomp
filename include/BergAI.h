// Berg AI.cpp - cBergAIObject. PS2 twin Berg AI.cpp / cBergAIObject. Anchored by GetObjectSize = `mov eax,0x2e8; ret`
// (unique @0x004534d0, single vtable ref -> no ICF fold). GetObjectSize sweep. See [[legoweapons-subsystem]].

#ifndef BERGAI_H
#define BERGAI_H

struct sInitBergAIObject;

// Pool float constants (bit patterns, stored via integer moves): 0.8f and 2.0f.
extern int DAT_00531edc;   // 0.8f  (0x3f4ccccd)
extern int DAT_00531f00;   // 2.0f  (0x40000000)

struct cBergAIObject {
    cBergAIObject(sInitBergAIObject &init);   // 0x00453480 [declared-only ctor; masked reloc]
    int  GetObjectSize();          // 0x004534d0 (PS2 cBergAIObject::GetObjectSize) -- return 0x2e8
    void StartSequenceInitiated(); // 0x00453620 (PS2 0x35e100)  arm start-sequence timers @+0x2a8=0.8f, +0x2e4=2.0f
    void BergSMASH();              // 0x00454b00 (PS2 BergSMASH__13cBergAIObjectFv 0x35ff30)
};

// cRegisterBergAIObject — object-registry factory for cBergAIObject (PS2 cRegisterBergAIObject, Berg AI.cpp).
struct cRegisterBergAIObject {
    void *MakeGameObj(int version, void *initData);   // 0x00453450  new(0x2e8) + cBergAIObject ctor
};

#endif // BERGAI_H
