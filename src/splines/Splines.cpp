// Splines.cpp - cSpline, cCubicSpline and cRegisterSpline (PS2 oracle Splines.cpp, LR2.MAP).

#include "ClassRegistration.h"   // cClassRegistration + m_vt (0x004bd200, DONE)
#include "PoolConstants.h"       // g_zero52f2f0 @0x0052f2f0 (= 0.0f)

void operator delete(void *p);                    // 0x004a41b0 (DONE in src/memory/Memory.cpp)

#include "Spline.h"
#include "PrimitiveBuffer.h"   // cPrimitiveBuffer::nextIndex (MakeModel index writes)
#include "FileName.h"
#include "MathsConstants.h"
#include "Splines.h"
#include "SplinePoint.h"
#include "Application.h"       // cApplication::IsEditor
#include "DebugHandling.h"     // Fatal
#include "RenderObject.h"
#include "Renderer.h"
#include "Models.h"            // cModel -- the preview model
#include "Textures.h"          // cShadeProps

// cRegisterSpline - the object-registry factory for cSpline. Its identity is measured, not guessed: the
// name literal its ctor pushes (0x0054ab2c) reads "cSpline", and the vtable it stores (0x005369d8) has
// slot 1 = 0x004d0b90 = cRegisterSpline::MakeGameObj (PS2 0x0021C820, MAP 13984). LR2.MAP attests
// __vt__15cRegisterSpline in Splines.cpp (MAP 1856) and the .bss global RegisterSpline, size 0x1c
// (MAP 23694). There is NO PS2 __ct__15cRegisterSpline symbol: the ctor is inlined into
// __sinit_Splines.cpp (MAP 21685, @0038D960) -- the PS2 has no counterpart body for row 0x004d0b70.
struct cRegisterSpline : cClassRegistration {
    cRegisterSpline();
    void *MakeGameObj(int version, void *initData);   // 0x004d0b90 (PS2 0x0021c820)
};

// cRegisterSpline::cRegisterSpline()  (OG 0x004d0b70, 0x1a bytes; PS2 twin: none -- ctor inlined into
// __sinit_Splines.cpp) - the file-scope registry global's DYNAMIC INITIALIZER: run the
// cClassRegistration base ctor with the registry name "cSpline" (literal 0x0054ab2c), then overwrite the
// base vtable with cRegisterSpline's own (0x005369d8). Same idiom, same size and byte-DONE precedent as
// src/splineskeleton/SplineSkeleton.cpp:162-170 (cRegisterSplineSkeleton / RegisterSplineSkeleton).

inline cRegisterSpline::cRegisterSpline()
    : cClassRegistration((char *)"cSpline")
{
}

cRegisterSpline RegisterSpline;                   // 0x0067b7a8 (MAP 23694 .bss RegisterSpline, sz 0x1c)

void *operator new(unsigned int size);            // engine op-new (0x004a4190)

// cRegisterSpline::MakeGameObj(int, void *)  (PC 0x004d0b90, PAL 0x0021c820). Bit 2 of the control word is
// forced on for every spline.
void *cRegisterSpline::MakeGameObj(int version, void *initData)
{
    sInitSpline *init = (sInitSpline *)initData;
    if ((init->ctl & 4) != 4)
        init->ctl |= 4;
    return new cSpline(init);
}

cCubicSpline gMySpline(3, 1.2f);                  // 0x0067b710 (MAP, 0x88 bytes)

Quaternion DefaultOrientation(Vector(0.0f, 0.0f, 0.0f), 1.0f);   // 0x0067b700

// Model shown for a control point in the editor (PS2 DummyFilename).
sFileName DummyFilename(
    "Game Data\\Editor Only\\Control Point\\Models\\1 meter white diamond.MD2");   // 0x0067b7c8

// PC 0x004d0ee0, deleting destructor 0x004d0e70, PAL 0x0021a3a0. Only the editor shows splines as models.
cSpline::~cSpline()
{
    if (cApplication::GetApp()->IsEditor() && m_renderObject) {
        m_renderObject->ShutDown();
        DeleteRenderObject();
        gpRenderer->UnloadMaterial(MaterialIndex);
        gpRenderer->UnloadTexture(BitMapNum, 1);
    }
    delete m_cubic;
    delete m_sections;
}

// cSpline::cSpline(sInitSpline*)  (OG 0x004d0c80, 0x1e7; PS2 0x00219f90) -- take the control points and the basis from
// the spawn record. In the editor every spline also gets a marker object and a model of its own.
cSpline::cSpline(sInitSpline *init)
    : cObject(7, init, 0), m_sections(0), m_closed(init->closed), m_numSections(init->numSections),
      m_tension(init->tension), m_model(0)
{
    m_unk70 = -1;
    m_unk6c = -1;
    m_sections = new cSplSection[m_numSections];
    m_cubic = new cCubicSpline(3, m_tension);
    for (int i = 0; i < m_numSections; i++)
        m_sections[i] = init->sections[i];
    CalculateSplineLength();
    if (cApplication::GetApp()->IsEditor()) {
        if (m_numSections < 2)
            Fatal("Not enough control points");
        CreateRenderObject(DummyFilename, &Vector(0.0f, 0.0f, 0.0f), &DefaultOrientation, 1);
        m_model = new cModel;
        MakeModel(m_model);
        m_renderObject->m_model = m_model;
    }
}

