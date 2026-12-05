// Flame Trail.cpp — cEffectFlameTrails (a cEffectRenderer particle effect owned by cEffectsManager @+0x88).
// PS2 __ct__18cEffectFlameTrailsFv (Flame Trail.cpp). PC vtables cEffectRenderer 0x532a3c, cEffectFlameTrails
// 0x532f40. Object 0x4440; 32 trail records @+0x8 (stride 0x220) each buffer-initialised via FUN_00401020.
//
// HOW LOCATED (PC): coverage worklist orphan 0x475c90; identified by matching cEffectsManager::InitialiseObject
// sub-effect offsets/sizes PC(FUN_00470ce0) <-> PS2(0x2cf650): +0x88 / new(0x4440) = cEffectFlameTrails.

#ifndef FLAMETRAIL_H
#define FLAMETRAIL_H

// A single flame-trail record (0x220 bytes); the base ctor buffer-inits each via FUN_00401020(rec,0x20,0x10,desc).
#include "Maths.h"   // Vector -- IsFlameVertical takes one BY VALUE, so a fwd-decl will not do
struct cAtomPhysics;   // pointer-only here (spine owner: MobilePhysics.h)

// sFlameTrail -- one 0x220-byte flame-trail record (PS2 type name from the StartANewTrail/UpdateFlamePoint manglings).
// Layout from DropTrail (PS2 0x35acf0: state +0x200 == 1, owner +0x214, WORD count +0x204, points at stride 0x20 from
// the record base) and StartANewTrail (mode WORD +0x206, three floats +0x208.., prev +0x218, float +0x21c).
// Member names [inferred].
struct sFlameTrailPoint {
    float  x, y, z;                     // +0x00 position (plain floats: a Vector member would give the element an
                                        //       implicit ctor and change cEffectRenderer's ctor codegen -- measured)
    float  rest[5];                     // +0x0c..+0x1f  not yet modelled
};
struct sFlameTrail {
    sFlameTrailPoint m_points[16];      // +0x000 (16 * 0x20; buffer-inited by the ctor's ArrayConstruct)
    int              m_state;           // +0x200 1 = live, 2 = closed
    short            m_count;           // +0x204 points in use
    unsigned short   m_mode;            // +0x206
    float            f208;              // +0x208
    float            f20c;              // +0x20c
    float            f210;              // +0x210
    cAtomPhysics    *m_phys;            // +0x214 owning emitter
    sFlameTrail     *m_prev;            // +0x218
    float            f21c;              // +0x21c
};
typedef char _chk_sFlameTrail_size[(sizeof(sFlameTrail) == 0x220) ? 1 : -1];

// Each 0x20-byte trail record is buffer-inited via ArrayConstruct(rec, 0x20, 0x10, TrivialElementCtor):
// 0x10 elements of 0x20 bytes, each "constructed" by the no-op POD ctor 0x00409190. (0x00409190 was
// formerly mis-declared here as `extern int gVBDesc` -- a data view of a function; corrected 2026-08-01.)
#include "ArrayConstruct.h"   // ArrayConstruct (0x00401020), TrivialElementCtor (0x00409190)

// sRenderContext — the render context/viewport hanging off cRenderer+0x7c. Render dispatches the trail batch
// through vtable slot 0; the last arg is a fold mask built from the context's +0x14/+0x1c fields.
#include "RenderContext.h"   // sRenderContext (DrawBatch slot 0 + field14/field1c) — spine value

// cRenderer — the resource-manager singleton (*(cRenderer**)0x00549dfc). Shutdown releases the flame trails'
// 8 textures + material back to it (same singleton as [[render-subsystem]] / cBonusGameManager::FreeTextures).
#include "Renderer.h"   // cRenderer spine (device @+0x7c, UnloadTexture, UnloadMaterial)
extern cRenderer *gpRenderer;                // *(cRenderer**)0x00549dfc

// sRenderPrimitive — the 0x3c-byte render primitive Initialise builds at +0x4428 (the trail geometry batch).
// Its teardown (free owned buffer + destruct two owned sub-buffers) is a shared engine helper owned elsewhere.
struct sRenderPrimitive {
    void Teardown();   // FUN_004a7cc0 (extern, owned elsewhere)
};

// cEffectRenderer — abstract render-effect base (shared vtbl 0x532a3c). Owns the flame state; its ctor installs
// the base vtable, clears field4, buffer-inits the 32 trail records, and clears the primitive pointer.
struct cEffectRenderer {
    int               field4;           // +0x04
    sFlameTrail       trails[32];       // +0x08..0x4407  (32 * 0x220)
    int               textures[8];      // +0x4408..0x4427 (8 texture handles, freed high->low by Shutdown)
    sRenderPrimitive *primitive;        // +0x4428 (built by Initialise; was field4428)
    int               material;         // +0x442c (created by Initialise; freed by Shutdown)
    int               field4430;        // +0x4430
    int               field4434;        // +0x4434
    int               field4438;        // +0x4438
    int               field443c;        // +0x443c

    __forceinline cEffectRenderer();    // installs vtbl @this+0, clears field4, inits trails[], clears primitive
    virtual void RenderDirectly(void *pView) = 0;   // pure
};

// cEffectFlameTrails — thin derived: installs its own vtable (all state init is in the base ctor).
struct cEffectFlameTrails : cEffectRenderer {
    cEffectFlameTrails();               // 0x00475c90 (PS2 __ct__18cEffectFlameTrails)
    void Render();                      // 0x004761e0 (PS2 cEffectFlameTrails::Render, vtable slot 2)
    void Shutdown();                    // 0x00475fe0 (PS2 cEffectFlameTrails::Shutdown, vtable slot 4)
    void Reset();                       // 0x00476040 (non-virtual; called by cGameManager reset, GameControl.h)
    virtual void RenderDirectly(void *pView);   // override (cEffectFlameTrails vtable slot)

    // 0x004767c0. SIGNATURE FROM THE PS2 MANGLING
    // (StartANewTrail__18cEffectFlameTrailsFR6VectorR6VectorP12cAtomPhysicsiP11sFlameTrail) -- Ghidra
    // typed the last parameter as a float. Begin a new trail in the next free slot; when `prev` is
    // given the new trail continues from that trail's last point.
    void StartANewTrail(Vector &pos, Vector &dir, cAtomPhysics *phys, int half, sFlameTrail *prev);
    // 0x00476d40 (IsFlameVertical__18cEffectFlameTrailsF6Vector) -- takes the Vector BY VALUE.
    int  IsFlameVertical(Vector d);
    // 0x00476dd0 (UpdateFlamePoint__18cEffectFlameTrailsFR6VectorP11sFlameTrail)
    void UpdateFlamePoint(Vector &dir, sFlameTrail *tr);
    // 0x004766c0 (DropTrail__18cEffectFlameTrailsFR6VectorR6VectorP12cAtomPhysicsi)
    void DropTrail(Vector &pos, Vector &dir, cAtomPhysics *phys, int half);
    // 0x00476a90 (ExtendTrail__18cEffectFlameTrailsFR6VectorR6VectoriP11sFlameTrail, named by the PS2 DropTrail call)
    void ExtendTrail(Vector &pos, Vector &dir, int half, sFlameTrail *tr);
};

#endif // FLAMETRAIL_H
