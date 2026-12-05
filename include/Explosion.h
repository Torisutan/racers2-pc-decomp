#ifndef LR2_EXPLOSION_H
#define LR2_EXPLOSION_H

// Explosion effect subsystem (Explosion Manager.cpp / Explosion Effects.cpp).
// PS2 oracle: cExplosionManager + cExplosionList + the cExplosion<Type> effect hierarchy
// (LR2.MAP). PC cluster ~0x00471000-0x00474100; anchored via the texture-path string
// "game data\\common\\textures\\explosion2\\combined.tga" @0x00547554 (ref in the PC
// cExplosionManager::Initialise FUN_00473250).
//
// Effect class hierarchy (PS2 ctor of cExplosionFireball installs three vtables in order):
//   cEffectRenderer  ->  cExplosionRenderer  ->  cExplosion<Type>
// On PC MSVC folds cEffectRenderer+cExplosionRenderer into one base ctor (FUN_00473aa0).
//
// Effect vtable slot layout (byte offsets): +0 Initialise, +4 Update, +8 Render,
//   +0x10 Shutdown, +0x14 Reinitialise.

#include "Models.h"     // cModel::ReplaceTexture (0x004a95b0) — the debris model is re-skinned once per burst
#include "RenderBatchVT.h"  // cRenderBatchVT — the shared batch-draw vtable view used by RenderDirectly
// The global is gpRenderer (ORACLE-ATTESTED). This header used to declare `g_explRenderer` for
// 0x00549dfc -- a second symbol. The batch VIEW TYPE stays, reached by cast (collapse 2026-07-30).
#include "Renderer.h"   // cRenderer spine + gpRenderer @0x00549dfc
#include "Maths.h"      // Vector -- now held by value (cExplosionFireball/BlastRing/SmokingDebris/ScreenFlash)

// A fixed-capacity pool of same-type effect objects (one per type, embedded in the manager).
struct cExplosionList {
    void *base;        // +0x00  contiguous array of `capacity` effect objects
    int   stride;      // +0x04  sizeof one element
    int   capacity;    // +0x08
    int   activeCount; // +0x0c

    void *GetElementByIndex(int idx);   // 0x00473b30  base+stride*idx, or 0 if idx>=capacity  [inferred]
    void  Destroy();                    // 0x00473ec0  Shutdown() every element, free the pool   [inferred]
    inline struct cEffectObj *GetElement();  // PS2 GetElement__14cExplosionListFv 0x002f04e0 (multidef =
                                             // header inline); claim the first free element. Defined below.
};

// 0x00473210 is NOT a free helper -- it is cExplosionManager::ReinitialiseElements, declared as a
// MEMBER of the class below. MEASURED 2026-10-19, packet
// docs/evidence/explosion/spine-00473210-thiscall-2026-10-19.md: all SEVEN OG call sites
// (0x004739f7 0x00473a04 0x00473a11 0x00473a1e 0x00473a2b 0x00473a38 0x00473a45, every one inside
// cExplosionManager::Initialise) execute `mov ecx,ebp` -- EBP is `this`, set by the 0x00473258
// `mov ebp,ecx` -- before `call 0x00473210`. That is the __thiscall member shape. The header used
// to declare `void __stdcall ExplosionReinitAll(int, cExplosionList*)`, wrong on both counts:
// __stdcall (no ecx) and an invented name. Oracle name: LR2.MAP:11468
// ReinitialiseElements__17cExplosionManagerFiP14cExplosionList. The callee ends `ret 8`, which
// fits BOTH conventions and therefore proves nothing on its own; the CALLERS are the evidence.

