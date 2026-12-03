// Sea.cpp — cSea object-registry factory. PS2 twin Sea.cpp. Backend base.

#include "Sea.h"

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new
extern void  operator delete(void *p);                         // 0x004a41b0
extern cRenderer *gpRenderer;                                  // *(cRenderer**)0x00549dfc

// The render group (+0x1bc) is torn down through its shared teardown helper (0x004a7cc0) before being freed.
#include "RenderGroup.h"   // cRenderGroup spine -- ~cRenderGroup() 0x004a7cc0 (shared prim teardown)

// cSea::ShutDownObject()  (OG 0x004fe320, 0x89; PS2 ShutDownObject__4cSeaFv 0x36a6e0, vtable slot 7) -- tear
// down + free the render group (+0x1bc), unload the two sea textures (+0x1e0 then +0x1dc) and the material
// (+0x1d8), free the owned buffer (+0x1b4), then run the cObject base teardown.
void cSea::ShutDownObject()
{
    void *rg = renderGroup;
    if (rg != 0) {
        ((cRenderGroup *)rg)->~cRenderGroup();
        operator delete(rg);
        renderGroup = 0;
    }
    gpRenderer->UnloadTexture(tex1e0, 1);
    gpRenderer->UnloadTexture(tex1dc, 1);
    gpRenderer->UnloadMaterial(material);
    void *buf = buffer;
    if (buf != 0) {
        operator delete(buf);
        buffer = 0;
    }
    ((cObject *)this)->ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
}

// ---- Sea wave-phase constants ---------------------------------------------------------------
// TU-LOCAL, INVENTED NAMES (like LeagueTracks' g_leagueRowScale): the oracle attests no symbol for either.
float g_seaWaveSpeed = 0.0f;   // 0x00579128 (.data, MUTABLE -- not an .rdata literal)
extern float g_3pt14159274_5372a4;          // 0x005372a4 = 3.14159274f (a TU-LOCAL copy; the shared PI is 0x00530b84)

extern "C" double sin(double);
#pragma intrinsic(sin)

// cSea::UpdateObject(float)  (OG 0x004fe3b0, 0x82; PS2 UpdateObject__4cSeaFf 0x36a770, vtable slot 6) --
// advance the sea's wave phase (+0x22c) by a FIXED 0.02f step, wrap it into [0, 2*PI), then drive three
// derived wave amplitudes from its sine: +0x230 scaled by the per-object gain @+0x1a8, +0x238 by 0.075f,
// and +0x23c from sin(phase + 1.0f) by 0.15f (a quarter-ish phase offset for the cross-wave).
//
// **The `float dt` argument is NEVER READ** -- the step is the hard-coded 0.02f at 0x0052f418. The
// signature is still (float) because the terminator is `ret 4` and this is vtable slot 6 (UpdateObject).
//
// The `fadd st(0),st` doubling of PI is the documented 15g lever: a named constant doubled at runtime
// means the source doubles an `extern float`, so `g_3pt14159274_5372a4 + g_3pt14159274_5372a4` is written out literally.
// RETURNS int, NOT void: the lone residual against a 98.4% body was a stray `xor eax,eax` scheduled into
// an FPU gap -- VC6 materialising `return 0`. Every other UpdateObject in the spine is `int` too.
int cSea::UpdateObject(float dt)
{
    (void)dt;   // present in the vtable signature (`ret 4`); the PC body never reads it

    // Non-popping `fst` at 0x004fe3c8: store the phase, THEN branch on the value still in ST0 (15e/15f).
    *(float *)((char *)this + 0x22c) =
        g_seaWaveSpeed * 0.02f + *(float *)((char *)this + 0x22c);
    if (*(float *)((char *)this + 0x22c) > g_3pt14159274_5372a4 + g_3pt14159274_5372a4)
        *(float *)((char *)this + 0x22c) =
            *(float *)((char *)this + 0x22c) - (g_3pt14159274_5372a4 + g_3pt14159274_5372a4);

    *(float *)((char *)this + 0x230) =
        (float)sin(*(float *)((char *)this + 0x22c)) * *(float *)((char *)this + 0x1a8);
    *(float *)((char *)this + 0x238) =
        (float)sin(*(float *)((char *)this + 0x22c)) * 0.075f;
    *(float *)((char *)this + 0x23c) =
        (float)sin(*(float *)((char *)this + 0x22c) + 1.0f) * 0.15f;
    return 0;
}

