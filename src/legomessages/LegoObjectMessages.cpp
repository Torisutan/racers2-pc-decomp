// LegoObjectMessages.cpp -- engine message-name globals (PC reconstruction).
// OG compiland: "Lego Object Messages.cpp".  LR2.MAP oracle: every LRMSG_* below is a 0x18-byte
// .bss object of THIS compiland (e.g. LRMSG_HitBySlizer 00485470 00000018 .bss), constructed at
// startup by `__sinit_Lego Object Messages.cpp`.  A file-scope String24 built from a literal is
// therefore the faithful PC shape -- MSVC6 lowers it to the same CRT dynamic initializer -- and
// NOT a .data literal initialiser.
//
// Only names the oracle attests are defined here.  The other LRMSG_* symbols this repo declares
// (HitAPickup, HitAGoldenBrick, HitABonusVortex, HitABonusPickup, HitAnIceSpike,
// PitSurfaceContact, plus the Minifigs.cpp aliases Msg576f50/Msg577060 and one mistyped
// `char *` HitABonusVortex) are oracle-UNATTESTED: they stay declared-only until identified.
// See docs/evidence/_audit/link_buckets_1015.json (bucket C).

#include "String24.h"

// String24::String24(const char *) is FUN_004a2130 (reconstructed in src/file/FileSupportGeneric.cpp).
// PC absolute addresses below are the OG's; the standalone build places these wherever it likes.
String24 LRMSG_HitBySlizer("HIT BY SLIZER");          // 0x00577048  (LR2.MAP .bss 00485470)
String24 LRMSG_HitByBloodhound("HIT BY BLOODHOUND");  // 0x00576fe0
String24 LRMSG_HitRacer("HIT A RACER");               // 0x00577030
String24 LRMSG_HitByCorkScrew("HIT BY CORK SCREW");   // 0x00576fc8
String24 LRMSG_PlayerWantsWeapon("PLAYER WANTS WEAPON"); // 0x00576f80

// TODO: the OG text for these two is UNREAD (no comment carried it and the Ghidra bridge was down
// when this file was written).  They are default-constructed -- which zeroes the 24 bytes -- so any
// code comparing against them will NOT match until the literal is read from the OG .bss contents.
String24 LRMSG_PlayerDemandsWeapon;                   // 0x00576ff8  TODO: read the literal
String24 LRMSG_PlayerFiresWeapon;                     // 0x00577010  TODO: read the literal