// cSpline::InitialiseObject()  (OG 0x004d0e90, 0x4b bytes; PS2 0x0021a2e0) -- base init, copy the spawn
// record's sections into m_sections, then cache the total arc length.
void cSpline::InitialiseObject()
{
    cObject::InitialiseObject();
    for (int i = 0; i < m_numSections; i++)
        m_sections[i] = ((sInitSpline *)m_objInit)->sections[i];
    CalculateSplineLength();
    m_unk70 = -1;
    m_unk6c = -1;
}

// PC 0x004d15e0, PAL 0x0021ad20.
cCubicSpline::cCubicSpline(int type, float tension)
    : m_type(type), m_tension(tension)
{
    CreateBasisMatrix();
}

// PC 0x004d17d0, PAL 0x0021af30. Each row is a cubic in ascending powers of t.
void cCubicSpline::CreateFirstDerivative()
{
    for (int i = 0; i < 4; ++i) {
        m_firstDerivative[i][0] = 0.0f;
        m_firstDerivative[i][1] = m_basis[i][1];
        m_firstDerivative[i][2] = 2.0f * m_basis[i][2];
        m_firstDerivative[i][3] = 3.0f * m_basis[i][3];
    }
}

// PC 0x004d18c0 [inferred name]. The material and texture of the editor's direction arrows; the caller
// 0x004d2670 passes cSpline::MaterialIndex and BitMapNum.
void LoadArrowMaterial(short &material, short &texture)
{
    cShadeProps shade;
    shade.f04 = cRGBA(46, 46, 46, 46);
    shade.f08 = cRGBA(255, 255, 255, 255);
    shade.f0c = cRGBA(255, 255, 255, 255);
    shade.f10 = 1.0f;
    shade.f14 = 0.2f;
    shade.f18 = 0.0f;
    shade.f00 = 0;
    material = gpRenderer->LoadMaterial(shade, 1);
    sFileName fileName;
    texture = gpRenderer->LoadTexture("Game Data\\Editor Only\\Common\\Textures\\Arrow.tga", 0, -1, 1, 1);
}

// cSpline::MakeSectionVertices(int &, int) const  (PC 0x004d1980, PAL 0x0021af80) -- eight cross-sections per
// section; the one at its start belongs to the previous section.
void cSpline::MakeSectionVertices(int &idx, int seg) const
{
    for (int i = 1; i <= 8; i++) {
        float t = i * 0.125f;
        Vector pos;
        Vector normal;
        Vector dir;
        GetPoint(pos, seg, t);
        GetNormal(normal, seg, t);
        GetDirection(dir, seg, t);
        SquareUpNormal(dir, normal);
        AddVerticesForCrossSection(idx, pos, dir, normal);
    }
}

// 0x004d1a20 (PS2 0x0021b0f0). A closed spline includes the section joining its last point to its first.
float cSpline::CalculateSplineLength()
{
    int sections = m_numSections;
    float length = 0.0f;
    if (!m_closed)
        --sections;

    for (int section = 0; section < sections; ++section)
        length += CalculateCurveLength(section, 1.0f, 0.0f, 1);

    m_length = length;
    return length;
}

// cSpline::ReCalculateSplineLength()  (OG 0x004d1a70, 0x27 bytes; PS2 0x0021B180) - re-sum the cached
// per-segment floats: start from 0.0f, drop the last segment when the mode word (+0x5c) is zero, then add
// +0x20-stride floats from (+0x58 -> base)+0x18 for the remaining segment count (+0x60) and publish the
// total at +0x68. PS2 agrees on EVERY offset (+0x5c/+0x60/+0x58/+0x18/+0x20/+0x68) -- no ABI shift, so the
// PS2 body is a trustworthy shape guide here.
// LAST-INSTRUCTION TRAP: the OG terminator is `FST [ecx+68h]`, not FSTP -- the accumulator must stay in
// ST0, so the function RETURNS the length. Declaring it void makes MSVC emit FSTP at 0x004d1a93.
float cSpline::ReCalculateSplineLength()
{
    int mode = m_closed;
    int segs = m_numSections;
    float total = g_zero52f2f0;
    if (mode == 0)
        segs--;
    if (segs > 0) {
        cSplSection *p = m_sections;
        do {
            total += p->m_length;
            p++;
            segs--;
        } while (segs != 0);
    }
    m_length = total;
    return total;
}

// cSpline::AddStartVertices(int&)  (OG 0x004d1f70, 0x48 bytes) - the cross-section that closes the start of
// an open spline. Not a separate function on PS2.
void cSpline::AddStartVertices(int &idx) const
{
    Vector pos;
    Vector dir;
    GetPoint(pos, 0, 0.0f);
    GetDirection(dir, 0, 0.0f);
    AddVerticesForCrossSection(idx, pos, dir, m_sections[0].b);
}

