#ifndef LR2_SOUNDENGINE_H
#define LR2_SOUNDENGINE_H

// Sound Engine.cpp, PC side: the concrete sound system and the player that streams one MS-ADPCM
// .wav file as background music. The player is PC-only; its names are [inferred].

#include <windows.h>

#include "SoundEffect.h"      // cSoundEffect
#include "String24.h"         // cPS2SoundEffect's two name members
#include "SoundInterface.h"

struct IDirectSound8;
struct IDirectSoundBuffer;
struct sStreamingMusicRing;   // decoded-sample ring header, allocated per file

// 0xb0 bytes. A worker thread refills the looping DirectSound buffer.
class cStreamingMusic {
public:
    cStreamingMusic(const char *path, int loop, IDirectSound8 *device);   // 0x004f13e0
    ~cStreamingMusic();                                                   // 0x004f1470

    int  OpenWaveFile(const char *path, int loop, IDirectSound8 *device); // 0x004f14e0
    int  CloseWaveFile();                                                 // 0x004f1800
    void ReleasePlaybackBuffer();                                         // 0x004f1bc0
    int  Stop();                                                          // 0x004f19b0
    void ChangeFile(const char *path);                                    // 0x004f1d10

    static DWORD WINAPI WorkerThread(void *music);                        // 0x004f1320

    HANDLE               m_file;               // +0x00
    HANDLE               m_extraFile;          // +0x04  closed with the file, never opened here
    unsigned int         m_filePosition;       // +0x08
    WAVEFORMATEX         m_format;             // +0x0c  the `fmt ` chunk
    unsigned short       m_samplesPerBlock;    // +0x1e  MS-ADPCM extension
    unsigned short       m_numCoefficients;    // +0x20
    short                m_coefficients[25];   // +0x22
    sStreamingMusicRing *m_ring;               // +0x54
    unsigned int         m_factSampleCount;    // +0x58
    unsigned int         m_dataOffset;         // +0x5c
    unsigned int         m_extraFormatSize;    // +0x60
    void                *m_extraFormat;        // +0x64
    unsigned int         m_dataSize;           // +0x68
    IDirectSound8       *m_device;             // +0x6c
    IDirectSoundBuffer  *m_buffer;             // +0x70
    unsigned int         m_bufferSize;         // +0x74
    unsigned int         m_chunkSize;          // +0x78
    volatile long        m_pendingChunks;      // +0x7c
    HANDLE               m_workerEvent;        // +0x80
    HANDLE               m_workerThread;       // +0x84
    DWORD                m_workerThreadId;     // +0x88
    unsigned int         m_playCursor;         // +0x8c
    volatile long        m_workerState;        // +0x90  shared with the worker; 1 keeps the worker out of the buffer
    int                  m_playing;            // +0x94
    int                  m_wasPlaying;         // +0x98
    int                  m_loop;               // +0x9c
    unsigned int         m_blockHeaderSize;    // +0xa0
    unsigned int         m_samplesPerBlockTwice; // +0xa4
    unsigned int         m_numBlocks;          // +0xa8
    unsigned int         m_numSamples;         // +0xac
};

typedef char StreamingMusicSizeCheck[(sizeof(cStreamingMusic) == 0xb0) ? 1 : -1];

// The three pools below. Only their sizes and destructors are known so far; the first class is PS2-attested, the
// names of the other two are [inferred].
// The ctor (PS2 __ct__15cPS2SoundEffectFv, Sound Engine.cpp) constructs two String24 members; on PC they sit at
// +0x4c/+0x64 (0x004b0340 `lea ecx,[esi+0x4c]` / `[esi+0x64]` -> String24::String24 0x004a2170), and the PC
// body then calls the defaulting method 0x004b03b0, which re-assigns both from a String24 temporary.
struct cPS2SoundEffect : cSoundEffect {
    cPS2SoundEffect();               // 0x004b0340
    virtual ~cPS2SoundEffect();      // 0x004b04c0
    void Reset();                    // 0x004b03b0 [inferred name] defaults every field (PC-only body)
    char     _unmodelled04[0x4c - 0x04];
    String24 m_name4c;               // +0x4c [inferred name; the PS2 ctor's first String24]
    String24 m_name64;               // +0x64 [inferred name; the PS2 ctor's second String24]
    char     _unmodelled7c[0xd8 - 0x7c];
};
typedef char cPS2SoundEffect_size[(sizeof(cPS2SoundEffect) == 0xd8) ? 1 : -1];

