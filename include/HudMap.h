#ifndef LR2_HUDMAP_H
#define LR2_HUDMAP_H

// HUD Map.cpp — cMapMarker: the in-race HUD mini-map marker object. PS2 twin HUD Map.cpp / cMapMarker.
// PC anchor: the "cMapMarker" name string @0x0053fb94 is loaded by the marker-positioning method at
// 0x0042d270, which sits directly BELOW cMapMarker::GetObjectSize @0x0042d260 in the HUD Map.cpp .obj
// cluster — that adjacency is how the ICF-folded GetObjectSize body is attributed here (cFoyerHotSpot,
// Hotspots.cpp, emits the identical `mov eax,0x6c;ret` and folds onto the same PC address; alias).
struct cMapMarker {
    int GetObjectSize();   // 0x0042d260 (PS2 cMapMarker::GetObjectSize) -- return 0x6c
};

#endif // LR2_HUDMAP_H