// ================================================================================================
// cSpline::MakeModel(cModel*)  --  OG 0x004d2670, extent 0x614 (1556 B, 501 instructions), the body
// ends ret 4 at 0x004d2c81 and lands on the 0x90 pad at 0x004d2c84.
//
// NAME: ORACLE-ATTESTED, not inferred. LR2.MAP 13983 reads
//     0021BFB0 00000868 .text cSpline::MakeModel(cModel*) (Splines.cpp)
// which is a direct join (this compiland owns the row; the two statics below are in the same MAP
// block). The MAP size 0x868 is the PS2 extent and is NOT the PC extent -- the PC extent is the
// measured 0x614 (coordinator-verified; tools/function_census.json's 1600 is wrong).
//
// SIGNATURE (retail-proven): void __thiscall, one stack arg, ret 4. The arg is DEREFERENCED
// unconditionally (no null check anywhere), and there is exactly ONE epilogue with TWO entries: the
// +0x60 guard enters it at pop edi (0x004d2c7d) so the early-out does not pop the ebx/esi that are
// pushed AFTER the guard.
//
// WHAT IT BUILDS: an MDL1 cModel with one cDetailLevel holding two cRenderGroups. Group 0 is the
// line-strip geometry (0x20-stride section records from cSpline+0x58, n or n-1 of them), group 1 is
// the per-section "resource" geometry with one vertex written per spline section.
// ================================================================================================

#include "Maths.h"                   // Vector -- the 3-float value class the resource loop sums (spine header)
#include "ArrayConstruct.h" // ArrayConstruct 0x00401020 -- the array-new element ctor iterator
#include "FMemcpy.h"         // fmemcpy -- the 0x18/0x04-byte index copies the OG inlines as rep movsd/movsb

void *operator new[](unsigned int size);      // engine array op-new (aliases 0x004a4190, DONE in
                                              //   src/memory/Memory.cpp, backend pack)
void *operator new(unsigned int size);        // the SAME engine allocator, scalar form (0x004a4190).
                                              //   AISystem.cpp:796 calls it the same way for the
                                              //   sibling 0x14-byte detail-level block.
void cDetailLevelCtor(void *self);            // 0x004a8ec0 -- the cSplDetailLevel element ctor,
                                              //   spelled as a free function so it can be passed to
                                              //   ArrayConstruct. Same symbol and spelling as
                                              //   src/ai/AISystem.cpp:716 (same address).
                                              //   src/ai/AISystem.cpp:704, defined in
                                              //   src/data/PoolConstants.cpp:187. The ROLE is
                                              //   oracle-attested: the PS2 twin stores
                                              //   MAX_RADIUS__6cModel into cModel+0x08 here.
#include "Renderer.h"                          // cRenderer::CreateVertexBuffer/CreatePrimitiveBuffer + gpRenderer 0x00549dfc
class cModel;                                 // forward decl ONLY -- see MANGLING note below.
                                              //   include/Models.h must NOT be included here: it
                                              //   declares cModel as a STRUCT, which would mangle the
                                              //   parameter as PAUcModel and mint a different label.

// The material-index / texture-index pair this compiland keeps as class statics. LR2.MAP attests BOTH
// names and both sizes: 23190 cSpline::MaterialIndex (.sbss, size 2) and 23191 cSpline::BitMapNum
// (.sbss, size 2); their PC addresses are 0x0067b798 and 0x0067b7c4 (read straight out of the image at
// 0x004d2725 / 0x004d2750 / 0x004d2a1a / 0x004d2688-0x004d2692).
void LoadSplineMaterial(short &materialIndex, short &bitMapNum);   // 0x004d18c0, LR2.MAP 9322
                                                                   //   LoadSplineMaterial(short&,short&)
                                                                   //   -- __cdecl, caller pops (the
                                                                   //   add esp,0Ch at 0x004d26b0
                                                                   //   also cleans the new[] push)

#include "RenderGroup.h"
// Existing PC-outlined writer, 0x4b5fd0; identity remains shared with AISystem.cpp.
// This declaration preserves the unresolved helper until its owner is migrated.
struct cSplTexStage { void Fn4b5fd0(unsigned a, int b, int c, int d); };

struct cSplDetailLevel {                           // sizeof 0x14 (include/Models.h documents
    cSplDetailLevel();                             //   groupCount@+8, groupRecs@+0x10, stride 0x14).
                                                   //   ctor 0x004a8ec0 (ledger: cDetailLevel::cDetailLevel,
                                                   //   DONE). NO destructor -- which is why the OG's block
                                                   //   has NO cookie and the result is the raw pointer.
    int                f00;                        // +0x00   written 1 here [meaning TODO]
    char               pad04[4];
    int                groupCount;                 // +0x08   written 2 here (mov [eax+8],2 @004d26da)
    char               pad0c[4];                   // +0x0c
    cRenderGroup   *groups;                     // +0x10   sizeof -> 0x14 (push 14h @004d26be)
};

