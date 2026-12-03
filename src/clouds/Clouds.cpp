// Clouds.cpp — cClouds object-registry factory. PS2 twin Clouds.cpp. Backend base.

#include "Clouds.h"

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new
extern void  operator delete(void *p);                         // 0x004a41b0
extern cRenderer *gpRenderer;                                  // *(cRenderer**)0x00549dfc

#include "ArrayConstruct.h"   // ArrayConstruct 0x00401020 + TrivialElementCtor 0x00409190 (both declared-only)

// cCloud::cCloud()  (OG 0x0046ae60, 0x34 bytes; PS2 `cCloud::cCloud()` 0x2f5930, 80B) — seed ONE cloud
// record: mode word @+0 = 2, the SHORT @+8 = 0, then run the trivial element ctor over the four 0x18-byte
// sub-records starting at +0x20.
//
// **cCloud IS A DIFFERENT CLASS FROM cClouds (plural)**, which owns the rest of this TU. PS2 Clouds.cpp
// defines cClouds::InitialiseObject 0x2f5470 -> **cCloud::cCloud 0x2f5930** -> cClouds::ShutDownObject
// 0x2f5980, and the PC runs 0x0046aab0 -> THIS -> 0x0046aea0: the middle entry on both platforms. It is a
// CTOR (it returns `this` in eax), takes no arguments, and no existing row claims the name.
//
// The four calls are the SHARED generic helper 0x00401020 with the SHARED trivial element ctor 0x00409190
// -- `ArrayConstruct(p, 8, 1, TrivialElementCtor)` per sub-record, exactly the spelling five other TUs
// already use. The OUTER 4-iteration loop with stride 0x18 is written out here; only the inner call is the
// helper.
//
// EXTENT: 5 bytes of 0x90 leading filler (InitialiseObject ends 0x0046ae5a); ends `c3` at +0x33.
//
// **THE +8 STORE IS A WORD, NOT A DWORD** (`66 c7 43 08 00 00`) -- a short/unsigned short, and writing it
// as an int would not match.
cCloud::cCloud()
{
    char *b = (char *)this;
    *(int *)b = 2;
    *(short *)(b + 8) = 0;

    char *p = b + 0x20;
    int n = 4;
    do {
        ArrayConstruct(p, 8, 1, TrivialElementCtor);
        p += 0x18;
    } while (--n);
}

// cClouds::ShutDownObject()  (OG 0x0046aea0, 0x51; PS2 ShutDownObject__7cCloudsFv 0x2f5980, vtable slot 7) —
// free the cloud vertex buffer (+0x1d8), unload the two cloud textures (+0x1e4 then +0x1e0), then run the
// cObject base teardown.
void cClouds::ShutDownObject()
{
    if (buf1d8 != 0)
        operator delete(buf1d8);
    buf1d8 = 0;
    gpRenderer->UnloadTexture(tex1e4, 1);
    gpRenderer->UnloadTexture(tex1e0, 1);
    ((cObject *)this)->ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
}

// cClouds::~cClouds()  (OG 0x0046aaa0, 0xb bytes; PS2 0x2f6010) — restore the vtable and tail-chain the cObject
// base destructor. Single inheritance, one vtable, so the whole body is `mov [ecx],&vt` + `jmp cObject::~cObject`.
// The OG bytes are `c7 01 ac 29 53 00 / e9 25 84 03 00`, and that rel32 decodes to 0x004a2ed0 = cObject::~cObject.
// auto_inline(off) keeps the body out-of-line so the ??_G thunk at 0x0046aa80 emits a real masked-reloc CALL.
extern int cClouds_vt;   // 0x005329ac
#pragma auto_inline(off)
void cClouds::RealDtor()
{
    *(int **)this = &cClouds_vt;
    ((cObject *)this)->RealDtor();   // cObject::~ 0x004a2ed0 (real base destructor)
}
#pragma auto_inline(on)

// cClouds::~cClouds() [scalar deleting destructor]  (OG 0x0046aa80, 0x1e bytes) — MSVC ??_G thunk (vtable
// slot 0): run ~cClouds(), then operator delete(this) iff the deleting flag (hidden arg bit0) is set.
void *cClouds::ScalarDeletingDtor(char flags)
{
    RealDtor();
    if (flags & 1) operator delete(this);
    return this;
}

