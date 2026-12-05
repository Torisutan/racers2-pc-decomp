// Bonus Game Pickups.cpp — cBonusPickup (the collectible object). See include/BonusGamePickups.h for the PS2
// oracle map + field layout. Backend base. The manager (Bonus Games Common.cpp) drives these via ProcessPickup.

#include "BonusGamePickups.h"
#include "WeaponsManager.h"   // g_weaponsManager @0x005544a4 -- Render's draw receiver
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)

// **NAME NOW ATTESTED 2026-08-13 -- this view is cObject::IsVisible().** The PS2 twin of
// cWeaponPickup::Render (Weapon Pickups.cpp) calls 0x004aa540 as `IsVisible__7cObjectFv`, so the guess
// below is resolved and the canonical declaration now lives in include/Object.h as `int IsVisible();`.
// The local `cBPVisGate` view is LEFT IN PLACE deliberately: renaming it here is byte-neutral but touches a
// byte-DONE golden's source for no gain, so it is recorded rather than churned. Use cObject::IsVisible in
// new work.
// 0x004aa540 [name was INFERRED when written -- the address was always certain]. cObject's per-frame
// visibility/LOD gate: it takes a distance through 0x004ba370, compares against the fade and cull
// thresholds, runs a frustum/occlusion test (0x004aa730), writes the resulting fade factor into the render
// object at +0x48 -> +0xc0, and returns 1 when the object should be drawn. 491 bytes of FP -- CALLED here,
// never reconstructed. It is a cObject method: it sits immediately after cObject::DeleteRenderObject
// 0x004aa530 in the same cluster. Cast-only TU view rather than a cObject spine change.
struct cBPVisGate { int ShouldRender(); };            // 0x004aa540 [INFERRED]

// 0x004917c0 [INFERRED NAME]. The weapons manager's "draw this pickup" entry, reached on g_weaponsManager
// with the pickup as its single argument. Cast-only view so no symbol is added to the cWeaponsManager spine.
struct cBPWeaponsDraw { void DrawPickup(cBonusPickup *p); };   // 0x004917c0 [INFERRED]

// cBonusPickup::Render()  (OG 0x00496140, 0x1a bytes) -- draw the pickup, but only when the shared cObject
// visibility/LOD gate says it is on screen; the actual draw is delegated to the weapons manager.
//
// SIZE VERIFIED before matching: the row carried a pc_size while ALSO saying "function end not determined",
// so it was re-derived -- the body ends on `ret` at 0x00496159 and 0x0049615a..0x0049615f is `90` padding,
// giving exactly 0x1a.
//
// BRANCH-ARM ORDER: the OG's `test eax,eax / jz` falls through into the draw, so the gate is written as a
// plain positive `if`.
void cBonusPickup::Render()
{
    if (((cBPVisGate *)this)->ShouldRender())
        ((cBPWeaponsDraw *)gTheGameManager.m_weaponsMgr)->DrawPickup(this);
}

// cBonusPickup::UpdatePhysics()  (OG 0x004961b0, 0x95; vtable slot 11 via the @88@ thunk 0x004964b0)
// -- run the standard mobile-physics step, then KEEP THE PICKUP INSIDE THE TERRAIN with a 3.0f margin:
// clamp x against Pmin.x/Pmax.x and z against Pmin.z/Pmax.z. Returns whatever the base step returned.
//
// SIZE 0x95 MEASURED FROM THE BYTES: three separate `c3` exits, the last at 0x00496244, then eleven 90s
// before SetState at 0x00496250.
//
// **THE FIELD OFFSETS ARE CONFIRMED BY InitialiseObject ABOVE, NOT ASSUMED.** That function caches
// `*(Vector *)(tp + 0x1ac) = ter->GetPmin()` and `*(Vector *)(tp + 0x1b8) = ter->GetPmax()`, so +0x1ac
// and +0x1b4 are Pmin.x/.z and +0x1b8/+0x1c0 are Pmax.x/.z -- exactly the four the OG reads here. The
// clamped +0x78/+0x80 are .x and .z of the same Vector StateActive copies whole from this+0x78.
//
// TWO if/else-if PAIRS, not four ifs: each `fstp st(0)` on the not-taken side is the compiler dropping
// the computed bound, and the low test jumps straight past the high test. The x pair merges into the z
// block; the z pair has its own `ret` in each arm, which is why the OG has three epilogues.
//
// The base call is `cMobilePhysics::StandardUpdatePhysics()` 0x004a67b0 (attested, declared in
// MobilePhysics.h). Writing it as a qualified BASE call rather than a hand-built +0x58 view is what
// makes MSVC emit the OG's `lea ecx,[esi+0x58]` by itself.
int cBonusPickup::UpdatePhysics()
{
    int r = cMobilePhysics::StandardUpdatePhysics();

    if (m_terrainMin.x + 3.0f > m_pos.x)
        m_pos.x = m_terrainMin.x + 3.0f;
    else if (m_terrainMax.x - 3.0f < m_pos.x)
        m_pos.x = m_terrainMax.x - 3.0f;

    if (m_terrainMin.z + 3.0f > m_pos.z)
        m_pos.z = m_terrainMin.z + 3.0f;
    else if (m_terrainMax.z - 3.0f < m_pos.z)
        m_pos.z = m_terrainMax.z - 3.0f;

    return r;
}