struct cSplModel {                                 // the part of cModel this method writes
    int                 magic;                     // +0x00   0x314c444d = MDL1 (bytes 4d 44 4c 31),
                                                   //         which OVERWRITES the caller's MDL2
    char                pad04[4];
    float               radius;                    // +0x08   10000.0f
    cSplDetailLevel    *detail;                    // +0x0c   mov [esi+0Ch],eax @004d26cc
    char                pad10[0x10];
    int                 detailCount;               // +0x20   1
};

// cSplSection (0x20-byte section record, cSpline::m_sections) lives in include/Spline.h.

// --- renderer / resource vtable views -------------------------------------------------------------
// Index buffer handed back by renderer slot +0x100. Same shape as AISystem's cAIIndexBuffer: Lock
// reports success as 1, Unlock takes two flags, and +0x14 is a WRITE CURSOR (read, copied into, then
// advanced). The cursor is reached by BYTE OFFSET only -- a data member would sit at +0x04 behind the
// vptr.
struct cSplIndexBuffer {
    virtual void v00();
    int  Lock(int a, int b, int c);                // +0x04   THREE args  (0, count, 1) at 0x004d2879
    void Unlock(int a, int b);                     // +0x08   TWO args    (1, 1)     at 0x004d2a14
};

// Group 1's vertex buffer is the real cVertexBuffer (VertexBuffer.h; overload groups are reversed, so slot 30 =
// SetVector(const Vector&), 32 = SetNormal(const Vector&), 36 = SetTextureCoord(int, const cTextureUV&)).
// The cSplVertexTarget view was retired 2026-12-11.
#include "VertexBuffer.h"


// The OG re-navigates cModel -> detail[0] -> groups[0] before almost every group-0 access (a store
// through a pointer invalidates its cached memory values), and MSVC6 really does re-emit those loads.
// Writing the chain out per statement is what reproduces the instruction count -- same finding, same
// idiom as src/ai/AISystem.cpp:764. Group 1 is DIFFERENT: from the add ebx,3Ch at 0x004d2a2a the
// group pointer stays live in EBX for the rest of the function, so it IS a local there.
#define SPL_G0 (m->detail->groups)

short cSpline::MaterialIndex;                      // 0x0067b798 (LR2.MAP 23190)
short cSpline::BitMapNum;                          // 0x0067b7c4 (LR2.MAP 23191)

