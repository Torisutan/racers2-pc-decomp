// Timing.cpp — cMDTimer high-resolution timing service (PC reconstruction).
// PS2 oracle: Timing.cpp (LR2.MAP): gpTimer(), cMDTimer::cMDTimer(), GetTimeInMicroSeconds(uint*,
//   uint*), StartTiming(), StopTiming(), GetVFrame(). PC uses rdtsc + QueryPerformanceCounter/
//   timeGetTime (located via the QPC import IAT 0x52f14c). Byte-match target.
// PC cluster (Ghidra): gpTimer FUN_004b2960, ctor FUN_004b29b0, StartTiming FUN_004b2b90,
//   StopTiming FUN_004b2bc0, ReadTSC FUN_004b2c00 (rdtsc helper), GetTimeInMicroSeconds ...

// The timer singleton object (@0x654ba0). Only the ctor/dtor are needed for gpTimer's static-init
// codegen; the field layout is filled in as the other methods are reconstructed. Size is a
// placeholder (does not affect gpTimer's bytes -- only the .bss reservation).
struct cMDTimer {
    cMDTimer();                        // FUN_004b29b0
    ~cMDTimer() {}                     // empty (OG atexit thunk @0x4b29a0 is a bare ret)
    void StartTiming();                // FUN_004b2b90
    unsigned __int64 StopTiming();     // FUN_004b2bc0
    void ResetTimers();               // FUN_004b2b70  (PS2 cMDTimer vtable slot 5, __vt @0x39a9b0->0x2079a0)
    __int64 GetRelativeTimeInMicroSeconds();  // FUN_004b2cc0  (PS2 vtable slot 4->0x207990; PS2 stubs it, PC uses rdtsc)
    __int64 GetVFrame();               // FUN_004b2b50  vtable slot 6
    int     GetCPURating();            // FUN_004b2b60  vtable slot 7

    // 04.12.2026: layout from StartTiming/StopTiming (+0x04 depth, +0x08 8-byte stack), ResetTimers and
    // GetRelativeTimeInMicroSeconds (+0x58 / +0x60 / +0x68). Names [inferred].
    void            *m_vtable;       // +0x00  vptr 0x00535c74 (the 8 slots above; TODO real virtuals)
    int              m_depth;        // +0x04  nesting-timer stack depth
    unsigned __int64 m_stack[10];    // +0x08  pushed rdtsc start values
    __int64          m_frequency;    // +0x58  TSC ticks per second (GetRelativeTimeInMicroSeconds divisor)
    unsigned __int64 m_resetTsc;     // +0x60  baseline latched by ResetTimers
    unsigned __int64 m_lastTsc;      // +0x68  re-baselined by GetRelativeTimeInMicroSeconds
    int  cpuRating;      // +0x70  written by the ctor (`mov [esi+0x70],eax`), read by GetCPURating
};
typedef char _chk_cMDTimer_rating[((unsigned)&((cMDTimer *)0)->cpuRating == 0x70) ? 1 : -1];

// THE cMDTimer VTABLE IS 0x00535c74, PROVEN FROM THE CTOR, NOT INFERRED: cMDTimer::cMDTimer opens
// `c7 06 74 5c 53 00` = `mov dword ptr [esi],0x00535c74`, i.e. it stores that address as the vptr at
// this+0. The table runs 0x535c74..0x535c94 -- EIGHT slots -- and is bounded on both sides by float
// constants in .rdata (0x535c70 and 0x535c94 both hold 0x40490fdb = 3.14159f), which is what fixes its
// length. Slot order:
//
//   slot 0  0x535c74 -> 0x004b2b90  StartTiming()
//   slot 1  0x535c78 -> 0x004b2bc0  StopTiming()
//   slot 2  0x535c7c -> 0x004b2c30  GetTimeInMilliSeconds()   <-- NOT a function: see below
//   slot 3  0x535c80 -> 0x004b2c40  GetTimeInMicroSeconds(unsigned int*,unsigned int*)
//   slot 4  0x535c84 -> 0x004b2cc0  GetRelativeTimeInMicroSeconds()
//   slot 5  0x535c88 -> 0x004b2b70  ResetTimers()
//   slot 6  0x535c8c -> 0x004b2b50  GetVFrame()
//   slot 7  0x535c90 -> 0x004b2b60  GetCPURating()
//
// SLOT 2 HAS NO PC FUNCTION BODY AT ALL. 0x004b2c30 is `ff 25 74 f2 52 00` = `jmp dword ptr
// [0x0052f274]`, the IAT thunk for WINMM's **timeGetTime** -- so the PC build satisfies
// GetTimeInMilliSeconds by pointing the vtable slot straight at the import. timeGetTime returns
// milliseconds, which is what names the slot; there is nothing here to reconstruct.

