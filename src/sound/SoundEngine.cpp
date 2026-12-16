// SoundEngine.cpp -- cSoundInterface::GetSoundSystem(int), the sound-system singleton getter.
// PS2 twin: Sound Engine.cpp -> cSoundInterface::GetSoundSystem(int) @ PS2 0x002cdf70.
// PC OG: FUN_004af2f0 (0x6c bytes). Called from WinMain and AppMainLoop with quality=1. Lazy-inits the
// global sound system @0x0065312c on first call: cache a handle read by FUN_004ee6d0 into 0x653128,
// allocate the 0x2a624-byte sound object (FUN_004a4190), construct it (FUN_004af380 with FUN_0043dcd0's
// arg), then register a one-shot atexit teardown (thunk 0x4af2e0). Backend base.

// 0x004ee6d0 is SIX BYTES and does NO work: `a1 a0 a4 67 00` MOV EAX,[0x0067a4a0] / `c3` RET -- a plain
// read of the global at 0x0067a4a0. It is NOT a hardware bring-up; the caller merely caches what it
// returns into 0x653128. Corrected 2026-08-29 (tick 42); see its status.json row.
extern void *FUN_004ee6d0();                 // returns the global @0x0067a4a0 (result cached @0x653128)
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
#include <dsound.h>
#include "IntConstants.h"


extern "C" void sound_atexit_thunk();      // 0x004af2e0
extern "C" int  atexit(void (*func)());    // 0x00519f5e (CRT atexit)

// cSoundInterface::GetSoundSystem(int)  (OG FUN_004af2f0) -- return the singleton, constructing it on the
// first call with quality==1.
cSoundInterface *cSoundInterface::GetSoundSystem(int quality)
{
    if (g_soundSystem == 0 && quality == 1) {
        g_soundInit = FUN_004ee6d0();
        cSoundSystemBlock *blk = (cSoundSystemBlock *)FUN_004a4190(0x2a624);
        g_soundSystem = blk ? blk->Construct(FUN_0043dcd0()) : 0;
        if (g_soundAtexitOnce != 0) {
            g_soundAtexitOnce = 0;
            atexit(sound_atexit_thunk);
        }
    }
    return g_soundSystem;
}

void operator delete(void *p);   // 0x004a41b0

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

// cPS2SoundEffect::cPS2SoundEffect()  (PC 0x004b0340; PS2 __ct__15cPS2SoundEffectFv). The base vptr, the two
// String24 members and the own vptr are compiler-generated (this also emits cSoundEffect's ??_G 0x004b0370);
// where the PS2 body zeroes three fields, the PC body hands everything to its defaulting method.
cPS2SoundEffect::cPS2SoundEffect()
{
    Reset();
}

// Stop the CD track and the streamed file. (OG 0x004eec30)
void cPS2SoundInterface::StopMusic()
{
    CdStopTrack();
    ReleaseStreamingMusic();
}

// Music streaming, PC-only. (OG 0x004ef520)
void cPS2SoundInterface::StopStreamingMusic()
{
    if (m_musicCreated && m_musicStarted) {
        m_music->Stop();
        m_musicStarted = 0;
    }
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