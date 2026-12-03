// Water.cpp — cWaterSheet object-registry factory. PS2 twin Water.cpp. Backend base.

#include "Water.h"
#include "TextureBlends.h"   // cTextureBlends / cTextureBlend (promoted from a .cpp-local view 03.12.2026)

// cTextureBlends' ctor is `multidef` in LR2.MAP (header-inline, ICF-folded across Water.cpp / Weapons Manager.cpp
// / Weapon Shockwave.cpp / …); Water.cpp is the primary.

// cTextureBlends::cTextureBlends()  (OG 0x00479490, 0x34 bytes; PS2 0x2c80d0) — zero the header (enable byte
// @+7 = 1), then initialise the four texture-stage entries (@+8, stride 8) to {-1, 0xffff, 0xf, 3}.
//
// REIMPLEMENTED (16/16, 87.5%; base=pack=pack5=sp5=rtm). Behaviorally exact. FLOOR: the OG's MSVC6 performed
// induction-variable elimination on the entry loop — replacing the `e != this+0x28` pointer-compare with an
// ecx down-counter (`mov ecx,4; dec ecx; jnz`); the vendored toolchain keeps the pointer-compare
// (`lea ecx,[this+0x28]; cmp edx,ecx`), and an explicit `int n=4` counter instead colours to esi (+push). The
// IV-elimination + counter-in-ecx is not reproducible with any available backend/flag combo — a toolchain floor.
cTextureBlends::cTextureBlends()
{
    m_mapTypes = 0;
    m_count = 0;
    m_b6 = 0;
    m_b7 = 1;
    cTextureBlend *e = m_blends;
    do {
        e->m_mapType = -1;
        e->m_state.m_texture = 0xffff;
        e->m_state.m_b6 = 0xf;
        e->m_state.m_b7 = 3;
        e++;
    } while (e != m_blends + 4);
}

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

// cRegisterWaterSheet::MakeGameObj(int, void*)  (OG 0x4f8290, 0x25 bytes) — allocate a cWaterSheet (0x3a8) and construct it from
// the init data; null on allocation failure. Correlated to PS2 cRegisterWaterSheet::MakeGameObj by unique object size 0x3a8.
void *cRegisterWaterSheet::MakeGameObj(int version, void *initData)
{
    cWaterSheet *obj = (cWaterSheet *)::operator new(0x3a8);
    if (obj != 0)
        return new (obj) cWaterSheet(*(sInitWaterSheet *)initData);
    return 0;
}
// cWaterSheet::ShutDownObject()  (OG 0x004f75c0, 0xc3 bytes; PS2 0x002c8120, vtable slot 7) — unless suppressed
// (flag @+8 bit0), unload the two water textures (@+0xb0/+0xac), tear down + free the render group (@+0xd0, its
// +0x10 cleared first), free the material (@+0xa8) and the owned buffer (@+0xb8), then shut down the 4 sub-objects
// (@+0xbc..+0xc8, backward, vtable slot 0). Always run the cObject base teardown.
void cWaterSheet::ShutDownObject()
{
    if ((*(char *)&((cObject *)this)->m_objControl & 1) == 0) {
        gpRenderer->UnloadTexture(m_texture0, 1);
        gpRenderer->UnloadTexture(m_texture1, 1);
        m_renderGroup->f10 = 0;
        cRenderGroup *rg = m_renderGroup;
        if (rg != 0) {
            rg->~cRenderGroup();
            operator delete(rg);
        }
        m_renderGroup = 0;
        gpRenderer->UnloadMaterial(m_material);
        void *buf = m_cells;
        if (buf != 0)
            operator delete(buf);
        m_cells = 0;
        cWaterSub **p = &m_buffers[3];
        int i = 4;
        do {
            if (*p != 0) {
                (*p)->Slot0();
                *p = 0;
            }
            p--;
            i--;
        } while (i != 0);
    }
    ((cObject *)this)->ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
}

