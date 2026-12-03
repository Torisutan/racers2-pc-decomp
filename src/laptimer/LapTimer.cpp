// LapTimer.cpp — race lap timing (PC reconstruction). PS2 oracle: LapTimer.cpp.
// See include/LapTimer.h for layout/anchors. Backend: base.

#include "LapTimer.h"

// cLapTimer::GetObjectSize()  (OG 0x004c1820, 6B) — the lap-timer object size.
int cLapTimer::GetObjectSize()
{
    return 0x8c;
}

// cTimerText::cTimerText(float, unsigned char)  (OG 0x004c1650, 0x21 bytes) — seed two channels of each
// colour triple (+2 and +5) from the passed byte, clear the flag @+8, then format the time. Plain value
// class (no cObject base). ConvertTimeToText is declared-only so the trailing call stays a masked reloc.
cTimerText::cTimerText(float time, unsigned char separator)
{
    m_text[5] = separator;
    m_text[2] = separator;
    m_text[8] = 0;
    ConvertTimeToText(time);
}

// cTimerText::SetColour(unsigned char)  (OG 0x004c1680, 0x15 bytes) — [inferred name] set the two leading
// channels (+0/+1, +3/+4, +6/+7) of each of the three colour triples to c; the third channel (+2/+5) is
// seeded by the ctor. No PS2 symbol (inlined on PS2); sole caller is ConvertTimeToText @0x004c16b8.
void cTimerText::SetColour(unsigned char c)
{
    m_text[1] = c;
    m_text[0] = c;
    m_text[4] = c;
    m_text[3] = c;
    m_text[7] = c;
    m_text[6] = c;
}

// cLapTimer::~cLapTimer()  (OG 0x004c1920, 0x0b bytes) — restore the vtable (0x005363d8) @+0 then tail-call
// (jmp) the cObject base dtor 0x004a2ed0. auto_inline(off) keeps the body out-of-line so the ??_G thunk
// emits a real masked-reloc CALL.
// 03.12.2026: a REAL destructor on the cObject base -- the compiler emits the vptr store (??_7cLapTimer)
// and the tail jump to virtual ~cObject itself.
#pragma auto_inline(off)
cLapTimer::~cLapTimer()
{
}
#pragma auto_inline(on)

// cLapTimer::~cLapTimer() [scalar deleting destructor]  (OG 0x004c18c0, 0x1e bytes) — MSVC ??_G thunk
// (vtable slot 0): run ~cLapTimer() (RealDtor 0x004c1920), then operator delete(this) iff the deleting
// flag (hidden arg bit0) is set.
void *cLapTimer::ScalarDeletingDtor(char flags)
{
    this->cLapTimer::~cLapTimer();
    if (flags & 1) operator delete(this);
    return this;
}

// cLapTimerManager::GetObjectSize()  (OG 0x004c1a50, 6B) — the lap-timer-manager object size.
int cLapTimerManager::GetObjectSize()
{
    return 0x80;
}

// cLapTimerManager::ShutDownObject()  (OG 0x004c1b80, 0x52 bytes; PS2 0x00263f60, vtable slot 7) — walk the
// 8 lap-timer slots (@+0x58..+0x74) BACKWARD twice: first shut each timer down (vtable slot 7, all 8 assumed
// live), then run the cObject base teardown, then delete each surviving timer (vtable slot 0 scalar-dtor,
// null-checked). Finally hand the LapTimesMemStore buffer (@+0x78) back to the memory system.
void cLapTimerManager::ShutDownObject()
{
    // Each timer through its cObject vtable: slot 7 (ShutDownObject), then `delete` = null test + slot 0.
    cLapTimer **p = &m_timers[7];
    int i = 8;
    do {
        (*p)->objSlot7();
        p--;
        i--;
    } while (i != 0);
    ((cObject *)this)->ShutDownObject();            // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
    p = &m_timers[7];
    i = 8;
    do {
        delete *p;
        p--;
        i--;
    } while (i != 0);
    cMemorySystem *ms = cMemorySystem::GetMemorySys();
    ms->FreeMemory(m_memStore);
}

#define F(o)  (*(int *)((char *)this + (o)))

#include "PoolConstants.h"   // g_one52f2d0 (1.0f) -- the OG's fadd/fsub/fcomp all take it as a MEMORY operand

