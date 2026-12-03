// Lego Car Bricks.cpp - cLegoCarBrick. PS2 twin Lego Car Bricks.cpp / cLegoCarBrick. Backend base.

#include "LegoCarBricks.h"
#include "Maths.h"   // Vector (override fields are Vectors)
#include "LegoRacer.h" // cLegoRacer::m_i60 (the racer physics group the bricks follow)
#include "LegoCar.h" // cLegoCar::racer (+0x1bc) -- the shield-check chain brick->m_manager->m_car->racer

// cLegoCarBrick::InitialiseObject()  (OG 0x0043f920, 0x48 bytes; PS2 0x002937e0, slot 4) -- run the
// cGeneralMobile base init, stamp the brick's state field, then hook this brick's render object (+0x48) into
// the game manager's shield animator. The exact mirror of ShutDownObject below, which unhooks it again
// through the same *(*(f18c+0x58)+0x1bc) chain -- the chain include/LegoCarBricks.h already documents.
//
// SIZE CONFIRMED: `ret` at 0x0043f967, 0x0043f968 onward is `90` padding, so 0x48 is exact.
//
// THE FLAG EDIT IS A MASK-AND-SET, AND THE PS2 TWIN GIVES THE HONEST MASK. PS2 emits
// `f = (f & 0xffe01fff) | 0x2000` -- clear the 8-bit field at bits 13..20, then set it to 1. The PC emits
// `and eax,0xffe03fff` instead, i.e. it does NOT bother clearing bit 13 because the following `or` sets it
// regardless (and VC6 renders that `or` as the byte-sized `or ah,0x20`). Both compute the same value, so
// the source is written with the PS2 mask and VC6 performs the narrowing itself. Writing 0xffe03fff in the
// source would be encoding a compiler artefact as intent.
//
// THE GUARD READS THE NEW VALUE, NOT THE FIELD. The OG computes the flags word in EAX, tests EAX, and only
// then stores it (`test eax,0x800000` / `mov [esi+8],eax` / `jnz`), so the tested value is the freshly
// computed one and there is no second load -- hence the local `f` rather than a re-read of +0x8. Bit 23
// survives the mask untouched, so this is a genuine "was it already set" guard. PS2 tests the same bit
// (byte +6 bit 7 of its +4 word = bit 23).
//
// BRANCH ARM: both `jnz` and `jne` leave for the epilogue, so both tests are the SKIP direction -- the body
// runs when bit 23 is CLEAR and CanHaveShield() returns exactly 1.
//
// PARKED at 77.3% skeleton / 100% control flow, 22 vs 22 instructions. Instructions 1-8 are IDENTICAL; the
// ENTIRE residual is how the three-load receiver chain is coloured:
//     OG    mov ecx,[esi+18ch] / mov edx,[ecx+58h] / mov ecx,[edx+1bch]   (fresh EDX intermediate)
//     ours  mov eax,[esi+18ch] / mov ecx,[eax+58h] / mov ecx,[ecx+1bch]   (ECX self-overwrite)
// plus the knock-on register for the +0x48 load it frees up. Same value computed either way.
//
// THIS IS NOT A SOURCE-SHAPE PROBLEM, and the proof is next door: ShutDownObject below runs the IDENTICAL
// chain and BYTE-MATCHES -- and its golden shows the OG emitting `mov eax,[esi+18ch] / mov ecx,[eax+58h] /
// mov ecx,[ecx+1bch]`, i.e. OUR colouring. So VC6's preference for this chain is stable and correct; it is
// the OG's InitialiseObject that colours it differently, for a reason the source does not express.
// Three source shapes were measured and all three fold to byte-identical output (single-use temporaries
// have nothing to permute): three named locals, one fully-chained expression, and a single `&&` condition.
// A five-backend sweep (base/sp5/rtm/pack/pack5) is flat at 77.3% -- not a backend artefact either.
// NOTE this is NOT the "extra callee-saved register" floor signature: instruction counts are equal and
// both use only ESI. UNTRIED HYPOTHESIS for a later pass: the OG source may reach +0x18c/+0x58/+0x1bc
// through inline accessors (e.g. GetOwner()->GetRacer()) rather than raw loads, which could change the
// evaluation order the allocator sees without changing which loads are emitted.
void cLegoCarBrick::InitialiseObject()
{
    ((cGeneralMobile *)this)->InitialiseObject();   // cGeneralMobile::InitialiseObject 0x004bced0
    unsigned int f = (this->cObject::m_objControl & 0xffe01fff) | 0x2000;
    this->cObject::m_objControl = f;
    if ((f & 0x800000) == 0) {
        sShieldCheck *chk = (sShieldCheck *)((cLegoCar *)m_manager->m_car)->racer;
        if (chk->IsActive() == 1)
            gTheGameManager.AddToShieldAnimator(this->cObject::m_renderObject, 0.0f);
    }
}