// cWaterSheet::~cWaterSheet()  (OG 0x004f71e0, 0x0b bytes) — restore the vtable (0x005370f4) @+0 then tail-call
// (jmp) the cObject base dtor 0x004a2ed0. (ShutDownObject already freed the owned resources.) auto_inline(off)
// keeps it out-of-line so the ??_G thunk emits a real masked-reloc CALL.
// 03.12.2026: a REAL destructor on the cObject base -- the compiler emits the vptr store and the jump.
#pragma auto_inline(off)
cWaterSheet::~cWaterSheet()
{
}
#pragma auto_inline(on)

// cWaterSheet::~cWaterSheet() [scalar deleting destructor]  (OG 0x004f71c0, 0x1e bytes) — MSVC ??_G thunk (vtable
// slot 0): run ~cWaterSheet() (RealDtor 0x004f71e0), then operator delete(this) iff the deleting flag (bit0) is set.
void *cWaterSheet::ScalarDeletingDtor(char flags)
{
    this->cWaterSheet::~cWaterSheet();
    if (flags & 1) operator delete(this);
    return this;
}

// One cell of the water-height simulation: {height, velocity}, stride 8. The array base lives at
// cWaterSheet+0xb8 and the row shift at +0x7c, so a cell index is `col + (row << shift)`.
// sRipplePair: include/Water.h (03.12.2026).

// cWaterSheet::Fn4f7c90(col, row, cl, cr, ru, rd)  (OG 0x004f7c90, 0x7a) -- the OUTLINED per-cell ripple
// step: average the four neighbours, accelerate the cell toward that average, damp it, and accumulate the
// resulting surface height into the running total @+0x70.
//
// SIZE 0x7a CONFIRMED: `ret 0x18` at 0x004f7d07, six `90` bytes, next function at 0x004f7d10. **`ret 0x18`
// IS the argument count** -- 24 bytes = six dwords, with `this` in ECX.
//
// NO FRAME AT ALL: four register pushes and no `sub esp`, so there are no locals -- every intermediate
// lives in a register or on the x87 stack.
//
// NOT AN x87 REJECT: one value is threaded through ST0 from the first `fld` to the final `fstp` -- no FXCH,
// no FLD STn, nothing left across a branch (there are no branches). The two non-popping `fst [edi+4]`
// stores are what keep it in ST0 across the decay multiply.
//
// OPERAND ORDER IS PER-INDEX AND NOT UNIFORM -- taken from the listing, not normalised:
//   ru/rd:  (r << shift) + col     (`add ebx,ebp` / `add ebp,ecx`)
//   cl:     cl + (row << shift)    (`add ecx,edx`)
//   cr:     (row << shift) + cr    (`add edx,ecx`)
//   cell:   col + (row << shift)   (`add edi,edx`)
// The neighbour sum is accumulated in the order ru, rd, cl, cr.
//
// The final line is likewise written in the OG's order -- `fadd [edi]` then `fadd [eax+0x70]` means the new
// velocity is the LEFT operand, so `total = v + cell->h + total`, not `total += v + cell->h`.
//
// 0x0052f49c = 0.25f (the same pooled constant tick 14i verified); +0x2a4 is the acceleration/stiffness
// factor and +0x244 the per-step decay. Both are read straight off `this`, so no naming is needed.
void cWaterSheet::Fn4f7c90(int col, int row, int cl, int cr, int ru, int rd)
{
    int          shift   = m_rowShift;
    int          rowBase = row << shift;
    sRipplePair *pairs   = m_cells;
    sRipplePair *cell    = &pairs[col + rowBase];

    float v = pairs[(ru << shift) + col].h
            + pairs[(rd << shift) + col].h
            + pairs[cl + rowBase].h
            + pairs[rowBase + cr].h;

    v = v * 0.25f;
    v = (v - cell->h) * m_stiffness + cell->v;
    cell->v = v;
    v = v * m_damping;
    cell->v = v;

    // SPLIT DELIBERATELY. As one expression -- `total = v + cell->h + total` -- VC6 RE-ASSOCIATES it into
    // `(total + cell->h) + v`: it emits `fld [total]; fadd [cell->h]`, then `fadd st,st(1)` against the
    // still-live v, and needs a trailing `fstp st(0)` to drop the spare register. Completing `v + cell->h`
    // in its own statement keeps the whole chain on ST0 exactly as the OG does.
    v = v + cell->h;
    m_totalHeight = v + m_totalHeight;
}

