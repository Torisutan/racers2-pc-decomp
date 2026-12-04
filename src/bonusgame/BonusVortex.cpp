// Bonus Vortex.cpp — cBonusVortex (the spiralling bonus-collect vortex effect object). PS2 __vt @0x003a0cd0;
// PC primary vtable 0x00530c00 (cGeneralStatic secondary base vtable 0x00530bb0 @ this+0x58). Backend base.
//
// Reconstructed structural leaves: GetObjectSize (slot 20), ShutDownObject (slot 7), the auto-emitted scalar
// deleting destructor ??_G (slot 0), and cRegisterBonusVortex::MakeGameObj. InitialiseObject/UpdateObject/
// Render are FP/particle floors; the ctor installs the multiple-inheritance +0x58 vtable and is left as a
// minimal vtable-emitter (documented floor).

#include "BonusVortex.h"
#include "StoryControl.h"   // g_storyMgr @0x00554484 -- IsBonusVortexActive 0x004112b0
#include "Random.h"         // cRandomWrapper::GetRandomWrapper 0x004b99b0 (stream a1 @+0x14)
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)

// --- TU-local .rdata/.data views used only by InitialiseObject -------------------------------------
// 0x00530b84 = 3.14159265f. It MUST be an extern float, not a literal: the OG does `FLD [0x00530b84]`
// then `FADD ST0,ST0` (a runtime DOUBLING), and VC6 would const-fold `3.14159f + 3.14159f` to 6.28318f
// if it were spelled as a literal. An extern cannot be folded, so the doubling survives.
extern float g_3pt14159274_530b84;              // 0x00530b84  = 3.14159265f
extern float g_1_530b98;             // 0x00530b98  = 1.0f  (COPIED from memory, not an immediate)

// The six palette globals selected by the story-manager result. Named by address: these are .data, and
// nothing in the oracle attests a name for them yet.
extern unsigned g_vcol56c310;         // 0x0056c310  case 0 -> colA
extern unsigned g_vcol56cb20;         // 0x0056cb20  case 0 -> colB
extern unsigned g_vcol56c33c;         // 0x0056c33c  case 1 -> colA
extern unsigned g_vcol56c344;         // 0x0056c344  case 1 -> colB
extern unsigned g_vcol56cb70;         // 0x0056cb70  default -> colA
extern unsigned g_vcol56c334;         // 0x0056c334  default -> colB

// The cAtomPhysics subobject at this+0x58 -- InitialiseObject calls its vtable SLOT 5 (offset 0x14) to
// get the spawn position. Modelled as a minimal local view so the call emits `MOV EAX,[reg]; CALL
// [EAX+0x14]` with ECX = this+0x58; the real base type lives in LegoBricks.h but exposes no such method.
struct cVortexAtomView {
    virtual void slot0(); virtual void slot1(); virtual void slot2();
    virtual void slot3(); virtual void slot4();
    virtual Vector *GetSpawnPos();    // slot 5 (vtable offset 0x14)
};

// cBonusVortex::cBonusVortex(sInitBonusVortex*)  (OG 0x004395b0; PS2 __ct__12cBonusVortex @0x361bc0) --
// NOT reconstructed for byte-match (the real ctor installs both vtables and primes the particle buffers),
// and DECLARED-ONLY now that cBonusVortex really derives from cGeneralStatic: the base has no ctor a
// derived mem-initializer could name, and the vtable + ??_G + the adjustor{88} thunk are emitted off the
// destructor definition below instead. MakeGameObj's `new cBonusVortex(...)` still emits a masked-reloc call.

// cBonusVortex::~cBonusVortex()  (OG: no distinct ??1 -- the ??_G at 0x004391c0 calls ~cGeneralStatic
// 0x004a3db0 directly) -- the body is EMPTY on purpose: MSVC derives the vtable, the scalar-deleting ??_G
// (slot 0, OG 0x004391c0) and the adjustor{88} thunk (OG 0x004bcd80) from this one definition.
// auto_inline(off) keeps it out-of-line so ??_G emits a real masked-reloc CALL.
#pragma auto_inline(off)
cBonusVortex::~cBonusVortex()
{
}
#pragma auto_inline(on)

// cBonusVortex::GetObjectSize()  (slot 20; OG 0x00439670; PS2 @0x362df0 `li v0,0x3170`) -- the object's size.
int cBonusVortex::GetObjectSize()
{
    return 0x3170;
}