#define FF(o) (*(float *)((char *)this + (o)))

// cLapTimer::UpdateObject(float)  (OG 0x004c1830, 0x8c bytes; PS2 0x2641d0, vtable slot 6) -- advance the
// two fractional accumulators (+0x60 lap, +0x68 total) by dt and carry whole units into their integer
// partners (+0x5c, +0x64). Returns 0 while the timer is held (+0x58 non-zero), 1 otherwise.
//
// SIZE 0x8c RE-DERIVED AND CONFIRMED CORRECT: `ret 4` at 0x004c18b9 ends at 0x004c18bb, four `90` bytes,
// next function ScalarDeletingDtor at the 16-byte-aligned 0x004c18c0.
//
// FP-IN-A-LOOP BUT NO STACK JUGGLING, which is why this was attempted rather than rejected. Every sequence
// is a plain fld/fadd/fst or fld/fsub/fst with an fcomp against the pooled 1.0f -- no FXCH, no FLD STn, no
// FSTP ST0 cleanup, no trig. Contrast cSea::UpdateObject 0x004fe3b0 (rejected 13i: FSIN x3 plus FXCH and
// two FSTP ST0 pops across a branch) and cKillBox::InitialiseObject (rejected 13b: 9 FMULs scaling through
// temporaries). The distinction that matters is stack discipline, not "is there a loop".
//
// EARLY-RETURN POLARITY IS THE PC'S, NOT THE TWIN'S: the twin wraps everything in `if (+0x58 == 0) {...}`
// and returns a flag variable. The OG emits `test eax,eax / jz body` -- i.e. the FALL-THROUGH is the
// return-0 path -- which is the early-return shape written here.
//
// 1.0f IS THE POOLED g_one52f2d0 @0x0052f2d0: every fadd/fsub/fcomp takes it as a memory operand.
int cLapTimer::UpdateObject(float dt)
{
    if (F(0x58) != 0)
        return 0;
    FF(0x60) += dt;
    while (FF(0x60) > g_one52f2d0) {
        FF(0x60) -= g_one52f2d0;
        FF(0x5c) = FF(0x5c) + g_one52f2d0;
    }
    FF(0x68) += dt;
    while (FF(0x68) > g_one52f2d0) {
        FF(0x68) -= g_one52f2d0;
        FF(0x64) = FF(0x64) + g_one52f2d0;
    }
    return 1;
}

// cLapTimer::InitialiseObject()  (OG 0x004c18e0, 0x3d bytes) — run the base init, mark active (@+0x58),
// clear the lap/best bookkeeping, and copy the owner's (@+0x44) max-laps (+0x34) and best-cap (+0x38).
void cLapTimer::InitialiseObject()
{
    ((cObject *)this)->InitialiseObject();          // cObject::InitialiseObject 0x004a2f10 (real base init)
    m_held = 1;
    m_lastLap = 0;
    m_unk70 = 0;
    m_numLaps = 0;
    m_numBest = 0;
    m_lapTimes = 0;
    m_bestTimes = 0;
    m_maxBest = ((sInitLapTimer *)m_objInit)->f38;
    m_maxLaps = ((sInitLapTimer *)m_objInit)->f34;
}

