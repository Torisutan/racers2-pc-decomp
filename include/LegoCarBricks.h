// Lego Car Bricks.cpp - cLegoCarBrick. PS2 twin Lego Car Bricks.cpp / cLegoCarBrick. Anchored by GetObjectSize = `mov eax,0x1c0; ret`
// (unique @0x0043f910, single vtable ref -> no ICF fold). GetObjectSize sweep. See [[legoweapons-subsystem]].

#ifndef LEGOCARBRICKS_H
#define LEGOCARBRICKS_H

#include "GenMobile.h"   // cGeneralMobileFadable -- the real base (ctor 0x0043f8d0)
#include "InitGeneralMobile.h"   // sInitGeneralMobile -- sInitLegoCarBrick's base

// cLegoCarBrick : cGeneralMobile (primary vtable 0x005308d0 @+0) + cGeneralMobileFadable secondary
// interface (vtable 0x00530880 @+0x58). Multiple inheritance (PS2 @88@ physics thunks). Named
//
// **VTABLE OWNERSHIP CONFIRMED 2026-08-06 -- and a WARNING I ADDED HERE ON 2026-08-05 WAS WRONG, now removed.**
// That warning claimed 'primary vtable 0x005308d0 is NOT SUPPORTED'. It is supported, by the strongest evidence
// available: **cLegoCarBrick's own CONSTRUCTOR 0x0043f8d0 installs it** -- the ctor calls the cGeneralMobile base
// ctor 0x004bce10, sets +0x180=0 / +0x184=1 / +0x188=0 (the exact field triple status.json records for this
// class), then stores 0x005308d0 at +0 and 0x00530880 at +0x58. A class's own ctor installing a vtable is
// definitive; ~cLegoCarBrick 0x00440980 storing the same pair therefore confirms 0x00440980/0x00440960 are
// cLegoCarBrick's destructor pair, exactly as status.json already said.
//
// WHY THE WARNING WAS WRONG (worth keeping, it cost several passes): it came from VTABLE-SLOT ARITHMETIC --
// taking a tracked method's slot and subtracting a fixed offset (ShutDownObject -0x1c, GetObjectSize -0x50) to
// derive the vtable base. That arithmetic is NOT reliable here: across this codebase GetObjectSize has been
// observed at +0x50, +0x54 AND +0x58, and a method can also be referenced from ANOTHER class's vtable via ICF
// folding, which is what made 0x0053150c look like this class's base. **A ctor's vtable store beats slot
// arithmetic every time.**
// "LegoBrick%d", made by cCarBrickManager, flies onto the car during assembly. Base dtor
// cGeneralMobile::~ = 0x004bcea0 (stores base vtables, calls cObject base 0x004a2ed0).
void operator delete(void *p);                            // 0x004a41b0
// gTheGameManager::RemoveFromShieldAnimator (0x0045e960); the global manager object lives AT 0x005543f8.
#include "GameControl.h"   // cGameManager + gTheGameManager @0x005543f8 (OBJECT, not a pointer)
// The shield-active check reached via *(*(this->f18c+0x58)+0x1bc): returns 1 when the shield animator runs.

