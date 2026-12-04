// Mech AI.cpp - cMechAIObject. PS2 twin Mech AI.cpp / cMechAIObject. Backend base.

#include "MechAI.h"

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

// cMechAIObject::GetObjectSize()  (OG 0x00459940; PS2 cMechAIObject::GetObjectSize) -- the object size.
int cMechAIObject::GetObjectSize()
{
    return 0x2e0;
}

// cRegisterMechAIObject::MakeGameObj(int, void*)  (OG 0x004598e0, 0x25 bytes) — allocate a cMechAIObject (0x2e0
// = its GetObjectSize) and construct from init data; null on alloc fail. Correlated to PS2 by unique size 0x2e0.
void *cRegisterMechAIObject::MakeGameObj(int version, void *initData)
{
    cMechAIObject *obj = (cMechAIObject *)::operator new(0x2e0);
    if (obj != 0)
        return new (obj) cMechAIObject(*(sInitMechAIObject *)initData);
    return 0;
}

// Per the practice documented in DemoMode.h, each TU declares its own `char *` view of the race-data
// block rather than one header owning it (the LR2.MAP data listing gives no canonical home).
#include "RaceData.h"   // sRaceData *gpRaceData @0x0053e3c0 (canonical, PS2-attested layout)

// Placeholder-virtual view of cMechAIObject's OWN vtable, to reach slot 20 (byte offset 0x50) without
// laying out the whole interface. Mirrors cCarAISelfView in CarAI.cpp, whose InitialiseObject dispatches
// the SAME slot 20 -- these two AI objects share the "base init, then my own slot 20" shape.
struct cMechAISelfView {
    virtual void s0() {}  virtual void s1() {}  virtual void s2() {}  virtual void s3() {}
    virtual void s4() {}  virtual void s5() {}  virtual void s6() {}  virtual void s7() {}
    virtual void s8() {}  virtual void s9() {}  virtual void s10() {} virtual void s11() {}
    virtual void s12() {} virtual void s13() {} virtual void s14() {} virtual void s15() {}
    virtual void s16() {} virtual void s17() {} virtual void s18() {} virtual void s19() {}
    virtual void s20() {}   // byte offset 0x50
};

// cMechAIObject::InitialiseObject()  (OG 0x00459950, 0x49 bytes; PS2 0x00331800) -- cObject vtable slot 4:
// run the cObject base initialise, seed five tuning fields from the current race data, then dispatch this
// object's own slot 20.
//
// SIZE CONFIRMED: `ret` at 0x00459998 with 0x00459999 onward `90` padding = exactly 0x49.
//
// STORE ORDER IS ORACLE-CONFIRMED, NOT GUESSED. The PC stores land 0x240, 0x24c, 0x244, 0x250, 0x248 --
// an order odd enough to look like scheduler reordering. The PS2 twin emits the SAME five stores in the
// SAME sequence, so it is the source order, and the 0x250-before-0x248 pair is real rather than an
// artefact of VC6 hoisting the shared 1.0f constant into EAX.
//
// gpRaceData IS RE-READ, NOT CACHED: the OG reloads 0x0053e3c0 for the second copy (`mov eax,[g]` then
// later `mov edx,[g]`), so the global is written twice rather than lifted into a local. PS2 agrees.
void cMechAIObject::InitialiseObject()
{
    ((cObject *)this)->InitialiseObject();          // cObject::InitialiseObject 0x004a2f10
    *(float *)((char *)this + 0x240) = gpRaceData->m_difficulty;
    *(float *)((char *)this + 0x24c) = gpRaceData->m_difficulty;
    *(float *)((char *)this + 0x244) = 0.3f;
    *(float *)((char *)this + 0x250) = 1.0f;
    *(float *)((char *)this + 0x248) = 1.0f;
    ((cMechAISelfView *)this)->s20();
}

// cMechAIObject::StartSequenceInitiated()  (OG 0x00459ab0, 0x13 bytes; PS2 0x00331980) — arm the mech's start-of-
// sequence timer @+0x2a8 with the product of two float constants (x87 FLD/FMUL/FSTP; the product is 3.2f).
void cMechAIObject::StartSequenceInitiated()
{
    *(float *)((char *)this + 0x2a8) = g_pt8_53221c * g_four5303a4;
}

#include "AISystem.h"   // cAISupervisor::FindWhereIAm / IsPointInFront (cross-TU call targets)
#include "Maths.h"      // Vector
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)

struct cRaceManager;                // full def: RaceControl.h
// g_raceMgr: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)
                                    // so this mangles identically and adds no symbol.

extern float g_1pt5_532234;   // 0x00532234 -- the hysteresis threshold (== 1.5 at runtime)

// Placeholder-virtual view of the checkpoint object's +0x58 sub-object; only slot 5 is vcalled, handing
// back its world position. Mirrors cCPPosSource in CarAI.cpp, which reaches the SAME method for the
// car-side twin of this function.
struct cMechCPPosSource {
    virtual void q0(); virtual void q1(); virtual void q2();
    virtual void q3(); virtual void q4();
    virtual Vector *GetPos();   // slot 5 (vtable+0x14)
};