// cLegoCarBrick::ShutDownObject()  (OG 0x0043f970, 0x33; slot 7) -- if the shield animator is running, unhook
// this brick's render object (+0x48) from it, then run the cGeneralMobile base teardown.
void cLegoCarBrick::ShutDownObject()
{
    sShieldCheck *chk = (sShieldCheck *)((cLegoCar *)m_manager->m_car)->racer;
    if (chk->IsActive() == 1)
        gTheGameManager.RemoveFromShieldAnimator(this->cObject::m_renderObject);
    ((cGeneralMobile *)this)->ShutDownObject();   // cGeneralMobile::ShutDownObject PC 0x004bcef0 / PS2 0x00303760
}

// cLegoCarBrick::GetObjectSize()  (OG 0x0043f910; PS2 cLegoCarBrick::GetObjectSize) -- the object size.
int cLegoCarBrick::GetObjectSize()
{
    return 0x1c0;
}

// cLegoCarBrick::GetInitPosition() const  (OG 0x00440060, 7 bytes; PS2 0x00294080) -- return the stored
// init-position pointer at +0x190 (where the brick flies to during assembly).
const void *cLegoCarBrick::GetInitPosition() const
{
    return m_placement;
}

// The 16-byte table element GetInitOrientation hands out: a quaternion as {axis Vector, scalar w}. Modelled
// TU-LOCALLY and uniquely named -- the real `Quaternion` is still only forward-declared in the spine
// (include/Maths.h), and defining it there would touch every TU that includes Maths.h for the sake of one
// function. The declared-only destructor is DELIBERATE: it is what makes MSVC emit the function-local
// static's guard byte + `atexit` registration, which the OG has.
struct sBrickQuat {
    Vector v;
    float  w;
    sBrickQuat(const Vector &axis, float scalar) : v(axis), w(scalar) {}
    ~sBrickQuat();   // declared-only
};

// cLegoCarBrick::GetInitOrientation() const  (OG 0x00440070, 0x150 bytes; PS2 0x00294090) -- return the
// brick's initial orientation: one of the four 90-degree rotations about Y, selected by the index at
// (this->+0x190)->+0x10 and clamped to entry 0 when out of range. The table is a function-local static
// built on first call (guard byte @0x0056d240 bit 0, table @0x0056d2a8, stride 0x10).
// SIZE INVERSION vs the PS2 twin (337B here, 224B there) is expected and is NOT a wrong twin: MSVC builds
// the table at RUNTIME on first call, where GCC emits it as pre-initialised .data. Do not copy the PS2 body.
// Each entry's three-float axis is assigned as a VALUE (the OG builds it in scratch slots and copies it
// out), while the scalar w is a direct immediate store -- the Vector-value-assignment lever.
const void *cLegoCarBrick::GetInitOrientation() const
{
    static sBrickQuat orients[4] = {
        sBrickQuat(Vector(0.0f, 0.0f, 0.0f), 1.0f),           // identity
        sBrickQuat(Vector(0.0f, 0.70710677f, 0.0f), 0.70710677f),   // 90 deg about Y
        sBrickQuat(Vector(0.0f, 1.0f, 0.0f), 0.0f),           // 180 deg
        sBrickQuat(Vector(0.0f, 0.70710677f, 0.0f), -0.70710677f)   // 270 deg
    };

    int i = m_placement->m_orientation;
    if (i < 0 || i >= 4)
        return &orients[0];
    return &orients[i];
}

// cLegoCarBrick::ClearOverrides()  (OG 0x0043ffe0; PS2 0x00294060) -- clear the position-override Vector
// @+0x194, the flag @+0x1ac, and the orientation-override Vector @+0x1a0.
void cLegoCarBrick::ClearOverrides()
{
    // REIMPLEMENTED floor (~62.5% skeleton, CF 100%, 24/24 insns; behaviorally exact). The OG uses two
    // fresh Vector(0,0,0) temporaries with a destructive re-zero and mutates ecx (`add ecx,0x1a0`) for the
    // second store since `this` is dead; MSVC here preserves this via `lea` -- a Vector-assign reg-alloc /
    // scheduling floor, invariant across source shapes (single-temp is WORSE at 25.5%). No golden.
    *(Vector *)m_queuedPos = Vector(0, 0, 0);
    m_pendingMask = 0;
    *(Vector *)m_queuedVel = Vector(0, 0, 0);
}

