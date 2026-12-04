// Visualization Objects.cpp -- the debug/editor visualisation primitives.
//
// TU NAMED BY THE ORACLE, not inferred: LR2.MAP records `vizSetColour__FRC5cRGBA (func,global) found in
// Visualization Objects.cpp` and `vizAddCylinder__FRC6VectorRC6Vectorff` likewise. The `__F` mangling
// carries no class, so every entry here is a FREE __cdecl function -- see include/VisualizationObjects.h,
// which is already the canonical spine header for them (written for AISystem.cpp's editor visualisers).
//
// Callers live in src/ai/AISystem.cpp (cAIQuad / cKillSphere / cKillBox editor visualisers); this file is
// the definition side.
//
// **CORRECTED 2026-08-20:** this header used to say 0x004e86b0 was "the first function in this TU". It is
// not -- listing the image's function table over 0x004e8400..0x004e8e00 and then WALKING THE BYTES found
// 0x004e85a0, 0x004e8660 and 0x004e8690 below it, none of which Ghidra's own function table reported.

#include <string.h>
#include "VisualizationObjects.h"
#include "Maths.h"   // canonical Vector (x,y,z + the (X,Y,Z) ctor) -- promoted spine, not a local view
#include "Application.h"  // cApplication::GetApp() @0x0049a760 -- the canonical static getter

#include "Models.h"
#include "RenderGroup.h"
#include "VisualizationObjectsInternal.h"

extern cModel *pvizModel; // 0x006844d4, PAL pvizModel at 0x003a2820
extern cRGBA vizColour;   // 0x006844c4
extern int vizOutline;    // 0x006844c8

// The older orientation initializer below still uses this local matrix view.
struct cVizOri24 {
    char raw[0x24];
    void M_4a5290(const Vector &up, const Vector &dir);   // 0x004a5290 (thiscall, callee-cleans)
};

// The saved transform is still initialized through the recovered runtime initializer below.
// Its three members are the position, orientation and scale copied by vizSetToDefault.
struct cVizBlk3c {
    Vector pos;
    Matrix ori;
    Vector scale;
    void M_502b30(const Vector *pos, const cVizOri24 *ori, const Vector *scale);
};


extern vzPhysics vizPhysics;    // 0x00684400  live block
extern cVizBlk3c vizDefaultPhysics;    // 0x00684440  saved block
extern Vector    vizCameraPos;    // 0x00684480  live vector
extern Vector    vizDefaultCameraPos;    // 0x006843f0  saved vector
extern cRGBA     vizDefaultColour; // 0x006844a4  saved colour
extern int       vizDefaultOutline;// 0x006844d8  saved outline flag
extern int       vizCulling;   // 0x006844cc  live mode word
extern int       vizDefaultCulling;   // 0x006844dc  saved mode word

// memset as an MSVC intrinsic (no CRT call emitted) -- same idiom as src/file/FileSupportGeneric.cpp's pragma.
// MOVED HERE 2026-08-20 with cVizOri24, for the same reason: the first body in the file needs it.
extern "C" void *memset(void *dst, int c, unsigned int n);
#pragma intrinsic(memset)

