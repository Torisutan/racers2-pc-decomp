// Lego Car.cpp — cLegoCar. PS2 twin Lego Car.cpp / cLegoCar. Anchored by GetObjectSize = `mov eax,0x2d0; ret` (unique @0x00440950,
// single vtable ref -> no ICF fold). GetObjectSize sweep. See [[legoweapons-subsystem]].

#ifndef LEGOCAR_H
#define LEGOCAR_H

struct sInitLegoCar;

#include "Car.h"   // cCar -- the ATTESTED DIRECT base

// **`cLegoCar : cCar`, ATTESTED 2026-08-07 by DECODING THE CTOR 0x004408a0**, whose base call targets
// 0x004c7c60 = cCar::cCar (identified via the byte-matched cCar::GetObjectSize 0x004c7c90 at slot 20 of the
// vtable that ctor installs). cCar in turn derives from cGeneralMobileFadable -- see Car.h.
//
// EARLIER I HAD THIS WRONG: the vtable shows slot 12 = 0x004bcf60 (cGeneralMobileFadable::Render) inherited
// unchanged, and I read that as `cLegoCar : cGeneralMobileFadable`. A vtable proves ANCESTRY, not a DIRECT
// base -- cCar sits in between. PRIMARY vtable 0x00531604 (slot 20 = 0x00440950 GetObjectSize, unique in
// .rdata), SECONDARY 0x005315b4, thunks at slots 11/12 = 0x00445ba0 / 0x00445bb0.
// REFUTED 2026-10-17 (spine-apply-legocar-csea-lay3): this header used to claim cLegoCar declares NO
// data members of its own. It has 46 distinct this-relative offsets in 0x1b8..0x2d0, 21 of them stored
// by the ctor alone. The own table is now applied below; raw-offset access still works unchanged.
// t1170 -- cLegoCar's SEVENTEEN pre-vptr stores, written from the MEMBER-INITIALIZER slot.
//
// The OG ctor 0x004408a0 is INTERLEAVED: SEVENTEEN stores run BEFORE the first vptr store and four
// more run AFTER them. MEASURED 2026-10-17 (lay3 contradiction #5): the sentence after this one used
// to say eighteen. The seventeen are 0x004408b6(+1BC), 08be(+1D4), 08c4(+1F4), 08ca(+204), 08d0(+214),
// 08d6(+218), 08dc(+21C), 08e2(+25C), 08e8(+260), 08ee(+264), 08f4(+268), 08fa(+290), 0906(+294),
// 090c(+29C), 0912(+2C4), 0918(+2C8), 091e(+2CC); the first vptr store is at 0x00440924, and the late
// four are +1C0/+1C4/+1C8/+1CC at 0x00440931/37/3f/46. Lines :20 and :23 already agreed with this.
// more run AFTER them. MSVC6 emits vptr stores immediately after the base-ctor call and the
// constructor BODY after them, so no body-only shape can straddle them -- which is why this ctor's
// byte-match was deliberately traded away in 2026-08-07 to buy the two `@88@` thunks.
// **t1168 MEASURED that MSVC6 emits MEMBER INITIALIZERS *BEFORE* the vptr stores.** So the early
// group goes in a member-init slot and the late group stays in the body, and the pair straddles the
// vptr stores exactly as retail does. The trade does not have to be paid at all.
//
// Raw offsets on purpose: cCar is a declared-only view modelling no storage, so plain data members
// could not land at these offsets. The slot asserts NO layout -- it performs the same stores, at
// the same offsets from `this`, that the constructor body performed before.
struct cLegoCarInitSlot {
    cLegoCarInitSlot(void *self, struct sInitLegoCar *init)
    {
        int *p = (int *)self;
        int zero = 0;
        p[0x6f] = *(int *)((char *)init + 0x104);
        p[0x75] = zero;
        p[0x7d] = zero;
        p[0x81] = zero;
        p[0x85] = zero;
        p[0x86] = zero;
        p[0x87] = zero;
        p[0x97] = zero;
        p[0x98] = zero;
        p[0x99] = zero;
        p[0x9a] = zero;
        p[0xa4] = zero;
        p[0xa5] = *(int *)((char *)init + 0x108);
        p[0xa7] = zero;
        p[0xb1] = zero;
        p[0xb2] = zero;
        p[0xb3] = zero;
    }
};

