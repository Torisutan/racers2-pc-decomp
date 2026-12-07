#ifndef LR2_SOUNDINTERFACE_H
#define LR2_SOUNDINTERFACE_H

// Sound Engine.cpp — cSoundInterface, the game's sound-system singleton (a polymorphic interface).
// PS2 oracle: cSoundInterface (Sound Engine.cpp / Secondaries.cpp / Sound Engine External.cpp), with
// GetSoundSystem(int) the lazy singleton getter (PS2 0x002cdf70 / PC FUN_004af2f0). The live instance
// is g_soundSystem @0x0065312c.
//
// SPINE HEADER: previously defined 4x as cSoundInterface — GameControl.h (placeholder view calling
// Stop @ slot 24), AppMainLoop.cpp (placeholder view calling UpdateSound @ slot 7), RaceControl.h and
// SoundEngine.cpp (the static getter). Unified here as ONE placeholder-virtual view whose ONLY pinned
// slots are the ones consumers actually vcall — the rest are masked-reloc padding so the slot INDEX of
// each real call stays exact. Slot indices verified from the consumer call sites:
//   slot  7  (vtable +0x1c) = UpdateSound(unsigned int)   — AppMainLoop per-frame tick
//   slot 24  (vtable +0x60) = Stop()                       — GameControl teardown
// (Other views of the SAME singleton — cSoundSystem::FadeOut/Restart, cObjSoundSys::StopObjectSound —
// are separately-named per-TU structs, NOT part of this type; the getter is cast to them where needed.)
struct sInitSoundEffect;
struct cSoundEffect;
struct String24;

struct cSoundInterface {
    virtual void vp00(); virtual void vp01(); virtual void vp02(); virtual void vp03();
    virtual void vp04(); virtual void vp05(); virtual void vp06();
    virtual void UpdateSound(unsigned int frames);   // slot 7  (vtable +0x1c)
    virtual void vp08(); virtual void vp09();
    virtual void MasterSetReverb(float a, float b);  // slot 10 (+0x28): PS2 vtable entry 0x0039d300 -> MasterSetReverb__18cPS2SoundInterfaceFff
    virtual void MasterPauseSounds(int pause);      // slot 11 (+0x2c), PAL vtable entry 0x0039d304
    virtual void MasterStopSounds(float fade, int mode);  // slot 12 (+0x30): PAL vtable 0x0039d308 -> MasterStopSounds__18cPS2SoundInterfaceFfi
    virtual void SfxAddSound(sInitSoundEffect *init, void *owner, unsigned int flags); // slot 13, PAL 0x2ce300
    virtual void UpLoadAllSounds();                  // slot 14 (+0x38): PS2 cPS2SoundInterface slot 14 (LoadFoyer vt+0x40)
    virtual void SfxRemoveSound(cSoundEffect *sound);  // slot 15 (+0x3c): PAL vtable 0x0039d314 -> SfxRemoveSound__18cPS2SoundInterfaceFP12cSoundEffect
    virtual void SfxRemoveAllFromObj(void *obj);       // slot 16 (+0x40): PAL vtable 0x0039d318 -> SfxRemoveAllFromObj__18cPS2SoundInterfaceFPv
    virtual cSoundEffect *SfxGetSound(void *owner, String24 *name); // slot 17, PAL 0x2ce730
    virtual void vp18(); virtual void vp19();
    virtual void vp20(int a);                        // slot 20 (+0x50): bonus-game Restart passes 2 (PS2 vcall +0x58, arg 2)
    virtual void vp21(); virtual void vp22(); virtual void vp23();
    virtual void Stop();                             // slot 24 (vtable +0x60)
    virtual void vp25(); virtual void vp26(); virtual void vp27(); virtual void vp28();
    virtual void ListenerRemove(void *listener);     // slot 29 (+0x74): PS2 vtable entry 0x0039d34c -> ListenerRemove__18cPS2SoundInterfaceFPv

    static cSoundInterface *GetSoundSystem(int quality);   // FUN_004af2f0 (PS2 0x002cdf70) — singleton getter
    static int GetReverbType();                            // 0x0043dcd0 (PS2 0x356fb0) — impl in cReverbArea.cpp
};

#endif // LR2_SOUNDINTERFACE_H