// cRegisterWaterSheet::cRegisterWaterSheet()  (OG 0x004f8270, 0x1a bytes; `ret` at 0x004f8289, then SIX
// `90` before cRegisterWaterSheet::MakeGameObj at 0x004f8290 -- the +0x20 spacing.)
// ORACLE: LR2.MAP 1368 places gRegisterWaterSheet in `Water.cpp`, this TU; the .bss line at 23916 gives
// the object 0x1c bytes, exactly sizeof(cClassRegistration).
//
// The fourteenth instance of the 0x1a registration idiom, and the FIFTH in the absolute-addressing
// encoding: `b9 <imm32>` receiver (5B) + `c7 05 <abs32> <imm32>` store (10B). 5+5+5+10+1 == 0x1a.
// The call displacement here is NEGATIVE (0x004f827f - 0x3b07f == 0x004bd200): the registration ctor sits
// BELOW this TU in the image, unlike every earlier instance in this vein.
//
// The pushed literal is at 0x0054b944 and READS "cWaterSheet".
// **The match cannot confirm the string: the push operand is a masked reloc.**
//
// Corroboration independent of the codegen: MakeGameObj at +0x20 opens `push 0x3a8` -- and note the
// encoding is `68 a8 03 00 00`, the imm32 form, because 0x3a8 does not fit the SIGN-EXTENDED `6a imm8`
// range at all (37h).
// ---- TU-local views + globals for cWaterSheet::Render ---------------------------------------
// 0x00679ef0 is gCurrentCamera. NOT a guess and NOT address-named any more: include/CullingPlanes.h
// already identifies it -- it records the plane block as living at cam+0x270 with the end pointer at
// cam+0x300, and this function reaches its culling planes at exactly +0x270 and its viewpoint at +0x58.
// That header also explains why it is re-declared per TU rather than shared: gCurrentCamera is declared
// with a DIFFERENT pointer type in nearly every TU that touches it (cCamera* in Camera.cpp, void* in
// GenMobile.cpp), so a shared declaration would collide. Water.cpp keeps its own, as the header advises.
extern char *gCurrentCamera;   // *(char **)0x00679ef0

// 0x004aa730 -- RESOLVED 2026-09-02 (tick 178). Tick 177 left this address-named because the oracle has
// two methods with the identical signature, cCullingPlanes::IsSphereClipped and
// cCullingPlanes::IsSphereInside, both 132 bytes and both unassigned, and the call site's `== 1` only
// told me the polarity I would EXPECT. Reading the callee's own body settled it: it returns 0 the moment
// one plane gives dot(pos - point, normal) <= -radius and 1 only if every plane passes, so 1 means
// NOT CLIPPED -- IsSphereInside. It is now declared in include/CullingPlanes.h and defined in
// src/models/Models.cpp, the oracle owner TU.
#include "CullingPlanes.h"

// The viewpoint at scene-root +0x58: slot 5 (vtable +0x14) returns its position, read as three floats.
struct cWaterViewpoint {
    virtual void v00() {}
    virtual void v01() {} virtual void v02() {} virtual void v03() {} virtual void v04() {}
    virtual float *GetPos();                       // slot 5 (+0x14)
};

