// SoundEngine.cpp -- cSoundInterface::GetSoundSystem(int), the sound-system singleton getter.
// PS2 twin: Sound Engine.cpp -> cSoundInterface::GetSoundSystem(int) @ PS2 0x002cdf70.
// PC OG: FUN_004af2f0 (0x6c bytes). Called from WinMain and AppMainLoop with quality=1. Lazy-inits the
// global sound system @0x0065312c on first call: cache a handle read by GetSoundWindow into 0x653128,
// allocate the 0x2a624-byte sound object (FUN_004a4190), construct it (FUN_004af380 with FUN_0043dcd0's
// arg), then register a one-shot atexit teardown (thunk 0x4af2e0). Backend base.

extern void *FUN_004a4190(unsigned int n);   // allocator (returns the block, or 0)
extern void *FUN_0043dcd0();                 // construct argument source

// The allocated block, constructed in place; Construct returns the live cSoundInterface* singleton.
struct cSoundInterface;
struct cSoundSystemBlock { cSoundInterface *Construct(void *arg); };   // FUN_004af380 (__thiscall)

#include "SoundInterface.h"   // cSoundInterface spine (this TU defines the static GetSoundSystem getter)
#include "SoundEngine.h"      // the concrete sound system and its streaming music player
#include "MemorySystem.h"
#include "Maths.h"              // Vector
#include "DustPuffs.h"          // Fatal
#include <mmreg.h>            // WAVE_FORMAT_ADPCM
#include <dsound.h>
#include <stdlib.h>
#include <string.h>
#include "Application.h"        // cApplication::GetPhysicsFPS
#include "Object.h"             // a sound's owner is a cObject
#include "MobilePhysics.h"
#include "ReverbArea.h"         // EnsureGetcObject
#include "FloatToInt.h"
#include "CommentaryStream.h"
#include "File.h"               // cFile
#include "IntConstants.h"
#include "MathsConstants.h"


extern "C" void sound_atexit_thunk();      // 0x004af2e0
extern "C" int  atexit(void (*func)());    // 0x00519f5e (CRT atexit)

// OG 0x004af2b0
float sSoundVector::GetLength() const
{
    return (float)sqrt(x * x + y * y + z * z);
}

// cSoundInterface::GetSoundSystem(int)  (OG FUN_004af2f0) -- return the singleton, constructing it on the
// first call with quality==1.
cSoundInterface *cSoundInterface::GetSoundSystem(int quality)
{
    if (g_soundSystem == 0 && quality == 1) {
        g_soundInit = GetSoundWindow();
        cSoundSystemBlock *blk = (cSoundSystemBlock *)FUN_004a4190(0x2a624);
        g_soundSystem = blk ? blk->Construct(FUN_0043dcd0()) : 0;
        if (g_soundAtexitOnce != 0) {
            g_soundAtexitOnce = 0;
            atexit(sound_atexit_thunk);
        }
    }
    return g_soundSystem;
}

// OG 0x004af360
void ShutdownSoundSystem()
{
    if (g_soundSystem) {
        delete g_soundSystem;
        g_soundSystem = 0;
    }
}

void operator delete(void *p);   // 0x004a41b0
void MyPrintf(const char *fmt, ...);   // 0x004ab3b0

cSoundOutput *gpSoundOutput = 0;   // 0x00653124

// cPS2SoundInterface::~cPS2SoundInterface()  (PC 0x004af430). The output object lives on the CRT heap.
cPS2SoundInterface::~cPS2SoundInterface()
{
    ReleaseEffects();
    ReleaseSamples();
    StopMusic();

    cMemorySystem::GetMemorySys()->engineShutdown = 1;
    if (gpSoundOutput) {
        delete gpSoundOutput;
        gpSoundOutput = 0;
    }
    cMemorySystem::GetMemorySys()->engineShutdown = 0;
}

// ---- the sound system ----

inline float Clamp(float value, float low, float high)   // [inferred]
{
    if (value >= low) {
        if (value > high)
            value = high;
    } else {
        value = low;
    }
    return value;
}

// cPS2SoundInterface::cPS2SoundInterface(int)  (OG 0x004af380)
cPS2SoundInterface::cPS2SoundInterface(int reverbType)
{
    Initialise();
}

// Makes the output for the wanted quality and falls back to a simpler one; the output object lives on the CRT heap.
// (OG 0x004af4e0)
void cPS2SoundInterface::Initialise()
{
    m_maxActive = 12;
    m_commentaryOpen = 0;
    m_useStreamingMusic = 0;
    m_musicStarted = 0;
    m_cdTrack = 0;
    m_musicVolume = 0.0f;
    m_music = 0;
    m_musicCreated = 0;
    m_suspended = 0;
    m_noOutput = 0;
    m_numListeners = 0;
    MasterSetReverb(0.0f, 0.0f);
    m_frameTime = GetSoundFrameTime();

    cMemorySystem::GetMemorySys()->engineShutdown = 1;
    switch (m_quality) {
    case 0:
        gpSoundOutput = new cSoundOutputBasic((HWND)g_soundInit);
        if (gpSoundOutput->m_status == 0) {
            m_noOutput = 1;
            if (gpSoundOutput) {
                delete gpSoundOutput;
                gpSoundOutput = 0;
            }
        }
        break;
    case 1:
        gpSoundOutput = new cSoundOutputStereo((HWND)g_soundInit);
        if (gpSoundOutput->m_status == 0)
            SetQuality((SoundQuality)0);
        break;
    case 2:
        gpSoundOutput = new cSoundOutput3D((HWND)g_soundInit);
        if (gpSoundOutput->m_status == 0)
            SetQuality((SoundQuality)1);
        break;
    case 3:
        m_noOutput = 1;
        if (gpSoundOutput) {
            delete gpSoundOutput;
            gpSoundOutput = 0;
        }
        break;
    default:
        gpSoundOutput = new cSoundOutputStereo((HWND)g_soundInit);
        if (gpSoundOutput->m_status == 0)
            SetQuality((SoundQuality)0);
        break;
    }
    cMemorySystem::GetMemorySys()->engineShutdown = 0;

    ResetEffects();
    ResetSamples();
    ResetListeners();
    MasterSetVolume(1.0f, 1.0f);
    MasterSetReverb(0.0f, 0.0f);
    m_unk18 = -1;
    MasterPauseSounds(0);
}

// OG 0x004af6c0
void cPS2SoundInterface::GetQuality(SoundQuality &q)
{
    q = m_quality;
}

// Restarting the system makes the new kind of output. (OG 0x004af6d0)
void cPS2SoundInterface::SetQuality(SoundQuality q)
{
    if (m_quality != q) {
        m_quality = q;
        if (m_noOutput == 0 && gpSoundOutput->m_status != 0)
            Suspend();
        Restore();
    }
}

// OG 0x004af790
void cPS2SoundInterface::MasterGetVolume(float &left, float &right)
{
    left = m_masterVolLeft;
    right = m_masterVolRight;
}

// OG 0x004af7b0
void cPS2SoundInterface::MasterSetReverb(float a, float b)
{
    m_reverbChanged = 1;
    m_reverbRoom = a * 4000.0f - 2000.0f;
    m_reverbDecay = b * 0.1f;
}

// OG 0x004af7e0
void cPS2SoundInterface::MasterPauseSounds(int pause)
{
    m_paused = pause != 0;
    if (m_music)
        m_music->Pause(pause);
}

