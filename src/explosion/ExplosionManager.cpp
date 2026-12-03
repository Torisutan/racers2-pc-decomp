// ExplosionManager.cpp -- the cExplosionManager translation unit (PC reconstruction).
// PS2 oracle compiland: Explosion Manager.cpp. Split out of Explosion.cpp at t247: every
// function at or above OG 0x004731f0 is attributed to this compiland by LR2.MAP, which is
// NOT the same set as "the cExplosionManager class" -- cExplosionBlastRing::ctor,
// cExplosionSmokingDebris::ctor, cExplosionRenderer::ctor, cExplosionList::GetElementByIndex,
// cExplosionList::Destroy, ReinitialiseElements and cExplBGRA::ctor live here too, because a
// ctor is emitted in the TU that instantiates the object. See include/Explosion.h for layout.
// Backend: base (SP6 9782) /O2 -- pinned by the goldens re-blessed under this path.


#include "CollisionSystem.h"   // cCollisionSystem::Enable/DisableCollisions @0x004b9850/0x004b9830
#include "FileName.h"   // sFileName (128-byte path holder) + String24
#include "Maths.h"         // Vector -- the template record builds four of them
#include "Object.h"        // eObjType (the by-value type tag whose 0x00401410 ctor the OG inlines)
#include "SoundInterface.h" // cSoundInterface::GetSoundSystem(int) @0x004af2f0
#include "Explosion.h"
#include "MobilePhysics.h"  // cAtomPhysics::PhysicsDeltaMS
#include "PoolConstants.h"
#include "Random.h"        // cRandomWrapper::GetRandomWrapper

// cExplosionRenderer vtable (PC 0x00532db0). Address is reloc-masked at link; the extern only
// needs to exist so MSVC emits the reloc'd vtable store.
extern int vt_cExplosionRenderer;
// cExplosionSmokingDebris vtable (PC 0x00532eb0).
extern int vt_cExplosionSmokingDebris;
// cExplosionBlastRing vtable (PC 0x00532e98).
extern int vt_cExplosionBlastRing;

// cExplosionList::GetElementByIndex(int)  (OG 0x00473b30, 0x1a bytes) — bounds-checked index
// getter into the pool. Guard operand order matches OG (`idx >= capacity`). Name [inferred];
// on PS2 this accessor is inlined into cExplosionManager::Initialise.
void *cExplosionList::GetElementByIndex(int idx)
{
    if (idx >= capacity)
        return 0;
    return (char *)base + stride * idx;
}

// The inline form of cExplosionList::GetElementByIndex used at the manager's foreach call sites
// (early-return guard so the inlined layout is `jl compute; xor; jmp`, matching OG).
static __inline cEffectObj *ExplosionElement(cExplosionList *l, int i)
{
    if (i >= l->capacity)
        return 0;
    return (cEffectObj *)((char *)l->base + l->stride * i);
}

// cExplosionManager::ReinitialiseElements(int, cExplosionList*)  (OG 0x00473210, 0x34 bytes)
// — Reinitialise() the first `count` elements. Element fetch is the guarded index expression
// inlined (not a call). __thiscall member: the body never reads `this`, so the CALLEE bytes are
// identical to the old __stdcall rendering; only the SEVEN CALL SITES change shape (measured
// 2026-10-19, docs/evidence/explosion/spine-00473210-thiscall-2026-10-19.md).
void cExplosionManager::ReinitialiseElements(int count, cExplosionList *list)
{
    for (int i = 0; i < count; i++)
        ExplosionElement(list, i)->Reinitialise();
}

// cExplosionList::Destroy()  (OG 0x00473ec0, 0x3e bytes) — reverse-iterate, Shutdown() each
// element, free the pool, null the base. Name [inferred].
void cExplosionList::Destroy()
{
    if (base != 0) {
        for (int i = capacity; --i >= 0; )
            ExplosionElement(this, i)->Shutdown();
        ::operator delete(base);
        base = 0;
    }
}

// cExplosionManager::cExplosionManager()  (OG 0x004731f0, 0x1c; PS2 __ct__17cExplosionManagerFv 0x2eedd0) —
// clear the active-list head (+0) and the 7 pool-slot heads (+0xc, stride 0x10). cap(+4)/count(+8) are left
// for Initialise.
cExplosionManager::cExplosionManager()
{
    active = 0;                   // +0x00 active-list head
    m_fireballs.base     = 0;     // +0x0c
    m_hotFragments.base  = 0;     // +0x1c
    m_blastRings.base    = 0;     // +0x2c
    m_pool3.base         = 0;     // +0x3c
    m_smokingDebris.base = 0;     // +0x4c
    m_screenFlash.base   = 0;     // +0x5c
    m_pool6.base         = 0;     // +0x6c
}

// --- TU-LOCAL VIEWS USED ONLY BY cExplosionManager::Initialise() ------------------------------
// Every type below is a byte-shaped view whose only job is to make Initialise() emit the observed
// instruction sequence. None is used by another TU, so none goes in include/Explosion.h. Pool class
// identity comes from the slot-0 callee of the vptr the build loop stores: five of the seven are
// attested by a DONE row. Pools 3 and 6 are the MEASURED-IMPOSSIBLE pair -- their two vtables are
// byte-identical in all six slots because every slot is an ICF fold hub, so NO class name may be
// attached to either (evidence-00473250 section 9, TODO T1).
extern int vt_cExplFireball;        // 0x00532de0  pool 0  cExplosionFireball      (slot0 0x00471180 DONE)
extern int vt_cExplHotFragments;    // 0x00532dc8  pool 1  cExplosionHotFragments  (slot0 0x00471450 DONE)
extern int vt_cExplPool3;           // 0x00532d98  pool 3  Sparks|CampFire, UNRESOLVED [TODO T1]
extern int vt_cExplScreenFlash;     // 0x00532d80  pool 5  cExplosionScreenFlash   (slot0 0x00472e30)
extern int vt_cExplPool6;           // 0x00532d68  pool 6  the other half of that pair [TODO T1]