// cWaterSheet's OWN vtable, so Render can reach slot 13 the way the OG does -- through the vtable, not
// as a direct call. cWaterSheet in Water.h declares no virtuals, so this view supplies the dispatch.
struct cWaterSelfView {
    virtual void v00() {}
    virtual void v01() {} virtual void v02() {} virtual void v03() {} virtual void v04() {}
    virtual void v05() {} virtual void v06() {} virtual void v07() {} virtual void v08() {}
    virtual void v09() {} virtual void v10() {} virtual void v11() {} virtual void v12() {}
    virtual void vslot13(void *ctx);               // +0x34 -- RenderDirectly
};

extern "C" double sqrt(double);
#pragma intrinsic(sqrt)

// cWaterSheet::Render()  (OG 0x004f8050, 0x157; PS2 Render__11cWaterSheetFv 0x2c9220) -- vtable slot 12.
// Cull the sheet against the view frustum; if it survives, pick a LOD from its distance, rebuild the
// vertex buffer when the LOD changed, stamp the per-LOD counts into the primitive block at +0xd0, and
// then either draw immediately through slot 13 or queue the sheet for the sorted pass.
//
// THE LOD LOOP, read off the listing: the threshold starts at 2.0f (the masked immediate at 0x004f80a9
// is 0x40000000, asserted) and DOUBLES each step -- 2, 4, 8, 16 -- while the distance ratio stays above
// it, to a maximum of 4 steps. `fadd st(0),st` is the doubling.
void cWaterSheet::Render()
{
    char *t = (char *)this;
    // ONE float local serves BOTH roles, because the OG gives them ONE STACK SLOT: [esp+8] holds the
    // cull radius, and after the cull call the SAME slot is overwritten with the 2.0f LOD threshold.
    // Two separate locals get two slots (radius at +8, threshold at +12) and the displacements diverge.
    float d = *(float *)(t + 0x68);
    float *p = (float *)(t + 0x208);

    // OPEN, MEASURED, NOT RESOLVED (2026-09-02, tick 177): the OG stores +0xb4 from a REGISTER --
    // `mov dword ptr [esi+180],eax` (6 bytes) -- where ours emits a 10-byte immediate store, because eax
    // still holds the cull result from the `cmp eax,1`. Naming the result as this local and assigning
    // `*(int *)(t + 0xb4) = vis` was **INERT**: identical 47.1% and an identical DIFF COMPOSITION, and
    // the store is STILL the immediate form -- VC6 constant-propagates `vis` to 1 through the `== 1`
    // test. So the OG's source must express the guard in a way that does NOT expose the constant to the
    // store. The local is kept because it names the value honestly; the 4-byte frame gap
    // (OG `sub esp,20` vs ours 16) is very likely the same missing piece. Do not re-try the plain
    // `= vis` form; try shapes where the tested value and the stored value are not provably equal.
    int vis = ((cCullingPlanes *)(gCurrentCamera + 0x270))->IsSphereInside((const Vector *)p, d);
    if (vis == 1) {
        // DESCRIBE THE DATA (t179 lever): +0x208 is a Vector, and the OG COPIES IT WHOLE -- its frame is
        // 20 bytes for five slots {radius/thr, ratio, x, y, z}, where the three components are ONE
        // 12-byte aggregate that cannot be coalesced with the radius slot. Read as three separate
        // floats, VC6 coalesces the first of them onto radius's slot and the frame comes out 4 bytes
        // short, which was tick 177's first divergence.
        Vector v = *(Vector *)(t + 0x208);
        *(int *)(t + 0xb4) = vis;
        d = 2.0f;
        float *cam = ((cWaterViewpoint *)(gCurrentCamera + 0x58))->GetPos();
        // FALSIFIED 2026-09-02 (tick 182): subtracting IN PLACE into v -- to try to reproduce the OG's
        // non-popping `fst dword ptr [esp+24]`, a DEAD store into v.z's own slot -- was COMPLETELY INERT.
        // Identical 54.8% and an identical DIFF COMPOSITION. VC6 elides the dead stores, so writing the
        // deltas back into the Vector is not where that `fst` comes from. Do not re-try.
        float dx = v.x - cam[0];
        float dy = v.y - cam[1];
        float dz = v.z - cam[2];
        float ratio = (float)sqrt(dx * dx + dy * dy + dz * dz) / *(float *)(t + 0x68);
        // FALSIFIED 2026-09-02 (tick 183): modelling the OG's `mov edx,3` as a DEAD INITIALISER -- a `lod`
        // seeded to 3, a SEPARATE loop counter in ecx, and `lod = counter` afterwards, which is exactly
        // the OG's edx/ecx usage -- was COMPLETELY INERT. Identical 54.8% and an identical composition,
        // because this VC6 ELIMINATES the dead initialiser that the OG's build kept. Do not re-try.
        // PARKED HERE. Two OG instructions remain unexplained (`mov edx,3`, the non-popping `fst [esp+24]`)
        // and the control-flow gap is a first-iteration loop peel caused by VC6 constant-folding the 2.0f;
        // a five-backend sweep does not move it. See the row for the full elimination set.
        int lod = 0;
        while (ratio >= d) {
            lod++;
            d = d + d;
            if (lod >= 4)
                break;
        }
        if (*(int *)(t + 0xa4) != lod) {
            *(int *)(t + 0xa4) = lod;
            UpdateVertexBuffer();
        }
        // The LOD index (+0xa4) and the primitive block (+0xd0) are RE-READ for every one of the three
        // stores in the OG -- three `mov ecx,[esi+164]` and three `mov [esi+208]` -- so they stay as
        // member reads here rather than being hoisted into locals.
        *(short *)(*(int *)(t + 0xd0)) =
            (short)(*(int *)(t + 0x84 + *(int *)(t + 0xa4) * 4) - 2);
        *(short *)(*(int *)(t + 0xd0) + 2) =
            (short)*(int *)(t + 0x94 + *(int *)(t + 0xa4) * 4);
        *(int *)(*(int *)(t + 0xd0) + 0x10) =
            *(int *)(t + 0xbc + *(int *)(t + 0xa4) * 4);
        if (*(int *)(t + 0x290) == 0) {
            ((cWaterSelfView *)this)->vslot13(0);
            return;
        }
    }
    gpRenderer->device->DrawBatch(5, 0, this, GetZOrder());
}

