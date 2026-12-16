#ifndef LR2_OBJECTCONTROLWORD_H
#define LR2_OBJECTCONTROLWORD_H

// cObjectControl -- the packed control word at the head of every spawn record (PS2 Object Control.cpp). Unified
// 15.12.2026 from four TU-local copies (ObjectControl, LegoBrickUtils, LegoCar, ScriptActor). Split out so that
// InitCObject.h can use it without the cObject spine. Parameter order: see the body in LegoBrickUtils.cpp.
struct cObjectControl {
    unsigned int m_flags;   // +0x00  bit 4 = editor-sleep-all

    cObjectControl(int p1, int p2, int p3, int p4, unsigned char p5,
                   int p6, unsigned char p7, int p8, int p9, int p10);   // 0x00404150

    unsigned int GetEditorSleepAll();   // 0x004a3140 (PS2 0x002165c0)
    void         AdjustStateForGame();  // 0x004a3150 (PS2 0x002165d0)
};

#endif // LR2_OBJECTCONTROLWORD_H
