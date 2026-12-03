// Skin Process.cpp -- cRenderSkin, the CPU vertex-skinning pass. PS2 twin Skin Process.cpp. Backend base.

#include "SkinProcess.h"

// cFile::Read (0x004a2290, DONE, src/file/FileSupportGeneric.cpp) and the memory system's high allocator
// (cMemorySystem::GetMemoryHigh 0x004a4050 / GetMemorySys 0x004a3ed0, both DONE, src/memory/Memory.cpp)
// as the SKN0 parse uses them. TU-LOCAL views: cFile is only FORWARD-declared in SkinProcess.h, and
// GetMemorySys is called with no ecx setup so it is a free function here.
struct cSkinFileView { void Read(void *buf, int size, int count); };        // 0x004a2290
struct cSkinMemSys   { void *GetMemoryHigh(unsigned int n, char *name); };  // 0x004a4050
extern cSkinMemSys *GetMemorySys();                                        // 0x004a3ed0
extern void *operator new(unsigned int size);                              // 0x004a4190

// One entry of the per-bone lookup array at cRenderSkin+0x1c. 12 bytes: the OG allocates count*12
// (`lea eax,[eax+eax*2] / shl eax,2`) and steps the cursor by 0xc.
struct sSkinLookup {
    int   count;       // +0x00  read straight out of the file
    void *lookup;      // +0x04  "BlendVertex lookup array"
    void *positions;   // +0x08  "Vector positions", count*12 bytes
};

// cRenderSkin::cRenderSkin(cModel*, cFile&)  (OG 0x004e7f10, 0x117 = 279 bytes, terminator `c2 08 00` at
// 0x004e8024 then nine 0x90 -- SIZE VERIFIED AT THE TERMINATOR, and it is NOT the 0x180 that the distance
// to the next ROWED function suggested: an unrowed destructor sits at 0x004e8030 in between).
//
// Parse the SKN0 chunk against the model: read the vertex count, slurp the blend-vertex block, then read
// a per-bone lookup count and walk that many entries, reading each entry's own count and lookup block and
// allocating its position array.
//
// The DECLARATION ALREADY EXISTED in include/SkinProcess.h, so no header edit was needed.
//
// THE ENTRY COUNT IS A NAMED POINTER, not a cached value: the OG does `lea ebp,[ebx+10h]` ONCE and then
// re-reads `[ebp]` for both the allocation size and the loop bound, so the limit is a member read inside
// the loop condition and must not be hoisted into a local.
cRenderSkin::cRenderSkin(cModel *m, cFile &f)
{
    char *b = (char *)this;
    cSkinFileView *file = (cSkinFileView *)&f;

    *(int *)b = 0;
    *(cModel **)(b + 4) = m;
    *(int *)(b + 8) = 1;
    file->Read(b + 0xc, 4, 1);

    int nbytes;
    file->Read(&nbytes, 4, 1);
    cSkinMemSys *ms = GetMemorySys();
    void *blk = ms->GetMemoryHigh(nbytes, "blend vertices");
    *(void **)(b + 0x18) = blk;
    file->Read(blk, nbytes, 1);

    int *pcount = (int *)(b + 0x10);
    file->Read(pcount, 4, 1);
    // The MEMBER is assigned first and the cursor is taken FROM it: the OG stores the allocation's
    // return value to [ebx+1Ch] and into the cursor register BOTH straight out of EAX. Assigning the
    // cursor first instead makes the member store come from the cursor register, which is one byte the
    // same length but a different instruction.
    *(sSkinLookup **)(b + 0x1c) = (sSkinLookup *)operator new(*pcount * 12);
    sSkinLookup *e = *(sSkinLookup **)(b + 0x1c);

    for (int i = 0; i < *pcount; i++) {
        file->Read(e, 4, 1);
        file->Read(&nbytes, 4, 1);
        cSkinMemSys *ms1 = GetMemorySys();
        e->lookup = ms1->GetMemoryHigh(nbytes, "BlendVertex lookup array");
        file->Read(e->lookup, nbytes, 1);
        cSkinMemSys *ms2 = GetMemorySys();
        e->positions = ms2->GetMemoryHigh(e->count * 12, "Vector positions");
        e++;
    }
}