// cBonusVortex::ShutDownObject()  (slot 7; OG 0x004399d0; PS2 cBonusVortex::ShutDownObject @0x362490) -- run
// the cGeneralStatic base teardown, then hand every loaded texture back to the renderer, high index first: the
// six handles at texA (+0x3158) then the sixteen at texB (+0x23f8). Renderer singleton *(cRenderer**)0x549dfc.
void cBonusVortex::objSlot7()   // = ShutDownObject (cObject vtable slot 7)
{
    ((cGeneralStatic *)this)->ShutDownObject();   // cGeneralStatic::ShutDownObject PC 0x004bcef0 / PS2 0x00303170
    int *p = &texA[5];
    int n = 6;
    do {
        gpRenderer->UnloadTexture(*p, 1);
        p--;
    } while (--n);
    p = &texB[15];
    n = 16;
    do {
        gpRenderer->UnloadTexture(*p, 1);
        p--;
    } while (--n);
}

// cRegisterBonusVortex::MakeGameObj(type, pInit)  (OG 0x00439580; PS2 @0x362e00) -- the factory hook: allocate
// and construct a cBonusVortex from the spawn descriptor (the ctor self-registers it), returning the object.
cBonusVortex *cRegisterBonusVortex::MakeGameObj(int type, void *pInit)
{
    (void)type;
    return new cBonusVortex((sInitBonusVortex *)pInit);
}

// cBonusVortex::UpdateObject(float)  (OG 0x00439a20, 0xe2; PS2 0x362510) -- vtable slot 6. Advance the
// vortex animation: three dt-scaled accumulators, a wrapping ring index, and a five-slot per-blade angle
// update. Early-out (returning 0) unless the active flag @+0xbc is set.
//
// SIZE 0xe2 CONFIRMED: `ret 4` at 0x00439aff, eight `90` bytes, next function at 0x00439b0a.
// **`ret 4` IS the argument count** -- one stack dword (dt), `this` in ECX.
//
// FRAME: a bare `push ecx` = ONE 4-byte local, and it is the `fild` conversion temp (the OG stores the
// integer to [esp] then `fild [esp]`). That is why `dt` is read as `[esp+8]`.
//
// x87 TRIAGE, read over the WHOLE body (15d's lesson): one value on ST0 through the accumulator chain;
// the `fcom`/`fst` pair keeps the running value live for the branch, and the else-arm's lone `fstp st0`
// is the catalogued discard. The loop holds TWO live slots (the +/-1 sign, then the `fild`ed index) and
// combines them with `fmul st1` -- **no FXCH and no FLD STn**, so this is within what tick 14q matched,
// unlike 0x00445560 which had three live slots and FLD STn three times.
//
// CONSTANTS (read from .rdata): 0x0052f408 = 0.5f, 0x00530c54 = 2.6f, 0x0052f794 = 60.0f,
// 0x0052f2d0 = 1.0f, 0x0052f2d4 = -1.0f. All reach their operand as a masked reloc, so they are written
// as literals.
//
// The `> 1.0f` test is `fcom 1.0f` + `test ah,0x41` with the jump TAKEN on not-greater -- the catalogued
// "process arm is `>`" idiom. The store to +0xd0 happens BEFORE the branch via a NON-POPPING `fst`.
int cBonusVortex::objSlot6(float dt)
{
    char *b = (char *)this;
    if (*(int *)(b + 0xbc) == 0)
        return 0;

    *(float *)(b + 0xdc) = (dt + dt) + *(float *)(b + 0xdc);   // `fadd st0,st0` = a DOUBLING, not *2.0f
    *(float *)(b + 0xd8) = dt * 0.5f + *(float *)(b + 0xd8);
    *(float *)(b + 0xe0) = dt * 2.6f + *(float *)(b + 0xe0);

    float t = dt * 60.0f + *(float *)(b + 0xd0);
    *(float *)(b + 0xd0) = t;
    if (t > 1.0f) {
        // MEASURED INERT: spelling this as a RE-READ (`*(int*)(b+0xd4) = *(int*)(b+0xd4) + 1;` and
        // re-reading again in the test) produced BYTE-IDENTICAL codegen -- VC6 CSEs the reload against
        // the value it just stored, so the named local and the re-read are the same program. The OG's
        // extra `mov eax,edx` is NOT a re-read signature here.
        *(float *)(b + 0xd0) = t - 1.0f;
        if (++*(int *)(b + 0xd4) >= 0x10)
            *(int *)(b + 0xd4) = 0;
    }

    int i = 4;
    float *p = (float *)(b + 0xf4);
    do {
        float s = (i & 1) != 0 ? 1.0f : -1.0f;
        int k = i + 3;
        i--;                       // DECREMENTED EARLY, before the FP work: that is why the OG needs an
        *p = (float)k * s * dt + *p;   // explicit `test eax,eax` at the bottom -- the pointer's
        p--;                       // `sub ecx,4` lands between the `dec` and the branch and eats flags.
    } while (i >= 0);
    return 0;
}