// OG 0x004af810
void cPS2SoundInterface::UpdateSoundSystem(int frames)
{
    if (m_noOutput == 0 && m_suspended == 0) {
        m_frameTime = GetSoundFrameTime();
        UpdateEffects();
        StopFinishedEffects();
        UpdateActiveEffects();
        gpSoundOutput->UpdateListener();
        if (m_commentaryOpen)
            PlayNextCommentary();
    }
}

// OG 0x004af860
void cPS2SoundInterface::StopFinishedEffects()
{
    for (int i = 0; i < 0x200; i++) {
        cPS2SoundEffect *effect = &m_effects[i];
        if (effect->m_inUse && effect->m_paused == 0 && (effect->m_stopped == 0 || effect->m_started == 0)) {
            int restart = (effect->m_flags >> 10) & 1;
            gpSoundOutput->Stop(effect->m_buffer);
            if (restart)
                effect->m_started = 1;
            else
                effect->m_stopped = 1;
        }
    }
}

// Hands changes of pitch and start requests to the output. (OG 0x004af8d0)
void cPS2SoundInterface::UpdateActiveEffects()
{
    cPS2SoundEffect *effect = m_firstActive;
    while (effect) {
        IDirectSoundBuffer *buffer = effect->m_buffer;
        int loop = (effect->m_flags >> 10) & 1;
        if (effect->m_rewind) {
            if ((effect->m_flags & 0x400) == 0)
                gpSoundOutput->Rewind(buffer);
            effect->m_rewind = 0;
        }
        if (effect->m_frequency)
            gpSoundOutput->SetFrequency(buffer, FloatToInt(effect->m_frequency * effect->m_pitch));
        if (effect->m_started) {
            gpSoundOutput->Play(buffer, loop);
            effect->m_started = 0;
        }
        effect = effect->m_nextActive;
    }
}

// OG 0x004b01e0
void cPS2SoundInterface::SfxRemoveSound(cSoundEffect *sound)
{
    if (sound)
        ((cPS2SoundEffect *)sound)->Release();
}

// OG 0x004b01f0
void cPS2SoundInterface::SfxRemoveAllFromObj(void *obj)
{
    if (obj) {
        for (int i = 0; i < 0x200; i++) {
            cPS2SoundEffect *effect = &m_effects[i];
            if (effect->m_owner == obj)
                effect->Release();
        }
    }
}

// OG 0x004b0220
cSoundEffect *cPS2SoundInterface::SfxGetSound(void *owner, String24 *name)
{
    if (owner) {
        for (int i = 0; i < 0x200; i++) {
            cPS2SoundEffect *effect = &m_effects[i];
            if (effect->m_inUse && effect->m_owner == owner && effect->m_name == *name)
                return effect;
        }
    }
    return 0;
}

// OG 0x004b0290
int cPS2SoundInterface::GetSoundStatus(int which)
{
    DWORD status;
    if (m_effects[which].m_buffer->GetStatus(&status) != DS_OK)
        Fatal("Invalid Parameter");
    status &= 0xff;
    return status & DSBSTATUS_PLAYING;
}

// OG 0x004b02d0
void cPS2SoundInterface::ResetEffects()
{
    for (int i = 0; i < 0x200; i++) {
        cPS2SoundEffect *effect = &m_effects[i];
        effect->Reset();
        effect->m_index = i;
    }
}

// OG 0x004b0300
void cPS2SoundInterface::ReleaseEffects()
{
    for (int i = 0; i < 0x200; i++)
        m_effects[i].Release();
}

// OG 0x004b0320
cPS2SoundEffect *cPS2SoundInterface::GetFreeEffect()
{
    for (int i = 0; i < 0x200; i++) {
        cPS2SoundEffect *effect = &m_effects[i];
        if (effect->m_inUse == 0)
            return effect;
    }
    return 0;
}

// ---- one sound ----

// OG 0x004b0340
cPS2SoundEffect::cPS2SoundEffect()
{
    Reset();
}

// OG 0x004b03b0
void cPS2SoundEffect::Reset()
{
    m_nextActive = 0;
    m_inUse = 0;
    m_started = 0;
    m_stopped = 0;
    m_rewind = 0;
    m_silent = 1;
    m_hasOwner = 1;
    m_owner = 0;
    m_flags = 0;
    m_ownerName = "";
    m_name = "";
    m_pitch = 1.0f;
    m_volLeft = 1.0f;
    m_volRight = 1.0f;
    m_offTimeA = 0.0f;
    m_offTimeB = 0.0f;
    m_onTimeA = 0.0f;
    m_onTimeB = 0.0f;
    m_fadeTimeA = 0.0f;
    m_fadeTimeB = 0.0f;
    m_maxDistance = 150.0f;
    m_minDistance = 30.0f;
    m_sample = 0;
    m_buffer = 0;
    m_buffer3D = 0;
    m_frequency = 0;
    m_unkc8 = 0;
    m_direction.Clear();
    m_position.Clear();
    m_velocity.Clear();
    m_timer = 0.0f;
    m_fadeState = 0;
    m_fadeLevel = 1.0f;
}

// OG 0x004b04c0
cPS2SoundEffect::~cPS2SoundEffect()
{
    Release();
}

// OG 0x004b04e0
void cPS2SoundEffect::Release()
{
    ReleaseBuffer();
    Reset();
}

// The last effect of a sample frees it. (OG 0x004b0500)
void cPS2SoundEffect::ReleaseBuffer()
{
    if (m_buffer) {
        gpSoundOutput->ReleaseEffect(this);
        m_buffer = 0;
        if (m_sample) {
            m_sample->m_refCount--;
            if (m_sample->m_refCount == 0) {
                m_sample->Release();
                m_sample = 0;
            }
        }
    }
}

// OG 0x004b0550
int cPS2SoundEffect::GetSoundIndex()
{
    return m_index;
}

// OG 0x004b0560
void cPS2SoundEffect::SetPosition(float x, float y, float z)
{
    m_position.x = x;
    m_position.y = y;
    m_position.z = z;
}

// OG 0x004b0580
void cPS2SoundEffect::SetVelocity(float x, float y, float z)
{
    m_velocity.x = x;
    m_velocity.y = y;
    m_velocity.z = z;
}

// OG 0x004b05a0
void cPS2SoundEffect::SetDirection(float x, float y, float z)
{
    m_direction.x = x;
    m_direction.y = y;
    m_direction.z = z;
}

// Only the second distance is kept. (OG 0x004b05c0)
void cPS2SoundEffect::SetObjectDistances(float a, float b)
{
    m_minDistance = b;
}

// OG 0x004b05d0
void cPS2SoundEffect::SetPriority(unsigned int priority)
{
    m_flags = (m_flags & ~0xf) | priority;
}

// OG 0x004b05f0
void cPS2SoundEffect::SetFlags(unsigned int flags)
{
    m_flags = (m_flags & 0xf) | flags;
}

// OG 0x004b0610
void cPS2SoundEffect::SetOffTimes(float a, float b)
{
    m_offTimeA = a;
    m_offTimeB = b;
}

// OG 0x004b0630
void cPS2SoundEffect::SetOnTimes(float a, float b)
{
    m_onTimeA = a;
    m_onTimeB = b;
}

// OG 0x004b0650
void cPS2SoundEffect::SetFadeTimes(float a, float b)
{
    m_fadeTimeA = a;
    m_fadeTimeB = b;
}

// OG 0x004b0700
void cPS2SoundEffect::SetPitch(float pitch)
{
    m_pitch = Clamp(pitch, 0.0f, 4.0f);
}

// OG 0x004b0750
void cPS2SoundEffect::StartSound()
{
    m_flags |= 0x10;
    m_stopped = 0;
    m_started = 1;
    m_rewind = 1;
}