// Pools 0/1/5/6: the shared base ctor is called OUT OF LINE and the element's own vptr is stored
// after it -- precisely what a derived ctor with a class-body body emits, and what the bytes show
// (`call 0x00473aa0` at 0x00473417/0x00473484/0x0047360c/0x00473662, then `mov [e],vptr`).
struct cExplEltFireball : cExplosionRenderer {              // stride 0x30, capacity 0x20
    char _rest[0x30 - sizeof(cExplosionRenderer)];
    cExplEltFireball() { vtable = (void *)&vt_cExplFireball; }
};
struct cExplEltHotFragments : cExplosionRenderer {          // stride 0xfcc, capacity 8
    char _rest[0xFCC - sizeof(cExplosionRenderer)];
    cExplEltHotFragments() { vtable = (void *)&vt_cExplHotFragments; }
};
struct cExplEltScreenFlash : cExplosionRenderer {           // stride 0x28, capacity 1
    char _rest[0x28 - sizeof(cExplosionRenderer)];
    cExplEltScreenFlash() { vtable = (void *)&vt_cExplScreenFlash; }
};
struct cExplEltPool6 : cExplosionRenderer {                 // stride 0x8, capacity 8
    cExplEltPool6() { vtable = (void *)&vt_cExplPool6; }
};
// Pool 3's construct is FULLY INLINE and stores the BASE vptr and then the own vptr (two
// consecutive stores to [e]). Keep the redundant store: MSVC emits it and the byte layer flags its
// absence. `volatile` is what stops the first store being optimised away -- the same trick
// cExplosionBlastRing::cExplosionBlastRing above uses.
struct cExplEltPool3 {                                      // stride 0x8, capacity 0x10
    void *vtable;
    int   field4;
    cExplEltPool3()
    {
        field4 = 0;
        *(int volatile *)&vtable = (int)&vt_cExplosionRenderer;
        *(int *)&vtable = (int)&vt_cExplPool3;
    }
};
// Pools 2 and 4 call their OWN out-of-line ctor (0x00473b80 / 0x00473be0) and store nothing after it.
struct cExplEltBlastRing {                                  // = cExplosionBlastRing, stride 0xac8
    void *vtable; int field4; char _rest[0xAC8 - 8];
    cExplEltBlastRing();                                    // 0x00473b80
};
struct cExplEltSmokingDebris {                              // = cExplosionSmokingDebris, stride 0x1fc
    void *vtable; int field4; char _rest[0x1FC - 8 - 8];
    void *renderObj;       // +0x1f4  the boulder this function arms
    void *soundHandle;     // +0x1f8  the sound object the sound system hands back  [TODO T8]
    cExplEltSmokingDebris();                                // 0x00473be0
    void  ToggleDebrisObject(int on);                       // 0x00472c80
};

// The boulder: 0x188 bytes. Its ctor 0x00473ab0 forwards (eObjType, sInitGeneralMobile*) to
// cGeneralMobile::cGeneralMobile 0x004bce10 and stores its vptr pair at +0x00/+0x58. The name is
// [inferred]: content-attested by the two vtables it stores, but LR2.MAP has NO cBoulderObject ctor
// line because PS2 inlined it into THIS very row (TODO T2).
struct cExplBoulder {
    char _obj[0x188];
    cExplBoulder(eObjType type, void *init);                // 0x00473ab0 [inferred cBoulderObject ctor]
};
// Slot 4 of that vtable is cGeneralMobile::InitialiseObject 0x004bced0 and the OG reaches it as a
// vcall (`mov edx,[eax]` / `call [edx+10h]` at 0x00473829), so it must stay virtual. The spine
// cGeneralMobile declares InitialiseObject NON-virtual, hence this never-instantiated view.
struct cExplBoulderV {
    virtual void v0(); virtual void v1(); virtual void v2(); virtual void v3();
    virtual void InitialiseObject();                        // vtbl +0x10  = 0x004bced0
};

// cSoundInterface slots 13 (+0x34) and 17 (+0x44): the spine header carries both only as
// placeholders, and renaming them there would oblige a re-verify of every dependent TU for one
// function's benefit. Same convention as WeaponPickups.cpp's sWpSoundSys.
struct cExplSoundSys {
    virtual void v0();  virtual void v1();  virtual void v2();  virtual void v3();
    virtual void v4();  virtual void v5();  virtual void v6();  virtual void v7();
    virtual void v8();  virtual void v9();  virtual void v10(); virtual void v11();
    virtual void v12();
    virtual void Configure(void *init, void *owner, int mode);   // slot 13 (vtbl +0x34)
    virtual void v14(); virtual void v15(); virtual void v16();
    virtual void *Acquire(void *owner, const String24 *name);    // slot 17 (vtbl +0x44)
};
struct cExplObjSound {                                      // the object slot 17 returns
    virtual void v0();
    virtual void SetFlags(int f);                           // slot 1 (vtbl +0x08)
    virtual void v2(); virtual void v3(); virtual void v4();
    virtual void SetRange(float lo, float hi);              // slot 5 (vtbl +0x2c)
};