extern void operator delete(void *p);   // 0x004a41b0
struct cSkinMemFree { void FreeMemory(void *p); };   // 0x004a4150 cMemorySystem::FreeMemory(void*)
extern cSkinMemFree *GetMemFreeSys();                // 0x004a3ed0 cMemorySystem::GetMemorySys()

// 0x004e8030, 0x60 = 96 bytes, terminator `c3` at 0x004e808f with NO padding -- ProcessBlendVertices
// starts immediately at 0x004e8090. SIZE VERIFIED AT THE TERMINATOR.
//
// THIS ADDRESS IS cRenderSkin's REAL DESTRUCTOR (it releases exactly what the ctor above allocates, in
// reverse). It is defined under the view name include/Models.h ALREADY declares for it --
// `cModelRenderSkin::Dtor` -- rather than under a new one:
//   * REUSE, DON'T MINT. Models.h:55 has `struct cModelRenderSkin { void Dtor(); }; // 0x004e8030
//     ~cRenderSkin`, declared-only, and src/models/Models.cpp already CALLS it. Introducing a third
//     spelling for one address is exactly the alias proliferation SkinProcess.h's own header note warns
//     about.
//   * The DEFINITION belongs in THIS TU, not in Models.cpp: the address is bracketed by
//     cRenderSkin::cRenderSkin (0x004e7f10) and cRenderSkin::ProcessBlendVertices (0x004e8090), both
//     rowed here. A caller's TU is not the callee's TU.
//   * It is NOT declared as `~cRenderSkin()` because include/SkinProcess.h is not a leaf (two includers)
//     and, more importantly, adding a destructor would make cRenderSkin non-trivially-destructible for
//     src/models/Models.cpp too, which constructs one -- a semantic change to a shared type, taken for
//     nothing but a name. cRenderSkin has no vptr, so a non-virtual destructor and a plain void no-arg
//     method compile identically.
#include "Models.h"   // cModelRenderSkin -- the existing declared-only view of this address

void cModelRenderSkin::Dtor()
{
    char *b = (char *)this;
    int n = *(int *)(b + 0x10);
    sSkinLookup *arr = *(sSkinLookup **)(b + 0x1c);

    // A BACKWARD walk: the OG computes `arr + n*12 - 12` (the LAST entry) and steps down by 0xc with
    // `sub esi,0Ch / dec edi / jnz`, freeing each entry's positions block before its lookup block.
    // A GUARDED DO-WHILE, not a `for`: the OG spends exactly ONE conditional test (`test eax,eax / jle`)
    // and then falls straight into a `dec edi / jnz` loop. Written as `if (0 < n) for (i = n; i != 0; i--)`
    // VC6 emits the guard AND a separate loop-entry `jz`, one branch too many.
    // The last-entry pointer is computed BEFORE the guard: the OG's two `lea`s sit between the `test` and
    // the `jle`, so the address arithmetic is unconditional and only the loop is guarded.
    sSkinLookup *e = arr + n - 1;
    if (0 < n) {
        int i = n;
        do {
            // Receiver hoisted at every site -- the OG calls GetMemorySys() BEFORE loading the pointer
            // it is about to free.
            cSkinMemFree *m1 = GetMemFreeSys();
            m1->FreeMemory(e->positions);
            cSkinMemFree *m2 = GetMemFreeSys();
            m2->FreeMemory(e->lookup);
            e--;
        } while (--i != 0);
    }

    operator delete(*(sSkinLookup **)(b + 0x1c));
    cSkinMemFree *m3 = GetMemFreeSys();
    m3->FreeMemory(*(void **)(b + 0x18));
}

