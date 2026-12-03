// Lightning.cpp — cLightning object-registry factory. PS2 twin Lightning.cpp. Backend base.

#include "Lightning.h"
#include "Particles.h"     // gParticleManager.FreeParticle (0x4bd590)
#include "Renderer.h"      // cRenderer::UnloadTexture (0x4c0ee0) / UnloadMaterial (0x4c1050)

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new
extern void  operator delete(void *p);                         // 0x004a41b0
extern cRenderer *gpRenderer;                                  // *(cRenderer**)0x00549dfc
#include "RenderGroup.h"   // cRenderGroup spine -- ~cRenderGroup() 0x004a7cc0 (shared prim teardown)

// cLightning::Render()  (OG 0x004fdb20, 0xac = 54 insns, no padding -- the row's size was flagged
// UNVERIFIED by the 28i sweep and is CONFIRMED here by byte accounting; vtable slot 2).
// Owner Lightning.cpp, read from the row.
//
// The PLAIN GetZOrder/DrawBatch template THREE TIMES OVER, under nested guards.
//
// SHAPES PINNED FROM --dump-og:
//  (1) **gpRenderer IS RE-READ FOR EVERY USE -- SIX SEPARATE `mov ecx,[#]` LOADS. It is NOT cached in
//      a register across the calls, so it must NOT be cached in a local here. This is the exact
//      counterweight to 28q, where the OG loaded the same global ONCE and caching was worth +37.1:
//      the lever runs both ways and the dump decides which.**
//  (2) THE TWO particle20b8 TESTS ARE NESTED, NOT SEQUENTIAL: the outer `jz` skips BOTH draws (to
//      offset 0x75), while the inner one re-tests after the first DrawBatch has run -- so the field
//      is RE-READ between them. Branch targets computed by hand from the displacements.
//  (3) ALL THREE GUARD FAILURES JUMP TO THE SAME `pop esi / ret` at 0xaa, and the single `push esi`
//      precedes every branch -- one shared epilogue, no tail duplication here.
//  (4) The first batch passes `this` as the effect; the second and third pass the PARTICLE VALUES.
//      Modes differ too: 5 for the first, 2 for the other two.
// gpRenderer vtable view; ONLY slot 13 (+0x34) is pinned -- the no-argument call cLightning::RenderDirectly
// makes before drawing its bolts. **THE NAME IS OURS, A DESCRIPTIVE ROLE ONLY**: what is attested is the
// slot index, the __thiscall receiver (gpRenderer) and that it takes no arguments. The other slots are
// placeholders purely so slot 13 lands at +0x34.
struct cLightningRendererV {
    virtual void v0();  virtual void v1();  virtual void v2();  virtual void v3();
    virtual void v4();  virtual void v5();  virtual void v6();  virtual void v7();
    virtual void v8();  virtual void v9();  virtual void v10(); virtual void v11();
    virtual void v12();
    virtual void BeginBoltPass();       // slot 13 -> +0x34  [name ours]
    virtual void v14(); virtual void v15(); virtual void v16(); virtual void v17();
    virtual void v18();
    // slot 19 -> +0x4c. What is ATTESTED is the slot index, the __thiscall receiver (gpRenderer) and
    // that it takes ONE pointer argument -- the bolt's render group. The name is OURS.
    virtual void SubmitBoltGroup(void *renderGroup);
};

// The owner object whose frustum this culls against: a POINTER at 0x00679ef0, with the plane set at
// its +0x270. Six plane NORMALS at +0x000 (stride 0xc) and six matching plane POINTS at +0x048 -- the
// loop reads them 0x48 = six Vectors apart, which is what fixes the count at six -- and the end pointer
// at +0x090. Declared as a char* so the +0x270 is an explicit byte offset, per this file's style.
extern char *g_frustumOwner;   // 0x00679ef0

// A TU-LOCAL 3-float view rather than include/Maths.h's Vector: Vector is only FORWARD-declared in
// this TU (via Renderer.h), and pulling Maths.h in here would add declarations underneath four
// functions in this file that already byte-match. Identical layout, zero blast radius.
struct sLightPlane { float x, y, z; };

