#ifndef LR2_MODELS_H
#define LR2_MODELS_H

#include "ShadowInfo.h"

// cModel — a loaded model resource. PS2 oracle / LR2.MAP owner: Models.cpp. Registered spine home:
// include/Models.h (this file). The object is large and its fields are reached by byte offset by the
// owner TU (Models.cpp): detailLevels ptr @+0xc (records stride 0x14: groupCount@+8, groupRecs@+0x10),
// detailCount @+0x20; each group record (stride 0x3c) has texstageCount@+0x18 (signed short) and 8-byte texstage entries from +0x1c,
// indexed 0..texstageCount-1: mov edx,[esi+ecx*8+1ch] at 0x004a7458 and
// lea eax,[esi+edx*8+1ch] at 0x004a746c. An entry is {void *tex @+0x00, short stageId @+0x04},
// so rec+0x20 is ENTRY 0's stageId halfword, which is where a previous reader got a stale
// +0x20 (ReplaceTexture folds entry+4 into its disp8: lea eax,[esi+edx*8+20h] at 0x004a95e4).
// Measured 2026-10-21 from retail bytes: docs/evidence/models/
// note-texstage-base-0x1c-vs-0x20-2026-10-21.md Method-only view — consumers cast (char*)this + off, no field layout is pinned.
struct cFile;   // File.h (declared-only cross-TU view for the chunk readers)

struct cRenderGroup;
struct cRenderObject;
struct Vector;

// Models.cpp, cDetailLevel::Delete and vizReset on PC and PAL (stride 0x14).
struct cDetailLevel {
    int f0, f4;
    int groupCount;       // +0x08
    Vector *groupData;    // +0x0c, per-group position offsets (PC/PAL Render)
    cRenderGroup *groups; // +0x10

    cDetailLevel();
    void Delete();
};

struct cModelResources {
    short *m_ids;                             // +0  u16 ID table: textures, then materials
    short  m_numTextures;                     // +4  (also the material base index)
    short  m_numMaterials;                    // +6

    cModelResources() : m_ids(0), m_numTextures(0), m_numMaterials(0) {}

    void  Initialise(int numTextures, int numMaterials);  // 0x4a9710
    void  Shutdown();                         // 0x4a9750
    void  UnloadResources();                  // 0x4a9770
    int   GetTexture(int index) const;        // 0x4a97e0
    int   GetMaterial(int index) const;       // 0x4a97f0
    void  SetTexture(int index, int id);      // 0x4a9810
    void  SetMaterial(int index, int id);     // 0x4a9830
    void  Reset();                            // 0x4a97d0
};

struct cModel {
    // Only the fields used by reconstructed consumers are modeled here.
    unsigned m_magic;          // +0x00, MDL2 in the PC/PAL inline constructor [inferred]
    int   m_solidShadow;        // +0x04  set to 1 by SetShadowable on a flag==1 (solid) shadow build [name inferred]
    float m_radius;             // +0x08, PAL/PC RenderShadowVolume sphere radius
    cDetailLevel *m_detailLevels; // +0x0c
    cDetailLevel *m_fadeGroups; // +0x10, optional groups used while fading [inferred]
    // ADDITIVE 04.12.2026 (Lego Berg Racer.cpp raw cleanup): the model's bounding box. cLegoBergRacer::
    // InitialiseObject 0x0043e100 hands *m_boundingBox to sShadowInfo::SetDimensions(cBoundingBox&,float,float);
    // the PS2 twin 0x00360210 reads the same +0x14 for that cBoundingBox& argument. [name inferred]
    struct cBoundingBox *m_boundingBox; // +0x14
    struct cRenderSkin *m_skin; // +0x18, loaded from the SKN0 chunk
    int m_unknown1c;           // +0x1c [inferred]
    int m_detailCount;         // +0x20, PC/PAL ReplaceTexture/FinaliseRenderGroups
    int m_referenceCount;      // +0x24 [inferred], Read initialises to 1
    struct sShadowInfo *m_shadowInfo; // +0x28  ShadowInfo.h; ReadShadowInfo/DeleteShadowInfo/operator=
    cModelResources m_resources; // +0x2c (PC/PAL constructor/destructor)
    char _pad34[0x0c];          // +0x34..+0x3f
    struct cCollisionShell *m_collShell;         // +0x40  cCollisionShell* (ResetCollData)
    int   m_collSize;           // +0x44  shell size (ResetCollData)

    // PC Read 0x4a7d40 and PAL 0x20a860 inline this constructor, including resources.
    cModel() : m_magic(0x324c444d), m_solidShadow(0), m_radius(0.0f),
        m_detailLevels(0), m_fadeGroups(0), m_boundingBox(0), m_skin(0),
        m_unknown1c(0), m_detailCount(0), m_referenceCount(1), m_shadowInfo(0),
        m_collShell(0), m_collSize(0) {}

