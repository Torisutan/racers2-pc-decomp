#ifndef LR2_POSTRACE_H
#define LR2_POSTRACE_H

// Post Race.cpp -- cPostRaceInfo : cMenuItem, the post-race results widget (PS2 methods @0x00355d10..
// 0x00356160: ctor, Initialise, ShutDown, Begin(int,const sPoint&), End, SetClipWindow, FindMenuItemBounds).
// No PC method is reconstructed yet; this header exists so cMenuManager::CreateUbiquitousMenuItems can
// `new cPostRaceInfo()` the real class (it used to be the Menu.cpp-local view cUbiqItemC).

#include "MenuItems.h"   // cMenuItem base (0x48 bytes, polymorphic)

struct cPostRaceInfo : cMenuItem {
    // +0x48: SIX cTextString* -- ctor zeroes all six (PC rep stosd count 6 from +0x48; PS2 0x00355d10 pair
    // loop), End (PS2 0x00356070) Free()s and nulls each, top down, then chains cMenuItem::End.
    cTextString *m_texts[6];     // +0x48..+0x5f   roles per index unattested
    cPostRaceInfo();             // 0x00426430 (PS2 __ct__13cPostRaceInfoFv 0x00355d10)  [declared-only]
};

// Attested size: `push 0x60; call operator new` in cMenuManager::CreateUbiquitousMenuItems 0x0041c750.
typedef char _chk_postraceinfo_size[(sizeof(cPostRaceInfo) == 0x60) ? 1 : -1];

#endif // LR2_POSTRACE_H
