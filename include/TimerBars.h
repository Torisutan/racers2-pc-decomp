#ifndef LR2_TIMERBARS_H
#define LR2_TIMERBARS_H

// Timer bars.cpp -- the profiling time bars (PS2 compiland "Timer bars.cpp"; header named after it, rule 9).
// Signatures from the PS2 symbols TimeBar_Start (0x002fdca0) / TimeBar_Stop (0x002fe460); the handle type is
// opaque to every caller [name inferred]. Discovery: docs/ai/discovery/TerrainGeneric.md.
struct String24;
struct sTimeBarHandle;

sTimeBarHandle *TimeBar_Start(const String24 &name);   // 0x004e71c0 (PS2 0x002fdca0)
void TimeBar_Stop(sTimeBarHandle *handle);             // 0x004e77f0 (PS2 0x002fe460)

#endif // LR2_TIMERBARS_H
