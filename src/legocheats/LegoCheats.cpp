// Lego Cheats.cpp — cLegoCheatDetector. PS2 twin Lego Cheats.cpp / cLegoCheatDetector. Backend base.

#include "LegoCheats.h"
#include "MathsConstants.h"
#include "RaceStartConstants.h"

// cLegoCheatDetector::StoreButtonPress(int button, int player)  (OG 0x00417700, 0x86; PS2
// StoreButtonPress__18cLegoCheatDetectorFii) -- advance the circular button-press history and record the press.
// If the buffer is empty (head==-1) reset head/tail to 0; otherwise bump tail (wrapping at 0x14), push head
// forward when tail catches it (and wrap head), then write button/player/timestamp into ring[tail] and run the
// cheat-sequence check.
void cLegoCheatDetector::StoreButtonPress(int button, int player)
{
    int h = head;
    if (h == -1) {
        head = 0;
        tail = 0;
    } else {
        int t = tail + 1;
        tail = t;
        if (t >= 0x14)
            tail = 0;
        if (tail == h)
            head = h + 1;
        if (head >= 0x14)
            head = 0;
    }
    sCheatButtonRec *rec = &ring[tail];
    rec->button = button;
    rec->player = player;
    rec->time = GetCurrentTimeInSeconds();
    CheckForCheatsActivated();
}

// The clock singleton returned by 0x004b2960; only vtable slot 3 (+0xc) is reached, and it fills two raw
// time words. Same placeholder view src/random/Random.cpp already declares for its own consumer.
// [ADDRESS-NAMED -- the slot has no oracle name.]
struct cCheatClockView {
    virtual void c0(); virtual void c1(); virtual void c2();
    virtual void GetRawTime(int *sec, int *usec);   // slot 3 (+0xc)
};
extern cCheatClockView *GetClock_4b2960();          // 0x004b2960

// cLegoCheatDetector::GetCurrentTimeInSeconds()  (OG 0x00434150, 0x4a bytes, ends 0x0043419a then SIX `90`;
// PS2 GetCurrentTimeInSeconds__18cLegoCheatDetector) -- read the raw clock and fold it to seconds as a float.
//
// `sub esp,8` is TWO int locals, filled by one call: the two `lea ecx,[esp+4]` / `push ecx` pairs hand out
// their ADDRESSES, and because each push moves esp the second `lea` names the LOWER slot -- so the first
// argument is the low local and the second the high one, i.e. GetRawTime(&sec, &usec).
//
// **THE MULTIPLY BY 1000000 IS STRENGTH-REDUCED BY MSVC INTO SIX `lea r,[r+r*4]` (x5 each = 15625) PLUS
// `shl edx,6` (x64).** Write the plain `* 1000000` -- reproducing the lea chain by hand would be both
// unnatural and wrong (31i-31k).
//
// `fild` (not `fld`) proves the operand is an INTEGER widened to float. The pooled constant at 0x005301c4
// is 0x358637bd = 1e-6f and is the ONLY constant in the x87 expression, so the 31p lever applies and it is
// written as a LITERAL.
float cLegoCheatDetector::GetCurrentTimeInSeconds()
{
    int sec, usec;
    GetClock_4b2960()->GetRawTime(&sec, &usec);
    return (float)(sec * 1000000 + usec) * 1e-6f;
}

// cLegoCheatDetector::Clear()  (OG 0x00417630, 0x10 bytes; PS2 0x00372280) — reset the two pending-code slots
// (@+0xf0/+0xf4) to the "none" sentinel (-1).
void cLegoCheatDetector::Clear()
{
    head = -1;
    tail = -1;
}

#include "CarLockData.h"    // cTrackLockData @gpGameData+0x220 / cCarLockData @gpGameData+0x240
#include "GameData.h"       // sGameData *gpGameData @0x0053e3bc [attested]
#include "StoryControl.h"   // cStoryManager *g_storyMgr @0x00554484 -- first refusal on every cheat
#include "Secondaries.h"    // cSecondaryManager *g_secondaryManager @0x00554470
#include "RaceData.h"   // sRaceData *gpRaceData @0x0053e3c0 (canonical, PS2-attested layout)
#include "GameControl.h"
#include "SoundEffect.h"   // cSoundEffect::StopSound/StartSound (cSecondaryManager::m_sounds entries)   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)

// 0x004b4a60 (__cdecl) -- "is this string present on the process command line?". REUSING the tree's
// existing spelling rather than minting a second name for one address. NOTE the existing name is
// OVER-SPECIFIC: src/gamecontrol/GameControl.cpp named it IsLevelNameOverridden from its own call site, but
// src/platform/CmdLine.cpp already describes it generically, and THIS caller passes a cheat switch, not a
// level name. Two unrelated callers passing different strings is the evidence that the general reading is
// right; renaming it is a follow-up (it would retitle an extern in an already-gated TU).
extern "C" int IsLevelNameOverridden(char *arg);   // 0x004b4a60

