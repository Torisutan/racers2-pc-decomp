#ifndef LR2_SOUNDENGINE_H
#define LR2_SOUNDENGINE_H

// Sound Engine.cpp, PC side: the concrete sound system and the player that streams one MS-ADPCM
// .wav file as background music. The player is PC-only; its names are [inferred].

#include <windows.h>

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

// The concrete class the PAL MAP calls cPS2SoundInterface; 0x2a624 bytes on the PC. Only the music
// members are modelled so far.
struct cPS2SoundInterface : cSoundInterface {
    void StopStreamingMusic();                 // 0x004ef520 [inferred]
    void ReleaseStreamingMusic();              // 0x004ef5c0 [inferred]

    char             _unmodelled04[0x24868 - 0x04];
    int              m_musicStarted;           // +0x24868
    int              m_useStreamingMusic;      // +0x2486c
    int              m_musicCreated;           // +0x24870
    char             _unmodelled24874[0x249f4 - 0x24874];
    cStreamingMusic *m_music;                  // +0x249f4
    char             _unmodelled249f8[0x2a624 - 0x249f8];
};

typedef char SoundInterfaceSizeCheck[(sizeof(cPS2SoundInterface) == 0x2a624) ? 1 : -1];

#endif // LR2_SOUNDENGINE_H
