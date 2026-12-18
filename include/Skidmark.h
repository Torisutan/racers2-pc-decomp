// Skidmark.cpp — cEffectSkidmarks (tyre skid-mark trail effect, a cEffectRenderer subclass; the three
// InitialiseObject slots +0x6c/+0x70/+0x74 are type-0/1/2 instances, new 0x34-ish, shared ctor FUN_0047a2d0
// installing vtable 0x00533100). PS2 twin Skidmark.cpp / cEffectSkidmarks. See [[effects-manager-family]].
//
// Base vtable 0x00533100: slot0 Initialise 0x47a3f0, slot1 Update 0x47a8d0, slot2 Render 0x47a8e0,
// slot3 RenderDirectly 0x47a920, slot4 Shutdown 0x47a6d0.

#ifndef SKIDMARK_H
#define SKIDMARK_H

#include "Renderer.h"          // cRenderer::UnloadTexture (0x4c0ee0) / UnloadMaterial (0x4c1050)
extern void FatalError(const char *msg);        // 0x004ab2a0
extern const char g_skidmarkShutMsg[];          // 0x00547a50 ("Skidmark Effect already shut down...")
void operator delete(void *p);                  // 0x004a41b0
#include "RenderGroup.h"   // cRenderGroup spine -- ~cRenderGroup() 0x004a7cc0 (shared prim teardown)

// cEffectSkidmarks — only the fields the reconstructed leaves touch are modelled (offsets shared with PS2).
// One skidmark quad record (0x50 bytes). Its field-fill helper is a PC-only extraction: the PS2
// duplicates the whole fill inline in BOTH arms of StartSkidmark, so 0x00479f30 has no PS2 name.
// Called __thiscall on the SLOT address with the four StartSkidmark args plus the owning effect.
struct Vector;
struct cBGRA;
struct cEffectSkidmarks;
struct sSkidQuad {
    char _pad[0x44];
    int  inUse;         // +0x44  0 = free slot (StartSkidmark reuses the first free one) [name inferred]
    char _pad48[0x50 - 0x48];
    void Fill(float t, const Vector &a, const Vector &b, const cBGRA &c, cEffectSkidmarks *owner);
    void Close();       // 0x0047a200 (PS2 cWheelTrack::Close) -- clears the record
};

// cWheelTrack -- one wheel's trail-strip builder (LR2.MAP Skidmark.cpp: __ct__11cWheelTrackFv,
// CalculateDirections, GenerateStrip). Layout from the ctor (PC 0x00479e80, PS2 0x002fa650 -- 0x50 bytes
// touched: an int, a 2-Vector array (PS2 array-ctor loop), a cBGRA, three Vectors, three ints). Member
// names [inferred].
#include "Maths.h"
#include "BGRA.h"
struct cWheelTrack {
    int    m_numPoints;    // +0x00
    Vector m_points[2];    // +0x04
    cBGRA  m_colour;       // +0x1c
    Vector m_dirA;         // +0x20
    Vector m_dirB;         // +0x2c
    Vector m_dirC;         // +0x38
    int    m_44;           // +0x44
    int    m_48;           // +0x48
    int    m_4c;           // +0x4c
    cWheelTrack();         // 0x00479e80 (PS2 0x002fa650)
};

#include "EffectRenderer.h"   // cEffectRenderer (converted 08.12.2026 from a flat view)
struct cEffectSkidmarks : cEffectRenderer {
    // CORRECTED 2026-07-29: +0x04 is the QUAD BUFFER POINTER, not a count — StartSkidmark walks it as
    // `*(this+4) + i*0x50` and the old comment ("0 until Initialise allocates") was already describing a
    // pointer. IsInitialised's `!= 0` test is unchanged in meaning (a null-buffer check).
    sSkidQuad   *quads;       // +0x04  quad buffer (0 until Initialise allocates)
    int          quadCount;   // +0x08  live-quad count
    unsigned int writeIndex;  // +0x0c  ring write cursor (GetNewQuadIndex)
    int          m_ringQuads; // +0x10  quad count Reset replays (x4 vertices); GetNumRingQuads clamps the cursor by it [inferred]
    int          quadCapacity;// +0x14  max quads the buffer can hold
    unsigned int indexMask;   // +0x18  ring mask (maxQuads - 1)
    cRenderGroup *m_renderGroup; // +0x1c  the trail geometry (Shutdown destroys it as a cRenderGroup; f0/f2 counts,
                                 //        f4 material id, recs[0].flags texture id, fc vertex buffer)
    int          m_material;  // +0x20  UnloadMaterial (Shutdown)
    int          m_texture;   // +0x24  trail texture (all types)
    int          m_texture2;  // +0x28  second texture (cork-furrow only; RenderDirectly's 2nd pass)
    int          type;        // +0x2c  eTrailType (0 skid, 1 cork-furrow, 2 ice-cracks)
    int          frame;       // +0x30  per-tick counter

