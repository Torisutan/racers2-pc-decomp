// Weapon Slizer.cpp — cWeaponSlizer. PS2 twin Weapon Slizer.cpp / cWeaponSlizer. Stringless cLegoWeapon subclass anchored by GetObjectSize
// = `mov eax,0x2cb8; ret` (unique @0x0048b8c0). See [[legoweapons-subsystem]].

#ifndef WEAPONSLIZER_H
#define WEAPONSLIZER_H

#include "Renderer.h"   // cRenderer spine + the attested singleton gpRenderer (0x00549dfc)

#include "GenMobile.h"   // cGeneralMobile::RealDtor 0x004bcea0 (the real base destructor body)

#include "LegoWeapon.h"   // cLegoWeapon base -- ShutDownObject PC 0x00451be0 (5-byte tail-jump to the folded base body 0x004bcef0), PS2 0x002e7a40

#include "Particles.h"        // gParticleManager (0x0067a318) + cParticleManager::FreeParticle (0x004bd590)
#include "SoundInterface.h"   // cSoundInterface::GetSoundSystem + SfxRemoveAllFromObj (slot 16)
#include "SoundEffect.h"      // cSoundEffect -- the four loaded weapon sounds @+0x2ca8..+0x2cb4

struct cLegoRacer;
// cCollisionSystem::DisableCollisions(cCollisionObject*) — a static (F, no this), __cdecl one-arg helper.
#include "CollisionSystem.h"   // cCollisionSystem::Enable/DisableCollisions @0x004b9850/0x004b9830

// The cLegoWeapon base ctor (0x004813c0) comes from LegoWeapon.h above. It used to be a local view --
// `struct cSlizerWeaponBase { void Ctor(void *); }` -- kept uniquely named only to dodge the dup-type
// ratchet, which is the tell that it was a duplicate of Weapon Shockwave.cpp's identical view rather
// than a distinct type. Spelling a constructor as a plain method minted a second mangled name for one
// function; collapsed 2026-07-30. cWeaponSlizer really does derive from cLegoWeapon, so it now names
// the base ctor in its mem-init list instead of calling it by hand.
extern int vtSlizerMain;    // 0x00533c34 (primary vtable @+0)
extern int vtSlizerSub58;   // 0x00533be4 (cObject sub-vtable @+0x58)

// ShutDownObject callees (declared-only, reloc-masked): the renderer that unloads the two shared
// slizer textures, and the cLegoWeapon base teardown (ICF-folded to 0x00451be0 -> cGeneralStatic::ShutDownObject).
extern cRenderer *gpRenderer;                             // 0x00549dfc gpRenderer
extern int g_SlizerTexture0;   // 0x00548c80 (PS2 iGpffff8bd4) shared slizer texture handle, -1 == unloaded
extern int g_SlizerTexture1;   // 0x00548c84 (PS2 iGpffff8bd8)


#include "ArrayConstruct.h"   // ArrayConstruct (0x00401020), TrivialElementCtor (0x00409190)

// t1171 -- cWeaponSlizer's 64-record segment-bank LOOP, written from the MEMBER-INITIALIZER slot.
//
// The OG ctor 0x0048b850 is INTERLEAVED: the whole 64-iteration record loop runs BEFORE its two
// vptr stores, and `+0x180 = 5` runs AFTER them. MSVC6 emits vptr stores immediately after the
// base-ctor call and the constructor BODY after them, so no body-only shape can straddle them --
// which is why this ctor's byte-match was deliberately traded away on 2026-08-07 to buy the
// weapons family's `@88@` thunks. **t1168 MEASURED that MSVC6 emits MEMBER INITIALIZERS *BEFORE*
// the vptr stores**, so the loop goes in a slot and the tail store stays in the body.
//
// Raw offsets on purpose: cLegoWeapon is a declared-only view modelling no storage, so the slot
// asserts NO layout -- it performs exactly the stores the constructor body performed before.
struct cWeaponSlizerInitSlot {
    cWeaponSlizerInitSlot(void *self)
    {
        char *rec = (char *)self + 0x10a4;
        int i = 0x40;
        do {
            char *arr = rec + 0x10;
            *(int *)rec = 2;
            *(unsigned short *)(arr - 8) = 0;
            ArrayConstruct(arr, 0x18, 4, TrivialElementCtor);
            rec += 0x70;
            i--;
        } while (i != 0);
    }
};

#include "BGRA.h"