// **`fmemset` IS ORACLE-ATTESTED IN THIS COMPILAND** -- LR2.MAP lists it as a real PS2 function (0x90
// bytes) in Visualization Objects.cpp. On PC it has no standalone address, so it was INLINED into every
// caller; declaring it here is what lets that inlining be reproduced rather than guessed at.
//
// **THIS IS THE 33w EXPERIMENT.** Three bodies in this TU (0x004e85a0 here, vizAddSphere 0x004e8a80 and
// vizAddMesh 0x004e8900) zero a 0x24 block with VC6's GENERIC memset expansion -- fill value and
// destination round-tripped through frame slots, the byte splatted across a dword, `shr ecx,2`/`jecxz`/
// `rep stosd`, `and ecx,3`/`jz`/`rep stosb`. A bare `memset(p, 0, 0x24)` gives the CONSTANT expansion
// (three instructions) instead. **The size argument is the tell: the OG loads `mov edx,0x24` -- an
// immediate -- and then STILL computes `shr ecx,2` and `and ecx,3` from it at runtime. A constant size
// would have been folded to `mov ecx,9`. So the expansion was generated where the size was NOT a
// constant, i.e. inside a real function, and the constant arrived afterwards by inlining.**
// **IT IS INLINE ASSEMBLY, AND THE FRAME PROVES IT BEFORE THE FILL LOOP DOES.** The OG builds a `push
// ebp` frame and tears it down with `mov esp,ebp` / `pop ebp`. VC6 at /O2 addresses locals off ESP and
// emits no frame pointer unless something forces one -- and the thing that forces one, together with
// materialising C locals into addressable stack slots so the assembler can name them, is an `__asm`
// block. That is why every pure-C attempt failed: a named `int fill`, an inlined wrapper and a bare
// `memset` all constant-fold, and none of them produce a frame pointer.
//
// A macro, not a function: MSVC will not inline a function containing `__asm`, and the OG has no call.
#define FMEMSET(P, C, N)                    \
    __asm { mov  edx, N            }        \
    __asm { mov  ecx, C            }        \
    __asm { and  ecx, 0ffh         }        \
    __asm { mov  eax, ecx          }        \
    __asm { shl  ecx, 8            }        \
    __asm { or   eax, ecx          }        \
    __asm { shl  ecx, 8            }        \
    __asm { or   eax, ecx          }        \
    __asm { shl  ecx, 8            }        \
    __asm { or   eax, ecx          }        \
    __asm { mov  ecx, edx          }        \
    __asm { mov  edi, P            }        \
    __asm { shr  ecx, 2            }        \
    __asm { jecxz fms_tail         }        \
    __asm { rep  stosd             }        \
    __asm { fms_tail:              }        \
    __asm { mov  ecx, edx          }        \
    __asm { and  ecx, 3            }        \
    __asm { jz   fms_done          }        \
    __asm { rep  stosb             }        \
    __asm { fms_done:              }

// vizEntry_004e85a0  (OG 0x004e85a0, 0xa2 bytes, ends 0x004e8642 then FOURTEEN `90`)
// **THE LOWEST-ADDRESSED BODY IN THIS COMPILAND**, and another one Ghidra's function table does not
// report -- found by walking the bytes. Nullary, `push ebp` frame, bare `ret` = __cdecl.
//
// **ADDRESS-NAMED, NO ORACLE NAME CLAIMED.** The low end of this TU is NOT aligned to the LR2.MAP census
// (34b and 34c both established that), so guessing `vizReset()` here would be inference dressed as
// evidence.
//
// Pushes an IDENTITY transform at the origin, with unit scale, into the object at 0x00684440:
//   - a 0x24 block zeroed then 1.0f at +0x00, +0x10, +0x20 -- the DIAGONAL, so a 3x3 identity (33g/33h),
//     the same shape and the same size as vizAddSphere's, so cVizOri24 is reused rather than re-invented;
//   - `{0, 0, 0}` at [ebp-0x20] -- the position;
//   - `{1, 1, 1}` at [ebp-0x14] -- three consecutive 1.0f, a unit SCALE vector (33w).
//
// **THE ARGUMENT ORDER IS THE PUSH ORDER, NOT THE LOAD ORDER (32z).** `lea` fills ecx, edx, eax with
// &scale, &ori and &pos, but they are pushed ecx, edx, eax -- so the LAST push, &pos, is argument 0.
//
// **LOCAL DECLARATION ORDER IS LOAD-BEARING HERE (33f).** VC6 puts the first-declared local closest to
// ebp, and the frame reads -0x14 scale, -0x20 pos, -0x44 ori, with the two inlined `fmemset` parameter
// slots above them all at -0x04 and -0x08. Declaring scale, then pos, then ori reproduces exactly that.
void vizEntry_004e85a0()
{
    Vector scale(1.0f, 1.0f, 1.0f);
    cVizOri24 ori;
    // DECLARED in one order and ASSIGNED in the other, deliberately: the DECLARATION order fixes the
    // slots (p at [ebp-0x04], c at [ebp-0x08]) and the ASSIGNMENT order fixes the store order, and the OG
    // stores the zero first. Both are `__asm` operands, so neither can stay in a register -- which is
    // exactly why the constant zero survives all the way to memory instead of folding away.
    void *p;
    int c;
    c = 0;
    p = &ori;
    FMEMSET(p, c, 24h)
    // The diagonal is written BACKWARDS -- +0x20, +0x10, +0x00. In this function source order has driven
    // emission order at every step, so this is written the way the OG emits it rather than naturally.
    ((float *)&ori)[8] = 1.0f;
    ((float *)&ori)[4] = 1.0f;
    ((float *)&ori)[0] = 1.0f;
    Vector pos(0.0f, 0.0f, 0.0f);   // DECLARED LAST ON PURPOSE: its three zero stores belong AFTER the
                                    // diagonal, and VC6 emits a ctor's stores where the ctor is written
    vizDefaultPhysics.M_502b30(&pos, &ori, &scale);
}

