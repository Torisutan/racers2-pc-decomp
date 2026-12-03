#ifndef LR2_MOUSECONTROL_H
#define LR2_MOUSECONTROL_H

// cMouseControl (Mouse Control.cpp / Control.cpp region) — the mouse-cursor input helper. Declared-only
// cross-TU view; its const hit-test methods emit clean masked relocs. Canonical home for the type — it was
// duplicated in LeagueTracks.h + NameEntry.cpp before 2026-07-25; both now include this.
#include "Point.h"    // sPoint -- the out-parameter type of GetCursorPosition

struct cTextString;   // Overlay.cpp value type — opaque pointer here
struct cOverlay;      // Overlay.cpp value type — opaque pointer here

struct cMouseControl {
    int  IsCursorWithinStringBounds(const cTextString *s) const;   // 0x004241a0
    int  IsCursorWithinOverlayBounds(const cOverlay *o) const;     // 0x00424220
    void SetCursorActive(int active);                              // 0x00424160
    // 0x00424130 -- ADDITIVE, non-virtual, so layout-inert. NAME AND SIGNATURE ARE ORACLE-ATTESTED:
    // LR2.MAP carries GetCursorPosition__13cMouseControlCFR6sPoint (Mouse Control.cpp), the class's
    // only sPoint& method that is const (SetCursorPosition takes const sPoint& and is non-const).
    // The body agrees from three directions: it writes two floats through the out-param, ends in
    // `ret 4` (one stack arg), and adds the pair of floats at 0x005619d0/0x005619d4 -- which the
    // oracle names CursorActivePointOffset in this same compiland.
    void GetCursorPosition(sPoint &out) const;                     // 0x00424130 [declared-only]
};

#endif // LR2_MOUSECONTROL_H
