// RenderObject.cpp — cRenderObject (PC reconstruction). PS2 oracle: Render Object.cpp.
// See include/RenderObject.h for layout/anchors. Backend: base.

#include "RenderObject.h"

// cRenderObject::~cRenderObject()  (OG 0x004a9870, 0x07 bytes) — store the vtable (0x00530f98) @+0 and
// return; no cObject base dtor call (cRenderObject is a lightweight root). auto_inline(off) keeps the body
// out-of-line so the ??_G thunk emits a real masked-reloc CALL.
// 03.12.2026: a REAL virtual destructor -- the compiler emits the vptr store (??_7cRenderObject).
#pragma auto_inline(off)
cRenderObject::~cRenderObject()
{
}
#pragma auto_inline(on)

// cRenderObject::~cRenderObject() [scalar deleting destructor]  (OG 0x0043b8a0, 0x1e bytes) — MSVC
// ??_G thunk: run ~cRenderObject() (RealDtor 0x004a9870), then operator delete(this) iff the
// deleting flag (hidden 2nd arg, bit0) is set.
void *cRenderObject::ScalarDeletingDtor(char flags)
{
    this->cRenderObject::~cRenderObject();
    if (flags & 1) operator delete(this);
    return this;
}

// ---------------------------------------------------------------------------------------------------
// UNNAMED accessor (OG 0x004a9d20, 0x59 bytes) called by cRenderObject::Render 0x004a9bd0 -- return the
// object's instance data offset by 0x64, or a shared zeroed default when there is no instance data.
//
// NAME IS POSITIONAL, AND THE ORACLE WAS CHECKED FIRST (the 30a rule). LR2.MAP lists cRenderObject's
// methods for Render Object.cpp -- ~cRenderObject, Initialise, ShutDown, Render, RenderShadow,
// GetCentreOffset, SetPosition, SetOrientation, SetShadowable, SetForcedTexture, ChangeDetailLevel,
// SetFading, SetDistanceScalar -- and NONE of them is an accessor of this shape. The PS2 build appears to
// have inlined it. So there is no attested name to honour, which is also why a .cpp-LOCAL view is correct
// here rather than a RenderObject.h decl: 29z's "edit the header" rule applies when the OG symbol IS a
// named method of a header class, and this one is not.
//
// THE BODY IS THE MSVC FUNCTION-LOCAL-STATIC PATTERN, and it must be generated, not hand-written: the
// guard test, the zero-init and the atexit registration are all INLINE in this function (unlike the
// 19z/29g-29k cluster, where the scaffolding sat in separate file-scope functions I wrote out by hand).
// Getting VC6 to emit it requires a real function-local static whose type has a non-trivial ctor AND dtor.
//   * guard byte  0x0058a178, tested as `mov cl,[guard]; mov al,1; test al,cl; jnz` -- VC6's idiom
//   * the static  0x0058a180/84/88, three dwords zeroed => a 12-byte type, ctor zeroing three ints
//   * the dtor    registered via `push 0x004a9d80; call 0x00519f5e`. 0x00519f5e is already declared as
//     `atexit` in src/sound/SoundEngine.cpp, which corroborates the call; and 0x004a9d80 is a BARE `ret`,
//     so the destructor body is EMPTY -- hence `~sRODefault() {}`, declared so the type is non-trivial
//     (which is what forces the atexit at all) but with nothing in it.
//
// BYTE ACCOUNTING CLOSES: 1+2+6+2+2+2 +2+5+2+10+6+10+10+5+3 +6+1+2+2+3+1 +5+1 = 89 = 0x59, 23 insns.
// `ret` at 0x004a9d78 with `90` padding through 0x004a9d7f confirms the end.
//
// TWO EXITS, EACH WITH ITS OWN `ret` (tail-duplicated epilogue), and `pop esi` is scheduled BEFORE the
// null test rather than in a shared epilogue.
// 03.12.2026: NAMED -- it IS cRenderObject::GetCentreOffset() const (PS2 0x0020d4e0: same guard, same
// three-dword zero-init of the static Centre, same +0x64 into the bounding box; the paragraph above
// predates that pairing). The static's type is a Vector with a (bodiless) destructor, which is what makes
// VC6 register the 0x004a9d80 et with atexit.
struct sROCentre : Vector {
    sROCentre() { x = 0; y = 0; z = 0; }
    ~sROCentre() {}
};

