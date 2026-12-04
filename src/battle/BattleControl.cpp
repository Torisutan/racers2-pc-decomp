// BattleControl.cpp — cBattleManager query/state methods (PC reconstruction).
// PS2 oracle: Battle Control.cpp. See include/BattleManager.h. Backend: base.
//
// RENAMED FROM BattleManager.cpp AT t1269, on both t1265 assertions, now enforced by
// `audit_obj_split.py --unnamed`: nothing DISPLACED (no other src file resolves to
// Battle Control.cpp) and nothing LEFT BEHIND (all 10 rows attesting it are here). This file has
// the cleanest composition of the queue -- 10 of 10 rows oracle-named, NONE silent -- so the
// rename claims nothing the oracle has not already said. The first line above already read
// "Battle Control.cpp": the TENTH time in this run the right name was in the file beside the
// field contradicting it. include/BattleManager.h keeps its name (a header need not match a
// compiland); the CLASS is cBattleManager, which the oracle attests -- only the FILE was wrong.

#include "SoundInterface.h"   // cSoundInterface::GetSoundSystem(int) @0x004af2f0 -- the canonical getter
#include "BattleManager.h"
#include "LegoRacer.h"   // cLegoRacer::FreezePlayer 0x004496a0 (the real class behind the cBattleRacer view)
#include "NetworkControl.h"   // g_netManager @0x00549fbc -- the survivor for the former g_battleView
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)


void operator delete(void* p);                  // 0x004a41b0

// cBattleManager::~cBattleManager()  (OG 0x004060a0, 0x0b bytes) — restore the vtable (0x0052f444) @+0 then
// tail-call (jmp) the cObject base dtor 0x004a2ed0. auto_inline(off) keeps it out-of-line so the ??_G thunk
// emits a real masked-reloc CALL.
extern int cBattleManager_vt;                   // 0x0052f444
#pragma auto_inline(off)
void cBattleManager::RealDtor()
{
    *(int**)this = &cBattleManager_vt;
    ((cObject *)this)->RealDtor();   // cObject::~ 0x004a2ed0 (real base destructor)
}
#pragma auto_inline(on)

// cBattleManager::~cBattleManager() [scalar deleting destructor]  (??_G, OG 0x00406080, 0x1e bytes)
// MSVC compiler thunk emitted for the heap-`delete`d polymorphic class. Runs the real dtor (0x004060a0,
// declared-only RealDtor -> masked reloc, ecx=this not reloaded), then frees via operator delete when the
// hidden deleting flag (bit0) is set. /O2. See docs/ai/kickoff-scalar-deleting-dtor-mining.md.
void* cBattleManager::ScalarDeletingDtor(char flags)
{
    RealDtor();
    if (flags & 1)
        operator delete(this);
    return this;
}

// cBattleManager::GetObjectSize()  (OG 0x00406070, 6 bytes) — sizeof cBattleManager (vtable slot). PS2 twin
// cBattleManager::GetObjectSize @0x2db4f0. `mov eax,imm; ret` is opt/backend-invariant.
int cBattleManager::GetObjectSize() { return 0xc4; }

// cBattleManager::GetOpponent(cLegoRacer*)  (OG 0x004067e0, 0x2c bytes)
// Return the other racer in the session (the one that isn't `racer`).
// FUNCTIONAL FLOOR (72%, behaviorally exact): session-list scan; the OG keeps the session pointer in one
// register and advances it in place (add) while our build allocates a separate array register (lea) and
// reorders the callee-save push. Register-alloc floor (same class as cWeaponsManager search loops).
int cBattleManager::GetOpponent(cLegoRacer* racer)
{
    int opp = 0;
    sRaceData* s = gpRaceData;
    int n = s->m_numRacers;
    if (n > 0) {
        int* p = (int*)s->m_racers;
        do {
            if (*p != (int)racer)
                opp = *p;
            p++;
            n--;
        } while (n != 0);
    }
    return opp;
}

// cBattleManager::RestartBattle()  (OG 0x00406930, 0x25 bytes)
void cBattleManager::RestartBattle()
{
    EndBattle(0);
    *(int*)((char*)this + 0x58) = 0;
    ((cSoundSys *)cSoundInterface::GetSoundSystem(1))->Restart(2);
}

// cBattleManager::QuitBattle()  (OG 0x00406960, 0x1b bytes)
void cBattleManager::QuitBattle()
{
    EndBattle(1);
    gTheGameManager.m_gameMode = 2;
    gTheGameManager.m_stateStarted = 0;
}

// cBattleManager::GetFightPosition(cLegoRacer*)  (OG 0x00406980, 0x36 bytes)
// FUNCTIONAL FLOOR (46%, behaviorally exact): find racer in the session list, return its fight position
// (this+0x68+i*0xc). The OG compares *p to racer with a direct memory operand and reuses the session
// register for the walk; our build loads *p into a 3rd callee-saved (ebx) first. Register-alloc floor.
int cBattleManager::GetFightPosition(cLegoRacer* racer)
{
    sRaceData* s = gpRaceData;
    int i = 0;
    int n = s->m_numRacers;
    if (n > 0) {
        int* p = (int*)s->m_racers;
        do {
            if (*p == (int)racer)
                return *(int*)((char*)this + 0x68 + i * 0xc);
            i++;
            p++;
        } while (i < n);
    }
    return 0;
}