// cWaterSheet::GetZOrder()  (OG 0x004f81b0, 0x12; PS2 GetZOrder__11cWaterSheetFv 0x2c93d0) -- the sheet's
// depth sort key, read straight off the render device.
//
// NAMED BY A BRACKETED RUN WHOSE PRECONDITIONS HOLD: the oracle runs Render -> GetZOrder ->
// RenderDirectly, and on the PC the already-rowed Render 0x004f8050 and RenderDirectly 0x004f81d0 bracket
// exactly this one unrowed extent, in that order. Of the unassigned Water.cpp symbols only GetZOrder is
// anywhere near 18 bytes and not a constant-returning stub, and the bare `ret` gives zero arguments.
//
// CORROBORATED BY AN ALREADY BYTE-MATCHED FUNCTION IN ANOTHER TU: cSea::Render 0x004fe440 computes its
// DrawBatch sort key as `(dev->field1c - 3) << dev->field14` off the same two sRenderContext fields. This
// is the same expression with 1 instead of 3, so those fields really are the depth-sort pair and this
// really is a z-order.
int cWaterSheet::GetZOrder()
{
    sRenderContext *dev = gpRenderer->device;
    return (dev->field1c - 1) << dev->field14;
}

// ---- TU-local VIEW of the renderer legs RenderDirectly drives -------------------------------
// A VIEW, NOT A SHADOW: the canonical cRenderer lives in Renderer.h, which has 104 includers and is on
// the DEFERRED list, so its four extra slots are reached here exactly as src/sea/Sea.cpp reaches its own
// through cSeaRendererView. This DISSOLVES the blocker recorded on the 0x004f81d0 row, which read
// "blocked on unmodelled cRenderer vtable slots ... Renderer.h (104 TUs) is on the DEFERRED list" -- the
// slots were never the problem, widening the shared header was, and a view avoids that entirely.
// Slot names are `vslotN`, NOT invented verbs: no oracle line maps any of the four.
struct cWaterRendererView {
    virtual void v00() {}
    virtual void v01() {} virtual void v02() {} virtual void v03() {} virtual void v04() {}
    virtual void v05() {} virtual void v06() {} virtual void v07() {} virtual void v08() {}
    virtual void v09() {} virtual void v10() {}
    virtual void vslot11(void *a, void *b);                       // +0x2c
    virtual void v12() {} virtual void v13() {} virtual void v14() {}
    virtual void vslot15(void *a, float b, int c, void *d);       // +0x3c  (b = the sheet's radius)
    virtual void v16() {} virtual void v17() {} virtual void v18() {}
    virtual void vslot19(cRenderGroup *a);                        // +0x4c
    virtual void v20() {} virtual void v21() {} virtual void v22() {} virtual void v23() {}
    virtual void v24() {} virtual void v25() {} virtual void v26() {} virtual void v27() {}
    virtual void v28() {} virtual void v29() {} virtual void v30() {} virtual void v31() {}
    virtual void v32() {} virtual void v33() {} virtual void v34() {} virtual void v35() {}
    virtual void v36() {} virtual void v37() {} virtual void v38() {} virtual void v39() {}
    virtual void v40() {} virtual void v41() {} virtual void v42() {} virtual void v43() {}
    virtual void v44() {} virtual void v45() {} virtual void v46() {} virtual void v47() {}
    virtual void v48() {} virtual void v49() {} virtual void v50() {} virtual void v51() {}
    virtual void v52() {} virtual void v53() {} virtual void v54() {} virtual void v55() {}
    virtual void v56() {} virtual void v57() {} virtual void v58() {} virtual void v59() {}
    virtual void v60() {} virtual void v61() {} virtual void v62() {} virtual void v63() {}
    virtual void v64() {} virtual void v65() {} virtual void v66() {} virtual void v67() {}
    virtual void v68() {} virtual void v69() {} virtual void v70() {} virtual void v71() {}
    virtual void v72() {} virtual void v73() {} virtual void v74() {}
    virtual void vslot75(float bias);                             // +0x12c
};