// cRenderSkin::ProcessBlendVertices()  (OG 0x004e8090, 0x21f; PS2 ProcessBlendVertices__11cRenderSkinFv
// 0x227de0) -- re-blend every skinned vertex into its object-space position, once per pose change.
//
// Two passes over a 3072-byte stack frame:
//   1. Decompose the skeleton into a flat pair of arrays -- each bone's quaternion converted to a 3x3
//      Matrix (via Matrix::operator=(const Quaternion&) 0x004a4d30) and its translation copied out. 64
//      bones max, which is where 64*0x24 + 64*0xc = 0xc00 of frame comes from.
//   2. For each vertex, transform influence 0 by its bone and, when the vertex has more than one
//      influence, scale that by the influence's 8.8 fixed-point weight and accumulate the rest.
//
// The single-influence case deliberately skips the weight multiply entirely rather than multiplying by a
// stored 1.0 -- the OG branches on `1 < count`, so a one-bone vertex costs three multiply-adds and no
// scaling at all.
void cRenderSkin::ProcessBlendVertices()
{
    if (dirty != 0) {
        dirty = 0;

        Vector trans[64];
        Matrix rots[64];

        // The bone walk is biased to &bone->pos (+0x3c) and reaches the quaternion at -0x10, which is what
        // the OG does: the translation is the field driving the loop, the rotation is the side effect.
        sSkinBone *b = skel->bones;
        Vector *t = trans;
        Matrix *r = rots;
        for (int n = skel->boneCount; 0 < n; n--) {
            *r = b->rot;
            r++;
            t->x = b->pos.x;
            t->y = b->pos.y;
            t->z = b->pos.z;
            b++;
            t++;
        }

        // x/y/z/w are declared ONCE here and reused by both the outer transform and the accumulation loop.
        // That is not a stylistic choice: the OG reserves 3100 bytes of frame against 3072 of array, i.e.
        // 28 bytes = SEVEN float slots (ox, oy, oz, x, y, z, w). Re-reading v->inf[k].pos.* inline instead
        // spills only three and leaves the frame 16 bytes short.
        sBlendVertex *v = verts;
        for (int i = vertexCount; 0 < i; i--) {
            int   k  = v->inf[0].bone;
            float ox = rots[k].m[0] * v->inf[0].pos.x + rots[k].m[1] * v->inf[0].pos.y
                     + rots[k].m[2] * v->inf[0].pos.z + trans[k].x;
            float oy = rots[k].m[3] * v->inf[0].pos.x + rots[k].m[4] * v->inf[0].pos.y
                     + rots[k].m[5] * v->inf[0].pos.z + trans[k].y;
            float oz = rots[k].m[6] * v->inf[0].pos.x + rots[k].m[7] * v->inf[0].pos.y
                     + rots[k].m[8] * v->inf[0].pos.z + trans[k].z;

            if (1 < v->count) {
                int c = v->count;
                float w = (float)v->inf[0].weight * 0.00390625f;
                ox = ox * w;
                oy = oy * w;
                oz = oz * w;
                sBlendInfluence *p = v->inf;
                while (c = c - 1, 0 < c) {
                    int j = p[1].bone;
                    float u = (float)p[1].weight * 0.00390625f;
                    ox = (rots[j].m[0] * p[1].pos.x + rots[j].m[1] * p[1].pos.y
                        + rots[j].m[2] * p[1].pos.z + trans[j].x) * u + ox;
                    oy = (rots[j].m[3] * p[1].pos.x + rots[j].m[4] * p[1].pos.y
                        + rots[j].m[5] * p[1].pos.z + trans[j].y) * u + oy;
                    oz = (rots[j].m[6] * p[1].pos.x + rots[j].m[7] * p[1].pos.y
                        + rots[j].m[8] * p[1].pos.z + trans[j].z) * u + oz;
                    p++;
                }
            }

            v->out.x = ox;
            v->out.y = oy;
            v->out.z = oz;
            v++;
        }
    }
}
