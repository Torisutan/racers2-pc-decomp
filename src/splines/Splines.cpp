// Splines.cpp - cSpline, cCubicSpline and cRegisterSpline (PS2 oracle Splines.cpp, LR2.MAP).

#include "ClassRegistration.h"   // cClassRegistration + m_vt (0x004bd200, DONE)
#include "PoolConstants.h"       // g_zero52f2f0 @0x0052f2f0 (= 0.0f)

void operator delete(void *p);                    // 0x004a41b0 (DONE in src/memory/Memory.cpp)

#include "Spline.h"

// cRegisterSpline - the object-registry factory for cSpline. Its identity is measured, not guessed: the
// name literal its ctor pushes (0x0054ab2c) reads "cSpline", and the vtable it stores (0x005369d8) has
// slot 1 = 0x004d0b90 = cRegisterSpline::MakeGameObj (PS2 0x0021C820, MAP 13984). LR2.MAP attests
// __vt__15cRegisterSpline in Splines.cpp (MAP 1856) and the .bss global RegisterSpline, size 0x1c
// (MAP 23694). There is NO PS2 __ct__15cRegisterSpline symbol: the ctor is inlined into
// __sinit_Splines.cpp (MAP 21685, @0038D960) -- the PS2 has no counterpart body for row 0x004d0b70.
struct cRegisterSpline : cClassRegistration {
    cRegisterSpline();
    void *MakeGameObj(int version, void *initData);   // vtable slot 1 [declared-only; body not yet reconstructed]
};

// cRegisterSpline::cRegisterSpline()  (OG 0x004d0b70, 0x1a bytes; PS2 twin: none -- ctor inlined into
// __sinit_Splines.cpp) - the file-scope registry global's DYNAMIC INITIALIZER: run the
// cClassRegistration base ctor with the registry name "cSpline" (literal 0x0054ab2c), then overwrite the
// base vtable with cRegisterSpline's own (0x005369d8). Same idiom, same size and byte-DONE precedent as
// src/splineskeleton/SplineSkeleton.cpp:162-170 (cRegisterSplineSkeleton / RegisterSplineSkeleton).
extern int cRegisterSpline_vt;                    // 0x005369d8

inline cRegisterSpline::cRegisterSpline()
    : cClassRegistration((char *)"cSpline")
{
}

cRegisterSpline RegisterSpline;                   // 0x0067b7a8 (MAP 23694 .bss RegisterSpline, sz 0x1c)

