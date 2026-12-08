#ifndef LR2_NPC_H
#define LR2_NPC_H

// NPC.cpp -- the NPC data tables (LR2.MAP: JibberInfo, NPCInfo ... found in NPC.cpp).

// JibberInfo -- per-category jibber sound names, 6 records x 12 bytes {count, fmtName, altName}.
// LR2.MAP:20701 `00382BE0 00000048 .data JibberInfo (NPC.cpp)`: 0x48 = 6 * 12. Rows: 0 Berg, 1 GenFemale,
// 2 GenMale, 3 Martian, 4 Warrior, 5 Angry. Field names [inferred] from their uses: cNPCTextManager::LoadNPCs
// (PS2 0x277eb0) loops `count` sounds, formats the sound name from +4 and the .vag path from +8.
struct sJibberInfo {
    int   count;      // +0x00
    char *fmtName;    // +0x04  sound-name stem ("%s%d" with the 1-based index)
    char *altName;    // +0x08  .vag path stem
};
extern sJibberInfo gJibberInfo[6];   // 0x005436e0  [LR2.MAP `JibberInfo`]

#endif // LR2_NPC_H