// cBonusVortex::InitialiseObject()  (OG 0x00439680, 0x342; PS2 0x361d20) -- vtable slot 4. Loads the two
// texture sets, runs the base init, picks a palette from the story manager, fills the two particle-record
// arrays, seeds the five blade angles from the RNG, and sets the active flag.
//
// SIZE 0x342 CONFIRMED: `ret` at 0x004399c1 (1 byte), fourteen `90` bytes, next function at 0x004399d0.
// **BARE `ret` = ZERO stack args**, `this` in ECX.
//
// LAYOUT PROVEN BY EXACT FIT (not inferred): the first record array starts at this+0xf8 and 80 records of
// 0x70 land on 0x23f8 -- EXACTLY where texB begins. The second starts at this+0x2438 and 30 records of 0x70
// land on 0x3158 -- EXACTLY where texA begins. Both arrays butt flush against the texture tables, which is
// what pins the record base at (cursor - 0x20) and the stride at 0x70. The OG addresses each record through
// a cursor held 0x20 into it, so the accesses below are written with the OG's own +/- displacements rather
// than rebased to the record start (the 14s offset-decomposition lever).
//
// CROSS-CHECKS AGAINST THE BYTE-MATCHED UpdateObject (0x00439a20, tick 15f): this initialises exactly the
// fields that one animates -- +0xd0/+0xd4/+0xd8/+0xdc/+0xe0 zeroed, the five blade angles at +0xe4..+0xf4
// seeded, and +0xbc set last. Independent confirmation that both maps are right.
//
// FRAME: `sub esp,0x90` = 144 bytes, accounted for EXACTLY -- nameA char[61] at EBP-0x90, nameB char[60] at
// EBP-0x50, then five dwords at -0x14..-0x4. 61 + 3 pad + 60 + 20 = 0x90. VC6 reuses those five slots for
// several different source locals across the body.
//
// x87 TRIAGE: the only FP is the tail loop, which holds two live ST slots (the doubled PI and the random)
// combined with `FMUL ST1` plus one `FSTP ST0` discard -- **no FXCH, no FLD STn**. Same shape as the
// byte-matched 0x00439a20.
void cBonusVortex::objSlot4()   // = InitialiseObject (cObject vtable slot 4)
{
    char *b = (char *)this;

    if ((*(unsigned *)(b + 8) & 0x800000) == 0) {
        // "test01.tga".."test16.tga" -> texB[16]. The digits sit at buffer offsets 0x35/0x36.
        char nameB[] = "game data\\common\\effects\\common\\textures\\tornado\\test01.tga";
        int *pb = texB;
        int n;
        for (n = 1; n - 1 < 16; n++) {
            nameB[0x35] = (char)(n / 10 + '0');
            nameB[0x36] = (char)(n % 10 + '0');
            *pb++ = gpRenderer->LoadTexture(nameB, 0, -1, 1, 1);
        }
        // "whisp01.tga".."whisp06.tga" -> texA[6]. One character longer, so the digits are at 0x36/0x37.
        char nameA[] = "game data\\common\\effects\\common\\textures\\tornado\\whisp01.tga";
        int *pa = texA;
        for (n = 1; n - 1 < 6; n++) {
            nameA[0x36] = (char)(n / 10 + '0');
            nameA[0x37] = (char)(n % 10 + '0');
            *pa++ = gpRenderer->LoadTexture(nameA, 0, -1, 1, 1);
        }
    }

    ((cGeneralStatic *)this)->InitialiseObject();   // 0x004a3de0

    int r = gTheGameManager.m_storyMgr->IsBonusVortexActive(this);  // 0x004112b0
    int flag = (r != -2);
    m_slotFlag = r;

    // `sub eax,<zero reg>` then `dec eax` + `jz` is the catalogued SWITCH descent, with the DEFAULT arm laid
    // out first as the fall-through.
    unsigned colA, colB;
    switch (r) {
    case 0:  colA = g_vcol56c310; colB = g_vcol56cb20; break;
    case 1:  colA = g_vcol56c33c; colB = g_vcol56c344; break;
    default: colA = g_vcol56cb70; colB = g_vcol56c334; break;
    }
    ((unsigned char *)&colA)[3] = 0;                // alpha cleared by a BYTE store, not an AND mask

    // 5 x 16 records of 0x70, walked flat from this+0xf8 (cursor 0x20 in). Each record carries a header
    // dword (=1), a texture handle, and FOUR 0x18-stride vertices whose (u,v) are (0,0) (1,0) (0,1) (1,1).
    char *p = b + 0x118;
    int outer = 5;
    do {
        int inner = 0x10;
        do {
            *(int *)(p - 0x1c) = 1;
            *(int *)(p - 0x14) = texB[0];
            *(unsigned *)(p - 0x04) = colA;
            *(float *)(p + 0x00) = 0.0f;
            *(float *)(p + 0x04) = 0.0f;
            *(unsigned *)(p + 0x14) = colA;
            *(float *)(p + 0x18) = 1.0f;
            *(float *)(p + 0x1c) = 0.0f;
            *(unsigned *)(p + 0x2c) = colA;
            *(float *)(p + 0x30) = 0.0f;
            *(float *)(p + 0x34) = 1.0f;
            *(unsigned *)(p + 0x44) = colA;
            *(float *)(p + 0x48) = 1.0f;
            *(float *)(p + 0x4c) = 1.0f;
            p += 0x70;
        } while (--inner);
    } while (--outer);

    // The fully-transparent end-cap colour: every component is (int)0.0f, built through a float->int
    // conversion (the OG really does `mov [slot],0; fld [slot]; fistp [slot2]`), then splatted a byte at a
    // time in the order a, b, g, r.
    float fz = 0.0f;
    int iz = (int)fz;
    unsigned char cv = (unsigned char)iz;
    unsigned colT;
    ((unsigned char *)&colT)[3] = cv;
    ((unsigned char *)&colT)[0] = cv;
    ((unsigned char *)&colT)[1] = cv;
    ((unsigned char *)&colT)[2] = cv;

    // 5 x 6 records of 0x70 from this+0x2438, this time with the texture indexed by the inner counter and
    // the first/last ring vertices faded to transparent.
    char *q = b + 0x2458;
    int outer2 = 5;
    do {
        char *e = q;
        int j = 0;
        do {
            *(int *)(e - 0x1c) = 2;
            *(int *)(e - 0x14) = texA[j];
            *(unsigned *)(e - 0x04) = colB;
            *(float *)(e + 0x00) = 0.0f;
            *(float *)(e + 0x04) = 0.0f;
            *(unsigned *)(e + 0x14) = colB;
            *(float *)(e + 0x18) = 1.0f;
            *(float *)(e + 0x1c) = 0.0f;
            *(unsigned *)(e + 0x2c) = colB;
            *(float *)(e + 0x30) = 0.0f;
            *(float *)(e + 0x34) = 1.0f;
            *(unsigned *)(e + 0x44) = colB;
            *(float *)(e + 0x48) = 1.0f;
            *(float *)(e + 0x4c) = 1.0f;
            if (j == 0) {
                *(unsigned *)(e + 0x2c) = colT;
                *(unsigned *)(e - 0x04) = colT;
            } else if (j == 5) {
                *(unsigned *)(e + 0x44) = colT;
                *(unsigned *)(e + 0x14) = colT;
            }
            j++;
            e += 0x70;
        } while (j < 6);
        q += 0x2a0;
    } while (--outer2);

    *(Vector *)(b + 0xc0) = *((cVortexAtomView *)(b + 0x58))->GetSpawnPos();
    *(float *)(b + 0xc4) -= 3.5f;

    *(float *)(b + 0xcc) = g_1_530b98;
    *(int *)(b + 0xd0) = 0;
    *(int *)(b + 0xd4) = 0;
    *(int *)(b + 0xd8) = 0;
    *(int *)(b + 0xdc) = 0;
    *(int *)(b + 0xe0) = 0;

    // Seed the five blade angles over [0, 2*PI) from RNG stream a1, inlining the LCG exactly as Random.h
    // documents: state = state*mult + inc, then (state & mask) | bias reinterpreted as a float in [1,2).
    float *bl = (float *)(b + 0xf4);
    int k = 5;
    do {
        unsigned *s = (unsigned *)((char *)cRandomWrapper::GetRandomWrapper() + 0x14);
        s[4] = s[4] * s[0] + s[1];
        unsigned bits = (s[4] & s[3]) | s[2];
        bl--;
        bl[1] = (*(float *)&bits - 1.0f) * (g_3pt14159274_530b84 + g_3pt14159274_530b84);
    } while (--k);

    SwitchVisOnOff(flag);                           // 0x00439b50
    if (flag)
        *(int *)(b + 0xbc) = 1;
    else
        *(int *)(b + 0xbc) = 0;
}