struct cLegoCar : cCar {
    cLegoCarInitSlot m_initSlot;   // t1170: the seventeen pre-vptr stores, in the member-init slot
    // TABLE A APPLIED 2026-10-17 (spine-apply-legocar-csea-lay3) from
    // docs/evidence/_audit/layout-legocar-csea-lay3-2026-10-17.md. Extent is PROVEN, not assumed:
    // GetObjectSize 0x00440950 is `mov eax,0x2d0; ret` (row DONE, pc_size 0x6), so sizeof(cLegoCar) must
    // be 0x2d0 -- asserted at compile time immediately after this struct.
    // WHY THE FILLER IS HERE: cCar is a declared-only view that models NO storage. Measured BEFORE this
    // edit: sizeof(cCar) == 0x5C and sizeof(cLegoCar) == 0x60, so the own payload cannot simply be
    // appended -- the compiler would land the first field at +0x5C, not +0x1b8. _ownGap pins it at +0x1b8
    // exactly (0x1b8 - 0x60 = 0x158). Growing the model 0x60 -> 0x2d0 moves no codegen: measured, nothing
    // in src/ or include/ does `new cLegoCar`, `sizeof(cLegoCar)`, or derives structurally from cLegoCar
    // (cLegoRacer is modelled FLAT, not as a subclass), and src/car/LegoCar.cpp reaches fields by cast.
    // !! UNRESOLVED -- READ BEFORE USING THESE OFFSETS (packet U-1). The SECONDARY vtable 0x005315B4 holds
    // 0x00444A00 CollisionCallBack, 0x00444D30 and 0x00445990 UNTHUNKED, while its neighbours 0x00445BA0
    // and 0x00445BB0 are real @88@ thunks. Working hypothesis [INFERRED, NOT CONFIRMED]: the physics
    // system dispatches straight to those unthunked entries, so their bodies receive the INTERIOR pointer
    // (this+0x58, the vptr stored at 0x0044092a) and every [reg+disp] inside them is +0x58 SHIFTED and must
    // NOT be read as a cLegoCar offset. Four reads in 0x00444a00 contradict this table in exactly that way
    // (fld [edi+1C8h] 0x00444ceb on a pointer slot; mov eax,[edi+244h]; fld [eax+30h] 0x00444a1a treating a
    // float slot as a pointer), with EDI provably unreassigned 0x00444a0e..0x00444d11. Needs ONE
    // caller-side check -- who loads ECX for that slot. TODO. Do NOT bend this table to fit those bodies.
    // ** U-1 RESOLVED IN PRINCIPLE 30.11.2026 (cLegoCar raw-cleanup run) -- the table is right, the bodies
    // are secondary-`this` overrides.** An override of a virtual that only the SECONDARY base
    // (cMobilePhysics, slots 13/14/15/19) declares receives `this` = the subobject at +0x58, with no
    // thunk. Every "contradiction" closes with exactly -0x58: PreventCollisionImpulse 0x00444d30 reads
    // [this+0x164] = +0x1bc racer and compares the party against this-0x58 = the car; ZeroKineticEnergy
    // 0x004449a0 walks [this+0x168] = +0x1c0 wheels (which is why the PS2 twin "walks +0x1c0") and zeroes
    // [this+0x19c] = +0x1f4. DONE 30.11.2026: cMobilePhysics slots 13/14/15/19 are named virtuals and
    // ZeroKineticEnergy / PreventCollisionImpulse below are byte-identical overrides written against members.
    // m_initSlot (1 byte, storage-less) sits at +0x1b8 now that cCar models its own 0x180..0x1b7 fields
    // (30.11.2026); the old `_ownGap` filler that stood in for them is gone.
    char  gap_1b9[3];             // +0x1b9..+0x1bb; +0x1b8 has no this-relative access in this compiland (U-4)
    void *racer;                  // +0x1bc cLegoRacer* from init+0x104 (0x004408b6); HIGH, and this header
                                  // already relies on "the racer is at +0x1bc"
    struct cLegoWheel *wheels[4]; // +0x1c0..+0x1cc wheel[0..3]; 4-step walks 0x004443c3 / 0x00444481 / 0x004425b1
    void *kindDescriptor;         // +0x1d0 per-vehicle-kind descriptor whose dword[0] is a small enum;
                                  // the descriptor CLASS is TODO (U-2). MED shape / LOW identity.
    float gripScalar;             // +0x1d4 float (0.2f default 0x00444d05; GetSurfaceGrip 0x00444d76); NAME TODO
    float f_1d8;                  // +0x1d8 float (fstp 0x00444cff -- inside a shifted-base body, see U-1)
    int   i_1dc;                  // +0x1dc int counter (0x00443e68/85). U-3: may be a Vector if U-1 flips.
    int   i_1e0;                  // +0x1e0 int counter (0x00443e70..0x00443e78). U-3 as above.
    char  gap_1e4[4];             // +0x1e4 address-of only (0x00443f8d) -- unmodelled
    char  gap_1e8[4];             // +0x1e8 no this-relative access (U-4)
    char  gap_1ec[8];             // +0x1ec,+0x1f0 are NOT cLegoCar members: SetFeedback reaches them through
                                  // the RACER (mov ebx,[esi+1BCh] 0x00445651 / 0x004458de). ANTI-EVIDENCE.
    float f_1f4;                  // +0x1f4 float (fld 0x00442a02) MED-HIGH
    char *p_1f8;                  // +0x1f8 sub-record address or pointer (0x00443f63 / 0x0044404c); its
                                  // FLOATNESS is UNCONFIRMED (U-5) -- modelled as a pointer, not a float.
    char  gap_1fc[8];             // +0x1fc,+0x200 no this-relative access (U-4)
    int   i_204;                  // +0x204 wheel index/count (BestWheelSpeed 0x00444280, Slip 0x00444311)
    char  rec_208[12];            // +0x208 embedded 12-byte sub-record; a dword is copied into its +8 (0x00442099)
    unsigned int flags_214;       // +0x214 byte-tested for bit 4 (0x00443c01 then test al,4 at 0x00443c0d)
    float f_218;                  // +0x218 float built from racer+0x7c (fstp 0x004423d8) HIGH
    float f_21c;                  // +0x21c float from racer+0x74; read by GetSurfaceGrip 0x00444d8a HIGH
    float f_220;                  // +0x220 float from racer+0x78 (fstp 0x004423ea) HIGH
    float f_224;                  // +0x224 float (0.3f 0x00442071, 5.0f 0x004427a2; ProcessSounds 0x00444e57) HIGH
    int   stateSelector;          // +0x228 switch-A writes 0..6 (0x00440ddd..0x00440e25); read as switch-B
                                  // selector at 0x00444dce
    float f_22c;                  // +0x22c float (fld 0x00442e73) MED
    float f_230;                  // +0x230 zeroed 0x00442464 only; FLOATNESS UNCONFIRMED (U-5)
    Vector v_234;                 // +0x234 the last hit's contact normal, latched by CollisionCallBack 0x00444a00
                                  // (`[edi+0x1dc]` off the +0x58 subobject) together with f_22c/f_230
    float f_240;                  // +0x240 float seeded from the 5.0f pool 0x00531590 (0x00442416); fadd/fsubr
                                  // ladder 0x00443c29..0x00443c57 HIGH
    float f_244;                  // +0x244 float clamped to 1.0f (0x0044248f). NOTE 0x00444a1a reads it AS A
                                  // POINTER -- that is the U-1 shifted-base signature, not evidence against +0x244.
    int   b_248;                  // +0x248 bool 0/1 (0x00440c2c / 0x00440dba); compared at 0x004426eb HIGH
    void *wheelRecords[4];        // +0x24c..+0x25b four 20-byte heap records, one per wheel: new(0x14) via
                                  // 0x004a4190, stored through [ebp+ebx*4+24Ch] 0x00440da9. The packet also
                                  // lists 0x250..0x258 as an "unattested gap" -- that is only the ABSENCE OF A
                                  // LITERAL DISPLACEMENT; these accesses are INDEXED, so the array covers them.
    float bestSpeed;              // +0x25c float best-wheel |speed| for the engine sound: SndCalcBestWheelSpeed
                                  // 0x00444280 stores the float max (fstp) or a plain 0 (cleared 0x0044428d);
                                  // used as a call arg 0x00444dbe. Was `int i_25c` -- retyped 30.11.2026.
    float bestSlip;               // +0x260 float best-wheel slip (fstp 0x0044435a, cleared 0x0044431b) HIGH
    int   i_264;                  // +0x264 int (StopSounds 0x0044519a; read 0x00444dde) MED
    float f_268;                  // +0x268 float, 1.0f at 0x004450dc (volume/scale) MED-HIGH
    struct cSoundEffect *soundObjects[9]; // +0x26c..+0x28c NINE sound-object pointers, each from a call [edx+44h] in
                                  // InitialiseObject 0x00441cc5..0x00441d69. STORE order is 270,26c,274,278,
                                  // 27c,280,284,288,28c -- so array order is MEMORY order, NOT store order.
                                  // Released in DESCENDING order 0x0044264d..0x004426cb. Class LOW (U-2).
    int   i_290;                  // +0x290 int/flag, ctor zero only -- UNCONFIRMED (U-5)
    void *brickSource;            // +0x294 POINTER, from sInitLegoCar+0x108 (load 0x00440900
                                  // mov ecx,[edi+0x108]; store 0x00440906 mov [esi+0x294],ecx;
                                  // PS2 0x00281650). DEREF'd unguarded: fld [eax+0x20] / fsub
                                  // [eax+0x14] 0x00442470 (PS2 0x00283BCC). Copied to
                                  // sInitCarBrickManager+0x34 0x00440ED1, then re-read as an
                                  // ELEMENT COUNT 0x0043ED7D -> new[] "array of GM ptrs for
                                  // carbricks" 0x00542458. NOT a scalar and NOT a sub-record
                                  // start: +0x298 is independently cCarBrickManager* and +0x29c
                                  // is ctor-zero only. Pointee [inferred] sBrickCreationWrapper
                                  // (36 x 0x14 items at +0x24, PS2 ctor 0x002B5D40 MAP:16804).
                                  // The ASSOCIATION is NOT attested -- no site writes
                                  // sInitLegoCar+0x108 on either platform (ro1 TODO-1) -- so
                                  // the declaration stays `void *`, NOT `sBrickCreationWrapper *`.
                                  // Evidence: docs/evidence/_audit/legocar-i294-ro1-2026-10-17.md
    struct cCarBrickManager *brickManager; // +0x298 cCarBrickManager* -- DetatchAllBricks 0x0043f4a0 via 0x00444565 HIGH
    struct cCarShellManager *shellManager; // +0x29c the car's shell manager: LegoCarBricks.cpp calls DetachBrick /
                                  // AttachBrick on it, CollisionCallBack reads its m_shellSize. Was `int i_29c`
                                  // ("ctor zero only") until 30.11.2026.
    char *sub_2a0;                // +0x2a0 UNCONFIRMED (U-5). CITATION VOID 2026-10-17 (ro1 s4): the lea at
                                  // 0x004421F0 and the three-dword group below it are car->wheels[ebx]+0x294 --
                                  // ESI = [ebp+ebx*4+0x1c0] at 0x004420A2, i.e. a cLegoWheel field (cf.
                                  // cLegoWheel::StoreSubFrameState fadd [esi+0x294] 0x0044BEA0) -- NOT this
                                  // member. That removes the evidence for a sub-record here; it does not
                                  // disprove that +0x2a0 is a car field.
    float f_2a4;                  // +0x2a4 NotifyPitFix 0x00444633 stores its FLOAT argument here (via edx).
                                  // Was `int i_2a4`; retyped 30.11.2026 from that single (float) writer. LOW
    float f_2a8;                  // +0x2a8 float, 0.1f default (0x00444628) HIGH
    float f_2ac;                  // +0x2ac float (fld 0x004445e3, stored 0x00444613) MED
    float f_2b0;                  // +0x2b0 float, fcomp in FixCar, copied to +0x2bc at 0x004445ac MED
    float f_2b4;                  // +0x2b4 float, default 12.0f (0x004423fa) MED-HIGH
    float f_2b8;                  // +0x2b8 float, default 3.0f (0x004423f0); fcomp/fsub at 13 sites HIGH
    float chassisHp;              // +0x2bc float chassis HP (DamageChassis/RepairChassis 0x00444533..0x0044458a) HIGH
    float f_2c0;                  // +0x2c0 float (fstp 0x0044246a; fmul in FixCar) MED
    // +0x2c4/+0x2c8/+0x2cc RETYPED 30.11.2026 from `float v_2c4[3]`: CollisionEffectCallBack 0x00445990 (and its
    // PS2 twin) accumulate the mass-weighted and raw impact into the two floats and store an INT (the
    // surface id, movsx of a short) into +0x2cc.
    float f_2c4;                  // +0x2c4 running mass-weighted impact
    float f_2c8;                  // +0x2c8 running raw impact
    int   i_2cc;                  // +0x2cc last positive surface id from GetSurfacePropsAtPos
                                  // ctor-zeroed (0x00440912/18/1e); read by
                                  // SetFeedback 0x004456c5 / 0x004457a6, both before its ESI kill
    // Declaring this emits the destructor triple: ??1 + ??_G + the 8-byte `@88@` adjustor thunk
    // ??_EcLegoCar@@WFI@AEPAXI@Z (OG 0x00445bc0 = `sub ecx,0x58; jmp 0x00440960`), which is the bankable
    // part. 0x00440960 is cLegoCar's OWN ??_G: it occurs EXACTLY ONCE in .rdata, at slot 0 (the ??_G slot)
    // of cLegoCar's primary vtable 0x00531604. NOTE the OG has NO ??1cLegoCar -- that ??_G calls
    // 0x00440980 = cGeneralMobileFadable::~cGeneralMobileFadable directly, so cLegoCar has no real
    // destructor body of its own. Ours is therefore EMPTY on purpose; the call operand is a masked reloc.
    // NO DESTRUCTOR IS DECLARED HERE, and that is LOAD-BEARING. Retail's `??_G` 0x00440960 sets NO vptrs
    // and calls cGeneralMobileFadable::~cGeneralMobileFadable 0x00440980 directly -- the shape MSVC emits
    // for a polymorphic class whose destructor is purely IMPLICIT. Measured 2026-08-07:
    //   * out-of-line `~cLegoCar() {}` -> `??_G` calls OUR `??1`               (diverges)
    //   * inline      `~cLegoCar() {}` -> `??_G` prepends 2 own-vptr stores    (diverges, 63.6%)
    //   * no declaration at all        -> `??_G` calls the base dtor directly  (the OG shape)
    // The base's destructor is already virtual, so slot 0 and the `@88@` thunk ??_EcLegoCar
    // (OG 0x00445bc0 -> ??_G 0x00440960) are still emitted without any declaration here.
    // 0x004431a0 (PS2 UpdatePhysics__8cLegoCarFv @0x284d70) -- sleep check, then tail-call the base.
    // !! RETURN TYPE CHANGED void -> int 2026-08-07: cObject declares slot 8 as `virtual int
    // UpdatePhysics()`, and a differing return type is not covariant, so `void` would NOT override it.
    // As `int` it becomes an implicit override and MSVC emits the `@88@` thunk 0x00445ba0 -- the same free
    // mechanism that gave cWeaponSlizer its thunk. Body 0x004431a0 is only REIMPLEMENTED, no golden risked.
    int  UpdatePhysics();
    // 0x00442f20 (PS2 PreparePhysics__8cLegoCarFv @0x284aa0) -- seed this frame's force/torque
    // accumulators; three paths (wheels-on-ground / bonus-game mode / base handoff).
    int  PreparePhysics();
    cLegoCar(sInitLegoCar *init);        // 0x004408a0 (PS2 __ct__8cLegoCarFP12sInitLegoCar)
    int  GetObjectSize();                // 0x00440950 (PS2 cLegoCar::GetObjectSize) -- return 0x2d0
    void RepairChassis(float hp);        // 0x00444580
    void RepairTheCarTotally();          // 0x004445a0 (PS2 RepairTheCarTotally__8cLegoCarFv 0x00286a30)
    void DisableCar();                   // 0x00444370 (PS2 DisableCar__8cLegoCarFv 0x002865c0)
    void EnableCar();                    // 0x00444440 (PS2 EnableCar__8cLegoCarFv 0x002867a0)
    // 0x00445160 -- NAME PINNED BY LINK ORDER, not proximity: PS2 has ProcessSounds 0x002874d0 immediately
    // followed by StopSounds 0x00287a10, and the PC has ProcessSounds 0x00444db0 (ending 0x0044515f)
    // immediately followed by this. `Fv` matches the no-arg thiscall DisableCar makes. Declared-only.
    void StopSounds();                   // 0x00445160 (PS2 StopSounds__8cLegoCarFv 0x00287a10)
    void RequestKillMotion(float when);  // 0x004449e0
    void PlayAttatchBrickSound();        // 0x004447d0
    void PlayDetatchBrickSound();        // 0x004447e0
    float GetSurfaceGrip();              // 0x00444d70
    void  SndCalcBestWheelSlip();        // 0x00444310
    void  SndCalcBestWheelSpeed();       // 0x00444280
    void  NotifyPitFix(float t);         // 0x004445e0
    // 0x004439f0 (PS2 ProcessMessage__8cLegoCarFR8String24Pv 0x00285980, 1112 bytes). TEN arms: the
    // first four return, the last six fall through. Declared NON-VIRTUAL like the rest of this view.
    void  ProcessMessage(struct String24 &msg, void *param);   // 0x004439f0
    void  FixCar(float t);               // 0x00444650 (declared-only; called by NotifyPitFix)
    // 0x004447f0 -- the real DamageCar, CONFIRMED by the PS2 twin's body (0x00286ce0): same two opening
    // guards on +0x2bc and +0x2a8, same brick-detach loop. Declared-only; not yet reconstructed.
    void  DamageCar(float dmg);          // 0x004447f0 (PS2 DamageCar__8cLegoCarFf 0x00286ce0)
    // 0x004409A0 (PS2 InitialiseObject__8cLegoCarFv @0x281750, 0x24D4; LR2.MAP:16295, decorated
    // `InitialiseObject__8cLegoCarFv` LR2.MAP:2202 -> zero parameters). NON-VIRTUAL named view,
    // same convention as cCar::InitialiseObject (include/Car.h:27) -- it HIDES the base rather
    // than overriding it, so declaring it moves no slot and no offset. Additive 2026-10-17.
    void  InitialiseObject();
    void  PinkEffectRepair();            // 0x00444960 (PS2 PinkEffectRepair__8cLegoCarFv 0x00286e70)
    void  ZeroKineticEnergy();           // 0x004449a0 (PS2 ZeroKineticEnergy__8cLegoCarFv 0x00286ed0) --
                                         // override of cMobilePhysics slot 19: `this` = +0x58 subobject
    // 0x00444d30 (PS2 PreventCollisionImpulse__8cLegoCarFP14cCollisionInfo 0x00287410). Declared
    // NON-VIRTUAL deliberately: LR2.MAP gives this an `@88@` thunk, so it lives on the cMobilePhysics
    // SECONDARY vtable, and declaring it virtual here would shift cLegoCar's layout (18c/18g).
    // The parameter is `cCollisionInfo*` per the oracle; typed void* here so the TU asserts no layout it
    // has not verified -- codegen is identical for a pointer argument.
    int   PreventCollisionImpulse(struct cCollisionInfo *info);   // 0x00444d30
    // 0x00444a00 (PS2 CollisionCallBack__8cLegoCarFP14cCollisionInfoR16cPhysicsCollInfo 0x00286f60).
    // NON-VIRTUAL for the same reason as PreventCollisionImpulse above -- same cMobilePhysics secondary
    // vtable, same `@88@` thunk family, and `this` is therefore the sub-object at primary+0x58.
    // `ret 8` = two stack args; both typed void* so the TU asserts no layout it has not verified.
    // Declared void: NO path sets eax (unlike PreventCollisionImpulse's explicit `xor eax,eax`), and the
    // mangling encodes no return type, so void is what the bytes evidence.
    void  CollisionCallBack(struct cCollisionInfo *info, struct cPhysicsCollInfo &coll);   // 0x00444a00 (slot-15 override)
    // 0x00445990 (PS2 CollisionEffectCallBack__8cLegoCarFP14cCollisionInfo 0x002883e0). NON-VIRTUAL for
    // the same reason as the two above -- `@88@` thunk at PS2 0x002887b0, so `this` is primary+0x58.
    // `ret 4` = one stack arg. Declared void: no path sets eax.
    void  CollisionEffectCallBack(struct cCollisionInfo *info);         // 0x00445990
    // 0x00445a80 (PS2 ManageTextureAnimation__8cLegoCarFiP13cRenderObject 0x00288550). `ret 8` = two
    // stack args, matching the oracle's (int, cRenderObject*). A PRIMARY-vtable method -- unlike the
    // three above -- so `this` is the cLegoCar primary here.
    void  ManageTextureAnimation(int on, struct cRenderObject *obj);   // 0x00445a80
    // 0x00445640 (PS2 SetFeedback__8cLegoCarFf 0x00287ff0). `ret 4` = one stack arg, read as a float.
    // A PRIMARY-vtable method: `this` is the cLegoCar primary and the racer is at +0x1bc.
    void  SetFeedback(float amount);   // 0x00445640
    // 0x00443790 (PS2 SpeedBoost__8cLegoCarFf 0x002856c0). `ret 4` = one stack arg, read as a float,
    // and it is the ONLY one-argument symbol the oracle places in this span -- see the row.
    void  SpeedBoost(float amount);    // 0x00443790
    // 0x00443c00 (PS2 SpecialCameraControl__8cLegoCarFP7cCameraRi 0x00285de0). `ret 8`, returns 1.
    // NON-VIRTUAL: a primary-vtable method by `this` (it reads +0x214/+0x240/+0x244/+0x1bc off the
    // primary), but it is reached by a direct call, so no slot is claimed. The argument types are read
    // off its callee's row -- cLegoRacer::ProcessNormalRacerCamera(cCamera*, int&, float, float),
    // 0x00449750 -- which it forwards both of them to unchanged.
    int   SpecialCameraControl(struct cCamera *cam, int &mode);   // 0x00443c00
    // 0x00443930 (PS2 CalcWheeliePosOffset__8cLegoCarFR6VectorR10Quaternion 0x002857a0). `ret 8`.
    void  CalcWheeliePosOffset(struct Vector &out, struct Quaternion &q);   // 0x00443930
    // 0x00443830 and 0x004438b0 -- CalcWheeliePosOffset's TWO OUTLINED HELPERS. `references_to` gives
    // each EXACTLY ONE call site and both are inside 0x00443930.
    // **NAMES ATTESTED 2026-08-13, NOT INFERRED.** They were carried as invented names
    // (CalcWheelPosAverage / CalcWheelOffsetAverage) because the ADDRESSED oracle
    // (tools/ps2_symbols.json) has no entry for them -- but LR2.MAP's `.mwcats` section does:
    //     .mwcats_GetBackWheelPos__8cLegoCarFR6Vector      (Lego Car.cpp)
    //     .mwcats_GetBackWheelOffset__8cLegoCarFR6Vector   (Lego Car.cpp)
    // Both are cLegoCar methods taking ONE `Vector&`, which matches the `ret 4` arity, and the bodies
    // match the names: 0x00443830 averages the two back wheels' POSITIONS, 0x004438b0 averages their
    // +0xd4 OFFSET vectors. The addressed oracle is NOT the whole map -- check `.mwcats` before
    // inventing a name.
    void  GetBackWheelPos(struct Vector &out);      // 0x00443830
    void  GetBackWheelOffset(struct Vector &out);   // 0x004438b0
    // 0x00444530 -- DamageCar's OUTLINED TAIL, not a function the oracle names. PS2 inlines this block at
    // the end of DamageCar; MSVC outlined it, and references_to gives it exactly ONE caller, 0x00444954,
    // inside DamageCar itself.  [name inferred]
    void  ApplyChassisDamage(float dmg); // 0x00444530
};

