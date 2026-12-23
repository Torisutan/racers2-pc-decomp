// StreamingMusic.cpp [inferred file name] -- the player that streams one MS-ADPCM .wav file (PC only). Its .obj is
// 0x004f1300..0x004f20e2, between its own start-up code and that of the commentary player at 0x004f20f0.
#include "SoundEngine.h"
#include "DustPuffs.h"          // Fatal
#include <mmreg.h>            // WAVE_FORMAT_ADPCM
#include <dsound.h>
#include <stdlib.h>
#include <string.h>
#include "CommentaryStream.h"
#include "MathsConstants.h"     // TWO_PI: this compiland's copy is 0x006e4808

// OG 0x004f1320
DWORD WINAPI cStreamingMusic::WorkerThread(void *music)
{
    if (music)
        return RunWorker((cStreamingMusic *)music, music);
    return 0;
}

// Refills the buffer each time DirectSound signals, until a WM_QUIT comes in. (OG 0x004f1340)
DWORD WINAPI cStreamingMusic::RunWorker(cStreamingMusic *music, void *unused)
{
    MSG msg;
    int quit = 0;
    do {
        switch (MsgWaitForMultipleObjects(1, &music->m_workerEvent, FALSE, INFINITE, QS_ALLEVENTS)) {
        case WAIT_OBJECT_0:
            if (music->m_playing == 1)
                music->FillBuffer(2);
            break;
        case WAIT_OBJECT_0 + 1:
            while (PeekMessage(&msg, 0, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT)
                    quit = 1;
            }
            break;
        }
    } while (quit == 0);
    return 0;
}

// OG 0x004f13e0
cStreamingMusic::cStreamingMusic(const char *path, int loop, IDirectSound8 *device)
{
    m_file = INVALID_HANDLE_VALUE;
    m_extraFile = 0;
    m_ring = 0;
    m_extraFormatSize = 0;
    m_extraFormat = 0;
    m_device = 0;
    m_buffer = 0;
    m_workerEvent = 0;
    m_workerThread = 0;
    m_workerState = 1;   // the worker stays out until OpenWaveFile has finished
    m_workerEvent = CreateEvent(0, FALSE, FALSE, 0);
    m_workerThread = CreateThread(0, 0, WorkerThread, this, 0, &m_workerThreadId);
    SetThreadPriority(m_workerThread, THREAD_PRIORITY_HIGHEST);
    OpenWaveFile(path, loop, device);
}

// Closes the file, then asks the worker to quit and waits for it. (OG 0x004f1470)
cStreamingMusic::~cStreamingMusic()
{
    CloseWaveFile();
    if (m_workerThread) {
        PostThreadMessage(m_workerThreadId, WM_QUIT, 0, 0);
        WaitForSingleObject(m_workerThread, INFINITE);
        CloseHandle(m_workerThread);
        m_workerThread = 0;
    }
    if (m_workerEvent) {
        CloseHandle(m_workerEvent);
        m_workerEvent = 0;
    }
}