// cBonusPickup::ShutDownObject()  (OG 0x00495e80, 0x25; slot 7) -- run the cGeneralMobile base teardown, stop
// the effect sub-object (@+0x184, slot 7), then scalar-delete it if present.
void cBonusPickup::ShutDownObject()
{
    ((cGeneralMobile *)this)->ShutDownObject();   // cGeneralMobile::ShutDownObject PC 0x004bcef0 / PS2 0x00303760
    m_spawn->objSlot7();   // cObject slot 7 = ShutDownObject
    if (m_spawn != 0)
        delete m_spawn;     // virtual: `push 1; call [vt+0]`
}

// NOTE: the tiny getters physically in this .obj (0x00496120 -> +0xa4, 0x00496130 -> +0x64) are ICF folds of
// generic accessors shared binary-wide (0x00496120 is already owned as cMobilePhysics::GetpParentPhysics), so
// they are NOT attributed to cBonusPickup here -- an unnamed folded getter's owning class cannot be proven.

// cBonusPickup::IgnoreRacerCollision()  (OG 0x00496430, 0x1c; PS2 IgnoreRacerCollision__12cBonusPickupFv
// @0x003135B0, 0x28) -- true while the just-dropped pickup is still in its grace window, i.e. while the
// +0x190 timer SetState primed to 2.0f is above zero. Compares against the shared 0.0f pool constant.
//
// ⛔⛔ **RENAMED FROM THE INVENTED `CanCollect` AT t320.** The row carried the tag
// `[inferred: not in LR2.MAP]` and the .cpp said "Local name (inlined on PS2)" -- BOTH FALSE. The name is
// in LR2.MAP, in this very compiland, and this header's own line 5 already listed it; it had simply never
// been joined to an address. **AN "IT IS NOT IN THE ORACLE" VERDICT EXPIRES** [[ours-name-is-a-search-claim]].
//
// FOUR AGREEING SIGNALS: (1) PS2 orders SetState 0x003130F0 -> IgnoreRacerCollision 0x003135B0 ->
// MakeGameObj 0x003135E0 and PC orders SetState 0x00496250 -> THIS 0x00496430 -> MakeGameObj 0x00496450 --
// exact positional correspondence. (2) After t319 banked PreventCollisionImpulse this was the ONLY unrowed
// real function in the compiland's PS2 size table, and this was the only row in it carrying an invented
// name -- an elimination over a closed set. (3) PS2 0x28 -> PC 0x1c is ratio 0.7, in band. (4) **THE CALL
// SITES' POLARITY**: every caller writes `if (pickup->IgnoreRacerCollision() == 0) { ...collect... }`,
// which reads correctly as "if we are not ignoring racer collisions, collect it" and reads backwards as
// "if it cannot be collected, collect it". The old name made every call site say the opposite of itself.
int cBonusPickup::IgnoreRacerCollision()
{
    if (collectTimer > g_zero52f2f0) {
        return 1;
    }
    return 0;
}

// cBonusPickup::~cBonusPickup()  (OG 0x00495b70, 0x12 bytes) — restore both vtables (primary 0x005344e0
// @+0, secondary 0x00534490 @+0x58) then tail-call (jmp) the cGeneralMobile base dtor 0x004bcea0.
// auto_inline(off) keeps it out-of-line so the ??_G thunk emits a real masked-reloc CALL.
// The body is EMPTY on purpose: MSVC generates both vptr restores (0x005344e0 @+0, 0x00534490 @+0x58) and
// the tail-jmp to ~cGeneralMobile 0x004bcea0 from the class shape, and derives ??_G (0x00495b50) plus the
// adjustor{88} thunk (0x004964c0) from this one definition. auto_inline(off) keeps it out-of-line so ??_G
// emits a real masked-reloc CALL.
#pragma auto_inline(off)
cBonusPickup::~cBonusPickup()
{
}
#pragma auto_inline(on)

// cBonusPickup::cBonusPickup(sInitGeneralMobile *)  (OG 0x00495b10, 0x3a) -- NAME ATTESTED by LR2.MAP
// (`__ct__12cBonusPickupFP18sInitGeneralMobile`, Bonus Game Pickups.cpp), which also corrected the
// header's invented `sInitBonusPickup &`. Extent from the bytes: `c2 04 00` ends at 0x00495b49, then
// six 90s before ??_G at 0x00495b50.
//
// Category 0xa is the eObjType tag, built into a stack temp and passed BY VALUE:
// `push ecx` reserves the outgoing slot, `mov ecx,esp` points at it, `push 0xa`, `call 0x00401410`.
// That idiom is reachable here ONLY because include/Object.h already carries eObjType's DECLARED-ONLY
// copy constructor (added at 20d and gated tree-wide) -- the same mechanism t284 measured, and proved
// NOT to be safe for cExplBGRA, which has by-value CALLEE rows. eObjType has none, which is why the
// declaration can live in the shared header there and had to stay TU-local here.
//
// `mov eax,esi` before the ret is the constructor returning `this` (the t281 tell), not a value.
cBonusPickup::cBonusPickup(sInitGeneralMobile *init)
    : cGeneralMobile(eObjType(0xa), init)
{
    state = 0;
    m_spawn = 0;
}

// cBonusPickup::~cBonusPickup() [scalar deleting destructor]  (OG 0x00495b50, 0x1e bytes) — MSVC ??_G thunk
// (vtable slot 0): run ~cBonusPickup() (RealDtor 0x00495b70), then operator delete(this) iff the deleting
// flag (hidden arg bit0) is set.