struct cWeaponSensor;
struct cParticle;
// One trail-poly record (stride 0x38; 0x40 of them @+0x2a4). InitTrailPolys clears +0x34, Render draws the
// records whose +0x34 is > 0 (fade/alpha). Rest unmodelled. [names inferred]
struct sSlizerTrailPoly {
    char  _unk00[0x34];
    float m_alpha;                 // +0x34
};
// One segment-bank record (stride 0x70; 0x40 of them @+0x10a4) as the ctor's init slot builds it:
// +0 = 2, +8 (u16) = 0, then four 0x18-byte elements from +0x10. [names inferred]
struct sSlizerSegment {
    int            m_type;         // +0x00 ctor 2
    int            _unk04;
    unsigned short m_08;           // +0x08 ctor 0
    char           _unk0a[0x10 - 0x0a];
    char           m_elems[4][0x18];   // +0x10 ArrayConstruct(.., 0x18, 4, TrivialElementCtor)
};

// The slizer's descriptor; LR2.MAP __ct__13cWeaponSlizerFP17sInitWeaponSlizer. Size 0xf0, so no field of its own.
// [inferred] constructor: the start-up row 0x0048b540 copies a finished sInitLegoWeapon once more.
struct sInitWeaponSlizer : sInitLegoWeapon {
    sInitWeaponSlizer(const sInitLegoWeapon &init) : sInitLegoWeapon(init) {}
};
extern sInitWeaponSlizer DefaultLWSlizerInit;   // 0x00576490

