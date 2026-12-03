#ifndef LR2_LAPTIMER_H
#define LR2_LAPTIMER_H

#include "Object.h"   // cObject spine -- the real base teardown (cObject::ShutDownObject 0x004a2fe0)

// LapTimer.cpp — race lap timing (cLapTimer / cLapTimerManager / cTimerText). PS2 oracle: LapTimer.cpp.
// PC cluster ~0x004c14f0-0x004c1c80. cLapTimer obj vtable 0x005363d8 (size 0x8c), cLapTimerManager obj
// vtable 0x0053642c (size 0x80). The manager owns a cLapTimer*[8] array @this+0x58, a "LapTimesMemStore"
// buffer ptr @+0x78, and a running alloc index @+0x7c.

struct cLapTimer;

#include "MemorySystem.h"   // cMemorySystem::GetMemorySys / FreeMemory (ShutDownObject frees the LapTimesMemStore)

void operator delete(void *p);                   // 0x004a41b0

// (cLapTimerSub, the placeholder-virtual view of the pooled timers, retired 03.12.2026: the manager now
// reaches them as real cLapTimer* through the cObject vtable -- objSlot4/objSlot7 and delete.)

// sInitLapTimer -- the spawn descriptor cLapTimer's constructor takes. **NAME AND SIGNATURE BOTH
// ORACLE-ATTESTED**: LR2.MAP carries `__ct__9cLapTimerFP13sInitLapTimer` (LapTimer.cpp). It is an
// sInitCObject (0x34) plus two more ints, total 0x3c -- which is exactly why
// cLapTimerManager::InitialiseObject copies only 0x34 bytes into it (`rep movsd` of 0xd dwords) and then
// zeroes the last two dwords separately. The PS2 twin passes it straight to
// __ct__7cObjectF8eObjTypeP12sInitCObjectP12cAtomPhysics, i.e. where an sInitCObject* is expected, which is
// what makes derivation the right spelling; the two trailing ints are read only by the (PS2-inlined)
// cLapTimer constructor, into the object's +0x74 and +0x80.
//
// LR2.MAP HAS THE WHOLE FAMILY -- sInitCObject, sInitLapTimer, sInitTextBox, sInitRaceManager,
// sInitHUDManager, sInitGoldenBrick, sInitSteamPoint, sInitLegoCar, sInitCamera, ... -- so every class in
// this vein has an ATTESTED descriptor name, and 13r's "unattested relationship" caveat on sInitTextBox can
// be closed the same way (read its extra members off the frame arithmetic).
struct sInitLapTimer : sInitCObject {
    int f34;   // +0x34  -> cLapTimer+0x74
    int f38;   // +0x38  -> cLapTimer+0x80
    // The manager builds a plain sInitCObject first and copies it in, then zeroes the two extra ints; that
    // copy-then-zero order is the OG's.
    sInitLapTimer(const sInitCObject &base) : sInitCObject(base), f34(0), f38(0) {}
};
// A real cObject subclass (size 0x8c = GetObjectSize). The fields below are the ones CheckPoint.cpp
// resets (03.12.2026); LapTimer.cpp's own bodies keep their cast form (see the UpdateObject note).
struct cLapTimer : cObject {
    int   m_held;                                // +0x58  nonzero = timer paused/finished
    float m_lapWhole;                            // +0x5c
    float m_lapFrac;                             // +0x60
    float m_totalWhole;                          // +0x64
    float m_totalFrac;                           // +0x68
    // +0x6c..+0x88 (03.12.2026) read off NewLap 0x004c1930 + RequestLapTimesMemStore 0x004c1c50 +
    // InitialiseObject 0x004c18e0: the closed lap time, then two (capacity, count, array) lists carved
    // out of the manager's LapTimesMemStore -- every lap in order, and the sorted best times.
    float  m_lastLap;                            // +0x6c  lap just closed (NewLap)
    int    m_unk70;                              // +0x70  cleared by InitialiseObject
    int    m_maxLaps;                            // +0x74  capacity of m_lapTimes
    int    m_numLaps;                            // +0x78
    float *m_lapTimes;                           // +0x7c
    int    m_maxBest;                            // +0x80  capacity of m_bestTimes
    int    m_numBest;                            // +0x84
    float *m_bestTimes;                          // +0x88  sorted ascending
    // ADDED 2026-08-13 (tick 13s). Declared-only; the call site is a masked reloc. **SIGNATURE ATTESTED**:
    // LR2.MAP `__ct__9cLapTimerFP13sInitLapTimer`.
    cLapTimer(sInitLapTimer *init);              // 0x004c17b0
    // FIELD LAYOUT DELIBERATELY NOT MODELLED (tested 2026-08-13, tick 13j). UpdateObject touches
    // +0x58 (int hold flag), +0x5c/+0x60 (lap whole/fractional) and +0x64/+0x68 (total whole/fractional).
    // Declaring those as real typed members was tried -- on the theory that two `*(float*)((char*)this+K)`
    // casts may alias and force VC6 to reload -- and it made the match WORSE (91.6% -> 81.9%): the member
    // form flipped the operand order of the accumulator adds back the wrong way. The cast form stays.
    int  GetObjectSize();                        // 0x004c1820  return 0x8c
    int  NewLap();                               // 0x004c1930 (PS2 NewLap__9cLapTimerFv) -- returns nonzero on a real lap
    void InitialiseObject();                     // 0x004c18e0
    // 0x004c1830 (vtable slot 6; PS2 UpdateObject__9cLapTimerFf 0x2641d0) -- advance the two running
    // fractional accumulators (+0x60 lap, +0x68 total) by dt and carry whole units into their integer
    // partners (+0x5c, +0x64). Returns 0 while the timer is held (+0x58 non-zero), 1 otherwise.
    int  UpdateObject(float dt);
    ~cLapTimer();                                // 0x004c1920  vptr = 0x5363d8 + tail-jmp ~cObject 0x4a2ed0
    void *ScalarDeletingDtor(char flags);        // 0x004c18c0  ??_G scalar deleting dtor (vtable slot 0)
};