// cBonusPickup::UpdateObject(float)  (OG 0x00495eb0, 0x3a bytes; PS2 0x00312c50) -- vtable slot 6: run the
// state handler for the pickup's current state and report whether it did anything.
//
// A SWITCH, not an if-chain: the OG dispatches with `dec eax / jz`, `sub eax,2 / jz`, `dec eax / jz` --
// the documented decrement-and-test signature MSVC emits for a switch over small values. States 1 and 4
// share one target and state 3 has its own, so the source shares a case label rather than duplicating.
//
// SIZE RE-DERIVED: the last `ret 4` ends at 0x00495eea, padding 0x00495eea..0x00495eef, next function at
// 0x00495ef0 -- exactly 0x3a.
int cBonusPickup::UpdateObject(float dt)
{
    switch (state) {
    case 1:
    case 4:
        StateActive(dt);
        return 1;
    case 3:
        StateInAir(dt);
        return 1;
    }
    return 0;
}

#include "FileName.h"            // sDirectoryName (0x80 = the rep movsd count of 32 dwords)
#include "CollisionSystem.h"      // cCollisionSystem::DisableCollisions 0x004b9830
#include "GenMobile.h"            // cGeneralMobile::InitialiseObject 0x004bced0 (the base)
#include "BonusGames.h"           // cBonusGameManager::modelPath (+0xdc)
#include "RaceData.h"             // gpRaceData @0x0053e3c0 -> m_terrain (+0x48)
#include "Terrain2.h"             // cTerrain2::GetPmin 0x004c4140 / GetPmax 0x004c41a0

struct sMyGenMobInit;   // 0x005780e0 [ORACLE NAME]; defined below, next to the globals it lives among

// The object allocated with `operator new(0x180)` and stored to +0x184. Its ctor is 0x004cce10 and it is
// reached only by raw offset here (+0x08 flags, +0x60 collision object, vtable slot 4).
// [TU-LOCAL INVENTED VIEW -- the ctor has no row and no oracle line.]
struct sPickupSpawn {
    // 0x004cce10. **RETURNS `this`, and that is BYTE EVIDENCE, not decoration**: InitialiseObject
    // stores the CTOR'S RETURN (`call 0x004cce10 / jmp / xor eax,eax / mov [ebx+0x184],eax`) and then
    // reads `[eax+8]` straight afterwards. Declaring it `void` made the source store `mem` instead,
    // which put the pointer in the wrong register and cost ~20 instructions of cascade (t290).
    // Second parameter RE-TYPED t294: the OG passes 0x005780e0, which the oracle names `myGenMobInit`
    // (an sInitGeneralMobile), not a `const char *` name. Byte-neutral -- it is an address push either
    // way -- but the old spelling asserted something false about the callee's signature.
    sPickupSpawn *Construct_4cce10(eObjType t, sMyGenMobInit *init);
    // **Slot4 IS A REAL VIRTUAL, and the bytes say so**: InitialiseObject reaches it as
    // `mov edx,[ecx] / call [edx+0x10]`, a vcall through vtbl+0x10 = index 4. Declaring it a plain
    // member emitted a DIRECT call and cost the match (t290). The four leading virtuals exist only to
    // put it at that index; none is defined, so no vftable is emitted for this view.
    virtual void v0();
    virtual void v1();
    virtual void v2();
    virtual void v3();
    virtual void Slot4();                                  // vtbl+0x10
};

// g_bonusOwner5544b4: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)

// *** myGenMobInit -- ORACLE-NAMED, and it replaces two WRONG declarations (t293 evidence, t294 fix). ***
// This file used to declare `extern char g_bonusPickupName[]; // 0x005780e0` and
// `extern sDirectoryName g_bonusPickupDir; // 0x0057814c` as if they were two unrelated globals. They
// are ONE object: LR2.MAP lists `myGenMobInit (object,local) found in Bonus Game Pickups.cpp`, and it
// is the file-scope sInitGeneralMobile that this class's constructor takes a POINTER to -- which t287
// pinned independently from the mangling `__ct__12cBonusPickupFP18sInitGeneralMobile`. The old
// declarations were wrong on the NAME, on the TYPE, and on the OBJECT BOUNDARY, and **none of the three
// was visible to the byte gate**: the only uses are an address push and a rep movsd destination, both
// masked relocs. A green golden validates CODEGEN, not naming.
//
// LAYOUT decoded from the initializer at 0x00495ba0 and its rep movsd runs (count x4 == size):
//   +0x00  52 B   int, then TWO String24s          (4 + 24 + 24 = 52 EXACTLY; two 6-dword runs)
//   +0x34  56 B   a 40-byte sub-object + four 1.0f (10-dword copy then four stores)
//   +0x6c  128 B  sDirectoryName                   (0x20 dwords = 0x80)
//   +0xec  4 B    flags                            (0x005781cc)
//   total  240 B = 0xf0, spanning 0x005780e0..0x005781cf
// The two inner types are still UNNAMED, which is why the initializer itself is not reconstructed yet
// (it stays IDENTIFIED at 0x00495ba0). Only the pieces this TU actually touches are modelled here --
// a partial view is honest; inventing the middle would not be.
struct sMyGenMobInit { char raw[0xf0]; };        // opaque: only its ADDRESS is used in this TU

