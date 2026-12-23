#ifndef LR2_OBJECTCONTROLWORD_H
#define LR2_OBJECTCONTROLWORD_H

// cObjectControl -- the packed control word at the head of every spawn record (PS2 Object Control.cpp). Unified
// 15.12.2026 from four TU-local copies (ObjectControl, LegoBrickUtils, LegoCar, ScriptActor). Split out so that
// InitCObject.h can use it without the cObject spine. Parameter order: see the body in LegoBrickUtils.cpp.
struct cObjectControl {
    // Bit layout from the ctor (PC 0x00404150, PS2 0x002172b0), which stores every field in this order. Field names
    // [inferred], the same as cObject::m_control in Object.h (open item objcontrol-class).
    union {
        unsigned int m_flags;              // +0x00  the packed word
        struct {
            unsigned int active : 1;
            unsigned int flag1 : 1;
            unsigned int sleepUpdate : 1;
            unsigned int sleepRender : 1;
            unsigned int editorSleepAll : 1;
            unsigned int layer : 8;
            unsigned int flags13_20 : 8;
            unsigned int flag21 : 1;
            unsigned int flag22 : 1;
            unsigned int flag23 : 1;
            unsigned int flag24 : 1;
            unsigned int flag25 : 1;
            unsigned int flags26_27 : 2;
            unsigned int flags28_31 : 4;
        };
    };

    // Body: ObjectControlInline.h. The PS2 callers give only the first one or two arguments.
    cObjectControl(int p1, int p2 = 0, int p3 = 0, int p4 = 0, unsigned char p5 = 0,
                   int p6 = 0, unsigned char p7 = 0, int p8 = 0, int p9 = 0, int p10 = 0);   // 0x00404150

    unsigned int GetEditorSleepAll();   // 0x004a3140 (PS2 0x002165c0)
    void         SetEditorSleepAll(int sleep);   // LR2.MAP, unused; return type [inferred]
    void         FlipEditorSleepAll();   // LR2.MAP, unused; return type [inferred]
    void         AdjustStateForGame();  // 0x004a3150 (PS2 0x002165d0)
};

#endif // LR2_OBJECTCONTROLWORD_H
