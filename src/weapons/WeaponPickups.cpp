// Weapon Pickups.cpp — cWeaponPickup. PS2 twin Weapon Pickups.cpp / cWeaponPickup. Backend base.
#include "CollisionSystem.h"   // cCollisionSystem::Enable/DisableCollisions @0x004b9850/0x004b9830
#include "LegoBricks.h"   // cGeneralStatic::RealDtor 0x004a3db0 (the real base dtor body)

#include "WeaponPickups.h"
#include "SoundInterface.h"   // cSoundInterface::GetSoundSystem + StopSound (slot 15)
#include "FileName.h"         // sDirectoryName (0x80) -- the second function-local static in InitialiseObject

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
// placement new now comes from CollisionSystem.h (included here); a second definition is C2084.

#include "WeaponsManager.h"   // cWeaponsManager::RenderPickupBand + g_weaponsManager @0x005544a4

// cWeaponPickup::Render()  (OG 0x00489980, 0x1a bytes; PS2 0x2e11c0, vtable slot 12) -- draw the pickup's
// band, but only when the shared cObject visibility/LOD gate says it is on screen.
//
// *** THE ROW'S RECORDED pc_size 0x4a IS WRONG; THE REAL SIZE IS 0x1a. *** The body ends on the `ret` at
// 0x00489999 with `90` padding through 0x0048999f. 0x004899a0 is a SEPARATE 5-byte `jmp 0x004899b0` thunk,
// and 0x004899b0 is another function entirely (it ends `ret` at 0x004899c9 -- which is where 0x4a lands).
// So 0x4a would have swallowed three functions and disassembled two of them as this body. Re-derived from
// the listing before matching, exactly as the standing rule requires.
//
// NEAR-CLONE OF THE BYTE-MATCHED cBonusPickup::Render 0x00496140 (src/bonusgame/BonusGamePickups.cpp):
// same gate, same g_weaponsManager receiver, same single argument -- only the manager method differs
// (RenderPickupBand 0x004911e0 here vs 0x004917c0 there).
//
// BOTH CALLEES ARE ORACLE-ATTESTED by this function's PS2 twin, which spells them `IsVisible__7cObjectFv`
// and `RenderPickupBand__15cWeaponsManagerFP13cWeaponPickup`. The first retires an INFERRED name: 0x004aa540
// was carried as `cBPVisGate::ShouldRender` in BonusGamePickups.cpp, and is really cObject::IsVisible.
void cWeaponPickup::Render()
{
    if (((cObject *)this)->IsVisible())
        g_weaponsManager->RenderPickupBand(this);
}

// cWeaponPickup::ShutDownObject()  (OG 0x004895b0, 0x4b; slot 7) -- disable the pickup's collision object,
// stop its effect sub-object (slot 7 @+0xc0), run the cGeneralStatic base teardown, stop its active sound
// (+0xcc), then scalar-delete the sub-object if present.
void cWeaponPickup::ShutDownObject()
{
    cCollisionSystem::DisableCollisions((cCollisionObject *)*(cCollisionObject **)((char *)this + 0x60));
    ((sPickupSub *)*(void **)((char *)this + 0xc0))->Stop();
    ((cGeneralStatic *)this)->ShutDownObject();   // cGeneralStatic::ShutDownObject PC 0x004bcef0 / PS2 0x00303170
    cSoundInterface *snd = cSoundInterface::GetSoundSystem(1);
    snd->StopSound(*(int *)((char *)this + 0xcc));
    if (*(void **)((char *)this + 0xc0) != 0)
        ((sPickupSub *)*(void **)((char *)this + 0xc0))->Dtor(1);
}

// cWeaponPickup::GetObjectSize()  (OG 0x00489250; PS2 cWeaponPickup::GetObjectSize) -- the object size.
int cWeaponPickup::GetObjectSize()
{
    return 0xd0;
}

