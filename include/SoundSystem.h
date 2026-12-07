#ifndef LR2_SOUNDSYSTEM_H
#define LR2_SOUNDSYSTEM_H

// cSoundSystem [inferred] — the low-level sound device (returned by cSoundInterface::GetSoundSystem,
// FUN_004af2f0). Placeholder-virtual VIEW: only the slots consumers actually vcall are pinned; the rest
// are dummy padding so each real call's slot INDEX stays exact. NOT IN ORACLE (a param/return-only type,
// no attested methods) -> [inferred], dedicated header. Consumers cast a cSoundInterface* to cSoundSystem*
// (RaceControl) or take it from GetSoundSystem(int) (BonusGames) and vcall a pinned slot.
struct cSoundSystem {
    virtual void sv0();  virtual void sv1();  virtual void sv2();  virtual void sv3();
    virtual void sv4();  virtual void sv5();  virtual void sv6();  virtual void sv7();
    virtual void sv8();  virtual void sv9();  virtual void sv10(); virtual void sv11();
    virtual void sv12(); virtual void sv13(); virtual void sv14();
    virtual void SfxRemoveSound(struct cSoundEffect *sound);   // slot 15 (vtable offset 0x3c) -- stop one emitter
    virtual void sv16(); virtual void sv17(); virtual void sv18(); virtual void sv19();
    virtual void FadeOut(int mode);          // slot 20 (vtable offset 0x50)
};

#endif // LR2_SOUNDSYSTEM_H
