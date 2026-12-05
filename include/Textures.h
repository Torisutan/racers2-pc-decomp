#ifndef LR2_TEXTURES_H
#define LR2_TEXTURES_H

#include "Lighting.h"

// Textures.cpp — cTexture / cRenderer / cBaseTexture / cMultiFrameTexture / cMaterial /
// cMaterialProps (PC reconstruction). PS2 oracle: Textures.cpp (LR2.MAP); query with
//   python tools/ps2_query.py owner "Textures.cpp"
// PC cluster (Ghidra): 0x004bf920–0x004c14ff; class vtables cTexture 0x005358e4,
// cMultiFrameTexture 0x00536394. Anchored via the ".MIP" / DEFAULT_SKY_BOX_TGA strings and the
// two vtables' base-vs-override slot pairs (see docs/ai anchoring notes).
//
// NOTE (2026-07-08 render/textures de-dup): the cRenderer/cMaterial texture+material surface that
// was reconstructed a second time in src/render/PCRendering.cpp has been folded back here, its true
// home (one OG .obj = one src file). See docs/ai/kickoff-textures-render-dedup.md. Struct-views are
// TU-local (Rendering.cpp keeps its own cRenderer view for the DX8 device-state methods); this
// header carries only the Textures.cpp material/texture surface.

// The 0x4c-byte material-property block (19 dwords), copied by value in cMaterial::Allocate.
// +0x48 (w[18]) = the material's blend mode [name inferred]: cEffectSkidmarks::RenderDirectly forces it to 2 for the
// cork-furrow second pass and restores 6. Layout-neutral anonymous-union view (03.12.2026).
struct cMatPropBlock {
    union {
        int w[19];
        struct {
            // [inferred] Four RGBA groups. Begin/SetLightColour (PAL 2b4780/2b4c50)
            // clear the first two and illuminate the fourth, at +0x30.
            float m_colour0[4], m_colour10[4], m_colour20[4];
            float m_lightR, m_lightG, m_lightB, m_lightA;
            int m_unknown40, m_unknown44;
            int m_blendMode;    // +0x48
        };
    };
};

#include "Texture.h"   // cBaseTexture / cTexture / cPS2Texture (split out 04.12.2026 so Rendering.cpp can see them)

// The texture-manager singleton: a global pointer @0x00549dfc to an object whose slot 71 (vtbl+0x11c)
// takes (textureId, frameEntry). Placeholder-virtual view; only slot 71 carries a real signature.
struct cTextureManager {
    virtual void v0() {}  virtual void v1() {}  virtual void v2() {}  virtual void v3() {}  virtual void v4() {}
    virtual void v5() {}  virtual void v6() {}  virtual void v7() {}  virtual void v8() {}  virtual void v9() {}
    virtual void v10() {} virtual void v11() {} virtual void v12() {} virtual void v13() {} virtual void v14() {}
    virtual void v15() {} virtual void v16() {} virtual void v17() {} virtual void v18() {} virtual void v19() {}
    virtual void v20() {} virtual void v21() {} virtual void v22() {} virtual void v23() {} virtual void v24() {}
    virtual void v25() {} virtual void v26() {} virtual void v27() {} virtual void v28() {} virtual void v29() {}
    virtual void v30() {} virtual void v31() {} virtual void v32() {} virtual void v33() {} virtual void v34() {}
    virtual void v35() {} virtual void v36() {} virtual void v37() {} virtual void v38() {} virtual void v39() {}
    virtual void v40() {} virtual void v41() {} virtual void v42() {} virtual void v43() {} virtual void v44() {}
    virtual void v45() {} virtual void v46() {} virtual void v47() {} virtual void v48() {} virtual void v49() {}
    virtual void v50() {} virtual void v51() {} virtual void v52() {} virtual void v53() {} virtual void v54() {}
    virtual void v55() {} virtual void v56() {} virtual void v57(int textureId); virtual void v58() {} virtual void v59() {}
    virtual void v60() {} virtual void v61() {} virtual void v62() {} virtual void v63() {} virtual void v64() {}
    virtual void v65() {} virtual void v66() {} virtual void v67() {} virtual void v68() {} virtual void v69() {}
    virtual void v70() {}
    virtual void SetFrame(int textureId, int frameEntry);   // slot 71 (+0x11c)
    // This view USED to declare the two non-virtual texture entry points as well --
    //   void  UnloadTexture(int textureId, int maptype);            // 0x004c0ee0
    //   short LoadTexture(char *name, int mapType, int, int, int);  // 0x004c0b70
    // -- but they are cRenderer's own methods (include/Renderer.h; PS2
    // cRenderer::LoadTexture(const char*, eMapType, int, int, int) @0x20f400), and this whole view is just a
    // cast of gpRenderer, so each declaration minted a duplicate mangled name for one function
    // (alias collapse 2026-07-30). Call sites now use gpRenderer directly. Only the ~71 vtable slots and
    // SetFrame -- which cRenderer does not model -- justify this view's continued existence.
};

