// SoundEngine.cpp -- cSoundInterface::GetSoundSystem(int), the sound-system singleton getter.
// PS2 twin: Sound Engine.cpp -> cSoundInterface::GetSoundSystem(int) @ PS2 0x002cdf70.
// PC OG: FUN_004af2f0 (0x6c bytes). Called from WinMain and AppMainLoop with quality=1. Lazy-inits the
// global sound system @0x0065312c on first call: cache a handle read by FUN_004ee6d0 into 0x653128,
// allocate the 0x2a624-byte sound object (FUN_004a4190), construct it (FUN_004af380 with FUN_0043dcd0's
// arg), then register a one-shot atexit teardown (thunk 0x4af2e0). Backend base.

// 0x004ee6d0 is SIX BYTES and does NO work: `a1 a0 a4 67 00` MOV EAX,[0x0067a4a0] / `c3` RET -- a plain
// read of the global at 0x0067a4a0. It is NOT a hardware bring-up; the caller merely caches what it
// returns into 0x653128. Corrected 2026-08-29 (tick 42); see its status.json row.
extern void *FUN_004ee6d0();                 // returns the global @0x0067a4a0 (result cached @0x653128)
extern void *FUN_004a4190(unsigned int n);   // allocator (returns the block, or 0)
extern void *FUN_0043dcd0();                 // construct argument source

// The allocated block, constructed in place; Construct returns the live cSoundInterface* singleton.
struct cSoundInterface;
struct cSoundSystemBlock { cSoundInterface *Construct(void *arg); };   // FUN_004af380 (__thiscall)

#include "SoundInterface.h"   // cSoundInterface spine (this TU defines the static GetSoundSystem getter)

extern void *g_soundInit;         // 0x00653128  (cached FUN_004ee6d0 result)
extern cSoundInterface *g_soundSystem;   // 0x0065312c  (the singleton; 0 until first init)
extern int   g_soundAtexitOnce;   // 0x00549f50  (1 until the teardown is registered)

extern "C" void sound_atexit_thunk();      // 0x004af2e0
extern "C" int  atexit(void (*func)());    // 0x00519f5e (CRT atexit)

// cSoundInterface::GetSoundSystem(int)  (OG FUN_004af2f0) -- return the singleton, constructing it on the
// first call with quality==1.
cSoundInterface *cSoundInterface::GetSoundSystem(int quality)
{
    if (g_soundSystem == 0 && quality == 1) {
        g_soundInit = FUN_004ee6d0();
        cSoundSystemBlock *blk = (cSoundSystemBlock *)FUN_004a4190(0x2a624);
        g_soundSystem = blk ? blk->Construct(FUN_0043dcd0()) : 0;
        if (g_soundAtexitOnce != 0) {
            g_soundAtexitOnce = 0;
            atexit(sound_atexit_thunk);
        }
    }
    return g_soundSystem;
}
