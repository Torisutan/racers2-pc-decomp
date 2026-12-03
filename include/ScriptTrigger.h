#ifndef LR2_SCRIPTTRIGGER_H
#define LR2_SCRIPTTRIGGER_H

#include "Object.h"   // cObject spine -- the real base teardown (cObject::ShutDownObject 0x004a2fe0)

// Script Trigger.cpp — cScriptTrigger object-registry factory (PS2 twin Script Trigger.cpp / cRegisterScriptTrigger). cRegisterScriptTrigger::MakeGameObj
// correlated to the PS2 factory by unique object size 0x188. Backend base.
struct sInitScriptTrigger;

// cEventList::Destroy(sFileName&) — a STATIC event-list member (__cdecl, no this) that removes the named
// event-list from the global registry. Declared-only view; the matcher masks the reloc. (PS2
// Destroy__10cEventListFR9sFileName; PC 0x0047f910.)
extern void cEventList_Destroy(void *fileName);   // 0x0047f910

struct cScriptTrigger {
    cScriptTrigger(sInitScriptTrigger &init);   // 0x47e8d0 [declared-only ctor; masked reloc]
    // 0x0047e9d0 (slot 4; PS2 InitialiseObject__14cScriptTriggerFv 0x2d6070) -- unless flagged out
    // (+0x8 bit 23), create the on-enter (+0x68 -> +0xe8) and fallback (+0xec -> +0x16c) event lists; then
    // the cObject base init; then three bitfield updates on the flags word at +0x8.
    void InitialiseObject();
    void ShutDownObject();       // 0x0047ea80 (slot 7): base teardown + destroy the two named event-lists
    void Activate();             // 0x0047ec70 (PS2 0x2d6420): activate the on-enter / fallback event list
    // 0x0047ed20 (PS2 Render__14cScriptTriggerFv 0x2d64f0) -- debug marker draw: only when the trigger has a
    // marker object (+0x17c) and the manager's flag bits 3/4 are both clear, take the trigger object's world
    // position, raise it by 3.0f, push it into the manager's marker object (+0x7c) at +0x10, and submit that
    // object to the renderer's draw list with the depth key from cRenderer::GetZOrder.
    void Render();               // 0x0047ed20
};
struct cRegisterScriptTrigger {
    void *MakeGameObj(int version, void *initData);   // 0x47ee00  new(0x188) + cScriptTrigger ctor
};

#endif // LR2_SCRIPTTRIGGER_H