// cRegisterSea::MakeGameObj(int, void*)  (OG 0x4ff880, 0x25 bytes) — allocate a cSea (0x260) and construct it from
// the init data; null on allocation failure. Correlated to PS2 cRegisterSea::MakeGameObj by unique object size 0x260.
void *cRegisterSea::MakeGameObj(int version, void *initData)
{
    cSea *obj = (cSea *)::operator new(0x260);
    if (obj != 0)
        return new (obj) cSea(*(sInitSea *)initData);
    return 0;
}
// ---- declared-only interface views for cSea::FlushVertexBatch -------------------------------
// The vertex buffer @+0x1c0: slot 1 (vtable +0x04) locks, slot 2 (+0x08) unlocks, slots 14/15
// (+0x38/+0x3c) return the base and offset whose SUM is cached at +0x25c.
struct cSeaVertexBuffer {
    virtual void v00() {}
    virtual int  Lock(int a, int b, int c, int d);   // slot 1  (vtable +0x04)
    virtual void Unlock(int a);                      // slot 2  (vtable +0x08)
    virtual void v03() {}
    virtual void v04() {}
    virtual void v05() {}
    virtual void v06() {}
    // slot 7 (vtable +0x1c) -- RenderDirectly calls it with 1 on the way in and 0 on the way out, so it
    // is this buffer's open/close leg. The name is `vslot7`, NOT an invented verb: no oracle line maps
    // it, and a plausible guess here would be a naming claim the evidence does not support.
    virtual void vslot7(int on);
    virtual void v08() {}
    virtual void v09() {}
    virtual void v10() {}
    virtual void v11() {}
    virtual void v12() {}
    virtual void v13() {}
    virtual int  GetBase(int a);                     // slot 14 (vtable +0x38)
    virtual int  GetOffset();                        // slot 15 (vtable +0x3c)
};

// The index buffer @+0x1c4: slot 1 (+0x04) locks, slot 2 (+0x08) unlocks; its +0x10 field is
// cached into cSea+0x244 at the end.
struct cSeaIndexBuffer {
    virtual void v00() {}
    virtual int  Lock(int a, int b, int c);          // slot 1  (vtable +0x04)
    virtual void Unlock(int a, int b);               // slot 2  (vtable +0x08)
    virtual void v03() {}
    // slot 4 (vtable +0x10) -- the index buffer's open/close leg, driven 1-in/0-out by RenderDirectly
    // exactly as the vertex buffer's slot 7 is. `vslot4` for the same reason: no oracle line maps it.
    virtual void vslot4(int on);
};

// TU-local VIEW of the terrain occlusion determiner -- RenderDirectly drives exactly one leg of it.
// This is a VIEW, NOT A SHADOW: the canonical struct is `cOcclusionDeterminer` in include/TerrainOcclusion.h
// (5 includers), and this file deliberately does not include it, exactly as it already views cRenderer
// through `cSeaRendererView` rather than pulling the real class in.
// DEFERRED, recorded on purpose: fold GetTerrainGridVisibility into the canonical cOcclusionDeterminer when
// Terrain Oclusion.cpp is opened, and re-gate that header's five dependent dirs then rather than now.
struct cSeaOcclusionView {
    // 0x004d42e0, `ret 8`, thiscall. IDENTIFIED THIS TICK from the call site below: it is asked about the
    // FOUR CORNERS of a cell (x = gx + (j&1), z = gz + (j>>1)) and the answers are AND-ed together, which is
    // a terrain-grid visibility query. It is also the ONLY unassigned (int,int) MEMBER in Terrain
    // Oclusion.cpp -- ExitGridCheck / InvisibleGridCheck / ProcessTerrainCell are free functions and
    // GetGridInfo takes three arguments.
    int GetTerrainGridVisibility(int gx, int gz);
};