const Vector *cRenderObject::GetCentreOffset() const
{
    static sROCentre Centre;
    cBoundingBox *p = m_bbox;
    if (p != 0)
        return &p->m_centre;
    return &Centre;
}


// ---------------------------------------------------------------------------------------------------
// 0x004a9680 MOVED TO src/models/Models.cpp AT t1242 -- LR2.MAP owns it to Models.cpp as
// cModel::RenderShadowVolume(cRenderObject&) const (PS2 .text 0x0020CC80, between
// cModel::SetShadowable 0x0020CBF0 and cModelResources::Initialise 0x0020CD90, exactly the
// PC triple 0x004a9630 / 0x004a9680 / 0x004a9710). The views below are [declared-only] here:
// one definition, in that file, reached across the TU boundary.
//
// THE OLD COMMENT RULED OUT cRenderObject::RenderShadow FOR THIS BODY AND WAS RIGHT TO --
// that is 0x004a9cb0, reconstructed below. But the two objections it raised are exactly what
// cModel::RenderShadowVolume PREDICTS: `ret 4` is the one `cRenderObject&` argument, and the
// FLOAT at receiver+8 is a cModel field, not cRenderObject's model pointer. Ruling out one
// name is not leaving a body unnamed.

// gpRenderer stays declared HERE: cRenderObject::RenderShadow below still uses it, and it was
// only ever declared inside the block that moved (the first attempt compiled it away -- C2065).
struct cRenderer;
extern cRenderer *gpRenderer;      // 0x00549dfc (canonical)

// The argument: only its position at +0x9c/+0xa0/+0xa4 is touched there.
struct sROCullPos {
    char  pad00[0x9c];
    float x, y, z;      // +0x9c / +0xa0 / +0xa4
};

// The receiver: a cModel -- a float at +0x8 (radius) and a non-zero gate at +0x28.
struct sROCullView {
    void  Helper4a9680(sROCullPos *p);   // 0x004a9680, defined in src/models/Models.cpp
};

// cRenderObject::ShutDown callees (declared-only, reloc-masked): the owned model @+8 and the model tracker.
struct cROModel { void SetShadowable(int a, const char *b, int c); void Cleanup(); };  // 0x004a9630 / 0x004a7ba0
struct cROModelTracker { int DeleteModel(void *model); };   // 0x004a7a70 (the tracker object lives AT 0x00579168)
// The tracker OBJECT itself. The call site used to reach it by RAW VA -- `((cROModelTracker *)0x00579168)`
// -- which in the standalone build dereferences unmapped memory instead of a global. Its canonical is
// `cModelTracker gModelTracker` in Models.h; declared here by name+type rather than including that header,
// which mangles identically (?gModelTracker@@3UcModelTracker@@A) and so costs NO extra symbol. The type may
// stay incomplete: taking the address of an object of incomplete type is legal, and only `&` is needed.
struct cModelTracker;
extern cModelTracker gModelTracker;   // 0x00579168 (canonical in Models.h; OBJECT, not a pointer)

