#ifndef LR2_CAMERASHAKER_H
#define LR2_CAMERASHAKER_H

// Camera Shaker.cpp — cEffectCameraShaker (camera-shake effect; a pool of up to 0x20 shake records @stride
// 0x34). PS2 oracle: Camera Shaker.cpp / cEffectCameraShaker (LR2.MAP). PC GetNextShake @0x00470090.
// Found via tools/worklist.py, body-confirmed vs PS2 0x2eb9b0. this-offset casts (no full layout).

struct Vector;
struct cLegoRacer;

struct cEffectCameraShaker {
    int GetNextShake();   // 0x00470090  claim the next free shake record (@this + i*0x34), bump count @+0x680
    // 0x00470000. Signature is the LR2.MAP demangling, exact:
    // MakeAShake__19cEffectCameraShakerFiR6VectorfffP10cLegoRacer. Claims a record via GetNextShake and
    // fills it: kind @+0x00, the Vector copied to +0x04..+0x0c, `a` duplicated into +0x10 AND +0x14,
    // `b` -> +0x18, `amount` duplicated into +0x1c AND +0x20, +0x24..+0x2c zeroed, racer -> +0x30.
    // Silently does nothing when the pool is full (GetNextShake returns null).
    void MakeAShake(int kind, Vector &at, float a, float b, float amount, void *racer);
    // 0x0046ff90. Signature is the LR2.MAP demangling, exact:
    // StartGlobalShake(float,float,cLegoRacer*) -- docs/reference/LR2.MAP:17656, PS2 0x2eb890 size 0x68
    // (Camera Shaker.cpp). Claims a record via GetNextShake and does NOTHING when the pool is full, then
    // fills it with KIND 1 and no position: arg1 duplicated into +0x10 AND +0x14, arg2 duplicated into
    // +0x1c AND +0x20, +0x24..+0x2c zero, racer -> +0x30 (stored unchecked). thiscall, RET 0xC = exactly
    // THREE stack parameters, so a (float,float) truncation is excluded by the ret immediate.
    // DECLARED ONLY -- the body is NOT built yet (status.json 0x0046ff90 is IDENTIFIED). Retail evidence:
    // docs/evidence/camerashaker/evidence-0046ff90-StartGlobalShake.md. The two retail callers are proven
    // from e8 bytes: 0x00480ce4 cCameraShakeEvent::Execute (byte-DONE, 1.0f/10.0f/NULL) and 0x0048a528
    // cWeaponShockwave::UpdateObject (unbuilt, m_ShockBuildTime/10.0f/NULL).
    void StartGlobalShake(float a, float b, cLegoRacer *racer);
};

#endif // LR2_CAMERASHAKER_H