// OG 0x004b0780
void cPS2SoundEffect::StopSound()
{
    m_flags &= ~0x10;
}

// OG 0x004b0790
void cPS2SoundEffect::AllowReverb(int allow)
{
    if (allow)
        m_flags |= 0x100;
    else
        m_flags &= ~0x100;
}

// ---- the loaded samples ----

// OG 0x004b07c0
void cPS2SoundInterface::ResetSamples()
{
    for (int i = 0; i < 0x100; i++)
        m_samples[i].Reset();
}

// OG 0x004b07e0
void cPS2SoundInterface::ReleaseSamples()
{
    for (int i = 0; i < 0x100; i++)
        m_samples[i].Release();
}

// OG 0x004b0800
cSoundSample *cPS2SoundInterface::FindSample(const char *name)
{
    for (int i = 0; i < 0x100; i++) {
        cSoundSample *sample = &m_samples[i];
        if (sample->m_inUse && strcmp(sample->m_fileName.name, name) == 0)
            return sample;
    }
    return 0;
}

// OG 0x004b0870
cSoundSample *cPS2SoundInterface::GetFreeSample()
{
    for (int i = 0; i < 0x100; i++) {
        cSoundSample *sample = &m_samples[i];
        if (sample->m_inUse == 0)
            return sample;
    }
    return 0;
}

// The sample of a file, loaded if no effect has it yet. (OG 0x004b08a0)
cSoundSample *cPS2SoundInterface::LoadSample(sFileName *fileName)
{
    if (m_noOutput)
        return 0;

    sFileName name;
    MakeSampleName(&name, fileName);
    cSoundSample *sample = FindSample(name.name);
    if (sample == 0) {
        sample = GetFreeSample();
        if (sample == 0)
            return sample;
        if (sample->Load(name) == 0) {
            sample->Release();
            return 0;
        }
        sample->m_buffer = gpSoundOutput->CreateBuffer(sample->m_data, sample->m_dataSize);
        sample->m_frequency = gpSoundOutput->GetSampleRate(sample->m_data, sample->m_dataSize);
        sample->FreeData();
        sample->m_refCount = 0;
        sample->m_inUse = 1;
    }
    return sample;
}

// Every sound file is an .aif file here, whatever the level files call it. (OG 0x004b09b0)
void cPS2SoundInterface::MakeSampleName(sFileName *result, const sFileName *fileName)
{
    char *extension = 0;
    *result = *fileName;
    for (unsigned int i = 0; i < 0x7e; i++) {
        if (result->name[i] == 0)
            break;
        if (result->name[i] == '.')
            extension = &result->name[i + 1];
    }
    if (extension)
        strcpy(extension, "aif");
    _strlwr(result->name);
}

// OG 0x004b0a20
cSoundSample::cSoundSample()
{
    Reset();
}

// OG 0x004b0a40
void cSoundSample::Reset()
{
    m_inUse = 0;
    m_refCount = 0;
    m_fileName.SetName("");
    m_dataSize = 0;
    m_data = 0;
    m_buffer = 0;
    m_frequency = 0;
}

// OG 0x004b0a80
cSoundSample::~cSoundSample()
{
    Release();
}

// OG 0x004b0a90
void cSoundSample::Release()
{
    if (m_buffer) {
        gpSoundOutput->ReleaseBuffer(&m_buffer);
        m_buffer = 0;
    }
    FreeData();
    Reset();
}

// OG 0x004b0ad0
int cSoundSample::Load(sFileName fileName)
{
    m_fileName = fileName;
    int opened = 0;
    cFile file(fileName.name, kFileRead, &opened);
    if (!opened)
        return 0;
    int size = file.Size();
    m_dataSize = size;
    if (size <= 0)
        return 0;

    cMemorySystem::GetMemorySys()->engineShutdown = 1;
    m_data = new char[m_dataSize];
    cMemorySystem::GetMemorySys()->engineShutdown = 0;
    if (m_data == 0)
        return 0;
    if (!file.Read(m_data, m_dataSize, 1))
        return 0;
    file.CloseFile();
    return 1;
}

// The file's bytes live on the CRT heap. (OG 0x004b0bd0)
void cSoundSample::FreeData()
{
    if (m_data) {
        cMemorySystem::GetMemorySys()->engineShutdown = 1;
        delete m_data;
        cMemorySystem::GetMemorySys()->engineShutdown = 0;
        m_data = 0;
        m_dataSize = 0;
    }
}

// ---- the listeners ----

// OG 0x004b0c20
void cPS2SoundInterface::ListenerAdd(const String24 *name, void *listener)
{
    cSoundListener *entry = GetFreeListener();
    if (entry) {
        entry->m_name = *name;
        entry->m_inUse = 1;
        entry->m_object = listener;
        m_numListeners++;
    }
}

// OG 0x004b0c60
void cPS2SoundInterface::ListenerRemove(void *listener)
{
    cSoundListener *entry = FindListener(listener);
    if (entry) {
        entry->m_inUse = 0;
        if (--m_numListeners < 0)
            Fatal("Invalid amount of listeners <0");
    }
}

// OG 0x004b0ca0
void cPS2SoundInterface::ListenerPause(void *listener, int pause)
{
    cSoundListener *entry = FindListener(listener);
    if (entry)
        entry->m_paused = pause;
}

// OG 0x004b0cc0
void cPS2SoundInterface::ListenerReverb(void *listener, int reverb)
{
    cSoundListener *entry = FindListener(listener);
    if (entry)
        entry->m_reverb = reverb;
}

// OG 0x004b0d80
void cPS2SoundInterface::ResetListeners()
{
    for (int i = 0; i < 8; i++) {
        cSoundListener *listener = &m_listeners[i];
        listener->Reset();
        listener->m_index = i;
    }
}

// OG 0x004b0da0
cSoundListener *cPS2SoundInterface::GetFreeListener()
{
    for (int i = 0; i < 8; i++) {
        cSoundListener *listener = &m_listeners[i];
        if (listener->m_inUse == 0)
            return listener;
    }
    return 0;
}

// OG 0x004b0dc0
cSoundListener *cPS2SoundInterface::FindListener(void *object)
{
    for (int i = 0; i < 8; i++) {
        cSoundListener *listener = &m_listeners[i];
        if (listener->m_inUse && listener->m_object == object)
            return listener;
    }
    return 0;
}

// The place of the listener nearest to `position`. (OG 0x004b0df0)
void cPS2SoundInterface::GetNearestListenerPosition(const Vector *position, Vector *result)
{
    Vector nearest;
    float nearestDistance = 900001000.0f;
    for (int i = 0; i < 8; i++) {
        cSoundListener *listener = &m_listeners[i];
        Vector offset = *position;
        if (listener->m_inUse && listener->m_paused == 0 && listener->m_object) {
            Vector place;
            GetSoundOwnerPosition(listener->m_object, &place);
            offset.x -= place.x;
            offset.y -= place.y;
            offset.z -= place.z;
            float distance = offset.GetLengthSquared();
            if (distance < nearestDistance) {
                nearest = place;
                nearestDistance = distance;
            }
        }
    }
    *result = nearest;
}

// OG 0x004b0ed0
void cPS2SoundInterface::GetNearestListener(const Vector *position, cSoundListener **result)
{
    float nearestDistance = 1.0e9f;
    for (int i = 0; i < 8; i++) {
        cSoundListener *listener = &m_listeners[i];
        Vector offset = *position;
        if (listener->m_inUse && listener->m_paused == 0 && listener->m_object) {
            Vector place;
            GetSoundOwnerPosition(listener->m_object, &place);
            offset.x -= place.x;
            offset.y -= place.y;
            offset.z -= place.z;
            float distance = offset.GetLengthSquared();
            if (distance < nearestDistance) {
                nearestDistance = distance;
                *result = listener;
            }
        }
    }
}