struct cSoundSample {
    ~cSoundSample();                 // 0x004b0a80
    char _unmodelled00[0x98];
};

struct cSoundListener {
    ~cSoundListener();               // 0x004b1000
    char  _unmodelled00[0x24];
    void *m_object;                  // +0x24  the game object that hears
    char  _unmodelled28[0x34 - 0x28];
};

// The DirectSound side, PC-only: an abstract class (vtable 0x00536f8c, every slot but the first pure) with one class
// for each kind of output. All names [inferred].
struct cSoundOutput {
    virtual ~cSoundOutput() {}                                                   // slot  0  0x004ef9b0
    virtual void Initialise(HWND window) = 0;                                    // slot  1
    virtual void Release() = 0;                                                  // slot  2
    virtual IDirectSoundBuffer *CreateBuffer(const void *wave, unsigned int flags) = 0;   // slot  3
    virtual void ReleaseBuffer(IDirectSoundBuffer **buffer) = 0;                 // slot  4
    virtual IDirectSoundBuffer *DuplicateBuffer(IDirectSoundBuffer *buffer) = 0; // slot  5
    virtual void ReleaseEffect(cPS2SoundEffect *effect) = 0;                     // slot  6
    virtual void UpdateListener() = 0;                                           // slot  7
    virtual unsigned int GetSampleRate(const void *wave, unsigned int unused) = 0;   // slot  8
    virtual int  Play(IDirectSoundBuffer *buffer, unsigned int loop) = 0;        // slot  9
    virtual int  Stop(IDirectSoundBuffer *buffer) = 0;                           // slot 10
    virtual int  IsPlaying(IDirectSoundBuffer *buffer) = 0;                      // slot 11
    virtual int  SetFrequency(IDirectSoundBuffer *buffer, int frequency) = 0;    // slot 12
    virtual int  Rewind(IDirectSoundBuffer *buffer) = 0;                         // slot 13
    virtual void UpdateEffect(cPS2SoundEffect *effect) = 0;                      // slot 14
};
extern cSoundOutput *gpSoundOutput;   // 0x00653124

// Where a sound's owner is, how fast it moves and which way it faces. Free functions, names [inferred].
struct Vector;
void GetSoundOwnerPosition(void *owner, Vector *position);                       // 0x004f11e0
void GetSoundOwnerVelocity(void *owner, Vector *velocity);                       // 0x004f1240
void GetSoundOwnerAxes(void *owner, Vector *right, Vector *up, Vector *front);   // 0x004f1270
void ReportDirectSoundError(HRESULT result, const char *text);                   // 0x005032f0

// 3D sound with a listener, vtable 0x00536f50.
struct cSoundOutput3D : cSoundOutput {
    cSoundOutput3D(HWND window);                                                 // 0x004ef930
    virtual ~cSoundOutput3D();                                                   // 0x004ef990, deleting 0x004ef970
    virtual void Initialise(HWND window);                                        // 0x004ef9d0
    virtual void Release();                                                      // 0x004efab0
    virtual IDirectSoundBuffer *CreateBuffer(const void *wave, unsigned int flags);   // 0x004efb20
    virtual void ReleaseBuffer(IDirectSoundBuffer **buffer);                     // 0x004efd30
    virtual IDirectSoundBuffer *DuplicateBuffer(IDirectSoundBuffer *buffer);     // 0x004f0e60
    virtual void ReleaseEffect(cPS2SoundEffect *effect);                         // 0x004efd60
    virtual void UpdateListener();                                               // 0x004f03b0
    virtual unsigned int GetSampleRate(const void *wave, unsigned int unused);   // 0x004efdd0
    virtual int  Play(IDirectSoundBuffer *buffer, unsigned int loop);            // 0x004f0ed0
    virtual int  Stop(IDirectSoundBuffer *buffer);                               // 0x004efe40
    virtual int  IsPlaying(IDirectSoundBuffer *buffer);                          // 0x004f0f20
    virtual int  SetFrequency(IDirectSoundBuffer *buffer, int frequency);        // 0x004efe80
    virtual int  Rewind(IDirectSoundBuffer *buffer);                             // 0x004f0fb0
    virtual void UpdateEffect(cPS2SoundEffect *effect);                          // 0x004efee0

