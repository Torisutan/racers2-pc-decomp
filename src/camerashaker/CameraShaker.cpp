// Camera Shaker.cpp — cEffectCameraShaker. PS2 twin Camera Shaker.cpp / cEffectCameraShaker. Backend base.
// Found via tools/worklist.py; body-confirmed vs PS2 0x2eb9b0.

#include "CameraShaker.h"

// cEffectCameraShaker::GetNextShake()  (OG 0x00470090, 0x1f bytes; PS2 0x002eb9b0) — if the shake pool is
// full (count @+0x680 == 0x20) return 0; otherwise bump the count and return the address of the next shake
// record (this + i*0x34). Body-confirmed vs PS2 0x2eb9b0.
// REIMPLEMENTED reg-alloc/schedule FLOOR (no golden), behaviorally exact. 47.6% ALL backends: the OG keeps
// `i` in EDX and does `inc edx` in-place AFTER the i*0x34 lea-chain (lea i*3; lea i*13; lea this+i*13*4);
// VC6 assigns `i` to EAX and computes `i+1` FIRST (into edx) before the offset, on every source shape tried.
int cEffectCameraShaker::GetNextShake()
{
    char *b = (char *)this;
    int i = *(int *)(b + 0x680);
    if (i == 0x20)
        return 0;
    *(int *)(b + 0x680) = i + 1;
    return (int)(b + i * 0x34);
}

// The shake record this body fills, as a TU-local POD view (stride 0x34, include/CameraShaker.h notes).
// POD on purpose: a 3-float POD member copies ELEMENTWISE, which is what the OG's
// `lea ecx,[eax+0x24]` + three [ecx]/[ecx+4]/[ecx+8] stores are.  Vector (include/Maths.h) must NOT be
// used here -- its ctor/assignment are out-of-line, which would emit a call instead of the inline stores.
struct Vec3fView { float x, y, z; };
struct ShakeRecordView {
    int kind;             // +0x00
    Vec3fView pad04;      // +0x04..+0x0c -- the position Vector, left UNTOUCHED by this body
    float a1, a2;         // +0x10, +0x14 -- the SAME value twice
    float pad18;          // +0x18 -- UNTOUCHED by this body
    float m1, m2;         // +0x1c, +0x20 -- the SAME value twice
    Vec3fView at;         // +0x24..+0x2c
    cLegoRacer *racer;    // +0x30
};                          // 0x34 = the pool stride (GetNextShake: this + i*0x34)

// cEffectCameraShaker::StartGlobalShake(float,float,cLegoRacer*)  (OG 0x0046ff90, 0x66 bytes, 27 insns;
// PS2 0x2eb890 size 0x68 [LR2.MAP:17656]) -- claim a record from the pool and fill it with KIND 1 and no
// position: `a` into +0x10 AND +0x14, `amount` into +0x1c AND +0x20, three 0.0f into +0x24..+0x2c and the
// racer into +0x30 (stored UNCHECKED).  Does NOTHING when the pool is full (GetNextShake 0x00470090
// returns 0) -- the single null-guard branch, one exit (ADD ESP,0xC / RET 0xC at 0x0046fff0).
// thiscall, RET 0xC = exactly THREE stack params, so a (float,float) truncation is excluded by the ret
// immediate.  PS2 is field-for-field identical and stores the zeros straight from $zero -- the three
// stack temps ([ESP]/[ESP+4]/[ESP+8], each written once as the immediate 0 and read back once) are the
// PC-side materialisation of that same POD copy.
// NO globals, NO pool constant and NO vtable read in this body; the only callee is GetNextShake, reached
// by direct reloc (e8 f8 00 00 00 at 0x0046ff93 -> 0x00470090).
void cEffectCameraShaker::StartGlobalShake(float a, float amount, cLegoRacer *racer)
{
    ShakeRecordView *r = (ShakeRecordView *)GetNextShake();
    if (r != 0) {
        Vec3fView zero = { 0.0f, 0.0f, 0.0f };
        r->kind = 1;
        r->a1 = a;
        r->a2 = a;
        r->m1 = amount;
        r->m2 = amount;
        r->at = zero;               // +0x24..+0x2c, elementwise
        r->racer = racer;
    }
}