// sInitCarBrickManager -- the spawn descriptor cCarBrickManager's constructor takes. **NAME ATTESTED**:
// LR2.MAP:16474 carries `cCarBrickManager::cCarBrickManager(sInitCarBrickManager*)` (Lego Car Bricks.cpp)
// and that ctor is the ONLY handle the oracle gives for this type. Layout derived in
// docs/evidence/_audit/sinitcarbrickmanager-layout-rec2-2026-10-17.md: an sInitCObject (0x34) plus two
// dwords, total **0x3C**. Both sizes were MEASURED with this toolchain, not assumed (VC6 /O2 static
// asserts in the eimp3 probe: sizeof(sInitCObject)==0x34, sizeof(sInitCarBrickManager)==0x3C).
// EXTENT 0x3C is proven by gap-free tiling of the one construction site plus a max-read bound:
// 0x00440E5B loads cLegoCar+0x294, 0x00440EB4 stores the record base at [esp+0xFC], 0x00440ED1/0x00440ED8
// store REC+0x34/REC+0x38, 0x00440EEB passes REC itself as the cObject sInitCObject* arg; the only reader
// is the ctor at 0x0043EB5C/0x0043EB62 ([EDI+0x38] then [EDI+0x34]) and nothing addresses past +0x3B.
// PS2 twin agrees: 0x0028202C/0x00282038 store the same pair, ctor 0x00292300 reads +0x38 -> +0x58 and
// +0x34 -> +0x5C. Same 0x3C derived-descriptor shape as include/LapTimer.h:43 (sInitLapTimer).
struct sInitCarBrickManager : sInitCObject {
    void *brickSource;  // +0x34  <- cLegoCar+0x294 -> manager+0x5C. Pointee class TODO (rec2 left open).
    void *car;          // +0x38  <- the cLegoCar `this` that builds the record -> manager+0x58.
    // Forwarding ctor, same shape as the sInitLapTimer precedent (include/LapTimer.h:48). The OG
    // fills the base sInitCObject part first (ctl store 0x00440EB4, then the two 24-byte
    // `rep movsd` name/owner copies at 0x00440EBB/0x00440ECD) and only then the two tail dwords
    // at REC+0x34/+0x38 (0x00440ED1/0x00440ED8) -- so the tail is assigned, not constructed.
    sInitCarBrickManager(int c, const String24 &n, const String24 &o)
        : sInitCObject(c, n, o) {}
};

// **REAL MULTIPLE INHERITANCE 2026-08-06** (was a flat method view). Deriving for real is what makes MSVC
// emit the adjustor thunk at 0x00445bc0 -- `83 e9 58` SUB ECX,0x58 + `e9` JMP 0x00440960 -- which LR2.MAP
// attests as @88@__dt__13cLegoCarBrickFv and which cannot be written by hand. The two vtable stores in the
// destructor (primary 0x005308d0 @+0, secondary 0x00530880 @+0x58) are now generated from the class shape
// instead of being spelled out. Layout is unaffected: every field access here is a `(char *)this + off`
// cast, and cObject was already polymorphic with its vptr at +0.
struct cCarBrickManager;
// The placement record a brick is built from (cLegoCarBrick +0x190): GetInitPosition hands out the record
// itself, GetInitOrientation indexes its 90-degree table by +0x10. [inferred]
struct sCarBrickPlacement {
    int _unk00[4];          // +0x00  (position; read through GetInitPosition's caller)
    int m_orientation;      // +0x10  0..3 = quarter turns about Y
};

// sInitLegoCarBrick -- NAME PS2-attested (__ct__13cLegoCarBrickFR17sInitLegoCarBrick, PS2 0x293710 /
// PC 0x0043f870). Both ctors hand the record to the cGeneralMobile chain and then read exactly +0xf0 and
// +0xf4 into the brick's +0x18c / +0x190, so it is an sInitGeneralMobile (0xf0) plus those two words.
struct sInitLegoCarBrick : sInitGeneralMobile {
    cCarBrickManager   *manager;    // +0xf0 -> cLegoCarBrick::m_manager [inferred name]
    sCarBrickPlacement *placement;  // +0xf4 -> cLegoCarBrick::m_placement [inferred name]
};