// cRegisterWeaponPickup::MakeGameObj(int, void*)  (OG 0x004899d0, 0x25 bytes) — allocate a cWeaponPickup (0xd0
// = its GetObjectSize) and construct from init data; null on alloc fail. Correlated to PS2 by unique size 0xd0.
void *cRegisterWeaponPickup::MakeGameObj(int version, void *initData)
{
    cWeaponPickup *obj = (cWeaponPickup *)::operator new(0xd0);
    if (obj != 0)
        return new (obj) cWeaponPickup(*(sInitWeaponPickup *)initData);
    return 0;
}

// The file-scope object-registry global `RegisterWeaponPickup` and its DYNAMIC INITIALIZER (OG 0x004899b0,
// 0x1a bytes, ends `ret` at 0x004899c9 then SIX `90`), reached through the 5-byte jump thunk at 0x004899a0.
// Same shape as SplineSkeleton.cpp's RegisterSplineSkeleton pair, which is already byte-matched.
//
// The initializer runs the cClassRegistration base ctor (0x004bd200) with the registry name -- the literal
// the OG pushes lives at 0x00548b88 and reads "cWeaponPickup", which is what this header's own comment
// already recorded -- then overwrites the base vtable with cRegisterWeaponPickup's own, 0x00533a8c.
//
// `push <name>` comes BEFORE `mov ecx,<global>`: the argument is pushed first, the receiver loaded second.
extern int cRegisterWeaponPickup_vt;      // 0x00533a8c

inline cRegisterWeaponPickup::cRegisterWeaponPickup()
    : cClassRegistration((char *)"cWeaponPickup")
{
}

cRegisterWeaponPickup RegisterWeaponPickup;   // 0x00575900

// cWeaponPickup::~cWeaponPickup()  (OG 0x00489280, 0x12 bytes) — restore both vtables (primary 0x00533a38
// @+0, secondary 0x005339e8 @+0x58) then tail-call (jmp) the cGeneralStatic base dtor 0x004a3db0.
// auto_inline(off) keeps it out-of-line so the ??_G thunk emits a real masked-reloc CALL.
// The body is EMPTY on purpose: MSVC generates both vptr restores and the tail-jmp to ~cGeneralStatic
// 0x004a3db0 from the class shape, and derives ??_G plus the adjustor{88} thunk from this one definition.
// auto_inline(off) keeps it out-of-line so ??_G emits a real masked-reloc CALL.
#pragma auto_inline(off)
cWeaponPickup::~cWeaponPickup()
{
}
#pragma auto_inline(on)

// cWeaponPickup::~cWeaponPickup() [scalar deleting destructor]  (OG 0x00489260, 0x1e bytes) — MSVC ??_G
// thunk (vtable slot 0): run ~cWeaponPickup() (RealDtor 0x00489280), then operator delete(this) iff the
// deleting flag (hidden arg bit0) is set.

// ---------------------------------------------------------------------------------------------------
// cWeaponPickup::InitialiseObject()  (OG 0x004892a0, 0x2e9; vtable slot 4)
//
// SIBLING OF THE MEASURED cBonusPickup::InitialiseObject 0x00495d30 (60.7%, src/bonusgame/
// BonusGamePickups.cpp). Shared instruction for instruction: the `test [this+8],0x800000` gate, the
// `operator new(0x180)` + eObjType(8) + ctor 0x004cce10 pair, the `or [obj+8],0x400000` flag, the
// node at this+0x58 driven slot5 -> `fadd 0.5f` -> slot8, DisableCollisions([obj+0x60]), the LATE base
// call, and the global 0x0053e3c0. Only the spawned-object slot moves: +0xc0 here vs +0x184 there.
//
// FRAME (settled from the entry bytes, esp tracked): `sub esp,0x13c` + push ebx/ebp/esi/edi; ebp = this,
// edi = the shared zero. With L = esp after the four pushes, the init struct is at L+0x1c -- which is
// what `lea ecx,[esp+0x20]` resolves to AFTER `push edi`, so that is a post-push confirmation, not an
// assumption. Its size is 0x118.
//
// ** Tick 17a's map said [esp+0xf4] was written 1 then overwritten 0. THAT WAS WRONG. ** The first store
// is pre-push and the second is post-push, so they are TWO DIFFERENT FIELDS (+0xd8 = 1 and +0xd4 = 0).
// Re-deriving with esp tracked is the only reason the struct closes at 0x118.
//
// TWO VC6 FUNCTION-LOCAL STATICS share ONE guard byte at 0x00575a10, one bit each in DECLARATION order
// (bit 1 = the String24 @0x00575a18, bit 2 = the sDirectoryName @0x00575a30). Both sit INSIDE the gated
// block. The atexit registrations and their stubs (0x004895a0 / 0x00489590) are deliberately NOT
// hand-written: the compiler is expected to emit them from the plain block-scope declarations.
// [ADDRESS-NAMED GLOBALS: the four string literals have no rows and no oracle lines.]
extern char g_wpSpawnName[];         // 0x00575920 -- the spawn object's registered name
extern char g_wpFxName[];            // 0x00542a2c -- static #1 (String24)
extern char g_wpFxDir[];             // 0x00548b64 -- static #2 (sDirectoryName)
extern char g_wpSoundName[];         // 0x0053ea54 -- the sound name assigned into the init struct
extern void *g_terrainOwner53e3c0;   // 0x0053e3c0 (+8 = the mode word tested by the tail branch)