// OG 0x004b0f90
int cPS2SoundInterface::HasListeners()
{
    return m_numListeners > 0;
}

// OG 0x004b0fa0
cSoundListener::cSoundListener()
{
    Reset();
}

// OG 0x004b0fc0
void cSoundListener::Reset()
{
    m_inUse = 0;
    m_paused = 0;
    m_name = "";
    m_object = 0;
    m_reverb = 0;
    m_volLeft = 0.0f;
    m_volRight = 0.0f;
}

// OG 0x004b1000
cSoundListener::~cSoundListener()
{
    Release();
}

// OG 0x004b1010
void cSoundListener::Release()
{
    Reset();
}

// Gives up everything that needs DirectSound, so another program can have it. (OG 0x004b1020)
void cPS2SoundInterface::Suspend()
{
    if (m_suspended == 0 && m_noOutput == 0) {
        if (m_commentaryOpen && m_commentary)
            m_commentary->ReleasePlaybackBuffer();
        if (m_useStreamingMusic && m_music)
            m_music->ReleasePlaybackBuffer();

        int i;
        for (i = 0; i < 0x200; i++) {
            cPS2SoundEffect *effect = &m_effects[i];
            if (effect->m_inUse)
                gpSoundOutput->ReleaseEffect(effect);
        }
        for (i = 0; i < 0x100; i++) {
            cSoundSample *sample = &m_samples[i];
            if (sample->m_inUse)
                gpSoundOutput->ReleaseBuffer(&sample->m_buffer);
        }

        // Nothing may be left.
        for (i = 0; i < 0x200; i++) {
            cPS2SoundEffect *effect = &m_effects[i];
            if (effect->m_buffer3D || effect->m_buffer)
                MyPrintf("Monkeys on fire: %s", effect->m_ownerName.d);
        }
        for (i = 0; i < 0x100; i++) {
            cSoundSample *sample = &m_samples[i];
            if (sample->m_buffer)
                MyPrintf("Monkeys exploding: %s %x", sample->m_fileName.name, sample->m_buffer);
        }

        cMemorySystem::GetMemorySys()->engineShutdown = 1;
        if (gpSoundOutput) {
            delete gpSoundOutput;
            gpSoundOutput = 0;
        }
        cMemorySystem::GetMemorySys()->engineShutdown = 0;
        m_suspended = 1;
    }
}

// Makes the output again and gives every sample and effect a new buffer. (OG 0x004b1150)
void cPS2SoundInterface::Restore()
{
    cMemorySystem::GetMemorySys()->engineShutdown = 1;
    switch (m_quality) {
    case 0:
        gpSoundOutput = new cSoundOutputBasic((HWND)g_soundInit);
        if (gpSoundOutput->m_status == 0) {
            m_noOutput = 1;
            if (gpSoundOutput) {
                delete gpSoundOutput;
                gpSoundOutput = 0;
            }
        }
        break;
    case 1:
        gpSoundOutput = new cSoundOutputStereo((HWND)g_soundInit);
        if (gpSoundOutput->m_status == 0)
            SetQuality((SoundQuality)0);
        break;
    case 2:
        gpSoundOutput = new cSoundOutput3D((HWND)g_soundInit);
        if (gpSoundOutput->m_status == 0)
            SetQuality((SoundQuality)1);
        break;
    case 3:
        m_noOutput = 1;
        if (gpSoundOutput) {
            delete gpSoundOutput;
            gpSoundOutput = 0;
        }
        break;
    default:
        gpSoundOutput = new cSoundOutputStereo((HWND)g_soundInit);
        if (gpSoundOutput->m_status == 0)
            SetQuality((SoundQuality)0);
        break;
    }
    cMemorySystem::GetMemorySys()->engineShutdown = 0;

    if (m_noOutput == 0) {
        int i;
        for (i = 0; i < 0x100; i++) {
            cSoundSample *sample = &m_samples[i];
            if (sample->m_inUse && sample) {
                sample->Load(sample->m_fileName);
                sample->m_buffer = gpSoundOutput->CreateBuffer(sample->m_data, sample->m_dataSize);
                sample->FreeData();
            }
        }
        for (i = 0; i < 0x200; i++) {
            cPS2SoundEffect *effect = &m_effects[i];
            if (effect->m_sample)
                effect->m_buffer = gpSoundOutput->DuplicateBuffer(effect->m_sample->m_buffer);
            if (effect->m_paused)
                effect->StartSound();
        }
        if (m_commentaryOpen && m_commentary)
            m_commentary->CreatePlaybackBuffer(gpSoundOutput->m_device, 22050, 1);
        if (m_useStreamingMusic && m_music)
            m_music->CreatePlaybackBuffer(gpSoundOutput->m_device, 22050, 2);
        m_suspended = 0;
    }
}

// OG 0x004b13d0
int cPS2SoundInterface::IsSuspended()
{
    return m_suspended;
}

// Stop the CD track and the streamed file. (OG 0x004eec30)
void cPS2SoundInterface::StopMusic()
{
    CdStopTrack();
    ReleaseStreamingMusic();
}

// The CD player is driven through MCI, its volume through the mixer. (OG 0x004eec50)
void cPS2SoundInterface::CdPlayTrack(int track)
{
    if (m_noOutput == 0 && m_suspended == 0) {
        if (m_useStreamingMusic) {
            PlayStreamingMusic(track);
            return;
        }
        MCI_PLAY_PARMS play;
        MCI_SET_PARMS set;
        m_cd.lpstrDeviceType = "cdaudio";
        if (m_cdPlaying == 0) {
            if (mciSendCommand(0, MCI_OPEN, MCI_OPEN_TYPE, (DWORD)&m_cd))
                return;
            set.dwTimeFormat = MCI_FORMAT_TMSF;
            if (mciSendCommand(m_cd.wDeviceID, MCI_SET, MCI_SET_TIME_FORMAT, (DWORD)&set)) {
                mciSendCommand(m_cd.wDeviceID, MCI_CLOSE, 0, 0);
                return;
            }
        }
        play.dwCallback = MAKELONG(g_soundInit, 0);
        if (track == -1) {
            play.dwFrom = MCI_MAKE_TMSF(m_cdTrack, 0, 0, 0);
            play.dwTo = MCI_MAKE_TMSF(m_cdTrack + 1, 0, 0, 0);
        } else {
            play.dwFrom = MCI_MAKE_TMSF(track, 0, 0, 0);
            play.dwTo = MCI_MAKE_TMSF(track + 1, 0, 0, 0);
        }
        if (mciSendCommand(m_cd.wDeviceID, MCI_PLAY, MCI_NOTIFY | MCI_FROM | MCI_TO, (DWORD)&play) == 0) {
            m_cdPlaying = 1;
            if (track != -1)
                m_cdTrack = track;
        }
    }
}

// OG 0x004eed90
void cPS2SoundInterface::CdStopTrack()
{
    if (m_noOutput == 0 && m_suspended == 0) {
        if (m_useStreamingMusic) {
            StopStreamingMusic();
            return;
        }
        mciSendCommand(m_cd.wDeviceID, MCI_STOP, 0, 0);
        mciSendCommand(m_cd.wDeviceID, MCI_CLOSE, 0, 0);
        m_cdPlaying = 0;
    }
}

