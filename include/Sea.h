#ifndef LR2_SEA_H
#define LR2_SEA_H

#include "Object.h"   // cObject spine -- the real base teardown (cObject::ShutDownObject 0x004a2fe0)

// Sea.cpp — cSea object-registry factory (PS2 twin Sea.cpp / cRegisterSea). cRegisterSea::MakeGameObj
// correlated to the PS2 factory by its 0x260-byte allocation.
#include "Renderer.h"   // cRenderer::UnloadTexture (0x4c0ee0) + UnloadMaterial (0x4c1050)

#include "FileName.h"
#include "ScratchName.h"             // DAT_553888
#include "VisualizationObjects.h"    // cRGBA

// PAL cRegisterSea::MakeGameObj (0x0036c2b0) constructs each name, then copies the
// descriptor into cSea+0x58. The PC cSea constructor (0x004fdd30) copies 0x57 dwords.
// Field names are [inferred] from CreateRequiredGrids, InitialiseObject and UpdateObject.
struct sInitSea : sInitCObject {
    String24  terrainName;        // +0x34  GetcObject terrain lookup
    sFileName textureName;        // +0x4c  LoadTexture
    sFileName secondaryTexture;   // +0xcc  optional secondary map
    float     seaHeight;          // +0x14c
    float     waveAmplitude;      // +0x150
    float     outerGridWidth;     // +0x154  extent of the border cells
    cRGBA     colour;             // +0x158  converted to vertex colour during initialisation

    // Inlined into cSea::cSea 0x004fdd30: the base's temporaries, then one String24() and two sFileName().
    sInitSea() : sInitCObject(cObjectControl(0, 0, 0, 0, 0, 0, 0, 0, 0, 0), String24("NoName"), String24(DAT_553888)) {}
};
typedef char sInitSea_size_is_0x15c[(sizeof(sInitSea) == 0x15c) ? 1 : -1];

// cSeaGrid -- the sea's per-cell grid record, the array owned at cSea+0x1b4 with cSea+0x1c8 live entries.
// ORACLE: LR2.MAP lists cSeaGrid::cSeaGrid() in this TU, so the CLASS NAME is attested; the FIELDS below
// are read off cSea::RenderDirectly and nothing else, so only the three it touches are mapped.
// STRIDE 32 IS BYTE-EVIDENCE, not a guess: RenderDirectly walks the array with `add ebp,32`.
// gx/gz are SIGNED bytes -- the OG loads them with `movsx`, which is the signedness signal.
// CORRECTED 2026-09-02 (tick 175) from the cSea::RenderGrid listing: the record has NO PADDING. What
// tick 174 wrote as `pad1a` and `pad1c[4]` are five real fields, and +0..+20 are six real dwords -- the
// earlier version was not wrong about anything it claimed, it simply had only RenderDirectly's three
// fields to go on. Every type below is byte-observable:
struct cSeaGrid {
    int           field00;   // +0   dword, use NOT YET PINNED (mov eax,[ebx] / mov ecx,[ebx])  TODO
    float         f04;       // +4   FLOAT -- integer-copied to a slot, then `fadd dword ptr [ebp-100]`
    float         f08;       // +8   FLOAT -- `fld dword ptr [ebx+8]`, scaled by descriptor +16
    float         f0c;       // +12  FLOAT -- `fld dword ptr [ebx+12]`, scaled by descriptor +20
    float         f10;       // +16  FLOAT -- integer-copied, then `fld` from the slot
    float         f14;       // +20  FLOAT -- integer-copied, then `fld` from the slot
    signed char   gx;        // +24  grid X   (movsx -> SIGNED)
    signed char   gz;        // +25  grid Z   (movsx -> SIGNED)
    signed char   type;      // +26  selector (movsx): tested against 0, then compared against 2
    unsigned char flags;     // +27  bit 5 (0x20) gates RenderDirectly; bit 4 (0x10) gates RenderGrid
    unsigned char c1c;       // +28  (mov al,byte ptr [ebx+28])
    unsigned char c1d;       // +29  (mov dl,byte ptr [ebx+29], read twice)
    unsigned char c1e;       // +30  (mov dl,byte ptr [ebx+30])
    unsigned char c1f;       // +31  (mov al,byte ptr [ebx+31])
};

struct cTerrain2;