// cBonusVortex::SwitchVisOnOff(int)  (OG 0x00439b50, 0x77 bytes, ends 0x00439bc7 then NINE `90`;
// PS2 SwitchVisOnOff__12cBonusVortexFi @0x00362690, 0xD0) -- drive the object's three visibility bits
// (1, 3 and 2 of the flag word @+8) from one on/off argument.
//
// ⭐⭐⭐ **ORACLE-ATTESTED t322, RENAMED FROM THE INVENTED `FadeHelper`, AND THE FOLD IS NOW EXPLAINED.**
// The `ps2_name` was BLANK and the name was a guess. LR2.MAP carries **TWO** functions called
// `SwitchVisOnOff(int)` at the **SAME SIZE 0xD0** -- `SwitchVisOnOff__12cBonusVortexFi` (Bonus Vortex.cpp,
// PS2 0x00362690) and `SwitchVisOnOff__12cGoldenBrickFi` (Golden Brick.cpp, PS2 0x00352400) -- and only ONE
// PC body survives. Identical name, identical size, two classes: **that is WHY they folded.** So the old
// standing question ("is GoldenBrick.h mis-attributed, or is this a fold?") resolves as: a genuine ICF fold
// whose two oracle names are the SAME name. Both invented spellings are retired.
//
// FIVE AGREEING SIGNALS for the join: (1) POSITIONAL -- PS2 orders PreventCollisionImpulse, SwitchVisOnOff,
// Render, and PC orders 0x00439b10, THIS, 0x00439bd0. (2) CLOSED SET -- after discounting two `@88@` false
// positives it was the compiland's ONLY unrowed function, and this was its ONLY row with a blank ps2_name.
// (3) SIZE -- PS2 0xD0 to PC 0x77 is ratio 0.57, this family's band. (4) SIGNATURE -- `Fi` (one int, void,
// thiscall) matches the mangled `QAEXH@Z` exactly. (5) SEMANTIC -- the body switches visibility bits on and
// off, which is what the name says.
//
// ⚠ `references_to` 0x00439b50 returns FOUR call sites: 0x0043999b (this class's InitialiseObject) and
// three in the cGoldenBrick cluster (0x0043b7ce / 0x0043bc5d / 0x0043c14d) -- both classes calling their
// own method, as a fold implies. The address sits inside the contiguous /Gy- cBonusVortex cluster, which is
// why the ROW lives on this side; GoldenBrick.h keeps a declared-only alias under the same attested name.
//
// **THE ARGUMENT IS INVERTED ONCE, UP FRONT: `xor eax,eax` / `test edx,edx` / `setz al` = `on == 0`.** That
// one boolean is then compared against each extracted bit, which is why eax survives untouched across all
// three blocks.
//
// EACH BLOCK IS THE SAME "SET BIT N TO A BOOL" CONSTRUCT, written literally: extract (`shr`/`and 1`),
// compare against the bool, and only if they differ clear the bit and OR the shifted value back in. The
// MIDDLE block (bit 3) additionally carries 32e/32q's REDUNDANT RE-TEST -- `test dl,8` / store / `jnz` /
// `or edx,0x2000000` -- with the dead branch on "the bit came out CLEAR", exactly as 32q established.
//
// The flag word is RE-READ from +8 at the start of blocks two and three (`mov esi,[ecx+8]`), because the
// preceding block may have stored to it; keep the reads separate rather than caching the word.
void cBonusVortex::SwitchVisOnOff(int on)
{
    unsigned int *f = (unsigned int *)((char *)this + 8);
    unsigned int v = (on == 0);

    if (((*f >> 1) & 1) != v)
        *f = (*f & 0xfffffffd) | ((v & 1) << 1);

    if (((*f >> 3) & 1) != v) {
        *f = (*f & 0xfffffff7) | ((v & 1) << 3);
        if ((*f & 8) == 0)
            *f = *f | 0x2000000;
    }

    if (((*f >> 2) & 1) != v)
        *f = (*f & 0xfffffffb) | ((v & 1) << 2);
}