// The one-shot template record. Field ORDER is byte evidence (the rep movsd counts 13 / 14 / 32 and
// every store displacement); the NAMES are descriptive. PS2: ExplosionObjectGM, 0xf0 (LR2.MAP:24006).
// EVERY member is a char array on purpose: String24/sFileName carry user-declared ctors and MSVC
// would default-construct them, but the OG calls NO default ctor anywhere in this block.
struct sExplInitNames {                                     // GM +0x00, 0x34
    int  kind;                                              // +0x00  written 2
    char name[0x18];                                        // +0x04  "Explosion Object", then sprintf'd
    char sub[0x18];                                         // +0x1c  ""
};
// TU-local 0xC view of Vector, used ONLY by the folded template ctor below. The OG calls NO Vector
// ctor anywhere in this block (evidence-00473250 section 6b: 16 callee targets, none of them
// ??0Vector@@QAE@MMM@Z) -- it writes the three floats straight into a frame slot and copies them
// dword-by-dword into the record. include/Maths.h's Vector has an OUT-OF-LINE 3-float ctor, so a
// `Vector` MEMBER here makes MSVC 6 emit (a) that call and (b) an implicit
// sExplInitMotion/sExplInitMotion2 default ctor, neither of which the OG has. A class-body ctor is
// implicitly inline, so it expands INTO the temporary; the user-declared dtor is what makes MSVC 6
// materialise that temporary in the frame instead of constructing in place (the shape that closed
// 0x0045ee90). The size is asserted, so no record offset moves.
// A BY-CONST-REF USER `operator=` HERE DOES NOT WORK -- measured 2026-10-19 (GaussImpl, compile 3),
// reverted. The OG materialises each 3-float rvalue in a slot (zeros written into one slot twice at
// 0x004732a2..28 and 0x004732c0..cc; (1,1,1) written as three immediates at 0x00473305/31b/327 and
// then READ BACK at 0x0047330f/31b/327 before the record stores at 0x0047332b/349/350), which looks
// exactly like an rvalue bound to a by-ref parameter. Adding `const sExplVec3 &operator=(const
// sExplVec3 &)` in the class body did NOT reproduce it: the frame STAYED 716, the function got
// SMALLER (578 insns vs 586, further from the OG's 611) and control-flow dropped to 97.7 -- MSVC 6
// folds a ref-bound rvalue copy completely. Its apparent skeleton gain (50.1 vs 46.4) was the
// sequence-alignment cliff, not convergence: INSERT fell 43 -> 5 on 8 FEWER instructions.
struct sExplVec3 {
    float x, y, z;
    sExplVec3(float a, float b, float c) : x(a), y(b), z(c) {}
    ~sExplVec3() {}
};
typedef char _chk_sExplVec3[(sizeof(sExplVec3) == 0x0C) ? 1 : -1];
struct sExplInitMotion {                                    // 0x28  POD: the OG calls NO ctor here
    float  v0[3];                                           // +0x00 (0,0,0)
    float  v1[3];                                           // +0x0c (0,0,0)
    float  f18, f1c, f20, f24;                              // +0x18 1.0  +0x1c 2.0  +0x20 0.8  +0x24 0
};
struct sExplInitMotion2 {                                   // GM +0x34, 0x38  POD
    sExplInitMotion m;                                      // +0x00
    float  f28;                                             // +0x28 1000.0f
    float  vec[3];                                          // +0x2c (1,1,1)
};
typedef char _chk_sExplInitMotion[(sizeof(sExplInitMotion) == 0x28) ? 1 : -1];
typedef char _chk_sExplInitMotion2[(sizeof(sExplInitMotion2) == 0x38) ? 1 : -1];
// The whole build lives in the CONSTRUCTOR so that MSVC's block-scope-static guard covers it: the
// guard bit is set first (`or dl,1` / `mov [0x00571cac],dl` at 0x00473291, BEFORE the ctor runs) and
// everything below then runs exactly once. The three flag writes at +0xec are `and al,0FEh` /
// `and al,0FDh` / `and eax,3` on ONE load/store pair; they provably store 0, but the C form is
// UNRESOLVED (TODO T3) -- do NOT "simplify" them to `= 0`, which changes the bytes.
struct sExplInitTemplate {                                  // 0xf0 = PS2 ExplosionObjectGM
    sExplInitNames   names;                                 // +0x00
    sExplInitMotion2 motion;                                // +0x34
    char             model[0x80];                           // +0x6c the .md2 path
    unsigned int     flags;                                 // +0xec
    // The body lives IN THE CLASS BODY on purpose: it is implicitly `inline`, which is what makes
    // MSVC 6 fold the whole construct into Initialise() -- the OG has no out-of-line call here
    // (0x00473291 sets guard bit 1, then the rep movsd's write the static IN PLACE).
    sExplInitTemplate()
    {
        // PATH LITERALS ARE FULL PATHS, not bare filenames (evidence section 0 item 10): there is no
        // runtime prefix concatenation here, so a bare tail would load the wrong file -- and the byte
        // diff would NOT catch it immediately. Only this one .md2 path and the .vag below are literals.
        // STATEMENT ORDER IS THE OG'S (its insns 16-84): rock's ctor, then the whole motion record
        // built in the frame WITHOUT any ctor call, then the two String24s, then the 13/14/32-dword
        // copies into the static. MEASURED 2026-10-19 (Fahrenheit VI): this order does NOT move the
        // frame -- the three orders tried (rock/m/m2/strings, strings-first, named-vector locals) all
        // emit the same 588 instructions, and only making the Vector locals ADDRESSABLE grows the
        // frame (716 -> 728). The OG's rock-at-frame-top placement (L+0x264) is still unreproduced.
        sFileName rock("game data\\common\\effects\\explosions\\models\\rock.md2");

        sExplInitMotion m;
        *(sExplVec3 *)m.v0 = sExplVec3(0.0f, 0.0f, 0.0f);
        *(sExplVec3 *)m.v1 = sExplVec3(0.0f, 0.0f, 0.0f);
        m.f18 = 1.0f;
        m.f1c = 2.0f;
        m.f20 = 0.8f;
        m.f24 = 0.0f;

        sExplInitMotion2 m2;
        m2.m = m;                                               // rep movsd, 10 dwords
        *(sExplVec3 *)m2.vec = sExplVec3(1.0f, 1.0f, 1.0f);
        m2.f28 = 1000.0f;

        // The OG materialises TWO separate String24 objects here (0x00473337 and 0x00473361 take the
        // addresses of two DISTINCT slots, L+0x1CC and L+0x1B4, adjacent), ctor's both with
        // String24::String24(const char*) 0x004A2130, and copies each into the record with a 6-dword
        // rep movsd off the ctor's returned `this` (mov esi,eax at 0x00473368 / 0x0047338C).
        String24 objName("Explosion Object");
        String24 nulName("");
        sExplInitNames t;
        t.kind = 2;
        *(String24 *)t.name = objName;
        *(String24 *)t.sub  = nulName;
        names = t;                                              // rep movsd, 13 dwords
        motion = m2;                                            // rep movsd, 14 dwords

        *(sFileName *)model = rock;                             // rep movsd, 32 dwords

        flags &= ~1u;
        flags &= ~2u;
        flags &= 3u;
    }
    ~sExplInitTemplate() {}                                 // empty -> the bare-ret thunk 0x00473b70
};
typedef char _chk_sExplInitTemplate[(sizeof(sExplInitTemplate) == 0xF0) ? 1 : -1];

// Wrappers so MSVC emits a guard bit + atexit registration for the two name statics (the bare-ret
// thunks 0x00473b60 / 0x00473b50). The mem-initializer is what makes the ctor run IN PLACE at the
// static's own address (`mov ecx,offset X` / `push <literal>` / `call <ctor>`).
struct sExplStaticName {
    String24  d;
    sExplStaticName(const char *s) : d(s) {}
    ~sExplStaticName() {}
};
struct sExplStaticFileName {
    sFileName d;
    sExplStaticFileName(const char *s) : d(s) {}
    ~sExplStaticFileName() {}
};

