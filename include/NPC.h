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

// NPCInfo -- one record per NPC, stride 0x14. LR2.MAP:20732 `00382E20 000004EC .data NPCInfo (NPC.cpp)`:
// 0x4ec = 63 * 0x14. PC start 0x00543728 (the confirmed global sibling); the retail records read
// {0x14d, 0x51, 2, -> "sparky", -2}, {0x1e7, -1, 2, -> "mr cunningham", -2}, ... Replaces the per-TU
// views `gNPCInfoTable` @0x00543730 (NPCText.cpp, TextBox.cpp), which started 8 bytes in, at jibberBit.
// Field names [inferred] except jibberBit (indexes gJibberInfo's category bits: cNPCTextManager::LoadNPCs).
struct sNPCInfo {
    int   field_00;   // +0x00  [inferred]
    int   field_04;   // +0x04  [inferred] (-1 on some NPCs)
    int   jibberBit;  // +0x08  jibber category bit (-1 = none)
    char *name;       // +0x0c  [inferred] lower-case NPC name ("sparky", "pippin", ...)
    int   field_10;   // +0x10  [inferred]
};
typedef char _chk_sNPCInfo_size[(sizeof(sNPCInfo) == 0x14) ? 1 : -1];
extern sNPCInfo NPCInfo[63];   // 0x00543728  [LR2.MAP `NPCInfo`]

#endif // LR2_NPC_H