// Polymorphic effect instance. Only the vtable + the +0x04 active flag are touched by the
// manager; the six declared-only virtuals reproduce the exact vtable-slot call offsets
// (Update slot1/+4, Render slot2/+8, Shutdown slot4/+0x10, Reinitialise slot5/+0x14).
struct cEffectObj {
    virtual void Initialise();     // slot 0  (+0x00)
    virtual int  Update();         // slot 1  (+0x04)  returns 0 when the effect has finished
    virtual void Render();         // slot 2  (+0x08)
    virtual void slot3() {}          // slot 3  (+0x0c)
    virtual void Shutdown();       // slot 4  (+0x10)
    virtual void Reinitialise();   // slot 5  (+0x14)
    int active_flag;               // +0x04  set to 0 when returned to its pool
};

// cExplosionList::GetElement()  (PS2 0x002f04e0, LR2.MAP "multidef" -> header inline; PC inlines it into
// cExplosionManager::AddToList 0x00473f00). Statement shape copied from the PS2 twin: early-out when the
// pool is full, then walk the elements by the runtime stride and claim the first inactive one.
inline cEffectObj *cExplosionList::GetElement()
{
    cEffectObj *e = (cEffectObj *)base;
    if (activeCount == capacity)
        return 0;
    for (int i = 0; i < capacity; i++) {
        if (e->active_flag == 0) {
            e->active_flag = 1;
            return e;
        }
        e = (cEffectObj *)((char *)e + stride);
    }
    return 0;
}

// One entry of the manager's active list: {owning pool, live effect instance} (8 bytes).
struct sActiveEntry {
    void      *pool;   // +0x00  cExplosionList* the element came from
    cEffectObj *elem;  // +0x04
};

// cBGRA as the explosion Initiate* family passes it: BY VALUE, built through a real 4-byte constructor
// at 0x00474280 (the OG reserves the outgoing arg slot with `push ecx`, points ecx at it, and constructs
// in place). The CANONICAL cBGRA (include/Overlay.h) is a plain POD with no constructor; adding one there
// would suppress its implicit default ctor and force a re-verify of every TU that includes Overlay.h, so
// this TU takes a uniquely-named local view instead (the documented dup-ratchet escape).
struct cExplBGRA {
    unsigned char b, g, r, a;
    // 0x00474280. The parameter is SIGNED, and that is BYTE EVIDENCE, not a preference: the OG shifts
    // it with `sar` for >>8 and >>16. An `unsigned` parameter emits `shr` there and misses by exactly
    // those two instructions (measured 31s). (>>24 is `shr` in both -- only the low byte survives.)
    cExplBGRA(int packed);        // 0x00474280
    // *** DO NOT ADD A DECLARED-ONLY COPY CONSTRUCTOR HERE. MEASURED AND REVERTED t284. ***
    // `cExplBGRA(const cExplBGRA &);` does buy the CALLER-side shape the Initiate row (0x004741d0) has
    // wanted since 20n -- it switches MSVC from "build the temp in a stack local and push the loaded
    // dword" to the OG's "reserve the outgoing slot and construct in place" (`push ecx; mov ecx,esp;
    // push K; call ctor`), taking Initiate 77.5% -> 97.7% and making cBonusPickup::StateInAir's landed
    // arm instruction-exact. **But it is not free, and the claim that it only changes call sites is
    // FALSE.** Making the class non-trivially-copyable also changes how a CALLEE receives it by value:
    // InitiateHotFragments 0x00473fb0 fell from byte-identical to 44.1% (29 OG insns vs 30 ours, an
    // extra `push edi` at the head) and InitiateBlastRing 0x00474010 broke the same way. The gate
    // caught both. **The OG's own callee bytes are the evidence that settles it: they are byte-exact
    // under the TRIVIALLY-COPYABLE model, so the real class does NOT have a user-declared copy ctor,
    // and whatever produces the OG's caller-side in-place construction is something else.** Never
    // trade a byte-identical row for a near-match.
};