// The 0x11c sound-init record handed to sound-system slot 13 (the WeaponPickups.cpp sInitPickupFX
// family). Offsets are exact -- each is a real store in the body. `tag` is the ONLY member with a
// ctor, which is why the OG default-constructs exactly that one slot (+0xb0) and no other.
struct sExplSoundInit {
    char     name[0x18];      // +0x000 copied from template.names.name (the sprintf'd boulder name)
    char     soundName[0x18]; // +0x018 copied from the SoundName static
    char     soundFile[0x80]; // +0x030 copied from the SoundFileName static (0x20 dwords)
    String24 tag;             // +0x0b0 default-constructed, then assigned "Empty"
    int   c8;                 // +0x0c8  NEVER written by the OG
    float cc, d0, d4;         // +0x0cc..+0x0d4  1.0f each
    int   d8;                 // +0x0d8  1, then 0 -- the redundant store IS in the OG
    int   dc;                 // +0x0dc  1
    int   e0;                 // +0x0e0  NEVER written by the OG (the PS2 twin writes 1 there)
    int   e4;                 // +0x0e4  5
    float e8;                 // +0x0e8  30.0f
    float ec;                 // +0x0ec  150.0f
    int   tail[11];           // +0x0f0 .. +0x118  eleven zeroes
};
typedef char _chk_sExplSoundInit[(sizeof(sExplSoundInit) == 0x11C) ? 1 : -1];

// One hop of the +0xC8 tail fetch: [renderObj+0x48] is a pointer to an object whose +8 is read. The
// interiors of both objects are unattested, so this is a declared-only cross-TU view in the same
// style as sExplRandomWrapper below (TODO T4).
struct sExplDebrisLink { char _pad00[0x48]; int field48; };

extern "C" int sprintf(char *buf, const char *fmt, ...);    // 0x00519f9f (the vendored CRT blob)