void cSpline::MakeModel(cModel *pModel)
{
    if (m_numSections < 2)                 // fewer than two sections: nothing to build
        return;                                    // enters the shared epilogue at pop edi

    LoadSplineMaterial(MaterialIndex, BitMapNum);  // the two class statics, by reference

    cSplModel *m = (cSplModel *)pModel;
    m->magic = 0x314c444d;                         // "MDL1"
    m->detailCount = 1;
    // The 0x14-byte detail-level block, spelled by hand. MEASURED TOOLCHAIN FLOOR (see the
    // implementation packet, gap G-NEWARRAY): NO back-end of the vendored VC6 toolchain (sp5 / base /
    // pack / pack5 / rtm) emits the OG's ArrayConstruct call for a new[] of an element type with no
    // destructor -- every one of them inlines  mov ecx,p / call ctor. The established project spelling
    // (src/ai/AISystem.cpp:796, src/clouds/Clouds.cpp:39, ...) reproduces the OG's 5-instruction call
    // site instead; it costs the 3-instruction new[] phi (mov eax,p / jmp / xor eax,eax) but is strictly
    // closer than the inlined form.
    char *detBlock = (char *)::operator new(0x14);
    if (detBlock != 0)
        ArrayConstruct(detBlock, 0x14, 1, (void (*)())cDetailLevelCtor);
    m->detail = (cSplDetailLevel *)detBlock;
    m->detail->f00 = 1;                            // UNCONDITIONAL -- the OG does not re-check
    m->detail->groupCount = 2;
    m->detail->groups = new cRenderGroup[2];    // 0x7c = 4-byte cookie + 2 * 0x3c

    SPL_G0[0].f4 = MaterialIndex;
    SPL_G0[0].m_textureBlends.m_mapTypes = 0;
    cTextureBlends *sb = &SPL_G0[0].m_textureBlends;
    sb->m_count = 0;
    sb->m_b7 = 1;

    int stage = SPL_G0[0].m_textureBlends.m_count;
    cTextureBlends *sb2 = &SPL_G0[0].m_textureBlends;
    if (stage < 4) {                               // the max-FOUR texture-stage array
        sb2->m_count = (short)(stage + 1);
        ((cSplTexStage *)&sb2->m_blends[stage])->Fn4b5fd0(0, BitMapNum, 0, 3);
        sb2->m_mapTypes |= 1;
    }

    // Section count: a closed spline (+0x5c != 0) uses all +0x60 sections, an open one drops the last.
    int n = (m_closed != 0) ? m_numSections : m_numSections - 1;
    int t = n * 8;
    SPL_G0[0].f0 = (short)(t * 4);
    SPL_G0[0].f2 = (short)(t * 8);
    if (m_closed == 0)
        SPL_G0[0].f2 = (short)(SPL_G0[0].f2 + 8);

    SPL_G0[0].fc = (cVertexBuffer *)gpRenderer->CreateVertexBuffer(
        0xb, SPL_G0[0].f2, 1, 1);

    int idx = 0;
    if (m_closed == 0)
        AddStartVertices(idx);
    for (int i = 0; i < m_numSections - 1; i++)
        MakeSectionVertices(idx, i);               // 0x004d1980 (LR2.MAP 13976, ret 8)
    if (m_closed != 0)
        MakeSectionVertices(idx, m_numSections - 1);

    SPL_G0[0].f10 = (cPrimitiveBuffer *)gpRenderer->CreatePrimitiveBuffer((ePrimitiveType)0, (int)SPL_G0[0].f0 * 3);

    if (((cSplIndexBuffer *)SPL_G0[0].f10)->Lock(0, (int)SPL_G0[0].f0 * 3, 1) == 1) {
        int limit = n * 8;
        if (m_closed != 0)
            limit--;
        unsigned short k = 0;
        int v = 6;
        for (k = 0; k < (unsigned short)limit; k++) {
            unsigned short tri[12];                // two triangles per section, both windings
            tri[0]  = (unsigned short)(v - 4);     // EMITTED ORDER == SOURCE ORDER here: the OG
            tri[1]  = (unsigned short)(v + 2);     //   writes 0,1,4,5,6,7,8,9,10,2,3,11 and MSVC6
            tri[4]  = (unsigned short)(v + 2);     //   does NOT reorder stores to distinct stack
            tri[5]  = (unsigned short)(v + 6);     //   slots, so the source order is this order.
            tri[6]  = (unsigned short)(v - 3);
            tri[7]  = (unsigned short)(v + 1);
            tri[8]  = (unsigned short)(v + 3);
            tri[9]  = (unsigned short)(v + 3);
            tri[10] = (unsigned short)(v + 1);
            tri[2]  = (unsigned short)v;
            tri[3]  = (unsigned short)v;
            tri[11] = (unsigned short)(v + 7);
            int   len = 0x18;
            char *dst = (char *)SPL_G0[0].f10->nextIndex;
            fmemcpy(dst, (char *)tri, len);
            SPL_G0[0].f10->nextIndex += 12;            // 0x18 bytes
            v += 8;
        }

        if (m_closed != 0) {          // closed spline: cap the last section round
            unsigned short cap[12];
            cap[1]  = 0;                           // emitted order 1,0,4,2,3,7,10,5,6,8,9,11
            cap[0]  = (unsigned short)(k * 8 + 2);
            cap[4]  = 0;
            cap[2]  = (unsigned short)(k * 8 + 6);
            cap[3]  = (unsigned short)(k * 8 + 6);
            cap[7]  = (unsigned short)(k * 8 + 7);
            cap[10] = (unsigned short)(k * 8 + 7);
            cap[5]  = 4;
            cap[6]  = (unsigned short)(k * 8 + 3);
            cap[8]  = 1;
            cap[9]  = 1;
            cap[11] = 5;
            int   len = 0x18;
            char *dst = (char *)SPL_G0[0].f10->nextIndex;
            fmemcpy(dst, (char *)cap, len);
            SPL_G0[0].f10->nextIndex += 12;            // 0x18 bytes
        }
        ((cSplIndexBuffer *)SPL_G0[0].f10)->Unlock(1, 1);
    }

    // ---- group 1 -------------------------------------------------------------------------
    SPL_G0[1].f4 = MaterialIndex;            // folds to [g0 + 0x3c + 4] = mov word[ebx+40h],cx
    cRenderGroup *g1 = SPL_G0 + 1;              // add ebx,3Ch -- live in EBX for the rest of the body
    g1->m_textureBlends.m_mapTypes = 0;
    g1->m_textureBlends.m_count = 0;
    g1->m_textureBlends.m_b7 = 1;
    if (g1->m_textureBlends.m_count < 4) {                      // the record is built INLINE here (group 0 calls the
        int s = g1->m_textureBlends.m_count;                    //   shared writer instead) -- a real source difference,
        g1->m_textureBlends.m_count = (short)(s + 1);           //   visible as folded +0x1c addressing vs group 0's
        cTextureBlend *r = &g1->m_textureBlends.m_blends[s];          //   materialised +0x14 base
        r->m_mapType = 0;
        r->m_state.m_texture = -1;
        r->m_state.m_b6 = 0;
        r->m_state.m_b7 = 3;
        g1->m_textureBlends.m_mapTypes |= 1;
    }

    g1->f0 = (short)m_numSections;
    g1->f2 = (short)(m_numSections * 2);
    cVertexBuffer *vt = gpRenderer->CreateVertexBuffer(
        0xb, (unsigned short)(m_numSections * 2), 1, 0);   // 4th arg: OG `push 0` @0x004d2a67
    g1->fc = vt;

    if (vt->Open(0, 0, 1, 0) == 1) {
        g1->fc->SetVertex(0);
        for (unsigned short j = 0; j < (unsigned short)m_numSections; j++) {
            cSplSection *sec = &m_sections[j];
            g1->fc->SetVector(sec->a);
            Vector up1(0.0f, 0.0f, 1.0f);
            g1->fc->SetNormal(up1);
            cTextureUV uv1;
            uv1.u = 0.0f;
            uv1.v = 0.0f;
            g1->fc->SetTextureCoord(0, uv1);
            g1->fc->SetNextVertex();
            // The OG evaluates the three components right-to-left onto the FPU stack (z, y, x) and then
            // stores x, y, z -- i.e. an explicit 3-arg Vector(...) temporary, NOT an operator+ (Maths.h
            // declares no operator+ for Vector).
            Vector sum(sec->a.x + sec->b.x, sec->a.y + sec->b.y, sec->a.z + sec->b.z);
            g1->fc->SetVector(sum);
            Vector up2(0.0f, 0.0f, 1.0f);
            g1->fc->SetNormal(up2);
            cTextureUV uv2;
            uv2.u = 0.0f;
            uv2.v = 0.0f;
            g1->fc->SetTextureCoord(0, uv2);
            g1->fc->SetNextVertex();
        }
        g1->fc->Close(1);
    }

    g1->f10 = (cPrimitiveBuffer *)gpRenderer->CreatePrimitiveBuffer((ePrimitiveType)3, (int)g1->f0 * 2);
    if (((cSplIndexBuffer *)g1->f10)->Lock(0, 0, 1) == 1) {
        int pair0 = 0;
        for (unsigned short q = 0; q < (unsigned short)m_numSections; q++) {
            unsigned short rec[2];
            rec[0] = (unsigned short)pair0;
            rec[1] = (unsigned short)(pair0 + 1);
            int   len = 4;
            char *dst = (char *)g1->f10->nextIndex;
            fmemcpy(dst, (char *)rec, len);
            g1->f10->nextIndex += 2;                   // 4 bytes
            pair0 += 2;
        }
        ((cSplIndexBuffer *)g1->f10)->Unlock(1, 1);
    }

    m->radius = g_10000_535458;                    // 10000.0f
}