// vizResetColour_004e8660  (OG 0x004e8660, 0x19 bytes, ends 0x004e8679 then SEVEN `90`)
// Reset the saved colour to opaque mid-grey. Six instructions; `ret` with NO stack cleanup and no `this`
// = nullary __cdecl, like the rest of this compiland.
//
// **ALSO ABSENT FROM GHIDRA'S FUNCTION TABLE** and reached through a 5-byte `e9` incremental-link
// TRAMPOLINE at 0x004e8650, which is not part of the body.
//
// **THE TARGET IS `vizDefaultColour` @0x006844a4, NOT `vizColour` @0x006844c4** -- two different RGBA
// objects 0x20 apart. A wrong global is a reloc operand that the byte layer only LENGTH-verifies, so the
// matcher would have stayed green on the wrong one; the address was checked against the listing first.
//
// **THE ALPHA IS STORED FIRST, THEN r/g/b SHARE ONE `mov al,0x80`.** That is the same value-CSE 34b had to
// defeat for a float zero -- here the OG *does* reuse the register, so plain `unsigned char` assignment is
// the right spelling. Source order follows the OG: `.a` then `.r`, `.g`, `.b`.
void vizResetColour_004e8660()
{
    vizDefaultColour.a = 0xff;
    vizDefaultColour.r = 0x80;
    vizDefaultColour.g = 0x80;
    vizDefaultColour.b = 0x80;
}

// vizClearSavedVec_004e8690  (OG 0x004e8690, 0x1f bytes, ends 0x004e86af then ONE `90`)
// Zero the saved vector. Three constant dword stores and a `ret` with NO stack cleanup = nullary __cdecl.
//
// **FOUND BY WALKING THE BYTES, NOT BY THE FUNCTION TABLE**: Ghidra's `functions list` does not report this
// address at all. It is reached through a 5-byte `e9` INCREMENTAL-LINK TRAMPOLINE at 0x004e8680, which is
// NOT part of the body -- the function starts at 0x004e8690.
//
// ADDRESS-NAMED, NOT ORACLE-NAMED. The LR2.MAP census for this compiland lists `vizReset()` and
// `vizSetToDefault(int)` in this region, but the low end of the TU is NOT aligned: three previously unknown
// bodies changed the count, and 0x004e85a0's PC:PS2 ratio against `vizReset()` is 1.27 -- outside every
// observed band (0.47-0.83). So no oracle name is claimed here.
void vizClearSavedVec_004e8690()
{
    vizDefaultCameraPos.x = 0.0f;
    vizDefaultCameraPos.y = 0.0f;
    vizDefaultCameraPos.z = 0.0f;
}

// vizActive_004e86b0  (OG 0x004e86b0, 0xe bytes, ends 0x004e86be then TWO `90`)
// The shared gate every viz entry point opens with. ADDRESS-NAMED, NOT ORACLE-NAMED: LR2.MAP lists the
// viz entry points but NOT this helper, so no name is being claimed for it.
//
// LOWEST ADDRESS IN THE TU, SO IT IS DEFINED FIRST -- under /Gy- the compiland is emitted in source
// order (32x).
//
// `xor eax,eax` / `test ecx,ecx` / `setnz al` is the canonical `!= 0` widening, and the global is read
// into ecx FIRST rather than compared in place -- which is what `pvizModel != 0` emits for an extern
// pointer, not what `!!pvizModel` or a cast would give.
//
// **auto_inline(off) IS LOAD-BEARING**: at /O2 MSVC would inline a five-instruction leaf into every
// caller, and the OG emits a real `e8` CALL from all ten call sites (0x4e86c0, 0x4e86f0, 0x4e8726,
// 0x4e8830, 0x4e8890, 0x4e89e3, 0x4e8a86, 0x4e8b40, 0x4e8b60, 0x4e8b80). Inlining it here would have
// silently broken the two already-banked siblings below.
#pragma auto_inline(off)
int vizActive_004e86b0()
{
    return pvizModel != 0;
}
#pragma auto_inline(on)