// DEFINED HERE as its single LR2.MAP owner: `myGenMobInit (object,local) found in
// Bonus Game Pickups.cpp`, PS2 .bss 0xf0 bytes -- zero-initialised. This TU is the only user.
sMyGenMobInit myGenMobInit;                     // 0x005780e0  (LR2.MAP .bss, 0xf0 bytes)
extern sMyGenMobInit myGenMobInit;               // 0x005780e0  [ORACLE NAME]

// *** THE +0x6c MEMBER IS DECLARED SEPARATELY ON PURPOSE, AND IT COSTS NOTHING TO SAY WHY. ***
// `myGenMobInit.dirName = dir;` is the semantically correct spelling and it MEASURES WORSE: VC6 emits
// `mov edi,0x6c` + a DIR32 relocation to myGenMobInit, where the linked exe carries the RESOLVED VA
// 0x0057814c. The matcher masks operands >= the image base, so the OG side reads `#` and ours reads
// `108` -- one bogus divergence, 100.0% -> 99.0%. That is the documented STRICT-reloc-render class,
// which is EXEMPTABLE but not free: an allowlist entry permanently weakens the check on a 0x150
// function. **Trading a DIRECTLY-VERIFIED row for an EXEMPTED one to gain a cosmetic spelling is the
// same bad bargain as trading a byte-match for a near-match**, so the object model lives in this
// comment and in the ledger, and the code keeps the form the gate can actually check.
// ARITHMETIC CONFIRMED: 0x005780e0 + 0x6c == 0x0057814c.
extern sDirectoryName myGenMobInit_dirName;      // 0x0057814c == myGenMobInit + 0x6c


// cBonusPickup::InitialiseObject()  (OG 0x00495d30, 0x150 bytes) -- when the 0x800000 object flag is
// CLEAR, publish the pickup's directory name into a global, allocate and construct the spawn object,
// flag it, and place it from this+0x58's reported position raised by 0.5. Then, unconditionally, disable
// the spawn's collisions, clear the four state fields, run the cGeneralMobile base, and cache the
// terrain's Pmin/Pmax into +0x1ac/+0x1b8.
//
// SIZE 0x150 CONFIRMED 16v (bare `c3` at 0x00495e7f, `add esp,0x8c` balancing the head). The `jnz` at
// 0x00495d46 targets 0x00495de8, so the GATE covers only the first block.
//
// sDirectoryName is 0x80 bytes, which is exactly the `mov ecx,32; rep movsd` count -- the struct size
// confirms the copy rather than being assumed.
void cBonusPickup::InitialiseObject()
{
    if ((m_objControl & 0x800000) == 0) {
        sDirectoryName dir(gTheGameManager.m_bonusGameMgr->modelPath);
        myGenMobInit_dirName = dir;      // == myGenMobInit + 0x6c; see the declaration for why

        // The standard MSVC `new` shape: call operator new, null-test, construct, and store the
        // CONSTRUCTOR'S RETURN VALUE -- `jmp` past an `xor eax,eax` merge into one
        // `mov [ebx+0x184],eax`. Storing `mem` instead would keep the pointer in the wrong register.
        void *mem = operator new(0x180);
        void *made;
        if (mem != 0)
            // The second argument is `&myGenMobInit`, NOT a name string: the OG pushes 0x005780e0,
            // the object's base. It was spelled `g_bonusPickupName` here for months (t293).
            made = ((sPickupSpawn *)mem)->Construct_4cce10(eObjType(8), &myGenMobInit);
        else
            made = 0;
        m_spawn = (cGeneralMobile *)made;

        m_spawn->m_objControl = m_spawn->m_objControl | 0x400000;

        // The node is spelled INLINE at both call sites, not held in a local: the OG re-establishes
        // `mov ecx,esi` AND re-reads the vtable `mov edx,[esi]` before each of the two vcalls.
        Vector v = *GetPosition();     // THREE INTEGER MOVS in the OG -- a struct copy, not component-wise
        v.y = v.y + 0.5f;
        SetPosition(v);
    }

    m_spawn->objSlot4();   // cObject slot 4 = InitialiseObject
    cCollisionSystem::DisableCollisions(m_spawn->m_collObj);

    m_stateTimer = 0;
    collectTimer = 0;
    m_bobPhase = 0;
    state = 0;

    ((cGeneralMobile *)this)->InitialiseObject();

    cTerrain2 *ter = (cTerrain2 *)gpRaceData->m_terrain;   // the cLegoTerrain registers itself there
    // Both returns go through ONE reused sret temp, as the OG does (`lea eax,[esp+0x10]; push eax`).
    m_terrainMin = ter->GetPmin();
    m_terrainMax = ter->GetPmax();
}