// OG 0x004eedf0
void cPS2SoundInterface::CdSetVol(float left, float right)
{
    if (m_noOutput == 0 && m_suspended == 0) {
        if (left > 1.0f || left < 0.0f)
            Fatal("FPU precision prob %f", left);
        if (m_useStreamingMusic) {
            SetStreamingMusicVolume(left, right);
            return;
        }

        HMIXER mixer = 0;
        UINT numDevices = mixerGetNumDevs();
        if (numDevices != 0 && numDevices <= 1) {
            for (UINT i = 0; i < numDevices; i++) {
                MIXERCAPS caps;
                if (mixerGetDevCaps(i, &caps, sizeof(caps))) {
                    Fatal("Unable to open mixer device (CAPS)");
                    return;
                }
            }
            if (mixerOpen(&mixer, 0, 0, 0, CALLBACK_WINDOW))
                Fatal("Unable to open mixer device (OPEN)");

            MIXERLINE line;
            line.dwComponentType = MIXERLINE_COMPONENTTYPE_SRC_COMPACTDISC;
            line.cbStruct = sizeof(line);
            if (mixerGetLineInfo((HMIXEROBJ)mixer, &line, MIXER_GETLINEINFOF_COMPONENTTYPE))
                Fatal("Unable to get line info - CDSETVOL");

            MIXERCONTROL control;
            MIXERLINECONTROLS controls;
            controls.cbStruct = sizeof(controls);
            controls.dwLineID = line.dwLineID;
            controls.dwControlType = MIXERCONTROL_CONTROLTYPE_VOLUME;
            controls.cbmxctrl = sizeof(control);
            controls.pamxctrl = &control;
            if (mixerGetLineControls((HMIXEROBJ)mixer, &controls, MIXER_GETLINECONTROLSF_ONEBYTYPE))
                Fatal("Unable to open mixer device (OPEN)");

            DWORD volume;
            MIXERCONTROLDETAILS details;
            details.cbStruct = sizeof(details);
            details.dwControlID = control.dwControlID;
            details.cChannels = 1;
            details.cMultipleItems = 0;
            details.cbDetails = sizeof(volume);
            details.paDetails = &volume;
            if (mixerGetControlDetails((HMIXEROBJ)mixer, &details, MIXER_GETCONTROLDETAILSF_VALUE))
                Fatal("Unable to get volume from mixer device");
            volume = left * 65535.0f;
            if (volume > 0xffff)
                Fatal("Range check failed %u", volume);
            if (mixerSetControlDetails((HMIXEROBJ)mixer, &details, MIXER_SETCONTROLDETAILSF_VALUE))
                Fatal("Unable to set volume from mixer device");
            if (mixerClose(mixer))
                Fatal("Unable to close mixer device");
        }
    }
}

// OG 0x004ef060
void cPS2SoundInterface::CdGetVol(float &left, float &right)
{
    if (m_noOutput == 0 && m_suspended == 0) {
        if (m_useStreamingMusic) {
            GetStreamingMusicVolume(left, right);
            return;
        }

        HMIXER mixer = 0;
        UINT numDevices = mixerGetNumDevs();
        if (numDevices != 0 && numDevices <= 1) {
            for (UINT i = 0; i < numDevices; i++) {
                MIXERCAPS caps;
                if (mixerGetDevCaps(i, &caps, sizeof(caps))) {
                    Fatal("Unable to open mixer device (CAPS)");
                    return;
                }
            }
            if (mixerOpen(&mixer, 0, 0, 0, CALLBACK_WINDOW))
                Fatal("Unable to open mixer device (OPEN)");

            MIXERLINE line;
            line.dwComponentType = MIXERLINE_COMPONENTTYPE_SRC_COMPACTDISC;
            line.cbStruct = sizeof(line);
            if (mixerGetLineInfo((HMIXEROBJ)mixer, &line, MIXER_GETLINEINFOF_COMPONENTTYPE))
                Fatal("Unable to get line info - CDSETVOL");

            MIXERCONTROL control;
            MIXERLINECONTROLS controls;
            controls.cbStruct = sizeof(controls);
            controls.dwLineID = line.dwLineID;
            controls.dwControlType = MIXERCONTROL_CONTROLTYPE_VOLUME;
            controls.cbmxctrl = sizeof(control);
            controls.pamxctrl = &control;
            if (mixerGetLineControls((HMIXEROBJ)mixer, &controls, MIXER_GETLINECONTROLSF_ONEBYTYPE))
                Fatal("Unable to open mixer device (OPEN)");

            DWORD volume;
            MIXERCONTROLDETAILS details;
            details.cbStruct = sizeof(details);
            details.dwControlID = control.dwControlID;
            details.cChannels = line.cChannels;
            details.cMultipleItems = control.cMultipleItems;
            details.cbDetails = sizeof(volume);
            details.paDetails = &volume;
            if (mixerGetControlDetails((HMIXEROBJ)mixer, &details, MIXER_GETCONTROLDETAILSF_VALUE))
                Fatal("Unable to get volume from mixer device");
            right = left = volume * (1.0f / 65535.0f);
            if (left > 1.0f || left < 0.0f)
                Fatal("FPU precision prob %f", left);
            if (mixerClose(mixer))
                Fatal("Unable to close mixer device");
        }
    }
}

// OG 0x004ef2a0
void cPS2SoundInterface::CdPauseTrack(int pause)
{
    if (m_noOutput == 0 && m_suspended == 0) {
        if (m_useStreamingMusic) {
            PauseStreamingMusic(pause);
            return;
        }
        m_cd.lpstrDeviceType = (LPCSTR)MCI_DEVTYPE_CD_AUDIO;
        if (mciSendCommand(0, MCI_OPEN, MCI_OPEN_TYPE | MCI_OPEN_TYPE_ID, (DWORD)&m_cd)) {
            MessageBox(0, "Couldn't open CD player", "Error", MB_ICONSTOP);
            return;
        }
        if (pause)
            mciSendCommand(m_cd.wDeviceID, MCI_PAUSE, 0, 0);
        else
            mciSendCommand(m_cd.wDeviceID, MCI_RESUME, 0, 0);
        mciSendCommand(m_cd.wDeviceID, MCI_CLOSE, 0, 0);
    }
}

// From here on the music comes from files, not from the CD. (OG 0x004ef360)
void cPS2SoundInterface::CdSetStreamingMusic(const sFileName &file, int loop)
{
    if (m_noOutput == 0 && m_suspended == 0) {
        m_useStreamingMusic = 1;
        strcpy(m_musicPath, file.name);
    }
}

// The file of a track is m_musicPath, a dot and the track's number. (OG 0x004ef3b0)
void cPS2SoundInterface::PlayStreamingMusic(int track)
{
    char name[0x80];
    char number[0x20];

    m_cdTrack = track;
    strcpy(name, m_musicPath);
    strcat(name, ".");
    strcat(name, itoa(track, number, 10));
    MultiByteToWideChar(CP_ACP, 0, name, -1, m_musicFile, 0xff);
    if (m_music == 0) {
        cMemorySystem::GetMemorySys()->engineShutdown = 1;
        m_music = new cStreamingMusic(name, 1, gpSoundOutput->m_device);
        cMemorySystem::GetMemorySys()->engineShutdown = 0;
        m_musicCreated = 1;
        float volume = m_musicVolume;
        SetStreamingMusicVolume(volume, volume);
    } else {
        m_music->ChangeFile(name);
    }
    m_music->Play(0, -1);
    m_musicStarted = 1;
}

