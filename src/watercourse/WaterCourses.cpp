// Water Courses.cpp — cWaterCourse object-registry factory. PS2 twin Water Courses.cpp. Backend base.

#include "WaterCourses.h"

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

extern void  operator delete(void *p);   // 0x004a41b0
extern cRenderer *gpRenderer;             // *(cRenderer**)0x00549dfc
#include "Object.h"   // cObject::objSlot13(int) -- vtable slot 13 at +0x34

// cWaterCourse::Render()  (OG 0x00501230, 0x3e = 30 insns, no padding -- pc_size CONFIRMED by byte
// accounting; vtable slot 2). Owner "Water Courses.cpp", read from the row rather than assumed.
//
// A THIRD render variant, neither the GetZOrder template nor the IsVisible-gated one:
//  (1) THE DEPTH KEY IS COMPUTED FROM THE DEVICE, not from GetZOrder:
//      `(dev->field1c - 2) << dev->field14`. RenderContext.h already labels field14 "(shift count)",
//      which is exactly the `shl ebx,cl` here -- the key is the back of the depth range.
//  (2) THE SHORT ARM IS THE FALL-THROUGH. `jnz` skips to the batch code, so the OG lays the
//      slot-13 deferral FIRST. Written `if (field == 0) { short } else { long }` (the 28l lever).
//  (3) TWO DISTINCT EPILOGUES BY DESIGN: `push ebx / push edi` sit AFTER the branch -- a
//      SHRINK-WRAPPED prologue -- so the short arm ends `pop esi / ret` while the batch arm ends
//      `pop edi / pop ebx / pop esi / ret`. That falls out of putting all the register-hungry work
//      in one arm; it is not something to force. (28m's checklist: read the `pop` counts first.)
//  (4) gpRenderer and its device are each read ONCE here, so the device IS a named local -- the
//      opposite of the plain template, where the named local exists to stop a hoist.
void cWaterCourse::Render()
{
    if (*(int *)((char *)this + 0x1e0) == 0) {
        ((cObject *)this)->objSlot13(0);
    } else {
        sRenderContext *dev = gpRenderer->device;
        dev->DrawBatch(5, 0, this, (dev->field1c - 2) << dev->field14);
    }
}

// cWaterCourse::ShutDownObject()  (OG 0x00500d40, 0x115; PS2 0x346370, vtable slot 7) -- destroy each grid
// record (its +0x00 object via vtable slot 0, and free its +0x04 buffer through the memory system), tear down
// + free the two render groups (+0x494/+0x490), unload the two textures + material (+0x4ac..+0x4a4), free the
// record array (+0x498), then run the cObject base teardown.
void cWaterCourse::ShutDownObject()
{
    if (records != 0) {
        int n = count;
        if (n >= 1) {
            char *rec = records + (n - 1) * 0x3c;
            do {
                sWCRecordObj *o = *(sWCRecordObj **)rec;
                if (o != 0)
                    o->Destroy();
                if (*(void **)(rec + 4) != 0) {
                    cMemorySystem *ms = cMemorySystem::GetMemorySys();
                    ms->FreeMemory(*(void **)(rec + 4));
                    *(void **)(rec + 4) = 0;
                }
                rec -= 0x3c;
            } while (--n);
        }
    }
    if (rg494 != 0) {
        *(int *)((char *)rg494 + 0xc) = 0;
        void *r = rg494;
        if (r != 0) {
            ((cRenderGroup *)r)->~cRenderGroup();
            operator delete(r);
        }
        rg494 = 0;
    }
    void *rg = rg490;
    if (rg != 0) {
        ((cRenderGroup *)rg)->~cRenderGroup();
        operator delete(rg);
        rg490 = 0;
    }
    gpRenderer->UnloadTexture(tex4ac, 1);
    gpRenderer->UnloadTexture(tex4a8, 1);
    gpRenderer->UnloadMaterial(mat4a4);
    void *recArr = records;
    if (recArr != 0) {
        operator delete(recArr);
        records = 0;
    }
    ((cObject *)this)->cObject::ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
}