// ---------------------------------------------------------------------------------------------------
// cBonusPickup::StateActive(float)  (OG 0x00495ef0, 0xfa; PS2 StateActive @0x00312cc0) -- the per-frame
// behaviour of a pickup lying in the world waiting to be picked up: run the collect window down, advance
// two independent wrap-around phases, and bob the spawn object on the second of them.
//
// SIZE 0xfa VERIFIED FROM THE BYTES: `ret 4` (c2 04 00) ends at 0x00495fe9, 0x00495fea..0x00495fef is
// `90` padding, next function (StateInAir) at 0x00495ff0. The `ret 4` also confirms the single float
// argument, matching the vtable-slot-6 dispatcher UpdateObject above that calls it.
//
// THE TWIN IS cWeaponPickup::UpdateFloatingBrick (src/weapons/WeaponPickups.cpp, 92.5%): same bob shape --
// phase += dt, sin(phase * rate) * 0.2f added to a position's y, then pushed into the spawn sub-object
// through ITS +0x58 node, slot 8. Everything below that is shared with that twin was taken from it
// rather than re-derived: `dt + member` (not `member + dt`) for the phase sums, `sin(...) * k + pos.y`
// for the bob, and a whole-Vector copy (THREE INTEGER MOVS in the OG) rather than component-wise.
//
// THE SINE ARGUMENT IS SELF-CONFIRMING. 0x005781f0 is a file-scope float with exactly two references in
// the whole binary: a dynamic initializer at 0x00495ac0 that computes `1.0f / 0.75f` (fld [0x0052f2d0]
// = 1.0f; fdiv [0x00534480] = 0.75f; fstp), and the read here. 0.75f is the SAME constant the +0x18c
// phase wraps against three lines earlier, so the argument is 2 * PI * phase / period -- exactly one
// sine cycle per wrap. That agreement is what makes the reconstruction of this expression evidence
// rather than a plausible arrangement of three constants.
//
// CONSTANTS READ FROM .rdata this tick: 0x00534470 = 3.14159274f (PI), 0x00534480 = 0.75f,
// 0x00534484 = 0.2f -- all three in this TU's own pool immediately before its vtable at 0x00534490;
// 0x0052fae0 = 0.05f is the shared pool object already named g_pt05_52fae0 elsewhere.
//
// *** NEW LEVER, MEASURED HERE -- fcom/fst ORDER TELLS A LITERAL FROM A NAMED extern const. ***
// The OG's two wrap blocks are the SAME source shape yet emit in different orders:
//     +0x188 block:  fadd ; fcom K ; fst member      (compare hoisted ABOVE the store)
//     +0x18c block:  fadd ; fst member ; fcom K      (compare PINNED BELOW the store)
// Written with literals both blocks come out compare-first and the body parks at 98.5% with the ONE
// fcom misplaced. Writing the +0x18c constant as a NAMED `extern const float` -- a memory operand whose
// value VC6 cannot see -- pins its load after the store to the member and the body goes BYTE-IDENTICAL.
// So the ordering is not scheduler noise: it is a readable signal that one constant was a literal in the
// source and the other was a named object. `extern float` (non-const) scores identically, but const is
// the model kept, because 0x00534480 lives in .rdata (read-only) and because it is what explains the
// dynamic initializer: `1.0f / 0.75f` written with two literals folds at compile time, whereas
// `1.0f / g_bpBobPeriod` against a declared-elsewhere const cannot -- which is exactly why 0x00495ac0
// exists as a RUNTIME divide at all. The literal/named split is corroborated a third way: the compare
// constants are pool-shared 0.05f versus TU-local 0.75f.
//
// `collectTimer = 0.0f` is the counter-example that keeps the lever honest -- the OG stores it with
// `mov dword ptr [esi+0x190],0`, the fold only a LITERAL produces, so that one is written as a literal.
//
// `fadd st0,st0` is VC6's fold of `* 2.0f`; `fsin` is the /Oi intrinsic, one instruction with no
// argument reduction, exactly as in the byte-matched cSea/cTriggerManager/cWeaponStealth bodies.
//
// THE `rate` LOCAL IS LOAD-BEARING, worth 92.4% -> 98.5%. VC6 canonicalises a flat three-term product:
// `PI * g * phase` and `PI * phase * g` BOTH emit `fld PI ; fmul [esi+0x18c] ; fmul [g]`, putting the
// reg-based operand second no matter how the source is spelled, so the OG's `fld PI ; fmul [g] ; fmul
// [esi+0x18c]` is NOT reachable from any one-expression form. Splitting the constant-times-global pair
// into its own local reproduces it exactly. Likewise `ang + ang`, not `* 2.0f`: VC6 reassociates the
// flat product and folds PI * 2.0f into a single pooled constant, losing the OG's `fadd st0,st0`.
extern "C" double sin(double);
#pragma intrinsic(sin)

// 0x005781f0 = 1.0f / 0.75f, produced by the dynamic initializer at 0x00495ac0 (thunk 0x00495ab0) and
// read only here -- two references in the entire binary. [LOCAL NAMES -- no oracle symbols; the two
// initializers at 0x00495ac0/0x00495af0 are not reconstructed yet.]
// DEFINED here, not declared. The oracle carries `__sinit_Bonus Game Pickups.cpp`, so this TU really
// does have dynamic initializers, and 0x00495ac0 is the first of them: `fld [1.0f]; fdiv [0x00534480];
// fstp [0x005781f0]`. A `const float` object is what makes that a RUNTIME divide -- between two
// literals VC6 would fold it and no initializer would exist. The declaration order below is the
// initializer order in .text (bob 0x00495ac0 before air 0x00495af0).
const float g_bpBobPeriod = 0.75f;                    // 0x00534480
float g_bpInvBobPeriod = 1.0f / g_bpBobPeriod;        // 0x005781f0, dynamic init 0x00495ac0
// CORRECTED 03.12.2026 by reloc_target_check: the OG's `rate` is `fld [0x00534470] (PI); fmul
// [0x005781f0]`. The old `3.141593f * g_bpInvBobPeriod` was byte-identical under the masked relocs but put
// the operands SWAPPED (fld inv; fmul PI). A literal always goes second in VC6, so the PI loaded FIRST is a
// named object (this TU's pool copy), and VC6 emits `a * b` as `fld b; fmul a` here -- hence the order.
extern const float g_pi_534470;   // 0x00534470 (= 3.14159274f, this TU's .rdata)