// cLapTimerManager::GetLapTimer(int, int)  (OG 0x004c1be0, 0x6d bytes) — scan the 8-timer array @+0x58
// for a flagged (bit2 or bit6 of +0x8) timer; request its mem-store slices (sizes a, b), clear its running
// counters, clear the request bit, and return it. Null if all 8 are busy.
// FUNCTIONAL FLOOR (behaviorally exact): the OG keeps `this` in ecx across the loop (only used for the
// RequestLapTimesMemStore member call) and materialises a zero register for the 6 field clears; our build
// spills `this` to a callee-saved reg (to survive the call) and uses immediates, cascading the whole
// register coloring. Not source-controllable.
cLapTimer *cLapTimerManager::GetLapTimer(int a, int b)
{
    cLapTimer **p = (cLapTimer **)((char *)this + 0x58);
    int i = 0;
    do {
        cLapTimer *timer = *p;
        unsigned flags = *(unsigned *)((char *)timer + 8);
        // INVERTED ON PURPOSE. The OG emits `test bl,bl; jnz <processing>` and FALLS THROUGH to the
        // increment, with the whole processing block placed AFTER the return-0 epilogue. Writing the
        // natural `if (flagged) { ... }` puts processing on the fall-through arm instead (the 14r lever).
        if (((flags >> 2 & 4) | (flags & 4)) == 0) {
            i++;
            p++;
            continue;
        }
        RequestLapTimesMemStore(timer, a, b);
        *(int *)((char *)timer + 0x60) = 0;
        *(int *)((char *)timer + 0x5c) = 0;
        *(int *)((char *)timer + 0x68) = 0;
        *(int *)((char *)timer + 0x64) = 0;
        *(int *)((char *)timer + 0x84) = 0;
        *(int *)((char *)timer + 0x78) = 0;
        // READ ONCE into a local: the OG does `mov eax,[esi+8]; test al,4; jz; and al,0xfb; mov [esi+8],eax`
        // -- one load, then the AND on the register. Re-reading the field emits a second load.
        unsigned f2 = *(unsigned *)((char *)timer + 8);
        if ((f2 & 4) != 0)
            *(unsigned *)((char *)timer + 8) = f2 & 0xfffffffb;
        return timer;
    } while (i < 8);
    return 0;
}

// cLapTimerManager::RequestLapTimesMemStore(cLapTimer*, int, int)  (OG 0x004c1c50, 0x5f bytes)
// Carve two slices out of the shared LapTimesMemStore buffer (@+0x78, running index @+0x7c) for the
// timer's lap-time (@timer+0x7c, size a) and best-time (@timer+0x88, size b) arrays; record the sizes.
void cLapTimerManager::RequestLapTimesMemStore(cLapTimer *timer, int a, int b)
{
    if (a > 0) {
        timer->m_lapTimes = m_memStore + m_memUsed;
        m_memUsed += a;
    }
    if (b > 0) {
        timer->m_bestTimes = m_memStore + m_memUsed;
        m_memUsed += b;
        timer->m_maxLaps = a;
        timer->m_maxBest = b;
        return;
    }
    timer->m_maxLaps = a;
    timer->m_maxBest = b;
}

// cTimerText::ConvertTimeToText(float)  (OG 0x004c16a0, 0x106; PS2 ConvertTimeToText__10cTimerTextFf
// @0x2637e0) -- render `time` seconds into this object's eight text bytes as "MM:SS.CC".
//
// A negative time means "no time set": every DIGIT slot is filled with '-' (the separators at +2/+5 seeded
// by the ctor are left alone), which is why the fill helper is reached with 0x2d.
//
// The minutes/seconds come from the time biased by -0.49 (so a value a hair under a whole second still
// reads as that second) and the centiseconds from time*100, both taken modulo to two digits each.
void cTimerText::ConvertTimeToText(float time)
{
    if (time < 0.0f) {
        SetColour('-');
        return;
    }
    // `t` is a NAMED float local: the OG stores the biased time and reloads it before converting
    // (fstp [ebp-4] / fld [ebp-4] / fistp), which is what a named intermediate looks like.
    // The OG converts with a bare `fistp DWORD` and no __ftol call. /QIfist gets the call out of the way
    // but emits `fistp QWORD`; the established lever in this tree for a 32-bit fistp is inline fld/fistp
    // (same approach as cEffectFlameTrails::Initialise 0x00475c90).
    float t = time - 0.49f;
    int whole;
    __asm { fld   t
            fistp whole }
    int mins  = whole / 60;
    // Derived from the quotient, not a second `%`: the OG reuses mins (lea/lea/shl to *60, then subtract)
    // rather than issuing a second idiv.
    int secs  = whole - mins * 60;
    // The scaled time is written back into the PARAMETER's own slot (fstp [ebp+8]) -- the OG reuses the
    // by-value argument as scratch rather than taking a second local.
    time = time * 100.0f;
    int scaled;
    __asm { fld   time
            fistp scaled }
    int cs = scaled % 100;
    m_text[0] = (char)((mins / 10) % 10) + '0';
    m_text[1] = (char)(mins % 10) + '0';
    m_text[3] = (char)((secs / 10) % 10) + '0';
    m_text[4] = (char)(secs % 10) + '0';
    m_text[6] = (char)((cs / 10) % 10) + '0';
    m_text[7] = (char)(cs % 10) + '0';
}