// Music streaming, PC-only. (OG 0x004ef520)
void cPS2SoundInterface::StopStreamingMusic()
{
    if (m_musicCreated && m_musicStarted) {
        m_music->Stop();
        m_musicStarted = 0;
    }
}

// OG 0x004ef550
void cPS2SoundInterface::PauseStreamingMusic(int pause)
{
}

// OG 0x004ef560
void cPS2SoundInterface::SetStreamingMusicVolume(float left, float right)
{
    m_musicVolume = VolumeToPower(left);
    if (m_musicCreated && m_music)
        m_music->SetVolume(left);
}

// OG 0x004ef5a0
void cPS2SoundInterface::GetStreamingMusicVolume(float &left, float &right)
{
    left = right = m_musicVolume;
}

// The player lives on the CRT heap, so the engine heap is bypassed while it is freed. (OG 0x004ef5c0)
void cPS2SoundInterface::ReleaseStreamingMusic()
{
    if (m_useStreamingMusic && m_musicCreated) {
        StopStreamingMusic();
        cMemorySystem::GetMemorySys()->engineShutdown = 1;
        delete m_music;
        cMemorySystem::GetMemorySys()->engineShutdown = 0;
        m_music = 0;
        m_musicCreated = 0;
    }
}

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

// The DirectSound output classes. Retail keeps each one in its own .obj (0x004ef930.., 0x004f04e0..); no file name is
// known for them. TODO split.
// cSoundOutput3D::cSoundOutput3D(HWND)  (OG 0x004ef930)
cSoundOutput3D::cSoundOutput3D(HWND window)
{
    m_unk10 = 0;
    m_listener = 0;
    m_unk18 = 0;
    m_unk20 = 0;
    m_unk1c = 0;
    m_primaryBuffer = 0;
    m_status = 0;
    m_device = 0;
    Initialise(window);
}

// cSoundOutput3D::~cSoundOutput3D()  (OG 0x004ef990, deleting destructor 0x004ef970)
cSoundOutput3D::~cSoundOutput3D()
{
    Release();
}

// OG 0x004ef9d0
void cSoundOutput3D::Initialise(HWND window)
{
    if (FAILED(DirectSoundCreate8(0, &m_device, 0)))
        return;
    if (m_device->SetCooperativeLevel(window, DSSCL_PRIORITY) != DS_OK) {
        m_device->Release();
        return;
    }

    DSBUFFERDESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D;
    desc.dwBufferBytes = 0;
    desc.lpwfxFormat = 0;
    if (m_device->CreateSoundBuffer(&desc, &m_primaryBuffer, 0) != DS_OK) {
        m_device->Release();
        return;
    }

    HRESULT result = m_primaryBuffer->QueryInterface(IID_IDirectSound3DListener, (void **)&m_listener);
    if (result != DS_OK) {
        ReportDirectSoundError(result, "DS3d listener creation");
        m_device->Release();
        return;
    }
    m_listener->SetDopplerFactor(0.75f, DS3D_DEFERRED);
    m_status = 1;
}

// OG 0x004efab0
void cSoundOutput3D::Release()
{
    if (m_primaryBuffer) {
        if (m_unk18)
            m_unk18->Release();
        if (m_listener)
            m_listener->Release();
        if (m_unk20)
            m_unk20->Release();
        if (m_unk1c)
            m_unk1c->Release();
        m_primaryBuffer->Release();
        m_primaryBuffer = 0;
    }
    if (m_device) {
        m_device->Release();
        m_device = 0;
    }
}

// A static buffer with the samples of a .wav image. (OG 0x004efb20)
IDirectSoundBuffer *cSoundOutput3D::CreateBuffer(const void *wave, unsigned int flags)
{
    void *block1 = 0;
    int size1 = 0;
    int written1 = 0;
    void *block2 = 0;
    int size2 = 0;
    int written2 = 0;
    WAVEFORMATEX *header = 0;
    unsigned char *data = 0;
    int size = 0;
    int encoding = 0;

    if (m_device == 0)
        return 0;
    if (!DSParseWaveResource(wave, &header, &data, &size, &encoding) || header == 0 || data == 0 || size <= 0)
        return 0;

    IDirectSoundBuffer *buffer;
    DSBUFFERDESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DSBCAPS_LOCDEFER | DSBCAPS_CTRL3D | DSBCAPS_CTRLFREQUENCY | DSBCAPS_CTRLVOLUME;
    desc.dwBufferBytes = size;
    desc.lpwfxFormat = header;
    desc.guid3DAlgorithm = DS3DALG_NO_VIRTUALIZATION;
    if (m_device->CreateSoundBuffer(&desc, &buffer, 0) != DS_OK)
        return 0;
    if (buffer->Lock(0, size, &block1, (DWORD *)&size1, &block2, (DWORD *)&size2, DSBLOCK_ENTIREBUFFER) != DS_OK) {
        buffer->Release();
        return 0;
    }
    if (size1 > size)
        size1 = size;
    if (block1 && size1 > 0) {
        DSCopyWaveData(block1, data, size1, encoding);
        size -= size1;
        data += size1;
        written1 = size1;
    }
    if (size2 > size)
        size2 = size;
    if (block2 && size2 > 0) {
        DSCopyWaveData(block2, data, size2, encoding);
        size -= size2;
        data += size2;
        written2 = size2;
    }
    if (buffer->Unlock(block1, written1, block2, written2) != DS_OK) {
        buffer->Release();
        return 0;
    }
    return buffer;
}

// OG 0x004efd30
void cSoundOutput3D::ReleaseBuffer(IDirectSoundBuffer **buffer)
{
    if (*buffer) {
        Stop(*buffer);
        (*buffer)->Release();
        *buffer = 0;
    }
}

// OG 0x004efd60
void cSoundOutput3D::ReleaseEffect(cPS2SoundEffect *effect)
{
    if (effect->m_buffer) {
        Stop(effect->m_buffer);
        if (effect->m_unkc8) {
            effect->m_unkc8->Release();
            effect->m_unkc8 = 0;
        }
        if (effect->m_buffer3D) {
            effect->m_buffer3D->Release();
            effect->m_buffer3D = 0;
        }
        effect->m_buffer->Release();
        effect->m_buffer = 0;
    }
}

// OG 0x004efdd0
unsigned int cSoundOutput3D::GetSampleRate(const void *wave, unsigned int unused)
{
    WAVEFORMATEX *header = 0;
    unsigned char *data = 0;
    int size = 0;
    if (DSParseWaveResource(wave, &header, &data, &size, 0) && header && data && size > 0)
        return header->nSamplesPerSec;
    return 0;
}

// OG 0x004efe40
int cSoundOutput3D::Stop(IDirectSoundBuffer *buffer)
{
    if (buffer == 0)
        return 0;
    if (cSoundOutput3D::IsPlaying(buffer) && buffer->Stop() != DS_OK)
        return 0;
    return 1;
}

// OG 0x004efe80
int cSoundOutput3D::SetFrequency(IDirectSoundBuffer *buffer, int frequency)
{
    int result = 1;
    if (buffer == 0)
        return 0;
    if (frequency < DSBFREQUENCY_MIN)
        frequency = DSBFREQUENCY_MIN;
    else if (frequency > DSBFREQUENCY_MAX)
        frequency = DSBFREQUENCY_MAX;
    if (buffer->SetFrequency(frequency) != DS_OK) {
        Fatal("DXS_SetBufferFrequency:IDirectSoundBuffer_SetFrequency, frequency=%d", frequency);
        result = 0;
    }
    return result;
}