// cLegoCheatDetector::CheckForCheatsActivated()  (OG 0x00417790, 0x10e; PS2 0x00372500) -- match each cheat
// code against the newest presses. A code is walked LAST record first, newest press first (the ring walks
// back from `tail`, wrapping 0 -> 19, and gives up at `head`). Each record asks for `count` presses of one
// button from one player; every press must be at most 10 s old, and must follow the previous one within
// 2 s (first press of a record) or 0.3 s (repeats). When the code's first record is used up, the cheat fires.
void cLegoCheatDetector::CheckForCheatsActivated()
{
    if (tail == -1)
        return;
    float now = GetCurrentTimeInSeconds();
    for (int c = 0; c < 16; c++) {
        const sCheatCodeRec *first = m_ranges[c].start;
        if (first != 0) {
            const sCheatCodeRec *rec = m_ranges[c].end - 1;
            int idx = tail;
            int repeat = 0;
            float last = now;
            int left = rec->count;
            int found = 0;
            while (1) {
                const sCheatButtonRec &press = ring[idx];
                if (press.button != rec->button || press.player != rec->player)
                    break;
                float t = press.time;
                if (now - t > 10.0f)
                    break;
                if (last - t > (repeat ? 0.3f : 2.0f))
                    break;
                last = t;
                if (--left <= 0) {
                    rec--;
                    if (rec < first) {
                        found = 1;
                        break;
                    }
                    left = rec->count;
                    repeat = 0;
                } else {
                    repeat = 1;
                }
                if (idx == head)
                    break;
                idx--;
                if (idx < 0)
                    idx = 19;
            }
            if (found) {
                ActivateCheat(c);
                return;
            }
        }
    }
}

// cLegoCheatDetector::ActivateCheat(eLegoCheats)  (OG 0x004178a0, 0x130; PS2
// ActivateCheat__18cLegoCheatDetectorF11eLegoCheats @0x3726f0) -- apply one recognised cheat.
//
// The story layer gets first refusal: during a story game (gpRaceData+4 non-zero) cStoryManager::ActivateCheat
// may consume the cheat, in which case this function only runs the refresh tail. Otherwise the cheat is
// dispatched by kind:
//   0/1  unlock all tracks (and, for 0 only, all cars);
//   2    unlock the bonuses;
//   5-8  unlock world (cheat - 4) -- skipped entirely if that world is ALREADY unlocked, which is why the
//        guard calls cTrackLockData::IsWorldUnlocked (ICF-folded onto 0x0042b200, an address Ghidra labels
//        cSecondaryControls::IsControllerActive -- the same bit-test bytes under two names);
//   9-13 pure TOGGLES of the corresponding bit, with 0x0b additionally gated behind a command-line switch.
// Any cheat that actually took effect ends with the refresh pair on the secondary manager's +0x164 object.
void cLegoCheatDetector::ActivateCheat(int cheat)
{
    // NOT hoisted: the OG recomputes &gpGameData->m_runtimeTrackLock inside each case (`mov edx,[gpGameData]` /
    // `lea ecx,[edx+544]`), so lifting it above the switch adds work on the story path.

    if (gpRaceData->m_storyActive != 0 && gTheGameManager.m_storyMgr->ActivateCheat(cheat) != 0)
        goto notify;

    switch (cheat) {
    case 0:
    case 1:
        gpGameData->m_runtimeTrackLock.UnlockAll();
        if (cheat == 0)
            gpGameData->m_runtimeCarLock.UnlockAll();
        goto setbit;
    case 2:
        gpGameData->m_runtimeTrackLock.UnlockAllBonuses();
        activeCheats = activeCheats | (1 << (cheat & 0x1f));
        break;
    default:
        return;
    case 5:
    case 6:
    case 7:
    case 8:
        {
            // A local HERE only: the OG computes gpGameData+0x220 once for this case and reuses it for all
            // three calls, but recomputes it in the other cases.
            cTrackLockData *t = &gpGameData->m_runtimeTrackLock;
            if (t->IsWorldUnlocked(cheat - 4) != 0)
                return;
            t->UnlockWorld(cheat - 4);
            t->UnlockAllTracksForUnlockedWorlds(1, 0);
        }
setbit:
        activeCheats = activeCheats | (1 << (cheat & 0x1f));
        break;
    case 9:
    case 10:
    case 11:
    case 12:
    case 13:
        if (cheat == 11 && IsLevelNameOverridden(g_cheatCmdLineSwitch) == 0)
            return;
        unsigned int m = 1 << (cheat & 0x1f);
        unsigned int cur = activeCheats;
        if ((m & cur) == 0)
            activeCheats = cur | m;
        else
            activeCheats = ~m & cur;
    }

notify:
    {
        cSoundEffect *s = gTheGameManager.m_secondaryMgr->m_sounds[4];
        s->StopSound();
        s->StartSound();
    }
}