extern vzVertexPack vizVertexPack;      // 0x00684490, PAL 0x003d04a0
extern vzTrianglePack vizTrianglePack; // 0x006844b0, PAL 0x003d04c0

// The PAL map names these wrappers. Its vizAddMesh(Vector*,unsigned short*,int,int)
// inlines both, passing strides of 12 and 6 followed by two zero resets.
void vizSetVertexPack(Vector *vertices, int count, int strideBytes)
{
    if (vizActive_004e86b0())
        vizVertexPack.Reset(count, vertices, strideBytes);
}

void vizSetTrianglePack(unsigned short *indices, int count, int strideBytes)
{
    if (vizActive_004e86b0())
        vizTrianglePack.Reset(count, indices, strideBytes);
}

// [inferred] LOCAL vtable view of cApplication: slot at BYTE OFFSET 0x88 (34), ONE char* argument, CLEANS
// ITS OWN argument (the next instruction is a bare `pop edi`, no `add esp`). Same shape as the spine
// header's pinned-slot view (see include/Waterfalls.h cAppSlot5). NOT attested anywhere else in the tree
// and unnamed by LR2.MAP (packet TODO 4), so it is OFFSET-NAMED and the only claims are the slot offset
// and the arity.
struct cVizAppSlot88 {
    virtual void v00() {} virtual void v01() {} virtual void v02() {} virtual void v03() {} virtual void v04() {} virtual void v05() {}
    virtual void v06() {} virtual void v07() {} virtual void v08() {} virtual void v09() {} virtual void v10() {} virtual void v11() {}
    virtual void v12() {} virtual void v13() {} virtual void v14() {} virtual void v15() {} virtual void v16() {} virtual void v17() {}
    virtual void v18() {} virtual void v19() {} virtual void v20() {} virtual void v21() {} virtual void v22() {} virtual void v23() {}
    virtual void v24() {} virtual void v25() {} virtual void v26() {} virtual void v27() {} virtual void v28() {} virtual void v29() {}
    virtual void v30() {} virtual void v31() {} virtual void v32() {} virtual void v33() {}
    virtual void M_88(char *msg);   // byte offset 0x88
};

// vizAddMesh (OG 0x004e8720, PAL 0x002118c0). Each pack writes into the
// first render group, and appends its own element count after a successful build.
void vizAddMesh(const Vector &pos, const Matrix &ori, const Vector &scale, int mode)
{
    if (vizActive_004e86b0()) {
        vzPhysics phys(pos, ori, scale);
        cRenderGroup *mesh = pvizModel->m_detailLevels->groups;
        cVertexBuffer *vertices = mesh->fc;
        cPrimitiveBuffer *indices = mesh->f10;
        if (vizOutline)
            mesh->f6 |= 0x6;
        else
            mesh->f6 &= ~0x6;
        vizVertexPack.SetBuffer(vertices);
        vizTrianglePack.SetBuffer(indices);
        int nVerts = mesh->f2;
        int nTris = mesh->f0;
        if (vizVertexPack.Overflow(nVerts)) {
            ((cVizAppSlot88 *)cApplication::GetApp())->M_88("visualisation vertex buffer full");
            return;
        }
        if (vizTrianglePack.Overflow(nTris)) {
            ((cVizAppSlot88 *)cApplication::GetApp())->M_88("visualisation triangle buffer full");
            return;
        }
        vizVertexPack.Build(nVerts, vizColour, &vizPhysics, &phys);
        vizTrianglePack.Build(nVerts, nTris, 0);
        int totVerts = vizVertexPack.elementCount;
        int totTris = vizTrianglePack.elementCount;
        mesh->f2 = (unsigned short)(totVerts + nVerts);
        mesh->f0 = (unsigned short)(totTris + nTris);
    }
}
// vizReset (OG 0x004e8830, 0x57 bytes; PAL 0x00211a90).
void vizReset()
{
    if (vizActive_004e86b0()) {
        vizSetToDefault(1);
        vizVertexPack.Reset(0, 0, 0);
        vizTrianglePack.Reset(0, 0, 0);
        if (pvizModel != 0) {
            cRenderGroup *group = pvizModel->m_detailLevels->groups;
            cPrimitiveBuffer *buffer = group->f10;
            group->f0 = 0; // triangle count
            group->f2 = 0; // vertex count
            buffer->nextIndex = buffer->indexBase;
        }
    }
}