// cSpline::~cSpline() [scalar deleting destructor]  (OG 0x004d0e70, 0x1e bytes; PS2 __dt__7cSplineFv
// 0x0021A3A0 = MAP 13969) - the MSVC ??_G thunk: run the class dtor body (RealDtor 0x004d0ee0, a masked
// reloc to a not-yet-implemented sibling IN THIS SAME compiland), then operator delete(this) iff the
// hidden deleting flag has bit 0 set; returns `this`. The PS2 __dt__ decompiles as the same deleting
// dtor (`if (0 < param_2) __dl__FPv(this)`), so the delete arm is attested on BOTH platforms. Writing
// this as a plain destructor drops the `test byte [esp+8],1` scalar form -- the shape is the proven
// in-tree one (src/cinematicdirector/CinematicDirector.cpp:63, src/anim/AnimMaster.cpp:199, both 0x1e).
void *cSpline::ScalarDeletingDtor(char flags)
{
    RealDtor();
    if (flags & 1) operator delete(this);
    return this;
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
#include <string.h>         // memcpy -- the 0x18/0x04-byte index copies the OG inlines as rep movsd/movsb

void *operator new[](unsigned int size);      // engine array op-new (aliases 0x004a4190, DONE in
                                              //   src/memory/Memory.cpp, backend pack)
void *operator new(unsigned int size);        // the SAME engine allocator, scalar form (0x004a4190).
                                              //   AISystem.cpp:796 calls it the same way for the
                                              //   sibling 0x14-byte detail-level block.
void cDetailLevelCtor(void *self);            // 0x004a8ec0 -- the cSplDetailLevel element ctor,
                                              //   spelled as a free function so it can be passed to
                                              //   ArrayConstruct. Same symbol and spelling as
                                              //   src/ai/AISystem.cpp:716 (same address).
extern const float g_10000_535458;            // 0x00535458 = 10000.0f; declared the same way in
                                              //   src/ai/AISystem.cpp:704, defined in
                                              //   src/data/PoolConstants.cpp:187. The ROLE is
                                              //   oracle-attested: the PS2 twin stores
                                              //   MAX_RADIUS__6cModel into cModel+0x08 here.
struct cRenderer;                             // the tree declares gpRenderer as cRenderer* everywhere
extern cRenderer *gpRenderer;                 // 0x00549dfc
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

// What renderer slot +0x44 hands back. EVERY name here is [inferred] -- TODO G1: the slot ROLES are
// measured from this body but the address is not a symbol in LR2.MAP, so no name is attested. The
// ARGUMENT COUNTS are measured and are load-bearing (they fix the emitted push count):
//   +0x04 FOUR args, +0x08 ONE, +0x4c ONE, +0x50 NONE, +0x78 ONE (a pointer), +0x80 ONE (a pointer),
//   +0x90 TWO (an int and a pointer).
struct cSplVertexTarget {
    virtual void v00();                            // +0x00
    int  Lock(int a, int b, int c, int d);         // +0x04   slot 1   (0,0,1,0) at 0x004d2a99
    void Fn08(int a);                              // +0x08   slot 2   (1)      at 0x004d2bb7
    virtual void p03();  virtual void p04(); virtual void p05(); virtual void p06();
    virtual void p07();  virtual void p08(); virtual void p09(); virtual void p10();
    virtual void p11();  virtual void p12(); virtual void p13(); virtual void p14();
    virtual void p15();  virtual void p16(); virtual void p17(); virtual void p18();
    void Fn4c(int a);                              // +0x4c   slot 19  (0)      at 0x004d2aac
    void Fn50();                                   // +0x50   slot 20           at 0x004d2b1c
    virtual void p21();  virtual void p22(); virtual void p23(); virtual void p24();
    virtual void p25();  virtual void p26(); virtual void p27(); virtual void p28();
    virtual void p29();
    void Fn78(void *p);                            // +0x78   slot 30           at 0x004d2ad1
    virtual void p31();
    void Fn80(void *p);                            // +0x80   slot 32           at 0x004d2af2
    virtual void p33();  virtual void p34(); virtual void p35();
    void Fn90(int a, void *p);                     // +0x90   slot 36  (0, ptr) at 0x004d2b11
};

// cRenderer views. MEASURED ANOMALY (do not fix it): the two slot-+0x44 call sites push DIFFERENT
// argument counts on the SAME object (0x00549dfc) -- FOUR pushes at 0x004d27ee (0xb, w, 1, 1) and THREE
// at 0x004d2a87 (0xb, w, 1). No single declaration can emit both, and every vtable call in this body is
// callee-cleaned (only two add esp sites exist in 501 instructions, both for the two direct cdecl
// calls), so the OG TU plainly carried two views. Two views it is; the arity gap is reported as a
// named gap. Slot +0x100 is 2-arg at BOTH sites, so it is not ambiguous.
struct cRendererSplPads {                          // cRenderer slots 0..16
    virtual void p00();  virtual void p01(); virtual void p02(); virtual void p03();
    virtual void p04();  virtual void p05(); virtual void p06(); virtual void p07();
    virtual void p08();  virtual void p09(); virtual void p10(); virtual void p11();
    virtual void p12();  virtual void p13(); virtual void p14(); virtual void p15();
    virtual void p16();
};
struct cRendererSpl4 : cRendererSplPads {          // the group-0 site: FOUR args at slot 17
    void *Fn44(int fmt, unsigned short count, int uvCount, int flag);   // +0x44
    virtual void q18();  virtual void q19(); virtual void q20(); virtual void q21();
    virtual void q22();  virtual void q23(); virtual void q24(); virtual void q25();
    virtual void q26();  virtual void q27(); virtual void q28(); virtual void q29();
    virtual void q30();  virtual void q31(); virtual void q32(); virtual void q33();
    virtual void q34();  virtual void q35(); virtual void q36(); virtual void q37();
    virtual void q38();  virtual void q39(); virtual void q40(); virtual void q41();
    virtual void q42();  virtual void q43(); virtual void q44(); virtual void q45();
    virtual void q46();  virtual void q47(); virtual void q48(); virtual void q49();
    virtual void q50();  virtual void q51(); virtual void q52(); virtual void q53();
    virtual void q54();  virtual void q55(); virtual void q56(); virtual void q57();
    virtual void q58();  virtual void q59(); virtual void q60(); virtual void q61();
    virtual void q62();  virtual void q63();
    void *Fn100(int a, int b);                     // +0x100  slot 64
};
struct cRendererSpl3 : cRendererSplPads {          // the group-1 site: THREE args at slot 17
    void *Fn44(int fmt, unsigned short count, int uvCount);             // +0x44
    virtual void q18();  virtual void q19(); virtual void q20(); virtual void q21();
    virtual void q22();  virtual void q23(); virtual void q24(); virtual void q25();
    virtual void q26();  virtual void q27(); virtual void q28(); virtual void q29();
    virtual void q30();  virtual void q31(); virtual void q32(); virtual void q33();
    virtual void q34();  virtual void q35(); virtual void q36(); virtual void q37();
    virtual void q38();  virtual void q39(); virtual void q40(); virtual void q41();
    virtual void q42();  virtual void q43(); virtual void q44(); virtual void q45();
    virtual void q46();  virtual void q47(); virtual void q48(); virtual void q49();
    virtual void q50();  virtual void q51(); virtual void q52(); virtual void q53();
    virtual void q54();  virtual void q55(); virtual void q56(); virtual void q57();
    virtual void q58();  virtual void q59(); virtual void q60(); virtual void q61();
    virtual void q62();  virtual void q63();
    void *Fn100(int a, int b);                     // +0x100  slot 64
};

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
    char *self = (char *)this;
    if (*(int *)(self + 0x60) < 2)                 // fewer than two sections: nothing to build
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
    int n = (*(int *)(self + 0x5c) != 0) ? *(int *)(self + 0x60) : *(int *)(self + 0x60) - 1;
    int t = n * 8;
    SPL_G0[0].f0 = (short)(t * 4);
    SPL_G0[0].f2 = (short)(t * 8);
    if (*(int *)(self + 0x5c) == 0)
        SPL_G0[0].f2 = (short)(SPL_G0[0].f2 + 8);

    SPL_G0[0].fc = (cVertexBuffer *)((cRendererSpl4 *)gpRenderer)->Fn44(
        0xb, SPL_G0[0].f2, 1, 1);

    int idx = 0;
    if (*(int *)(self + 0x5c) == 0)
        Fn4d1f70(&idx);                            // 0x004d1f70 PC-only, UNNAMED [address placeholder]
    for (int i = 0; i < *(int *)(self + 0x60) - 1; i++)
        MakeSectionVertices(idx, i);               // 0x004d1980 (LR2.MAP 13976, ret 8)
    if (*(int *)(self + 0x5c) != 0)
        MakeSectionVertices(idx, *(int *)(self + 0x60) - 1);

    SPL_G0[0].f10 = (cPrimitiveBuffer *)((cRendererSpl4 *)gpRenderer)->Fn100(
        0, (int)SPL_G0[0].f0 * 3);

    if (((cSplIndexBuffer *)SPL_G0[0].f10)->Lock(0, (int)SPL_G0[0].f0 * 3, 1) == 1) {
        int limit = n * 8;
        if (*(int *)(self + 0x5c) != 0)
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
            char *dst = *(char **)((char *)SPL_G0[0].f10 + 0x14);
            memcpy(dst, (char *)tri, len);
            *(int *)((char *)SPL_G0[0].f10 + 0x14) += 0x18;
            v += 8;
        }

        if (*(int *)(self + 0x5c) != 0) {          // closed spline: cap the last section round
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
            char *dst = *(char **)((char *)SPL_G0[0].f10 + 0x14);
            memcpy(dst, (char *)cap, len);
            *(int *)((char *)SPL_G0[0].f10 + 0x14) += len;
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

    g1->f0 = (short)*(int *)(self + 0x60);
    g1->f2 = (short)(*(int *)(self + 0x60) * 2);
    cSplVertexTarget *vt = (cSplVertexTarget *)((cRendererSpl3 *)gpRenderer)->Fn44(
        0xb, (unsigned short)(*(int *)(self + 0x60) * 2), 1);
    g1->fc = (cVertexBuffer *)vt;

    if (vt->Lock(0, 0, 1, 0) == 1) {
        ((cSplVertexTarget *)g1->fc)->Fn4c(0);
        for (unsigned short j = 0; j < (unsigned short)*(int *)(self + 0x60); j++) {
            cSplSection *sec =
                (cSplSection *)((char *)*(int *)(self + 0x58) + (int)j * 0x20);
            ((cSplVertexTarget *)g1->fc)->Fn78(sec);
            Vector up1(0.0f, 0.0f, 1.0f);
            ((cSplVertexTarget *)g1->fc)->Fn80(&up1);
            float uv1[2];
            uv1[0] = 0.0f;
            uv1[1] = 0.0f;
            ((cSplVertexTarget *)g1->fc)->Fn90(0, uv1);
            ((cSplVertexTarget *)g1->fc)->Fn50();
            // The OG evaluates the three components right-to-left onto the FPU stack (z, y, x) and then
            // stores x, y, z -- i.e. an explicit 3-arg Vector(...) temporary, NOT an operator+ (Maths.h
            // declares no operator+ for Vector).
            Vector sum(sec->a.x + sec->b.x, sec->a.y + sec->b.y, sec->a.z + sec->b.z);
            ((cSplVertexTarget *)g1->fc)->Fn78(&sum);
            Vector up2(0.0f, 0.0f, 1.0f);
            ((cSplVertexTarget *)g1->fc)->Fn80(&up2);
            float uv2[2];
            uv2[0] = 0.0f;
            uv2[1] = 0.0f;
            ((cSplVertexTarget *)g1->fc)->Fn90(0, uv2);
            ((cSplVertexTarget *)g1->fc)->Fn50();
        }
        ((cSplVertexTarget *)g1->fc)->Fn08(1);
    }

    g1->f10 = (cPrimitiveBuffer *)((cRendererSpl4 *)gpRenderer)->Fn100(3, (int)g1->f0 * 2);
    if (((cSplIndexBuffer *)g1->f10)->Lock(0, 0, 1) == 1) {
        int pair0 = 0;
        for (unsigned short q = 0; q < (unsigned short)*(int *)(self + 0x60); q++) {
            unsigned short rec[2];
            rec[0] = (unsigned short)pair0;
            rec[1] = (unsigned short)(pair0 + 1);
            int   len = 4;
            char *dst = *(char **)((char *)g1->f10 + 0x14);
            memcpy(dst, (char *)rec, len);
            *(int *)((char *)g1->f10 + 0x14) += 4;
            pair0 += 2;
        }
        ((cSplIndexBuffer *)g1->f10)->Unlock(1, 1);
    }

    m->radius = g_10000_535458;                    // 10000.0f
}

#undef SPL_G0
