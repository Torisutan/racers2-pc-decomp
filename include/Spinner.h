#ifndef LR2_SPINNER_H
#define LR2_SPINNER_H

#include "Object.h"   // cObject spine -- the real base teardown (cObject::ShutDownObject 0x004a2fe0)

// cSpinner.cpp — cSpinner object-registry factory (PS2 twin cSpinner.cpp / cRegisterSpinner). Object size 0x90; assigned
// via ctor disambiguation: object-type tag 0xd (== PS2 objType 0xd00, unique to cSpinner in the 0x90 pair with cAmbientLight). Backend base.
struct sInitSpinner;
struct cSpinner {
    // 30.11.2026 (Scripted Events.cpp raw cleanup): the spin value cSpinnerEvent::Execute 0x00480d30 writes
    // (`fstp [ecx+0x64]`) and CalculateRotationQuat 0x004d7460 reads. The span before it is the object's
    // base, not modelled in this view. [name inferred]
    char  _pad00[0x64];             // +0x00
    float m_spinValue;              // +0x64
    cSpinner(sInitSpinner &init);   // 0x4d73f0 [declared-only ctor; masked reloc]
    void ShutDownObject();          // 0x004ba270 (slot 7) tail-call the cObject base teardown
    // 0x004d7460 [declared-only; the definition lives in this TU's own gap, not yet reconstructed].
    // NAME IS ORACLE, NOT INFERENCE: LR2.MAP's call tree puts CalculateRotationQuat__8cSpinnerFv
    // (cSpinner.cpp) as the sole child of Execute__13cSpinnerEventFv (Scripted Events.cpp), and the
    // addressed table carries cSpinner::CalculateRotationQuat() at PS2 0x002FE680, size 0xd8, with no
    // PC row yet claiming it. cSpinnerEvent::Execute tail-jumps here after writing the spin value to
    // +0x64, and the body at 0x004d7460 reads [esi+0x64] and writes [esi+0x68]/[esi+0x6c] -- a
    // rotation quaternion rebuilt from that field, which is what the name says.
    void CalculateRotationQuat();
};
// **THE cClassRegistration BASE IS REQUIRED, NOT COSMETIC (36v):** the dynamic initializer at
// 0x004d7840 runs the base ctor 0x004bd200 with the name "cSpinner" (@0x0054acd0) and then overwrites
// the installed vtable with this class's own (0x00536b84) at the global 0x0067bb40. Without the base
// there is no `m_vt` to overwrite and no ctor to call. cRegisterSpinner has NO data members of its own,
// so this adds the base's 0x1c bytes and nothing else. **Spinner.h has exactly ONE includer
// (src/spinner/cSpinner.cpp), so the edit's blast radius is a single dir -- measured before editing.**
#include "ClassRegistration.h"   // cClassRegistration + its ctor 0x004bd200 (declared-only)

struct cRegisterSpinner : cClassRegistration {
    cRegisterSpinner();                               // 0x004d7840  the file-scope initializer
    void *MakeGameObj(int version, void *initData);   // 0x4d7860  new(0x90) + cSpinner ctor
};

#endif // LR2_SPINNER_H