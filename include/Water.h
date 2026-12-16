#ifndef LR2_WATER_H
#define LR2_WATER_H

#include "Renderer.h"   // cRenderer spine + the attested singleton gpRenderer (0x00549dfc)

#include "Maths.h"    // Vector members
#include "Object.h"   // cObject spine -- the real base teardown (cObject::ShutDownObject 0x004a2fe0)
#include "FileName.h"          // sFileName (the two texture paths of sInitWaterSheet)
#include "Textures.h"          // cMaterialProps
#include "PrimitiveBuffer.h"   // cPrimitiveBuffer (one index buffer per LOD)

// Water.cpp — cWaterSheet object-registry factory (PS2 twin Water.cpp / cRegisterWaterSheet). cRegisterWaterSheet::MakeGameObj
// correlated to the PS2 factory by unique object size 0x3a8. Backend base.
void operator delete(void *p);   // 0x004a41b0

// ShutDownObject callees (declared-only, reloc-masked): the renderer (unload textures @+0xb0/+0xac, material @+0xa8),
// the shared render-group teardown helper (@+0xd0), and the 4 sub-objects @+0xbc..+0xc8 (each shut down via vtable slot 0).
extern cRenderer *gpRenderer;                                                             // 0x00549dfc gpRenderer
#include "RenderGroup.h"   // cRenderGroup spine -- ~cRenderGroup() 0x004a7cc0 (shared prim teardown)

// The construction record; cWaterSheet keeps a copy at +0xd4. The ctor 0x004f6f70 default-constructs it there (the
// sInitCObject head with "NoName" and "", two sFileNames, the cMaterialProps defaults), then copies 0x75 dwords over
// it -> sizeof 0x1d4. Type name PS2-attested (ctor signature); field names [inferred] from use.
struct sInitWaterSheet : sInitCObject {
    sFileName      m_texture;        // +0x034
    sFileName      m_reflectTexture; // +0x0b4  "" = no reflection layer
    Vector         m_centre;         // +0x134
    Quaternion     m_orientation;    // +0x140  RenderDirectly passes it to SetWorldMatrix
    int            m_columns;        // +0x150  given as log2 - 3; the ctor replaces it with the point count
    int            m_rows;           // +0x154  likewise, plus one
    float          m_size[2];        // +0x158
    float          m_uvScale[2];     // +0x160  the ctor divides these by m_size
    int            _unk168;          // +0x168
    int            _unk16c;          // +0x16c  copied to cWaterSheet+0x80
    float          m_damping;        // +0x170  per-step velocity decay
    cMaterialProps m_materialProps;  // +0x174  m_blendMode 0 = opaque, drawn at once; else the sorted pass
    float          m_reflection;     // +0x1cc  reflection strength; RenderDirectly draws with alpha 1 - this
    float          m_stiffness;      // +0x1d0  ripple acceleration factor
    sInitWaterSheet();               // [declared-only] inlined in the cWaterSheet ctor
};
typedef char _chk_sInitWaterSheet_size[(sizeof(sInitWaterSheet) == 0x1d4) ? 1 : -1];

// One cell of the water-height simulation: {height, velocity}, stride 8 (cWaterSheet::m_cells).
struct sRipplePair { float h, v; };

// 03.12.2026: a real cObject subclass (size 0x3a8 = MakeGameObj). Members are the offsets the PC bodies
// below read; names [inferred] from use (the PS2 twin's InitialiseObject/Render read the same offsets).
struct cWaterSheet : cObject {
    char          _pad58[0x68 - 0x58];
    float         m_radius;          // +0x068  cull radius, also the LOD distance scale
    int           _unk6c;            // +0x06c
    float         m_totalHeight;     // +0x070  accumulated by the ripple step
    int           m_numCells;        // +0x074  columns * rows
    int           _unk78;            // +0x078  columns - 1
    int           m_rowShift;        // +0x07c  cell index = col + (row << shift)
    char          _pad80[0x84 - 0x80];
    int           m_lodCountA[4];    // +0x084  per-LOD primitive count (stamped as count - 2)
    int           m_lodCountB[4];    // +0x094  per-LOD vertex count
    int           m_lod;             // +0x0a4
    int           m_material;        // +0x0a8
    int           m_texture1;        // +0x0ac
    int           m_texture0;        // +0x0b0
    int           m_visible;         // +0x0b4
    sRipplePair  *m_cells;           // +0x0b8
    cPrimitiveBuffer *m_buffers[4];  // +0x0bc  per-LOD index buffers
    cVertexBuffer *m_vertexBuffer;   // +0x0cc
    cRenderGroup *m_renderGroup;     // +0x0d0
    sInitWaterSheet m_init;          // +0x0d4  copy of the construction record
    unsigned char m_reflectTable[256];   // +0x2a8  (i * i >> 8) * m_reflection