// 08.12.2026: real base cGeneralMobileFadable (its ctor 0x0043f870 calls 0x0043f8d0 =
// cGeneralMobileFadable::cGeneralMobileFadable; PS2 0x293710 inlines it and installs
// __vt__21cGeneralMobileFadable before __vt__13cLegoCarBrick). The base owns +0x180..+0x18b.
struct cLegoCarBrick : cGeneralMobileFadable {
    // 0x0043f870 (PS2 __ct__13cLegoCarBrickFR17sInitLegoCarBrick 0x293710).
    cLegoCarBrick(sInitLegoCarBrick &init);
    // ===== OWN DATA (03.12.2026; names inferred from the PC bodies in src/car/LegoCarBricks.cpp) =====
    cCarBrickManager *m_manager;          // +0x18c  the manager that owns this brick (its +0x58 = the car)
    sCarBrickPlacement *m_placement;      // +0x190
    Vector m_queuedPos;                   // +0x194  latched into the physics position when mask bit 0 is set
    Vector m_queuedVel;                   // +0x1a0  latched into the velocity when mask bit 1 is set
    unsigned int m_pendingMask;           // +0x1ac
    unsigned int m_state;                 // +0x1b0  bit0 attached, bit1 attaching, bit2 physically loose, bit3 detaching
    int   _unk1b4;                        // +0x1b4  DetatchBrickFromCar clears it
    float m_timer;                        // +0x1b8  attach countdown
    int   _unk1bc;                        // +0x1bc
    // 0x0043f920 (slot 4; PS2 InitialiseObject__13cLegoCarBrickFv 0x002937e0). Base init, set the 8-bit
    // state field at bits 13..20 of the flags word @+0x8 to 1, then -- unless bit 23 is set -- hook this
    // brick's render object into the shield animator when the racer can carry a shield. The mirror of
    // ShutDownObject below, which unhooks it through the same cLegoRacer::CanHaveShield chain.
    void  InitialiseObject();
    void  ShutDownObject();  // 0x0043f970 (slot 7)
    int   GetObjectSize();   // 0x0043f910 (PS2 cLegoCarBrick::GetObjectSize) -- return 0x1c0
    // 0x004402b0 (PS2 CollisionEffectCallBack__13cLegoCarBrickFP14cCollisionInfo). Spawn this brick's
    // collision effect. NOTE `this` is the PHYSICS SUB-OBJECT here: the body reads its own contact party
    // as `*((cAtomPhysics **)this - 1)`, i.e. [ebx-4], which is the documented sub-object idiom.
    void  CollisionEffectCallBack(struct cCollisionInfo *info);   // 0x004402b0
    // PHASE B 2026-08-06. Both are cObject slots 8/9 = cMobilePhysics slots 11/12, so each override emits
    // an `@88@` adjustor thunk. Pair located by byte-searching .rdata for 0x004405f0/0x00440600: hit
    // 0x005314e8, minus 0x2c = 0x005314bc = cLegoCarBrick's secondary vtable, confirming slots 11/12.
    // UpdatePhysics was ALREADY an implicit override (same signature as cGeneralMobile's), so its thunk
    // came for free the moment the base pair went virtual -- no edit was needed for 0x004405f0.
    int   UpdatePhysics();   // 0x004401e0 (PS2 0x294170, slot 11) -- latch pending pos/vel then base
    // DECLARED-ONLY: the real body is not reconstructed; the thunk's jmp operand is a masked reloc.
    virtual int PreparePhysics();   // slot 12  -> @88@ thunk 0x00440600
    // RETURN TYPE IS INFERRED, not attested: LR2.MAP gives no return types, and the only call site passes
    // this to an inferred view slot (cCSMCollision::PlaceShell). Chosen `const void *` to agree with the
    // sibling GetInitOrientation (which BOTH headers already agreed on) and with the position-argument
    // reading. Byte-identical either way -- one dword in eax. TODO attest.
    const void *GetInitPosition() const;                 // 0x00440060 (PS2 0x00294080) -- dword @+0x190
    // 0x00440070 (PS2 0x00294090). RETURN TYPE IS `const void*` ON PURPOSE: the real type is a quaternion,
    // but LR2.MAP demangles PARAMETERS only, so the PS2 symbol attests no return type, and `Quaternion` is
    // still only forward-declared in the spine. Returning void* keeps the mangled name free of an invented
    // type name. The 16-byte table element is modelled TU-locally in LegoCarBricks.cpp.
    const void *GetInitOrientation() const;               // 0x00440070
    void  ClearOverrides();                               // 0x0043ffe0 (PS2 0x00294060) -- zero override vecs
    // 0x004405d0 (PS2 ManageTextureAnimation__13cLegoCarBrickFiP8cLegoCar 0x002945b0). `ret 8`, 21 bytes.
    // NON-VIRTUAL, and that is EVIDENCED not assumed: `references_to` gives TWO sites and BOTH are
    // UNCONDITIONAL_CALL (0x0043f0c5, 0x0043f2b4) -- no DATA reference, so the address is in no vtable.
    // It just forwards this brick's render object to the car's own ManageTextureAnimation (0x00445a80).
    void  ManageTextureAnimation(int on, struct cLegoCar *car);   // 0x004405d0

};
typedef char _chk_cLegoCarBrick_mgr[((unsigned)&((cLegoCarBrick *)0)->m_manager == 0x18c) ? 1 : -1];
typedef char _chk_cLegoCarBrick_state[((unsigned)&((cLegoCarBrick *)0)->m_state == 0x1b0) ? 1 : -1];
typedef char _chk_cLegoCarBrick_size[(sizeof(cLegoCarBrick) == 0x1c0) ? 1 : -1];