// Explosion effect manager — only the active-list view (first three fields) is modelled here.
struct cExplosionManager {
    sActiveEntry *active;     // +0x00
    int           activeCap;  // +0x04
    int           activeCount;// +0x08
    // LAYOUT 03.12.2026 (ExplosionManager.cpp raw cleanup). Pool order/strides from Initialise; texture
    // roles from the three LoadTexture paths (names [inferred]).
    cExplosionList m_fireballs;       // +0x0c  pool 0  cExplosionFireball (stride 0x30, 0x20)
    cExplosionList m_hotFragments;    // +0x1c  pool 1  cExplosionHotFragments (stride 0xfcc, 8)
    cExplosionList m_blastRings;      // +0x2c  pool 2  cExplosionBlastRing (stride 0xac8, 8)
    cExplosionList m_pool3;           // +0x3c  pool 3  Sparks|CampFire (TODO T1)
    cExplosionList m_smokingDebris;   // +0x4c  pool 4  cExplosionSmokingDebris (stride 0x1fc, 0x20)
    cExplosionList m_screenFlash;     // +0x5c  pool 5  cExplosionScreenFlash (1)
    cExplosionList m_pool6;           // +0x6c  pool 6  (TODO T1)
    int            m_ringTex[16];     // +0x7c  ring01..ring16.tga
    int            m_texExplosion;    // +0xbc  explosion2\combined.tga (fireball elements)
    int            m_texFireball;     // +0xc0  fireball\combined.tga (volcanic boulder)
    int            m_texSnowflake;    // +0xc4  snowflakes\snowflake2.tga (hot fragments, smoking debris)
    cModel        *m_debrisModel;     // +0xc8  default debris model (element 0 of pool 4)
    int            m_reskinned;       // +0xcc  one-shot "debris texture already swapped" latch

    void  Render();          // 0x00473c60  call Render() on every active element
    int   Update();          // 0x00473bf0  call Update() on every active element; swap-remove dead; ret 0
    void *AddToList(cExplosionList *list);  // 0x00473f00  claim a free pool slot + track it [inferred]
    cExplosionManager();     // 0x004731f0  clears active(+0) + 7 pool-slot heads (+0xc stride 0x10)
    void  Initialise();      // 0x00473250  build the whole subsystem once, else re-init every
                        //   pool. Non-virtual: the manager is never vtable-reached (zero absolute
                        //   references to that address in the image).
    void  ReinitialiseElements(int count, cExplosionList *list);
                        // 0x00473210  Reinitialise() the first `count` elements of one pool.
                        //   __thiscall member, TWO stack args (callee pops 8). The body never
                        //   reads `this` -- a member that ignores this compiles to exactly this.
                        //   Inlined per-pool on PS2, so the oracle has no PS2 .text address for
                        //   it (name attested at LR2.MAP:11468/11460 only).

    // The rest of the Initiate* family, all declared-only (reloc-masked) and all name-confirmed by the
    // PS2 twin of Initiate: their PARAMETER COUNTS match the LR2.MAP signatures exactly, which is what
    // pins each PC address to its PS2 name. On PS2 the pool-claim block is inlined into every branch of
    // Initiate; on PC each one is its own out-of-line function, which is why the twin is 904B and the PC
    // dispatcher only 175B.
    void InitiateFireball(const Vector &pos, float scale);                        // 0x00473f80
    void InitiateHotFragments(const Vector &pos, float scale, float speed, int count,
                              cExplBGRA colour, float life);                      // 0x00473fb0
    // 31p: the colours stay `cExplBGRA` -- Initiate (0x004741d0) constructs both as cExplBGRA
    // TEMPORARIES through the 0x00474280 ctor, which is the whole reason that view exists. The OG
    // forwards both values untouched (raw 32-bit pushes), so ONE type must run the length of the
    // chain; see cExplosionBlastRing::Initiate, whose attested cBGRA it stands in for.
    void InitiateBlastRing(const Vector &pos, float scale, float radius, float speed, float delay,
                           cExplBGRA inner, cExplBGRA outer, const Vector *axis);  // 0x00474010
    void InitiateScreenFlash(unsigned colour, const Vector *at, float in, float out); // 0x00474120
    // 0x004741d0 (PS2 Initiate__17cExplosionManagerFRC6Vectorfi 0x002f0ae0) — the flag dispatcher.
    void Initiate(const Vector &pos, float scale, int flags);

