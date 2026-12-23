// SoundOutputStereo.cpp [inferred file name] -- plain stereo DirectSound output (PC only). Its .obj is 0x004f04c0..0x004f0a70, between
// its own start-up code and that of the mono output at 0x004f0a80.
#include "SoundEngine.h"
#include "DustPuffs.h"          // Fatal
#include <dsound.h>
#include <string.h>
#include <math.h>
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

static cPS2SoundInterface *stereoSoundSystem;   // 0x006e47f4 [inferred name]
static float zero;                              // 0x006e47f8 [inferred name], never written

// DirectSound takes an attenuation in hundredths of a decibel. [inferred], as in SoundOutputBasic.cpp
inline void SetBufferVolume(IDirectSoundBuffer *buffer, float volume)
{
    long attenuation = (long)((VolumeToPower(volume) * 4.0f - 4.0f) * 1000.0f);
    buffer->SetVolume(attenuation);
}

// Dot product, inline assembly. [inferred name] Three copies in UpdateEffect (0x004f0863, 0x004f089e, 0x004f08d9): the
// addresses go through the frame, `zero` is loaded first and each sum waits behind the next product (fxch / faddp st(2)).
inline float SoundDot(const Vector &a, const Vector &b)
{
    float result;
    __asm {
        mov   ecx, a
        mov   edx, b
        fld   zero
        fld   dword ptr [ecx]
        fmul  dword ptr [edx]
        fld   dword ptr [ecx+4]
        fmul  dword ptr [edx+4]
        fxch  st(1)
        faddp st(2), st
        fld   dword ptr [ecx+8]
        fmul  dword ptr [edx+8]
        fxch  st(1)
        faddp st(2), st
        faddp st(1), st
        fstp  result
    }
    return result;
}

// Pans the effect to the side of the nearest listener it is on, and fades it with the distance. (OG 0x004f0730)
void cSoundOutputStereo::UpdateEffect(cPS2SoundEffect *effect)
{
    IDirectSoundBuffer *buffer = effect->m_buffer;
    if (buffer == 0)
        return;
    if (!stereoSoundSystem)
        stereoSoundSystem = (cPS2SoundInterface *)cSoundInterface::GetSoundSystem(1);
    if (effect->m_silent == 1) {
        buffer->SetVolume(-8000);
        return;
    }

    if (effect->m_flags & 0x80) {
        sSoundVector position;
        GetEffectPosition(effect, &position);

        cSoundListener *listener = 0;
        stereoSoundSystem->GetNearestListener(&position, &listener);
        if (listener) {
            sSoundVector listenerPosition;
            sSoundVector direction;
            sSoundVector axes[3];   // right, up, front of the listener
            sSoundVector local;

            cSoundInterface::ObjectGetPositionVector(listener->m_object, &listenerPosition);
            direction = position;
            direction -= listenerPosition;
            cSoundInterface::ObjectGetOrientMat(listener->m_object, &axes[0], &axes[1], &axes[2]);
            local.x = SoundDot(direction, axes[0]);
            local.y = SoundDot(direction, axes[1]);
            local.z = SoundDot(direction, axes[2]);
            direction = local;

            float pan = direction.x;
            if (pan != 0.0f) {
                float length = direction.GetLength();
                if (length != 0.0f) {
                    length = 1.0f / length;
                    direction.x *= length;
                    direction.y *= length;
                    direction.z *= length;
                }
                pan = direction.x;
            }
            buffer->SetPan((long)((float)fabs(pan) * pan * 10000.0f));

            position -= listenerPosition;
            float distance = position.GetLength();
            float range = effect->m_minDistance + effect->m_maxDistance;
            float nearness = (range - distance) / range;
            if (nearness > 1.0f)
                nearness = 1.0f;
            else if (nearness < 0.0f)
                nearness = 0.0f;
            SetBufferVolume(buffer, stereoSoundSystem->m_masterVolRight * effect->m_fadeLevel * effect->m_volRight * nearness);
        }
    } else {
        SetBufferVolume(buffer, stereoSoundSystem->m_masterVolRight * effect->m_volRight);
    }
}
