#ifndef LR2_HUDMAP_H
#define LR2_HUDMAP_H

// HUD Map.cpp — cMapMarker: the in-race HUD mini-map marker object. PS2 twin HUD Map.cpp / cMapMarker.
// PC anchor: the "cMapMarker" name string @0x0053fb94 is loaded by the marker-positioning method at
// 0x0042d270, which sits directly BELOW cMapMarker::GetObjectSize @0x0042d260 in the HUD Map.cpp .obj
// cluster — that adjacency is how the ICF-folded GetObjectSize body is attributed here (cFoyerHotSpot,
// Hotspots.cpp, emits the identical `mov eax,0x6c;ret` and folds onto the same PC address; alias).
//
// cMapMarker : cObject (rebased 15.12.2026; was a base-less method view). PS2 cMapMarker::__vt 0x0039fcb0 =
// 2 header + 21 slots = cObject's 20 + GetObjectSize, paired slot-for-slot with PC 0x005306c4
// (tools/vtable_pair.py): every slot but 0 (the folded ~cObject ??_G 0x004534e0) and 20 is cObject's own.
#include "Object.h"   // cObject base (sizeof 0x58)

struct cMapMarker : cObject {
    char _unk58[0x6c - 0x58];      // +0x58..+0x6b own data [untouched; size 0x6c = GetObjectSize]

    virtual int GetObjectSize();   // slot 20  0x0042d260 (PS2 cMapMarker::GetObjectSize) -- return 0x6c
};
typedef char _chk_cMapMarker_size[(sizeof(cMapMarker) == 0x6c) ? 1 : -1];

// Registration pointer(s) the engine/game link pass calls GetVersionNum (vtable slot 2) through.
// NAMES ATTESTED: LR2.MAP .sdata pRegisterX; PC slot value read from the image = &gRegisterX.
struct cClassRegistration;
extern cClassRegistration *pRegisterMapMarker;   // 0x0053fb90  (HUD Map.cpp)

#endif // LR2_HUDMAP_H
