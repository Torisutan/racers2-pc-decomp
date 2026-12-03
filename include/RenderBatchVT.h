#ifndef LR2_RENDERBATCHVT_H
#define LR2_RENDERBATCHVT_H

// cRenderBatchVT — a placeholder-virtual VIEW of cRenderer's primary vtable, covering only the three
// slots the particle/quad BATCH-DRAW template vcalls by byte offset. Every *::RenderDirectly in the game
// is built from these three calls:
//
//     SetBatchMode(5);                       // slot 73  -> +0x124   open the batch
//     BeginBatch(tex, mode, a, b);           // slot 81  -> +0x144   bind a texture/material
//     DrawItem(quad);  ... per live quad     // slot 82  -> +0x148
//     SetBatchMode(6);                       // slot 73  -> +0x124   close the batch
//
// On PC these go straight through gpRenderer's vptr; the PS2 twin hops through a sub-object at +0x4f8
// and uses slot+8 for each (0x12c/0x14c/0x150 -> 0x124/0x144/0x148) — the documented PS2 = PC + 8 rule.
//
// SPINE HEADER. This was originally `cWFRendererVT`, a view private to Waterfalls.h. A binary-wide scan
// of the cached disasm for `call dword ptr [reg+0x124/0x144/0x148]` found 21 distinct call-site clusters
// across at least 10 TUs (foyer, award, snow, effects x3, explosion x2, weapons, waterfalls x2, render),
// so the view is promoted here rather than copied per TU. Two of those sites are byte-matched
// (cWaterFall::RenderDirectly 0x004cfcf0, cSteamPoint::RenderDirectly 0x004d0940); the rest are unmined.

struct cRenderBatchVT {
    virtual void p00();  virtual void p01();  virtual void p02();  virtual void p03();
    virtual void p04();  virtual void p05();  virtual void p06();  virtual void p07();
    virtual void p08();  virtual void p09();  virtual void p10();  virtual void p11();
    virtual void p12();  virtual void p13();  virtual void p14();  virtual void p15();
    virtual void p16();  virtual void p17();  virtual void p18();  virtual void p19();
    virtual void p20();  virtual void p21();  virtual void p22();  virtual void p23();
    virtual void p24();  virtual void p25();  virtual void p26();  virtual void p27();
    virtual void p28();  virtual void p29();  virtual void p30();  virtual void p31();
    virtual void p32();  virtual void p33();  virtual void p34();  virtual void p35();
    virtual void p36();  virtual void p37();  virtual void p38();  virtual void p39();
    virtual void p40();  virtual void p41();  virtual void p42();  virtual void p43();
    virtual void p44();  virtual void p45();  virtual void p46();  virtual void p47();
    virtual void p48();  virtual void p49();  virtual void p50();  virtual void p51();
    virtual void p52();  virtual void p53();  virtual void p54();  virtual void p55();
    virtual void p56();  virtual void p57();  virtual void p58();  virtual void p59();
    virtual void p60();  virtual void p61();  virtual void p62();  virtual void p63();
    virtual void p64();  virtual void p65();  virtual void p66();  virtual void p67();
    virtual void p68();  virtual void p69();  virtual void p70();  virtual void p71();
    virtual void p72();
    virtual void SetBatchMode(int mode);                              // slot 73 -> +0x124
    virtual void p74();  virtual void p75();  virtual void p76();  virtual void p77();
    virtual void p78();  virtual void p79();  virtual void p80();
    virtual void BeginBatch(int handle, int mode, float a, float b);  // slot 81 -> +0x144
    virtual void DrawItem(int item);                                  // slot 82 -> +0x148
};

#endif // LR2_RENDERBATCHVT_H