// sLightningBolt::Fn4fd580()  (OG 0x004fd580, 0x7f bytes, terminator `c3` at 0x004fd5fe then one 0x90 --
// SIZE VERIFIED AT THE TERMINATOR before use). NAME IS OURS: no oracle symbol, no PS2 name; only the
// address and the call site (cLightning::RenderDirectly runs it on every ACTIVE bolt) are attested.
//
// A FRUSTUM CULL followed by the bolt's own draw. For each plane, dot(boltPos - planePoint, planeNormal);
// if any plane reports the bolt fully behind it (d <= -radius) the bolt is off-screen and nothing is
// drawn. Otherwise refill the ribbon vertices and hand the render group to the renderer.
//
// x87 TRIAGE PASSED, not skipped: every FPU operand here is a MEMORY address (`fld [esi+7A8h]`,
// `fsub [ecx-8]`, `fmul [ecx-50h]`, `fcomp [esp+4]`). There is no `fld st(n)`, `fxch` or `fmul st,st(n)`,
// so no value lives on the x87 stack where no source spelling can name it -- the admit case.
//
// THE NEGATED RADIUS IS A NAMED LOCAL: the OG computes it ONCE before the loop and parks it in a stack
// slot (`fld [esi+7B4h] / fchs / fstp [esp+4]`), and the single `push ecx` frame is exactly that one
// 4-byte slot. An `fld`/`fstp` pair into a slot is the signal to name the float rather than inline it.
void sLightningBolt::Fn4fd580()
{
    char *b = (char *)this;
    float negRadius = -*(float *)(b + 0x7b4);

    // The plane-set base is its OWN named pointer and the end pointer is read THROUGH it: the OG does
    // `add eax,270h` and only then `mov edx,[eax+90h]`. Computing both from the global with literal
    // offsets lets VC6 fold them into a single [eax+300h] load instead.
    sLightPlane *plane = (sLightPlane *)(g_frustumOwner + 0x270);
    sLightPlane *end = *(sLightPlane **)((char *)plane + 0x90);
    while (plane < end) {
        float d = (*(float *)(b + 0x7a8) - plane[6].x) * plane->x
                + (*(float *)(b + 0x7ac) - plane[6].y) * plane->y
                + (*(float *)(b + 0x7b0) - plane[6].z) * plane->z;
        if (d <= negRadius)
            return;
        plane++;
    }

    ((cLightningThread *)this)->UpdateVertexBuffer();
    ((cLightningRendererV *)gpRenderer)->SubmitBoltGroup(rg7c8);
}

// cLightning::RenderDirectly(void *)  (OG 0x004fdbd0, 0x3d bytes; PS2 `RenderDirectly__10cLightningFPv`
// 0x371cf0, 168B; vtable slot 3) -- open the bolt pass on the renderer, then run the per-bolt draw over
// every ACTIVE bolt.
//
// ANCHOR: PS2 Lightning.cpp runs UpdateObject 0x371a90 -> Render 0x371c10 -> **RenderDirectly 0x371cf0** ->
// ShutDownObject 0x371da0, and the PC runs 0x004fda30 -> 0x004fdb20 -> THIS -> 0x004fdc10: the same slot in
// the same order on both platforms. Both rowed neighbours are src/lightning/Lightning.cpp and nothing is
// rowed between them; no existing row claims cLightning::RenderDirectly.
//
// **THE `ctx` ARGUMENT IS ACCEPTED AND NEVER READ** -- the body contains no `[esp+N]` load at all, yet the
// function ends `c2 04 00`. Same as cEffectSparkles::RenderDirectly (39t).
//
// **THE COUNT IS RE-READ EVERY ITERATION** (`mov eax,[ebx+0x2084]` INSIDE the loop), so `count` is a member
// read in the loop condition and NOT hoisted -- the same shape as cWorldSnowManager::Render (39y). VC6
// strength-reduces `bolts[i]` to a pointer stepping by the 0x7f8 record stride while `i` stays a plain int.
//
// EXTENT: 4 bytes of 0x90 leading filler (Render ends 0x004fdbcc); ends `c2 04 00` at +0x3a.
void cLightning::RenderDirectly(void *ctx)
{
    ((cLightningRendererV *)gpRenderer)->BeginBoltPass();

    for (int i = 0; i < count; i++)
        bolts[i].Fn4fd580();
}

void cLightning::Render()
{
    if (field20b4 == 0)
        return;

    if (particle20b8 != 0) {
        int v = gpRenderer->GetZOrder((const Vector *)((char *)this + 0x206c));
        gpRenderer->device->DrawBatch(5, 0, this, v);

        if (particle20b8 != 0) {
            int v2 = gpRenderer->GetZOrder((const Vector *)((char *)this + 0x206c));
            gpRenderer->device->DrawBatch(2, 0, (void *)particle20b8, v2);
        }
    }

    if (particle20bc != 0) {
        int v3 = gpRenderer->GetZOrder((const Vector *)((char *)this + 0x2078));
        gpRenderer->device->DrawBatch(2, 0, (void *)particle20bc, v3);
    }
}