// Reads the headers of an MS-ADPCM .wav file and sets up the block buffer and the DirectSound buffer. (OG 0x004f14e0)
int cStreamingMusic::OpenWaveFile(const char *path, int loop, IDirectSound8 *device)
{
    const int FORMAT_SIZE = 0x34;   // the ADPCM format: m_format up to m_bufferFormat
    int found = 0;                  // 1 = format, 2 = data
    DWORD chunkId;
    DWORD riffSize;
    DWORD chunkSize;

    m_file = CreateFile(path, GENERIC_READ, 0, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, 0);
    if (m_file == INVALID_HANDLE_VALUE)
        return 0;
    m_filePosition = 0;
    Read(&chunkId, sizeof(chunkId));
    if (chunkId != mmioFOURCC('R', 'I', 'F', 'F'))
        return 0;
    Read(&riffSize, sizeof(riffSize));
    Read(&chunkId, sizeof(chunkId));
    if (chunkId != mmioFOURCC('W', 'A', 'V', 'E'))
        return 0;

    while (Read(&chunkId, sizeof(chunkId))) {
        switch (chunkId) {
        case mmioFOURCC('f', 'a', 'c', 't'):
            Read(&chunkSize, sizeof(chunkSize));
            if (chunkSize == sizeof(m_factSampleCount))
                Read(&m_factSampleCount, chunkSize);
            else
                Skip(chunkSize);
            break;
        case mmioFOURCC('d', 'a', 't', 'a'):
            Read(&m_dataSize, sizeof(m_dataSize));
            if (m_format.wFormatTag == WAVE_FORMAT_ADPCM && m_dataSize % 2 != 0)
                m_dataSize++;
            m_dataOffset = m_filePosition;
            found |= 2;
            if (found != 3)
                Skip(m_dataSize);
            break;
        case mmioFOURCC('f', 'm', 't', ' '):
            Read(&chunkSize, sizeof(chunkSize));
            if (chunkSize > sizeof(WAVEFORMAT)) {
                ClearBlock(&m_format, FORMAT_SIZE);
                if (chunkSize < FORMAT_SIZE) {
                    Read(&m_format, chunkSize);
                    m_extraFormatSize = 0;
                } else {
                    Read(&m_format, FORMAT_SIZE);
                    m_extraFormatSize = chunkSize - FORMAT_SIZE;
                }
                if (m_extraFormatSize > 0) {
                    m_extraFormat = GlobalAlloc(GMEM_FIXED, m_extraFormatSize);
                    if (m_extraFormat == 0) {
                        m_extraFormatSize = 0;
                        Skip(m_extraFormatSize);
                    } else {
                        Read(m_extraFormat, m_extraFormatSize);
                    }
                }
                if (m_format.wBitsPerSample != 4 || m_format.nChannels < 1 || m_format.nChannels > 2)
                    return 0;
                if (m_numCoefficients > 7)
                    m_numCoefficients = 7;
            } else if (chunkSize == sizeof(WAVEFORMAT)) {
                Read(&m_format, sizeof(WAVEFORMAT));
                m_extraFormatSize = 0;
                m_format.wBitsPerSample = 0;
                m_format.cbSize = 0;
            } else {
                Skip(chunkSize);
            }
            found |= 1;
            break;
        }
        if (found == 3)
            break;
    }

    m_samplesPerBlockTwice = m_samplesPerBlock * 2;
    m_blockHeaderSize = m_format.nBlockAlign - m_samplesPerBlock;
    int size = m_format.nBlockAlign + m_samplesPerBlockTwice * 2 + sizeof(sStreamingMusicRing);
    m_ring = (sStreamingMusicRing *)GlobalAlloc(GMEM_FIXED, size);
    if (m_ring == 0)
        return 0;
    ClearBlock(m_ring, size);
    Rewind();
    m_ring->m_block = m_ring->m_data;
    m_ring->m_samples = (short *)&m_ring->m_data[m_format.nBlockAlign];
    m_numBlocks = m_dataSize / m_format.nBlockAlign;
    if (m_dataSize % m_format.nBlockAlign != 0)
        m_numBlocks++;
    m_numSamples = (m_dataSize - m_numBlocks * m_blockHeaderSize) * 2;
    m_wasPlaying = 0;
    m_playing = 0;
    CreatePlaybackBuffer(device, 22050, 1);
    m_loop = loop;
    m_workerState = 0;
    m_pendingChunks = 0;
    return 1;
}

// OG 0x004f1800
int cStreamingMusic::CloseWaveFile()
{
    ReleasePlaybackBuffer();
    if (m_ring) {
        GlobalFree(m_ring);
        m_ring = 0;
    }
    if (m_extraFormat) {
        GlobalFree(m_extraFormat);
        m_extraFormat = 0;
    }
    if (m_extraFile) {
        CloseHandle(m_extraFile);
        m_extraFile = 0;
    }
    if (m_file != INVALID_HANDLE_VALUE) {
        CloseHandle(m_file);
        m_file = INVALID_HANDLE_VALUE;
    }
    return 1;
}