// The 0x180 spawn object, identical to BonusGamePickups.cpp's view (SAME ctor 0x004cce10).
// [TU-LOCAL INVENTED VIEW -- the ctor has no row and no oracle line.]
struct sWpSpawn {
    void Construct_4cce10(eObjType t, const char *name);   // 0x004cce10
    void Slot4();                                          // vtable slot 4 (vtbl+0x10)
};

// The sub-object at this+0x58 whose slot 5 reports a position and slot 8 consumes one.
// [TU-LOCAL INVENTED VIEW -- both are masked-reloc vcalls. Same shape as sPickupNode there.]
struct sWpNode {
    virtual void s0(); virtual void s1(); virtual void s2(); virtual void s3(); virtual void s4();
    virtual Vector *s5();                       // vtbl+0x14
    virtual void s6(); virtual void s7();
    virtual void s8(const Vector &v);           // vtbl+0x20
    // ADDED (tick 41m) for UpdateFloatingBrick's second vcall. Additive to an existing TU-LOCAL view that is
    // never instantiated, so no vtable is emitted and nothing above shifts. [masked-reloc vcall]
    virtual void s9(const Quaternion &q);       // vtbl+0x24
};

// The sound object cSoundInterface slot 17 hands back, stored at this+0xcc. ShutDownObject already
// passes that same field to StopSound (typed int there) -- a pointer either way, so the views agree.
// [TU-LOCAL INVENTED VIEW.]
struct sWpSound {
    virtual void v0(); virtual void v1();
    virtual void SetFlags(int f);               // slot 2  (vtbl+0x08)
    virtual void v3(); virtual void v4(); virtual void v5();
    virtual void SetPair(float a, float b);     // slot 6  (vtbl+0x18)
    virtual void SetOne(float a);               // slot 7  (vtbl+0x1c)
    virtual void v8(); virtual void v9(); virtual void v10(); virtual void v11();
    virtual void v12(); virtual void v13();
    virtual void Start();                       // slot 14 (vtbl+0x38)
};

// cSoundInterface reached at two slots the SPINE header carries only as placeholders (vp13/vp17). Kept
// TU-LOCAL rather than renaming them in include/SoundInterface.h: that header is the spine, and a
// signature change there would oblige a re-verify of every dependent TU for one function's benefit.
struct sWpSoundSys {
    virtual void v0();  virtual void v1();  virtual void v2();  virtual void v3();
    virtual void v4();  virtual void v5();  virtual void v6();  virtual void v7();
    virtual void v8();  virtual void v9();  virtual void v10(); virtual void v11();
    virtual void v12();
    virtual void Configure(void *init, void *owner, int mode);    // slot 13 (vtbl+0x34)
    virtual void v14(); virtual void v15(); virtual void v16();
    virtual sWpSound *Acquire(void *owner, const String24 *name); // slot 17 (vtbl+0x44)
};

