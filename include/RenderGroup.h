#ifndef LR2_RENDERGROUP_H
#define LR2_RENDERGROUP_H

// cRenderGroup — a renderable primitive group (a material-slot header + 4 slot records). Canonical spine home.
// PS2 oracle owner: Models.cpp (cRenderGroup::cRenderGroup 0x20bdf0 / ~cRenderGroup 0x20a750 / operator= 0x20cb10
// / CopyWithOffset 0x20c5b0; PC 0x4a8e70 / 0x4a7cc0 / 0x4a9580 / 0x4a9300). Definition moved here from Models.cpp
// so consuming TUs (Models, WeaponShockwave, ...) share one definition instead of local views.

// Minimal 3-float vector (matches the engine Vector layout for the operator= zero-offset copy). Local helper.
struct Vector3 {
    float x, y, z;
    Vector3(float _x, float _y, float _z) { x = _x; y = _y; z = _z; }
};

struct sRenderGroupRec {          // 8-byte record
    int            handle;        // +0x00 = -1
    unsigned short flags;         // +0x04 = 0xffff
    unsigned char  b6;            // +0x06 = 0xf
    unsigned char  b7;            // +0x07 = 3
};

// The ctor zeros the header (+0..+0x1b), sets the +0x1b flag, and inits 4 material-slot records @+0x1c
// (stride 8: handle=-1, flags=0xffff, +6=0xf, +7=3).
//
// STRUCTURAL FINDING 2026-08-01 (recorded, NOT yet acted on -- see status.json 0x00479100).
// The range +0x14..+0x3b -- i.e. f14, f18, f1a, f1b and recs[4], modelled below as loose fields -- is
// really ONE NAMED SUB-OBJECT, `cTextureBlends` (0x28 bytes). The PS2 twin of
// cShootingStars::InitialiseObject builds a cRenderGroup by zeroing only +0x00..+0x13 and then calling
// __ct__14cTextureBlendsFv(rg + 0x14) -- a constructor on the tail, not on the whole struct. Its PC
// counterpart 0x00479490 is already known in-tree (src/water/Water.cpp declares it as a .cpp-LOCAL view
// and marks it "fold master").
// TWO CONSEQUENCES for whoever reconstructs 0x00479100:
//   1. cTextureBlends is a .cpp-LOCAL canonical, which is the defect pattern -- it should be PROMOTED to
//      this header (as a member of cRenderGroup) and Water.cpp's local view deleted, NOT re-declared in a
//      third TU. Re-declaring it would add a duplicate type and trip the spine ratchet.
//   2. cRenderGroup's constructor is INLINE-BODIED in the OG headers: Shooting Stars.cpp expands it in
//      place, while 0x4a8e70 is the out-of-line copy emitted for TUs that need the address. The
//      declared-only `cRenderGroup();` below therefore compiles to a CALL and cannot reproduce that
//      expansion. Giving it an inline body would change codegen for every consuming TU at once, so it is
//      a spine task in its own right and must be gated across all of them.
struct cRenderGroup {
    unsigned short  f0, f2, f4, f6;   // +0 triangle count, +2 vertex count, +6 draw flags
    int             f8;              // +0x08
    struct cVertexBuffer *fc;       // +0x0c, vertex buffer
    struct cPrimitiveBuffer *f10;    // +0x10, index buffer, consumed by vizReset and vizAddMesh
    int             f14;             // +0x14
    unsigned short  f18;              // +0x18
    unsigned char   f1a;              // +0x1a
    unsigned char   f1b;              // +0x1b
    sRenderGroupRec recs[4];          // +0x1c..+0x3b

    cRenderGroup();                                                    // 0x4a8e70
    // NON-VIRTUAL, and deliberately so: this struct has no vtable, so `((cRenderGroup *)rg)->~cRenderGroup()`
    // compiles to a DIRECT thiscall to 0x4a7cc0. Eleven TUs used to reach it through a locally invented
    // field-less view (sBandPrim/sBoltPrim/sOccPrim/sRainPrim/sSeaPrim/sSkidRenderPrim/sStarPrim/
    // sTBRenderPrim/sWCPrim/sWaterPrim::Teardown, cTerrRGDtor::Dtor) -- eleven duplicate mangled names for
    // this one function, all collapsed here 2026-07-30. Include this header and cast; do not re-invent one.
    // CAVEAT: 0x4a7cc0 is an ICF-FOLD HUB. Other TUs' same-shaped dtors fold onto it WITHOUT being
    // cRenderGroup -- notably terrain's sTerrMip4Accel (0x48 bytes, vs 0x3c here), whose array stride is
    // load-bearing. A shared address alone does NOT make something a cRenderGroup; the TYPE must agree too.
    ~cRenderGroup();                                                   // 0x4a7cc0 (declared-only; masked reloc)
    cRenderGroup &CopyWithOffset(const cRenderGroup &o, const Vector3 &off); // 0x4a9300 (FP floor, declare-only)
    cRenderGroup &operator=(const cRenderGroup &o);                    // 0x4a9580
};

#endif // LR2_RENDERGROUP_H