// The material/texture pair reached through the grid at +0x248: its +0x54 object answers slot 6
// (vtable +0x18), and it carries an MI secondary base at +0x58 answering slot 5 (vtable +0x14).
struct cSeaMatSource {
    virtual void v00() {}
    virtual void v01() {}
    virtual void v02() {}
    virtual void v03() {}
    virtual void v04() {}
    virtual void v05() {}
    virtual int  Get();                              // slot 6  (vtable +0x18)
};
struct cSeaTexSource {
    virtual void v00() {}
    virtual void v01() {}
    virtual void v02() {}
    virtual void v03() {}
    virtual void v04() {}
    virtual int  Get();                              // slot 5  (vtable +0x14)
};

// The renderer legs this function drives: slot 12 (vtable +0x30) binds material+texture, slot 19
// (+0x4c) submits the primitive block.
struct cSeaRendererView {
    virtual void v00() {}
    virtual void v01() {}
    virtual void v02() {}
    virtual void v03() {}
    virtual void v04() {}
    virtual void v05() {}
    virtual void v06() {}
    virtual void v07() {}
    virtual void v08() {}
    virtual void v09() {}
    virtual void v10() {}
    virtual void v11() {}
    virtual void SetMaterialAndTexture(int mat, int tex);   // slot 12 (vtable +0x30)
    virtual void v13() {}
    virtual void v14() {}
    virtual void v15() {}
    virtual void v16() {}
    virtual void v17() {}
    virtual void v18() {}
    virtual void SubmitPrims(void *block);                  // slot 19 (vtable +0x4c)
};

// cSea::Render()  (OG 0x004fe440, 0x35 bytes; PS2 0x36a840, vtable slot 12) -- hand the sea's batch to the
// render context, but only once the resource block @+0x248 exists.
//
// SIZE CONFIRMED: `ret` at 0x004fe474, 0x004fe475..0x004fe47f is `90` padding, next function 0x004fe480 --
// exactly 0x35.
//
// FOURTH MEMBER OF THE DrawBatch FAMILY (FlameTrail mode 4 with a trailing -1; cShootingStars mode 5 -1;
// cWeaponOilslick mode 3 with a literal 0x64). This one is mode 5 with **-3**, and the -3 is the honest
// read: the sea batches TRIANGLES, and FlushVertexBatch right below writes its primitive count as
// `indices - 3` from the same counter. The family gives the call shape and nothing else -- every immediate
// here came off the listing and is corroborated by the PS2 twin.
//
// PARKED at 38.3% skeleton / 55.3% regnorm / 100% control flow, OG 25 insns vs ours 22. THE SAME FLOOR AS
// cShootingStars::Render 0x00479a90 (39.0%), and a PREDICTION OF MINE FAILED HERE IN A USEFUL WAY.
//
// I expected this one to match BECAUSE `this` is used twice (the +0x248 guard reads it, DrawBatch takes it),
// reasoning that two uses would justify the OG's `push esi / mov esi,ecx` where cShootingStars' single use
// could not. Wrong. **Being used twice is not sufficient to force a callee-saved register -- the value must
// be live ACROSS A CALL.** Here `this` is dead the moment it is pushed as an argument, so no call crosses its
// live range and VC6 correctly parks it in EDX, a scratch register needing no save. The OG's compiler spent
// ESI on it anyway.
//
// The signature is the documented genuine floor, not an ordering defect: the OG spends THREE callee-saved
// registers (esi + ebx + edi, the latter two shrink-wrapped inside the `if`) against our two, hence 25 insns
// vs 22. It also emits a redundant `mov edx,eax` to move the device out of EAX -- the same surplus-pressure
// tell cShootingStars::Render has. Two source shapes measured (implicit `this`, and an explicit `char *t =
// (char *)this` mirroring FlushVertexBatch below) fold to byte-identical output, and a five-backend sweep
// (base/sp5/rtm/pack/pack5) is flat at 38.3%.
//
// `dev` is a LOCAL because the OG loads gpRenderer->device ONCE and then uses it four times (field1c,
// field14, the vtable and the receiver) -- the documented condition for a local to change codegen.
void cSea::Render()
{
    if (*(int *)((char *)this + 0x248) != 0) {
        sRenderContext *dev = gpRenderer->device;
        dev->DrawBatch(5, 0, this, (dev->field1c - 3) << dev->field14);
    }
}

