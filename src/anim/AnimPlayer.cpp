// Anim Player.cpp -- cAnimPlayer (PS2: LR2.MAP address-ordered section, "Anim Player.cpp").
// Anchored via the map's address-ordered listing (PS2 addr + size + demangled name):
//   cAnimPlayer::ResetAnim()  PS2 0x2D1EA0 size 0x08  == PC FUN_004f6dc0 (8B, *(this+0x14)=0)
//   cAnimPlayer::Activate(sAnimLoaderEntry*,float,float) PS2 0x2D1930 == PC FUN_004f68c0 (field setter)
//   cAnimPlayer::UpdateAnim(float,int) PS2 0x2D1950 size 0x550 == PC FUN_004f68f0 (1221B sampler, floor)
//   cAnimPlayer::cAnimPlayer(int) PS2 0x2D1860 ; ~cAnimPlayer() 0x2D18D0.
// Backend sp5.

#define F(o)  (*(int *)((char *)this + (o)))

// TODO cAnimPlayer::cAnimPlayer(int) (OG FUN_004f6840, 87B): semantics reconstructed (this[2]=count;
// zero this[0,1,3,5,9,10,0xb]; this[0xc] = cMemorySystem::GetMemorySys()->GetMemoryHigh(count<<4,
// "Frame_Quat_space_for_animplayer")). Control-flow 100%, but UNFINISHED -- OG allocates a zeroed
// 3-dword stack local (`sub esp` + 3x `mov [esp+#],eax`) that is not an arg to either call and whose
// use isn't visible in the decompile; without it the byte layout diverges. Needs that local resolved.

// cMemorySystem as this dtor uses it. 0x004a3ed0 is ROWED as cMemorySystem::GetMemorySys() and
// 0x004a4150 as cMemorySystem::FreeMemory(void*), both DONE in src/memory/Memory.cpp -- those two rows
// are what identify the body. GetMemorySys is declared as a FREE function because the OG emits a bare
// `call` with NO ecx setup before it (it is a static; the ECX still holding `this` is left over from the
// prologue, not an argument).
struct cAnimMemSys {
    void FreeMemory(void *p);                          // 0x004a4150
    void *GetMemoryHigh(unsigned size, char *name);      // 0x004a4050
};
extern cAnimMemSys *GetMemorySys();                 // 0x004a3ed0

struct cAnimPlayer {
    cAnimPlayer(int count);                       // 0x004f6840
    void ResetAnim();                             // FUN_004f6dc0
    void Activate(int entry, int blend, int speed);  // FUN_004f68c0
    // 0x004f68a0, 0x15 bytes, terminator `c3` at 0x004f68b4 then eleven 0x90 before Activate at
    // 0x004f68c0 -- SIZE VERIFIED AT THE TERMINATOR. Oracle ~cAnimPlayer() (PS2 0x2D18D0), already
    // recorded in this file's header comment. NON-VIRTUAL: the body restores no vtable, consistent with
    // include/AnimMaster.h's note that cAnimPlayer has a non-virtual real dtor.
    ~cAnimPlayer();                               // 0x004f68a0
};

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
    F(0x00) = 0;
    F(0x04) = 0;
    F(0x08) = count;
    F(0x0c) = 0;
    F(0x14) = 0;
    F(0x24) = 0;
    F(0x28) = 0;
    F(0x2c) = 0;
    cAnimMemSys *ms = GetMemorySys();
    F(0x30) = (int)ms->GetMemoryHigh((unsigned)(count << 4),
                                     "Frame Quat space for animplayer");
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
    cAnimMemSys *ms = GetMemorySys();
    ms->FreeMemory(*(void **)((char *)this + 0x30));
}

// cAnimPlayer::ResetAnim()  (OG FUN_004f6dc0, 8B)
void cAnimPlayer::ResetAnim()
{
    F(0x14) = 0;
}

// cAnimPlayer::Activate(sAnimLoaderEntry*, float, float)  (OG FUN_004f68c0, 37B)
// Sets: [+4]=entry, [+0xc]=blend, [+0x10]=speed, [+0x14]=0, [+0]=1 (active). Floats bit-copied.
void cAnimPlayer::Activate(int entry, int blend, int speed)
{
    F(0x04) = entry;
    F(0x0c) = blend;
    F(0x10) = speed;
    F(0x14) = 0;
    F(0x00) = 1;
}