// Shared zero-initialised scratch buffer @0x00553888 (hundreds of xrefs across the image; a global
// temp string buffer). Exact identity unconfirmed -> address-tagged, not a guessed semantic name.
#include "ScratchName.h"   // the shared staging name buffer @0x00553888
// 0x00549dfc is the render/resource god-object singleton, canonically `gpRenderer` (defined by
// src/render/Rendering.cpp). This header used to declare its own `g_texMgr` for it, and Textures.cpp
// DEFINED that too -- so the standalone build allocated TWO pointers for one OG global, and neither TU
// could see the other's write. Both linked, so the unresolved count never showed it (found + fixed
// 2026-07-30 by the duplicate-definition detector in link_gaps.py --aliases).
// The cTextureManager VIEW above stays -- it names ~71 vtable slots plus SetFrame that cRenderer does not
// -- and is reached by cast, which declares no global and costs no symbol.
// gpRenderer is NOT re-declared here: this header's `#include "Renderer.h"` (further down) already brings
// Renderer.h's own attested declaration. Declaring it at this point instead FAILED TO COMPILE -- the
// include sits BELOW, so `cRenderer` was still unknown here and the line parsed as implicit-int, then
// collided with the real declaration (C2086 redefinition). Trap 3: an "already includes X" check must
// consider the include's POSITION, not just its presence.

// cMultiFrameTexture — an animated (.IFL) texture: a frame table @+0x88 (i16) with count @+0x188 (i32);
// field4 @+4 (i16) = texture id, playback position @+0x18c, per-frame threshold table @+0x108 (i16).
struct cMultiFrameTexture : cBaseTexture {
    char           m_name[0x80];                       // +0x008  animation (.IFL) name
    short          m_frames[0x40];                     // +0x088  per-frame texture handles
    short          m_frameEnd[0x40];                   // +0x108  cumulative per-frame end times (ms)
    int            m_numFrames;                        // +0x188
    unsigned int   m_time;                             // +0x18c  playback position (ms)
    unsigned int   m_period;                           // +0x190  loop period (ms)
    int IsAnimated();                                  // 0x00403920  override: return 1 (slot 4)
    void SetAnimationFrame(int frame);                 // 0x004c04a0  override of cBaseTexture's (int) stub
    void Update();                                     // 0x004c03c0
    void Remove();                                     // 0x004c0450
    int Initialise(char *name);                        // 0x004c0070
};
typedef char _chk_cMultiFrameTexture_size[(sizeof(cMultiFrameTexture) == 0x194) ? 1 : -1];   // table stride

