// Random.cpp — the game's per-stream linear-congruential RNG (PS2 oracle: Random.cpp). PC cluster ~0x004b99xx,
// audited BY ADDRESS. Each stream is {multiplier @+0, increment @+4, 1.0f scale @+8, mantissa mask @+0xc,
// current value @+0x10}. The stream pool is owned by cRandomWrapper (see Secondaries.cpp: the pool view whose
// active stream sits at +0x34); THIS is the per-stream initialiser, distinct from that pool. Backend: base.
//
// No standalone PS2 symbol: on PS2 the per-stream init is INLINED into cRandomWrapper::GetRandomWrapper
// (0x219d90), which builds four streams; the PC build OUTLINES each init block. Struct name [inferred] from the
// LCG constants (Numerical Recipes 1664525 / 0x3c6ef35f). No ps2_addr (inlined twin).

// cRandSeedView — the TIMING ROLE of cControlInterface @0x0054a330 (see the convergence note below), whose
// Seed() seeds each RNG stream. ReadTimer
// is a sibling thiscall method (0x4b8520) that fills three output words from the system clock; declared-only.
// The clock singleton (FUN_004b2960) whose vtable slot 3 (byte 0xc) fills two raw time words (sec, usec).
struct cClockView {
    virtual void c0(); virtual void c1(); virtual void c2();
    virtual void GetRawTime(int *sec, int *usec);   // slot 3 (byte 0xc)
};
extern cClockView *GetClock_4b2960();   // 0x004b2960

struct cRandSeedView {
    int  Seed();                                   // 0x004b8570
    void ReadTimer(int *a, int *b, unsigned *c);   // 0x004b8520 (thiscall; callee-cleans)
    void ReadSysClock(int *buf);                   // 0x004b8460 (thiscall; this = the timer object)
};

// 0x0054a330 IS cControlInterface -- the object this TU used to reach through its own
// `extern void *g_randSeedObj` (link-closure alias collapse, 2026-07-30). Not a guess; the two views
// converge completely:
//   * all three method addresses above (0x4b8460 / 0x4b8520 / 0x4b8570) fall inside cControlInterface's
//     method cluster 0x004b7c50-0x004b9280;
//   * every field offset ReadSysClock touches exists in the owner's golden-backed layout, and the named
//     ones line up exactly -- +0x08 (field8, the scale), +0x64 (field64, the snapshot-mode flag),
//     +0x74/+0x78/+0x80 (inside field68_80), +0x84, +0x88, +0x94.
// So the input/controller manager also carries the frame/wall-clock timing this RNG seeds from. The VIEW
// TYPE stays (it names those fields' timing ROLES, which the owner does not) but is reached by CAST, so it
// declares no global and costs no symbol.
#include "ControlInterface.h"   // cControlInterface spine (the real type @0x0054a330)
extern cControlInterface *g_controlInterface;   // 0x0054a330  (same name+type as GameControl.h: one symbol)

// cRandSeedView::ReadSysClock / ReadTimer / Seed [declared-only here] -- all three bodies moved to
// src/control/ControlGeneric.cpp at t1264. LR2.MAP attests 0x004b8460 / 0x004b8520 / 0x004b8570 to
// Control Generic.cpp as cControlInterface::GetTime / GetRealTimePhysicsFrame / GetRealTimeInputFrame,
// and all three addresses sit inside that file's rowed span 0x004b7b80..0x004b9370. This TU keeps the
// VIEW DECLARATION above, because its two stream constructors still call Seed() through it.

// Same 0x14-byte layout as Random.h's sRStreamFull (the OG symbol here is ??0sRandomStream).
struct sRandomStream {
    unsigned int m_mult;    // +0x00
    unsigned int m_inc;     // +0x04
    float        m_bias;    // +0x08
    unsigned int m_mask;    // +0x0c
    unsigned int m_state;   // +0x10
    sRandomStream();   // 0x004b9940
};

// sRandomStream::sRandomStream()  (OG 0x004b9940, 0x37 bytes) — initialise one LCG stream: multiplier 1664525
// (@+0), increment 0x3c6ef35f (@+4), float-scale 1.0f (@+8), mantissa mask 0x7fffff (@+0xc), then seed the
// current value (@+0x10) from the global timing object. == the inlined per-stream init in PS2 GetRandomWrapper.
sRandomStream::sRandomStream()
{
    m_mult  = 0x19660d;
    m_inc   = 0x3c6ef35f;
    m_bias  = 1.0f;
    m_mask  = 0x7fffff;
    m_state = 0;
    m_state = ((cRandSeedView *)g_controlInterface)->Seed();
}

// The four LCG streams owned by the singleton: 2 full (0x14 bytes, ctor 0x4b9940) then 2 short (0xc bytes, ctor
// 0x4b9980; no float-scale/mask). Declared-only (reloc-masked ctor/dtor calls); the dtors make MSVC emit the
// local-static atexit registration to match the OG.
#include "Random.h"   // canonical sRStreamFull / sRStreamShort / cRandomWrapper (this TU is their LR2.MAP owner)

// sRStreamShort::sRStreamShort()  (OG 0x004b9980, 0x29 bytes) — initialise one SHORT LCG stream: multiplier 1664525
// (@+0), increment 0x3c6ef35f (@+4), then seed the current value (@+8) from the global timing object. The short
// stream omits the full stream's float-scale/mantissa-mask (@+8/+0xc) fields. == the inlined short-stream init in
// PS2 GetRandomWrapper (streams 2 & 3). No standalone PS2 symbol (inlined twin), like sRandomStream.
sRStreamShort::sRStreamShort()
{
    m_mult  = 0x19660d;
    m_inc   = 0x3c6ef35f;
    m_state = 0;
    m_state = ((cRandSeedView *)g_controlInterface)->Seed();
}

// cRandomWrapper::GetRandomWrapper()  (OG 0x004b99b0, 0x5f bytes; PS2 0x219d90) — the RNG singleton accessor
// referenced across the game. Meyers-singleton with a pointer cache: first call lazily constructs the four-stream
// pool (2 full + 2 short LCG streams) and registers its atexit teardown, then caches and returns the instance.
cRandomWrapper *cRandomWrapper::GetRandomWrapper()
{
    static cRandomWrapper *cached = 0;
    if (cached == 0) {
        static cRandomWrapper instance;
        cached = &instance;
    }
    return cached;
}