// cLegoCarBrick::~cLegoCarBrick()  --  **NO OG ADDRESS. This models no retail function.**
// Corrected 2026-08-06. The addresses this comment used to claim were all wrong:
//   * 0x00440980 is `cGeneralMobileFadable::~cGeneralMobileFadable` (it restores 0x005308d0 / 0x00530880,
//     which are cGeneralMobileFadable's vtables; re-homed to src/genmobile/GenMobile.cpp).
//   * 0x00445bc0 is `@88@__dt__8cLegoCarFv` (slot 18 of 0x005315b4, stored by cLegoCar::cLegoCar).
// **cLegoCarBrick does not override the destructor on PC at all**: slot 18 of its own secondary vtable
// (0x005314bc) holds cGeneralMobileFadable's inherited thunk 0x00493440. cLegoCarBrick's vtables are
// 0x0053150c / 0x005314bc, proven independently -- slot 20 of 0x0053150c holds 0x0043f910 =
// cLegoCarBrick::GetObjectSize (`mov eax,0x1c0; ret`), a byte-matched leaf recorded as unique and unfolded.
// THIS DEFINITION IS STILL REQUIRED: it is what makes MSVC emit cLegoCarBrick's vtable, and therefore its
// slot-11/12 `@88@` thunks 0x004405f0 / 0x00440600, both of which ARE byte-matched and banked.
// Do not delete it, and do not re-attach an OG address to it.
#pragma auto_inline(off)
cLegoCarBrick::~cLegoCarBrick()
{
}
#pragma auto_inline(on)


// cCarBrickManager::UpdateObject(float)  (OG 0x0043f430, 0x6a bytes; PS2 0x00293020) -- per-frame: for every
// brick currently attaching (bit1), tick its timer down by dt; when it expires, mark it attached (clear bit1,
// set bit0) and play the car's attach-brick sound. Always returns 1.
int cCarBrickManager::UpdateObject(float dt)
{
    int count = m_brickCount;
    cLegoCarBrick **pb = m_bricks;
    if (count > 0) {
        int i = count;
        do {
            cLegoCarBrick *b = *pb;
            if (b->m_state & 2) {
                float t = b->m_timer - dt;
                b->m_timer = t;
                if (t < 0.0f) {
                    b->m_state = b->m_state & ~2u | 1;
                    m_car->PlayAttatchBrickSound();
                }
            }
            ++pb;
            --i;
        } while (i != 0);
    }
    return 1;
}

// cCarBrickManager::DetatchAllBricks(float)  (OG 0x0043f4a0, 0x38 bytes; PS2 0x002930e0) -- detach every brick
// that is neither attaching (bit2) nor already detaching (bit3).
void cCarBrickManager::DetatchAllBricks(float dt)
{
    int i = 0;
    if (m_brickCount > 0) {
        do {
            if ((m_bricks[i]->m_state & 0xc) == 0)
                DetatchBrickFromCar(i, dt);
            ++i;
        } while (i < m_brickCount);
    }
}

// cCarBrickManager::DetatchNextBrick(float)  (OG 0x0043f4e0, 0x3d bytes; PS2 0x00293180) -- detach the first
// attached brick (bit0) and stop; returns 1 if one was found, 0 otherwise.
int cCarBrickManager::DetatchNextBrick(float dt)
{
    int i = 0;
    if (m_brickCount > 0) {
        cLegoCarBrick **pb = m_bricks;
        do {
            if ((*pb)->m_state & 1) {
                DetatchBrickFromCar(i, dt);
                return 1;
            }
            ++i;
            ++pb;
        } while (i < m_brickCount);
    }
    return 0;
}

// cCarBrickManager::AttatchNextBrick(float)  (OG 0x0043f520, 0x3d bytes; PS2 0x002931e0) -- scanning from the
// end, attach the last brick flagged bit2 and stop; returns 1 if one was found, 0 otherwise.
//
// REIMPLEMENTED near-match floor (95.8% skel / 100% CF, pack; behaviorally exact). The OG keeps the 1-based
// counter `i` live and computes `i-1` lazily TWICE (once in the not-found path as the counter decrement, once
// in the found path as the call index); MSVC here hoists the shared `dec eax` to the loop top and reuses it
// for both, so the two independent decrements (`dec eax` counter, `sub edx,4` pointer) end up scheduled in the
// opposite order from the OG. Its forward mirror DetatchNextBrick matches at 100% because it calls with `i`
// directly (no i-1 to merge). Invariant across body/condition/comma source shapes. No golden.
int cCarBrickManager::AttatchNextBrick(float dt)
{
    int i = m_brickCount;
    if (i > 0) {
        cLegoCarBrick **pb = &m_bricks[i - 1];
        do {
            if ((*pb)->m_state & 4) {
                AttatchBrickToCar(i - 1, dt);
                return 1;
            }
            --pb;
        } while (--i > 0);
    }
    return 0;
}