// Fatal(const char*,...) -- Debug Handling.cpp, 0x004ab2a0 (varargs; the true LR2.MAP signature).
// Declared-only here so the call emits a masked reloc. Other TUs declare it locally too, with varying
// arity (ObjectControl.cpp `Fatal(const char*)`, UniqueBlocks.h `FatalError`); same address either way.
extern void Fatal(const char *fmt, ...);

// cCarShellManager -- the car's detachable-shell/brick bookkeeping, same TU as cLegoCar (Lego Car.cpp).
// Four owned pointers checked by FatalIfInitialised, in the OG's test order: +0x4, +0x0, +0x14, +0xc.
// --- cCarShellManager::AttachBrick collaborators ---------------------------------------------------
// A cLegoCarBrick receiver view: both accessors are __thiscall with NO arguments and return a pointer.
// (Do not be misled by the pushes that surround the GetInitPosition call -- see the note in AttachBrick.)
#include "LegoCarBricks.h"   // cLegoCarBrick -- the real class the former cLegoCarBrick view stood in
                            // for (GetInitPosition 0x00440060 / GetInitOrientation 0x00440070)
// A 0x24-byte Matrix stack temp; assigning a Quaternion to it is 0x004a4d30.
struct cCSMMatrix {
    char _pad[0x24];
    void operator=(const void *quat);         // 0x004a4d30  Matrix::operator=(const Quaternion&)
};
// The collision system singleton POINTER @0x00679e34; only vtable slot 4 (+0x10) is reached here.
// OFF-BY-ONE CORRECTED 2026-08-13 (tick 17w): the comment always said slot 4 (+0x10) but only THREE
// dummies were declared, so PlaceShell landed at +0x0c and every call site emitted `call [reg+12]`.
// The OG has `call dword ptr [ebp+16]` at 0x004452ab -- +0x10, i.e. the comment was right and the
// declaration was wrong. AttachBrick (REIMPLEMENTED, no golden at risk) was silently calling the wrong
// slot too; this fixes both. Caught by SetBricks's first measurement, not by inspection.
struct cCSMCollisionSys {
    virtual void v0() {} virtual void v1() {} virtual void v2() {} virtual void v3() {}
    virtual void PlaceShell(void *shell, const void *pos, const cCSMMatrix *ori, int flag);  // slot 4 (+0x10)
};
// The global itself is `pCollisionSystem` (include/CollisionSystem.h), which src/collision/
// ScInterface.cpp defines. This header used to declare its own `g_csmCollisionSys` for the SAME
// address, and src/data/SingletonPointers.cpp DEFINED that too -- so the standalone build allocated TWO
// pointers where the OG has one, and whichever TU wrote its copy, the other never saw it. Both link, so the
// unresolved count never showed it (found + fixed 2026-07-30 by the new duplicate-definition detector in
// link_gaps.py --aliases). The VIEW TYPE above stays (ciCollisionSystem does not declare PlaceShell) and is
// reached by cast, exactly as LegoCar.cpp already does for ChangeShell.
// __cdecl, FIVE plain args (the OG cleans 0x14) -- matches the PS2 signature one-for-one.
extern "C" void GenerateBoundingBox(void *shellOut, void *brickArray, int count,
                                    void *minOut, void *maxOut);        // 0x004b98d0
