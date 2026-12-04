#ifndef LR2_SECONDARYEFFECTSMANAGER_H
#define LR2_SECONDARYEFFECTSMANAGER_H

#include "Object.h"

struct cEffectScreenFades;

// PAL cGameManager::InitialiseObject copies the control word and both String24s.
struct sInitSecondaryEffectsManager : sInitCObject {
    sInitSecondaryEffectsManager(const sInitCObject &base) : sInitCObject(base) {}
};

class cSecondaryEffectsManager : public cObject {
public:
    cSecondaryEffectsManager(sInitSecondaryEffectsManager *init);
    virtual ~cSecondaryEffectsManager();

    // PC vtable 0x00533024, PAL 0x003a09b0.
    virtual void objSlot4();             // InitialiseObject
    virtual int objSlot5() { return 0; } // ReInitialisable
    virtual int objSlot6(float dt);      // UpdateObject
    virtual void objSlot7();             // ShutDownObject
    virtual void objSlot12();            // Render

    cEffectScreenFades *m_effect;        // +0x58 [inferred member name]
};

typedef char cSecondaryEffectsManager_size_is_0x5c[(sizeof(cSecondaryEffectsManager) == 0x5c) ? 1 : -1];

#endif // LR2_SECONDARYEFFECTSMANAGER_H