// vizEntry_004e8890  (OG 0x004e8890, 0x6c bytes, ends 0x004e88fb then ONE `90`)
// The fourth unnamed viz entry point, from the guard's `references_to` list. Eight int arguments; sets up
// two of the target objects, submits a batch, then RESETS both targets to all-zero. ADDRESS-NAMED.
//
// **A DEFERRED `add esp,0x40` AT THE VERY END PAYS FOR ALL FIVE __cdecl CALLS AT ONCE** (0xc + 0xc + 0x10
// + 0xc + 0xc). Nothing is cleaned between them, so EVERY `[esp+K]` after the first call is reading
// through an esp that is still 0xc lower -- and 0x18 lower after the second. Decoding the argument
// numbers means tracking that running offset, not reading K directly.
//
// **`mov eax,0x55555556` / `imul ecx` / `shr eax,0x1f` / `add edx,eax` IS SIGNED `x / 3`** -- the
// magic-number reciprocal with the sign-bit correction. Write the plain division; MSVC re-derives it.
//
// The two trailing all-zero calls are the OG's own reset, not dead code: they are reproduced verbatim.
void vizEntry_004e8890(int a, int b, int c, int d, int e, int f, int g, int h)
{
    if (vizActive_004e86b0()) {
        vizSetVertexPack((Vector *)d, e, 12);
        vizSetTrianglePack((unsigned short *)f, g / 3, 6);
        vizAddMesh(*(const Vector *)a, *(const Matrix *)b, *(const Vector *)c, h);   // 0x004e8720
        vizSetVertexPack(0, 0, 0);
        vizSetTrianglePack(0, 0, 0);
    }
}

// The 0x24 (36-byte) orientation object vizAddCylinder builds on its stack, and the maths routine that
// fills it. ADDRESS-NAMED, SIZE-ONLY: 0x24 is forced by the frame (`lea ecx,[esp+0x24]` receiver with the
// two vector locals below it in a 0x3c frame), and NO fields are claimed. 0x004a5290 lives in the MATHS
// compiland (near Quaternion::Normalise 0x004a5310) and is DECLARED-ONLY here -- __thiscall, so it CLEANS
// ITS OWN two arguments, which is what puts esp back to E-4 before the next call sequence.
// (The struct itself is now DEFINED AT THE TOP OF THIS FILE -- 0x004e85a0 needs it and is emitted first.)

// 0x004e8c00 -- a 4-argument __cdecl helper returning an int, in THIS compiland (it starts immediately
// after vizSetToDefault's padding). Declared-only; the call reloc is masked (33c).
int vizHelper_004e8c00(const Vector &from, const Vector &dir, float radius, float length);

// **THAT FLOOR IS CLOSED (34g/34h): IT WAS THE `FMEMSET` INLINE ASSEMBLY ABOVE.** The note that used to
// sit here recorded two dead C-side hypotheses -- a named `int fill` and an inlined `vizZero` wrapper,
// both constant-folded -- and concluded the fill "has to be opaque for a reason the source has not shown
// yet." The reason was that it is not C. See the FMEMSET comment at the top of this file.

// vizAddMesh  (OG 0x004e8900, 0xd6 bytes, ends 0x004e89d5 then TEN `90`)
// ORACLE-ATTESTED NAME AND SIGNATURE: `vizAddMesh__FP6VectorPUsii` = (Vector*, unsigned short*, int, int),
// already declared in include/VisualizationObjects.h. **status.json recorded pc_size 0xe0 -- that is the
// padded STRIDE, not the size (33o); the bytes end at 0x004e89d5.**
//
// **THE `__asm` OPERANDS HERE ARE THE FUNCTION'S OWN DEAD PARAMETER SLOTS, NOT FRESH LOCALS**:
// `mov [ebp+8],0` parks the fill in `verts` and `mov [ebp+0x10],ecx` parks the destination in `numVerts`,
// both already consumed by the two calls above. That is 33i's "MSVC reuses dead parameter slots as
// temporaries" -- and 34g explains WHY it can: they are `__asm` operands, so they must live in memory.
//
// Everything else is the 34g shape: a 0x24 identity written diagonal-BACKWARDS (+0x20, +0x10, +0x00),
// `{1,1,1}` scale declared FIRST and `{0,0,0}` position declared LAST so their stores land in the OG's
// order, and one `add esp,0x40` paying for every __cdecl call at the end (33c deferred cleanup).
void vizAddMesh(Vector *verts, unsigned short *tris, int numVerts, int numTris)
{
    vizSetVertexPack(verts, numVerts, 12);
    vizSetTrianglePack(tris, numTris, 6);
    Vector scale(1.0f, 1.0f, 1.0f);
    cVizOri24 ori;
    verts = 0;                  // [ebp+0x08] -- the dead `verts` slot becomes the FILL value
    numVerts = (int)&ori;       // [ebp+0x10] -- the dead `numVerts` slot becomes the DESTINATION
    FMEMSET(numVerts, verts, 24h)
    ((float *)&ori)[8] = 1.0f;
    ((float *)&ori)[4] = 1.0f;
    ((float *)&ori)[0] = 1.0f;
    Vector pos(0.0f, 0.0f, 0.0f);
    vizAddMesh(pos, *(const Matrix *)&ori, scale, 0);   // 0x004e8720 -- same overload
    vizSetVertexPack(0, 0, 0);
    vizSetTrianglePack(0, 0, 0);
}