#undef SPL_G0

static inline void Subtract(Vector &v, const Vector &other)   // [inferred]
{
    v.x -= other.x;
    v.y -= other.y;
    v.z -= other.z;
}

static inline void Scale(Vector &v, float scale)   // [inferred]
{
    v.x *= scale;
    v.y *= scale;
    v.z *= scale;
}

static inline void AddScaled(Vector &v, const Vector &other, float scale)   // [inferred]
{
    v.x += other.x * scale;
    v.y += other.y * scale;
    v.z += other.z * scale;
}

// The point at `t` (0 to 1) between control point `section` and the next one. (PC 0x004d0f60, PAL 0x0021a480)
void cSpline::GetPoint(Vector &out, int section, float t) const
{
    int next = section + 1;
    if (next >= m_numSections) {
        if (m_closed)
            next = 0;
        else
            next = m_numSections - 1;
    }
    if (m_sections[section].m_straight) {
        out = m_sections[next].a;
        Subtract(out, m_sections[section].a);
        Scale(out, t);
        out += m_sections[section].a;
        return;
    }

    int previous;
    if (section > 0)
        previous = section - 1;
    else if (m_closed)
        previous = m_numSections - 1;
    else
        previous = 0;
    int afterNext = next + 1;
    if (afterNext >= m_numSections) {
        if (m_closed)
            afterNext = 0;
        else
            afterNext = m_numSections - 1;
    }

    float w0 = m_cubic->m_basis[0][0];
    float w1 = m_cubic->m_basis[1][0];
    float w2 = m_cubic->m_basis[2][0];
    float w3 = m_cubic->m_basis[3][0];
    if (t != 0.0f) {
        float t2 = t * t;
        float t3 = t2 * t;
        w0 += m_cubic->m_basis[0][3] * t3 + m_cubic->m_basis[0][2] * t2 + m_cubic->m_basis[0][1] * t;
        w1 += m_cubic->m_basis[1][3] * t3 + m_cubic->m_basis[1][2] * t2 + m_cubic->m_basis[1][1] * t;
        w2 += m_cubic->m_basis[2][3] * t3 + m_cubic->m_basis[2][2] * t2 + m_cubic->m_basis[2][1] * t;
        w3 += m_cubic->m_basis[3][3] * t3 + m_cubic->m_basis[3][2] * t2 + m_cubic->m_basis[3][1] * t;
    }
    out = m_sections[previous].a;
    Scale(out, w0);
    AddScaled(out, m_sections[section].a, w1);
    AddScaled(out, m_sections[next].a, w2);
    AddScaled(out, m_sections[afterNext].a, w3);
}

