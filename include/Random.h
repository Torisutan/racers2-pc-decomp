#ifndef LR2_RANDOM_H
#define LR2_RANDOM_H

// Random.cpp — the game's per-stream linear-congruential RNG pool (PS2 oracle: Random.cpp).
// PROMOTED to a header 2026-07-29: cScriptActor::SetNextExpression 0x0047c870 INLINES a draw from the second
// full stream, so a second consumer needs the complete types. Layout is the owner's (src/random/Random.cpp).
//
// Each FULL stream is {multiplier @+0, increment @+4, 1.0f bias @+8, mantissa mask @+0xc, current value @+0x10}
// = 0x14 bytes; the SHORT streams omit the bias/mask pair and are 0xc bytes. Callers do not call a Next()
// method -- they INLINE the LCG: `state = state*mult + inc`, then `(state & mask) | bias` REINTERPRETED as a
// float lands in [1,2), which the caller then rescales.

// Kept OPAQUE (as the owner had it) so this promotion is a pure move with no codegen risk; consumers index
// it as unsigned int[] -- field map in the header comment above. NOTE: cRandomWrapper::GetRandomWrapper's
// golden is ALLOWLISTED in docs/evidence/_audit/strict_exempt.json (a hand-verified reloc-addend rendering
// artifact, NOT a defect -- audit_bytematch reports EXEMPT + GATE: PASS). Nothing about this struct causes
// it; do not "fix" it by editing here. See random_cpp_golden_note in status.json.
// Fields modelled 2026-12-04 (raw cleanup): names [inferred] from the LCG role; size unchanged.
struct sRStreamFull {                // ctor 0x004b9940 (== sRandomStream)
    unsigned int m_mult;             // +0x00  1664525
    unsigned int m_inc;              // +0x04  0x3c6ef35f
    union {
        float        m_bias;         // +0x08  1.0f (exponent OR'd onto the mantissa)
        unsigned int m_biasBits;     // same word read as an integer by the LCG
    };
    unsigned int m_mask;             // +0x0c  0x7fffff
    unsigned int m_state;            // +0x10
    sRStreamFull();  ~sRStreamFull();
};

struct sRStreamShort {               // ctor 0x004b9980
    unsigned int m_mult;             // +0x00
    unsigned int m_inc;              // +0x04
    unsigned int m_state;            // +0x08
    sRStreamShort(); ~sRStreamShort();
};

struct cRandomWrapper {
    sRStreamFull  a0, a1;   // +0x00, +0x14
    sRStreamShort b0, b1;   // +0x28, +0x34
    // +0x40/+0x44: two words past the four streams (the singleton spans 0x00679e48..0x00679e94, cache ptr
    // at +0x4c). Not constructed by GetRandomWrapper; cNetworkControl::LoadingComplete 0x00494a50 (PS2
    // 0x305890) seeds BOTH with the network frame counter. Added 27.11.2026 (trailing, additive).
    unsigned int m_netSeed[2];   // +0x40, +0x44  [inferred name]
    int m_randomEnabled;         // +0x48 [inferred]: UseNemesis tests this before drawing from a0
    static cRandomWrapper *GetRandomWrapper();   // 0x004b99b0
    // LR2.MAP `GetNonCriticalRandFloat__14cRandomWrapperFv (func,multidef)` (Rain.cpp copy PS2 0x2f3130): a
    // header inline. Steps the SECOND full stream (a1) and returns its bit-stuffed float minus 1.0, i.e. [0,1).
    float GetNonCriticalRandFloat()
    {
        sRStreamFull &r = a1;
        r.m_state = r.m_mult * r.m_state + r.m_inc;
        union { unsigned int u; float f; } b;
        b.u = (r.m_mask & r.m_state) | r.m_biasBits;
        return b.f - 1.0f;
    }
};
typedef char _chk_cRandomWrapper_size[(sizeof(cRandomWrapper) == 0x4c) ? 1 : -1];

// cRandqfloat -- the float RNG. LR2.MAP: `rand__11cRandqfloatFv (func,multidef)`, listed under Snow.cpp and
// Car AI.cpp with the ctor under Random.cpp; MULTIDEF because it is inlined/emitted into several TUs.
// Returns a float in [1, 2) (the classic bit-stuffed LCG: mantissa from the state, exponent forced), which
// is why every caller subtracts 1.0 before scaling. NAMED 2026-08-01 from the
// cExplosionSmokingDebris::Initiate twin.
struct cRandqfloat {
    unsigned int m_mult;      // +0x00  LCG multiplier [inferred]
    unsigned int m_inc;       // +0x04  LCG increment [inferred]
    unsigned int m_biasBits;  // +0x08  float exponent bits (1.0f) [inferred]
    unsigned int m_mask;      // +0x0c  mantissa mask [inferred]
    unsigned int m_state;     // +0x10  current LCG state [inferred]
    float rand();     // 0x0043bcb0
};
typedef char _chk_cRandqfloat_size[(sizeof(cRandqfloat) == 0x14) ? 1 : -1];

#endif // LR2_RANDOM_H