extern "C" void DisableCollisions_4b9830(void *obj);   // 0x004b9830
extern "C" void EnableCollisions_4b9850(void *obj);    // 0x004b9850

struct cCarShellManager {
    // ===== DATA (30.11.2026): the ctor 0x004451b0 zeroes exactly these seven dwords. Names repo-local. =====
    // RETYPED/RENAMED 2026-12-02 from the InitialiseObject / SetBricks / ShutDownObject / DetachBrick bodies
    // (names [inferred]): +0x00 and +0x04 are the count and array SetBricks fills and GenerateBoundingBox walks.
    int                       m_numObjects;  // +0x00 brick count + 1 (SetBricks); FatalIf* test it
    struct cCollisionObject **m_objects;     // +0x04 per-brick collision objects + the trailing m_shellObj
                                             //       (SetBricks allocates, DeleteBricks frees)
    struct cCollisionObject  *m_carCollObj;  // +0x08 the car's own collision object (car->m_collObj)
    struct cCollisionShell   *m_carShell;    // +0x0c the car model's shell (car->m_renderObject->m_model)
    struct cCollisionObject  *m_shellObj;    // +0x10 collision object Add()ed for m_carShell
    struct cCollisionShell   *m_shell;       // +0x14 the generated brick shell (SetShellSize reads its bounds)
    Vector                    m_boxMin;      // +0x18 local bounding-box seed (InitialiseObject: -2,0,-2)
    Vector                    m_boxMax;      // +0x24 (InitialiseObject: 2,3,2)
    float  m_shellSize;    // +0x30 bounding radius of the shell (SetShellSize); cLegoCar::CollisionCallBack
                           //       softens impulses by clamp(1/m_shellSize, 0.2, 1.0)
    // ~cCarShellManager() 0x004451d0 (PS2 __dt__16cCarShellManagerFv 0x00287ad0, the CodeWarrior
    // combined dtor+deleting-dtor). Its whole body is `FatalIfInitialised();`, which MSVC emits as a
    // TAIL CALL -- the 5-byte `jmp 0x004451e0` that earlier looked like a bare thunk. Caller 0x0043f36c
    // shows the split-out MSVC shape: `call ~dtor; push this; call operator delete`.
    cCarShellManager();                  // 0x004451b0 (PS2 0x00287aa0) -- trivial field-zeroing ctor
    ~cCarShellManager();                 // 0x004451d0
    void FatalIfInitialised() const;     // 0x004451e0 (PS2 0x00287b30) -- name ATTESTED by LR2.MAP
    // 0x00445210 -- the OPPOSITE assert (Fatals when all four are ZERO, "cCarShellManager Is Not
    // Initialised."). NAME IS [inferred]: LR2.MAP has exactly ONE FatalIf* symbol in the whole binary,
    // because CodeWarrior INLINED this one -- PS2 cCarShellManager::ShutDownObject 0x00287d50 carries
    // the identical test inline (`p[1]==0 && p[0]==0 && p[5]==0 && p[3]==0 -> Fatal`). MSVC outlined it,
    // so a source-level function does exist. NAME NOW ATTESTED (t232): the oracle's ADDRESS-LESS symbol
    // list carries `FatalIfShutdown__16cCarShellManagerCFv` against Lego Car.cpp. The old note here
    // reasoned from "the PS2 inlined it" to "no oracle name" -- inlining removes the ADDRESS, not the NAME.
    void FatalIfShutdown() const;        // 0x00445210