// cSea::FlushVertexBatch()  (OG 0x004fe600, 0xfa; PS2 FlushVertexBatch__4cSeaFv 0x36aac0) --
// body-confirmed. If any indices were queued (+0x21c > 0): unlock both buffers, stamp the
// primitive block at +0x1bc with the vertex count (+0x214) and the triangle count (indices - 3),
// bind the grid material+texture and submit the block, then re-lock both buffers. Either way the
// counters are reset and the vertex-buffer write cursor (+0x25c) and index-buffer state (+0x244)
// are re-cached.
void cSea::FlushVertexBatch()
{
    char *t = (char *)this;
    if (*(int *)(t + 0x21c) > 0) {
        (*(cSeaIndexBuffer **)(t + 0x1c4))->Unlock(1, 0);
        (*(cSeaVertexBuffer **)(t + 0x1c0))->Unlock(1);
        *(short *)(*(int *)(t + 0x1bc) + 2) = (short)*(int *)(t + 0x214);
        **(short **)(t + 0x1bc) = (short)*(int *)(t + 0x21c) - 3;
        int mat = (*(cSeaMatSource **)(*(int *)(t + 0x248) + 0x54))->Get();
        int tex = ((cSeaTexSource *)(*(int *)(t + 0x248) + 0x58))->Get();
        ((cSeaRendererView *)gpRenderer)->SetMaterialAndTexture(mat, tex);
        ((cSeaRendererView *)gpRenderer)->SubmitPrims(*(void **)(t + 0x1bc));
        (*(cSeaVertexBuffer **)(t + 0x1c0))->Lock(0, 0, 1, 0);
        (*(cSeaIndexBuffer **)(t + 0x1c4))->Lock(0, 0, 1);
    }
    cSeaVertexBuffer *vb = *(cSeaVertexBuffer **)(t + 0x1c0);
    *(int *)(t + 0x214) = 0;
    *(int *)(t + 0x21c) = 0;
    *(int *)(t + 0x25c) = vb->GetBase(0) + vb->GetOffset();
    *(int *)(t + 0x244) = *(int *)(*(int *)(t + 0x1c4) + 0x10);
}