// cLightningBolt::Free()  (OG 0x004fd600, 0x2b) -- tear down + free this bolt's render group (+0x7c8).
void sLightningBolt::Free()
{
    void *rg = rg7c8;
    if (rg != 0) {
        ((cRenderGroup *)rg)->~cRenderGroup();
        operator delete(rg);
        rg7c8 = 0;
    }
}

// cLightning::ShutDownObject()  (OG 0x004fdc10, 0x9b; slot 7) -- free each active bolt's render group, return
// the two effect particles (+0x20bc/+0x20b8) to the particle manager, unload the two bolt textures (+0x20b0/
// +0x20ac) + material (+0x20a8), then run the cObject base teardown.
void cLightning::ShutDownObject()
{
    for (int i = count - 1; i >= 0; i--)
        bolts[i].Free();
    if (particle20bc != 0)
        gParticleManager.FreeParticle((cParticle *)particle20bc);
    if (particle20b8 != 0)
        gParticleManager.FreeParticle((cParticle *)particle20b8);
    gpRenderer->UnloadTexture(tex20b0, 1);
    gpRenderer->UnloadTexture(tex20ac, 1);
    gpRenderer->UnloadMaterial(mat20a8);
    ((cObject *)this)->ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
}

// cRegisterLightning::MakeGameObj(int, void*)  (OG 0x4fdce0, 0x25 bytes) — allocate a cLightning (0x20c0) and construct it from
// the init data; null on allocation failure. Correlated to PS2 cRegisterLightning::MakeGameObj by unique object size 0x20c0.
void *cRegisterLightning::MakeGameObj(int version, void *initData)
{
    cLightning *obj = (cLightning *)::operator new(0x20c0);
    if (obj != 0)
        return new (obj) cLightning(*(sInitLightning *)initData);
    return 0;
}
#include "Maths.h"          // Vector
#include "Random.h"         // cRandomWrapper -- the LCG is INLINED here
#include "PoolConstants.h"

// 0x0050d890 -- ATTESTED as a GLOBAL function by LR2.MAP: `GetBezierPoint__FPC6VectorifR6Vector`
// (the `__F` mangling carries no class). Evaluate an n-point Bezier at t into `out`.
void GetBezierPoint(const Vector *pts, int n, float t, Vector &out);