extern "C" int __cdecl sprintf(char *buf, const char *fmt, ...);   // 0x00519f9f (CRT)
extern void *operator new(unsigned int size);                      // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; }     // placement new

// The runtime-filled .data name buffer at 0x00553888 — NOT a string literal. Shared with
// cCheckPointSupervisor::InitialiseObject 0x004bc050 and the two Race*.cpp InitialiseObjects; note it lands
// in the descriptor's `name` slot here and in its `owner` slot there, so it is a generic scratch name, not
// an "owner" per se.
extern char g_ownerName553888[];   // 0x00553888

// cLapTimerManager::InitialiseObject()  (OG 0x004c1a60, 0x119 bytes; PS2 0x263c70, vtable slot 4) — first
// time through: reserve the 0x1e0-byte "LapTimesMemStore" from the memory system into +0x78, then build all
// eight pooled cLapTimers (+0x58..+0x74) from an sInitLapTimer whose name is "Lap Timer <i>", flagging each
// with 0x400000. Then the cObject base init, then each timer's own InitialiseObject (its vtable slot 4).
//
// SIZE 0x119 RE-DERIVED AND CONFIRMED CORRECT: `ret` at 0x004c1b78, seven `90` bytes, next function
// cLapTimerManager::GetLapTimer at the 16-byte-aligned 0x004c1b80.
//
// FIFTH INSTANCE OF THE sInitCObject SHAPE, AND THE ONE THAT NAMES THE FAMILY. The descriptor handed to
// cLapTimer's ctor is NOT an sInitCObject: LR2.MAP carries `__ct__9cLapTimerFP13sInitLapTimer`, and
// sInitLapTimer is 0x3c = sInitCObject + two ints. THE FRAME ARITHMETIC SAYS SO INDEPENDENTLY:
// `sub esp,0x9c` = 156 = 4 (spilled `this`) + 16 (sprintf buffer) + 24 (String24 temp) + 0x3c (arg)
// + 0x34 (init), with no slack — the copy moves only 0xd dwords into `arg`, and the two dwords past that
// are zeroed separately. That is a base-copy followed by two member inits, i.e. derivation.
//
// The two extra ints are dead on PC (the out-of-line ctor at 0x004c17b0 initialises those fields itself);
// only the PS2 build, where that ctor is inlined, shows them reaching cLapTimer+0x74 and +0x80.
//
// THE OWNER IS THE MANAGER'S OWN NAME, read straight out of `this` at +0x10 — an existing lvalue, which is
// why only ONE String24 constructor call precedes the descriptor stores instead of the usual two.
//
// **`buf` MUST BE DECLARED OUTSIDE THE LOOP** — that alone was the difference between 84.2% and byte-exact.
// With one dead String24 temporary to recycle and two things wanting it (the 16-byte sprintf buffer and the
// loop's String24 temporary), VC6 packs whichever is a LOOP-BODY local and gives the other a fresh slot.
// Declared inside, `buf` takes the 24-byte temp slot and the String24 gets a new 24 (frame 164); hoisted out,
// the String24 takes it and `buf` gets a fresh 16 (frame 156, the OG's). Only 8 bytes, but every stack
// displacement in the function moves with it.
void cLapTimerManager::InitialiseObject()
{
    if ((((cObject *)this)->m_objControl & 0x800000) == 0) {
        m_memStore = (float *)
            cMemorySystem::GetMemorySys()->GetMemoryHigh(0x1e0, (char *)"LapTimesMemStore");
        sInitCObject init(0xe, String24(g_ownerName553888),
                          m_objName);
        sInitLapTimer arg(init);
        char buf[16];
        for (int i = 0; i < 8; i++) {
            sprintf(buf, "Lap Timer %d", i);
            arg.name = String24(buf);
            void *mem = ::operator new(0x8c);
            cLapTimer *t = mem ? new (mem) cLapTimer(&arg) : 0;
            m_timers[i] = t;
            t->m_objControl = (t->m_objControl & 0xffbfffff) | 0x400000;
        }
    }
    ((cObject *)this)->InitialiseObject();            // cObject::InitialiseObject 0x004a2f10
    for (int k = 0; k < 8; k++)
        m_timers[k]->objSlot4();
}