// cExplosionManager::Initialise()  (OG 0x00473250, 0x846 = 2118 bytes; PS2
// Initialise__17cExplosionManagerFv 0x002eee00 0xe78 -- LR2.MAP:17710).
//
// TWO PATHS behind `if (active != 0)`. RE-INIT reinitialises every element of all seven pools and
// then unwinds the active table. BUILD constructs the whole subsystem once: three block-scope
// statics (the 0xf0 template record, the sound name, the sound file name) whose guards MSVC packs
// into ONE byte at 0x00571cac, one bit each in DECLARATION order (bit 1 / bit 2 / bit 4), with the
// three bare-ret destructor thunks 0x00473b70/60/50; the active-entry table, sized by the SUM of the
// seven pool capacities (105 = 0x69, stored as ONE immediate at 0x004733ec) times 8 = 0x348; the
// seven pooled arrays; three named textures plus sixteen sprintf'd ring textures; and one
// cBoulderObject per smoking-debris element.
//
// POOL (stride, capacity) AND CONSTRUCT SHAPE -- the seven heads are the +0x10-strided block at
// +0x0c..+0x6c (the cExplosionList view already in include/Explosion.h):
//   0 +0x0c 0x30  x0x20  base ctor OUT-OF-LINE, then own vptr   cExplosionFireball
//   1 +0x1c 0xfcc x8     base ctor OUT-OF-LINE, then own vptr   cExplosionHotFragments
//   2 +0x2c 0xac8 x8     own ctor 0x00473b80                    cExplosionBlastRing
//   3 +0x3c 0x8   x0x10  FULLY INLINE, TWO vptr stores          Sparks|CampFire [TODO T1]
//   4 +0x4c 0x1fc x0x20  own ctor 0x00473be0                    cExplosionSmokingDebris
//   5 +0x5c 0x28  x1     base ctor OUT-OF-LINE, then own vptr   cExplosionScreenFlash
//   6 +0x6c 0x8   x8     base ctor OUT-OF-LINE, then own vptr   the other of the pair [TODO T1]
// The init loop that follows each pool calls SLOT 0 (`call [edx]`, NO displacement -- the ledger's
// "slot 2" prose is wrong). Pools 0-2 compute the element address inline through the guarded
// expression; pools 3-6 call cExplosionList::GetElementByIndex. That asymmetry is in the OG.
//
// THE ELEMENT FETCH IN THE BOULDER LOOP IS GUARDED BUT THE STORE IS NOT: on a pool whose capacity is
// 0 the OG stores through a null element pointer. Reproduced, not fixed (same latent null-deref as
// InitiateScreenFlash above).
void cExplosionManager::Initialise()
{
    int i;                                      // MSVC 6 does not scope a for-init to its for statement
    // 0x0047325e `mov [ebp+0CCh],edi` sits BEFORE the 0x00473260 branch, so the one-shot
    // re-skin latch is cleared on BOTH paths, not only the build path. The build block is the
    // fall-through and the re-init block the taken (far) branch, which is what `active == 0` gives.
    m_reskinned = 0;                        // +0xcc the one-shot re-skin latch
    if (active == 0) {

        static sExplInitTemplate GM;                    // guard bit 1 of 0x00571cac
        char ringName[0x80];                        // the sprintf'd ring-texture path. The OG has it
        // at L+0x1E4 with rock immediately ABOVE it at L+0x264 (0x264+0x80 = 740 = the frame size);
        // ours has the two objects SWAPPED (rock 0x1CC, ringName 0x24C). MEASURED 2026-10-19
        // (Fahrenheit VI): this is NOT steerable by declaration order -- declaring ringName after
        // the static, before the static, and at function scope (outside the if) all emit the SAME
        // 716-byte frame at the SAME 58.9%, so the residual is MSVC's own slot choice, not a
        // source-order bug. Ruled out here; see the queue note for the full set.

        activeCount = 0;
        activeCap = 0x20 + 8 + 8 + 0x10 + 0x20 + 1 + 8; // 105 = 0x69, ONE immediate in the OG
        active = new sActiveEntry[activeCap];

        {   // ---- pool 0: cExplosionFireball ----
            cExplosionList *l = &m_fireballs;
            l->base = new cExplEltFireball[0x20];
            l->stride = 0x30;
            l->capacity = 0x20;
            l->activeCount = 0;
            for (i = 0; i < l->capacity; i++)
                ExplosionElement(l, i)->Initialise();
        }
        {   // ---- pool 1: cExplosionHotFragments ----
            cExplosionList *l = &m_hotFragments;
            l->base = new cExplEltHotFragments[8];
            l->stride = 0xFCC;
            l->capacity = 8;
            l->activeCount = 0;
            for (i = 0; i < l->capacity; i++)
                ExplosionElement(l, i)->Initialise();
        }
        {   // ---- pool 2: cExplosionBlastRing ----
            cExplosionList *l = &m_blastRings;
            l->base = new cExplEltBlastRing[8];
            l->stride = 0xAC8;
            l->capacity = 8;
            l->activeCount = 0;
            for (i = 0; i < l->capacity; i++)
                ExplosionElement(l, i)->Initialise();
        }
        {   // ---- pool 3: Sparks|CampFire, the unresolved half (TODO T1) ----
            cExplosionList *l = &m_pool3;
            l->base = new cExplEltPool3[0x10];
            l->stride = 8;
            l->capacity = 0x10;
            l->activeCount = 0;
            for (i = 0; i < l->capacity; i++)
                ((cEffectObj *)l->GetElementByIndex(i))->Initialise();
        }
        {   // ---- pool 4: cExplosionSmokingDebris ----
            cExplosionList *l = &m_smokingDebris;
            l->base = new cExplEltSmokingDebris[0x20];
            l->stride = 0x1FC;
            l->capacity = 0x20;
            l->activeCount = 0;
            for (i = 0; i < l->capacity; i++)
                ((cEffectObj *)l->GetElementByIndex(i))->Initialise();
        }
        {   // ---- pool 5: cExplosionScreenFlash ----
            cExplosionList *l = &m_screenFlash;
            l->base = new cExplEltScreenFlash[1];
            l->stride = 0x28;
            l->capacity = 1;
            l->activeCount = 0;
            for (i = 0; i < l->capacity; i++)
                ((cEffectObj *)l->GetElementByIndex(i))->Initialise();
        }
        {   // ---- pool 6: the other half of the byte-identical pair (TODO T1) ----
            cExplosionList *l = &m_pool6;
            l->base = new cExplEltPool6[8];
            l->stride = 8;
            l->capacity = 8;
            l->activeCount = 0;
            for (i = 0; i < l->capacity; i++)
                ((cEffectObj *)l->GetElementByIndex(i))->Initialise();
        }

        // The three named textures. Arg order is (name, mapType 0, -1, 1, 1) and the ids land at
        // +0xbc / +0xc0 / +0xc4; gpRenderer is RE-READ before every one of the four loads.
        m_texExplosion = gpRenderer->LoadTexture("game data\\common\\textures\\explosion2\\combined.tga", 0, -1, 1, 1);
        m_texFireball = gpRenderer->LoadTexture("game data\\common\\effects\\common\\textures\\fireball\\combined.tga", 0, -1, 1, 1);
        m_texSnowflake = gpRenderer->LoadTexture("game data\\arctic\\textures\\snowflakes\\snowflake2.tga", 0, -1, 1, 1);

        // Sixteen ring textures, ids at +0x7c..+0xbc. The counter value that is sprintf'd is the same
        // value the loop test compares against 0x10, so it is ONE value, not two.
        int *ring = m_ringTex;
        for (i = 1; i <= 0x10; i++) {
            sprintf(ringName, "game data\\common\\effects\\explosions\\textures\\ring%02d.tga", i);
            ring[i - 1] = gpRenderer->LoadTexture(ringName, 0, -1, 1, 1);
        }

        // The two name statics are constructed AFTER the ring loop, not before it: the guard-bit
        // tests sit at 0x00473747 (bit 2) and 0x00473773 (bit 4), both past the loop's back-edge at
        // 0x00473745. MEASURED 2026-10-19 (Fahrenheit VI): declaring them here instead of above the
        // loop is worth +3.9 skeleton / +1.9 control-flow. Their order relative to GM is unchanged,
        // so the one guard byte keeps bit 1 / bit 2 / bit 4 in declaration order.
        static sExplStaticName       SoundName("Lava Fire");                            // guard bit 2
        static sExplStaticFileName   SoundFileName("Game Data\\sounds\\common\\lavashot.vag"); // bit 4

        cExplSoundSys *sys = (cExplSoundSys *)cSoundInterface::GetSoundSystem(1);

        // One cBoulderObject per smoking-debris element. The bound is the literal 0x20; the element
        // fetch re-reads the pool header every iteration (0x004737bd), and `this` is RELOADED from the
        // spilled slot because EBP is the element pointer here, not `this`.
        // MEASURED 2026-10-19 (GaussImpl): writing the bound as the memory form the OG's head reads
        // (`(&m_smokingDebris)->capacity`, i.e. [this+54h]) is WORSE -- 590
        // insns vs 586, skeleton 46.0 (-0.4), control-flow 98.2 (-0.4): MSVC adds a PRE-LOOP bound
        // test (`mov eax,[ebx+84]` / `cmp eax,ebp` / `jle`) because a memory bound is not provably
        // positive, which costs an extra block, and the head we already emit reads the SAME dword
        // ([ebx+84] vs the OG's [ebp+84] -- register naming only). Reverted; the literal stays.
        for (i = 0; i < 0x20; i++) {
            cExplosionList *l = &m_smokingDebris;
            cExplEltSmokingDebris *d = (cExplEltSmokingDebris *)ExplosionElement(l, i);

            sprintf(GM.names.name, "Explosion Boulder %d", i);
            d->renderObj = new cExplBoulder(eObjType(8), &GM);       // 8 << 8 = 0x800 stored by the ctor
            ((cExplBoulderV *)d->renderObj)->InitialiseObject();     // vcall slot 4
            // TODO T5: the bit's name in cGeneralMobile/cObject is NOT established. It is a load/or/
            // store (0x00473835-0x00473840), not `or [mem],imm`, so write it that way.
            *(int *)((char *)d->renderObj + 8) = *(int *)((char *)d->renderObj + 8) | 0x400000;
            d->ToggleDebrisObject(0);

            sExplSoundInit rec;   // the OG default-constructs rec.tag (String24) INSIDE the loop
        *(String24 *)rec.name      = *(String24 *)GM.names.name;
            *(String24 *)rec.soundName = SoundName.d;
            *(sFileName *)rec.soundFile = SoundFileName.d;

            rec.d8 = 1;
            rec.dc = 1;
            rec.cc = 1.0f;
            rec.d0 = 1.0f;
            rec.d4 = 1.0f;
            rec.d8 = 0;
            rec.e4 = 5;
            rec.e8 = 30.0f;
            rec.ec = 150.0f;
            for (int k = 0; k < 11; k++)
                rec.tail[k] = 0;
            rec.tag = String24("Empty");

            sys->Configure(&rec, d->renderObj, 0);
            d->soundHandle = sys->Acquire(d->renderObj, &SoundName.d);

            cExplObjSound *snd = (cExplObjSound *)d->soundHandle;
            snd->SetFlags(0x180);
            snd->SetRange(150.0f, 250.0f);
        }

        // +0xC8 = the default debris model, taken from element 0 of pool #4 and read through TWO
        // pointers (a double dereference, not +0x48+8 address arithmetic). TODO T4.
        cExplEltSmokingDebris *d0 =
            (cExplEltSmokingDebris *)ExplosionElement(&m_smokingDebris, 0);
        sExplDebrisLink *link = *(sExplDebrisLink **)((char *)d0->renderObj + 0x48);
        m_debrisModel = *(cModel **)((char *)link + 8);
    } else {
        ReinitialiseElements(0x20, &m_fireballs);
        ReinitialiseElements(8,    &m_hotFragments);
        ReinitialiseElements(8,    &m_blastRings);
        ReinitialiseElements(0x10, &m_pool3);
        ReinitialiseElements(0x20, &m_smokingDebris);
        ReinitialiseElements(1,    &m_screenFlash);
        ReinitialiseElements(8,    &m_pool6);

        // Unwind the active table from the END. The head pointer never advances -- only the end does
        // -- and activeCount is re-read from memory every iteration (0x00473a7a), so it is NOT a
        // hoisted local counter.
        sActiveEntry *p = active;
        for (sActiveEntry *last = active + activeCount; p < last; last--) {
            p->elem->active_flag = 0;
            ((cExplosionList *)p->pool)->activeCount--;
            if (p < last - 1) {
                p->pool = (last - 1)->pool;
                p->elem = (last - 1)->elem;
            }
            activeCount--;
        }
    }
}