// The 0x118-byte block built on the frame and handed to sound-system slot 13. Field offsets are exact
// (every one is a real store in the body); the NAMES are descriptive only.
// [TU-LOCAL INVENTED VIEW -- no row, no oracle line. `name` is a real String24 member because the OG
//  default-constructs exactly that one slot (+0xb0) and no other, which is what an implicit default
//  ctor over a single ctor-bearing member produces.]
struct sInitPickupFX {
    String24        a;        // +0x00  copied from [this+0x10]
    String24        b;        // +0x18  copied from static #1
    sDirectoryName  dir;      // +0x30  copied from static #2 (0x80 = the rep movsd count of 0x20 dwords)
    String24        name;     // +0xb0  default-constructed, then assigned from a temporary
    float f0, f1, f2;         // +0xc8 +0xcc +0xd0   1.0f each
    int   z0;                 // +0xd4  0
    int   o0, o1;             // +0xd8 +0xdc  1 each
    int   n5;                 // +0xe0  5
    float f30;                // +0xe4  30.0f
    float f150;               // +0xe8  150.0f
    int   tail[11];           // +0xec .. +0x114  eleven zeroes from the shared edi
};
typedef char _chk_sInitPickupFX[(sizeof(sInitPickupFX) == 0x118) ? 1 : -1];

void cWeaponPickup::InitialiseObject()
{
    char *tp = (char *)this;

    if ((*(int *)(tp + 8) & 0x800000) == 0) {
        void *mem = ::operator new(0x180);
        void *made;
        if (mem != 0) {
            made = mem;
            ((sWpSpawn *)mem)->Construct_4cce10(eObjType(8), g_wpSpawnName);
        } else {
            made = 0;
        }
        *(void **)(tp + 0xc0) = made;
        *(int *)((char *)made + 8) = *(int *)((char *)made + 8) | 0x400000;

        sWpSoundSys *sys = (sWpSoundSys *)cSoundInterface::GetSoundSystem(1);

        static String24 s_fxName(g_wpFxName);
        static sDirectoryName s_fxDir(g_wpFxDir);

        sInitPickupFX init;
        init.a   = *(String24 *)(tp + 0x10);
        init.b   = s_fxName;
        init.dir = s_fxDir;

        init.o0 = 1;
        init.o1 = 1;
        init.f0 = 1.0f;
        init.f1 = 1.0f;
        init.f2 = 1.0f;
        init.z0 = 0;
        init.n5 = 5;
        init.f30 = 30.0f;
        init.f150 = 150.0f;
        {
            int i;
            for (i = 0; i < 11; i++)
                init.tail[i] = 0;
        }
        init.name = String24(g_wpSoundName);

        sys->Configure(&init, this, 0);
        *(sWpSound **)(tp + 0xcc) = sys->Acquire(this, &s_fxName);

        sWpSound *snd = *(sWpSound **)(tp + 0xcc);
        snd->SetPair(1.0f, 1.0f);
        snd->SetOne(1.0f);
        snd->SetFlags(0x80);
        snd->Start();

        sWpNode *node = (sWpNode *)(tp + 0x58);
        Vector *p = node->s5();
        Vector v;
        v.x = p->x;
        v.y = p->y;
        v.z = p->z;
        v.y = v.y + 0.5f;
        node->s8(v);
    }

    ((cGeneralStatic *)this)->InitialiseObject();
    *(float *)(tp + 0x50) = 1.0f;
    g_weaponsManager->RegisterPickup(this);
    *(int *)(tp + 8) = (*(int *)(tp + 8) & 0xffe05fff) | 0x4000;

    ((sWpSpawn *)*(void **)(tp + 0xc0))->Slot4();
    cCollisionSystem::DisableCollisions(
        *(cCollisionObject **)((char *)*(void **)(tp + 0xc0) + 0x60));

    *(int *)(tp + 0xbc) = 0;
    *(int *)(tp + 0xc4) = 0;
    *(int *)(tp + 0xc8) = 0;

    if (*(int *)((char *)g_terrainOwner53e3c0 + 8) == 5)
        this->SetStatus(0);
    else
        this->SetStatus(2);
}