#include "GenMobile.h"   // cGeneralMobile::UpdatePhysics (0x004bcf10) -- the base leg

// cLegoCarBrick::UpdatePhysics()  (OG 0x004401e0, 0xcb; PS2 UpdatePhysics__13cLegoCarBrickFv
// 0x294170) -- body-confirmed. Does nothing unless the brick is physically active (bit 2 of the byte
// at +0x1b0). When a pending-update mask is set at +0x1ac, bit 0 latches the queued position
// (+0x194..+0x19c -> +0x154..+0x15c) and bit 1 latches the queued velocity (+0x1a0..+0x1a8 ->
// +0x118..+0x120) while ALSO storing it scaled by the mass at +0x178 into +0x100..+0x108; the mask
// is then cleared. Finally the cGeneralMobile base physics runs.
// NOTE the OG tests three DIFFERENT WIDTHS on two fields: +0x1b0 & 4 as a BYTE, +0x1ac != 0 and
// +0x1ac & 1 as a DWORD, +0x1ac & 2 as a BYTE. Transcribed literally -- widening any of them changes
// the encoding.
int cLegoCarBrick::UpdatePhysics()
{
    unsigned char active = *(unsigned char *)&m_state;   // the OG tests the BYTE
    if ((active & 4) == 0)
        return 0;
    unsigned int mask = m_pendingMask;
    if (mask != 0) {
        if ((mask & 1) != 0)
            m_accumFC = *(const Vector *)m_queuedPos;   // +0x154 = cMobilePhysics +0xfc
        if ((*(unsigned char *)&m_pendingMask & 2) != 0) {
            Vector v = *(const Vector *)m_queuedVel;
            m_vel = v;
            float m = m_mass;
            m_linMomentum.x = v.x * m;
            m_linMomentum.y = v.y * m;
            m_linMomentum.z = v.z * m;
        }
        m_pendingMask = 0;
    }
    ((cGeneralMobile *)this)->UpdatePhysics();
    return 0;
}


#include "Random.h"          // cRandomWrapper -- the LCG is INLINED here, not called
#include "PoolConstants.h"   // g_8000_5314b8 and friends
#include "CollisionSystem.h" // cCollisionSystem::EnableCollisions

// 0x0043eae0 -- PC-ONLY FACTORING. The PS2 twin writes this inline: push the brick into the 16-slot
// gDetachedBricksManager ring, flagging whatever it evicts with bit 4 so the evicted brick can clean itself
// up. On PC it is a separate call, so the oracle has NO name for it. TODO: local name, not attested.
extern "C" void PushDetachedBrick_43eae0(void *brick);   // 0x0043eae0

// cCarBrickManager::DetatchBrickFromCar(int, float)  (OG 0x0043f560, 0x1af bytes; PS2
// DetatchBrickFromCar__16cCarBrickManagerFif @0x293240) -- body-confirmed against the twin.
//
// Blow one brick off the car: play the sound, clear its attach bit and set the detaching bit, re-enable its
// collision, push its render layer two above the car's, then fling it with a random impulse and hand it to
// the detached-brick ring.
//
// **The impulse is deliberately asymmetric**: X and Z are centred (draw - 0.5) so bricks scatter sideways,
// but Y is NOT -- the raw [0,1) draw means every brick always flies UP.
//
// The RNG is the shared cRandomWrapper's FIRST full stream, INLINED three times rather than called (the
// house idiom -- see Random.h; the mantissa trick lands in [1,2), hence the - 1.0f). The `dt` parameter is
// unused and the OG reuses its slot as float scratch.
void cCarBrickManager::DetatchBrickFromCar(int idx, float dt)
{
    ((cLegoCar *)m_car)->PlayDetatchBrickSound();

    cLegoCarBrick *b = m_bricks[idx];
    b->_unk1b4 = 0;
    b->m_state = b->m_state & 0xfffffffe | 4;
    cCollisionSystem::EnableCollisions(b->m_collObj);
    b->m_physGroup = ((cLegoRacer *)((cLegoCar *)m_car)->racer)->m_i60 + 2;

    cRandomWrapper *r = cRandomWrapper::GetRandomWrapper();
    float x = g_zero52f2f0;
    if (((unsigned int *)r)[0x12] != 0) {
        unsigned int *c = (unsigned int *)r;
        unsigned int s = c[4] * c[0] + c[1];
        c[4] = s;
        union { unsigned int u; float f; } bits;
        bits.u = (c[3] & s) | c[2];
        x = bits.f - g_one52f2d0;
    }
    x = x - g_half52f408;

    r = cRandomWrapper::GetRandomWrapper();
    // NB the middle draw tests the guard the OTHER WAY UP in the OG (== 0 with the zero in the THEN arm),
    // unlike the two either side of it. Normalising it to match them costs control-flow.
    float y;
    if (((unsigned int *)r)[0x12] == 0) {
        y = 0.0f;
    } else {
        unsigned int *c = (unsigned int *)r;
        unsigned int s = c[4] * c[0] + c[1];
        c[4] = s;
        union { unsigned int u; float f; } bits;
        bits.u = (c[3] & s) | c[2];
        y = bits.f - g_one52f2d0;
    }

    r = cRandomWrapper::GetRandomWrapper();
    float z = g_zero52f2f0;
    if (((unsigned int *)r)[0x12] != 0) {
        unsigned int *c = (unsigned int *)r;
        unsigned int s = c[4] * c[0] + c[1];
        c[4] = s;
        union { unsigned int u; float f; } bits;
        bits.u = (c[3] & s) | c[2];
        z = bits.f - g_one52f2d0;
    }

    cLegoCar *car = (cLegoCar *)m_car;
    z = z - g_half52f408;
    x = x * g_8000_5314b8;
    y = y * g_8000_5314b8;
    b->m_queuedVel[0] = car->m_vel.x;
    b->m_queuedVel[1] = car->m_vel.y;
    b->m_queuedVel[2] = car->m_vel.z;
    z = z * g_8000_5314b8;
    b->m_queuedPos[0] = x;
    b->m_queuedPos[1] = y;
    b->m_queuedPos[2] = z;
    b->m_pendingMask = b->m_pendingMask | 3;

    car->shellManager->DetachBrick(idx);
    PushDetachedBrick_43eae0(b);
    m_brickCount = m_brickCount - 1;
}