struct cWeaponSlizer : cLegoWeapon {
    cWeaponSlizer(sInitWeaponSlizer *init);  // 0x0048b850 (ctor: base ctor + 64-record bank build + vtables)
    int  GetObjectSize();       // 0x0048b8c0 (PS2 cWeaponSlizer::GetObjectSize) -- return 0x2cb8
    // ===== OWN DATA MEMBERS (layout 02.12.2026, WeaponSlizer.cpp raw cleanup; names [inferred]) =====
    Vector        m_aimOffset;     // +0x194 UseWeapon zeroes; PreparePhysics scales it into the target
    // t1171: the ctor's record loop, in the member-init slot. Storage-less (1 byte); parked in the unread
    // gap after m_aimOffset -- its position does not reach codegen (the inlined slot body uses `self`).
    cWeaponSlizerInitSlot m_initSlot;   // +0x1a0
    char          _unk1a1[0x1bc - 0x1a1];
    float         m_spring;        // +0x1bc PreparePhysics gain
    Vector        m_v1c0;          // +0x1c0
    Vector        m_sensorHit;     // +0x1cc
    int           m_bounceCount;   // +0x1d8 CollisionCallBack 0x0048c880 pre-increments it (`[esi+0x180]` off
                                   //        the +0x58 subobject); at 50 the weapon deactivates
    cWeaponSensor *m_sensor;       // +0x1dc the downward ray sensor (ShutDownObject shuts down + deletes it)
    cParticle    *m_trailParticles[0x30];   // +0x1e0
    int           m_i2a0;          // +0x2a0
    sSlizerTrailPoly m_trailPolys[0x40];    // +0x2a4..+0x10a3
    sSlizerSegment   m_segments[0x40];      // +0x10a4..+0x2ca3 (built by m_initSlot)
    int           m_curTrailPoly;  // +0x2ca4 InitTrailPolys 0; Render skips the record it names
    // +0x2ca8..+0x2cb4 the four sounds LoadSounds 0x0048d310 loads (SL_FIRE, SL_FLY, SL_BOUNCE, 4th).
    cSoundEffect *m_sndFire;       // +0x2ca8
    cSoundEffect *m_sndFly;        // +0x2cac
    cSoundEffect *m_sndBounce;     // +0x2cb0 Play()ed by CollisionCallBack on every bounce
    cSoundEffect *m_snd2cb4;       // +0x2cb4
    // 0x0048c8f0 (PS2 PreventCollisionImpulse__13cWeaponSlizerFP14cCollisionInfo 0x002fcb00, 20 bytes).
    // OVERRIDE of cMobilePhysics slot 13 (secondary vtable 0x00533be4): `this` = the +0x58 subobject.
    int  PreventCollisionImpulse(struct cCollisionInfo *info);   // 0x0048c8f0
    // 0x0048c880 (PS2 CollisionCallBack__13cWeaponSlizerFP14cCollisionInfoR16cPhysicsCollInfo). OVERRIDE of
    // cMobilePhysics slot 15 -- was a TU-local `cSlizerCollisionIface` view until 30.11.2026.
    void CollisionCallBack(struct cCollisionInfo *info, struct cPhysicsCollInfo &coll);   // 0x0048c880
    void InitTrailPolys();      // 0x0048c9f0 -- zero the 0x40 trail-poly slots (@+0x2d8, stride 0x38) + @+0x2ca4
    void FreeTrailParticles();  // 0x0048ca20 -- hand the 0x30 trail particles (@+0x1e0) back to gParticleManager
    void FreeSounds();          // 0x0048d3e0 -- ask the sound system to free every sound owned by this weapon
    void LoadSounds();          // 0x0048d310 -- preload 4 sound banks + load the 4 SL_* weapon sounds
    void ShutDownObject();      // 0x0048ba20 (slot 7) sub-obj shutdown + free sounds/particles + 2 global textures + base + delete sub
    void ActivateWeapon(cLegoRacer *racer);      // 0x0048baa0 (PS2 0x2fb980) base-activate + disable both collision objs + init trail
    void InitTrailParticles();  // 0x0048c910 (declared-only; seeds the trail particle array @+0x1e0)
    void UseWeapon();           // 0x0048bae0 (PS2 0x2fb9d0) set weapon state @+0x184=5, zero +0x194/+0x19c/+0x198
    int  PreparePhysics();      // 0x0048c540 (PS2 PreparePhysics__13cWeaponSlizerFv 0x2fc730)
    // 0x0048c340, 0x1fa (PS2 0x2fc4b0), vtable 0x00533c34 slot 12 (+0x30) -- draw the 0x30 trail particles
    // and then the 0x40 trail-poly quads. Bare `ret`, so no stack arguments.
    void Render();
    // ADDED 2026-08-07. Declared-only, and NOT marked virtual on purpose: cObject declares
    // `virtual int UpdatePhysics()` at slot 8, so this same-signature name becomes an IMPLICIT override --
    // exactly the mechanism that already gave PreparePhysics above its `@88@` thunk for free. Without this
    // declaration cWeaponSlizer inherited UpdatePhysics and the TU emitted cGeneralMobile's thunk instead
    // of its own. Body 0x0048c740 is not reconstructed (row IDENTIFIED, no golden at risk).
    // Attested: LR2.MAP @88@UpdatePhysics__13cWeaponSlizerFv; PRIMARY vtable 0x00533c34 slot 8 = 0x0048c740
    // (anchored by slot 20 = 0x0048b8c0 GetObjectSize, byte-matched), SECONDARY 0x00533be4 slot 11 ->
    // thunk 0x0048da20, which occurs ONCE in .rdata.
    int  UpdatePhysics();       // 0x0048c740 -> secondary slot 11 @88@ thunk 0x0048da20
};
typedef char cWeaponSlizer_size_is_0x2cb8[(sizeof(cWeaponSlizer) == 0x2cb8) ? 1 : -1];
typedef char cWeaponSlizer_bounce_at_0x1d8[((unsigned)&((cWeaponSlizer *)0)->m_bounceCount == 0x1d8) ? 1 : -1];
typedef char cWeaponSlizer_polys_at_0x2a4[((unsigned)&((cWeaponSlizer *)0)->m_trailPolys == 0x2a4) ? 1 : -1];
typedef char cWeaponSlizer_segs_at_0x10a4[((unsigned)&((cWeaponSlizer *)0)->m_segments == 0x10a4) ? 1 : -1];
typedef char cWeaponSlizer_snd_at_0x2ca8[((unsigned)&((cWeaponSlizer *)0)->m_sndFire == 0x2ca8) ? 1 : -1];
typedef char sSlizerSegment_size[(sizeof(sSlizerSegment) == 0x70) ? 1 : -1];
typedef char sSlizerTrailPoly_size[(sizeof(sSlizerTrailPoly) == 0x38) ? 1 : -1];