// 0x004e8d60 -- the SPHERE's counterpart to vizHelper_004e8c00: 2 args, returns an int, same compiland.
int vizHelper_004e8d60(const Vector &centre, float radius);

extern int gViz54babc;   // 0x0054babc  [ADDRESS-NAMED] sphere's quad -- a DIFFERENT one from the cylinder's
extern int gViz54bac0;   // 0x0054bac0
extern int gViz6fc178;   // 0x006fc178
extern int gViz6fc17c;   // 0x006fc17c

extern int gViz54baa4;   // 0x0054baa4  [ADDRESS-NAMED] material/colour quad, first pair
extern int gViz54baa8;   // 0x0054baa8
extern int gViz6fc160;   // 0x006fc160  [ADDRESS-NAMED] material/colour quad, second pair
extern int gViz6fc164;   // 0x006fc164

// vizAddCylinder  (OG 0x004e89e0, 0x9a bytes, ends 0x004e8a7a then SIX `90`)
// ORACLE-ATTESTED NAME AND SIGNATURE: PS2 `vizAddCylinder__FRC6VectorRC6Vectorff`. `from` is the base of
// the cylinder, `dir` a NORMALISED direction (include/VisualizationObjects.h says so from the call side).
//
// **THE TWO LOCAL VECTORS ARE READ OFF THE IMMEDIATES, NOT GUESSED.** `{0, 0x3f800000, 0}` at frame+0 is
// an UP vector; `{radius, length, radius}` at frame+0xc is a SCALE vector -- radius on X and Z, length on
// Y, which is exactly a unit cylinder scaled to size.
//
// **THE 0x004a5290 CALL IS A THISCALL AND THAT MATTERS FOR EVERY LATER OFFSET.** It cleans its own two
// arguments, so esp returns to entry-minus-4 rather than staying 8 lower; decoding the following
// `[esp+0x50]` / `[esp+0x4c]` as arg4 / arg3 only works once that is accounted for. Reading them as if
// the call were __cdecl shifts every argument number by two.
//
// **THE TAIL CALL IS vizEntry_004e8890 (byte-matched in 33c) WITH EIGHT ARGUMENTS**, pushed
// right-to-left as (from, &ori, &scale, [0x54baa4], [0x6fc160], [0x54baa8], [0x6fc164], helperResult).
// A single `add esp,0x30` at the end pays for BOTH __cdecl calls (0x10 + 0x20) -- the 33c deferred-
// cleanup rule again.
//
// Floats are forwarded unchanged, so they push bare with NO `fstp` (31o/32h).
void vizAddCylinder(const Vector &from, const Vector &dir, float radius, float length)
{
    if (vizActive_004e86b0()) {
        Vector scale(radius, length, radius);
        Vector up(0.0f, 1.0f, 0.0f);
        cVizOri24 ori;
        ori.M_4a5290(up, dir);
        int v = vizHelper_004e8c00(from, dir, radius, length);
        vizEntry_004e8890((int)&from, (int)&ori, (int)&scale,
                          gViz54baa4, gViz6fc160, gViz54baa8, gViz6fc164, v);
    }
}