// 0x0043eb10 -- the counterpart of PushDetachedBrick_43eae0 above: take `brick` back OUT of the 16-slot
// detached-brick ring. __thiscall on a STATIC object at 0x0056d100 (`mov ecx,0x56d100`, an immediate, so the
// object itself and not a pointer load), which is the ring PushDetachedBrick pushes into. The two live 0x30
// apart. PS2 writes both inline, so the oracle has NO name for either. TODO: local name, not attested.
// [ADDRESS-NAMED, no row.]
struct sDetachedBrickRing {
    void RemoveBrick_43eb10(void *brick);   // 0x0043eb10
};
extern sDetachedBrickRing g_detachedBricks56d100;   // 0x0056d100

// cCarBrickManager::AttatchBrickToCar(int, float)  (OG 0x0043f710, 0x15a; PS2
// AttatchBrickToCar__16cCarBrickManagerFif @0x00293500, 0x20c) -- the exact inverse of
// DetatchBrickFromCar above: pull the brick back out of the detached ring, kill its independent collision,
// put its render layer back level with the car's, clear the three "I am loose" flag bits, and either snap
// it home immediately (dt == 0) or queue an animated re-attach over dt seconds.
//
// THE HEADER HAD ALREADY ANCHORED IT: include/LegoCarBricks.h carried
// `void AttatchBrickToCar(int idx, float dt); // 0x0043f710 (PS2 0x00293500; declared-only)`, and its only
// caller AttatchNextBrick was already written against that prototype. No header change needed.
//
// SIZE 0x15a RE-DERIVED: `ret 8` at 0x0043f867, then 6 bytes of 90 to the next function at 0x0043f870.
// `ret 8` = TWO stack args, matching `Fif`. NOTE the 513-byte hole holds THREE functions, not one --
// 0x0043f870 (`ret 4`, a ctor installing vtables 0x53150c/0x5314bc) and 0x0043f8d0
// (cGeneralMobileFadable::cGeneralMobileFadable, already declared-only in GenMobile.h) follow it.
//
// FIELD MEANINGS ARE THE MIRROR'S, not guesses: +0x194 queued position, +0x1a0 queued velocity, +0x1ac the
// pending-update mask (bit0 latch position, bit1 latch velocity), +0x1b0 the state flags, +0x1b8 the
// countdown timer -- all four already documented by DetatchBrickFromCar and cLegoCarBrick::UpdatePhysics
// in this file. **The manager's own +0x60 = count / +0x64 = array is independently confirmed here**, which
// is the same pair 17x had to re-derive for SetBricks.
//
// `sub esp,0xc` IS ONE Vector, reused for both queued triples -- the 17x lever, so both are written as
// constructed temporaries rather than six scalar stores.
//
// THE REDUNDANT RE-TEST IS THE OG's, NOT A TRANSCRIPTION SLIP: after `and al,0xf7` clears bit 3, the OG
// tests bit 3 AGAIN (`test al,8`) before ORing in 0x2000000 -- a test that can never be true. Written
// literally so the dead branch survives; "simplifying" it would drop an instruction the OG has.
void cCarBrickManager::AttatchBrickToCar(int idx, float dt)
{
    cLegoCarBrick *brick = m_bricks[idx];

    g_detachedBricks56d100.RemoveBrick_43eb10(brick);
    cCollisionSystem::DisableCollisions(brick->m_collObj);

    // Physics group back to the racer's own -- DetatchBrickFromCar sets it to the racer's + 2.
    brick->m_physGroup = ((cLegoRacer *)((cLegoCar *)m_car)->racer)->m_i60;

    brick->m_state = brick->m_state & 0xfffffff7;

    unsigned int &ctl = brick->m_objControl;
    if (ctl & 2)
        ctl = ctl & 0xfffffffd;

    if (ctl & 8) {
        unsigned int f = ctl & 0xfffffff7;
        ctl = f;
        if (!(f & 8))
            ctl = f | 0x2000000;
    }

    if (ctl & 4)
        ctl = ctl & 0xfffffffb;

    brick->ClearOverrides();

    unsigned int fl = brick->m_state & 0xfffffffb;
    brick->m_state = fl;
    if (dt == g_zero52f2f0) {
        // Snap home now: just mark it attached.
        brick->m_state = fl | 1;
    } else {
        // Queue an animated re-attach: zero the queued position/velocity, arm both latch bits, start the timer.
        *(Vector *)brick->m_queuedPos = Vector(0.0f, 0.0f, 0.0f);
        *(Vector *)brick->m_queuedVel = Vector(0.0f, 0.0f, 0.0f);
        brick->m_pendingMask = brick->m_pendingMask | 3;
        brick->m_state = fl | 2;
        brick->m_timer = dt;
    }

    ((cLegoCar *)m_car)->shellManager->AttachBrick(idx, brick);
    m_attachedCount = m_attachedCount + 1;
}