    // cModel::Read(const char*, int, int, int)  — the model-load factory. STATIC (cdecl, no this): loads a
    // model file by name and returns the constructed cModel* (PS2 cModel::Read 0x20a860).
    static cModel *Read(const char *name, int a, int b, int c);   // 0x004a7d40
    static float MipScreenSize; // PC 0x00549bd8, PAL/MAP name
    static int NoMipping;      // PC 0x0058a170, PAL/MAP name
    void Render(struct cRenderObject &object); // PC 0x004a7250, PAL 0x00209a90
    void RenderDirectly(struct cRenderObject &object) const; // PC 0x004a7510, PAL 0x00209e80

    void ReplaceTexture(int oldId, int newId);                    // 0x004a95b0
    void FinaliseRenderGroups();                                  // 0x004a9020
    void SetShadowable(int enable, const char *name, int flag);   // 0x004a9630
    void RenderShadowVolume(struct cRenderObject &object) const; // PC 0x004a9680, PAL 0x0020cc80
    void BuildShadowVolume(struct cRenderObject &object) const;  // PC 0x004c6980, PAL 0x00267230
    // [inferred name] Both passes of PC 0x4bd900 / PAL 0x2f64c0 retain this
    // full-width null-or-faces query before testing its result.
    int HasShadowVolume() const {
        if (m_shadowInfo == 0)
            return 0;
        return m_shadowInfo->m_faces != 0;
    }
    void ProduceShadowInfo(int flag, const char *name);           // 0x004c5bb0 [declared-only]
    void DeleteShadowInfo();                                      // 0x004c6c90 [DONE base] shadow-info teardown;
                                                                  // tail-calls gpRenderer->ShutdownProjectedShadows() (0x4be860)
    // The .MDL chunk readers Read() dispatches to (all declared-only cross-TU here; owners in Models.cpp/Shadows.cpp).
    void ReadModel(const char *name, cFile &f, int b, int c);     // 0x004a8140
    int  ReadCollisionData(cFile &f, unsigned tag, int size);     // 0x004a80c0
    void ReadShadowInfo(cFile &f, unsigned tag, int size);        // 0x004c6e80 [declared-only; DEFERRED Tier-2:
    // 350B loader, tag 'SHA0', GetMemSys/Alloc reload pattern (same floor risk as DeleteShadowInfo) + shared
    // helper 0x004be650 = cRenderer::InitialiseProjectedShadows (518B; NAMED 2026-08-01 from the twin of
    // ProduceShadowInfo, which calls it as InitialiseProjectedShadows__9cRendererFv -- see Renderer.h).
    // Not clean/easy: local-aggregate build + fn-ptr callback 0x0043b860 + LoadTexture + vcalls.]
    // ORACLE-ATTESTED (t239): `ResetCollData__6cModelFP15cCollisionShellUi`. PC-outlined while
    // the PS2 inlines it into ReadCollisionData -- which removes the ADDRESS, not the NAME: the
    // address-less symbol list still carries it. Frees any existing collision shell (@+0x40), then
    // stores the given shell + size (@+0x40 / +0x44). The row signature is
    // (cCollisionShell*, unsigned int); the declared (void*, int) spelling is a separate
    // param-type question, deliberately left alone here.
    void ResetCollData(void *shell, int size);                 // 0x004a7d00 [REIMPL base — per-branch reg-coloring]

    // 0x004a7ba0 (PS2 __dt__6cModelFv 0x0020a5c0). NON-VIRTUAL — the body stores no vtable.
    // NOTE: declaring this makes cModel non-trivially destructible; every TU that includes this
    // header was re-verified when it was added (all use cModel by POINTER only).
    // 0x004a9070 (PS2 __as__6cModelFRC6cModel) -- deep copy assignment.
    cModel &operator=(const cModel &o);
    ~cModel();
};

// cModelTracker (Models.cpp) — the global model-reference table (gModelTracker @0x579168). A count @+0
// followed by fixed 0x88-byte entries {model ptr @+0, refcount @+0x84}. DeleteModel drops one reference
// and, when the last one goes, compacts the array down and frees the model.
struct sModelDelDtor { ~sModelDelDtor(); };   // ~cModel 0x004a7ba0 (declared-only, non-virtual)