// OG 0x004f1860
int cStreamingMusic::Play(int from, int volume)
{
    if (m_buffer && m_playing == 0) {
        FillBuffer(1);
        m_wasPlaying = 1;
        m_playing = 1;
        m_buffer->SetCurrentPosition(0);
        m_buffer->Play(0, 0, DSBPLAY_LOOPING);
    }
    return 1;
}

// OG 0x004f18c0
int cStreamingMusic::StopBuffer()
{
    if (m_playing == 1) {
        if (m_buffer)
            m_buffer->Stop();
        m_wasPlaying = 0;
        m_playing = 0;
    }
    return 1;
}

// OG 0x004f1900
int cStreamingMusic::Pause(int pause)
{
    if (pause == 1) {
        m_wasPlaying = m_playing;
        if (m_playing == 1) {
            if (m_buffer)
                m_buffer->Stop();
            m_playing = 0;
        }
    } else if (m_wasPlaying == 1) {
        Play(0, -1);
    }
    return 1;
}

// Back to the first sample. (OG 0x004f1970)
int cStreamingMusic::Rewind()
{
    if (m_ring) {
        m_ring->m_unk00 = 0;
        m_ring->m_readPosition = 0;
        m_ring->m_samplesRead = 0;
        if (m_filePosition != m_dataOffset)
            SetFilePointer(m_file, m_dataOffset, 0, FILE_BEGIN);
        return 1;
    }
    return 0;
}

// OG 0x004f19b0
int cStreamingMusic::Stop()
{
    StopBuffer();
    Rewind();
    return 1;
}

// Fills the part of the buffer that has been played: all of it (`mode` 1), up to the play cursor (0) or the chunks
// DirectSound has signalled (2). A stopped player only takes mode 1. (OG 0x004f19d0)
int cStreamingMusic::FillBuffer(int mode)
{
    DWORD playCursor;
    void *block1;
    DWORD size1;
    void *block2;
    DWORD size2;
    if (InterlockedExchange((long *)&m_workerState, 1) == 0) {
        if (m_buffer && (m_playing == 1 || mode == 1)) {
            int size = 0;
            if (mode == 1) {
                size = m_bufferSize;
                m_playCursor = 0;
                m_pendingChunks = 0;
            } else if (mode == 0) {
                if (m_buffer->GetCurrentPosition(&playCursor, 0) == DS_OK) {
                    if (playCursor > m_playCursor)
                        size = playCursor - m_playCursor;
                    else
                        size = m_bufferSize - m_playCursor + playCursor;
                }
            } else if (mode == 2) {
                int chunks = (m_pendingChunks + 1) % 8;
                size = m_chunkSize * chunks;
                for (int i = 0; i < chunks - 1; i++)
                    InterlockedDecrement(&m_pendingChunks);
            }
            if (size > 0) {
                if (m_buffer->Lock(m_playCursor, size, &block1, &size1, &block2, &size2, 0) == DS_OK) {
                    if (block1)
                        ReadSamples((short *)block1, size1 / 2);
                    if (block2)
                        ReadSamples((short *)block2, size2 / 2);
                    m_buffer->Unlock(block1, size1, block2, size2);
                    if (mode == 0) {
                        m_playCursor = playCursor;
                    } else if (mode == 2) {
                        m_playCursor += size;
                        if (m_playCursor >= m_bufferSize)
                            m_playCursor -= m_bufferSize;
                    }
                }
            }
        }
        InterlockedExchange((long *)&m_workerState, 0);
        return 1;
    }
    if (mode == 2)
        InterlockedIncrement(&m_pendingChunks);
    return 0;
}