// ---------------------------------------------------------------------------------------------------
// cGeneralMobileFadable::cGeneralMobileFadable(eObjType, void*)  (OG 0x0043f8d0, 0x3f, `ret 8`)
// *** NOT DEFINED HERE, AND THE REASON IS A HARD COMPILER FACT, NOT A JUDGEMENT CALL. *** Tick 18a.
//
// It belongs in this TU by address -- it sits at 0x0043f8d0, immediately after cLegoCarBrick's own ctor
// 0x0043f870 which calls it, inside the Lego Car Bricks range -- and it is an INLINE member emitted per-TU
// wherever the compiler declined to inline it, the pattern Maths.h documents for Vector's ctors.
// Body (fully mapped): run cGeneralMobile's ctor 0x004bce10 with (type, init), then +0x184 = 1,
// +0x180 = 0, +0x188 = 0 (one shared `xor eax,eax` feeds both zeros), then install the two vptrs
// 0x005308d0 at +0x00 and 0x00530880 at +0x58, then `mov eax,esi` to return this.
// SIZE 0x3f RE-DERIVED: `ret 8` at 0x0043f90c, one byte of 90, GetObjectSize at 0x0043f910.
//
// BLOCKER 1 (verified by the compiler, C2512): defining it needs a mem-initializer for cGeneralMobile,
// which declares NO constructor -- and one of its bases has a user ctor, so there is no implicit default
// either. Supplying one means adding a ctor to a SPINE struct, which would suppress the implicit default
// ctor in every dependent TU. That is a spine change to serve one function; declined.
// BLOCKER 2 (the documented ctor vptr-ordering floor, measured directly on cLegoWheel): retail stores the
// two vptrs AFTER the field stores (0x0043f8fc/0x0043f902); MSVC 6.0 emits them immediately after the
// base-ctor call, BEFORE the body, and no source shape moves them. This class already has its `@88@`
// adjustor thunk 0x00493440 banked, and the floor note says a class gets one or the other, never both.
// So even past blocker 1 the ceiling is a two-store displacement, not a byte match.
// Row banked IDENTIFIED with this map so a later pass starts from a characterised function.

// cLegoCarBrick::PreparePhysics()  (OG 0x0043ffc0, 0x11 bytes; PS2 PreparePhysics__13cLegoCarBrickFv
// 0x00294030) -- DISCOVERED 2026-08-07 by auditing this TU's rows BY ADDRESS: it occupies slot 9 of
// cLegoCarBrick's primary vtable 0x0053150c (anchored by slot 20 = GetObjectSize 0x0043f910, verified to
// occur exactly ONCE in .rdata) and it is the jmp target of the already-banked `@88@` thunk 0x00440600 --
// yet it had NO status.json row at all, and the header declared it without ever defining it.
//
// The whole body: unless the brick is physically active (bit 2 of the BYTE at +0x1b0 -- same test the
// sibling UpdatePhysics uses), return 0; otherwise hand off to the base. The OG's handoff is a TAIL JUMP
// (`jmp 0x004bcf20`), so the base call must be QUALIFIED: cGeneralMobile::PreparePhysics is an implicit
// override of cObject's slot-9 virtual, so an unqualified call through a cGeneralMobile* would dispatch
// VIRTUALLY (`call [eax+24h]`) where the OG jumps direct.
int cLegoCarBrick::PreparePhysics()
{
    if ((m_state & 4) != 0)
        return this->cGeneralMobile::PreparePhysics();
    return 0;
}