    // 0x00474070 (PS2 0x002f0770) — arm `count` smoking-debris elements out of the +0x4c pool at `pos`.
    // The debris pool is pool #4; the manager's own fields used here are all past the modelled prefix and
    // are reached by raw offset: +0xc4 (an int handed to each element), +0xc8 (default debris cModel*),
    // +0xcc (one-shot "texture already swapped" flag). `scale` is accepted and DROPPED — the PS2 twin
    // passes a literal 0.0f in that slot too, so it is dead in both builds, not a PC divergence.
    void InitiateSmokingDebris(const Vector &pos, float scale, int count, cModel *model);

    // 0x00474170 (PS2 InitiateVolanicBoulder__17cExplosionManagerFRC6VectorffP6cModel -- the
    // misspelling is the ORACLE'S, kept verbatim). ATTESTED: it is the only Initiate* in LR2.MAP left
    // unclaimed once the other six are matched by address, and its parameter list is exactly the four
    // slots `ret 0x10` proves. Arms ONE element of the same +0x4c debris pool InitiateSmokingDebris
    // uses, behind the same RNG-singleton gate, but with a fixed 100.0f/8 burst and the manager's
    // +0xc0 rather than +0xc4.
    void InitiateVolanicBoulder(const Vector &pos, float d, float e, cModel *model);
};
typedef char _chk_cExplosionManager_ring[((unsigned)&((cExplosionManager *)0)->m_ringTex == 0x7c) ? 1 : -1];
typedef char _chk_cExplosionManager_latch[((unsigned)&((cExplosionManager *)0)->m_reskinned == 0xcc) ? 1 : -1];

// Global particle manager (PC 0x0067a318); FreeParticle is __thiscall (OG 0x004bd590).
#include "Particles.h"   // cParticleManager + gParticleManager (spine owner: Particles.cpp)
#include "CollisionSystem.h"   // cCollisionSystem::Enable/DisableCollisions @0x004b9850/0x004b9830

// cEffectRenderer -> cExplosionRenderer: the REAL abstract bases of the effect family (04.12.2026).
// PC vtable 0x00532db0 (cExplosionRenderer): slots 0/1/2/4 = _purecall 0x0051a08f, slot 3 = the empty
// RenderDirectly stub 0x00403930 (PS2 cEffectRenderer::RenderDirectly, 8 B), slot 5 = the empty
// Reinitialise stub 0x004038d0 (PS2 cExplosionRenderer::Reinitialise, 8 B). PS2 twin of the SmokingDebris
// ctor (0x002efce0) stores vt cEffectRenderer, vt cExplosionRenderer, `sw zero,4(a0)`, own vt: so the +0x04
// clear is cExplosionRenderer's ctor body and cEffectRenderer's ctor is implicit. On PC MSVC emits
// `[+4]=0; [0]=vt` with the dead base vptr stores eliminated -- the OG 0x00473aa0 / 0x00473be0 shape
// (measured 04.12.2026). Explosion-family only: Rain.h/Snow.h/FlameTrail.h carry their own flattened
// TU-local cEffectRenderer views and are never included together with this header.
struct cEffectRenderer {
    virtual void Initialise() = 0;              // slot 0 (+0x00)
    virtual int  Update() = 0;                  // slot 1 (+0x04)
    virtual void Render() = 0;                  // slot 2 (+0x08)
    virtual void RenderDirectly(void *) {}      // slot 3 (+0x0c)
    virtual void Shutdown() = 0;                // slot 4 (+0x10)
    virtual void Reinitialise() = 0;            // slot 5 (+0x14)
};