// cMechAIObject::CheckpointTest(float)  (OG 0x0045b060, 0x166; PS2 CheckpointTest__13cMechAIObjectFf)
// -- decide, with hysteresis, whether this AI thinks it is heading the WRONG way round.
//
// WRITTEN FROM THE TWIN, NOT RE-DERIVED: cCarAIObject::CheckpointTest(float) 0x00458a70 in CarAI.cpp is
// the same function on the parallel AI class and calls the same two helpers. Every offset here is the
// twin's EXCEPT two: the wrong-way flag is +0x2d4 (car: +0x2b0) and the hysteresis timer is +0x2b8
// (car: +0x2d0). The threshold is this TU's own 1.5f at 0x00532234, not the car's at 0x00532074.
//
// Bails unless the supervisor (+0x60) has sections (+0x58 > 0), this mech has a current section (+0x68),
// and the race manager owns a checkpoint set (+0x64). It then linear-searches that set (records at
// +0x140, stride 0x44, count +0x138) for the entry belonging to this mech's mobile (+0x58).
//
// A checkpoint whose reached-count (+0x30) is short of its required count (+0x2c) forces the wrong-way
// flag straight to 1. Otherwise, if the checkpoint names a target object (+0x14), it locates that
// object's world position on the racing line via FindWhereIAm and asks IsPointInFront whether it lies
// ahead in the direction the AI currently believes in.
//
// THE HYSTERESIS is what the codegen turns on: the timer accumulates only while the belief and the test
// DISAGREE -- zeroed whenever (wrongWay == 0) matches (inFront == 0), advanced otherwise -- and once the
// disagreement has persisted past 1.5s the belief is INVERTED and the timer reset. The flag is read into
// a local BEFORE the branch and that local is what the final inversion uses.
void cMechAIObject::CheckpointTest(float dt)
{
    char *t = (char *)this;
    int nsec = *(int *)(*(char **)(t + 0x60) + 0x58);
    if (nsec <= 0)
        return;
    cAISection *sec = *(cAISection **)(t + 0x68);
    if (sec == 0)
        return;
    char *cps = *(char **)((char *)gTheGameManager.m_raceMgr + 0x64);
    if (cps == 0)
        return;
    int n = *(int *)(cps + 0x138);
    int i = 0;
    if (n <= 0)
        return;
    int mob = *(int *)(t + 0x58);
    int *rec = (int *)(cps + 0x140);
    // The OG tests for the match at the TOP of the loop and uses the count as the BOTTOM condition,
    // falling straight out into the epilogue when the set is exhausted (cmp [edx],ebx / jz found ...
    // cmp eax,edi / jl loop, then the ret). A `while (*rec != mob) { ...; if (n <= i) return; }` says
    // the same thing but VC6 rotates it, duplicating the compare. This do/while is the OG's own shape.
    do {
        if (*rec == mob)
            goto found;
        i++;
        rec = rec + 0x11;
    } while (i < n);
    return;
found:
    char *cp = cps + 0x140 + i * 0x44;
    if (cp == 0)
        return;
    if (*(int *)(cp + 0x30) < *(int *)(cp + 0x2c)) {
        *(int *)(t + 0x2d4) = 1;
        return;
    }
    if (*(int *)(cp + 0x14) == 0)
        return;

    // The OG keeps `sec` in a REGISTER (ebp) through the guards and only writes it to a stack slot
    // immediately before the call (`mov [esp+0x14],ebp` / `mov [esp+0x10],edx`). That means the
    // address-taken pair are FRESH locals made for the call, not the guard variables themselves --
    // taking the address of `sec` up front would force it onto the stack from the start.
    cAISection *fsec = sec;
    int fidx = *(int *)(t + 0x6c);
    char *obj = *(char **)(cps + 0x68 + *(int *)(cp + 0x14) * 4);
    Vector *p = ((cMechCPPosSource *)(obj + 0x58))->GetPos();
    Vector at;
    at.x = p->x;
    at.y = p->y;
    at.z = p->z;
    ((cAISupervisor *)*(char **)(t + 0x60))->FindWhereIAm(&fsec, &fidx, at);
    int inFront = ((cAISupervisor *)*(char **)(t + 0x60))->IsPointInFront(
        *(cAISection **)(t + 0x68), *(int *)(t + 0x6c), fsec, fidx, *(int *)(t + 0x2d4), 0);

    int wrong = *(int *)(t + 0x2d4);
    if ((wrong == 0 && inFront == 0) || (wrong != 0 && inFront != 0))
        *(int *)(t + 0x2b8) = 0;
    else
        *(float *)(t + 0x2b8) = dt + *(float *)(t + 0x2b8);
    if (g_1pt5_532234 < *(float *)(t + 0x2b8)) {
        *(unsigned *)(t + 0x2d4) = (unsigned)(wrong == 0);
        *(int *)(t + 0x2b8) = 0;
    }
}