// cSea::RenderDirectly(void*)  (OG 0x004fe480, 0x17b; PS2 RenderDirectly__4cSeaFPv 0x36a750) -- vtable
// slot 13. Open both buffers, walk the grid array at +0x1b4, submit every cell the occlusion determiner
// does not reject, flush, then close both buffers.
//
// IDENTITY IS VTABLE-ANCHORED (tick 173): slot 13 of the cSea vtable at 0x005372b0, with the table pinned
// to the cObject layout by BOTH anchor slots (slot1 cObject::StoreSubFrameState 0x004a3010, slot18
// cObject::LinkToOcclusion 0x004a30e0) BEFORE the index was read.
//
// **The `void *` argument is NEVER READ** -- nothing in the body touches the incoming stack slot. The
// signature is still (void*) because the terminator is `ret 4` and slot 13 is RenderDirectly(void*).
//
// The occlusion determiner is fetched ONCE at the top, from the resource block at +0x248 (+0x4a84 within
// it), and kept in a callee-saved register across every call below -- which is why it is a named local
// here rather than re-read at the `if`. The null test is `cmp ebp,ebx` against the zero already in ebx.
//
// The re-read of the count `*(int *)(t + 0x1c8)` in BOTH loop conditions is deliberate and matches the
// OG: it reloads the member at the bottom of every iteration (`mov ecx,[esi+456]`) instead of hoisting it,
// so the source must put the member -- not a local -- in the condition.
void cSea::RenderDirectly(void *)
{
    char *t = (char *)this;
    // FALSIFIED 2026-09-02 (tick 174): moving these two stores ABOVE the `det` local, to try to make the
    // zero constant the earlier allocation candidate, scored 79.1% vs 79.8% and took INSERT 1 -> 5.
    // Declaration order does NOT steer which callee-saved register holds the zero here. Do not re-try.
    cSeaOcclusionView *det = *(cSeaOcclusionView **)(*(int *)(t + 0x248) + 0x4a84);

    *(int *)(t + 0x214) = 0;
    *(int *)(t + 0x21c) = 0;
    (*(cSeaVertexBuffer **)(t + 0x1c0))->vslot7(1);
    (*(cSeaIndexBuffer **)(t + 0x1c4))->vslot4(1);
    (*(cSeaVertexBuffer **)(t + 0x1c0))->Lock(0, 0, 1, 0);
    (*(cSeaIndexBuffer **)(t + 0x1c4))->Lock(0, 0, 1);

    cSeaVertexBuffer *vb = *(cSeaVertexBuffer **)(t + 0x1c0);
    *(int *)(t + 0x25c) = vb->GetBase(0) + vb->GetOffset();
    *(int *)(t + 0x244) = *(int *)(*(int *)(t + 0x1c4) + 0x10);

    // The grid pointer is read SEPARATELY IN EACH ARM because the OG reads it separately in each arm
    // (`mov ebp,[esi+436]` appears twice). FALSIFIED 2026-09-02 (tick 174): hoisting it to a single
    // declaration above the `if` scored 69.0% against 79.8% -- LOGIC 24 -> 39, INSERT 1 -> 6, and the
    // instruction count moved AWAY from the OG's 130 (128 -> 125), because the single read deletes a block
    // the OG has. Its control flow reached 100%, which is exactly the trap: THE CF GAIN WAS BOUGHT BY
    // DELETING REAL WORK. Do not re-try, and do not trust CF alone.
    if (det != 0) {
        cSeaGrid *g = *(cSeaGrid **)(t + 0x1b4);
        for (int i = 0; i < *(int *)(t + 0x1c8); i++) {
            // `or ebx,-1` then AND of the four corner answers: any corner that reports bits 1|2 vetoes
            // the cell. The flag gate is `test al,32` on the byte at +27.
            //
            // FALSIFIED 2026-09-02 (tick 174): hoisting this to function scope as `int vis = 0;` -- to test
            // whether the OG's `xor ebx,ebx` at [#5] is a SOURCE-LEVEL zero that would claim ebx -- was
            // completely INERT: 79.8%, and byte-for-byte the same DIFF COMPOSITION (LOGIC 24 / INSERT 1 /
            // DELETE 3). VC6 folds a source zero straight into its own zero-constant web. That is the
            // POSITIVE result of the experiment: [#5] is the compiler materialising a constant, not a
            // variable, so no source placement can steer which register holds it. Do not re-try.
            int vis = -1;
            if ((g->flags & 0x20) != 0) {
                for (int j = 0; j < 4; j++)
                    vis &= det->GetTerrainGridVisibility(g->gx + (j & 1), g->gz + (j >> 1));
            }
            if ((vis & 6) == 0)
                RenderGrid(g);
            g++;
        }
    } else {
        cSeaGrid *g = *(cSeaGrid **)(t + 0x1b4);
        for (int i = 0; i < *(int *)(t + 0x1c8); i++) {
            RenderGrid(g);
            g++;
        }
    }

    FlushVertexBatch();
    (*(cSeaIndexBuffer **)(t + 0x1c4))->Unlock(1, 0);
    (*(cSeaVertexBuffer **)(t + 0x1c0))->Unlock(1);
    (*(cSeaIndexBuffer **)(t + 0x1c4))->vslot4(0);
    (*(cSeaVertexBuffer **)(t + 0x1c0))->vslot7(0);
}

// cRegisterSea::cRegisterSea()  (OG 0x004ff860, 0x1a bytes; `ret` at 0x004ff879, then SIX `90` before
// MakeGameObj at 0x004ff880). ORACLE: LR2.MAP lists gRegisterSea and pRegisterSea in `Sea.cpp`, this TU.
//
// The fifth instance of the 0x1a registration idiom (cRegisterMiniFig 0x0043c590, cRegisterFlare
// 0x0043c5e0, cRegisterFlareCircle 0x0043c730, cRegisterSkeleton 0x004c2d70, cRegisterSpinner
// 0x004d7840): run the cClassRegistration base ctor with the registry name, then overwrite the base
// vtable with this class's own.
//
// The pushed literal is at 0x0054b9c4 and READS "cSea".
// **The match cannot confirm the string: the push operand is a masked reloc.**
//
// Corroboration that this is the right class, independent of the codegen: MakeGameObj immediately after
// pushes 0x260, the cSea object size this header already records.
extern int cRegisterSea_vt;      // 0x00537304 -- slots NOT read

inline cRegisterSea::cRegisterSea()
    : cClassRegistration((char *)"cSea")
{
}

cRegisterSea gRegisterSea;   // 0x006f9ac0