// Shared intermediate base (PS2 cExplosionRenderer). The out-of-line PC constructor is 0x00473aa0.
// Its field initializer and derived-class inlining under SP5 /Ob2 reproduce the original constructor stores.
struct cExplosionRenderer : cEffectRenderer {
    int field4;   // +0x04  cleared by the ctor; the manager zeroes it when an element returns to its pool

    cExplosionRenderer();
    virtual void Reinitialise() {}              // slot 5: PS2 cExplosionRenderer::Reinitialise (empty)
};

// cExplosionFireball — one explosion-effect subclass. Modelled non-polymorphic (fields only);
// the one virtual dispatch (Shutdown's tail-call) goes through the cEffectObj vtable cast.
struct cExplosionFireball : cExplosionRenderer {
    cExplosionFireball() {}
    void *particle;  // +0x08  cParticle* owned while the effect is live
    Vector m_pos;    // +0x0c  [inferred] Render's GetZOrder key (attested Vector by GetZOrder's signature)
    // POSITIONAL NAMES -- nothing attests these six. Read only by Update (0x004711b0): +0x18/+0x1c are
    // a pre-incremented life counter and its limit; +0x20/+0x24/+0x28 are a 16.16 cursor, its per-frame
    // step and its wrap value; +0x2c is copied unchanged into the first dword of the particle's
    // 20-byte block at +0x20.
    int   field18;   // +0x18
    int   field1c;   // +0x1c
    int   field20;   // +0x20
    int   field24;   // +0x24
    int   field28;   // +0x28
    int   field2c;   // +0x2c  copied into the particle's texture handle (cParticle::m_tex.handle)

    void Initialise();     // 0x00471180  particle = 0
    void Reinitialise();   // 0x00471190  gParticleManager.FreeParticle(particle); particle = 0
    int  Update();         // 0x004711b0  (vtable slot 1) advance the cursor, rebuild the particle UVs
    void Shutdown();       // 0x004718c0  tail-call this->Reinitialise() (vtable slot 5)
    void Render();         // 0x00471280  (vtable slot 2) submit the live particle to the device
    // 0x004712c0 [declared-only, POSITIONAL name -- unattested]. Arms a freshly claimed fireball slot.
    // Called only from cExplosionManager::InitiateFireball, which supplies a LITERAL 80.0f for the
    // second argument and 0x10 for the third; the fourth is the manager's field at +0xbc.
    void Init4712c0(const Vector &pos, float scale, int count, int host);
};

// cExplosionHotFragments — effect subclass holding a particle array + live count. Shutdown ICF-
// folds to cExplosionFireball::Shutdown (0x4718c0), so it is not a distinct target.
struct cExplosionHotFragments : cExplosionRenderer {
    cExplosionHotFragments() {}
    void *particles[1000]; // +0x08 .. +0xfa8
    int   count;           // +0xfa8  live particle count
    // UNATTESTED NAMES, read only by Update (0x004714d0) -- the roles come from that body: +0xfb8 is
    // bumped by 1.0f every tick and compared against +0xfbc, and +0xfc0 accumulates +0xfc4.
    char  padfac[0xc];     // +0xfac .. +0xfb7
    float age;             // +0xfb8
    float life;            // +0xfbc
    float fade;            // +0xfc0
    float fadeRate;        // +0xfc4
    int fieldfc8;          // +0xfc8 [inferred], pool stride 0xfcc (PC Initialise 0x00473250)

    void Initialise();     // 0x00471450  zero the first `count` particle slots, count = 0
    void Reinitialise();   // 0x00471480  FreeParticle each of the first `count`, zero it, count = 0
    int  Update();         // 0x004714d0  (vtable slot 1) age, then free-all or integrate every particle
    void Render();         // 0x004715d0, PS2 0x002ec1a0
    void RenderDirectly(void *); // 0x004716e0, PS2 0x002ec270
    void Shutdown();       // 0x004718c0 (ICF), PS2 0x002ec590
    // 0x004718d0 [declared-only, POSITIONAL name -- unattested]. Arms a freshly claimed slot. Seven
    // arguments; InitiateHotFragments supplies scale*0.15f and PhysicsFPS*speed for the two float slots.
    void Init4718d0(const Vector &pos, float scale, float speed, int host, int count,
                    cExplBGRA colour, float life);
};