// cWaterSheet::RenderDirectly(void*)  (OG 0x004f81d0, 0x8f; PS2 RenderDirectly__11cWaterSheetFPv
// 0x2c93f0) -- vtable slot 13 of 0x005370f4, with the table pinned to the cObject layout by both anchor
// slots (slot1 cObject::StoreSubFrameState 0x004a3010, slot18 cObject::LinkToOcclusion 0x004a30e0).
//
// **The `void *` argument is NEVER READ** -- nothing touches the incoming stack slot; the signature is
// (void*) because the terminator is `ret 4` and slot 13 is RenderDirectly(void*).
//
// gpRenderer is re-read at EVERY call (four separate `mov ecx,[0x00549dfc]`), so it is deliberately NOT
// hoisted into a local here -- the usual "a global read more than once wants a local" lever points the
// other way in this body, and the OG says which way.
void cWaterSheet::RenderDirectly(void *)
{
    int box[4];

    box[0] = -1;
    box[1] = 0;
    box[2] = 0;
    box[3] = 0;
    ((cWaterRendererView *)gpRenderer)->vslot11(&m_extent, &m_centre);
    ((cWaterRendererView *)gpRenderer)->vslot15(&m_centre, m_radius, 0, box);
    ((cWaterRendererView *)gpRenderer)->vslot75(1.0f - m_depthBias);
    ((cWaterRendererView *)gpRenderer)->vslot19(m_renderGroup);
}

extern int cRegisterWaterSheet_vt;      // 0x00537148 -- slots NOT read

inline cRegisterWaterSheet::cRegisterWaterSheet()
    : cClassRegistration((char *)"cWaterSheet")
{
}

cRegisterWaterSheet gRegisterWaterSheet;    // 0x006e4eb0