// cMDTimer::GetVFrame  (OG FUN_004b2b50, 0x004b2b50, 5 bytes) -- vtable slot 6.
// `xor eax,eax / xor edx,edx / ret`: a 64-bit zero. VFrame is the PS2 video-frame counter (the oracle
// lists GetVFrame at 8 bytes in Timing.cpp); the PC build stubs it out rather than dropping the slot.
__int64 cMDTimer::GetVFrame()
{
    return 0;
}

// cMDTimer::GetCPURating  (OG FUN_004b2b60, 0x004b2b60, 4 bytes) -- vtable slot 7.
// `mov eax,[ecx+0x70] / ret`. The ctor computes a CPU-speed figure near its tail (a divide against
// 0x00989680 = 10,000,000, or a 0x2710 = 10000 fallback) and stores it with `mov [esi+0x70],eax`;
// this returns it. That store is what attests the field AND the name -- the value is computed once at
// construction and only read back, which is what a "CPU rating" is.
int cMDTimer::GetCPURating()
{
    return cpuRating;
}

// ReadTSC  (OG FUN_004b2c00, 0x004b2c00, 0x23 bytes)  [name inferred: PC-only rdtsc reader]
unsigned __int64 ReadTSC()
{
    unsigned __int64 t;
    __asm {
        push eax
        push edx
        push ecx
        mov  ecx, 0x10
        rdtsc
        pop  ecx
        mov  dword ptr t, eax
        mov  dword ptr t+4, edx
        pop  edx
        pop  eax
    }
    return t;
}

// cMDTimer::StartTiming  (OG FUN_004b2b90, 0x004b2b90, 0x27 bytes)
// Push the current CPU timestamp (rdtsc) onto the nesting-timer stack (depth at this+0x04,
// 8-byte entries at this+0x08). Entirely inline asm (which is why MSVC keeps the frame pointer).
void cMDTimer::StartTiming()
{
    __asm {
        mov  ecx, 0x10
        rdtsc
        mov  ebx, this
        mov  ecx, [ebx+4]
        inc  dword ptr [ebx+4]
        lea  ebx, [ebx+8]
        mov  [ebx+ecx*8], eax
        mov  [ebx+ecx*8+4], edx
    }
}

// cMDTimer::ResetTimers  (OG FUN_004b2b70, 0x004b2b70, 0x1b bytes)  [name inferred]
// Latch the current TSC into the baseline fields at this+0x60 and this+0x68.
void cMDTimer::ResetTimers()
{
    unsigned __int64 t = ReadTSC();
    m_lastTsc = t;
    m_resetTsc = m_lastTsc;
}

// cMDTimer::GetRelativeTimeInMicroSeconds  (OG FUN_004b2cc0, 0x004b2cc0, 0x41 bytes)  [name inferred]
// Microseconds since the last call: (rdtsc - baseline@+0x68) * 1e6 / frequency@+0x58, then re-baseline.
// PC-specific (rdtsc); NOT the PS2 cMDTimer::GetTimeInMicroSeconds (EE-timer/frame-rate, different).
__int64 cMDTimer::GetRelativeTimeInMicroSeconds()
{
    __int64 now = ReadTSC();
    __int64 us = ((now - (__int64)m_lastTsc) * 1000000) / m_frequency;
    m_lastTsc = now;
    return us;
}

// cMDTimer::StopTiming  (OG FUN_004b2bc0, 0x004b2bc0, 0x35 bytes)
// Pop the nesting-timer stack and return elapsed CPU cycles (rdtsc - pushed start), 64-bit.
unsigned __int64 cMDTimer::StopTiming()
{
    unsigned __int64 t;
    __asm {
        mov  ecx, 0x10
        rdtsc
        mov  ebx, this
        dec  dword ptr [ebx+4]
        mov  ecx, [ebx+4]
        lea  ebx, [ebx+8]
        sub  eax, [ebx+ecx*8]
        sbb  edx, [ebx+ecx*8+4]
        mov  dword ptr t, eax
        mov  dword ptr t+4, edx
    }
    return t;
}

// gpTimer  (OG FUN_004b2960, 0x004b2960, 0x33 bytes)
// Lazy function-local singleton: guarded construction on first call, atexit-registered dtor.
cMDTimer *gpTimer()
{
    static cMDTimer TheTimer;
    return &TheTimer;
}
