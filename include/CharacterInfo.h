#ifndef LR2_CHARACTERINFO_H
#define LR2_CHARACTERINFO_H

// sCharacterInfo — the engine's 16-byte minifig part-selection record (LR2.MAP `14sCharacterInfo`).
// SPINE HEADER (canonical home). It is a param-only data struct with NO single owning method — it is
// passed across many TUs: cBodypartManager::GetCharacterInfo (Minifig Bodyparts.cpp, builds it),
// cMenuManager::GetMiniFigInfo (Menu.cpp), cSecondaryManager::ChooseAIPlayers (Secondaries.cpp),
// cMiniFigSelect::AddMiniFig/GetMiniFigInfo (Select Racer.cpp), cOverlayTextureManager::*PlayerFace*
// (Overlay Textures.cpp). Like sPoint, a dedicated header is the canonical home (no LR2.MAP owner .cpp).
//
// Size 0x10 is SOLID and the field ROLES are CONFIRMED by the record's BUILDER, cBodypartManager::
// GetCharacterInfo (PS2 0x0028d400): out[0]=GetHeadID (HEAD), out[1]=head-copy/sentinel (FACE), out[2]=
// GetTorsoID (TORSO), out[3]=legs name-search (LEGS). PS2 cMiniFigSelect::PickMiniFigParts (0x31efe0) then
// feeds +0x00->PickHead / +0x04->PickFace / +0x08->PickTorso / +0x0c->PickLegs, consistent with the builder.
// The PC methods consuming head/face are 0x44f570 (PickHead) / 0x44f690 (PickFace) respectively -- now
// reflected in Minifigs.h (the earlier swapped attribution there was RESOLVED 2026-08-01 via the PS2 map).
struct sCharacterInfo {
    int head;    // +0x00  head part index  (GetHeadID)
    int face;    // +0x04  face part index  (head-copy / -1 / -2 sentinel)
    int torso;   // +0x08  torso part index (GetTorsoID)
    int legs;    // +0x0c  legs part index  (name-search)
};

#endif // LR2_CHARACTERINFO_H