// cExplosionManager::Render()  (OG 0x00473c60, 0x20 bytes) — call Render() on every element in
// the active list. PS2 twin cExplosionManager::Render 0x002eff30.
void cExplosionManager::Render()
{
    sActiveEntry *p = active;
    sActiveEntry *end = active + activeCount;
    for (; p < end; p++)
        p->elem->Render();
}

// cExplosionManager::Update()  (OG 0x00473bf0, 0x69 bytes) — Update() every active element;
// swap-remove any that report finished (return 0), returning the slot to its pool. PS2 twin
// cExplosionManager::Update 0x002efe60.
int cExplosionManager::Update()
{
    sActiveEntry *p = active;
    sActiveEntry *end = active + activeCount;
    if (p < end) {
        sActiveEntry *last = end - 1;
        do {
            if (p->elem->Update() == 0) {
                cExplosionList *pool = (cExplosionList *)p->pool;
                p->elem->active_flag = 0;
                pool->activeCount--;
                if (p < end - 1) {
                    p->pool = last->pool;
                    p->elem = last->elem;
                }
                activeCount--;
                end--;
                last--;
            } else {
                p++;
            }
        } while (p < end);
    }
    return 0;
}

// cExplosionManager::AddToList(cExplosionList*)  (OG 0x00473f00, ~0x70 bytes) — scan `list`
// for the first free element (its +4 flag == 0), claim it (flag = 1), record {list, element} in
// the active list, and return it. Returns 0 if the active list is full or the pool is exhausted.
void *cExplosionManager::AddToList(cExplosionList *list)
{
    // Whole body guarded so VC6 shrink-wraps the ebx/esi/edi saves past this early-out.
    if (activeCount != activeCap) {
        int cap = list->capacity;
        char *p = (char *)list->base;
        if (list->activeCount != cap && cap > 0) {
            int i = 0;
            do {
                if (*(int *)(p + 4) == 0) {
                    *(int *)(p + 4) = 1;
                    if (p != 0) {
                        active[activeCount].pool = list;
                        active[activeCount].elem = (cEffectObj *)p;
                        activeCount++;
                    }
                    return p;
                }
                p += list->stride;
                i++;
            } while (i < cap);
        }
    }
    return 0;
}

// cExplosionSmokingDebris::cExplosionSmokingDebris()  (OG 0x00473be0, 0x10 bytes) — trivial ctor:
// zero the base field, install the vtable.
cExplosionSmokingDebris::cExplosionSmokingDebris()
{
    field4 = 0;
    vtable = (void *)&vt_cExplosionSmokingDebris;
}

// cExplosionBlastRing::cExplosionBlastRing()  (OG 0x00473b80, 0x51 bytes) — double-vtable ctor:
// install the base vtable (volatile store so it survives the later derived store), construct the
// inner element array of each of the 24 records, then install the derived vtable.
cExplosionBlastRing::cExplosionBlastRing()
{
    field4 = 0;
    *(int volatile *)this = (int)&vt_cExplosionRenderer;
    int i = 0x18;
    char *rec = (char *)this + 8;
    do {
        *(int *)(rec) = 2;
        *(unsigned short *)(rec + 0xe) = 0;
        ArrayConstruct(rec + 0x10, 0x18, 4, TrivialElementCtor);
        rec += 0x70;
        i--;
    } while (i != 0);
    *(int *)this = (int)&vt_cExplosionBlastRing;
}

// cExplosionRenderer::cExplosionRenderer()  (OG 0x00473aa0, 0x10 bytes) — the shared explosion
// base ctor MSVC emits from the folded cEffectRenderer/cExplosionRenderer layers: zero the own
// field, then install the vtable (that store order matches OG).
cExplosionRenderer::cExplosionRenderer()
{
    field4 = 0;
    vtable = (void *)&vt_cExplosionRenderer;
}

// THE TWO POOLED FLOAT CONSTANTS OF THE Initiate* FAMILY, read off the existing tree rather than
// re-derived: 0x0052fa14 = 0.15f (named in car/hud/rain/snow) and 0x00530fa0 = 50.0f (named in
// renderobject). They are written here as LITERALS, not as externs -- see 31p: MSVC loads a pooled
// literal as the SECOND x87 operand (`fld [param]; fmul [pool]`, which is what the OG does) but an
// extern global as the FIRST. The addresses are recorded here so the identification is not lost.
// 0x00579140 is cAtomPhysics::PhysicsFPS. src/engine/InitEngine.cpp declares that address
// `unsigned int`; the OG converts it here with a plain `fild` (a SIGNED load), so the USE in this
// function is signed and it is declared `int` locally. Flagged rather than silently unified.
extern int   g_physicsFPS_579140;