// The first derivative at `t`, not of unit length. (PC 0x004d11c0, PAL 0x0021a7a0)
void cSpline::GetDirection(Vector &out, int section, float t) const
{
    int next = section + 1;
    if (next >= m_numSections) {
        if (m_closed)
            next = 0;
        else
            next = m_numSections - 1;
    }
    if (m_sections[section].m_straight) {
        out = m_sections[next].a;
        Subtract(out, m_sections[section].a);
        return;
    }

    int previous;
    if (section > 0)
        previous = section - 1;
    else if (m_closed)
        previous = m_numSections - 1;
    else
        previous = 0;
    int afterNext = next + 1;
    if (afterNext >= m_numSections) {
        if (m_closed)
            afterNext = 0;
        else
            afterNext = m_numSections - 1;
    }

    float t2 = t * t;
    float w0 = m_cubic->m_firstDerivative[0][3] * t2 + m_cubic->m_firstDerivative[0][2] * t + m_cubic->m_firstDerivative[0][1];
    float w1 = m_cubic->m_firstDerivative[1][3] * t2 + m_cubic->m_firstDerivative[1][2] * t + m_cubic->m_firstDerivative[1][1];
    float w2 = m_cubic->m_firstDerivative[2][3] * t2 + m_cubic->m_firstDerivative[2][2] * t + m_cubic->m_firstDerivative[2][1];
    float w3 = m_cubic->m_firstDerivative[3][3] * t2 + m_cubic->m_firstDerivative[3][2] * t + m_cubic->m_firstDerivative[3][1];
    out = m_sections[previous].a;
    Scale(out, w0);
    AddScaled(out, m_sections[section].a, w1);
    AddScaled(out, m_sections[next].a, w2);
    AddScaled(out, m_sections[afterNext].a, w3);
}

// PC 0x004d1610, PAL 0x0021ad50. Each row holds the weights of one control point for 1, t, t^2 and t^3.
void cCubicSpline::CreateBasisMatrix()
{
    switch (m_type) {
    case 1:   // B-spline
        m_basis[0][0] = 0.166667f;
        m_basis[0][1] = -0.5f;
        m_basis[0][2] = 0.5f;
        m_basis[0][3] = -0.166667f;
        m_basis[1][0] = 0.666667f;
        m_basis[1][1] = 0.0f;
        m_basis[1][2] = -1.0f;
        m_basis[1][3] = 0.5f;
        m_basis[2][0] = 0.166667f;
        m_basis[2][1] = 0.5f;
        m_basis[2][2] = 0.5f;
        m_basis[2][3] = -0.5f;
        m_basis[3][0] = 0.0f;
        m_basis[3][1] = 0.0f;
        m_basis[3][2] = 0.5f;
        m_basis[3][3] = 0.166667f;
        break;
    case 2:   // Catmull-Rom
        m_basis[0][0] = 0.0f;
        m_basis[0][1] = -0.5f;
        m_basis[0][2] = 1.0f;
        m_basis[0][3] = -0.5f;
        m_basis[1][0] = 1.0f;
        m_basis[1][1] = 0.0f;
        m_basis[1][2] = -2.5f;
        m_basis[1][3] = 1.5f;
        m_basis[2][0] = 0.0f;
        m_basis[2][1] = 0.5f;
        m_basis[2][2] = 2.0f;
        m_basis[2][3] = -1.5f;
        m_basis[3][0] = 0.0f;
        m_basis[3][1] = 0.0f;
        m_basis[3][2] = -0.5f;
        m_basis[3][3] = 0.5f;
        break;
    case 4:   // Bezier
        m_basis[0][0] = 1.0f;
        m_basis[0][1] = -3.0f;
        m_basis[0][2] = 3.0f;
        m_basis[0][3] = -1.0f;
        m_basis[1][0] = 0.0f;
        m_basis[1][1] = 3.0f;
        m_basis[1][2] = -6.0f;
        m_basis[1][3] = 3.0f;
        m_basis[2][0] = 0.0f;
        m_basis[2][1] = 0.0f;
        m_basis[2][2] = 3.0f;
        m_basis[2][3] = -3.0f;
        m_basis[3][0] = 0.0f;
        m_basis[3][1] = 0.0f;
        m_basis[3][2] = 0.0f;
        m_basis[3][3] = 1.0f;
        break;
    default: {   // cardinal, shaped by the tension
        float t = m_tension;
        m_basis[0][0] = 0.0f;
        m_basis[0][1] = -1.0f / t;
        m_basis[0][2] = 2.0f / t;
        m_basis[0][3] = -1.0f / t;
        m_basis[1][0] = 1.0f;
        m_basis[1][1] = 0.0f;
        m_basis[1][2] = 1.0f / t - 3.0f;
        m_basis[1][3] = 2.0f - 1.0f / t;
        m_basis[2][0] = 0.0f;
        m_basis[2][1] = 1.0f / t;
        m_basis[2][2] = 3.0f - 2.0f / t;
        m_basis[2][3] = 1.0f / t - 2.0f;
        m_basis[3][0] = 0.0f;
        m_basis[3][1] = 0.0f;
        m_basis[3][2] = -1.0f / t;
        m_basis[3][3] = 1.0f / t;
        break;
    }
    }
    CreateFirstDerivative();
}