// cRenderObject::ShutDown()  (OG 0x004a9b40, 0x8d bytes; PS2 cRenderObject::ShutDown) — free the owned resources:
// the instance data @+0xd0, clear the shadow flags (bit 2) and un-shadow the model, then release the model @+8 —
// either through the model tracker (shared model, bit0 clear) or a direct destroy + delete (owned model, bit0 set).
void cRenderObject::ShutDown()
{
    if (m_bbox != 0) {
        operator delete(m_bbox);
        m_bbox = 0;
    }
    if ((m_flags & 4) == 4) {
        m_flags &= ~6u;
        ((cROModel *)m_model)->SetShadowable(0, 0, 1);
    }
    if (m_flags & 1) {
        cROModel *m = (cROModel *)m_model;   // cached across the Cleanup call (edi)
        if (m != 0) {
            m->Cleanup();
            operator delete(m);
            m_model = 0;
        }
    } else {
        void *m = m_model;
        if (m != 0) {
            ((cROModelTracker *)&gModelTracker)->DeleteModel(m);
            m_model = 0;
        }
    }
}

extern float g_pt02666667_535470;   // 0x00535470 (= 0x3cda740e, ~0.02667f), read from the image

// gpRenderer's vtable slot 0x58 (index 22) -- returns, in st(0), the shadow's significance for a model.
// Declared-only, with the 22 preceding slots as dummies so the index lands exactly on 0x58: the .cpp-local
// declared-only virtual view pattern (29z, 30o). Kept local -- include/Renderer.h carries no cRenderer
// virtual spine, and inventing one there would be a shared-header edit for a single call site.
struct sRORendererShadowSlot {
    virtual void v00(); virtual void v01(); virtual void v02(); virtual void v03();
    virtual void v04(); virtual void v05(); virtual void v06(); virtual void v07();
    virtual void v08(); virtual void v09(); virtual void v10(); virtual void v11();
    virtual void v12(); virtual void v13(); virtual void v14(); virtual void v15();
    virtual void v16(); virtual void v17(); virtual void v18(); virtual void v19();
    virtual void v20(); virtual void v21();
    virtual float ShadowSignificance(int modelField8, int b);   // vtable +0x58
};

// cRenderObject::RenderShadow()  (OG 0x004a9cb0, 0x68; PS2 RenderShadow__13cRenderObjectFv) -- ask the
// renderer how significant this object's shadow is, cache the answer at +0xbc, and run the frustum cull
// only when the object is shadowable AND the answer clears the threshold.
//
// THIS IS THE FUNCTION 0x004a9680's OWN COMMENT (above) RULED *OUT* AS RenderShadow, AND IT CONFIRMS THAT
// REASONING FROM THE OTHER SIDE. That analysis rejected 0x004a9680 because the oracle demangles
// RenderShadow() with NO arguments while that body is `ret 4`, and because its `this` has a FLOAT at +8
// rather than cRenderObject's model pointer. This body is thiscall with no arguments -- the arity the
// oracle asked for -- and its tail call is `mov ecx,[esi+8]` / `push esi`: the MODEL is the receiver and
// the cRenderObject is the argument. Exactly the split that comment predicted, so both existing views
// (sROCullView for the receiver, sROCullPos for the argument) are reused unchanged.
//
// SHAPES PINNED FROM THE BYTES:
//  (1) `fst`, NOT `fstp` -- the returned float is stored to +0xbc while STAYING live in st(0) for the
//      later `fcomp`. The arm that skips the comparison pops it with a bare `fstp st(0)` (offset 97).
//      A float local assigned then compared is what produces this (the 30l `fst` evidence rule).
//  (2) THE FLAG LOAD IS HOISTED ABOVE THE FLOAT STORE: `mov eax,[esi+0xb4]` precedes `fst` (29g, 30o).
//  (3) `fcomp` + `test ah,0x41` + `jnz` tests C0|C3, so the guarded call runs when d > threshold.
void cRenderObject::RenderShadow()
{
    void *m = *(void **)((char *)this + 8);
    if (m != 0) {
        float d = ((sRORendererShadowSlot *)gpRenderer)->ShadowSignificance(
                      *(int *)((char *)m + 8), *(int *)((char *)this + 0xb8));
        *(float *)((char *)this + 0xbc) = d;
        if ((m_flags & 2) == 2 && d > g_pt02666667_535470)
            ((sROCullView *)m)->Helper4a9680((sROCullPos *)this);
    }
}

