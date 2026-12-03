#ifndef LR2_NAMEENTRY_H
#define LR2_NAMEENTRY_H

// Name Entry.cpp — cNameEntry: the on-screen name-entry widget (a cMenuItem subclass with a character
// grid + cursor/selection state). PS2 oracle: Name Entry.cpp. PC cluster ~0x004243b0-0x00425560.
#include "MenuItems.h"   // canonical cMenuItem base (ctor 0x004196f0) + F()/VPTR() helpers

extern int vt_cNameEntry;   // 0x00530400  cNameEntry vtable (masked reloc)

struct cMouseControl;   // Mouse Control.cpp — the cursor hit-test helper (full view in NameEntry.cpp)

struct cNameEntry : cMenuItem {
    cNameEntry();   // 0x004243b0 (PS2 __ct__10cNameEntryFv 0x31f870)
    // find the char-grid cell (or special button, row 5) the mouse cursor is over; outputs -1/-1 if none.
    void GetMouseActiveChar(int &row, int &col, const cMouseControl *mouse);   // 0x00425480 (PS2 0x320ce0)
    // Tint the player's name text: red/blue when highlighted, white (0xffffffff) when not.
    void HighlightUnderString(int on);                                        // 0x00424d10 (PS2 0x320520)
    // Tint the char-grid cell (or special button) at the current cursor row/col @+0x1dc/+0x1e0.
    void HighlightActiveChars(int active);                                    // 0x00424c80 (PS2 0x320400)
};

#endif // LR2_NAMEENTRY_H