// cWaterCourse::UpdateObject(float)  (OG 0x00500e60, 0xce; PS2 0x003464d0, vtable slot 6) -- tick the water:
// bump the frame counter, then scroll each grid record's UV pair by the per-axis speed, wrapping at 8.0.
//
// SHAPES PINNED FROM THE OG (--dump-og), ALL LOAD-BEARING:
//  (1) A BYTE OFFSET AND A SEPARATE COUNTER, BOTH LIVE (the 27j/28a shape in its offset form): the OG keeps
//      `esi` as the index and `edi` as a byte offset advanced by `add edi,60`, then rebuilds the record
//      pointer each pass with `mov edx,edi / add edx,eax`. A `records[i * 0x3c]` subscript would fold both
//      into one indexed mode and lose the offset register.
//  (2) BOTH `count` AND `records` ARE RE-READ INSIDE THE LOOP (26a/26j/28a): `mov eax,[ecx+1176]` at the
//      loop TOP and `mov eax,[ecx+524]` at the BOTTOM. Neither may be hoisted into a local.
//  (3) `fsubr`, NOT `fsub`, IN THE ELSE ARM -- the OG computes `member - (speed * K)`, i.e. the accumulated
//      product is the SECOND operand. Writing `rec.u = rec.u - speed * 0.001f` gets the reverse form;
//      writing `-=` on the product does not.
//  (4) THE TWO ARMS SHARE THEIR FINAL STORE. The add arm ends `fadd [edx+24]` then JUMPS to the else arm's
//      `fstp [edx+24]` -- MSVC merged the second store while leaving the FIRST one duplicated per arm.
//      That falls out of writing both arms plainly; do not try to hand-merge or hand-duplicate it.
//  (5) `edi` IS SHRINK-WRAPPED -- pushed AFTER the `count <= 0` guard, so the early-out tail pops only esi.
//      Two `xor eax,eax / ... / ret 4` tails (24r/24y/25e; the inverse of 28b's case).
//  (6) THE WRAP IS `if (v >= 8.0f) v -= 8.0f;` -- the OG tests C0 (`test ah,1`, strict `<`) and SKIPS when
//      set, i.e. it subtracts on the >= side (27q's decode).
//  (7) `dt` IS DEAD -- never read, only balanced by `ret 4` (28a, 28c).
//
// Constants read from the image, not invented: 0.001f @0x00530658 (the speed scale) and 8.0f @0x00530478
// (the UV wrap point). Both are .rdata literals, so folding is not a concern here.
int cWaterCourse::UpdateObject(float dt)
{
    ++*(int *)((char *)this + 0x4a0);

    for (int i = 0, off = 0; i < count; ++i, off += 0x3c) {
        char *rec = records + off;

        if (*(int *)((char *)this + 0x208) == 0) {
            *(float *)(rec + 0x10) = *(float *)((char *)this + 0x1f0) * 0.001f + *(float *)(rec + 0x10);
            *(float *)(rec + 0x18) = *(float *)((char *)this + 0x1f4) * 0.001f + *(float *)(rec + 0x18);
        } else {
            *(float *)(rec + 0x10) = *(float *)(rec + 0x10) - *(float *)((char *)this + 0x1f0) * 0.001f;
            *(float *)(rec + 0x18) = *(float *)(rec + 0x18) - *(float *)((char *)this + 0x1f4) * 0.001f;
        }

        if (*(float *)(rec + 0x10) >= 8.0f)
            *(float *)(rec + 0x10) -= 8.0f;
        if (*(float *)(rec + 0x18) >= 8.0f)
            *(float *)(rec + 0x18) -= 8.0f;

        *(int *)(rec + 0x38) = 0;
    }
    return 0;
}

// cRegisterWaterCourse::MakeGameObj(int, void*)  (OG 0x501af0, 0x25 bytes) — allocate a cWaterCourse (0x4b0) and construct it from
// the init data; null on allocation failure. Correlated to PS2 cRegisterWaterCourse::MakeGameObj by unique object size 0x4b0.
void *cRegisterWaterCourse::MakeGameObj(int version, void *initData)
{
    cWaterCourse *obj = (cWaterCourse *)::operator new(0x4b0);
    if (obj != 0)
        return new (obj) cWaterCourse(*(sInitWaterCourse *)initData);
    return 0;
}

// cWaterCourseGrid::cWaterCourseGrid()  (OG 0x00500d20, 0x1b; PS2 __ct__16cWaterCourseGridFv 0x346340) —
// zero the grid record, seeding the +0x08 sentinel byte to 0xff.
cWaterCourseGrid::cWaterCourseGrid()
{
    f00 = 0;
    f04 = 0;
    f08 = 0xff;
    f09 = 0;
    f0a = 0;
    f34 = 0;
    f38 = 0;
}

// cRegisterWaterCourse::cRegisterWaterCourse()  (OG 0x00501ad0, 0x1a bytes; `ret` at 0x00501ae9, then SIX
// `90` before cRegisterWaterCourse::MakeGameObj at 0x00501af0 -- the +0x20 spacing.)
// ORACLE: LR2.MAP 8028 places gRegisterWaterCourse in `Water Courses.cpp`, this TU; the .bss line at
// 24126 gives the object 0x1c bytes, exactly sizeof(cClassRegistration).
//
// The fifteenth instance of the 0x1a registration idiom, and the SIXTH in the absolute-addressing
// encoding: `b9 <imm32>` receiver (5B) + `c7 05 <abs32> <imm32>` store (10B). 5+5+5+10+1 == 0x1a.
// The call displacement is NEGATIVE (0x00501adf - 0x448df == 0x004bd200), as in cRegisterWaterSheet --
// so a backward call is not a one-off, just a consequence of where the TU lands relative to 0x004bd200.
//
// The pushed literal is at 0x0054ba7c and READS "cWaterCourse".
// **The match cannot confirm the string: the push operand is a masked reloc.**
//
// Corroboration independent of the codegen: MakeGameObj at +0x20 opens `push 0x4b0` (imm32 form; 0x4b0 is
// far outside the sign-extended `6a imm8` range), the cWaterCourse object size the already-byte-matched
// factory 0x00501af0 records.
extern int cRegisterWaterCourse_vt;      // 0x0053748c -- slots NOT read

inline cRegisterWaterCourse::cRegisterWaterCourse()
    : cClassRegistration((char *)"cWaterCourse")
{
}

cRegisterWaterCourse gRegisterWaterCourse;    // 0x006f9ba8