void cBonusPickup::StateActive(float dt)
{
    if (collectTimer > g_zero52f2f0) {
        collectTimer = collectTimer - dt;
        if (collectTimer < g_zero52f2f0) {
            collectTimer = 0.0f;
            SetState(1, 0, 0);
        }
    }

    m_stateTimer = dt + m_stateTimer;
    if (m_stateTimer > 0.05f)
        m_stateTimer = m_stateTimer - 0.05f;

    m_bobPhase = dt + m_bobPhase;
    if (m_bobPhase > g_bpBobPeriod)
        m_bobPhase = m_bobPhase - g_bpBobPeriod;

    Vector pos = m_pos;
    float rate = g_bpInvBobPeriod * g_pi_534470;
    float ang = rate * m_bobPhase;
    pos.y = (float)sin(ang + ang) * 0.2f + pos.y;
    m_spawn->SetPosition(pos);
}

// ---------------------------------------------------------------------------------------------------
// cBonusPickup::StateInAir(float)  (OG 0x00495ff0, 0x126; PS2 StateInAir @0x00312e10) -- the sibling of
// StateActive above and the other half of UpdateObject's dispatch: state 3, the launched state that
// SetState(3) seeds with spawnPos/spawnVel. Fly the pickup along a lobbed arc for one air-time, then
// land it: drop back to state 0 and burst hot fragments where it hit.
//
// SIZE 0x126 VERIFIED FROM THE BYTES: two epilogues, and the later `c2 04 00` ends at 0x00496115 with
// `90` padding 0x00496116..0x0049611f before the folded getter at 0x00496120. `ret 4` on both arms
// confirms the single float argument.
//
// THE PROGRESS VARIABLE IS SELF-CONFIRMING, THE SAME WAY StateActive's BOB RATE WAS. 0x005780d0 has
// exactly two references in the binary: the dynamic initializer at 0x00495af0 computing
// `1.0f / [0x00534488]`, and the read here. 0x00534488 is the SAME constant this body compares the
// air timer against, so `t = timer * g_bpInvAirTime` is the timer NORMALISED to 0..1 over the air time
// -- which is exactly what makes `sin(t * PI)` a half-sine, i.e. a lob that starts and ends at zero
// height. Reading the constants alone would not have shown that; the shared object does.
//
// THE t283 LEVER PREDICTED THIS BODY'S FIRST BLOCK. The OG emits `fadd ; fst member ; fcom K` -- store
// BEFORE compare -- which is the signature of a NAMED `extern const float`, not a literal, so the air
// time is written as `g_bpAirTime` and not as `1.0f`. (StateActive's 0.05f block, a literal, emits
// compare-first.) Second independent confirmation: `1.0f / 1.0f` between two literals would fold at
// compile time and the dynamic initializer at 0x00495af0 would not exist at all.
//
// ARGUMENT ORDER IS THE IDENTIFICATION. The landed arm's pushes are, right-to-left, 1.0f / a 4-byte
// in-place-constructed temp / 0x50 / 3.0f / 0.75f / a Vector* -- exactly
// `InitiateHotFragments(const Vector &, float, float, int, cExplBGRA, float)`, whose PC address
// 0x00473fb0 is already byte-DONE in src/explosion. The `push ecx` before `mov ecx,esp` is VC6
// reserving the outgoing 4-byte cExplBGRA slot and constructing into it through 0x00474280 -- the very
// idiom include/Explosion.h documents as the reason cExplBGRA exists. The sibling call site in
// ExplosionManager.cpp:309 spells the same colour `cExplBGRA(0xffff00)`.
#include "GameControl.h"   // cGameManager + gTheGameManager @0x005543f8 (OBJECT, not a pointer)

// *** WHY include/Explosion.h IS **NOT** INCLUDED HERE, AND WHY THE COLOUR IS A TU-LOCAL VIEW. ***
// The OG reserves the outgoing 4-byte colour slot and constructs into it (`push ecx; mov ecx,esp;
// push 0xffff00; call 0x00474280`). Our toolchain only emits that for a class it considers
// non-trivially-copyable, which one DECLARED-ONLY COPY CONSTRUCTOR is enough to make it. But that
// property is NOT free where the class also has by-value CALLEE rows: adding it to the canonical
// cExplBGRA in include/Explosion.h dropped InitiateHotFragments 0x00473fb0 from byte-identical to
// 44.1% and broke InitiateBlastRing 0x00474010 the same way (MEASURED and REVERTED t284; the gate
// caught both, and there is a permanent warning at that declaration).
//
// **THE OG'S OWN CALLEE BYTES ARE THE TYPE-MODEL ORACLE: they are byte-exact under the
// TRIVIALLY-COPYABLE model, so the real class does NOT carry a user-declared copy constructor and
// whatever produces the OG's caller-side in-place construction is still UNIDENTIFIED.**
//
// This TU has no cExplBGRA callee rows, so the divergence is confined here with a uniquely-named
// local view -- the same "dup-ratchet escape" include/Explosion.h itself documents as the reason
// cExplBGRA exists apart from the canonical cBGRA in Overlay.h, taken one step further. Nothing in
// src/explosion is touched and no byte-DONE row is put at risk. The call reloc is masked, so the view
// costs nothing but this comment. **DO NOT "TIDY" THIS BACK INTO Explosion.h.**
struct sBPHotColour {
    unsigned char b, g, r, a;
    sBPHotColour(int packed);                  // 0x00474280 (the real cExplBGRA ctor)
    sBPHotColour(const sBPHotColour &src);     // declared-only -- this is what buys the in-place shape
};