struct cSea : cObject {
    sInitSea initData;            // +0x58
    cSeaGrid *buffer;             // +0x1b4  owned cSeaGrid array (freed; RenderDirectly walks gridCount of them)
    int   m_unk1b8;               // +0x1b8  cleared by the ctor [meaning TODO]
    struct cRenderGroup *renderGroup;  // +0x1bc  render group (torn down + freed; FlushVertexBatch stamps f0/f2 and submits it)
    // +0x1c0 / +0x1c4: the sea's vertex and index buffers. CLASSES PINNED 07.12.2026 BY VTABLE SLOT USE
    // (Sea.cpp): +0x1c0 calls slot 1 Open(4 args) / 2 Close(1) / 7 SetDirectAccess / 11 GetVertexSize (the
    // +0x258 stride) / 14 GetVertexOffset(int) / 15 GetVectorOffset -- exactly cVertexBuffer's order
    // (VertexBuffer.h); +0x1c4 calls slot 1 Open(3) / 2 Close(2) / 4 SetDirectAccess and its +0x10 field
    // (indexBase) seeds the index cursor -- exactly cPrimitiveBuffer (PrimitiveBuffer.h). Names [inferred].
    struct cVertexBuffer    *vertexBuffer;  // +0x1c0
    struct cPrimitiveBuffer *indexBuffer;   // +0x1c4
    int   gridCount;              // +0x1c8  live cSeaGrid entries in buffer (RenderDirectly loop bound) [inferred]
    char  pad1cc[0x1d8 - 0x1cc];  // +0x1cc..+0x1d7 -- layout TODO
    int   material;               // +0x1d8  material handle (UnloadMaterial)
    int   tex1dc;                 // +0x1dc  texture handle
    int   tex1e0;                 // +0x1e0  texture handle
    // TABLE B APPLIED 2026-10-17 (spine-apply-legocar-csea-lay3) from
    // docs/evidence/_audit/layout-legocar-csea-lay3-2026-10-17.md. The struct previously ENDED at +0x1e4
    // (last member tex1e0), so these append without moving anything above them, and 31 dwords here is
    // exactly 0x7c bytes: 0x1e4 + 0x7c = 0x260 == sizeof(cSea). Extent is PROVEN, not assumed: the only
    // "push 0x260" in all of .text is 0x004ff880 inside cRegisterSea::MakeGameObj (row DONE, 0x25).
    // Two descriptor sub-records (A = the fixed 3x3 block, B = the detail-scaled one). Names follow the
    // packet proposal; where its name confidence was LOW the field keeps an offset name instead.
    int   descAN;        // +0x1e4 grid N for descriptor A (3, 0x004fde83) HIGH value / MED name
    int   descA_1e8;     // +0x1e8 second copy of N (0x004fde89); ROLE TODO (packet name confidence LOW)
    int   descAN2;       // +0x1ec vertex rows = N*N, hard-coded 9 here (0x004fdec9)
    int   descAnIdx;     // +0x1f0 (2N+1)(N-1) = 14 for N=3 (0x004fdf2f)
    float descAScale;    // +0x1f4 1.0f (0x004fdf0b)
    float descAdUV;      // +0x1f8 1.0f (0x004fdf39)
    int   descBN;        // +0x1fc grid N for descriptor B: 3 or 9 by the detail setting (0x004fdea3/0x004fdeb7)
    int   descB_200;     // +0x200 second copy of N (0x004fdea9/0x004fdebd); ROLE TODO (packet name confidence LOW)
    int   descBN2;       // +0x204 N*N (0x004fdf15)
    int   descBnIdx;     // +0x208 (2N+1)(N-1) (0x004fdef9)
    float descBScale;    // +0x20c 1.0f/(N-1) (0x004fdf67)
    float descBdUV;      // +0x210 1.0f/(N-1) (0x004fdf7b)
    // Live vertex/index batch accounting + the wave terms.
    int   vertexCount;   // +0x214 batch vertex count; read as a WORD (0x004fec0c) into a buffer header +2
    int   vertexCapacity;// +0x218 N*N*16 (shl at 0x004fdf45)
    int   indexCount;    // +0x21c batch index count (0x004fe608)
    int   indexCapacity; // +0x220 (2N+1)(N-1)*16 (shl at 0x004fdf27)
    float texelStep;     // +0x224 0.015625f = 1/64 (0x004fdf51)
    float f_228;         // +0x228 terrain-derived amplitude/scale, read off the +0x248 object (0x004fee64); ROLE TODO
    float wavePhase;     // +0x22c advances and wraps at 2*pi (0x004fe3bc..0x004fe3df)
    float sinAmp;        // +0x230 sin(wavePhase) * amplitude(+0x1a8) (0x004fe3eb)
    float threshold2;    // +0x234 2.0f, a compare threshold (0x004fde32 / fcomp 0x004fe8da)
    float sinPhase075;   // +0x238 sin(wavePhase)*0.075 (0x004fe401)
    float sinPhase1p015; // +0x23c sin(wavePhase+1.0f)*0.15 (0x004fe415)
    unsigned int packedColor;     // +0x240 packed colour: InitialiseObject flips RGB->BGR and forces alpha 0xFF (0x004fde47..0x004fde76)
    unsigned short *idxWriteCursor; // +0x244 index write cursor, BYTE address, steps += 2 (0x004fec20..0x004fec3a)
    cTerrain2 *terrain;  // +0x248  CreateRequiredGrids calls cTerrain2::GetGridInfo on this object
    int   isHighDetail;  // +0x24c bool: 1 in the high-detail path, 0 in the N=3 path (0x004fde7d / 0x004fdeaf)
    int   colorOffsetInVertex;    // +0x250 byte offset of colour within a vertex, computed at runtime from vcalls on +0x1c0
    int   texcoordOffsetInVertex; // +0x254 byte offset of texcoord within a vertex, same source
    int   vertexStride;  // +0x258 vertex stride, from call [2Ch] on the +0x1c0 object (0x004fe2bb)
    char *vertexWriteCursor;      // +0x25c vertex write cursor into the locked vertex buffer; re-armed by RenderDirectly
                         // 0x004fe509 and FlushVertexBatch 0x004fe6e6. Vertex FORMAT is NOT pinned (U-6).
    cSea(sInitSea *init);         // 0x004fdd30, PAL __ct__4cSeaFP8sInitSea
    virtual void InitialiseObject();       // InitialiseObject, PC 0x004fde10 / PAL 0x0036a1b0
    virtual int ReInitialisable() { return 0; }   // ReInitialisable, PC 0x00403910 (folded) / PAL 0x0036c2a0
    virtual int UpdateObject(float dt);  // cSea::UpdateObject, slot 6, PC 0x004fe3b0 / PAL 0x0036a770
    virtual void ShutDownObject();       // ShutDownObject, PC 0x004fe320 / PAL 0x0036a6e0
    // 0x004fe440 (vtable slot 12; PS2 Render__4cSeaFv 0x36a840) -- submit the sea's vertex batch, but only
    // once the resource block @+0x248 exists (the same block FlushVertexBatch reads +0x54/+0x58 through).
    virtual void Render();      // Render
    void FlushVertexBatch();      // 0x004fe600 (PS2 FlushVertexBatch__4cSeaFv 0x36aac0)
    // 0x004fe480 (vtable slot 13; PS2 RenderDirectly__4cSeaFPv 0x36A890) -- open both buffers, walk the
    // grid array and submit every cell the occlusion determiner does not reject, then close the buffers.
    void RenderDirectly(void *ctx);  // cObject currently declares slot 13 with an int argument
    // 0x004fe700 (PS2 RenderGrid__4cSeaFP8cSeaGrid 0x36AC20) -- emit one grid cell into the open batch.
    // [declared-only: called DIRECTLY (`e8 rel32`) from RenderDirectly, so it is non-virtual.]
    void RenderGrid(cSeaGrid *g);
};
typedef char cSea_size_is_0x260[(sizeof(cSea) == 0x260) ? 1 : -1];

// PC cRegisterSea vtable 0x00537304, PAL cRegisterSea::__vt 0x003a0f60.
#include "ClassRegistration.h"   // cClassRegistration + its ctor 0x004bd200 (declared-only)

struct cRegisterSea : cClassRegistration {
    cRegisterSea();                                   // 0x004ff860  the file-scope initializer
    void *MakeGameObj(int version, void *initData);   // 0x004ff880
    int GetVersionNum() { return 2; }                 // PC 0x0049a730 (folded), PAL 0x0036c5a0
    int ConvertInitDataToNewFormat(void *data, unsigned int &size, int version,
                                   unsigned int avail);   // 0x004ff8b0
};

// Registration pointer(s) the engine/game link pass calls GetVersionNum (vtable slot 2) through.
// NAMES ATTESTED: LR2.MAP .sdata pRegisterX; PC slot value read from the image = &gRegisterX.
extern cClassRegistration *pRegisterSea;   // 0x0054b9ac  (Sea.cpp)

// Compiler-emitted vtable(s): address claims only (reloc_target_check).
extern int cRegisterSea_vt;      // 0x00537304, registration vtable identity for the relocation checker

#endif // LR2_SEA_H