// cLightningThread::UpdateBezier(int rebuild)  (OG 0x004fcba0, 0x2a2 bytes; PS2
// UpdateBezier__16cLightningThreadFi @0x370be0) -- body-confirmed against the twin.
//
// Re-shape one lightning thread. The thread holds TWO point buffers (+0x000 and +0x180, selected by the
// index at +0x608) plus the live point array at +0x300 and a per-point delta at +0x480; a countdown at
// +0x600 says how many frames of interpolation are left.
//
// While the countdown is running this just ADDS the per-point delta to every live point and ticks down --
// that is the cheap path taken on most frames. When it reaches zero the thread is re-shaped: eight control
// points are re-randomised inside the owner's spread (+0x5c), the buffer index FLIPS, the new buffer is
// filled by evaluating the Bezier at even t, and the delta array is set to (new - old) / steps so the next
// `steps` frames interpolate smoothly between the two shapes. Note Y is left at zero throughout -- the
// scatter is purely in X and Z, and the bolt's vertical run comes from the caller's transform.
//
// `ControlPoints` is a FUNCTION-LOCAL STATIC (the twin names it ControlPoints_1574 and constructs it with
// __construct_array of 8 x 0xc). On PC that shows up as the compiler's one-time guard word plus an atexit
// registration for the array destructor.
void cLightningThread::UpdateBezier(int rebuild)
{
    char *t = (char *)this;
    if (*(int *)(t + 0x600) == 0) {
        static Vector ControlPoints[8];

        int count = *(int *)(*(int *)(t + 0x60c) + 0x50);
        float step = g_one52f2d0 / (float)(count - 1);
        float inv = g_one52f2d0 / (float)*(int *)(t + 0x604);
        float spread = *(float *)(*(int *)(t + 0x60c) + 0x5c);
        float half = spread * g_half52f408;

        float *cp = (float *)&ControlPoints[0].y;
        do {
            cRandomWrapper *r = cRandomWrapper::GetRandomWrapper();
            unsigned int *c = (unsigned int *)r;
            unsigned int s = c[9] * c[5] + c[6];
            c[9] = s;
            union { unsigned int u; float f; } b0;
            b0.u = (c[8] & s) | c[7];
            cp[-1] = (b0.f - g_one52f2d0) * spread - half;
            cp[0] = 0.0f;
            r = cRandomWrapper::GetRandomWrapper();
            c = (unsigned int *)r;
            s = c[5] * c[9] + c[6];
            c[9] = s;
            union { unsigned int u; float f; } b1;
            b1.u = (c[8] & s) | c[7];
            cp[1] = (b1.f - g_one52f2d0) * spread - half;
            cp = cp + 3;
        } while (cp < (float *)&ControlPoints[8].y);

        unsigned int old = *(unsigned int *)(t + 0x608);
        unsigned int cur = old ^ 1;
        *(unsigned int *)(t + 0x608) = cur;
        Vector *prev = (Vector *)(t + old * 0x180);

        float u = 0.0f;
        if (rebuild == 1) {
            int i = 0;
            if (0 < count) {
                do {
                    GetBezierPoint(ControlPoints, 8, u, *prev);
                    u = step + u;
                    i++;
                    prev++;
                } while (i < count);
            }
            prev = (Vector *)(t + (*(unsigned int *)(t + 0x608) ^ 1) * 0x180);
        }

        u = 0.0f;
        int i = 0;
        if (0 < count) {
            float *dst = (float *)(t + 0x480);
            Vector *nxt = (Vector *)(t + cur * 0x180);
            do {
                GetBezierPoint(ControlPoints, 8, u, *nxt);
                dst[-0x60] = ((float *)prev)[0];
                dst[-0x5f] = ((float *)prev)[1];
                dst[-0x5e] = ((float *)prev)[2];
                i++;
                dst[0] = (((float *)nxt)[0] - ((float *)prev)[0]) * inv;
                dst[1] = 0.0f;
                dst[2] = (((float *)nxt)[2] - ((float *)prev)[2]) * inv;
                u = step + u;
                dst = dst + 3;
                nxt++;
                prev++;
            } while (i < count);
        }
        *(int *)(t + 0x600) = *(int *)(t + 0x604);
        return;
    }

    int i = 0;
    int count = *(int *)(*(int *)(t + 0x60c) + 0x50);
    if (0 < count) {
        float *p = (float *)(t + 0x304);
        do {
            i++;
            p[-1] = p[0x5f] + p[-1];
            p[0] = p[0x60] + p[0];
            p[1] = p[0x61] + p[1];
            p = p + 3;
        } while (i < count);
    }
    *(int *)(t + 0x600) = *(int *)(t + 0x600) - 1;
}

// ---------------------------------------------------------------------------------------------
// The engine vertex-buffer interface, modelled TU-locally again. Only five vtable slots are used:
// +0x04 Lock, +0x08 Unlock, +0x2c GetStride, +0x38 GetBase, +0x3c GetOffset.
// *** THIS IS THE THIRD TU-LOCAL COPY OF THIS INTERFACE (after WeaponShockwave.cpp's cVertexBuffer
// and BrickBuilder-era cRenderGroupVB). It is already pending decision #8; a third copy makes the
// case for promoting it to the spine stronger, but that is not a call to make mid-tick. ***
struct cLightningVB {
    virtual void slot0();
    virtual int  Lock(int a, int b, int c, int d);   // +0x04, returns 1 on success
    virtual void Unlock(int a);                      // +0x08
    virtual void slot3();  virtual void slot4();  virtual void slot5();
    virtual void slot6();  virtual void slot7();  virtual void slot8();
    virtual void slot9();  virtual void slot10();
    virtual int  GetStride();                        // +0x2c
    virtual void slot12(); virtual void slot13();
    virtual char *GetBase(int a);                    // +0x38
    virtual int  GetOffset();                        // +0x3c
};