// The landed arm reaches the explosion manager through two generic accessors that ICF-folded onto this
// .obj's own +0xa4/+0x64 getters (see the note above 0x00496120/0x00496130). Cast-only TU views: they
// add no symbol to the wide cGameManager spine, and both call relocs are masked either way.
// [TU-LOCAL INVENTED NAMES -- the fold makes the owning class unprovable, exactly as the getter note says.]
struct sBPExplMgr {
    // 0x00473fb0, the byte-DONE cExplosionManager::InitiateHotFragments. Same signature as the
    // canonical declaration in Explosion.h; only the colour type is the local view above.
    void InitiateHotFragments(const Vector &pos, float scale, float speed, int count,
                              sBPHotColour colour, float life);
};
struct sBPGameMgrOwner { void *GetOwnerA4(); };            // 0x00496120 -> [ecx+0xa4]
struct sBPExplOwner    { sBPExplMgr *GetExplMgr64(); };    // 0x00496130 -> [ecx+0x64]

// 0x00534488 = 1.0f, the air time; 0x005780d0 = 1.0f / it, from the dynamic initializer at 0x00495af0
// (thunk 0x00495ae0). [LOCAL NAMES -- no oracle symbols.]
const float g_bpAirTime = 1.0f;                  // 0x00534488
float g_bpInvAirTime = 1.0f / g_bpAirTime;       // 0x005780d0, dynamic init 0x00495af0

void cBonusPickup::StateInAir(float dt)
{
    m_stateTimer = dt + m_stateTimer;
    if (m_stateTimer > g_bpAirTime) {
        SetState(0, 0, 0);
        ((sBPExplOwner *)((sBPGameMgrOwner *)&gTheGameManager)->GetOwnerA4())->GetExplMgr64()
            ->InitiateHotFragments(
                *m_spawn->GetPosition(),
                0.75f, 3.0f, 0x50, sBPHotColour(0xffff00), 1.0f);
        return;
    }

    float t = m_stateTimer * g_bpInvAirTime;

    // BYTE-NEUTRAL, PROBED t291 -- splitting these into declarations plus separate ASSIGNMENT statements
    // measures identically (85.7%). The "a class assignment is opaque to copy-propagation" lever from
    // the cWeaponPickup twin does NOT apply here. Do not re-probe.
    Vector pos = spawnPos;
    Vector vel = spawnVel;

    vel.x = vel.x * t;
    vel.y = vel.y * t;
    vel.z = vel.z * t;

    float lift = (float)sin(t * 3.141593f) * 3.0f + vel.y;

    // Byte-neutral: `pos.x += vel.x` measures identically (probed t285). The explicit form matches the
    // rest of this TU.
    pos.x = pos.x + vel.x;
    pos.y = pos.y + lift;
    pos.z = pos.z + vel.z;

    m_spawn->SetPosition(pos);
}