// vizAddSphere  (OG 0x004e8a80, 0xb8 bytes, ends 0x004e8b38 then EIGHT `90`)
// ORACLE-ATTESTED: PS2 `vizAddSphere__FRC6Vectorf`. EBP frame (`push ebp` / `mov ebp,esp` /
// `sub esp,0x38`), epilogue `mov esp,ebp` / `pop ebp` / bare `ret` -- __cdecl.
//
// **THE 0x24 BLOCK IS A 3x3 IDENTITY MATRIX AND THE OFFSETS PROVE IT:** zeroed wholesale, then
// 0x3f800000 stored at +0x00, +0x10 and +0x20 -- the DIAGONAL. Same 0x24 size as vizAddCylinder's
// orientation object, so cVizOri24 is reused rather than re-invented.
//
// **{radius, radius, radius} IS A UNIFORM SCALE** -- the sphere analogue of the cylinder's
// {radius, length, radius}. `mov edx,ecx` / `mov eax,ecx` fans the one argument into three registers
// before the three stores; that is MSVC, not three source reads.
//
// **THE FOUR GLOBALS ARE A DIFFERENT QUAD FROM THE CYLINDER'S** (0x54babc/0x54bac0 + 0x6fc178/0x6fc17c
// vs 0x54baa4/0x54baa8 + 0x6fc160/0x6fc164) -- they are PER-PRIMITIVE, not shared. One `add esp,0x28`
// pays for both __cdecl calls (0x20 + 0x8).
void vizAddSphere(const Vector &centre, float radius)
{
    if (vizActive_004e86b0()) {
        cVizOri24 ori;
        void *p;
        int c;
        c = 0;
        p = &ori;
        FMEMSET(p, c, 24h)
        ((float *)&ori)[8] = 1.0f;
        ((float *)&ori)[4] = 1.0f;
        ((float *)&ori)[0] = 1.0f;
        Vector scale(radius, radius, radius);
        int v = vizHelper_004e8d60(centre, radius);
        vizEntry_004e8890((int)&centre, (int)&ori, (int)&scale,
                          gViz54babc, gViz6fc178, gViz54bac0, gViz6fc17c, v);
    }
}

// vizSetColour  (OG 0x004e8b40, 0x16 bytes, ends 0x004e8b56 then TEN `90`)
// Store the current draw colour, but only while the visualiser is live. ORACLE-ATTESTED NAME AND
// SIGNATURE: PS2 `vizSetColour__FRC5cRGBA` -- free function, one const cRGBA&. Same guard shape as
// vizSetOutline below; DEFINED FIRST here because the OG lays it out first (0x4e8b40 < 0x4e8b60) and
// under /Gy- the compiland is emitted in source order.
//
// THE EXTRA INSTRUCTION vs vizSetOutline IS THE INDIRECTION, NOT A DIFFERENT SHAPE: the argument is a
// REFERENCE, so `mov eax,[esp+4]` fetches the pointer and `mov ecx,[eax]` then reads the 4-byte colour
// THROUGH it. Written as a plain struct assignment of a 4-byte POD, which is exactly that pair.
void vizSetColour(const cRGBA &c)
{
    if (vizActive_004e86b0())
        vizColour = c;
}

// vizSetOutline  (OG 0x004e8b60, 0x13 bytes, ends 0x004e8b73 then THIRTEEN `90`)
// Store the outline flag, but only while the visualiser is live. ORACLE-ATTESTED NAME AND SIGNATURE:
// PS2 `vizSetOutline__Fi` -- free function, one int.
//
// `ret` with NO stack cleanup confirms __cdecl (a member would `ret 4`), and `mov eax,[esp+4]` reads the
// single argument with no prologue at all.
//
// THE GUARD IS THE WHOLE CONTROL FLOW: `call` / `test eax,eax` / `jz` past the store. The `jz` skips the
// store, so the store is the fall-through and therefore the `if` body -- there is no else arm to invent.
void vizSetOutline(int on)
{
    if (vizActive_004e86b0())
        vizOutline = on;
}

// (The saved/shadow state block was MOVED TO THE TOP OF THE FILE 2026-08-20 -- declarations emit nothing,
// and the two lowest-addressed functions in this TU now need them.)

// vizSetToDefault (OG 0x004e8b80, PAL 0x00211f60). The PC copies all 60 bytes
// of the default transform before restoring the optional camera and culling state.
void vizSetToDefault(int restoreCamera)
{
    if (vizActive_004e86b0()) {
        memcpy(&vizPhysics, &vizDefaultPhysics, sizeof(vizPhysics));
        vizOutline = vizDefaultOutline;
        vizColour = vizDefaultColour;
        vizCulling = vizDefaultCulling;
        if (restoreCamera) {
            vizCameraPos = vizDefaultCameraPos;
            vizCulling = 1;
        }
    }
}
