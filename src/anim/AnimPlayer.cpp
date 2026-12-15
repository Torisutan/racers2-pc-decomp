// Anim Player.cpp -- cAnimPlayer (PS2: LR2.MAP address-ordered section, "Anim Player.cpp").
// Anchored via the map's address-ordered listing (PS2 addr + size + demangled name):
//   cAnimPlayer::ResetAnim()  PS2 0x2D1EA0 size 0x08  == PC FUN_004f6dc0 (8B, *(this+0x14)=0)
//   cAnimPlayer::Activate(sAnimLoaderEntry*,float,float) PS2 0x2D1930 == PC FUN_004f68c0 (field setter)
//   cAnimPlayer::UpdateAnim(float,int) PS2 0x2D1950 size 0x550 == PC FUN_004f68f0 (1221B sampler, floor)
//   cAnimPlayer::cAnimPlayer(int) PS2 0x2D1860 ; ~cAnimPlayer() 0x2D18D0.
// Backend sp5.

#include "AnimMaster.h"     // cAnimPlayer (the one header type; PS2 cAnimPlayer, size 0x34)
#include "MemorySystem.h"   // cMemorySystem::GetMemorySys 0x004a3ed0 / GetMemoryHigh 0x004a4050 / FreeMemory 0x004a4150
#include "MathsConstants.h"

// TODO cAnimPlayer::cAnimPlayer(int) (OG FUN_004f6840, 87B): control-flow 100%, but UNFINISHED -- OG allocates
// a zeroed 3-dword stack local (`sub esp` + 3x `mov [esp+#],eax`) that is not an arg to either call and whose
// use isn't visible in the decompile; without it the byte layout diverges. Needs that local resolved.
// (04.12.2026: the former .cpp-local cAnimPlayer / cAnimMemSys views are retired onto include/AnimMaster.h
// and include/MemorySystem.h -- GetMemorySys is a STATIC member there, which is the bare `call` the OG shows.)

// cAnimPlayer::cAnimPlayer(int)  (OG 0x004f6840, 0x57 bytes, 28 instructions; PS2 cAnimPlayer::cAnimPlayer(int)
// 0x002D1860 size 0x64 -- ratio 0.87). __thiscall with one stack arg (`ret 4`), returns `this` in EAX.
// Stores count at +0x08, zeroes +0x00 +0x04 +0x0c +0x14 +0x24 +0x28 +0x2c (the same seven fields the PS2
// body clears -- dword indices 0,1,3,5,9,10,11), then allocates count<<4 bytes of frame/quat space through
// the memory system and stores the block at +0x30.
// THE ALLOCATOR IS GetMemoryHigh, NOT GetMemory: the PC call resolves to 0x004A4050 = the rowed
// cMemorySystem::GetMemoryHigh(unsigned int,char*), not the rowed GetMemory at 0x004a40d0. Verified from the
// rel32 (0xfffad7c5 = -0x5283b from the next instruction 0x004f688b). The two differ only in the high-memory
// flag they pass to InternalMalloc, so this is a real allocator-choice difference between the builds.
// The tag string at 0x0054b900 is read from the retail image verbatim (31 chars + NUL = 0x20, which is also
// the size LR2.MAP lists for Anim Player.cpp .data).
cAnimPlayer::cAnimPlayer(int count)
{
    m_active = 0;
    m_entry = 0;
    m_frameCount = count;
    m_speed = 0;
    m_time = 0;
    m_vec24 = Vector(0.0f, 0.0f, 0.0f);
    // PS2 0x2d1860 sizes the block from the MEMBER (re-read), not the argument.
    cMemorySystem *ms = cMemorySystem::GetMemorySys();
    m_frameQuats = ms->GetMemoryHigh(m_frameCount << 4, "Frame Quat space for animplayer");
}
// cAnimPlayer::~cAnimPlayer()  (OG 0x004f68a0) -- hand the player's frame/quat block back to the memory
// system. That block is the one this class's ctor allocates via GetMemoryHigh (see the TODO above), so
// allocation and release agree on the field: +0x30.
//
// ALIAS NOTE: include/AnimMaster.h declares this same address as `~cAnimPlayerSlot()` on its own view of
// the class. The address is DEFINED here because this TU owns it -- its immediate neighbours 0x004f68c0
// (Activate) and 0x004f6dc0 (ResetAnim) are both rowed to src/anim/AnimPlayer.cpp, and the oracle name is
// cAnimPlayer::~cAnimPlayer. The header's view name is the pre-existing alias that file already flags for
// cleanup; nothing there was edited.
cAnimPlayer::~cAnimPlayer()
{
    // The receiver is a NAMED LOCAL so the getter runs BEFORE the field read. Written as one expression,
    // VC6 evaluates the argument first (`mov eax,[ecx+30h] / push eax`) and never needs to save `this`;
    // the OG calls first and then reads through a saved ESI, which is what the `push esi / mov esi,ecx`
    // prologue exists for.
    cMemorySystem *ms = cMemorySystem::GetMemorySys();
    ms->FreeMemory(m_frameQuats);
}

// cAnimPlayer::ResetAnim()  (OG FUN_004f6dc0, 8B)
void cAnimPlayer::ResetAnim()
{
    m_time = 0;
}

// cAnimPlayer::Activate(sAnimLoaderEntry*, float, float)  (OG FUN_004f68c0, 37B)
// Sets m_entry, m_speed (+0xc), m_blend (+0x10), zeroes m_time, then m_active = 1. Floats are plain copies (integer MOV).
void cAnimPlayer::Activate(sAnimSlot *entry, float speed, float blend)
{
    m_entry = entry;
    m_speed = speed;
    m_blend = blend;
    m_time = 0;
    m_active = 1;
}
