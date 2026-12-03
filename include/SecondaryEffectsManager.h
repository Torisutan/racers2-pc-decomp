#ifndef LR2_SECONDARYEFFECTSMANAGER_H
#define LR2_SECONDARYEFFECTSMANAGER_H

#include "Object.h"   // cObject spine -- the real base methods (InitialiseObject 0x004a2f10 / ShutDownObject 0x004a2fe0)

// Secondary Effects Manager.cpp — cSecondaryEffectsManager: owns one effect object (@+0x58).
// PS2 oracle: Secondary Effects Manager.cpp (0x35d990-0x35db48). PC cluster 0x00478f30-0x00479120,
// ctor 0x478f30 (vtable set by ctor). Anchored via "SecondaryFX Manager" name @0x53e524 -> factory
// 0x407adf -> ctor CALL 0x478f30. Only the clean Init/ShutDown virtuals reconstructed.

// The effect's owned overlay @+4 was modelled here as cSFXOverlay, a duplicate mangled name for
// cOverlay::Free (alias collapse 2026-07-30).
#include "Overlay.h"   // cOverlay (Free 0x004b2e00) -- spine owner

// 0x18-byte effect object; +0x14 scale inits to 1.0f; Init() (0x40b340) clears its bits (this=e).
// ShutDown body is at 0x478d00 (callers reach it via the 0x478be0 jmp thunk).
struct sEffect { int a; int b; int pad[3]; float scale; void Init(); void ShutDown();
                 // 0x00478d20, immediately after ShutDown 0x00478d00 (which ends 0x00478d18).
                 // cSecondaryEffectsManager::UpdateObject forwards its frame time straight to it.
                 // [NAME UNATTESTED -- address-based on purpose: 0x00478d20 has no row and no oracle
                 //  line, and the call is a masked reloc so a wrong-but-plausible name would be
                 //  invisible to the matcher.]
                 void Update_478d20(float dt); };  // Init 0x40b340, ShutDown 0x478d00

// (the base InitialiseObject 0x004a2f10 is reached through the cObject spine, Object.h)
extern void* operator new(unsigned int size);   // 0x004a4190
extern void  operator delete(void* p);           // 0x004a41b0

class cSecondaryEffectsManager : public cObject {
public:
    sEffect *m_effect;         // +0x58  the owned 0x18-byte effect (cEffectScreenFades); 03.12.2026
    void InitialiseObject();   // 0x00478f90
    void ShutDownObject();     // 0x00478fe0
    int  UpdateObject(float dt);  // 0x00479010, 0x15 bytes
    void  RealDtor();          // 0x00478f80  ~cSecondaryEffectsManager() (stores vtable 0x533024 + cObject base 0x4a2ed0)
    void *ScalarDeletingDtor(char flags); // 0x00478f60  ??_G scalar deleting dtor (vtable slot 0)
};

#endif // LR2_SECONDARYEFFECTSMANAGER_H