// ---------------------------------------------------------------------------------------------------
// cWeaponPickup::UpdateObject(float)  (OG 0x00489600, vtable slot 6; PS2 0x2e0c50)
//
// *** SIZE CORRECTED 0x241 -> 0xc2. *** The row's forward scan took "the LAST `c2 04 00`" and landed at
// 0x00489840 -- but that terminator belongs to SetStatus, a SEPARATE function (InitialiseObject
// calls it too). This body has FOUR `c2 04 00` epilogues of its own; the last is at 0x004896bf, ending
// at 0x004896c2. After it come `8b ff` padding, the 16-byte JUMP TABLE at 0x004896c4
// ({0x004896bc, 0x00489619, 0x00489653, 0x0048968e} for states 0..3), twelve `90`, then 0x004896e0
// opening `mov eax,[esp+4]`. So 0x241 swallowed the table, the padding and the whole helper.
//
// *** THE ROW'S HEADLINE FINDING IS THEREFORE RETRACTED. *** It recorded "Ratio 2.25 -- a NEW MAXIMUM,
// widening the observed PC/PS2 band to 0.11-2.25 (a 20x spread)". The real PC size is 194 bytes against
// the PS2 twin's 256, a ratio of 0.76 -- entirely unremarkable. The outlier was an artifact of the
// oversized slice, so the widened band should not be cited as calibration data.
//
// A 4-state machine on the state int at +0xb4 with a phase float at +0xb8 (the first two fields past the
// 0xb4-byte cGeneralStatic base, which is consistent: InitialiseObject clears +0xbc/+0xc4/+0xc8 and
// never touches these two).
//   state 0 / default : nothing
//   state 1 : count the phase DOWN by dt; on reaching zero, clamp it to zero and hand off with mode 2
//   state 2 : run the per-frame helper, then advance the phase by dt and WRAP it at 0.05
//   state 3 : count the phase DOWN by dt; on reaching zero, hand off with mode 1 (no clamp -- unlike
//             state 1, which does zero it first; the asymmetry is in the OG, not a transcription slip)
// Always returns 0 (`xor eax,eax` precedes every one of the four `ret 4`s).
//
// 0x0052fae0 = 0.05f -- read from .rdata this tick, a constant not previously in the resolved list.
// [SetStatus and UpdateFloatingBrick are ADDRESS-NAMED: neither has a row nor an oracle line.]

int cWeaponPickup::UpdateObject(float dt)
{
    char *tp = (char *)this;

    switch (*(int *)(tp + 0xb4)) {
    // MEASURED INERT, REVERTED: adding an explicit empty `case 0: break;` to make the cases contiguous
    // 0..3 changed NOTHING (85.2 / CF 80.0 / 55 insns before and after) -- VC6 folds a case whose body is
    // identical to the default back into the default, so the switch still has only three effective cases
    // and still emits the `dec eax` compare chain. The OG's `cmp eax,3; ja; jmp [eax*4+0x4896c4]` table
    // with FOUR entries (entry 0 = the default target) implies its case 0 carried something the source
    // here does not have. THIS IS THE NAMED RESIDUAL -- see the row.
    case 1:
        *(float *)(tp + 0xb8) = *(float *)(tp + 0xb8) - dt;
        if (*(float *)(tp + 0xb8) < 0.0f) {
            *(float *)(tp + 0xb8) = 0.0f;
            this->SetStatus(2);
        }
        break;

    case 2:
        this->UpdateFloatingBrick(dt);
        // The OG keeps the sum LIVE in st(0) across the compare (`fcom` before `fst`, and a bare
        // `fstp st0` on the not-taken arm), so no explicit temporary is written here.
        *(float *)(tp + 0xb8) = dt + *(float *)(tp + 0xb8);
        if (*(float *)(tp + 0xb8) > 0.05f)
            *(float *)(tp + 0xb8) = *(float *)(tp + 0xb8) - 0.05f;
        break;

    case 3:
        *(float *)(tp + 0xb8) = *(float *)(tp + 0xb8) - dt;
        if (*(float *)(tp + 0xb8) < 0.0f)
            this->SetStatus(1);
        break;
    }

    return 0;
}

