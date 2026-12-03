#ifndef LR2_WATERCOURSES_H
#define LR2_WATERCOURSES_H

#include "Object.h"   // cObject spine -- the real base teardown (cObject::ShutDownObject 0x004a2fe0)

// Water Courses.cpp — cWaterCourse object-registry factory (PS2 twin Water Courses.cpp / cRegisterWaterCourse). cRegisterWaterCourse::MakeGameObj
// correlated to the PS2 factory by unique object size 0x4b0. Backend base.
#include "Renderer.h"       // cRenderer::UnloadTexture (0x4c0ee0) / UnloadMaterial (0x4c1050)
#include "MemorySystem.h"   // cMemorySystem::GetMemorySys / FreeMemory (0x4a3ed0 / 0x4a4150)

struct sInitWaterCourse;
// A water-course grid record (0x3c bytes): +0x00 owned object (destroyed via vtable slot 0), +0x04 memory buffer.
struct sWCRecordObj { virtual void Destroy(); };   // record +0x00 object, vtable slot 0
#include "RenderGroup.h"   // cRenderGroup spine -- ~cRenderGroup() 0x004a7cc0 (shared prim teardown)

struct cWaterCourse {
    char  pad00[0x20c];
    int   count;                  // +0x20c  grid-record count
    char  pad210[0x490 - 0x210];
    void *rg490;                  // +0x490  render group 2
    void *rg494;                  // +0x494  render group 1
    char *records;                // +0x498  grid-record array (0x3c stride)
    char  pad49c[0x4a4 - 0x49c];
    int   mat4a4;                 // +0x4a4  material
    int   tex4a8;                 // +0x4a8  texture
    int   tex4ac;                 // +0x4ac  texture
    cWaterCourse(sInitWaterCourse &init);   // 0x5004e0 [declared-only ctor; masked reloc]
    void ShutDownObject();        // 0x00500d40
    int  UpdateObject(float dt);  // 0x00500e60 (slot 6; PS2 0x3464d0) scroll every grid record's UV pair
    void Render();                // 0x00501230 (slot 2) submit the water batch, or defer via cObject slot 13
};
#include "ClassRegistration.h"   // cClassRegistration base + its ctor 0x004bd200 (declared-only)

// cRegisterWaterCourse derives from cClassRegistration: its file-scope initializer 0x00501ad0 runs the
// base ctor with the name "cWaterCourse" (@0x0054ba7c) and then overwrites the base vtable with its own
// (0x0053748c). The registry object itself is gRegisterWaterCourse @0x006f9ba8.
struct cRegisterWaterCourse : cClassRegistration {
    cRegisterWaterCourse();                           // 0x00501ad0  the file-scope initializer
    void *MakeGameObj(int version, void *initData);   // 0x501af0  new(0x4b0) + cWaterCourse ctor
};

// cWaterCourseGrid — a small grid record cleared by its ctor (byte @+0x08 = 0xff sentinel, rest zeroed).
struct cWaterCourseGrid {
    int            f00;    // +0x00
    int            f04;    // +0x04
    unsigned char  f08;    // +0x08  (ctor sets 0xff)
    unsigned char  f09;    // +0x09
    unsigned short f0a;    // +0x0a
    char           pad0c[0x34 - 0x0c];  // +0x0c..+0x33
    int            f34;    // +0x34
    int            f38;    // +0x38
    cWaterCourseGrid();    // 0x00500d20
};

#endif // LR2_WATERCOURSES_H