    cWaterSheet(sInitWaterSheet &init);   // 0x4f6f70 [declared-only ctor; masked reloc]
    // 0x004f7c90 (0x7a) -- the OUTLINED per-cell ripple step. **ADDRESS-NAMED on purpose:** the PS2 twin
    // inlines this block about nine times so no oracle symbol exists, and the worklist's proposal for this
    // address (cWaterSheet::UpdateObject) was DISPROVED -- UpdateObject takes one float, this takes six
    // dword args plus `this` (`ret 0x18`). Arguments are (col, row, colLeft, colRight, rowUp, rowDown);
    // the cell index is `col + (row << shift)` with shift @+0x7c over the {h,v} pair array @+0xb8.
    void Fn4f7c90(int col, int row, int cl, int cr, int ru, int rd);   // 0x004f7c90
    void InitialiseObject();     // 0x004f71f0 (slot 4; PS2 0x2c7bf0)
    void ShutDownObject();       // 0x004f75c0 (slot 7) free render group/textures/material/buffer + 4 sub-objs + base
    virtual ~cWaterSheet();              // ??_G 0x004f71c0 compiler-generated; 0x004f71e0 vptr = 0x005370f4 + tail-jmp ~cObject
    // 0x004f8050 (0x157; vtable slot 12) -- cull, pick a LOD from distance, stamp the per-LOD counts
    // into the primitive block, then draw immediately or queue for the sorted pass.
    void  Render();
    // 0x004f7d10 (0x333) -- rebuild the vertex buffer for the current LOD. [declared-only]
    void  UpdateVertexBuffer();
    // 0x004f81b0 (0x12) -- the sort key for this sheet, derived from the render device's depth
    // parameters: `(device->field1c - 1) << device->field14`. NON-VIRTUAL (absent from the class
    // vtable 0x005370f4, whose 20 slots are all accounted for) and it never touches `this`.
    int   GetZOrder();
    // 0x004f81d0 (0x8f; vtable slot 13) -- draw the sheet: hand the renderer the two vertex blocks at
    // +0x208/+0x214, submit with the mode word at +0x68, set a depth bias of `1.0f - +0x2a0`, then
    // bind the material at +0xd0.
    void  RenderDirectly(void *ctx);
};
typedef char _chk_watersheet_size[(sizeof(cWaterSheet) == 0x3a8) ? 1 : -1];
#include "ClassRegistration.h"   // cClassRegistration base + its ctor 0x004bd200 (declared-only)

// cRegisterWaterSheet derives from cClassRegistration: its file-scope initializer 0x004f8270 runs the base
// ctor with the name "cWaterSheet" (@0x0054b944) and then overwrites the base vtable with its own
// (0x00537148). The registry object itself is gRegisterWaterSheet @0x006e4eb0.
struct cRegisterWaterSheet : cClassRegistration {
    cRegisterWaterSheet();                            // 0x004f8270  the file-scope initializer
    void *MakeGameObj(int version, void *initData);   // 0x4f8290  new(0x3a8) + cWaterSheet ctor
};

// Registration pointer(s) the engine/game link pass calls GetVersionNum (vtable slot 2) through.
// NAMES ATTESTED: LR2.MAP .sdata pRegisterX; PC slot value read from the image = &gRegisterX.
extern cClassRegistration *pRegisterWaterSheet;   // 0x0054b940  (Water.cpp)

// Compiler-emitted vtable(s): address claims only (reloc_target_check).
extern int cRegisterWaterSheet_vt;      // 0x00537148 -- slots NOT read

#endif // LR2_WATER_H