// PC 0x004d1d90, PAL 0x0021b4c0. Finds the point that lies `distance` along the curve: first its section, then
// the place in it by measuring up to six guesses. Returns the place in the section, 0 to 1.
float cSpline::GetPointAtDistance(Vector &out, float distance, int &section)
{
    if (distance > m_length) {
        if (m_closed)
            distance -= m_length;
        else
            distance = m_length;
    } else if (distance < 0.0f) {
        if (m_closed)
            distance += m_length;
        else
            distance = 0.0f;
    }

    int sections = m_numSections;
    float total = 0.0f;
    float start;
    int i = 0;
    if (!m_closed)
        sections--;
    while (total <= distance) {
        start = total;
        total += m_sections[i].m_length;
        i++;
        if (i == sections)
            break;
    }
    i--;

    float rest = distance - start;
    float scale = 1.0f / m_sections[i].m_length;
    float t = scale * rest;
    float lastT;
    float length = rest;
    float error = 0.0f;
    for (int guess = 0; guess < 6; guess++) {
        float lastError = error;
        error = rest - length;
        if (guess < 2) {
            lastT = t;
            t = error * scale + t;
        } else {
            float newT;
            if (error == lastError) {
                newT = (lastT + t) * 0.5f;
            } else {
                float ratio = error / lastError;
                newT = (t - lastT * ratio) / (1.0f - ratio);
            }
            lastT = t;
            t = newT;
        }
        if (t < 0.0f)
            t = 0.0f;
        else if (t > 1.0f)
            t = 1.0f;
        length = CalculateCurveLength(i, t, 0.0f, 0);
        if (length <= rest + 0.01f && length >= rest - 0.01f)
            break;
    }
    GetPoint(out, i, t);
    section = i;
    return t;
}
// cSpline::AddVerticesForCrossSection(int&, const Vector&, const Vector&, const Vector&) const  (OG 0x004d1fc0,
// 0x6ab; PS2 0x0021b770) -- one cross-section of the spline's preview ribbon: eight vertices, four either side
// of `pos` along dir x up (half a unit out), alternately facing up and down, appended to group 0's vertex
// buffer at `idx`. The side vector is written z, x, y -- the OG's store order (PC and PS2 agree).
// FLOOR 99.0 (2026-12-20, all backends): two lea/push vs fsubp pairs in the cross product swap; no source
// form tried (statement orders, ctor, assignment, helpers, named length) reproduces VC6's interleave.
#include "TextureUV.h"
void cSpline::AddVerticesForCrossSection(int &idx, const Vector &pos, const Vector &dir, const Vector &up) const
{
    Vector side;
    side.z = dir.x * up.y - dir.y * up.x;
    side.x = dir.y * up.z - dir.z * up.y;
    side.y = dir.z * up.x - dir.x * up.z;
    if (side.GetLengthSquared() == 0.0f)
        side = Vector(0.0f, 1.0f, 0.0f);
    else
        side.Normalise();
    side *= 0.5f;

    cSourceVertexBuffer vb(0xb, 8, 2, 4);
    vb.SetVector(0, Vector(pos.x + side.x, pos.y + side.y, pos.z + side.z));
    vb.SetNormal(0, up);
    vb.SetTextureCoord(0, 0, cTextureUV(0.0f, 1.0f));
    vb.SetVector(1, Vector(pos.x + side.x, pos.y + side.y, pos.z + side.z));
    vb.SetNormal(1, Vector(-up.x, -up.y, -up.z));
    vb.SetTextureCoord(1, 0, cTextureUV(0.89f, 0.88f));
    vb.SetVector(2, Vector(pos.x + side.x, pos.y + side.y, pos.z + side.z));
    vb.SetNormal(2, up);
    vb.SetTextureCoord(2, 0, cTextureUV(0.0f, 0.0f));
    vb.SetVector(3, Vector(pos.x + side.x, pos.y + side.y, pos.z + side.z));
    vb.SetNormal(3, Vector(-up.x, -up.y, -up.z));
    vb.SetTextureCoord(3, 0, cTextureUV(0.88f, 0.88f));
    vb.SetVector(4, Vector(pos.x - side.x, pos.y - side.y, pos.z - side.z));
    vb.SetNormal(4, up);
    vb.SetTextureCoord(4, 0, cTextureUV(1.0f, 1.0f));
    vb.SetVector(5, Vector(pos.x - side.x, pos.y - side.y, pos.z - side.z));
    vb.SetNormal(5, Vector(-up.x, -up.y, -up.z));
    vb.SetTextureCoord(5, 0, cTextureUV(0.89f, 0.89f));
    vb.SetVector(6, Vector(pos.x - side.x, pos.y - side.y, pos.z - side.z));
    vb.SetNormal(6, up);
    vb.SetTextureCoord(6, 0, cTextureUV(1.0f, 0.0f));
    vb.SetVector(7, Vector(pos.x - side.x, pos.y - side.y, pos.z - side.z));
    vb.SetNormal(7, Vector(-up.x, -up.y, -up.z));
    vb.SetTextureCoord(7, 0, cTextureUV(0.88f, 0.89f));
    ((cSplModel *)m_model)->detail->groups->fc->AddVertices(vb, idx);
    idx += 8;
}