    IDirectSound8                 *m_device;          // +0x04
    IDirectSoundBuffer            *m_primaryBuffer;   // +0x08
    int                            m_status;          // +0x0c
    int                            m_unk10;           // +0x10
    struct IDirectSound3DListener *m_listener;        // +0x14
    int                            m_unk18;           // +0x18
    int                            m_unk1c;           // +0x1c
    int                            m_unk20;           // +0x20
};

// Plain stereo, vtable 0x00536fcc.
struct cSoundOutputStereo : cSoundOutput {
    cSoundOutputStereo(HWND window);                                             // 0x004f04e0
    virtual ~cSoundOutputStereo();                                               // 0x004f0530, deleting 0x004f0510
    virtual void Initialise(HWND window);                                        // 0x004f0550
    virtual void Release();                                                      // 0x004f0690
    virtual IDirectSoundBuffer *CreateBuffer(const void *wave, unsigned int flags);   // 0x004f0c50
    virtual void ReleaseBuffer(IDirectSoundBuffer **buffer);                     // 0x004efd30 (folded)
    virtual IDirectSoundBuffer *DuplicateBuffer(IDirectSoundBuffer *buffer);     // 0x004f0e60
    virtual void ReleaseEffect(cPS2SoundEffect *effect);                         // 0x004f06c0
    virtual void UpdateListener();                                               // 0x004038d0 (folded, empty)
    virtual unsigned int GetSampleRate(const void *wave, unsigned int unused);   // 0x004efdd0 (folded)
    virtual int  Play(IDirectSoundBuffer *buffer, unsigned int loop);            // 0x004f0ed0
    virtual int  Stop(IDirectSoundBuffer *buffer);                               // 0x004f06f0
    virtual int  IsPlaying(IDirectSoundBuffer *buffer);                          // 0x004f0f20
    virtual int  SetFrequency(IDirectSoundBuffer *buffer, int frequency);        // 0x004f0f50
    virtual int  Rewind(IDirectSoundBuffer *buffer);                             // 0x004f0fb0
    virtual void UpdateEffect(cPS2SoundEffect *effect);                          // 0x004f0730

    IDirectSound8      *m_device;          // +0x04
    IDirectSoundBuffer *m_primaryBuffer;   // +0x08
    int                 m_status;          // +0x0c
};

// The concrete class the PAL MAP calls cPS2SoundInterface; 0x2a624 bytes on the PC. Only the music
// members are modelled so far.
struct cPS2SoundInterface : cSoundInterface {
    virtual ~cPS2SoundInterface();             // 0x004af430, deleting destructor 0x004af410
    void ReleaseEffects();                     // 0x004b0300 [inferred]
    void ReleaseSamples();                     // 0x004b07e0 [inferred]
    void StopMusic();                          // 0x004eec30 [inferred]
    int  HasListeners();                       // 0x004b0f90 [inferred]
    void StopStreamingMusic();                 // 0x004ef520 [inferred]
    void ReleaseStreamingMusic();              // 0x004ef5c0 [inferred]

    char             _unmodelled04[0x3c - 0x04];
    cPS2SoundEffect  m_effects[0x200];         // +0x0003c
    cSoundSample     m_samples[0x100];         // +0x1b03c
    char             _unmodelled2483c[0x24868 - 0x2483c];
    int              m_musicStarted;           // +0x24868
    int              m_useStreamingMusic;      // +0x2486c
    int              m_musicCreated;           // +0x24870
    char             _unmodelled24874[0x249f4 - 0x24874];
    cStreamingMusic *m_music;                  // +0x249f4
    char             _unmodelled249f8[0x249fc - 0x249f8];
    cSoundListener   m_listeners[8];           // +0x249fc
    int              m_numListeners;           // +0x24b9c
    char             _unmodelled24ba0[0x2a624 - 0x24ba0];
};

typedef char SoundInterfaceSizeCheck[(sizeof(cPS2SoundInterface) == 0x2a624) ? 1 : -1];

// The lazily-built sound system singleton [inferred names].
extern void *g_soundInit;         // 0x00653128  (cached FUN_004ee6d0 result)
extern cSoundInterface *g_soundSystem;   // 0x0065312c  (the singleton; 0 until first init)

#endif // LR2_SOUNDENGINE_H