// Where a sound comes from: its own position unless a body carries it. [inferred], always inlined
inline void GetEffectPosition(cPS2SoundEffect *effect, Vector *position)
{
    if (effect->m_hasOwner == 0)
        *position = effect->m_position;
    else if (SoundOwnerHasBody(effect->m_owner))
        GetSoundOwnerPosition(effect->m_owner, position);
    else
        *position = effect->m_position;
}

// The position within the nearest listener's range, and the owner's velocity; an effect without its own place goes
// where the first listener is. (OG 0x004efee0)
static cPS2SoundInterface *effectSoundSystem;   // 0x006e47e8
void cSoundOutput3D::UpdateEffect(cPS2SoundEffect *effect)
{
    IDirectSoundBuffer *buffer = effect->m_buffer;
    if (buffer == 0)
        return;
    if (!effectSoundSystem)
        effectSoundSystem = (cPS2SoundInterface *)cSoundInterface::GetSoundSystem(1);
    if (effect->m_buffer3D == 0)
        Create3DBuffer(effect);

    IDirectSound3DBuffer *buffer3D = effect->m_buffer3D;
    cSoundListener *listener = 0;
    if (effect->m_flags & 0x80) {
        if (buffer3D == 0)
            return;
        sSoundVector position;
        GetEffectPosition(effect, &position);
        effectSoundSystem->GetNearestListener(&position, &listener);
        if (listener) {
            sSoundVector listenerPosition;
            if (listener->m_index == 0) {
                buffer3D->SetPosition(position.x, position.y, position.z, DS3D_DEFERRED);
                GetSoundOwnerPosition(listener->m_object, &listenerPosition);
                position -= listenerPosition;
                float farness = (position.GetLength() - effect->m_maxDistance) * 0.02f;
                if (farness > 1.0f)
                    farness = 1.0f;
                else if (farness < 0.0f)
                    farness = 0.0f;
                effect->m_fadeLevel *= 1.0f - farness;
            } else {
                // DirectSound knows only the first listener: move the sound by the distance between the two.
                sSoundVector otherPosition;
                GetSoundOwnerPosition(effectSoundSystem->m_listeners[0].m_object, &listenerPosition);
                GetSoundOwnerPosition(listener->m_object, &otherPosition);
                position -= otherPosition;
                position += listenerPosition;
                buffer3D->SetPosition(position.x, position.y, position.z, DS3D_DEFERRED);
                position -= listenerPosition;
                float distance = position.GetLength();
                float range = effect->m_minDistance + effect->m_maxDistance;
                float nearness = (range - distance) / range;
                if (nearness > 1.0f)
                    nearness = 1.0f;
                else if (nearness < 0.0f)
                    nearness = 0.0f;
                effect->m_fadeLevel *= nearness;
            }

            if (effect->m_hasOwner == 0) {
                position = effect->m_velocity;
                buffer3D->SetVelocity(position.x, position.y, position.z, DS3D_DEFERRED);
            } else if (SoundOwnerHasBody(effect->m_owner)) {
                if (effect->m_flags & 0x40) {
                    GetSoundOwnerVelocity(effect->m_owner, &position);
                    buffer3D->SetVelocity(position.x, position.y, position.z, DS3D_DEFERRED);
                } else {
                    listener = &effectSoundSystem->m_listeners[0];
                    if (listener && listener->m_inUse) {
                        GetSoundOwnerVelocity(listener->m_object, &position);
                        buffer3D->SetVelocity(position.x, position.y, position.z, DS3D_DEFERRED);
                    }
                }
            }
        }
    } else {
        if (buffer3D == 0)
            return;
        listener = &effectSoundSystem->m_listeners[0];
        if (listener && listener->m_inUse) {
            sSoundVector place;
            GetSoundOwnerPosition(listener->m_object, &place);
            buffer3D->SetPosition(place.x, place.y, place.z, DS3D_DEFERRED);
            GetSoundOwnerVelocity(listener->m_object, &place);
            buffer3D->SetVelocity(place.x, place.y, place.z, DS3D_DEFERRED);
        }
    }

    float volume = effectSoundSystem->m_masterVolRight * effect->m_fadeLevel * effect->m_volRight;
    float power = VolumeToPower(volume);
    buffer->SetVolume((long)((power * 10.0f - 10.0f) * 1000.0f));
}

// OG 0x004f02f0
void cSoundOutput3D::Create3DBuffer(cPS2SoundEffect *effect)
{
    if (effect->m_owner && effect->m_buffer->QueryInterface(IID_IDirectSound3DBuffer, (void **)&effect->m_buffer3D) == DS_OK) {
        if (effect->m_minDistance > effect->m_maxDistance || effect->m_maxDistance < 0.0f || effect->m_minDistance < 0.0f)
            MyPrintf("Sound Distance weirdness: min %f \tmax %f OBJECT %s", effect->m_minDistance, effect->m_maxDistance, effect->m_ownerName.d);
        effect->m_buffer3D->SetMinDistance(effect->m_minDistance, DS3D_DEFERRED);
        effect->m_buffer3D->SetMaxDistance(effect->m_maxDistance, DS3D_DEFERRED);
    }
}

// cSoundOutput3D::UpdateListener()  (OG 0x004f03b0) -- move the DirectSound listener to the first listener's object.
static cPS2SoundInterface *listenerSoundSystem;   // 0x006e47ec
void cSoundOutput3D::UpdateListener()
{
    if (!listenerSoundSystem)
        listenerSoundSystem = (cPS2SoundInterface *)cSoundInterface::GetSoundSystem(1);
    if (!listenerSoundSystem->HasListeners())
        return;

    cSoundListener *listener = &listenerSoundSystem->m_listeners[0];
    Vector front;
    Vector up;
    Vector right;
    GetSoundOwnerPosition(listener->m_object, &front);
    if (!m_listener)
        return;
    m_listener->SetPosition(front.x, front.y, front.z, DS3D_DEFERRED);
    GetSoundOwnerVelocity(listener->m_object, &front);
    m_listener->SetVelocity(front.x, front.y, front.z, DS3D_DEFERRED);
    GetSoundOwnerAxes(listener->m_object, &right, &up, &front);
    m_listener->SetOrientation(front.x, front.y, front.z, up.x, up.y, up.z, DS3D_DEFERRED);

    HRESULT result = m_listener->CommitDeferredSettings();
    if (result != DS_OK) {
        ReportDirectSoundError(result, "DS3D Get3dbufint failed");
        Fatal("commit deferred failed");
    }
}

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