    int          GetNumRingQuads();            // 0x0047a810 [inferred name] quads written so far, at most m_ringQuads
    int          StartSkidmark(float t, const Vector &a, const Vector &b, const cBGRA &c);  // 0x0047a780
    // 0x0047a820 -- append to an existing trail rather than starting one. Sibling of StartSkidmark,
    // recovered alongside it. CORRECTED 16n: FOUR args, not five. Both arms of the AddSkidding tail push
    // exactly four; StartSkidmark's first is a FLOAT (the +0x0c field) where this one's is the int
    // handle, so the two differ only in that leading argument.
    // **SIGNATURE ORACLE-ATTESTED 2026-09-03** (was "[SIGNATURE FROM THE CALL SITE ONLY]"): LR2.MAP has
    // AddSkidmark__16cEffectSkidmarksFiRC6VectorRC6VectorRC5cBGRA in Skidmark.cpp -- (int, const Vector&,
    // const Vector&, const cBGRA&), exactly what the call site had implied. Row banked t270.
    void         AddSkidmark(int handle, const Vector &a, const Vector &b, const cBGRA &c); // 0x0047a820
    // 0x0047a8a0 (PS2 CloseSkidmark__16cEffectSkidmarksFRi 0x002fb330) -- end a trail; takes the handle
    // BY REFERENCE (callers push &handle).
    void         CloseSkidmark(int &handle);   // 0x0047a8a0
    void         Initialise();                 // 0x0047a3f0 (vtable slot 0) [declared-only]
    void         Shutdown();                   // 0x0047a6d0 (vtable slot 4)
    int          Update();                     // 0x0047a8d0 (PS2 cEffectSkidmarks::Update)  -- frame++; return 1
    // Slot 2, added 39v. The vtable map at the top of this header ALREADY named it; re-confirmed this tick
    // from .rdata and from the PS2 order (Update 0x2fb3c0 -> Render 0x2fb3e0 -> RenderDirectly 0x2fb430).
    void         Render();                     // 0x0047a8e0 (PS2 cEffectSkidmarks::Render 0x2fb3e0, slot 2)
    // Slot 3, the family's RenderDirectly. Takes a context it never reads, like the other four in-tree
    // RenderDirectly bodies. PS2 order Update 0x2fb3c0 -> Render 0x2fb3e0 -> RenderDirectly 0x2fb430.
    void         RenderDirectly(void *ctx);    // 0x0047a920 (slot 3)
    int          IsInitialised() const;         // 0x0047a9b0 (PS2 cEffectSkidmarks::IsInitialised const) -- quadCount!=0
    unsigned int GetNewQuadIndex();             // 0x0047a770 (PS2 cEffectSkidmarks::GetNewQuadIndex) -- ring index
    float        GetTextureAspectRatio() const; // 0x0047a990 (PS2 cEffectSkidmarks::GetTextureAspectRatio const)

    // 0x0047a2d0 (PS2 __ct__16cEffectSkidmarksF10eTrailTypeii) -- declared-only; the owning TU defines it.
    // cEffectsManager::InitialiseObject builds all three trail flavours through this one ctor.
    cEffectSkidmarks(int trailType, int maxQuads, int growth);

    void         Reset();                       // 0x0047a330 (PS2 cEffectSkidmarks::Reset)
};

// The two thin trail subclasses. Neither adds state, overrides a virtual, or has a ctor body: each
// base-constructs with its own (type, capacity, growth) triple. Their vtables (cEffectCorkFurrow 0x00532d00,
// cEffectIceCracks 0x00532cec) are slot-for-slot copies of the base one (read from .rdata 08.12.2026), i.e.
// compiler-emitted per-class vtables; the compiler's own vptr store follows the base ctor call, which is
// what cEffectsManager::InitialiseObject inlines at each site.
struct cEffectCorkFurrow : cEffectSkidmarks {
    cEffectCorkFurrow() : cEffectSkidmarks(1, 0x80, 0x10) {}
};

struct cEffectIceCracks : cEffectSkidmarks {
    cEffectIceCracks() : cEffectSkidmarks(2, 0x80, 0x10) {}
};

#endif // SKIDMARK_H