// OG 0x004f1bc0
void cStreamingMusic::ReleasePlaybackBuffer()
{
    Stop();
    while (m_workerState == 1)
        ;
    if (m_buffer) {
        m_buffer->Release();
        m_buffer = 0;
    }
}

// A looping buffer of half a second, with an event at the end of every eighth. (OG 0x004f1c00)
void cStreamingMusic::CreatePlaybackBuffer(IDirectSound8 *device, int frequency, int channels)
{
    IDirectSoundNotify *notify = 0;
    DSBUFFERDESC desc;
    DSBPOSITIONNOTIFY positions[8];

    m_device = device;
    ClearBlock(&m_bufferFormat, sizeof(m_bufferFormat));
    m_bufferFormat.wFormatTag = WAVE_FORMAT_PCM;
    m_bufferFormat.nChannels = m_format.nChannels;
    m_bufferFormat.nSamplesPerSec = m_format.nSamplesPerSec;
    m_bufferFormat.nBlockAlign = m_format.nChannels * 2;
    m_bufferFormat.nAvgBytesPerSec = m_bufferFormat.nBlockAlign * m_format.nSamplesPerSec;
    m_bufferFormat.wBitsPerSample = 16;
    m_bufferFormat.cbSize = 0;
    m_chunkSize = m_format.nChannels * (m_format.nSamplesPerSec >> 4) * 2;
    m_bufferSize = m_chunkSize * 8;

    ClearBlock(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_CTRLPOSITIONNOTIFY | DSBCAPS_CTRLVOLUME;
    desc.dwBufferBytes = m_bufferSize;
    desc.lpwfxFormat = &m_bufferFormat;
    m_device->CreateSoundBuffer(&desc, &m_buffer, 0);
    m_buffer->QueryInterface(IID_IDirectSoundNotify, (void **)&notify);
    for (int i = 0; i < 8; i++) {
        positions[i].dwOffset = m_chunkSize * (i + 1) - 1;
        positions[i].hEventNotify = m_workerEvent;
    }
    notify->SetNotificationPositions(8, positions);
    notify->Release();
}

// OG 0x004f1d40
void cStreamingMusic::SetVolume(float volume)
{
    if (m_buffer)
        m_buffer->SetVolume((long)((volume * 4.0f - 4.0f) * 1000.0f));
}

// Copies up to `count` samples to `dest`, decoding blocks as needed; past the end of the file the rest is silence
// unless the music loops. (OG 0x004f1fa0)
int cStreamingMusic::ReadSamples(short *dest, int count)
{
    int done = 0;
    while (done < count) {
        if (m_ring->m_samplesRead >= m_numSamples) {
            if (m_loop == 0) {
                ClearBlock(dest + done, (count - done) * 2);
                break;
            }
            Rewind();
        }
        if (m_ring->m_readPosition == 0)
            DecodeBlock();
        int size = count - done;
        int left = m_ring->m_numSamples - m_ring->m_readPosition;
        if (size >= left)
            size = left;
        CopyBlock(dest + done, m_ring->m_samples + m_ring->m_readPosition, size * 2);
        done += size;
        m_ring->m_readPosition += size;
        if (m_ring->m_readPosition >= m_ring->m_numSamples)
            m_ring->m_readPosition -= m_ring->m_numSamples;
    }
    return done;
}

// OG 0x004f2070
int cStreamingMusic::Read(void *dest, unsigned int size)
{
    DWORD bytesRead;
    if (!ReadFile(m_file, dest, size, &bytesRead, 0))
        return 0;
    if (bytesRead != size)
        return 0;
    m_filePosition += bytesRead;
    return 1;
}

// OG 0x004f20c0
void cStreamingMusic::Skip(int size)
{
    SetFilePointer(m_file, size, 0, FILE_CURRENT);
    m_filePosition += size;
}

// Switches to another file with the same loop flag and device. (OG 0x004f1d10)
void cStreamingMusic::ChangeFile(const char *path)
{
    CloseWaveFile();
    OpenWaveFile(path, m_loop, m_device);
}