// OG 0x004f0c50
IDirectSoundBuffer *cSoundOutputStereo::CreateBuffer(const void *wave, unsigned int flags)
{
    void *block1 = 0;
    int size1 = 0;
    int written1 = 0;
    void *block2 = 0;
    int size2 = 0;
    int written2 = 0;
    WAVEFORMATEX *header = 0;
    unsigned char *data = 0;
    int size = 0;
    int encoding = 0;

    if (m_device == 0)
        return 0;
    if (!DSParseWaveResource(wave, &header, &data, &size, &encoding) || header == 0 || data == 0 || size <= 0)
        return 0;

    IDirectSoundBuffer *buffer;
    DSBUFFERDESC desc;
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DSBCAPS_CTRLFREQUENCY | DSBCAPS_CTRLPAN | DSBCAPS_CTRLVOLUME;
    desc.dwBufferBytes = size;
    desc.lpwfxFormat = header;
    if (m_device->CreateSoundBuffer(&desc, &buffer, 0) != DS_OK)
        return 0;
    if (buffer->Lock(0, size, &block1, (DWORD *)&size1, &block2, (DWORD *)&size2, DSBLOCK_ENTIREBUFFER) != DS_OK) {
        buffer->Release();
        return 0;
    }
    if (size1 > size)
        size1 = size;
    if (block1 && size1 > 0) {
        DSCopyWaveData(block1, data, size1, encoding);
        size -= size1;
        data += size1;
        written1 = size1;
    }
    if (size2 > size)
        size2 = size;
    if (block2 && size2 > 0) {
        DSCopyWaveData(block2, data, size2, encoding);
        size -= size2;
        data += size2;
        written2 = size2;
    }
    if (buffer->Unlock(block1, written1, block2, written2) != DS_OK) {
        buffer->Release();
        return 0;
    }
    return buffer;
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

// cSoundOutputBasic::cSoundOutputBasic(HWND)  (OG 0x004f0aa0)
cSoundOutputBasic::cSoundOutputBasic(HWND window)
{
    m_status = 0;
    m_primaryBuffer = 0;
    m_device = 0;
    Initialise(window);
}

// cSoundOutputBasic::~cSoundOutputBasic()  (OG 0x004f0af0, deleting destructor 0x004f0ad0)
cSoundOutputBasic::~cSoundOutputBasic()
{
    Release();
}

// The same in mono. (OG 0x004f0b10)
void cSoundOutputBasic::Initialise(HWND window)
{
    if (DirectSoundCreate8(0, &m_device, 0) != DS_OK)
        return;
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
    format.nChannels = 1;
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

// OG 0x004f0e30
void cSoundOutputBasic::ReleaseBuffer(IDirectSoundBuffer **buffer)
{
    if (*buffer) {
        cSoundOutputBasic::Stop(*buffer);
        (*buffer)->Release();
        *buffer = 0;
    }
}

// OG 0x004f0e60
IDirectSoundBuffer *cSoundOutputBasic::DuplicateBuffer(IDirectSoundBuffer *buffer)
{
    if (buffer == 0)
        return 0;
    if (m_device->DuplicateSoundBuffer(buffer, &buffer) != DS_OK)
        return 0;
    m_device->Compact();
    return buffer;
}

// OG 0x004f0ea0
void cSoundOutputBasic::ReleaseEffect(cPS2SoundEffect *effect)
{
    if (effect->m_buffer) {
        Stop(effect->m_buffer);
        effect->m_buffer->Release();
        effect->m_buffer = 0;
    }
}

// OG 0x004f0ed0
int cSoundOutputBasic::Play(IDirectSoundBuffer *buffer, unsigned int loop)
{
    if (buffer == 0)
        return 0;
    if (cSoundOutputBasic::IsPlaying(buffer) == 0 && buffer->Play(0, 0, loop ? DSBPLAY_LOOPING : 0) != DS_OK)
        return 0;
    return 1;
}

// OG 0x004f0f20
int cSoundOutputBasic::IsPlaying(IDirectSoundBuffer *buffer)
{
    DWORD status;
    if (buffer == 0)
        return 0;
    if (buffer->GetStatus(&status) != DS_OK)
        return 0;
    return status & DSBSTATUS_PLAYING;
}

// OG 0x004f0f50
int cSoundOutputBasic::SetFrequency(IDirectSoundBuffer *buffer, int frequency)
{
    int result = 1;
    DWORD current;
    if (buffer == 0)
        return 0;
    if (frequency < DSBFREQUENCY_MIN)
        frequency = DSBFREQUENCY_MIN;
    else if (frequency > DSBFREQUENCY_MAX)
        frequency = DSBFREQUENCY_MAX;
    if (buffer->GetFrequency(&current) != DS_OK || current != frequency) {
        if (buffer->SetFrequency(frequency) != DS_OK)
            result = 0;
    }
    return result;
}

// OG 0x004f0fb0
int cSoundOutputBasic::Rewind(IDirectSoundBuffer *buffer)
{
    if (buffer == 0)
        return 0;
    return buffer->SetCurrentPosition(0) == DS_OK;
}

// DirectSound takes an attenuation in hundredths of a decibel. [inferred], always inlined
inline void SetBufferVolume(IDirectSoundBuffer *buffer, float volume)
{
    long attenuation = (long)((VolumeToPower(volume) * 4.0f - 4.0f) * 1000.0f);
    buffer->SetVolume(attenuation);
}

// Fades the effect with the distance to the nearest listener: silent from 200 units on. (OG 0x004f0fd0)
static cPS2SoundInterface *basicSoundSystem;   // 0x006e4800
void cSoundOutputBasic::UpdateEffect(cPS2SoundEffect *effect)
{
    IDirectSoundBuffer *buffer = effect->m_buffer;
    if (buffer == 0)
        return;
    if (!basicSoundSystem)
        basicSoundSystem = (cPS2SoundInterface *)cSoundInterface::GetSoundSystem(1);
    if (effect->m_silent == 1) {
        buffer->SetVolume(-8000);
        return;
    }

    if (effect->m_flags & 0x80) {
        sSoundVector position;
        sSoundVector listenerPosition;
        GetEffectPosition(effect, &position);

        cSoundListener *listener = 0;
        basicSoundSystem->GetNearestListener(&position, &listener);
        if (listener)
            GetSoundOwnerPosition(listener->m_object, &listenerPosition);
        position -= listenerPosition;
        float nearness = (200.0f - position.GetLength()) * 0.005f;
        if (nearness > 1.0f)
            nearness = 1.0f;
        else if (nearness < 0.0f)
            nearness = 0.0f;
        SetBufferVolume(buffer, basicSoundSystem->m_masterVolRight * effect->m_fadeLevel * effect->m_volRight * nearness);
    } else {
        SetBufferVolume(buffer, basicSoundSystem->m_masterVolRight * effect->m_volRight);
    }
}

// ---- the objects that make and hear sounds ----

// OG 0x004f11a0
cObject *FindSoundOwner(String24 name)
{
    return EnsureGetcObject(name, 1, 0);
}

// OG 0x004f11c0
int SoundOwnerHasBody(void *owner)
{
    if (owner == 0)
        return 0;
    return ((cObject *)owner)->m_physics != 0;
}

// OG 0x004f11e0
void GetSoundOwnerPosition(void *owner, Vector *position)
{
    if (SoundOwnerHasBody(owner)) {
        Vector place = *((cObject *)owner)->m_physics->GetPosition();
        position->x = place.x;
        position->y = place.y;
        position->z = place.z;
    } else {
        position->x = 0.0f;
        position->y = 0.0f;
        position->z = 0.0f;
    }
}

// OG 0x004f1240
void GetSoundOwnerVelocity(void *owner, Vector *velocity)
{
    if (owner)
        *velocity = ((cMobilePhysics *)((cObject *)owner)->m_physics)->m_vel;
}

// OG 0x004f1270
void GetSoundOwnerAxes(void *owner, Vector *right, Vector *up, Vector *front)
{
    if (owner) {
        Matrix rotation = *((cObject *)owner)->m_physics->GetRotationMat();
        float x = rotation.m[0], y = rotation.m[3], z = rotation.m[6];
        right->x = x;
        right->y = y;
        right->z = z;
        x = rotation.m[1], y = rotation.m[4], z = rotation.m[7];
        up->x = x;
        up->y = y;
        up->z = z;
        x = rotation.m[2], y = rotation.m[5], z = rotation.m[8];
        front->x = x;
        front->y = y;
        front->z = z;
    }
}

// OG 0x004f12e0
float GetSoundFrameTime()
{
    return 1.0f / cApplication::GetApp()->GetPhysicsFPS();
}