// cLegoCarBrick::ManageTextureAnimation(int, cLegoCar*)  (OG 0x004405d0, 0x15; PS2 0x002945b0, 16)
//
// A pure forwarder: hand this brick's render object (+0x48, the same field InitialiseObject and
// ShutDownObject hook into the shield animator) to the CAR's ManageTextureAnimation, which is already
// rowed at 0x00445a80 and declared in LegoCar.h. The argument types come off that callee's declaration,
// not from this call site.
//
// NON-VIRTUAL, EVIDENCED: `references_to` on 0x004405d0 gives TWO sites and BOTH are UNCONDITIONAL_CALL,
// with no DATA reference anywhere -- so the address appears in no vtable. A `virtual` here would have
// invented a slot.
//
// NOTE THE LOAD ORDER: the OG reads `[ecx+0x48]` FIRST, before ecx is reloaded with the callee's `this`
// (the 18i lever -- read the field before the arithmetic that kills its base). Writing the call as one
// expression lets VC6 choose that order for itself.
void cLegoCarBrick::ManageTextureAnimation(int on, cLegoCar *car)
{
    car->ManageTextureAnimation(on, this->cObject::m_renderObject);
}

extern "C" double sqrt(double x);   // CRT; intrinsic under /O2 -- compiles to a bare FSQRT, no call
#pragma intrinsic(sqrt)

// Vector::GetLength() const  (OG 0x004403a0, 0x21; PS2 0x00291fc0, 48)
//
// NOT a cLegoCarBrick method -- a Vector method that the PC emits INTO this TU. LR2.MAP line 5151 marks
// it `GetLength__6VectorCFv (func,multidef) found in Minifigs.cpp`: `multidef` is exactly why a second
// copy lands here, and the `C` before the `F` is the const qualifier, so `() const` is ATTESTED rather
// than chosen. The return type is not attested by the map (it demangles parameters only) but is
// evidenced by the body: one value left on the x87 stack after `fsqrt`.
//
// THE OG PRELOADS ALL THREE COMPONENTS BEFORE ANY ARITHMETIC -- `fld [ecx+8]; fld [ecx+4]; fld [ecx]`,
// i.e. z, y, x, the REVERSE of source order -- and then squares them register-to-register (`fld st0;
// fmul st1`, `fld st2; fmul st3; faddp`, `fld st3; fmul st4; faddp`). That hoist is what squaring does:
// each component is read twice, so VC6 keeps it in a register rather than re-loading it.
float Vector::GetLength() const
{
    return (float)sqrt(x * x + y * y + z * z);
}

// ---------------------------------------------------------------------------------------------------
// UNNAMED shared method, OG 0x0043ff70, 0x33 bytes. A no-argument __thiscall, called on the object held
// at +0x48 of cLegoCarBrick / cLegoCar / cLegoMiniFig -- three call sites that share the MEMBER type,
// not a base class (the caller at 0x0043fce5 loads ecx from [esi+0x48], so ecx is a loaded member and
// not `this`). The oracle names nothing in this span and include/RenderObject.h models none of +0xa8,
// +0xac or +0xb4, so nothing in the tree can type it: the layout is modelled LOCALLY and the method
// keeps a POSITIONAL name rather than an invented one. Bit 0x10 of the flags word at +0xb4 tracks
// whether EITHER id handle is set; -1 is the "none" sentinel for both.
struct sBrickIdFlagsView {
    char         pad_00[0xa8];
    int          handle_a8;    // +0xa8  id handle, -1 = none
    int          handle_ac;    // +0xac  id handle, -1 = none
    char         pad_b0[4];
    unsigned int flags_b4;     // +0xb4  bit flags
    void Helper43ff70();
};

// ---------------------------------------------------------------------------------------------------
// UNNAMED 4-byte colour reorder, OG 0x004403d0, 0x1f bytes. __thiscall taking one pointer and returning
// `this` in eax. It reverses the first three bytes and copies the fourth -- a BGR <- RGB swap -- and
// 19d records that it builds the BY-VALUE argument of 0x004403f0 straight into the outgoing argument
// area. A cBGRA {b,g,r,a} fits the shape, but LR2.MAP attests NO cBGRA constructor or operator=, so
// the type is modelled LOCALLY and the method keeps a POSITIONAL name. Writing it as a constructor
// would compile identically and would assert exactly the attribution the map refuses to support.
struct sColour4View {
    unsigned char v[4];
    sColour4View *Helper4403d0(const unsigned char *src);
};