// ---------------------------------------------------------------------------------------------------
// cWeaponPickup::UpdateFloatingBrick(float)  (OG 0x004898a0, 0xc7) -- the per-frame float-and-spin the state-2
// arm of UpdateObject above runs. [ADDRESS-NAMED: no row, no oracle line. The body reads exactly like
// the roster's UpdateFloatingBrick(float), but 0x00489xxx interleaves src/weapons with src/ai so roster
// ORDER attests nothing, and this address is not a vtable slot either -- so the name is NOT claimed.]
//
// Two independent phases advance by dt: +0xc8 drives a vertical bob, +0xc4 a spin. The bob is
// sin(phase * 3.0f) * 0.2f added to the pickup's own reported position (its +0x58 node, slot 5); the
// spin is a quaternion built from an axis {0, cos(spin), 0} with w = sin(spin). Both are then pushed
// into the SPAWN sub-object at +0xc0 through ITS +0x58 node -- slot 8 for the position (already used by
// InitialiseObject above) and slot 9 for the orientation.
//
// The two calls RE-FETCH *(void **)(this + 0xc0) rather than sharing one pointer: the OG loads it twice
// (0x004898f9 and 0x0048994c), so the source spells the whole view expression out twice.
//
// The +0xc8 sum is re-read from the member (the OG keeps it live in st(0) across the +0xc4 update, the
// same way UpdateObject above keeps its own sum live); the +0xc4 sum is a real LOCAL because it is used
// TWICE, for the cosine and the sine -- and VC6 spills it into the incoming argument's own stack slot.
//
// 0x0052f440 = 3.0f and 0x0052f6e4 = 0.2f, both read from .rdata.
//
// *** PARKED AT 92.5% skeleton / 100.0% control flow / 53 insns vs 53 -- NOT byte-matched. ***
// THE ONE LEVER THAT MATTERED: `*(Vector *)&q = axis;`. Writing q.x/q.y/q.z member-wise from `axis` lets
// VC6 copy-propagate the whole Vector away -- the frame shrinks to 0x1c and the score is 52.0%. A CLASS
// ASSIGNMENT is opaque to that propagation, so the three-slot temp survives, the frame becomes 0x28 (the
// OG's), and the score jumps to 92.5%. The OG proves the temp is real: it stores 0 to [esp+4] and then
// immediately RELOADS it instead of folding to `xor ecx,ecx`.
//
// THE RESIDUAL IS FOUR INSTRUCTIONS OF PURE SCHEDULING, one pair swapped against another: the OG emits
// `mov [esp+4],0` + `mov ecx,[esp+4]` (axis.x and its reload) BEFORE `mov [esp+24],eax` + `mov eax,
// [esp+12]` (pos.z's store and axis.z's load); we emit them after. Nothing about the DATA differs.
// FIVE source spellings were measured and ALL score exactly 92.5%: the Vector ctor form, member-wise
// assignment, a const-reference binding, a bound temporary `*(Vector *)&q = Vector(0,cos,0)`, and a
// zero-init ctor with y overwritten. `pos` scores identically as `Vector pos = *p;` or component-wise.
// Backend sweep: base/sp5/rtm all 92.5%, pack/pack5 81.9% -- so it is NOT a register-allocation floor
// and NOT a loop-rotation floor; it stayed solvable, the axis simply ran out. DO NOT re-try the five
// spellings above.
extern "C" double sin(double);
extern "C" double cos(double);
#pragma intrinsic(sin)
#pragma intrinsic(cos)