    // 0x004452e0 (0xb bytes) -- `operator delete(this->f(0x4))`, __thiscall. PS2 inlines it as
    // `__dla__FPv(p[1])` inside ShutDownObject, which is why it has no ADDRESSED oracle entry -- but the
    // ADDRESS-LESS symbol list still NAMES it `DeleteBricks__16cCarShellManagerFv` (Lego Car.cpp).
    void DeleteBricks();                 // 0x004452e0 [DONE base — Lego Car.cpp]

    // 0x00445240 (0x92 bytes, `ret 8`) -- allocates the array DeleteBricks releases. PS2 inlines it into
    // InitialiseObject (0x00287b80), so it has no ADDRESSED oracle entry; the ADDRESS-LESS symbol list
    // names it `SetBricks__16cCarShellManagerFPP13cLegoCarBricki` (Lego Car.cpp) -- an exact signature
    // match. Its single caller is 0x0044539a inside the PC's InitialiseObject 0x004452f0.
    // [name ATTESTED t232; the ledger row has carried SetBricks since 45x, the C++ name lagged]
    void SetBricks(cLegoCarBrick **bricks, int count);

    void InitialiseObject(cLegoCar *car);  // 0x004452f0 (PS2 0x00287b80)
    void ShutDownObject();               // 0x004453f0 (PS2 0x00287d50)
    void DetachBrick(int idx);           // 0x00445450 (PS2 0x00287df0)
    void AttachBrick(int idx, cLegoCarBrick *brick);   // 0x004454b0 (PS2 0x00287e70)
    void SetShellSize();                 // 0x00445560 (PS2 0x00287f60) [declared-only]
};

// COMPILE-TIME EXTENT GUARD (spine-apply-legocar-csea-lay3): Table A tiles the retail extent exactly,
// so any later edit that shifts a field or mis-sizes _ownGap must break the build HERE instead of
// silently mis-annotating the class again. The extent is not a guess: GetObjectSize 0x00440950 is
// `mov eax,0x2d0; ret` (row DONE, pc_size 0x6). A wrong size makes the enumerator negative, which
// MSVC6 rejects -- a hard error, not a warning.
enum { legocar_size_is_0x2d0 = (sizeof(cLegoCar) == 0x2d0) ? 1 : -1 };
// The enum above can never fail (an enumerator of -1 is legal); these typedefs DO fail the build.
typedef char cLegoCar_size_is_0x2d0[(sizeof(cLegoCar) == 0x2d0) ? 1 : -1];
typedef char cLegoCar_racer_at_0x1bc[((unsigned)&((cLegoCar *)0)->racer == 0x1bc) ? 1 : -1];

#endif // LEGOCAR_H