// ---------------------------------------------------------------------------------------------------
// Placed LAST so nothing above this line is affected by the two includes it needs.
#include "SecondaryControls.h"   // cSecondaryControls -- the multi-controller (co-op) input aggregator
#include "EdgeControlData.h"     // sEdgeControlData -- one decoded control frame (4 masks)

// cLegoCheatDetector::Update(cSecondaryControls *)  (OG 0x00417640, 0xbb; PS2
// Update__18cLegoCheatDetectorFP18cSecondaryControls) -- poll every active controller for one newly-pressed
// input and hand it to the cheat-sequence recorder.
//
// The three active controllers are OR-folded into ONE local control frame, so the detector never
// distinguishes which pad produced a press -- which is why StoreButtonPress's second argument is NOT a
// player index here: it is a KIND, 1 for the analog rising-edge bits and 0 for the button rising-edge bits.
// (The parameter keeps its earlier `player` spelling; the name is inference, not oracle, and renaming it
// would retitle an already-banked signature for no evidence.)
//
// Only the FIRST set bit in a frame is recorded and the function returns immediately; if the analog-edge
// mask has any bit at all, the button-edge mask is not examined this frame (`if/else if`, not two `if`s --
// a fall-through from the analog loop skips straight past the second test).
//
// The masks are read into NAMED LOCALS because the OG reads each field ONCE (`mov eax,[esp+..]` before the
// loop, then `test eax,edx` inside it) even though the frame's address escaped into MergeControlData --
// the 40u lever: a member read more than once is the OG's decision, not a rule.
void cLegoCheatDetector::Update(cSecondaryControls *ctrls)
{
    sEdgeControlData merged;
    merged.analogEdge = 0;   // REVERSE field order: the OG clears +0xc, +0x8, +0x4, +0x0 in that sequence
    merged.analog = 0;
    merged.buttonEdge = 0;
    merged.buttons = 0;

    if (ctrls == 0)
        return;

    for (int i = 0; i <= 2; i++) {   // `cmp esi,2 / jle`, NOT `cmp esi,3 / jl` -- the OG wrote `<= 2`
        if (ctrls->IsControllerActive(i))
            merged.MergeControlData(*(sEdgeControlData *)ctrls->GetEdgeControlData(i));
    }

    unsigned int a = merged.analogEdge;
    if (a != 0) {
        for (int d = 0; d < 4; d++) {
            if ((a & (1 << d)) != 0) {
                StoreButtonPress(d, 1);
                return;
            }
        }
    } else {
        unsigned int b = merged.buttonEdge;
        if (b != 0) {
            for (int n = 0; n < 0x10; n++) {
                if ((b & (1 << n)) != 0) {
                    StoreButtonPress(n, 0);
                    return;
                }
            }
        }
    }
}

// The 16 cheat-code sequences, as a table of pointers @0x0053ec88 (0x40 bytes, ending 0x0053ecc8). Each
// entry points at an array of sCheatButtonRec terminated by a record whose `button` is negative.
// = cLegoCheatDetector::m_pLegoCheatInits (LegoCheats.h; LR2.MAP name, 64 B).

// cLegoCheatDetector::Initialise()  (OG 0x004175d0, 0x55 bytes, ends `c3` at 0x00417624 then eleven `90`
// before Clear 0x00417630; PS2 0x00372210 size 0x64) -- seed the 16 cheat-code range slots, then clear
// the active-cheat mask.
//
// **IDENTIFIED BY THE FIELDS IT WRITES, NOT BY POSITION.** The class is non-polymorphic (the ring buffer
// occupies +0x00), so there is no vtable slot to resolve and no fold to rule out. Instead: the tail
// zeroes activeCheats @+0x178, which this header already names, and the loop fills exactly
// +0xf8..+0x178 -- precisely the declared padf8 gap between tail @+0xf4 and activeCheats. **Landing on
// BOTH boundaries of a declared layout is not something another class's method can do.** PS2 order
// (Initialise 0x372210 then Clear 0x372280) agrees, and LegoCheats.h carries no ordering caveat.
//
// Each slot pair is a RANGE over one cheat-code sequence: [0] = the first record, [1] = the terminator.
// The walk reads the NEXT record's button before advancing, so an already-empty sequence (first record
// negative) yields start == end. **The 0xc walk stride is sCheatButtonRec itself**, which is what turns
// an anonymous pointer table into "16 cheat-code sequences".
void cLegoCheatDetector::Initialise()
{
    for (int i = 0; i < 16; i++) {
        if (i >= 16) {
            m_ranges[i].start = 0;
            m_ranges[i].end = 0;
        } else {
            const sCheatCodeRec *e = m_pLegoCheatInits[i];
            m_ranges[i].start = e;
            for (; e->button >= 0; e++)
                ;
            m_ranges[i].end = e;
        }
    }

    activeCheats = 0;
}