// cWeaponSensor : cGeneralMobile (primary vtable 0x00533cf4 @+0) + secondary cGeneralMobileFadable
// interface (vtable 0x00533ca4 @+0x58). Multiple inheritance. Same TU as cWeaponSlizer (Weapon Slizer.cpp).
// No-arg ctor 0x0048d590 (PS2 cWeaponSensor() 0x002fd410, eObjType 0xb), pc_size 0x2a; object size 0x1a0,
// made by cWeaponSlizer factories. CONFIRMED BY BODY 2026-07-21 (stores both vtables, then base ctor
// 0x004bce10 = cGeneralMobile ctor [inferred]). *** KNOWN INVARIANT FLOOR: cObject eObjType-BY-VALUE
// base-ctor arg (OG builds the 2-dword temp in the outgoing arg slot; VC6 spills to a frame local and
// re-pushes). Confirmed 3x elsewhere -- DO NOT re-open. Harvest the FACTORY + dtors + accessors instead. ***
// Base dtor cGeneralMobile::~ = 0x004bcea0.
void operator delete(void *p);          // 0x004a41b0
// **CONVERTED TO REAL MULTIPLE INHERITANCE 2026-08-06** (was a flat view with hand-written `RealDtor()` /
// `ScalarDeletingDtor()` method names and manual vtable stores). Deriving for real is what makes MSVC emit
// the three destructor symbols retail has, INCLUDING the one that cannot be hand-written:
//   ??1cWeaponSensor@@UAE@XZ    0x0048d5e0  the real dtor -- two vptr stores + tail-jmp to ~cGeneralMobile
//   ??_GcWeaponSensor@@UAEPAXI@Z 0x0048d5c0  the scalar deleting dtor (slot 0 of the PRIMARY vtable)
//   [adjustor{88}] thunk         0x0048da10  `83 e9 58` SUB ECX,0x58 + `e9` JMP 0x0048d5c0 -- slot 0 of the
//                                            SECONDARY vtable, matching LR2.MAP's @88@__dt__13cWeaponSensorFv.
// Those 8 thunk bytes are emitted by the compiler only when the class really derives; there is no way to
// spell them by hand. The `@88@` in the oracle's name IS the 0x58 in that SUB.
struct cWeaponSensor : cGeneralMobile {
    // OWN DATA (02.12.2026): cGeneralMobile ends at +0x180; object size 0x1a0. The first three are what
    // GetSensorInfo 0x0048d880 hands out; cWeaponSlizer::PreparePhysics backs off along +0x194 from the
    // sensor's world position. [names inferred]
    int    m_hit;                       // +0x180  the ray has hit something
    Vector m_hitNormal;                 // +0x184
    float  m_hitDist;                   // +0x190
    Vector m_facing;                    // +0x194
    cWeaponSensor();                    // 0x0048d590 (PS2 __ct__13cWeaponSensorFv 0x2fd410)
    virtual ~cWeaponSensor();           // 0x0048d5e0 (+ ??_G 0x0048d5c0 + adjustor thunk 0x0048da10)
    // 0x0048d600 (slot 4; PS2 InitialiseObject__13cWeaponSensorFv 0x2fd510) -- base init, three bitfield
    // sets on the flags word @+0x8, then disable the sensor's collision object @+0x60 and re-arm it as a
    // downward ray of length 10.
    void  InitialiseObject();
    // 0x0048d880 (PS2 GetSensorInfo__13cWeaponSensorFP14cCollisionInfo) -- NAMED 2026-08-01 from the
    // PreparePhysics twin. Fills in the sensor's current hit and returns non-zero when there is one.
    int   GetSensorInfo(struct cCollisionInfo *out);
    void  ResetSensorInfo();            // 0x0048d830 [inferred name]; SetSensorPosition 0x0048d8d0 ends with it
    // PHASE B 2026-08-06 -- the two NON-DESTRUCTOR `@88@` adjustor thunks. Declared virtual on BOTH chains
    // (cObject slots 8/9 + cMobilePhysics slots 11/12), which is what makes MSVC emit the secondary-vtable
    // adjustor. Located by byte-searching .rdata for the consecutive thunk pair: hit 0x00533cd0, minus 0x2c
    // = 0x00533ca4 = cWeaponSensor's secondary vtable, so these really are its slots 11/12.
    // Both retail bodies are the shared `xor eax,eax; ret` stub -- trivial overrides that ICF-folded onto
    // it (slot 11 -> 0x00473140, slot 12 -> 0x00403910), so they reconstruct as `return 0;`.
    virtual int UpdatePhysics();        // slot 11  -> @88@ thunk 0x0048d9f0
    virtual int PreparePhysics();       // slot 12  -> @88@ thunk 0x0048da00
};

typedef char cWeaponSensor_size_is_0x1a0[(sizeof(cWeaponSensor) == 0x1a0) ? 1 : -1];

#endif // WEAPONSLIZER_H
