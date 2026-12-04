#ifndef LR2_NETWORKMENU_H
#define LR2_NETWORKMENU_H

// Network menu.cpp -- cLobbyDetailsDisplay : cMenuItem, the network-lobby race-details widget (PS2 methods
// @0x0032cdf0..0x0032dc20: ctor, Initialise, ShutDown, Begin(int,const sPoint&,eLobbyDetailsMode), End,
// Update, FindRaceDetailsTabBounds, FindMenuItemBounds). No PC method is reconstructed yet; this header
// exists so cMenuManager::CreateSecondaryOnlyMenuItems can `new cLobbyDetailsDisplay()` the real class.

#include "MenuItems.h"   // cMenuItem base (0x48 bytes, polymorphic)

struct cLobbyDetailsDisplay : cMenuItem {
    // +0x48..+0x53: neither the ctor nor End touches these 12 bytes. TODO: model from Begin (PS2 0x0032ce70,
    // the eLobbyDetailsMode arg) before any body reads them; nothing reconstructed does yet.
    char         _unk48[0x54 - 0x48];
    // +0x54: TWELVE cTextString* -- ctor zeroes all twelve (PC rep stosd count 0xc from +0x54; PS2 0x0032cdf0
    // pair loop to 0xc), End (PS2 0x0032d480) Free()s and nulls each, top down.
    cTextString *m_texts[12];    // +0x54..+0x83
    cOverlay    *m_overlay;      // +0x84  ctor 0; End (PS2) Free()s it first
    cLobbyDetailsDisplay();      // 0x004258d0 (PS2 __ct__20cLobbyDetailsDisplayFv 0x0032cdf0)  [declared-only]
};

// Attested size: `push 0x88; call operator new` before each of the three ctor calls in
// cMenuManager::CreateSecondaryOnlyMenuItems 0x0041c890.
typedef char _chk_lobbydetails_size[(sizeof(cLobbyDetailsDisplay) == 0x88) ? 1 : -1];

#endif // LR2_NETWORKMENU_H