sColour4View *sColour4View::Helper4403d0(const unsigned char *src)
{
    v[2] = src[0];
    v[1] = src[1];
    v[0] = src[2];
    v[3] = src[3];
    return this;
}

#include "CollisionEffectSpawner.h"   // sReorderedColour (0x004403d0) + sCollisionEffectSpawner::Fn4403f0
                                     // (0x004403f0) + g_collisionEffectSpawner5430f8 @0x005430f8.
                                     // A new include in the .cpp does not widen any header's closure.

// (sBrickContactParty / sBrickEffectParams were views of cAtomPhysics and sPhysicalSurfaceProps; replaced
// 30.11.2026 by the real types -- MobilePhysics.h.)

// cLegoCarBrick::CollisionEffectCallBack(cCollisionInfo *)  (OG 0x004402b0, 0xea, `ret 4`)
// -- spawn this brick's collision effect at the contact point, then hand it to the shared spawner.
//
// **NOT A MIRROR OF THE SKELETON TWIN (0x00451640), WHICH IS ITSELF ONLY REIMPLEMENTED.** Two real
// differences, both read off the listing rather than assumed:
//   (1) **GetPos is called on bodyA UNCONDITIONALLY.** `mov ecx,[esi+0x28]` at 0x004402be is taken BEFORE
//       the swap test and is what `call [edx+0x14]` at 0x004402d8 consumes. The skeleton twin calls it on
//       whichever party is "mine". Here the swap chooses only the OTHER party, for the slot-0xc call.
//   (2) There is no scripted-event guard at the head.
// Override of cMobilePhysics slot 4, so `this` is the +0x58 subobject: `[ebx-4]` is m_physics. The other
// body fills an sPhysicalSurfaceProps through GetSurfacePropsAtPos (slot 3), whose magnitude and colour
// drive the shared effect spawner.
void cLegoCarBrick::CollisionEffectCallBack(cCollisionInfo *info)
{
    Vector a;

    cAtomPhysics *first = info->bodyA;
    cAtomPhysics *other = info->bodyB;

    a = info->hitPoint;
    Vector *pos = first->GetPosition();
    a.x = a.x + pos->x;
    a.y = a.y + pos->y;
    a.z = a.z + pos->z;

    // **RE-READ, DO NOT REUSE `first`.** The OG fetches bodyA a second time here (`mov edi,[esi+28]`).
    if (info->bodyB == m_physics)
        other = info->bodyA;

    sPhysicalSurfaceProps p;   // inline ctor seeds {1.0f, 0, 0, colour 0, id 0, bits 0/1/0}
    other->GetSurfacePropsAtPos(p, a, 1.0f);

    g_collisionEffectSpawner5430f8->Fn4403f0(a, info->impulse.GetLength(), sReorderedColour(p.m_colour),
                                             p.m_magnitude);
}

void sBrickIdFlagsView::Helper43ff70()
{
    if (handle_a8 == -1 && handle_ac == -1)
        flags_b4 &= ~0x10;
    else
        flags_b4 |= 0x10;
}


// cGeneralMobileFadable::cGeneralMobileFadable(eObjType, void*)  (OG 0x0043f8d0, 0x3f bytes)
// UNBLOCKED 2026-08-27 (tick 44a) by the user-approved cGeneralMobile ctor in include/GenMobile.h.
// The body was fully mapped from the bytes in tick 18a and only ever blocked by VC6 C2512:
//   mov eax,[esp+8] / push esi / mov esi,ecx / push eax / mov ecx,[esp+0ch] / push ecx / mov ecx,esi
//   / call 0x004bce10   <- the base ctor, receiving (type, init) PASSED THROUGH, not rebuilt
//   then +0x184 = 1, and a shared `xor eax,eax` feeding +0x180 = 0 and +0x188 = 0;
//   the two vptrs 0x005308d0 (+0x00) and 0x00530880 (+0x58); `mov eax,esi` returns this.
// The eObjType is FORWARDED to the base, so this is NOT the eObjType-by-value ctor floor family.
cGeneralMobileFadable::cGeneralMobileFadable(eObjType type, void *init)
    : cGeneralMobile(type, init)
{
    *(int *)((char *)this + 0x184) = 1;
    *(int *)((char *)this + 0x180) = 0;
    *(int *)((char *)this + 0x188) = 0;
}