// cBattleManager::CheckHumanRacersForButtonPress(int)  (OG 0x00406810, 0x6f bytes; PS2 0x002db240) -- return 1
// if any ACTIVE human racer (player-record active flag @+0x58, stride 0x344) is holding a control bit in the
// `button` mask; else fall through to the secondary manager's all-controllers poll. The per-racer control mask
// is a BIG-ENDIAN u16 read from GetControlData(1) (ctrl[0]<<8 | ctrl[1]). The session base + count are RELOADED
// from gpRaceData on every iteration (aliased across GetControlData). Dead `this`.
// FUNCTIONAL FLOOR (base reg-norm 78.2%, CF 70.6%; pack lifts reg-norm to 88.1%, CF ~71%) -- behaviorally
// exact. Same SESSION-SCAN REGISTER-ALLOCATION floor as siblings GetOpponent (72%) / GetFightPosition (46%):
// the OG uses the record-offset regs (poff/roff) as the address BASE and the reloaded session pointer as the
// index (`[ebx+eax]`), while VC6 makes the pointer the base (`[eax+ebx]`), and the OG inlines the fallback
// GetButtonPressed call+ret where VC6 tail-merges it. Not source-steerable.
int cBattleManager::CheckHumanRacersForButtonPress(int button)
{
    int i = 0;
    if (gpRaceData->m_numRacers > 0) {
        do {
            if (gpRaceData->m_players[i].m_control == 1) {
                unsigned char *ctrl = (unsigned char *)
                    gpRaceData->m_racers[i]->GetControlData(1);
                if (button & ((ctrl[0] << 8) | ctrl[1]))
                    return 1;
            }
            i++;
        } while (i < gpRaceData->m_numRacers);
    }
    return gTheGameManager.m_secondaryMgr->GetButtonPressed(1);
}

// cBattleManager::EndBattle(int)  (OG 0x00406880, 0xa7 bytes; PS2 EndBattle__14cBattleManagerFi
// 0x002db300) -- tear the battle down: close the message box, clear the HUDs, drop the split-screen view
// when the session is in mode 2, then notify and freeze every racer, park the manager state at 8,
// deactivate all weapons, optionally destroy the track, and stop the music.
// The racer loop's induction is the OFFSET (esi starts at 0x28 and steps +4) indexing the session base,
// and the session pointer is RELOADED from 0x0053e3c0 on every use -- both as the OG has them.
void cBattleManager::EndBattle(int destroyTrack)
{
    (*(cBattleMsgBox **)((char *)gTheGameManager.m_secondaryMgr + 0x8c))->End();
    gTheGameManager.m_hudMgr->ClearAllHUDs();
    if (gpRaceData->m_mode == 2)
        ((cBattleView *)g_netManager)->SetBattleView(0);

    int i = 0;
    if (gpRaceData->m_numRacers > 0) {
        do {
            // SOLE RESIDUAL (1 insn): the OG encodes the SIB with the OFFSET as the base and the
            // session pointer as the index (`mov ecx,[esi+eax]`); ours emits `[eax+esi]`.
            // Writing the addition offset-first was TRIED and changes nothing -- MSVC
            // canonicalises it, so the SIB operand order is not source-steerable here.
            ((cBattleRacer *)gpRaceData->m_racers[i])->EndBattleNotify();
            gpRaceData->m_racers[i]->FreezePlayer(1);   // 0x004496a0 attested
            i++;
        } while (i < gpRaceData->m_numRacers);
    }

    *(int *)((char *)this + 0x58) = 8;
    gTheGameManager.m_weaponsMgr->DeActivateAllWeapons();
    if (destroyTrack != 0)
        gTheGameManager.DestroyTrack();
    gTheGameManager.StopMusic();
}

// The sentinel the ranking pass starts from: lower than any real score.
extern float g_neg1100_52f4a4;   // 0x0052f4a4 (= -1100.0f)

// cBattleManager::UpdateBattleInfo()  (OG 0x00406710, 0xc1; PS2 UpdateBattleInfo__14cBattleManagerFv
// 0x2db0e0) -- body-confirmed. Rebuild the battle scoreboard. The per-racer records live at +0x60,
// stride 0xc: score (+0x00), a "score is frozen" flag (+0x04), and the awarded place (+0x08).
// PASS 1 clears every place to -1 and, for racers whose score is not frozen, recomputes it as the
// ratio of two fields on the racer's +0x1e8 sub-object (+0x2bc / +0x2b0).
// PASS 2 is a repeated selection: find the highest-scoring racer that has no place yet, award it the
// next place (1, 2, 3, ...), and repeat until none is left unplaced.
void cBattleManager::UpdateBattleInfo()
{
    char *rec = (char *)this + 0x60;
    int   i   = 0;
    if (gpRaceData->m_numRacers > 0) {
        do {
            *(int *)(rec + 8) = -1;
            if (*(int *)(rec + 4) == 0) {
                int sub = *(int *)((int)gpRaceData->m_racers[i] + 0x1e8);
                *(float *)rec = *(float *)(sub + 700) / *(float *)(sub + 0x2b0);
            }
            i++;
            rec += 0xc;
        } while (i < gpRaceData->m_numRacers);
    }
    int place = 1;
    for (;;) {
        int best  = 0;
        int found = 0;
        int k     = 0;
        if (gpRaceData->m_numRacers < 1)
            return;
        float *p  = (float *)((char *)this + 0x60);
        float  hi = g_neg1100_52f4a4;
        do {
            if ((int)p[2] < 0 && hi < *p) {
                hi    = *p;
                found = 1;
                best  = k;
            }
            k++;
            p += 3;
        } while (k < gpRaceData->m_numRacers);
        if (found == 0)
            break;
        *(int *)((char *)this + 0x68 + best * 0xc) = place;
        place++;
    }
}