// cExplosionManager::InitiateScreenFlash(unsigned, const Vector*, float, float)
// (OG 0x00474120, 0x4e) -- claim the screen-flash slot from the pool at +0x5c and arm it.
//
// THE ODD ONE OF THE FAMILY: it does NOT bail when the pool is empty. All three siblings return on a
// null claim; this one FALLS BACK TO ELEMENT 0 of the pool and, if even that does not exist, calls
// THROUGH A NULL POINTER. The fallback is the guarded index expression inlined -- `mov eax,[esi+8]`
// (capacity) / `test` / `jg` / `xor eax,eax` -- i.e. exactly ExplosionElement(pool, 0), with the
// stride*0 folded away. The latent null-deref is REPRODUCED, NOT FIXED: a screen flash is a
// singleton effect, so in the shipped game the pool always has its one element.
//
// `1.0f / (PhysicsFPS * in)` is the fraction of the fade consumed per physics step -- the same
// per-step idiom cExplosionBlastRing::Initiate uses, and the reason `fild` appears again (0x00579140
// is an INTEGER). The OG computes it as `fmul` then `fdivr [pool]`, the reverse-divide with the
// dividend in memory, which is what a literal 1.0f numerator produces.
void cExplosionManager::InitiateScreenFlash(unsigned colour, const Vector *at, float in, float out)
{
    cExplosionList *pool = &m_screenFlash;
    cExplosionScreenFlash *sf = (cExplosionScreenFlash *)AddToList(pool);
    if (sf == 0)
        sf = (cExplosionScreenFlash *)ExplosionElement(pool, 0);
    sf->Init4730e0(colour, 1.0f, 1.0f / (g_physicsFPS_579140 * in), at, out);
}

// cExplosionManager::InitiateBlastRing(const Vector&, float, float, float, float, cBGRA, cBGRA,
// const Vector*)  (OG 0x00474010, 0x60) -- claim a blast-ring slot from the pool at +0x2c and, if one
// was free, seed it. `ret 0x20` = eight declared parameters.
//
// The eleven-argument call is fully pinned by the callee's PS2-attested mangling: only TWO of our
// floats are transformed (scale by 50.0f, speed by PhysicsFPS), two are forwarded untouched, and the
// remaining four arguments are supplied here -- a 60.0f lifetime literal (`push 0x42700000`), a
// literal 0x10, a POINTER INTO THE MANAGER at +0x7c (`add esi,0x7c` / `push esi`, not a load), and the
// caller's axis. The two colours are forwarded as raw 32-bit copies.
void cExplosionManager::InitiateBlastRing(const Vector &pos, float scale, float radius, float speed,
                                          float delay, cExplBGRA inner, cExplBGRA outer,
                                          const Vector *axis)
{
    cExplosionBlastRing *ring =
        (cExplosionBlastRing *)AddToList(&m_blastRings);
    if (ring != 0)
        ring->Initiate(pos, scale * 50.0f, radius, g_physicsFPS_579140 * speed, delay,
                       60.0f, 0x10, m_ringTex, inner, outer, axis);
}

// cExplosionManager::InitiateHotFragments(const Vector&, float, float, int, cExplBGRA, float)
// (OG 0x00473fb0, 0x52) -- claim a hot-fragments slot from the pool at +0x1c and, if one was free, arm it.
//
// SHAPES PINNED FROM THE BYTES:
//  (1) THE TWO FLOAT ARGUMENTS HAVE OPPOSITE OPERAND ORDERS, and that is real, not a rendering artefact:
//      `fld [scale]` / `fmul [0x0052fa14]` is scale * 0.15f, while `fild [0x00579140]` / `fmul [speed]`
//      is PhysicsFPS * speed -- the global FIRST there because it is what starts the x87 chain.
//  (2) `fild` (not `fld`) PROVES 0x00579140 IS AN INTEGER widened to float, not a float constant.
//  (3) EACH FLOAT ARGUMENT IS PASSED BY `push <reg>` TO RESERVE THE SLOT, THEN `fstp [esp]` INTO IT --
//      the register pushed is whatever happened to be live, and its value is immediately overwritten.
//  (4) `this` is LEFT IN ecx for the AddToList call, and the arming call's receiver is the ALLOCATED
//      RECORD (`mov ecx,eax`). Ghidra showed no receiver -- the ninth time this run.
//  (5) `ret 0x18` = six declared parameters, matching the header signature exactly.
void cExplosionManager::InitiateHotFragments(const Vector &pos, float scale, float speed,
                                             int count, cExplBGRA colour, float life)
{
    cExplosionHotFragments *hf =
        (cExplosionHotFragments *)AddToList(&m_hotFragments);
    if (hf != 0)
        hf->Init4718d0(pos, scale * 0.15f, g_physicsFPS_579140 * speed,
                       m_texSnowflake, count, colour, life);
}

// cExplosionManager::InitiateFireball(const Vector&, float)  (OG 0x00473f80, 0x2e) -- claim a fireball
// slot from the pool at +0xc and, if one was free, arm it.
//
// SHAPES PINNED FROM THE BYTES:
//  (1) `scale` IS DEAD -- the OG never reads [esp+0xc], and pushes a LITERAL 0x42a00000 (80.0f) where the
//      scale would go. `ret 8` proves the parameter is still declared, so it is REPRODUCED, not dropped.
//      This is a real quirk of the shipped build: Initiate passes its own `scale` straight through and the
//      callee ignores it. Reproduced, not fixed.
//  (2) `this` IS LEFT IN ecx for the AddToList call -- entry ecx is still correct, so the OG only does
//      `lea eax,[esi+0xc]` / `push eax` / `call` with no reload.
//  (3) THE RECEIVER OF THE ARMING CALL IS THE ALLOCATED RECORD (`mov ecx,eax`), not the manager.
//  (4) The manager's +0xbc is read BEFORE the position argument and pushed FIRST (rightmost).
void cExplosionManager::InitiateFireball(const Vector &pos, float scale)
{
    cExplosionFireball *fb =
        (cExplosionFireball *)AddToList(&m_fireballs);
    if (fb != 0)
        fb->Init4712c0(pos, 80.0f, 0x10, m_texExplosion);
}

// cExplBGRA::cExplBGRA(unsigned)  (OG 0x00474280, 0x21) -- unpack a 32-bit colour into the four
// bytes, low byte first: b, g, r, a. `cExplBGRA(0xffff00)` in Initiate therefore means b=0, g=0xff,
// r=0xff, a=0 -- yellow, which is what the hot-fragment burst should be.
//
// `mov eax,ecx` at entry is the ctor returning `this`; ecx is then REUSED to hold the packed argument.
//
// WRAPPED IN auto_inline(off) BECAUSE THE OG KEEPS THIS CTOR OUT OF LINE -- Initiate's three
// cExplBGRA temporaries are real calls to this address. (Initiate is REIMPLEMENTED with no golden, so
// nothing byte-verified was at risk either way.)
#pragma auto_inline(off)
cExplBGRA::cExplBGRA(int packed)
{
    b = (unsigned char)packed;
    g = (unsigned char)(packed >> 8);
    r = (unsigned char)(packed >> 16);
    a = (unsigned char)((unsigned)packed >> 24);
}
#pragma auto_inline(on)

