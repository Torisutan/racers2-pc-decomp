// SoundOutputStereo.cpp [inferred file name] -- plain stereo DirectSound output (PC only). Its .obj is 0x004f04c0..0x004f0a70, between
// its own start-up code and that of the mono output at 0x004f0a80.
#include "SoundEngine.h"
#include "DustPuffs.h"          // Fatal
#include <dsound.h>
#include <string.h>
#include "MathsConstants.h"     // TWO_PI: this compiland's copy is 0x006e47f0

// cSoundOutputStereo::cSoundOutputStereo(HWND)  (OG 0x004f04e0)
cSoundOutputStereo::cSoundOutputStereo(HWND window)
{
    m_status = 0;
    m_primaryBuffer = 0;
    m_device = 0;
    Initialise(window);
}

// cSoundOutputStereo::~cSoundOutputStereo()  (OG 0x004f0530, deleting destructor 0x004f0510)
cSoundOutputStereo::~cSoundOutputStereo()
{
    Release();
}

// Asks for 16-bit stereo at 22100 Hz; the primary buffer is only needed for that. (OG 0x004f0550)
void cSoundOutputStereo::Initialise(HWND window)
{
    if (DirectSoundCreate8(0, &m_device, 0) != DS_OK) {
        m_device = 0;
        return;
    }
    if (m_device->SetCooperativeLevel(window, DSSCL_PRIORITY) != DS_OK) {
        m_device->Release();
        return;
    }

    DSBUFFERDESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DSBCAPS_PRIMARYBUFFER;
    desc.dwBufferBytes = 0;
    desc.lpwfxFormat = 0;
    if (m_device->CreateSoundBuffer(&desc, &m_primaryBuffer, 0) != DS_OK) {
        m_device->Release();
        return;
    }

    WAVEFORMATEX format;
    memset(&format, 0, sizeof(format));
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 2;
    format.nSamplesPerSec = 22100;
    format.wBitsPerSample = 16;
    format.nBlockAlign = format.nChannels * format.wBitsPerSample / 8;
    format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
    format.cbSize = 0;
    if (m_primaryBuffer->SetFormat(&format) != DS_OK) {
        m_primaryBuffer->Release();
        m_device->Release();
        return;
    }
    if (m_primaryBuffer->Release() != 0) {
        m_device->Release();
        return;
    }
    m_primaryBuffer = 0;
    m_status = 1;
}

// OG 0x004f0690
void cSoundOutputStereo::Release()
{
    if (m_primaryBuffer) {
        m_primaryBuffer->Release();
        m_primaryBuffer = 0;
    }
    if (m_device) {
        m_device->Release();
        m_device = 0;
    }
}

// OG 0x004f06c0
void cSoundOutputStereo::ReleaseEffect(cPS2SoundEffect *effect)
{
    if (effect->m_buffer) {
        cSoundOutputStereo::Stop(effect->m_buffer);
        effect->m_buffer->Release();
        effect->m_buffer = 0;
    }
}

// OG 0x004f06f0
int cSoundOutputStereo::Stop(IDirectSoundBuffer *buffer)
{
    if (buffer == 0)
        return 0;
    if (IsPlaying(buffer) && buffer->Stop() != DS_OK)
        return 0;
    return 1;
}