#include "Overlay.h"   // cBGRA -- Initiate takes two BY VALUE (pulled up; the later include is a no-op)

// cExplosionBlastRing — effect subclass with 24 ring-segment records (stride 0x70) at +0x0c.
#include "RenderQuad.h"   // sRenderQuad -- the 0x70 mode-3 quad record (shared with cQuadRing)
struct cExplosionBlastRing : cExplosionRenderer {
    // 24 ring-segment quads; Render submits each with DrawBatch(3). Ctor 0x00473b80 builds them.
    sRenderQuad m_quads[24];   // +0x008 .. +0xa88
    // Scalar state, names [inferred] from Update/Render/Initiate (roles in their comments).
    Vector  m_centre;          // +0xa88  ring centre (refreshed from m_follow each Render)
    float   m_radius;          // +0xa94  inner radius = phase (Update: += m_growth)
    float   m_maxRadius;       // +0xa98  Update returns m_radius < m_maxRadius; Render fades past half of it
    float   m_width;           // +0xa9c  outer radius = inner + width
    float   m_growth;          // +0xaa0
    float   m_aa4;             // +0xaa4  Update: += m_aa8
    float   m_aa8;             // +0xaa8  Initiate's `stored_aa8`
    int     m_cursor;          // +0xaac  16.16 material cursor
    int     m_cursorStep;      // +0xab0
    int     m_cursorWrap;      // +0xab4
    int    *m_materials;       // +0xab8  indexed by m_cursor >> 16
    cBGRA   m_colour1;         // +0xabc
    cBGRA   m_colour2;         // +0xac0
    const Vector *m_follow;    // +0xac4

    cExplosionBlastRing();  // 0x00473b80  double-vtable ctor; constructs an inner array per record
    void Initialise();   // 0x00471b80  fill each of the 24 records with the default segment pattern
    void Shutdown() {}   // PC 0x00479030, PS2 0x002ed010: empty
    int  Update();       // 0x00471bc0  advance the ring timers/phase; return alive (a94 < a98)
    void Render();       // 0x00471c30  (vtable slot 2, 0x00532ea0) rebuild the 50-Vector ring, scatter
                       // 24 segment records and submit each one (GetZOrder + DrawBatch mode 3)

    // 0x00471f40. FULL SIGNATURE FROM THE PS2 MANGLING
    // (Initiate__19cExplosionBlastRingFRC6VectorfffffiPi5cBGRA5cBGRAPC6Vector): a const Vector&, FIVE
    // floats, an int, an int*, TWO cBGRA BY VALUE, and a const Vector*. Seed the ring burst: position
    // (from `follow` when given, else `pos`), radius/growth, a 16.16 fade increment derived from
    // cAtomPhysics::PhysicsDeltaMS, and the two colours -- which are RNG-picked from three presets
    // when both are passed as 0.
    // CORRECTED 31p: parameter 5 was declared `int flags`, contradicting the PS2 mangling quoted
    // directly above it (`fffff` = FIVE consecutive floats) and this row's recorded ps2_name. The OG
    // call site at 0x00474010 settles it -- it forwards that slot with a plain 32-bit `push edx`, the
    // way MSVC passes an unchanged float; an int parameter would have forced a conversion. Renamed
    // positionally because nothing is known about it beyond the raw store to +0xaa8.
    // The two colours are ATTESTED `cBGRA` (`5cBGRA` in the mangling above). They are spelled with the
    // TU-local cExplBGRA view, which is the same four bytes plus the ctor cBGRA cannot carry: the whole
    // Initiate* chain forwards these values untouched, so a second type here would invent a conversion
    // the OG does not perform. The attested name is preserved in this row's ps2_name.
    void Initiate(const Vector &pos, float radius, float width, float growth, float stored_aa8,
                  float lifetime, int a, int *b, cExplBGRA c1, cExplBGRA c2, const Vector *follow);
};
typedef char _chk_cExplosionBlastRing[(sizeof(cExplosionBlastRing) == 0xac8) ? 1 : -1];   // manager pool stride