// cLightningThread::UpdateVertexBuffer()  (OG 0x004fd400, 0x17c; PS2 @0x371570) -- scale the two offset
// vectors by the emitter width, lock the vertex buffer, and write FOUR vertices per spine point
// (point +/- offsetA, then point +/- offsetB), walking the output by the runtime stride.
//
// SIZE 0x17c CONFIRMED: bare `ret` at 0x004fd57b, FOUR `90` bytes, next function at 0x004fd580.
// BARE `ret` = ZERO stack args, `this` in ECX.
//
// *** TRIAGE: THIS ONE GENUINELY TRIPS A STANDING CRITERION -- `FLD ST0` (`d9 c0`) FOUR TIMES, at
// 0x004fd428 / 0x43c / 0x45f / 0x46d. The width is kept on the FP stack and DUPLICATED for each
// component instead of being reloaded. That is FLD STn, one of the three real reject criteria.
// The row rejected it for being "the render/FP class that has floored throughout" -- a CLASS
// EXPECTATION, not a criterion, and the same invalid kind that 15i/15j/15k/15l all overturned. So the
// reject is right for a reason the row did not give. It is written out here anyway BECAUSE the FLD STn
// criterion has never once been tested by a measurement, and every inherited criterion that has been
// tested turned out wrong. ***
//
// OPERAND ORDER IS TRANSCRIBED LITERALLY, as the row's notes insist: the twelve adds are NOT uniform.
// v0.y is `a.y + q[1]` while v0.x/v0.z are `q + a`; v2.y and v2.z are `b + q` while v2.x is `q + b`.
// Those are commutative sums, so the asymmetry is the fld order and nothing else.
void cLightningThread::UpdateVertexBuffer()
{
    char *t = (char *)this;
    if (*(int *)(t + 0x7c4) != 0)
        return;

    cLightningVB *vb = *(cLightningVB **)(*(char **)(t + 0x7c8) + 0xc);

    float w = *(float *)(*(char **)(t + 0x60c) + 0x54);
    *(float *)(t + 0x790) = w * *(float *)(t + 0x790);
    *(float *)(t + 0x794) = w * *(float *)(t + 0x794);
    *(float *)(t + 0x798) = w * *(float *)(t + 0x798);

    // RE-READ: the OG reloads +0x60c and its +0x54 for the second vector rather than reusing w.
    float w2 = *(float *)(*(char **)(t + 0x60c) + 0x54);
    *(float *)(t + 0x79c) = w2 * *(float *)(t + 0x79c);
    *(float *)(t + 0x7a0) = w2 * *(float *)(t + 0x7a0);
    *(float *)(t + 0x7a4) = w2 * *(float *)(t + 0x7a4);

    if (vb->Lock(0, 0, 1, 0) == 1) {
        char *p = vb->GetBase(0);
        p = p + vb->GetOffset();
        int stride = vb->GetStride();
        int n = *(int *)(*(char **)(t + 0x60c) + 0x50);
        float *q = (float *)(t + 0x610);
        if (n > 0) {
            do {
                *(float *)(p + 0) = q[0] + *(float *)(t + 0x790);
                q += 3;                       // advanced EARLY, mid-vertex, as the OG does
                *(float *)(p + 4) = *(float *)(t + 0x794) + q[-2];
                *(float *)(p + 8) = q[-1] + *(float *)(t + 0x798);
                p += stride;
                *(float *)(p + 0) = q[-3] - *(float *)(t + 0x790);
                *(float *)(p + 4) = q[-2] - *(float *)(t + 0x794);
                *(float *)(p + 8) = q[-1] - *(float *)(t + 0x798);
                p += stride;
                *(float *)(p + 0) = q[-3] + *(float *)(t + 0x79c);
                *(float *)(p + 4) = *(float *)(t + 0x7a0) + q[-2];
                *(float *)(p + 8) = *(float *)(t + 0x7a4) + q[-1];
                p += stride;
                *(float *)(p + 0) = q[-3] - *(float *)(t + 0x79c);
                *(float *)(p + 4) = q[-2] - *(float *)(t + 0x7a0);
                *(float *)(p + 8) = q[-1] - *(float *)(t + 0x7a4);
                p += stride;
            } while (--n);
        }
        vb->Unlock(1);
    }
    *(int *)(t + 0x7c4) = 1;
}