// cBonusVortex::PreventCollisionImpulse(cCollisionInfo*)  (OG 0x00439b10, 0x37;
// PS2 PreventCollisionImpulse__12cBonusVortexFP14cCollisionInfo, size 0x60)
// -- of the two parties in the collision record, pick the one that is NOT this vortex and tell it (slot 15)
// "HIT A BONUS VORTEX" together with this vortex's own object pointer. Always returns 1, i.e. the impulse is
// ALWAYS prevented: driving into the vortex triggers an event, it never pushes the car around.
//
// NAME PINNED THREE WAYS, none of them positional:
//  1. THE BODY IS A BYTE-FOR-BYTE CLONE of cWeaponPickup::PreventCollisionImpulse (0x00489860, 0x31). Our
//     0x37 is those same 0x31 bytes plus a 6-byte guard prefix (`cmp [ecx+0x64],1` / `jnz` to the tail) and
//     a different message global. cLegoCar's (0x00444d30, banked byte-identical, src/car/LegoCar.cpp:484) is
//     the same construct again with a member read in place of the guard.
//  2. THE MESSAGE GLOBAL NAMES THE CLASS. It pushes 0x00576f50, which src/car/LegoCar.cpp:1977 already
//     attests as LRMSG_HitABonusVortex "HIT A BONUS VORTEX". Each class's PreventCollisionImpulse pushes its
//     OWN tag -- cWeaponPickup's pushes LRMSG_HitAPickup @0x00577078.
//  3. IT SITS IN cBonusVortex's SECONDARY VTABLE at slot 13: 0x00530be4 is its only reference in the whole
//     image, and 0x00530be4 - 0x00530bb0 = 0x34. The secondary base 0x00530bb0 is not assumed -- the ctor at
//     0x004395b0 ends `c7 03 00 0c 53 00` (primary 0x00530c00 at +0) and `c7 43 58 b0 0b 53 00`
//     (secondary 0x00530bb0 at +0x58).
// LR2.MAP confirms Bonus Vortex.cpp owns both PreventCollisionImpulse(cCollisionInfo*) and its @88@ thunk,
// and `ret 4` = ONE stack arg, matching FP14cCollisionInfo.
//
// SIZE 0x37 RE-DERIVED: `ret 4` at 0x00439b44, then 9 bytes of 0x90 up to 0x00439b50 (SwitchVisOnOff, above).
//
// THE `-0x58` IS EXPLAINED (U-1, 30.11.2026): this overrides the cAtomPhysics slot-13 virtual, so `this`
// arrives as the +0x58 subobject; the compare and the pushed argument are `this` as the vortex object, and
// the guard `[ecx+0x64]` is m_fbc (+0xbc). info->bodyA/bodyB are the two colliding bodies (owner at +0x04).
#include "CollisionSystem.h"   // cCollisionInfo / cAtomPhysics::m_owner
#include "String24.h"
extern String24 LRMSG_HitABonusVortex;   // 0x00576f50 "HIT A BONUS VORTEX"

int cBonusVortex::PreventCollisionImpulse(cCollisionInfo *info)
{
    // The guard returns the SAME value as the main path, so both arms fold onto one `mov eax,1`.
    if (m_fbc != 1)
        return 1;

    cObject *other = info->bodyA->m_owner;
    if (this == other)
        other = info->bodyB->m_owner;

    other->ProcessMessage(LRMSG_HitABonusVortex, this);
    return 1;
}