// cRegisterClouds::MakeGameObj(int, void*)  (OG 0x46b2c0, 0x25 bytes) — allocate a cClouds (0x1e8) and construct it from
// the init data; null on allocation failure. Correlated to PS2 cRegisterClouds::MakeGameObj by unique object size 0x1e8.
void *cRegisterClouds::MakeGameObj(int version, void *initData)
{
    cClouds *obj = (cClouds *)::operator new(0x1e8);
    if (obj != 0)
        return new (obj) cClouds(*(sInitClouds *)initData);
    return 0;
}
// cClouds::UpdateObject(float)  (OG 0x0046af00, 0xc1 bytes; PS2 UpdateObject__7cCloudsFf 0x2f59f0, slot 6) --
// drift every cloud by its velocity, then wrap x and z (NOT y) back inside [-halfWidth, +halfWidth] by one
// full width. Records at +0x1d8, count at +0x1dc, stride 0x94; position at record+0xc..+0x14 and velocity at
// record+0x18..+0x20, which is why the OG pre-biases the walking pointer by 0xc and then indexes [0..5].
//
// SIZE 0xc1 RE-DERIVED AND CONFIRMED: `ret 4` at 0x0046afbe, fifteen `90` bytes, next function at the
// 16-byte-aligned 0x0046afd0.
//
// x87 BUT NOT A REJECT: every sequence is a clean fld / fadd|fsub|fcomp / fstp with no FXCH, no FLD STn and
// no value left on the stack across a branch. The only frame slot is the one float the OG makes with
// `push ecx`.
//
// THE ARITHMETIC FORMS ARE READ OFF THE LISTING, and they are deliberately asymmetric:
//   * `w + w` -- the OG emits `fadd st0,st0` (self-add), NOT a multiply. Writing `w * 2.0f` would fetch a
//     pooled 2.0f and emit fmul. The PS2 decompiler renders it as `* 2.0`; that is a rendering artifact.
//   * the WRAP-UP is compound (`p[0] += span`) -- VC6 loads the RHS first, matching `fld span; fadd [edx]`;
//   * the WRAP-DOWN is explicit (`p[0] = p[0] - span`) -- the explicit form loads x first, matching
//     `fld [edx]; fsub span`. Using `-=` there would flip the operand order.
//   * comparisons follow the `fld A; fcomp B` + `test ah,0x41` rule = source `A > B`, so the guards are
//     written `-halfWidth > p[0]` and `p[0] > halfWidth`, not the reversed forms the twin prints.
//
// The half-width at +0xb8 is RE-READ for all four comparisons (the OG reloads `[ecx+0xb8]` every time) and
// the loop bound at +0x1dc is RE-READ at the bottom -- neither is cached.
int cClouds::UpdateObject(float dt)
{
    float span = *(float *)((char *)this + 0xb8) + *(float *)((char *)this + 0xb8);
    // The record base is read BEFORE the count guard (the OG loads [ecx+0x1d8] ahead of `test edx,edx`)
    // while the +0xc position bias is applied AFTER it (`lea edx,[eax+0xc]` sits past the `jle`).
    char *base = (char *)buf1d8;

    if (*(int *)((char *)this + 0x1dc) > 0) {
        float *p = (float *)(base + 0xc);
        int i = 0;
        do {
            p[0] += p[3];
            p[1] += p[4];
            p[2] += p[5];

            if (-*(float *)((char *)this + 0xb8) > p[0])
                p[0] += span;
            else if (p[0] > *(float *)((char *)this + 0xb8))
                p[0] = p[0] - span;

            if (-*(float *)((char *)this + 0xb8) > p[2])
                p[2] += span;
            else if (p[2] > *(float *)((char *)this + 0xb8))
                p[2] = p[2] - span;

            i++;
            p = (float *)((char *)p + 0x94);
        } while (i < *(int *)((char *)this + 0x1dc));
    }
    return 0;
}

// cRegisterClouds::cRegisterClouds()  (OG 0x0046b2a0, 0x1a bytes; `ret` at 0x0046b2b9, then SIX `90`
// before cRegisterClouds::MakeGameObj at 0x0046b2c0 -- the +0x20 spacing this vein always shows).
// ORACLE: LR2.MAP 8426/8429 place gRegisterClouds and pRegisterClouds in `Clouds.cpp`, this TU.
//
// The tenth instance of the 0x1a registration idiom. **NOTE THE ENCODING DIFFERS FROM THE cFlare/cSkyBox
// FAMILY WITHOUT THE SHAPE DIFFERING: because the registry global is NOT already in a register, the
// receiver load is `b9 <imm32>` (`mov ecx,0x00571640`, 5 bytes) and the vtable store is the absolute
// form `c7 05 <abs32> <imm32>` (10 bytes) rather than `c7 06 <imm32>`. 5 + 5 + 5 + 10 + 1 == 0x1a, the
// same total as every other initialiser in the vein.**
//
// The pushed literal is at 0x00546fbc and READS "cClouds".
// **The match cannot confirm the string: the push operand is a masked reloc.**
//
// Corroboration independent of the codegen: MakeGameObj at +0x20 opens `push 0x1e8`, the cClouds object
// size this header already recorded from the ALREADY-BYTE-MATCHED factory (0x0046b2c0, DONE).
#include "ClassRegistration.h"   // (via Clouds.h) cClassRegistration ctor 0x004bd200, declared-only

extern int cRegisterClouds_vt;       // 0x00532a08 -- slots NOT read

inline cRegisterClouds::cRegisterClouds()
    : cClassRegistration((char *)"cClouds")
{
}

cRegisterClouds gRegisterClouds;     // 0x00571640
