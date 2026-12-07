// Lego Cheats.cpp — cLegoCheatDetector (button-sequence cheat-code detector). PS2 oracle: Lego Cheats.cpp /
// cLegoCheatDetector (LR2.MAP): Initialise, Clear, Update(cSecondaryControls*), StoreButtonPress(int,int),
// GetCurrentTimeInSeconds, CheckForCheatsActivated, ActivateCheat(eLegoCheats). Non-polymorphic (the button
// ring buffer occupies the object head @+0x00, so there is no vtable pointer).

#ifndef LR2_LEGOCHEATS_H
#define LR2_LEGOCHEATS_H

// One recorded button press: the button id, the player/pad, and the time it was pressed (0xc bytes).
struct sCheatButtonRec {
    int   button;   // +0x00
    int   player;   // +0x04
    float time;     // +0x08
};

struct cSecondaryControls;   // SecondaryControls.h — the multi-controller aggregator Update() polls

struct cLegoCheatDetector {
    sCheatButtonRec ring[0x14];   // +0x00..+0xef  (20-entry circular button-press history)
    int             head;         // +0xf0  oldest-valid index (-1 = empty)
    int             tail;         // +0xf4  write cursor
    // One [first record, terminator) range per cheat-code sequence (Initialise; PS2 0x372210 fills +0xf8/+0xfc
    // per 8-byte step). Names [inferred].
    struct sCheatRange { const sCheatButtonRec *start; const sCheatButtonRec *end; };
    sCheatRange     m_ranges[16];   // +0xf8
    unsigned int    activeCheats; // +0x178  one bit per cheat (toggled by the 9..13 group)

    // 0x004175d0 (PS2 Initialise__18cLegoCheatDetectorFv @0x00372210, 0x64). Seeds the 16 cheat-code
    // range slots that occupy padf8 and clears activeCheats. Additive non-virtual.
    void  Initialise();
    void  Clear();                                    // 0x00417630 (PS2 Clear__18cLegoCheatDetectorFv @0x00372280)
    // 0x00417640 (PS2 Update__18cLegoCheatDetectorFP18cSecondaryControls). The oracle's method list gives
    // the arg type, and the body proves it: the receiver of cSecondaryControls::IsControllerActive and
    // ::GetEdgeControlData is this pointer, unmodified.
    void  Update(cSecondaryControls *ctrls);
    void  StoreButtonPress(int button, int player);   // 0x00417700 (PS2 StoreButtonPress__18cLegoCheatDetectorFii)
    float GetCurrentTimeInSeconds();                  // 0x00434150 (PS2 GetCurrentTimeInSeconds__18cLegoCheatDetector; thiscall, st0)
    void  CheckForCheatsActivated();                  // 0x00417790 (declared-only, thiscall)
    // 0x004178a0 (PS2 ActivateCheat__18cLegoCheatDetectorF11eLegoCheats). Param kept `int`: the
    // eLegoCheats enumerators are not attested anywhere (same treatment as eDeviceType / eMapType).
    void  ActivateCheat(int cheat);
};

// The object the secondary manager hands out at +0x164, as this consumer calls it: a placeholder-virtual
// VIEW pinning only the two slots ActivateCheat invokes after a cheat takes effect (a refresh pair).
struct cCheatNotifyTarget {
    virtual void n0();  virtual void n1();  virtual void n2();  virtual void n3();
    virtual void n4();  virtual void n5();  virtual void n6();  virtual void n7();
    virtual void n8();  virtual void n9();  virtual void n10(); virtual void n11();
    virtual void n12();
    virtual void Refresh();        // slot 13 (vtable +0x34)
    virtual void Rebuild();        // slot 14 (vtable +0x38)  [inferred names]
};

#endif // LR2_LEGOCHEATS_H