// The generic array-element construct helper (0x00401020) + the trivial POD element ctor (0x00409190),
// both now shared. ExplosionEffects.cpp (renamed from Explosion.cpp at t1252) constructs its ring
// inner-element pool with them.
#include "ArrayConstruct.h"   // ArrayConstruct (0x00401020), TrivialElementCtor (0x00409190)

#include "GenMobile.h"
struct sInitGeneralMobile;

// PS2 Initialise (0x002eee00) constructs cGeneralMobile then installs cBoulderObject's two vtables.
// PC 0x00473ab0 does the same; the allocation is 0x188. This is not cGeneralMobileFadable (0x18c).
struct cBoulderObject : cGeneralMobile {
    cBoulderObject(eObjType type, sInitGeneralMobile *init); // 0x00473ab0
    virtual void objSlot12(); // Render, PC 0x00472d60 / PS2 0x002ee670
    virtual void objSlot13(int); // RenderDirectly, PC 0x00472e20
    float m_fadeTimer;        // +0x180 [inferred], reset by SmokingDebris::Reinitialise
    float m_fadeAmount;       // +0x184 [inferred], Render passes it to the render object
};
typedef char _chk_cBoulderObject[(sizeof(cBoulderObject) == 0x188) ? 1 : -1];

// cExplosionSmokingDebris — effect subclass with a fixed 110-slot particle array.
// Real subclass of cExplosionRenderer (vtable 0x00532eb0: Initialise 0x472110, Update 0x4721b0, Render
// 0x472490, RenderDirectly 0x4724d0, Shutdown 0x4725a0, Reinitialise 0x472120).
struct cExplosionSmokingDebris : cExplosionRenderer {
    void *particles[110];  // +0x08 .. +0x1c0
    // Burst state, names [inferred] from Initiate (0x004725d0) / RenderDirectly / SetupParticleTexture.
    int    m_1c0;          // +0x1c0  Initiate: 0
    float  m_1c4;          // +0x1c4  Initiate: PhysicsFPS * 20 (or * 10)
    int    m_1c8;          // +0x1c8  Initiate: 0
    float  m_1cc;          // +0x1cc  Initiate: 50.0f (or 10.0f)
    int    m_1d0;          // +0x1d0  Initiate: 0
    int    m_1d4;          // +0x1d4  Initiate: -1 (or 0xffff8000)
    int    m_1d8;          // +0x1d8  Initiate: 0
    int    m_animStep;     // +0x1dc  16.16 step (0 = no textured particles; RenderDirectly/SetupParticleTexture test it)
    int    m_animWrap;     // +0x1e0  (spin << 16) - 1
    int    m_texHandle;    // +0x1e4  Initiate's `count`; BeginBatch handle / particle texture handle
    Vector m_pos;          // +0x1e8
    cBoulderObject *m_debris;   // +0x1f4, the owned 0x188-byte boulder
    void  *m_sound;        // +0x1f8  sound object handed back by the sound system  [TODO T8]

