#ifndef LR2_WATER_H
#define LR2_WATER_H

#include "Renderer.h"   // cRenderer spine + the attested singleton gpRenderer (0x00549dfc)

#include "Maths.h"    // Vector members
#include "Object.h"   // cObject spine -- the real base teardown (cObject::ShutDownObject 0x004a2fe0)

// Water.cpp — cWaterSheet object-registry factory (PS2 twin Water.cpp / cRegisterWaterSheet). cRegisterWaterSheet::MakeGameObj
// correlated to the PS2 factory by unique object size 0x3a8. Backend base.
void operator delete(void *p);   // 0x004a41b0

// ShutDownObject callees (declared-only, reloc-masked): the renderer (unload textures @+0xb0/+0xac, material @+0xa8),
// the shared render-group teardown helper (@+0xd0), and the 4 sub-objects @+0xbc..+0xc8 (each shut down via vtable slot 0).
extern cRenderer *gpRenderer;                                                             // 0x00549dfc gpRenderer
#include "RenderGroup.h"   // cRenderGroup spine -- ~cRenderGroup() 0x004a7cc0 (shared prim teardown)
struct cWaterSub  { virtual void Slot0(); };   // sub-object; vtable slot 0

struct sInitWaterSheet;
// One cell of the water-height simulation: {height, velocity}, stride 8 (cWaterSheet::m_cells).
struct sRipplePair { float h, v; };

// 03.12.2026: a real cObject subclass (size 0x3a8 = MakeGameObj). Members are the offsets the PC bodies
// below read; names [inferred] from use (the PS2 twin's InitialiseObject/Render read the same offsets).
struct cWaterSheet : cObject {
    char          _pad58[0x68 - 0x58];
    float         m_radius;          // +0x068  cull radius, also the LOD distance scale
    int           _unk6c;            // +0x06c
    float         m_totalHeight;     // +0x070  accumulated by the ripple step
    char          _pad74[0x7c - 0x74];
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
    cWaterSub    *m_buffers[4];      // +0x0bc  per-LOD buffers (vtable slot 0 = release)
    char          _padCC[0xd0 - 0xcc];
    cRenderGroup *m_renderGroup;     // +0x0d0
    char          _padD4[0x208 - 0xd4];
    Vector        m_centre;          // +0x208
    Vector        m_extent;          // +0x214  second vertex block RenderDirectly hands the renderer
    char          _pad220[0x244 - 0x220];
    float         m_damping;         // +0x244  per-step velocity decay
    char          _pad248[0x290 - 0x248];
    int           m_sorted;          // +0x290  0 = draw immediately, else queue for the sorted pass
    char          _pad294[0x2a0 - 0x294];
    float         m_depthBias;       // +0x2a0  RenderDirectly biases depth by 1 - this
    float         m_stiffness;       // +0x2a4  ripple acceleration factor
    char          _pad2a8[0x3a8 - 0x2a8];

    cWaterSheet(sInitWaterSheet &init);   // 0x4f6f70 [declared-only ctor; masked reloc]
    // 0x004f7c90 (0x7a) -- the OUTLINED per-cell ripple step. **ADDRESS-NAMED on purpose:** the PS2 twin
    // inlines this block about nine times so no oracle symbol exists, and the worklist's proposal for this
    // address (cWaterSheet::UpdateObject) was DISPROVED -- UpdateObject takes one float, this takes six
    // dword args plus `this` (`ret 0x18`). Arguments are (col, row, colLeft, colRight, rowUp, rowDown);
    // the cell index is `col + (row << shift)` with shift @+0x7c over the {h,v} pair array @+0xb8.
    void Fn4f7c90(int col, int row, int cl, int cr, int ru, int rd);   // 0x004f7c90
    void ShutDownObject();       // 0x004f75c0 (slot 7) free render group/textures/material/buffer + 4 sub-objs + base
    ~cWaterSheet();                      // 0x004f71e0 vptr = 0x005370f4 + tail-jmp ~cObject
    void *ScalarDeletingDtor(char flags); // 0x004f71c0 ??_G scalar deleting dtor (vtable slot 0)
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

#endif // LR2_WATER_H