// cRenderObject::SetShadowable(int, const char*, int)  (OG 0x004aa260, 0x38) -- record the shadowable flag
// in bit 1 of the state word @+0xb4, then forward all three arguments to the model's own SetShadowable
// (cModel::SetShadowable 0x004a9630) when a model is attached. Straight-line, no float.
//
// SHAPES PINNED FROM THE BYTES:
//  (1) `a` IS READ BEFORE THE FIRST push (`mov eax,[esp+4]` precedes `push esi`) and stays in eax until it
//      is pushed last as the leftmost argument.
//  (2) THE MODEL IS LOADED ONCE into ecx and tested there (`mov ecx,[ecx+8]` / `test ecx,ecx` / `jz`), so
//      the receiver is a NAMED LOCAL -- the same shape ShutDown above already uses for this pointer.
//  (3) The mask is `((a & 1) << 1) | (state & ~2)`, with the SHIFTED ARGUMENT as the left `or` operand.
void cRenderObject::SetShadowable(int a, const char *b, int c)
{
    m_flags =
        ((a & 1) << 1) | (m_flags & ~2u);
    cROModel *m = (cROModel *)m_model;
    if (m != 0)
        m->SetShadowable(a, b, c);
}

// The distance-fade band, as two separate named globals (distinct addresses -- never aliased even though
// both are plain floats). Declared .cpp-locally, the pattern this file already uses for cRenderObject_vt,
// so the gate radius stays at one directory. g_one52f2d0 is the pooled 1.0f (also declared in
// PoolConstants.h / BuilderCommon.h -- same symbol, redeclared here rather than pulling in a new include).
float g_fadeNear549c74 = 150.0f;   // 0x00549c74  (= 150.0f)
float g_fadeFar549c78 = 200.0f;    // 0x00549c78  (= 200.0f)
extern float g_one52f2d0;        // 0x0052f2d0  (= 1.0f)

// cRenderObject::SetFading(int)  (OG 0x004aa360, 0x57) -- arm or disable distance fading. Fade mode 1 loads
// the real band (near 150, far 200) and precomputes the reciprocal of its width at +0xc4; anything else
// pushes the band out to 8192 and zeroes the scalar, which disables fading without a branch at draw time.
//
// SHAPES PINNED FROM THE BYTES:
//  (1) EACH GLOBAL IS READ TWICE. The OG stores far/near with integer moves (`mov eax,[0x549c78]` ->
//      +0xcc) and then re-loads BOTH with x87 (`fld`/`fsub`) for the reciprocal. So the divide is written
//      out in terms of the globals, not of the fields just stored.
//  (2) THE DISABLED ARM SHARES ONE CONSTANT. `mov eax,0x46000000` is loaded once and stored to both +0xc8
//      and +0xcc, so both fields get the same 8192.0f literal.
//  (3) TWO EXITS, each with its own `ret 4`.
// The store ORDER differs between the arms and is load-bearing: far/near/scale in the enabled arm,
// scale/near/far in the disabled one.
void cRenderObject::SetFading(int fade)
{
    if (fade == 1) {
        m_fadeFar = g_fadeFar549c78;
        m_fadeNear = g_fadeNear549c74;
        m_fadeScale = g_one52f2d0 / (g_fadeFar549c78 - g_fadeNear549c74);
    } else {
        m_fadeScale = 0.0f;
        m_fadeNear = 8192.0f;
        m_fadeFar = 8192.0f;
    }
}

// 0x004aa3c0 -- LR2.MAP names the PS2 sibling cRenderObject::SetDistanceScalar(float,float) at 0x0020da60.
// The PC caller invokes this as a two-float free entry (no `this`); the named global spelling is inferred.
void SetDistanceScalar(float scalar, float reference)
{
    if (scalar < reference) {
        float scale = reference / scalar;
        cRenderObject::DistanceScalar = scale * scale;
    } else {
        cRenderObject::DistanceScalar = 0.0f;
    }
}