    cExplosionSmokingDebris();  // 0x00473be0  empty body: the compiler emits [+4]=0; [0]=vt (0x532eb0)
    virtual void Initialise();          // 0x00472110  zero all 110 particle slots (rep stosd)
    virtual int  Update();              // 0x004721b0  (slot 1) [declared-only, IDENTIFIED]
    virtual void Reinitialise();        // 0x00472120  free all 110 particles, then restart the debris render object @+0x1f4
    virtual void Shutdown();            // 0x004725a0  FreeParticle every one of the 110 slots (fixed do-while)
    void ToggleDebrisObject(int on);   // 0x00472c80 (thiscall) [inferred]
    virtual void Render();                     // 0x00472490 (vtable slot 2) -- submit the debris render object
    virtual void RenderDirectly(void *ctx);    // 0x004724d0 (PS2 RenderDirectly__23cExplosionSmokingDebrisFPv 0x002ed870)
    void SetupParticleTexture(void *p);// 0x00472b70 [declared-only] (PS2 SetupParticleTexture__23cExplosionSmokingDebrisFP9cParticle)
    // 0x004725d0 [declared-only] — arm this element: position, model and the fixed burst parameters.
    // Signature is the PS2 oracle's: Initiate__23cExplosionSmokingDebrisFRC6VectorP6cModelfiiff.
    void Initiate(const Vector &pos, cModel *model, float a, int b, int c, float d, float e);
};
typedef char _chk_cExplosionSmokingDebris[(sizeof(cExplosionSmokingDebris) == 0x1fc) ? 1 : -1];   // pool stride

// The debris render object embedded at cExplosionSmokingDebris+0x1f4; only vtable slot 4 (+0x10, Init) is vcalled.
struct cDebrisRenderObj { virtual void v0() {} virtual void v1() {} virtual void v2() {} virtual void v3() {} virtual void Init(); };

// The sub-object cExplosionScreenFlash forwards its Reinitialise/Shutdown to (its field @+8).
// Targets 0x004b2e00 / 0x004b2e20 live in another TU; declared-only here for the reloc'd calls.
#include "Overlay.h"   // cOverlay -- Free 0x004b2e00 / SetVisibility 0x004b2e20 are the real
                      // names behind the former cOverlay::Shutdown / ::Reset.

// cExplosionScreenFlash — thin effect whose lifecycle just drives an overlay sub-object @+8.
struct cExplosionScreenFlash : cExplosionRenderer {
    cExplosionScreenFlash() {}
    cOverlay *overlay; // +0x08
    // Roles ATTESTED by Init4730e0 (which stores its parameters here); names [inferred].
    float     m_level;      // +0x0c  `a`: flash level, aged by Update
    float     m_fadeStep;   // +0x10  subtracted from m_level per Update
    Vector    m_pos;        // +0x14  world position (valid when m_hasPos == 1)
    int       m_hasPos;     // +0x20
    float     m_range;      // +0x24  `out`: Render fades by distance / m_range

    void Initialise();   // 0x00472e30, PS2 cExplosionScreenFlash::Initialise
    void Reinitialise();  // 0x00472f70  overlay->Reset(0)
    void Shutdown();      // 0x004730d0  tail-call overlay->Shutdown()
    void Render();        // 0x00472ff0 (slot 2) fade the flash overlay by camera distance
    // 0x00472f80, 0x65 bytes. NAMED BY PS2 ORDER between two ROWED anchors of this same class: the
    // oracle runs Reinitialise (0x2ee960) -> Update (0x2ee970) -> Render (0x2eea50), and on PC this
    // body sits exactly between the rowed Reinitialise 0x00472f70 and Render 0x00472ff0. Corroborated
    // by ARITY (bare `ret`, matching the no-arg Fv symbol) and by the body, which ages the fade.
    // Returns non-zero while the flash is still active. Non-virtual: nothing derives from this class.
    int  Update();
    // 0x004730e0 [declared-only, POSITIONAL name -- unrowed and unattested]. Arms a screen flash.
    // InitiateScreenFlash supplies a literal 1.0f for the second argument and a per-physics-step fade
    // fraction for the third; the last two are its own `at` and `out` forwarded untouched.
    void Init4730e0(unsigned colour, float a, float fadeStep, const Vector *at, float out);
};

#endif // LR2_EXPLOSION_H
