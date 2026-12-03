#ifndef LR2_STRINGTABLE_H
#define LR2_STRINGTABLE_H

// The text-id -> wide-string table IS cLocalisationStringsManager (include/Localisation.h, which has
// declared it all along at line 39). The former per-TU `cStringTable` view was an [inferred] alias whose
// own comment already recorded the real identity -- and it declared the out-param as `unsigned short **`
// where the attested signature takes `unsigned short *&`, so the two mangled differently and never
// linked. Shared by BuilderCommon.cpp + Overlay.cpp.
#include "Localisation.h"   // cLocalisationStringsManager::GetString(int, unsigned short*&) 0x004b78c0

// Singleton pointer @0x00679b70. TYPE attested; the NAME `gStringTable` is REPO-LOCAL (LR2.MAP carries no
// data symbol for it) -- TODO attest.
extern cLocalisationStringsManager *gStringTable;   // 0x00679b70  [name repo-local, type attested]

#endif // LR2_STRINGTABLE_H