// ---------------------------------------------------------------------------------------------------
// cBonusPickup::SetState(int, Vector *, Vector *)  (OG 0x00496250, 0x1c8; PS2
// SetState__12cBonusPickupFiP6VectorP6Vector) -- the state machine every other method in this file
// drives. Each arm moves the visibility flag on the pickup AND on its spawn sub-object, toggles the
// collision object, and state 3 additionally seeds the launch vectors.
//
// SIZE 0x1c8 MEASURED FROM THE BYTES: the second `ret 0xc` ends at 0x00496417, and 0x00496418 is DATA
// -- the five-entry JUMP TABLE, which is why the gap map showed a hole there. The table is NOT part of
// the function extent. `ret 0xc` confirms three dword arguments.
//
// **A REAL JUMP-TABLE SWITCH, and the table decides the case labels, not guesswork**:
//   0x00496418: 0x00496268, 0x004962c4, 0x00496268, 0x004962f6, 0x004963af
// so cases 0 and 2 SHARE an arm, and `cmp edi,4 / ja` sends everything above 4 to the bare tail.
//
// THE FLAG BLOCK IS THE 32e REDUNDANT CONSTRUCT, and the spellings are TRANSPLANTED from the
// byte-matched cWeaponPickup::SetStatus (src/weapons/WeaponPickups.cpp) rather than re-derived:
// the outer tests are opposite (`!= 8` to set, `!= 0` to clear) but **the inner re-test is `== 0` in
// BOTH forms**, so the dead `or 0x2000000` is always the "bit came out CLEAR" branch.
//
// ⚠ THE COLLISION OBJECT IS **NOT** HOISTED HERE. The OG re-loads [esi+0x60] inside each arm
// (0x00496298, 0x004962e8, 0x0049637a, 0x004963d9), which is what an inline expression produces; the
// weapon twin's note records the opposite tell -- a `mov ebp,[esi+0x60]` above the dispatch is what a
// local declared before the switch produces. Same family, opposite evidence, so read it per function.
//
// The 0x2 flag has NO inner re-test in either direction, and 0x00496403 stores 2.0f to the collect
// timer as a folded immediate (`c7 86 90 01 00 00 00 00 00 40`), the literal tell.
void cBonusPickup::SetState(int newState, Vector *origin, Vector *target)
{
    unsigned int *f = &m_objControl;

    switch (newState) {
    case 0:
    case 2: {
        if ((*f & 8) != 8) {
            *f = (*f & 0xfffffff7) | 8;
            if ((*f & 8) == 0)
                *f = *f | 0x2000000;
        }
        if ((*f & 2) != 2)
            *f = *f | 2;
        cCollisionSystem::DisableCollisions(m_collObj);
        unsigned int *sf = &m_spawn->m_objControl;
        if ((*sf & 8) != 8) {
            *sf = (*sf & 0xfffffff7) | 8;
            if ((*sf & 8) == 0)
                *sf = *sf | 0x2000000;
        }
        break;
    }

    case 1: {
        if ((*f & 8) != 0) {
            *f = *f & 0xfffffff7;
            if ((*f & 8) == 0)
                *f = *f | 0x2000000;
        }
        if ((*f & 2) != 0)
            *f = *f & 0xfffffffd;
        cCollisionSystem::EnableCollisions(m_collObj);
        unsigned int *sf = &m_spawn->m_objControl;
        if ((*sf & 8) != 0) {
            *sf = *sf & 0xfffffff7;
            if ((*sf & 8) == 0)
                *sf = *sf | 0x2000000;
        }
        break;
    }

    case 3: {
        spawnPos = *origin;
        spawnVel = *target;
        Vector *pos = &spawnPos;
        Vector *vel = &spawnVel;
        vel->x = vel->x - pos->x;
        vel->y = vel->y - pos->y;
        vel->z = vel->z - pos->z;
        if ((*f & 8) != 8) {
            *f = (*f & 0xfffffff7) | 8;
            if ((*f & 8) == 0)
                *f = *f | 0x2000000;
        }
        if ((*f & 2) != 2)
            *f = *f | 2;
        cCollisionSystem::DisableCollisions(m_collObj);
        unsigned int *sf = &m_spawn->m_objControl;
        if ((*sf & 8) != 0) {
            *sf = *sf & 0xfffffff7;
            if ((*sf & 8) == 0)
                *sf = *sf | 0x2000000;
        }
        break;
    }

    case 4: {
        if ((*f & 8) != 8) {
            *f = (*f & 0xfffffff7) | 8;
            if ((*f & 8) == 0)
                *f = *f | 0x2000000;
        }
        if ((*f & 2) != 0)
            *f = *f & 0xfffffffd;
        cCollisionSystem::EnableCollisions(m_collObj);
        unsigned int *sf = &m_spawn->m_objControl;
        if ((*sf & 8) != 0) {
            *sf = *sf & 0xfffffff7;
            if ((*sf & 8) == 0)
                *sf = *sf | 0x2000000;
        }
        collectTimer = 2.0f;
        break;
    }
    }

    state = newState;
}

// ---------------------------------------------------------------------------------------------------
#include "String24.h"
extern String24 LRMSG_HitABonusPickup;   // 0x00576f68 "HIT A BONUS PICKUP"

// cBonusPickup::PreventCollisionImpulse(cCollisionInfo*)
//   (OG 0x00496160, 0x49; PS2 PreventCollisionImpulse__12cBonusPickupFP14cCollisionInfo @0x00312FB0, 0x80)
//
// IDENTIFIED t319 by four agreeing signals: `ret 4` = ONE stack arg, matching the oracle signature; two
// explicit return arms (`mov eax,1` / `xor eax,eax`) so the return is int; the `-0x58` secondary-base
// adjustment that this class's MI layout implies; and it sits between Render 0x00496140 and UpdatePhysics
// 0x004961b0 exactly as LR2.MAP orders the PS2 bodies. PS2 0x80 -> PC 0x49 is ratio 0.57, this TU's band.
//
// SIZE 0x49 MEASURED FROM THE BYTES: the second `ret 4` ends at 0x004961a9, then 90-padding.
//
// Of the two colliding bodies take the owner that is NOT this pickup; only if that owner's physics body
// is mobile (cAtomPhysics slot 0 IsMobile on cObject::m_physics), send it HIT A BONUS PICKUP and refuse the
// impulse. `this` is the +0x58 subobject (slot-13 override), so the retail `-0x58`s are `this` as the pickup.
//
// ⚠⚠ **ORDER DIFFERS FROM THE CORKSCREW TWIN, WHICH NOTIFIES FIRST AND GATES SECOND.** This one gates
// first (the Icespikes order). Read off the operands -- `call [edx]` precedes `call [eax+0x3c]` -- not
// assumed from whichever sibling was nearest.
//
int cBonusPickup::PreventCollisionImpulse(cCollisionInfo *info)
{
    cObject *other = info->bodyA->m_owner;
    if (this == other)
        other = info->bodyB->m_owner;

    if (other->m_physics->IsMobile(0)) {
        other->ProcessMessage(LRMSG_HitABonusPickup, this);
        return 1;
    }
    return 0;
}