// cMaterialProps — a material's properties record: the 0x4c-byte prop block, the name @+0x4c
// (confirmed by cRenderer::GetMaterial/operator== strcmp'ing +0x4c), then one more dword at +0x54.
// sizeof == 0x58, ATTESTED twice by frames and bounded by a member write (packet
// docs/evidence/textures/evidence-cmaterialprops-size-2026-10-18-matsz1.md):
//   (a) 0x004be050 cRenderer::LoadMaterial(const cShadeProps&,int): `sub esp,0x58` whose SOLE frame
//       local is `lea ecx,[esp+0x28]` (== the reservation start E-0x58), used BOTH as Convert's `this`
//       (0x004be07a call 0x004c11e0) and as the &props argument (0x004be088 call 0x004c0770);
//   (b) 0x004ec2c3 `sub esp,0x78` tiles EXACTLY as 0x58 props + 0x1c cShadeProps + 0x04 temp, ZERO slack,
//       with props at [ebp-0x78];
//   (c) bound: in cMaterialProps::Convert ECX is pinned (push ecx 0x004c11e0 / pop ecx 0x004c14e8, no
//       other writer), and the highest member ref is `mov [ECX+0x54],EDX` at 0x004c14e4 -> size >= 0x58;
//       (b) closes the bound to exactly 0x58. PS2 agrees: `sw zero,0x54(a0)` at 0x00210910.
// DO NOT grow past 0x58: [this+0x58]/+0x59/+0x5a (0x004c051b/0x004c051f/0x004c05d3) are cMaterial's
// inUse/maptype/refcount, NOT props.
// DELETED CITATION (do not restore): the old justification here was `push 0x58` at 0x004a8625. That
// operand is a cFile::Read(void*,int,int) byte COUNT -- callee 0x004a2290, `ret 0xc` at 0x004a22ac proves
// three stack args -- so it attests a .MDL record length, not a sizeof.
// SetAnimName is a PC name-setter; the exact PS2 symbol is unconfirmed (the map lists only
// cMaterialProps::SetAnimName, an 8B stub), so the method name is [inferred].
struct cMaterialProps {
    cMatPropBlock props;                               // +0x00  (0x4c)
    char          name[8];                             // +0x4c
    int           field_54;                            // +0x54  SEMANTICS UNATTRIBUTED: never read in the
                                                       //        OG; cMaterial::Allocate writes
                                                       //        [dst+0x54]=0 (0x004c05cc) rather than
                                                       //        copying src+0x54, so it is NOT proven
                                                       //        to be cMaterial::animator. Size is
                                                       //        attested; the meaning is NOT.
    void SetAnimName(char *name);                          // 0x004c04e0  strcpy name -> this+0x4c [inferred]
};

// cMaterial — a renderer material record; 0x5c-byte stride in cRenderer's material array (the
// GetMaterial index scale). props@+0x00 (0x4c), name@+0x4c, animator fn-ptr@+0x54 (0 = none),
// in-use@+0x58, maptype@+0x59, refcount(short)@+0x5a.
struct cMaterial {
    cMatPropBlock props;                               // +0x00  material props (0x4c)
    char          name[8];                             // +0x4c  name buffer
    int           animator;                            // +0x54  animator callback fn-ptr (0 = none)
    unsigned char inUse;                               // +0x58
    unsigned char maptype;                             // +0x59
    short         refcount;                            // +0x5a  -> sizeof 0x5c

    // [inferred] Begin/SetLightColour use the material's fourth RGBA group.
    void SetLightColour(const sColour &colour) {
        props.m_lightR = colour.r; props.m_lightG = colour.g;
        props.m_lightB = colour.b; props.m_lightA = colour.a;
    }
    void Allocate(cMaterialProps *src, unsigned char maptype);     // 0x004c0510  (FLOOR)
    int  IsMaterialTheSame(cMaterial *other);                      // 0x004c05e0  (FLOOR)
    int  SetUpdateCallback(int fn);                                // 0x004c0670
    int  RemoveUpdateCallback(int fn);                             // 0x004c06a0
};

// One lightweight texture-bind handle in cRenderer::binds[] (8-byte record).
struct sTextureBind {
    cBaseTexture *tex;                                 // +0x00
    short         refcount;                            // +0x04
    short         maptype;                             // +0x06
};

// cRenderer — the render device / resource owner (Textures.cpp view: material array + texture-bind
// bookkeeping only; the DX8 device-state view lives in src/render). Material array base @+0x88
// (stride 0x5c); bind handles @+0x8c (stride 8); release-tracking list @+0x98; delayed-load flag @+0xb0.
#include "Renderer.h"   // cRenderer god-object spine (this TU owns the texture/material-manager slice)

#endif // LR2_TEXTURES_H
