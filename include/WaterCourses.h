#ifndef LR2_WATERCOURSES_H
#define LR2_WATERCOURSES_H

#include "Object.h"   // cObject spine -- the real base teardown (cObject::ShutDownObject 0x004a2fe0)

// Water Courses.cpp — cWaterCourse object-registry factory (PS2 twin Water Courses.cpp / cRegisterWaterCourse). cRegisterWaterCourse::MakeGameObj
// correlated to the PS2 factory by unique object size 0x4b0. Backend base.
#include "Renderer.h"       // cRenderer::UnloadTexture (0x4c0ee0) / UnloadMaterial (0x4c1050)
#include "MemorySystem.h"   // cMemorySystem::GetMemorySys / FreeMemory (0x4a3ed0 / 0x4a4150)

// A water-course grid record (0x3c bytes): +0x00 owned object (destroyed via vtable slot 0), +0x04 memory buffer.
struct sWCRecordObj { virtual void Destroy(); };   // record +0x00 object, vtable slot 0
#include "RenderGroup.h"   // cRenderGroup spine -- ~cRenderGroup() 0x004a7cc0 (shared prim teardown)

// cWaterCourseGrid — a small grid record cleared by its ctor (byte @+0x08 = 0xff sentinel, rest zeroed).
struct cWaterCourseGrid {
    sWCRecordObj  *m_object;  // +0x00  owned object, destroyed via its vtable slot 0 (ShutDownObject) [inferred]
    void          *m_buffer;  // +0x04  memory-system buffer, freed by ShutDownObject [inferred]
    unsigned char  f08;    // +0x08  (ctor sets 0xff)
    unsigned char  f09;    // +0x09
    unsigned short f0a;    // +0x0a
    char           pad0c[0x10 - 0x0c];  // +0x0c
    float          m_u;    // +0x10  scrolled UV offset, wraps at 8.0 (UpdateObject) [inferred]
    char           pad14[0x18 - 0x14];  // +0x14
    float          m_v;    // +0x18  scrolled UV offset, wraps at 8.0 (UpdateObject) [inferred]
    char           pad1c[0x34 - 0x1c];  // +0x1c..+0x33
    int            f34;    // +0x34
    int            f38;    // +0x38
    cWaterCourseGrid();    // 0x00500d20
};
typedef char _chk_cWaterCourseGrid_size[(sizeof(cWaterCourseGrid) == 0x3c) ? 1 : -1];


// The init record a cWaterCourse is built from. The ctor (0x005004e0) default-constructs it at this+0x58
// (`lea edi,[ebx+0x58]; call 0x00500290`) and then copies the argument over it with `rep movsd`,
// ecx = 0x10e dwords -> sizeof == 0x438. Only the fields the PC bodies read are named; names [inferred].
// The head is an sInitCObject: the ctor sets it to 0, "NoName" and "" and hands it to cObject::cObject.
#include "Maths.h"   // Vector (sWaterCoursePoint::pos)
// One control point of the course's centre-line curve (stride 0x14; 32 of them fill +0x1b8..+0x438).
// GetBezierPoint reads pos and width. Names [inferred].
struct sWaterCoursePoint {
    Vector pos;     // +0x00
    float  f0c;     // +0x0c  (not read by GetBezierPoint)
    float  width;   // +0x10  blended like the position
};

float Factorial(int n);   // 0x0050d860 (Bezier.cpp; no header of its own yet)

struct sInitWaterCourse : sInitCObject {
    char  pad034[0x188 - 0x34];   // +0x034..0x187 (not read by the reconstructed bodies)
    int   m_batched;              // +0x188  Render: 0 -> RenderDirectly now, else submit batch 5
    char  pad18c[0x198 - 0x18c];
    float m_scrollSpeed[2];       // +0x198  per-axis UV scroll speed, *0.001 per tick (UpdateObject)
    char  pad1a0[0x1ac - 0x1a0];
    int   m_gridDetail;           // +0x1ac  log2 of the grid resolution, less two; one lower on slow renderers
    int   m_reverse;              // +0x1b0  UpdateObject: nonzero scrolls backwards
    int   count;                  // +0x1b4  grid-record count
    sWaterCoursePoint points[32]; // +0x1b8  centre-line control points (first `count` used)
    sInitWaterCourse();           // 0x00500290 [declared-only]
};
typedef char _chk_sInitWaterCourse_size[(sizeof(sInitWaterCourse) == 0x438) ? 1 : -1];

// cWaterCourse : cObject -- the ctor calls cObject::cObject (0x004a2e20) directly and stores its own vptr
// 0x00537438; PS2 overrides InitialiseObject/ReInitialisable/Render/RenderDirectly/ShutDownObject/
// UpdateObject. Allocated 0x4b0 (cRegisterWaterCourse::MakeGameObj).
struct cWaterCourse : cObject {
    sInitWaterCourse m_init;      // +0x058  copy of the construction record (see above)
    cRenderGroup *rg490;          // +0x490  render group 2
    cRenderGroup *rg494;          // +0x494  render group 1
    cWaterCourseGrid *records;    // +0x498  grid-record array (0x3c stride)
    int   m_gridSize;             // +0x49c  grid points along one side [inferred]
    int   m_frame;                // +0x4a0  bumped once per UpdateObject [inferred]
    int   mat4a4;                 // +0x4a4  material
    int   tex4a8;                 // +0x4a8  texture
    int   tex4ac;                 // +0x4ac  texture
    cWaterCourse(sInitWaterCourse &init);   // 0x005004e0
    void ShutDownObject();        // 0x00500d40
    static void GetBezierPoint(sInitWaterCourse &init, Vector &pos, float &width, float t);   // 0x00501460 (PS2 0x00346d80)
    int  UpdateObject(float dt);  // 0x00500e60 (slot 6; PS2 0x3464d0) scroll every grid record's UV pair
    void Render();                // 0x00501230 (slot 2) submit the water batch, or defer via cObject slot 13
};
typedef char _chk_cWaterCourse_size[(sizeof(cWaterCourse) == 0x4b0) ? 1 : -1];
#include "ClassRegistration.h"   // cClassRegistration base + its ctor 0x004bd200 (declared-only)

// cRegisterWaterCourse derives from cClassRegistration: its file-scope initializer 0x00501ad0 runs the
// base ctor with the name "cWaterCourse" (@0x0054ba7c) and then overwrites the base vtable with its own
// (0x0053748c). The registry object itself is gRegisterWaterCourse @0x006f9ba8.
struct cRegisterWaterCourse : cClassRegistration {
    cRegisterWaterCourse();                           // 0x00501ad0  the file-scope initializer
    void *MakeGameObj(int version, void *initData);   // 0x501af0  new(0x4b0) + cWaterCourse ctor
};


// Registration pointer(s) the engine/game link pass calls GetVersionNum (vtable slot 2) through.
// NAMES ATTESTED: LR2.MAP .sdata pRegisterX; PC slot value read from the image = &gRegisterX.
extern cClassRegistration *pRegisterWaterCourse;   // 0x0054ba5c  (Water Courses.cpp)

// Compiler-emitted vtable(s): address claims only (reloc_target_check).
extern int cRegisterWaterCourse_vt;      // 0x0053748c -- slots NOT read

#endif // LR2_WATERCOURSES_H