// cLegoCar (the car being assembled); the brick manager pings its attach-sound hook. Declared-only view.
struct cLegoCar_brickView { void PlayAttatchBrickSound(); };   // 0x004447d0 (PS2 cLegoCar::PlayAttatchBrickSound)

// cCarBrickManager — owns the array of cLegoCarBrick* that fly onto the car during assembly. Each brick
// carries a state-flags word @+0x1b0 (bit1 = attaching/animating, bit0 = attached, bit2/bit3 = detach state)
// and a per-brick countdown timer @+0x1b8. Manager fields: car @+0x58, brick count @+0x60, brick* array @+0x64.
// A cObject subclass (vtable PS2 0x0039c370); only the bookkeeping methods need the field view here.
struct cCarBrickManager : cObject {
    cLegoCar_brickView *m_car;              // +0x58  (the cLegoCar; this view only adds the sound hook)
    void  *m_brickSource;                   // +0x5c  sInitCarBrickManager::brickSource
    int    m_brickCount;              // +0x60
    cLegoCarBrick **m_bricks;         // +0x64  (array of brick pointers)
    int    _unk68[2];                 // +0x68..+0x6f not read by any reconstructed body yet
    int    m_attachedCount;           // +0x70  INT count of attached bricks (`fild` in cLegoCar::FixCar
                                      //        0x00444650 / DamageCar 0x004447f0; AttatchBrickToCar bumps it)

    // 0x0043EB40 (PS2 __ct__16cCarBrickManagerFP20sInitCarBrickManager, LR2.MAP:16474, 0x9C, 0x43 bytes on PC, `ret 4`). DECLARED-ONLY -- the body is rowed but not reconstructed, and the one
    // PC call site is 0x00440EF5 inside cLegoCar::InitialiseObject. The signature is ATTESTED by the
    // oracle mangling, and the record it takes is sInitCarBrickManager above (rec2 sections 2 and 4:
    // the ctor reads [EDI+0x38] -> this+0x58 and [EDI+0x34] -> this+0x5C and nothing past +0x3B).
    // Additive edit 2026-10-17 (imp4): it changes no layout and no existing call.
    cCarBrickManager(struct sInitCarBrickManager *init);

    int  UpdateObject(float dt);      // 0x0043f430 (PS2 0x00293020) -- tick attach timers, snap+sound when due
    void DetatchAllBricks(float dt);  // 0x0043f4a0 (PS2 0x002930e0) -- detach every not-attaching/detaching brick
    int  DetatchNextBrick(float dt);  // 0x0043f4e0 (PS2 0x00293180) -- detach the first attached brick (bit0)
    int  AttatchNextBrick(float dt);  // 0x0043f520 (PS2 0x002931e0) -- attach the last brick flagged bit2, from the end
    void DetatchBrickFromCar(int idx, float dt);  // 0x0043f560 (PS2 0x00293240; declared-only)
    void AttatchBrickToCar(int idx, float dt);    // 0x0043f710 (PS2 0x00293500; declared-only)
};

#endif // LEGOCARBRICKS_H