// File-scope constant initialiser (OG 0x004c1640, 0xf bytes) -- fld [0x005363d4] / fadd st(0),st(0) /
// fstp [0x0067a3dc] / ret. 0x005363d4 was READ from the image and holds 0x40490fdb == 3.14159274f, so
// this precomputes a full turn into 0x0067a3dc. `fadd st(0),st(0)` is x + x, never x * 2.0f; VC6 cannot
// fold it because pi is an extern const. Same construction as InitConst67a3cc (Particles.cpp 0x004bd5e0),
// InitConst67bc74 (Rendering.cpp 0x004dc580) and InitConst67b6b0 (BaseForceObjects.cpp 0x004cd7b0).
//
// NEITHER GLOBAL IS ORACLE-NAMED -- both names below are our address-anchored placeholders.
//
// TU ATTRIBUTION: every 2*PI initialiser sits ON a TU boundary, so containment cannot settle it. This one
// is placed here by the AFTER-SIDE rule under its strongest form -- the next rowed function is
// 0x004c1650, exactly 0x10 later (this body plus its single 0x90 pad), i.e. this initialiser is the head
// of LapTimer.cpp's text contribution. That 0x10 proximity is what makes the attribution safe: the same
// rule at a distance of 0xe0 would have mis-assigned 0x004c1cc0 to Skeleton.cpp, which already owns
// 0x004c1d90 at 0x10. An inference from consistent cases, not an attested fact.
extern float g_pi5363d4;
extern float g_twopi67a3dc;

void InitConst67a3dc() { g_twopi67a3dc = g_pi5363d4 + g_pi5363d4; }

// cLapTimer::NewLap()  OG 0x004c1930 size 0xdb; PS2 NewLap__9cLapTimerFv. Close the running lap:
// total it up, record it, keep the sorted best-times table, then reset the accumulator.
//
// From the header-declared-but-unrowed worklist, chosen by GATE COST rather than caller count: it is
// declared in LapTimer.h (closure 3 dirs), it makes NO calls at all, and every reference is a plain
// load or store -- so there is no callee to name and no vtable to model.
//
// The field layout stays offset-addressed, as that header records: modelling these members as typed
// fields was tried on UpdateObject in an earlier tick and made the match WORSE.
//   +0x64 / +0x68  running total, whole and fractional -- BOTH read as FLOAT here (fadd m32fp)
//   +0x6c          the lap time just closed
//   +0x74 / +0x78  capacity and count of the raw per-lap list at +0x7c
//   +0x80 / +0x84  capacity and count of the SORTED best-times table at +0x88
int cLapTimer::NewLap()
{
    float lapTime = *(float *)((char *)this + 0x68) + *(float *)((char *)this + 0x64);
    int best = 0;
    if (*(int *)((char *)this + 0x84) == 0 || lapTime < **(float **)((char *)this + 0x88))
        best = 1;

    int lapNo = *(int *)((char *)this + 0x78);
    if (lapNo < *(int *)((char *)this + 0x74)) {
        (*(float **)((char *)this + 0x7c))[lapNo] = lapTime;
        ++*(int *)((char *)this + 0x78);
    }

    int n = *(int *)((char *)this + 0x84);
    int cap = *(int *)((char *)this + 0x80);
    if (n >= cap && (n <= 0 || !(lapTime < (*(float **)((char *)this + 0x88))[n - 1])))
        goto done;
    {
        float *base = *(float **)((char *)this + 0x88);
        float *dst = base + n;
        if (n == cap)
            dst--;
        float *src = dst - 1;
        while (src >= base && lapTime < *src) {
            *dst = *src;
            src--;
            dst--;
        }
        *dst = lapTime;
        if (n < cap)
            *(int *)((char *)this + 0x84) = n + 1;
    }
done:
    *(float *)((char *)this + 0x6c) = lapTime;
    // THE RESET IS TWO STACK TEMPS, NOT TWO IMMEDIATE STORES. The OG writes 0 into two separate slots,
    // reads each straight back as an integer and stores those through `this` -- the signature of a
    // plain float-to-float copy from a local, which VC6 performs in the integer unit.
    float z0 = 0.0f;
    float z1 = 0.0f;
    *(float *)((char *)this + 0x64) = z0;
    *(float *)((char *)this + 0x68) = z1;
    return best;
}