// cLightning::UpdateObject(float)  (OG 0x004fda30, 0xe3; PS2 0x00371a90, vtable slot 6) -- tick every
// active bolt, push a fresh flicker value into the two attached particles, and occasionally toggle a flag.
//
// SHAPES PINNED FROM `--dump-og` BEFORE WRITING:
//  (1) THE LCG IS INLINED TWICE, NOT CALLED. Both sites are the idiom this TU already uses (see
//      UpdateBezier above): GetRandomWrapper() [0x004b99b0, byte-matched in src/random] then
//      `s = c[5]*c[9] + c[6]; c[9] = s; bits = (c[8] & s) | c[7]`, reinterpreted as a float in [1,2)
//      and brought to [0,1) by `- g_one52f2d0`. The `imul` operand order is c[5]*c[9], NOT c[9]*c[5]
//      -- the OG loads c[5] first (`mov ecx,[eax+20]`) and multiplies BY c[9].
//      The `add eax,20` before the [+4/+8/+12/+16] reads is the BIASED BASE POINTER (25e): the stream
//      being used is `a1`, the SECOND sRStreamFull, at wrapper +0x14.
//  (2) THE BOLT LOOP WALKS A POINTER (`add ebx,2040`) WITH A SEPARATE COUNTER, and RE-READS `count`
//      every iteration (27j/28a/28d + the un-hoisting lever).
//  (3) THE PARTICLE LOOP IS A DOWN-COUNTER: `mov edx,2 / ... / dec edx / jnz`, walking `ecx` by 4 over
//      the two particle pointers at +0x20b8/+0x20bc, skipping nulls.
//  (4) THE FLICKER IS COPIED VIA AN INTEGER REGISTER (`mov edi,[esp+8]` then two `mov [eax+56/60],edi`)
//      -- that is MSVC's own float-copy choice from a float local, as in 28c; write plain assignments.
//  (5) THE `!= 1.0f` TEST IS AN INTEGER BIT COMPARE: the OG emits `cmp dword ptr [esi+8352],0x3f800000`
//      (immediate read from the image at 0x004fdabe), not an fcomp.
//  (6) THE FINAL GUARD IS STRICT `<`: `test ah,1` (C0) with `jz` skipping, so the toggle happens only
//      when the new sample is BELOW the threshold (27q's decode). The toggle itself is `^= 1`
//      (immediate read at 0x004fdb04).
//  (7) `dt` IS DEAD -- never read, only balanced by `ret 4`.
int cLightning::UpdateObject(float dt)
{
    union { unsigned int u; float f; } b;

    cRandomWrapper *r = cRandomWrapper::GetRandomWrapper();
    unsigned int *c = (unsigned int *)&r->a1;
    unsigned int s = c[0] * c[4] + c[1];
    c[4] = s;
    b.u = (c[3] & s) | c[2];
    float scaled = (b.f - g_one52f2d0) * *(float *)((char *)this + 0x20a4);
    float flicker = scaled + *(float *)((char *)this + 0x20a4);

    char *bolt = (char *)bolts;
    for (int i = 0; i < count; ++i, bolt += 0x7f8)
        ((cLightningThread *)bolt)->Update();

    char **pp = (char **)((char *)this + 0x20b8);
    for (int n = 2; n != 0; --n, ++pp) {
        char *p = *pp;
        if (p != 0) {
            *(float *)(p + 0x38) = flicker;
            *(float *)(p + 0x3c) = flicker;
        }
    }

    if (*(float *)((char *)this + 0x20a0) != g_one52f2d0) {
        r = cRandomWrapper::GetRandomWrapper();
        c = (unsigned int *)&r->a1;
        s = c[0] * c[4] + c[1];
        c[4] = s;
        b.u = (c[3] & s) | c[2];
        if (b.f - g_one52f2d0 < *(float *)((char *)this + 0x20a0))
            *(int *)((char *)this + 0x20b4) ^= 1;
    }
    return 0;
}

// cRegisterLightning::cRegisterLightning()  (OG 0x004fdcc0, 0x1a bytes; `ret` at 0x004fdcd9, then SIX
// `90` before MakeGameObj at 0x004fdce0). ORACLE: LR2.MAP 8173/8176 list gRegisterLightning and
// pRegisterLightning in `Lightning.cpp`, this TU.
//
// The sixth instance of the 0x1a registration idiom (cRegisterMiniFig 0x0043c590, cRegisterFlare
// 0x0043c5e0, cRegisterFlareCircle 0x0043c730, cRegisterSkeleton 0x004c2d70, cRegisterSpinner
// 0x004d7840, cRegisterSea 0x004ff860): run the cClassRegistration base ctor with the registry name,
// then overwrite the base vtable with this class's own.
//
// The pushed literal is at 0x0054b9a0 and READS "cLightning".
// **The match cannot confirm the string: the push operand is a masked reloc.**
//
// Corroboration independent of the codegen: MakeGameObj immediately after pushes 0x20c0, the cLightning
// object size this header already records (and the size the PS2 factory was correlated by).
extern int cRegisterLightning_vt;    // 0x00537294 -- slots NOT read

inline cRegisterLightning::cRegisterLightning()
    : cClassRegistration((char *)"cLightning")
{
}

cRegisterLightning gRegisterLightning;   // 0x006f99d0