void cWeaponPickup::UpdateFloatingBrick(float dt)
{
    char *b = (char *)this;

    Vector *p = ((sWpNode *)(b + 0x58))->s5();
    Vector pos = *p;

    *(float *)(b + 0xc8) = dt + *(float *)(b + 0xc8);
    float spin = dt + *(float *)(b + 0xc4);
    *(float *)(b + 0xc4) = spin;

    pos.y = (float)sin(*(float *)(b + 0xc8) * 3.0f) * 0.2f + pos.y;

    Vector axis;
    axis.x = 0.0f;
    axis.y = (float)cos(spin);
    axis.z = 0.0f;

    Quaternion q;
    *(Vector *)&q = axis;
    q.w = (float)sin(spin);

    ((sWpNode *)((char *)*(void **)(b + 0xc0) + 0x58))->s8(pos);
    ((sWpNode *)((char *)*(void **)(b + 0xc0) + 0x58))->s9(q);
}

// cWeaponPickup::PlayPickupSound()  (OG 0x00489850, 0xb, then FIVE `90`) -- a bare tail-call thunk:
// `mov ecx,[ecx+0xcc]; mov eax,[ecx]; jmp [eax+0x34]`, i.e. slot 13 of the sound object stored at +0xcc
// by InitialiseObject above. NO `ret` -- a one-call body is tail-called (40d), and the jmp's 0x34
// displacement IS literal in the strict skeleton, so the SLOT NUMBER is verified even though a call
// target would not be.
// [ADDRESS-NAMED. It is DIRECT-CALL-ONLY -- no .rdata dword anywhere -- so it is not a vtable slot and
//  41j's anchor does not apply. Its single caller is the pickup-collected path in WeaponsManager.cpp,
//  which calls it and then immediately calls SetStatus(3). Reads as PlayPickupSound(); NOT claimed.]
void cWeaponPickup::PlayPickupSound()
{
    ((sWpSound *)*(void **)((char *)this + 0xcc))->v13();
}

// ---------------------------------------------------------------------------------------------------
// cWeaponPickup::SetStatus(int)  (OG 0x004896e0, 0x161, ends `c2 04 00` at 0x0048983e then FIFTEEN
// `90`) -- the state-machine entry point. Both arms of InitialiseObject's tail call it (0 or 2) and two
// arms of UpdateObject call it (1 or 2), so every caller in the TU is already written above.
// [ADDRESS-NAMED: no row, no oracle line -- same standing as UpdateFloatingBrick.]
//
// A four-way switch on the mode, dispatched by the `dec eax / jz` chain (mode 1, 2, 3, then the
// fall-through default). Each arm sets the state word @+0xb4 and the phase float @+0xb8, and three of
// them also move the visibility flag on BOTH this object @+8 and its spawn sub-object @(+0xc0)+8, then
// enable or disable collisions on the collision object @+0x60.
//   mode 1  : state 1, phase 2.0f. NO flag work, NO collision call -- the only cheap arm.
//   mode 2  : CLEAR both flags, phase 0, state 2, EnableCollisions, then UpdateFloatingBrick(0.0f).
//   mode 3  : SET both flags, phase 10.0f, state 3, DisableCollisions.
//   default : state 0, phase 0, SET both flags, DisableCollisions.
//
// **THE FLAG BLOCK IS THE 32e REDUNDANT CONSTRUCT, FOUR TIMES** -- twice SET, twice CLEAR. Written
// exactly as cLegoBrickObject::DeselectBrick (src/brick/LegoBricks.cpp) has it, which is byte-matched and
// documents the one probe that matters: **the inner re-test is `== 0` in BOTH forms**, even though the
// outer tests are opposite, so the dead `or 0x2000000` is always the "bit came out CLEAR" branch.
//
// `mov ebp,[esi+0x60]` is HOISTED ABOVE THE DISPATCH even though mode 1 never uses it -- that is what a
// local declared before the switch produces, not a per-arm load.
//
// `push 0` for the UpdateFloatingBrick call is the float 0.0f, whose bit pattern is zero; VC6 does not need a
// constant pool for it.
//
// TU-LOCAL, INVENTED NAMES. Both sit in .rdata IMMEDIATELY BEFORE cWeaponPickup's own secondary vtable at
// 0x005339e8, so they belong to this TU. They are LOADED (`mov eax,[0x005339e4]`) rather than stored as
// immediates, which is the signature of an extern const float -- a literal 10.0f would have folded into
// `mov dword ptr [esi+0xb8],0x41200000`.
extern const float g_2_5339e0;    // 0x005339e0 = 2.0f
extern const float g_10_5339e4;  // 0x005339e4 = 10.0f