// --- cModel::~cModel callees (declared-only; every name from the PS2 twin __dt__6cModelFv 0x0020a5c0) ---
// NOTE: cModelResources and cDetailLevel are ALREADY defined in src/models/Models.cpp (the owner TU);
// they are deliberately NOT redefined here — that would trip the dup-type ratchet.
// cCollisionSystem::FreeMemory(cCollisionShell*&) — STATIC (the twin passes no `this`).
extern void ModelCollisionFreeMemory(void **shell);                    // 0x004b9890
// Placeholder-virtual view of the renderer's primary vtable: only slot 88 (+0x160) is vcalled here.
// PS2 reaches it at +0x168 — the documented PS2 = PC + 8. Uniquely named to avoid colliding with the
// other per-TU renderer views. GENERATED, not hand-typed.
struct cModelRendererVT {
    virtual void p00();     virtual void p01();     virtual void p02();     virtual void p03();
    virtual void p04();     virtual void p05();     virtual void p06();     virtual void p07();
    virtual void p08();     virtual void p09();     virtual void p10();     virtual void p11();
    virtual void p12();     virtual void p13();     virtual void p14();     virtual void p15();
    virtual void p16();     virtual void p17();     virtual void p18();     virtual void p19();
    virtual void p20();     virtual void p21();     virtual void p22();     virtual void p23();
    virtual void p24();     virtual void p25();     virtual void p26();     virtual void p27();
    virtual void p28();     virtual void p29();     virtual void p30();     virtual void p31();
    virtual void p32();     virtual void p33();     virtual void p34();     virtual void p35();
    virtual void p36();     virtual void p37();     virtual void p38();     virtual void p39();
    virtual void p40();     virtual void p41();     virtual void p42();     virtual void p43();
    virtual void p44();     virtual void p45();     virtual void p46();     virtual void p47();
    virtual void p48();     virtual void p49();     virtual void p50();     virtual void p51();
    virtual void p52();     virtual void p53();     virtual void p54();     virtual void p55();
    virtual void p56();     virtual void p57();     virtual void p58();     virtual void p59();
    virtual void p60();     virtual void p61();     virtual void p62();     virtual void p63();
    virtual void p64();     virtual void p65();     virtual void p66();     virtual void p67();
    virtual void p68();     virtual void p69();     virtual void p70();     virtual void p71();
    virtual void p72();     virtual void p73();     virtual void p74();     virtual void p75();
    virtual void p76();     virtual void p77();     virtual void p78();     virtual void p79();
    virtual void p80();     virtual void p81();     virtual void p82();     virtual void p83();
    virtual void p84();     virtual void p85();     virtual void p86();     virtual void p87();
    virtual void ReleaseModel(void *model);   // slot 88 -> +0x160
};
// The global is gpRenderer (ORACLE-ATTESTED; include/Renderer.h). This header used to declare its
// own `g_modelRenderer` for 0x00549dfc -- a second symbol on the render god-object. The VIEW TYPE
// above stays and is reached by cast (alias collapse 2026-07-30); Models.cpp has gpRenderer.
void operator delete(void *p);                // 0x004a41b0

// cModelFileInfo: PC tracker strides 0x88 bytes; name occupies +4..+0x83.
// PC returns a full-width truth value. Member names inferred from readers.
struct cModelFileInfo {
    cModel *model;
    char name[128];
    int refcount;
    int IsModelSame(const char *name);  // PC 0x4a7900, PAL 0x20a3d0
    void StoreNewRecord(cModel *model, const char *name); // PC 0x4a79a0, PAL Read inline
};
struct cModelTracker {
    int         count;          // +0x00
    cModelFileInfo entries[512];   // +0x04, PAL Read / PC StoreNewModel scan 0x200 slots
    cModel *GetLoadedModelPointer(const char *name); // PC 0x4a79e0
    void StoreNewModel(cModel *model, const char *name); // PC 0x4a7a30
    void AddNewReference(cModel *model); // PC 0x4a7b20
    int DeleteModel(cModel *model);   // 0x004a7a70
};

// The global model-reference table (an OBJECT, not a pointer). ATTESTED: LR2.MAP carries
// `ModelTracker (object,global) found in Models.cpp`, so this header is its home.
// Declared here 2026-07-30 (alias closure). Award Display.cpp reached the same object through an
// invented `struct sModelTracker { void DeleteModel(void *); }` whose own comment admitted it was
// cModelTracker::DeleteModel; because C++ mangles the TYPE into a data symbol, that spelling made
// 0x00579168 into TWO symbols under ONE name -- ?gModelTracker@@3UcModelTracker@@A and
// ?gModelTracker@@3UsModelTracker@@A. A by-name alias scan cannot see that pair; it took counting
// DECORATED symbols (tools/alias_value.py) to surface it.
extern cModelTracker gModelTracker;   // 0x00579168

#endif // LR2_MODELS_H