// cExplosionManager::Initiate(const Vector&, float, int)  (OG 0x004741d0, 0xaf bytes; PS2
// Initiate__17cExplosionManagerFRC6Vectorfi 0x002f0ae0) -- the explosion-flag dispatcher: each bit of
// `flags` fires one effect of the composite explosion. Bit 3 (0x8) is unused in both builds.
// Body-confirmed vs PS2 0x2f0ae0; the twin INLINES the pool-claim block into every branch (and so runs
// 904B) where the PC build calls the out-of-line InitiateX helpers.
void cExplosionManager::Initiate(const Vector &pos, float scale, int flags)
{
    if (flags & 1)
        InitiateFireball(pos, scale);
    if (flags & 2)
        InitiateHotFragments(pos, scale, 3.0f, 1000, cExplBGRA(0xffff00), 1.0f);
    if (flags & 4)
        InitiateBlastRing(pos, scale, 15.0f, 2.0f, 0.0f, cExplBGRA(0), cExplBGRA(0), 0);
    if (flags & 0x10)
        InitiateSmokingDebris(pos, scale, 5, 0);
    if (flags & 0x20)
        InitiateScreenFlash(0xffff8000, 0, 1.0f, 1.0f);
}

// --- cExplosionManager::InitiateSmokingDebris callees / globals (declared-only cross-TU views) ---

// The RNG/global-state singleton accessor (PS2 cRandomWrapper::GetRandomWrapper, OG 0x004b99b0) —
// STATIC, no `this`. Only the word @+0x48 is read here; it gates the whole debris burst. Other TUs
// declare their own view of the same singleton (src/secondaries, src/gamecontrol, src/network).
struct sExplRandomWrapper { char _pad00[0x48]; int field48; };
#include "Random.h"   // cRandomWrapper::GetRandomWrapper() @0x004b99b0 -- the canonical static getter
#include "StoryControl.h"   // sRaceData / RaceData(): +0x48 m_terrain
#include "Terrain2.h"      // cTerrain2::m_debrisTexture (+0x4a58)

// Session/player table (the same global other TUs view as `gpRaceData`, see GameData.h). Its +0x48
// sub-object carries the debris re-skin texture id @+0x4a58 (-1 = leave the model's own texture).
#include "RaceData.h"   // sRaceData *gpRaceData @0x0053e3c0 (canonical, PS2-attested layout)

// cExplosionManager::InitiateSmokingDebris(const Vector&, float, int, cModel*)  (OG 0x00474070,
// 0xac bytes; PS2 0x002f0770) — spawn `count` smoking-debris elements at `pos`.
// A null `model` falls back to the manager's default debris model (+0xc8). Nothing happens at all
// unless the RNG singleton's +0x48 gate is set. On the first burst only (+0xcc latch) the debris
// model is re-skinned to the session's current debris texture. Each iteration claims one element
// from pool #4 (+0x4c) and arms it; a failed claim (pool exhausted) just skips that iteration and
// still consumes a count — the OG does not retry, and neither does the PS2 twin.
// `scale` is dead in BOTH builds (the twin passes a literal 0.0f in the element's float slot too).
void cExplosionManager::InitiateSmokingDebris(const Vector &pos, float scale, int count, cModel *model)
{
    (void)scale;
    if (model == 0)
        model = m_debrisModel;       // +0xc8 default debris model

    if (((sExplRandomWrapper *)cRandomWrapper::GetRandomWrapper())->field48 != 0) {
        if (m_reskinned == 0) {              // +0xcc one-shot re-skin latch
            cTerrain2 *sub = (cTerrain2 *)RaceData()->m_terrain;
            m_reskinned = 1;                 // OG latches BEFORE testing `sub` — keep this order
            if (sub != 0) {
                int texId = sub->m_debrisTexture;
                if (texId != -1)
                    (m_debrisModel)->ReplaceTexture(-1, texId);
            }
        }
        // The pool address is written INSIDE the loop, not hoisted into a local above it: MSVC lifts the
        // loop-invariant `lea ebp,[esi+0x4c]` into the loop PREHEADER, i.e. past the `count > 0` guard,
        // which is what lets it shrink-wrap `push ebp` into the branch the way the OG does. A local
        // declared before the loop starts ebp's live range above the guard and forces a prologue push.
        for (int i = 0; i < count; i++) {
            cExplosionSmokingDebris *d =
                (cExplosionSmokingDebris *)AddToList(&m_smokingDebris);
            if (d != 0)
                d->Initiate(pos, model, 0.0f, 1, m_texSnowflake, 20.0f, 1.0f);
        }
    }
}

// cExplosionManager::InitiateVolanicBoulder(const Vector&, float, float, cModel*)
// (OG 0x00474170, 0x57; PS2 InitiateVolanicBoulder__17cExplosionManagerFRC6VectorffP6cModel --
// the misspelling is the ORACLE'S and is kept verbatim).
//
// Arms ONE element of the same +0x4c debris pool InitiateSmokingDebris drives, behind the same
// RNG-singleton gate, but with a fixed 100.0f/8 burst and the manager's +0xc0 instead of +0xc4.
// `d` and `e` are forwarded untouched into the callee's last two float slots -- the ones the debris
// burst fills with 20.0f and 1.0f.
//
// TWO ORDERING DIFFERENCES FROM ITS SIBLING, BOTH PINNED BY THE BYTES:
//  (1) the RNG gate comes FIRST here and the null-model default sits INSIDE it; InitiateSmokingDebris
//      defaults the model BEFORE testing the gate.
//  (2) `this` is RELOADED into ecx (`mov ecx,esi`) for the pool claim, because the GetRandomWrapper
//      call clobbered it -- the other four Initiate* helpers leave it in ecx from entry.
void cExplosionManager::InitiateVolanicBoulder(const Vector &pos, float d, float e, cModel *model)
{
    if (((sExplRandomWrapper *)cRandomWrapper::GetRandomWrapper())->field48 != 0) {
        if (model == 0)
            model = m_debrisModel;   // +0xc8 default debris model
        cExplosionSmokingDebris *boulder =
            (cExplosionSmokingDebris *)AddToList(&m_smokingDebris);
        if (boulder != 0)
            boulder->Initiate(pos, model, 100.0f, 8, m_texFireball, d, e);
    }
}