void cWeaponPickup::SetStatus(int mode)
{
    char *tp = (char *)this;
    cCollisionObject *col = *(cCollisionObject **)(tp + 0x60);
    unsigned int *f = (unsigned int *)(tp + 8);

    switch (mode) {
    case 1:
        *(int *)(tp + 0xb4) = 1;
        *(float *)(tp + 0xb8) = g_2_5339e0;
        break;

    case 2: {
        if ((*f & 8) != 0) {
            *f = *f & 0xfffffff7;
            if ((*f & 8) == 0)
                *f = *f | 0x2000000;
        }
        unsigned int *sf = (unsigned int *)((char *)*(void **)(tp + 0xc0) + 8);
        if ((*sf & 8) != 0) {
            *sf = *sf & 0xfffffff7;
            if ((*sf & 8) == 0)
                *sf = *sf | 0x2000000;
        }
        *(float *)(tp + 0xb8) = 0.0f;
        *(int *)(tp + 0xb4) = 2;
        cCollisionSystem::EnableCollisions(col);
        this->UpdateFloatingBrick(0.0f);
        break;
    }

    case 3: {
        if ((*f & 8) != 8) {
            *f = (*f & 0xfffffff7) | 8;
            if ((*f & 8) == 0)
                *f = *f | 0x2000000;
        }
        unsigned int *sf = (unsigned int *)((char *)*(void **)(tp + 0xc0) + 8);
        if ((*sf & 8) != 8) {
            *sf = (*sf & 0xfffffff7) | 8;
            if ((*sf & 8) == 0)
                *sf = *sf | 0x2000000;
        }
        *(float *)(tp + 0xb8) = g_10_5339e4;
        *(int *)(tp + 0xb4) = 3;
        cCollisionSystem::DisableCollisions(col);
        break;
    }

    default: {
        *(int *)(tp + 0xb4) = 0;
        *(float *)(tp + 0xb8) = 0.0f;
        if ((*f & 8) != 8) {
            *f = (*f & 0xfffffff7) | 8;
            if ((*f & 8) == 0)
                *f = *f | 0x2000000;
        }
        unsigned int *sf = (unsigned int *)((char *)*(void **)(tp + 0xc0) + 8);
        if ((*sf & 8) != 8) {
            *sf = (*sf & 0xfffffff7) | 8;
            if ((*sf & 8) == 0)
                *sf = *sf | 0x2000000;
        }
        cCollisionSystem::DisableCollisions(col);
        break;
    }
    }
}

// ---- cWeaponPickup's SECONDARY collision interface ---------------------------------------------
// OG 0x00489860 (0x31, `ret 4`); PS2 PreventCollisionImpulse__13cWeaponPickupFP14cCollisionInfo.
// Secondary vtable 0x005339e8 slot 13 (offset 0x34); the single .rdata reference to this address is at
// 0x00533a1c, inside that table. include/WeaponPickups.h already attributes 0x005339e8 to cWeaponPickup
// as the interface at +0x58.
//
// Override of the cAtomPhysics slot-13 virtual (cWeaponPickup : cGeneralStatic), so `this` arrives as the
// +0x58 subobject and both retail `-0x58`s (compare, pushed argument) are `this` as the pickup object.
// Tell the other colliding party it HIT A PICKUP and always refuse the impulse.
#include "CollisionSystem.h"   // cCollisionInfo / cAtomPhysics::m_owner
#include "String24.h"
extern String24 LRMSG_HitAPickup;   // 0x00577078 "HIT A PICKUP"

int cWeaponPickup::PreventCollisionImpulse(cCollisionInfo *info)
{
    cObject *other = info->bodyA->m_owner;
    if (this == other)
        other = info->bodyB->m_owner;
    other->ProcessMessage(LRMSG_HitAPickup, this);
    return 1;
}