struct cLapTimerManager : cObject {   // size 0x80 (GetObjectSize)
    cLapTimer *m_timers[8];                      // +0x58  the pooled timers
    float     *m_memStore;                       // +0x78  "LapTimesMemStore" (0x1e0 bytes = 120 floats)
    int        m_memUsed;                        // +0x7c  floats handed out so far
    // 0x004c1a10. **NAME ORACLE-ATTESTED 2026-08-13**: the PS2 twin of
    // cCheckPointSupervisor::InitialiseObject calls it as __ct__16cLapTimerManagerFP12sInitCObject,
    // which also fixes the parameter type. Declared-only; the call site is a masked reloc.
    cLapTimerManager(sInitCObject *init);        // 0x004c1a10
    int GetObjectSize();                         // 0x004c1a50  return 0x80
    // 0x004c1a60 (vtable slot 4) -- grab the LapTimesMemStore, build all eight pooled cLapTimers from an
    // sInitLapTimer named "Lap Timer %d", then base-init and run each timer's own InitialiseObject.
    void InitialiseObject();
    void RequestLapTimesMemStore(cLapTimer *timer, int a, int b);  // 0x004c1c50
    cLapTimer *GetLapTimer(int a, int b);        // 0x004c1be0  find a free timer, configure + return it
    void ShutDownObject();                       // 0x004c1b80 (slot 7) shut down + delete the 8 timers + free the mem store
};

// cTimerText — a small value class holding the rendered race time as TEXT: eight characters "MM:SS.CC"
// plus a NUL at +8. Not cObject-derived.
//
// CORRECTED 2026-07-31. This was modelled as "9 colour bytes ... two channels of each colour triple",
// which fit the stores but not their meaning. cTimerText::ConvertTimeToText 0x004c16a0 settles it: it
// writes ASCII DIGITS ('0' + n) to exactly +0,+1,+3,+4,+6,+7 -- skipping +2 and +5, which is precisely
// where "MM:SS.CC" puts its separators -- and on the negative-time path it fills those same six slots with
// **0x2d, the character '-'**. A colour is not 0x2d and does not skip two bytes in the middle. So the ctor's
// second parameter is the SEPARATOR character (written to +2 and +5), and +8 is a string terminator.
struct cTimerText {
    char m_text[9];   // +0..+7 = "MM:SS.CC", +8 = NUL

    cTimerText(float time, unsigned char separator);  // 0x004c1650
    void ConvertTimeToText(float time);               // 0x004c16a0
    // 0x004c1680 [inferred name — no PS2 symbol; inlined on PS2]. **THE NAME IS WRONG**: it fills the six
    // DIGIT slots with one character, and its only caller passes '-'. Left as SetColour for now only
    // because renaming it would orphan its blessed golden; the rename + re-bless is a follow-up.
    void SetColour(unsigned char c);
};

typedef char _chk_laptimer_size[(sizeof(cLapTimer) == 0x8c) ? 1 : -1];
typedef char _chk_laptimermgr_size[(sizeof(cLapTimerManager) == 0x80) ? 1 : -1];

#endif // LR2_LAPTIMER_H

