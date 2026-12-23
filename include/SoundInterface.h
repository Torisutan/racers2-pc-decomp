#ifndef LR2_SOUNDINTERFACE_H
#define LR2_SOUNDINTERFACE_H

// Sound Engine.cpp — cSoundInterface, the game's sound-system singleton (a polymorphic interface).
// PS2 oracle: cSoundInterface (Sound Engine.cpp / Secondaries.cpp / Sound Engine External.cpp), with
// GetSoundSystem(int) the lazy singleton getter (PS2 0x002cdf70 / PC FUN_004af2f0). The live instance
// is g_soundSystem @0x0065312c.
//
// THE VTABLE IS ORACLE-NAMED (2026-12-10): every slot below is read off the PAL cPS2SoundInterface::__vt
// (LR2.MAP 0x0039D2D0, 0xB0 bytes; first two words are the PS2 header, so PS2 word N = PC slot N-2) and
// matched to the PC call sites that pin slots 1-3, 7, 10-17, 20, 24, 29. Parameter types are the mangled
// PAL signatures. Was a positional placeholder view (vpNN) plus nine per-TU views of the same singleton.
struct sInitSoundEffect;
struct cSoundEffect;
struct String24;
struct sFileName;
struct cObject;
struct Vector;

struct cSoundInterface {
    enum SoundQuality { SoundQuality_unreconstructed };   // cSoundInterface::SoundQuality (enumerators not attested)

    virtual ~cSoundInterface() {}                                            // slot  0
    virtual void Suspend();                                                  // slot  1 (+0x04)
    virtual int  IsSuspended();                                              // slot  2 (+0x08)
    virtual void Restore();                                                  // slot  3 (+0x0c)
    virtual void GetQuality(SoundQuality &q);                                // slot  4 (+0x10)
    virtual void SetQuality(SoundQuality q);                                 // slot  5 (+0x14)
    virtual void CreateSoundSample();                                        // slot  6 (+0x18)
    virtual void UpdateSoundSystem(int frames);                              // slot  7 (+0x1c)
    virtual void MasterSetVolume(float left, float right);                   // slot  8 (+0x20)
    virtual void MasterGetVolume(float &left, float &right);                 // slot  9 (+0x24)
    virtual void MasterSetReverb(float a, float b);                          // slot 10 (+0x28)
    virtual void MasterPauseSounds(int pause);                               // slot 11 (+0x2c)
    virtual void MasterStopSounds(float fade, int mode);                     // slot 12 (+0x30)
    virtual void SfxAddSound(sInitSoundEffect *init, void *owner, unsigned int flags);  // slot 13 (+0x34)
    virtual void UpLoadAllSounds();                                          // slot 14 (+0x38)
    virtual void SfxRemoveSound(cSoundEffect *sound);                        // slot 15 (+0x3c)
    virtual void SfxRemoveAllFromObj(void *obj);                             // slot 16 (+0x40)
    virtual cSoundEffect *SfxGetSound(void *owner, String24 *name);          // slot 17 (+0x44)
    virtual int  GetSoundStatus(int which);                                  // slot 18 (+0x48)
    virtual void SetCacheSizes(unsigned int a, unsigned int b, unsigned int c);  // slot 19 (+0x4c)
    virtual void FlushCache(unsigned int mode);                              // slot 20 (+0x50)
    virtual void SetFileRootPath(const char *path);                          // slot 21 (+0x54)
    virtual void CdSetStreamingMusic(const sFileName &file, int loop);       // slot 22 (+0x58)
    virtual void CdPlayTrack(int track);                                     // slot 23 (+0x5c)
    virtual void CdStopTrack();                                              // slot 24 (+0x60)
    virtual void CdPauseTrack(int pause);                                    // slot 25 (+0x64)
    virtual void CdSetVol(float left, float right);                          // slot 26 (+0x68)
    virtual void CdGetVol(float &left, float &right);                        // slot 27 (+0x6c)
    virtual void ListenerAdd(const String24 *name, void *listener);          // slot 28 (+0x70)
    virtual void ListenerRemove(void *listener);                             // slot 29 (+0x74)
    virtual void ListenerPause(void *listener, int pause);                   // slot 30 (+0x78)
    virtual void ListenerReverb(void *listener, int reverb);                 // slot 31 (+0x7c)
    virtual void ListenerVol(void *listener, float left, float right);       // slot 32 (+0x80)
    virtual void StreamingSFXInit(char *name, int a, int b);                 // slot 33 (+0x84)
    virtual void StreamingSFXVol(float vol);                                 // slot 34 (+0x88)
    virtual void StreamingSFXPlay(int a, int b);                             // slot 35 (+0x8c)
    virtual void StreamingSFXStop(int a);                                    // slot 36 (+0x90)
    virtual void StreamingSFXShutDown();                                     // slot 37 (+0x94)
    virtual void StreamingSFXMainLoop();                                     // slot 38 (+0x98)
    virtual void MediaStreamInit(void *p);                                   // slot 39 (+0x9c)
    virtual void MediaStreamShutdown();                                      // slot 40 (+0xa0)
    virtual void MediaStreamSample(unsigned char *buf, int a, int b);        // slot 41 (+0xa4)

    static cSoundInterface *GetSoundSystem(int quality);   // FUN_004af2f0 (PS2 0x002cdf70) — singleton getter
    static int GetReverbType();                            // 0x0043dcd0 (PS2 0x356fb0) — impl in cReverbArea.cpp

    // Sound Engine External.cpp: where the object that makes or hears a sound is, how fast it moves, which way it faces.
    // PS2 names; the PS2 build passes SPU_VECTOR where this one has a Vector.
    static cObject *ObjectGetFromName(String24 name);                                      // 0x004f11a0
    static int  ObjectHasPhysics(void *object);                                            // 0x004f11c0
    static void ObjectGetPositionVector(void *object, Vector *position);                   // 0x004f11e0
    static void ObjectGetVelocityVector(void *object, Vector *velocity);                   // 0x004f1240
    static void ObjectGetOrientMat(void *object, Vector *right, Vector *up, Vector *front);   // 0x004f1270
    static float GetSecondsPerFrame();                                                     // 0x004f12e0
    static void ObjectGetDirectionVector(void *, Vector *);             // LR2.MAP, no PC body identified; return type [inferred]
    static int ObjectIsMobile(void *);                                  // LR2.MAP, no PC body identified; return type [inferred]
};

void ShutdownSoundSystem();   // 0x004af360 [inferred]: the engine's shutdown and the CRT's atexit both call it

#endif // LR2_SOUNDINTERFACE_H
