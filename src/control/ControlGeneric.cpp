// Control Generic.cpp — cController / cControlInterface (PC reconstruction). Byte-match target.
// PS2 oracle: Control Generic.cpp (LR2.MAP). Backend sp5/8966 /O2.
// See include/ControlGeneric.h for the PC cluster map + how the TU was located.

#include "ControlGeneric.h"
#include "MemorySystem.h"
#include "File.h"
#include "ControlData.h"
#include "NetworkControl.h"
#include "MathsConstants.h"

// cController(int deviceId)  (OG FUN_004b7b80, 0x004b7b80, 0x9c bytes; PS2 cController::cController(int))
// Init state, seed 14 default mappings {3,0,1,0,6,0}, then (for a real device) alloc the 64KB
// "Controller Data" capture buffer from the high heap.
// NEAR-MATCH 95.2% (behaviorally exact). Sole residual = a within-basic-block scheduling
// transposition: MSVC hoists `xor ecx,ecx` (persistent 0) + `mov edx,0Eh` (loop counter) to the
// function top, where the OG materializes them at point-of-use (after state=1, and in the loop
// preheader). Invariant across sp5/base/rtm/pack/pack5 and 3 loop shapes (up-for/down-for/do-while)
// -> a scheduling floor (no branch pins the constant placement inside the straight-line prologue).
cController::cController(int dev)
{
    state = 1;
    p4 = 0;
    p8 = 0;
    dataBuffer = 0;
    f12 = 0;
    f10 = 0;
    f11 = 0;
    mapCount = 0;
    cControllerMapper *p = mappings;
    for (int i = 14; i != 0; --i) {
        p->type = 3;
        p->a = 0;
        p->key = 1;
        p->b = 0;
        p->c = 6;
        p->d = 0;
        ++p;
    }
    f168 = 0;
    mapMax = -1;
    deviceId = dev;
    isNull = (dev == 0);
    f178 = 0;
    if (dev != 0) {
        dataBuffer = (cControlData *)cMemorySystem::GetMemorySys()->GetMemoryHigh(0x10000, (char *)"Controller Data");
    }
}

// GetMapping(unsigned int index)  (OG FUN_004b7e30, 0x004b7e30, 0xe bytes; PS2 cController::GetMapping)
// Return the address of mapping slot `index`. OG lowers &mappings[index] (mappings@0x18, 24B stride)
// to `this + (index*3+3)*8` == this + 0x18 + index*24.
cControllerMapper *cController::GetMapping(unsigned int index)
{
    return &mappings[index];
}

// --- cross-TU globals used by GetRealDevice ---------------------------------------------------
// Device-info singleton (pointer stored at 0x54a330); real device ids at +0x5c / +0x60.
struct sControlDevInfo { char pad[0x5c]; int dev1; int dev2; };
#include "ControlInterface.h"   // cControlInterface spine
// Device resolver singleton (pointer stored at 0x549e80); virtual slot 4 (vtable+0x10) resolves.
#include "InputManager.h"   // g_inputManager @0x00549e80 -- GetDevice (virtual slot 4)
#include "PoolConstants.h"
#include "GameControl.h"

// GetRealDevice()  (OG FUN_004b7dd0, 0x004b7dd0, 0x5e bytes; PS2 cController::GetRealDevice 0x21cb10)
// Resolve mapping[0]'s device kind to a concrete device handle. f168 overrides; kind 1/2 read the
// device-info singleton, kind 3 delegates to the resolver's virtual, else 0.
int cController::GetRealDevice()
{
    if (mapCount == 0) return 0;
    cControllerMapper *m = GetMapping(0);
    if (f168 != 0) return f168;
    int kind = m->key;
    switch (kind) {
    case 1: return ((sControlDevInfo *)g_controlInterface)->dev1;
    case 2: return ((sControlDevInfo *)g_controlInterface)->dev2;
    case 3: return (int)g_inputManager->GetDevice(m->b, 3);
    }
    return 0;
}

// ~cController()  (OG FUN_004b7c20, 0x004b7c20, 0x23 bytes; PS2 cController::~cController)
// Free the capture buffer (if any) via the memory system, then null it. Split GetMemorySys() so the
// object is evaluated before the dataBuffer arg is reloaded (matches the OG's post-call field reload).
cController::~cController()
{
    if (dataBuffer) {
        cMemorySystem *ms = cMemorySystem::GetMemorySys();
        ms->FreeMemory(dataBuffer);
    }
    dataBuffer = 0;
}

// cControlInterface::Shutdown()  (OG FUN_004b7d40, 0x004b7d40, 0x3d bytes; [inferred name])
// ShutdownThread (slot 1), then destroy + free every controller from the top down and null its slot.
// guard-on-(count-1) + counter-via-LEA reproduces `dec eax; js; lea p,[..+eax*4+0x2c]; lea n,[eax+1]`.
void cControlInterface::Shutdown()
{
    ShutdownThread();
    int i = count - 1;
    if (i >= 0) {
        cController **p = &controllers[i];
        int n = i + 1;
        do {
            cController *c = *p;
            if (c) {
                delete c;   // ~cController + operator delete
            }
            *p = 0;
            --p;
        } while (--n != 0);
    }
}

extern void *operator new(unsigned size);   // FUN_004a4190 ("Memory for New")

// cControlInterface::GetController(owner, mode, createFlag, deviceId)  (OG FUN_004b7f60, 0x004b7f60,
// 0xa3 bytes; PS2 0x21ccf0) - find the controller registered for (owner,mode); on miss, if createFlag
// and there's room (<12), allocate + construct one, tag it, and append.
cController *cControlInterface::GetController(void *owner, void *mode, int createFlag, int deviceId)
{
    int i = 0;
    if (count > 0) {
        cController **p = controllers;
        do {
            cController *c = *p;
            if (c->p4 == owner && c->p8 == mode) {
                return controllers[i];
            }
            ++i;
            ++p;
        } while (i < count);
    }
    if (createFlag == 0) {
        return 0;
    }
    if (i >= 0xc) {
        return controllers[0];
    }
    cController *nc = new cController(deviceId);
    controllers[count] = nc;
    controllers[count]->SetIds(owner, mode, 0);
    cController *ret = controllers[count];
    ++count;
    return ret;
}

// cControlInterface::Restart(int arg)  (OG FUN_004b7c70, 0x004b7c70, 0xcc bytes; PS2 0x21c9a0)
// Spin until the device layer is ready (LockControlInterface() != 0), reset the frame/timer accumulators, then re-arm
// every controller (device 0/1 by pause state), and on a full restart (arg==0) invalidate the
// last-used indices. Finish via UnlockControlInterface with the lock token.
// PAL 0x21c9a0 and PC 0x4b7c70 re-read the controller array after Stub.
// Do not retain a controller pointer across that call: it can invalidate the slot.
int cControlInterface::Restart(int arg)
{
    unsigned int r = LockControlInterface();
    while (r == 0) {
        r = LockControlInterface();
    }
    field64 = 0;
    field94 = 0;
    field84 = 0;
    field88 = 0;
    field18 = 0;
    for (int i = 0; i < count; ++i) {
        if (arg == 1 || controllers[i]->isNull == 1) {
            controllers[i]->deviceId = 0;
        } else {
            controllers[i]->deviceId = 1;
        }
        controllers[i]->Stub();
        controllers[i]->state = 1;
    }
    if (arg == 0) {
        field4 = -1;
        for (int i = 0; i < count; ++i) {
            controllers[i]->mapMax = -1;
        }
    }
    UnlockControlInterface(r);
    return 1;
}

// sEdgeControlData::MergeControlData(const sEdgeControlData&)  (OG FUN_004b9370, 0x004b9370, 0x32 bytes;
// PS2 0x21f390) - OR the four control-state masks of `o` into this frame's masks.
void sEdgeControlData::MergeControlData(const sEdgeControlData &o)
{
    buttons |= o.buttons;
    buttonEdge |= o.buttonEdge;
    analog |= o.analog;
    analogEdge |= o.analogEdge;
}

// --- analog decode constants (float globals) ---
// g_half52f408 (0x0052f408, dead-zone high edge) -- PoolConstants.h

// sEdgeControlData::CalculateEdgeValues(raw)  (OG FUN_004b92b0, 0x004b92b0, 0xb8 bytes; PS2 0x21f260)
// Decode a raw input frame into masks and compute the rising edges vs the previous frame. buttons =
// big-endian 16-bit of raw[0..1]; analog X/Y are signed sticks scaled + dead-zoned into direction bits
// (1=left,2=right,4=up,8=down). Edge masks are (~prev & current).
// FLOOR ~61.5% (behaviorally exact). x87 + frame-slot-reuse residual: the OG keeps x on the FPU stack
// across the X-branches and spills y to the DEAD `raw`-param stack slot [esp+0xc] (one slot, reused for
// the FILD int-scratch AND the y spill -> zero extra frame); MSVC reserves a fresh slot (push ecx),
// shifting every [esp+X] and cascading. Invariant across sp5/base/rtm (61.5%) + pack/pack5 (58.6%).
void sEdgeControlData::CalculateEdgeValues(cControlData &rawFrame)
{
    // Oracle sig is cControlData&; the PC body reads it as a raw byte frame (one-pointer ABI, unchanged).
    const unsigned char *raw = (const unsigned char *)&rawFrame;
    unsigned oldButtons = buttons;
    unsigned oldAnalog = analog;
    buttons = (raw[0] << 8) | raw[1];
    float x = (float)(signed char)raw[2] * gAnalogScale;
    analog = 0;
    float y = (float)(signed char)raw[3] * gAnalogScale;
    if (gAnalogThreshLo <= x) {
        if (g_half52f408 < x) {
            analog = 2;
        }
    } else {
        analog = 1;
    }
    if (gAnalogThreshLo <= y) {
        if (y > g_half52f408) {
            analog |= 8;
        }
    } else {
        analog |= 4;
    }
    analogEdge = ~oldAnalog & analog;
    buttonEdge = ~oldButtons & buttons;
}

// cControlInterface::ReplayAllowed()  (OG FUN_004b9280, 0x004b9280, 0x21 bytes; PS2 0x21f210)
// Replay is allowed only while every registered controller is still live (state != 0). Note the OG
// scans all controllers with no early-out (a stuck 0 just latches the result).
int cControlInterface::ReplayAllowed()
{
    int n = count;
    int result = 1;
    if (n > 0) {
        cController **p = controllers;
        do {
            if ((*p)->state == 0) {
                result = 0;
            }
            ++p;
        } while (--n != 0);
    }
    return result;
}

// cControlInterface::Initialise(uint a, uint b)  (OG FUN_004b7c50, 0x004b7c50, 0x1c bytes; PS2 0x21c980)
// Store the two config words, clear field1c, then start the input thread (virtual slot 0).
void cControlInterface::Initialise(unsigned a, unsigned b)
{
    fieldC = b;
    field8 = a;
    field1c = 0;
    InitialiseThread();
}

// The out-of-range "null" datum returned by GetData: a 4-byte object with an empty (but user-declared,
// hence non-trivial) dtor, so MSVC emits it as a function-local static with a one-time guard + atexit
// registration (the folded dtor thunk is the bare `ret` at 0x4b7ea0).
struct sNullControlData {
    union {
        cControlData data;
        struct {
            char a;
            char b;
            short c;
        };
    };
    sNullControlData() { c = 0; a = 0; b = 0; }
    ~sNullControlData() {}
};

// GetData(index)  (OG FUN_004b7e40, 0x004b7e40, 0x59 bytes; [inferred] - inlined on PS2)
// Return a pointer to the captured dword for `index` (14-bit wrap). Out of range (index past mapMax,
// unsigned) yields the shared static null datum instead.
char *cController::GetData(unsigned index)
{
    if (index > (unsigned)mapMax) {
        static sNullControlData nullData;
        return (char *)&nullData;
    }
    return (char *)&dataBuffer[index & 0x3fff];
}

// SetIds(owner, mode, unused)  (OG FUN_004b7d80, 0x004b7d80, 0x11 bytes; [inferred])
// Stash the requesting object + mode on the controller (p4/p8). The 3rd arg is consumed (ret 0xc) but
// unused - GetController passes 0, the assign-controls path passes 1.
void cController::SetIds(void *owner, void *mode, int unused)
{
    p4 = owner;
    p8 = mode;
}

// GetLastUsedData()  (OG FUN_004b7eb0, 0x004b7eb0, 0x5c bytes; [inferred] - inlined on PS2)
// Return the most-recently-used captured datum: no buffer -> the inline f10 field; mapMax unset (-1) ->
// this function's own static null datum; otherwise the datum at mapMax via GetData.
char *cController::GetLastUsedData()
{
    if (dataBuffer == 0) {
        return (char *)&f10;
    }
    static sNullControlData nullData;
    if (mapMax == -1) {
        return (char *)&nullData;
    }
    return GetData((unsigned)mapMax);
}

// cController::AddNewData(cControlData&, unsigned, unsigned)  (OG 0x004b7f20, 0x3e bytes; LR2.MAP
// AddNewData__11cControllerFR12cControlDataUiUi, Control Generic.cpp -- renamed 16.12.2026 from the invented
// SetDataRange). Store the sample into the captured-data buffer for every frame in [lo,hi] (wrapped to 14
// bits). If the range ran past the 0x3fff wrap boundary, invalidate the controller (state=0).
void cController::AddNewData(cControlData &data, unsigned lo, unsigned hi)
{
    for (; lo <= hi; ++lo) {
        dataBuffer[lo & 0x3fff] = data;
    }
    if (hi >= 0x4000) {
        state = 0;
    }
}

// AddNewMapping(const cControllerMapper& m)  (OG FUN_004b7da0, 0x004b7da0, 0x25 bytes; PS2 0x21cac0)
// Append a mapping to slot `mapCount` (6-dword copy), then bump the count. OG computes the dest as
// this + (mapCount+1)*0x18 (== &mappings[mapCount]) and copies via an explicit 6-iteration dword loop.
void cController::AddNewMapping(const cControllerMapper &m)
{
    mappings[mapCount] = m;   // 24B struct copy -> MSVC esi/edi rep-movsd; dst = &mappings[mapCount]
    ++mapCount;
}

// cControlInterface::ReassignController(void*, void*, int, int)  (OG FUN_004b8010, 0x004b8010, 0x29
// bytes; PS2 0x21ce00) -- reroute a racer's controller: fetch (or create) the controller for `a` and
// hand it the new owner/mode ids.
//
// THE SEVEN PUSHES ARE TWO INTERLEAVED ARGUMENT LISTS, not one seven-argument call. VC6 pushes
// SetIds' three arguments FIRST (1, d, b), then GetController's four (1, 0, c, a), calls
// GetController, and only then does `mov ecx,eax` and calls SetIds -- which consumes the three
// arguments that were already sitting on the stack. Both callees are byte-verified rows of this TU
// (GetController 0x004b7f60, SetIds 0x004b7d80), and `this` is never reloaded, so GetController is
// invoked on the incoming `this`.
void cControlInterface::ReassignController(void *a, void *b, int c, int d)
{
    GetController(a, (void *)c, 0, 1)->SetIds(b, (void *)d, 1);
}

// cControlInterface::AssignControls(cObject*, int, int, int)  (OG 0x004b8040, 0x1d1 bytes; PS2 0x0021ce50) -- make the
// controller for this owner and slot and, on request, give it default bindings: two axes and twelve buttons of the
// joypad when that joypad is present, else fixed keys.
void cControlInterface::AssignControls(void *owner, int mode, int deviceId, int useDefaults)
{
    GetController(owner, (void *)mode, 1, deviceId)->f168 = 0;
    if (useDefaults != 0) {
        cControllerMapper buttons[12];
        cControllerMapper axes[2];
        int i;
        if (g_inputManager->GetDevice(mode, 3) != 0) {
            for (i = 0; i < 2; i++) {
                axes[i].type = 0;
                axes[i].a = i & 1;
                axes[i].key = 3;
                axes[i].b = mode;
                axes[i].c = 0;
                axes[i].d = i & 1;
            }
            for (i = 0; i < 12; i++) {
                buttons[i].type = 3;
                buttons[i].a = i;
                buttons[i].key = 3;
                buttons[i].b = mode;
                buttons[i].c = 6;
                buttons[i].d = i;
            }
        } else {
            // DirectInput key codes: Z X and ; ' . 1 2 3
            unsigned char axisKeys[2] = { 0x2c, 0x2d };
            unsigned char buttonKeys[12] = { 0x27, 0x28, 0x34, 2, 3, 4 };
            for (i = 0; i < 2; i++) {
                axes[i].type = (i & 1) ? 2 : 1;
                axes[i].a = 0;
                axes[i].key = 1;
                axes[i].b = 0;
                axes[i].c = 6;
                axes[i].d = axisKeys[i];
            }
            for (i = 0; i < 12; i++) {
                buttons[i].type = 3;
                buttons[i].a = i;
                buttons[i].key = 1;
                buttons[i].b = 0;
                buttons[i].c = 6;
                buttons[i].d = buttonKeys[i];
            }
        }
        for (i = 0; i < 2; i++)
            AddNewMapping(owner, mode, axes[i]);
        for (i = 0; i < 12; i++)
            AddNewMapping(owner, mode, buttons[i]);
    }
}

// cControlInterface::AddNewMapping(cObject*, int, const cControllerMapper&)  (OG 0x004b8220, 0x22 bytes;
// PS2 0x0021d0c0). Find-or-(no create) the owner's controller, then append the mapping to it. The
// mapping ref is pushed FIRST (outer-call argument), the same interleave as ReassignController.
void cControlInterface::AddNewMapping(void *owner, int mode, const cControllerMapper &m)
{
    GetController(owner, (void *)mode, 0, 1)->AddNewMapping(m);
}

// ---------------------------------------------------------------------------------------------------
// MOVED HERE FROM src/random/Random.cpp AT t1264 -- the three WALL-CLOCK TIMING methods of the
// cControlInterface singleton @0x0054a330. LR2.MAP attests all three to Control Generic.cpp:
//
//   GetTime__17cControlInterfaceFR16cPhysicsTimeInfo          (func,global)  -> 0x004b8460
//   GetRealTimePhysicsFrame__17cControlInterfaceFRUiRUiRUi    (func,global)  -> 0x004b8520
//   GetRealTimeInputFrame__17cControlInterfaceFv              (func,global)  -> 0x004b8570
//
// and the ADDRESSES agree independently: all three sit inside this file's own rowed span
// 0x004b7b80..0x004b9370, with cControlInterface::PollInputDevices 0x004b85a0 immediately after them.
// include/ControlInterface.h has said so in prose since the 2026-07-30 alias collapse -- "its three
// timing methods 0x4b8460/0x4b8520/0x4b8570 sit inside this class's cluster ... still DEFINED there,
// against a local cRandSeedView, not here." The sixth tick in this run where the answer was already
// written beside the field that contradicted it.
//
// RENAMED 2026-12-05 onto the attested cControlInterface methods (was a cast-reached `cRandSeedView` with
// int* / three int* signatures); cPhysicsTimeInfo now lives in include/ControlInterface.h.

// The clock singleton (FUN_004b2960) whose vtable slot 3 fills two raw time words (sec, usec).
struct cClockView {
    virtual void c0(); virtual void c1(); virtual void c2();
    virtual void GetRawTime(int *sec, int *usec);   // slot 3 (byte 0xc)
};
extern cClockView *GetClock_4b2960();   // 0x004b2960

// cControlInterface::GetTime(cPhysicsTimeInfo&)  (OG 0x004b8460, 0xb3 bytes; thiscall, RET 4; PS2 0x0021d5f0) --
// read the clock singleton's raw sec/usec, compute the total tick count = usec*scale/1e6 + sec*scale
// (scale = field8), then EITHER (field64 == 1) report the frozen snapshot field74/78/80, OR compute the
// elapsed delta since the recorded start (field84/88/94), normalising negative usec by borrowing whole
// seconds (+1e6).
// PS2 0x21d5f0 statement shape (in-place -= on the info fields, sec*scale term first): 75.2 (was 60.6
// with the d local). Residual: VC6 here keeps sec/usec in EBP/ECX across the branch; the OG reloads them.
void cControlInterface::GetTime(cPhysicsTimeInfo &info)
{
    GetClock_4b2960()->GetRawTime(&info.m_sec, &info.m_usec);
    info.m_ticks = info.m_sec * field8 + (unsigned)(info.m_usec * field8) / 1000000;
    if (field64 == 1) {
        info.m_elapsedSec = m_pausedTime.m_elapsedSec;
        info.m_elapsedUsec = m_pausedTime.m_elapsedUsec;
        info.m_elapsedTicks = m_pausedTime.m_elapsedTicks;
    } else {
        info.m_elapsedSec = info.m_sec;
        info.m_elapsedUsec = info.m_usec;
        info.m_elapsedUsec -= field88;
        while (info.m_elapsedUsec & 0x80000000) {
            info.m_elapsedUsec += 1000000;
            info.m_elapsedSec--;
        }
        info.m_elapsedSec -= field84;
        info.m_elapsedTicks = info.m_ticks;
        info.m_elapsedTicks -= field94;
    }
}

// cControlInterface::GetRealTimePhysicsFrame(uint&,uint&,uint&)  (OG 0x004b8520, 0x4b bytes; thiscall, RET 0xc;
// PS2 0x0021d720) -- read the clock into a fresh (zeroed) cPhysicsTimeInfo and hand back the elapsed
// seconds, microseconds and ticks.
void cControlInterface::GetRealTimePhysicsFrame(unsigned int &sec, unsigned int &usec, unsigned int &ticks)
{
    cPhysicsTimeInfo info;
    GetTime(info);
    sec = info.m_elapsedSec;
    usec = info.m_elapsedUsec;
    ticks = info.m_elapsedTicks;
}

// cControlInterface::GetRealTimeInputFrame()  (OG 0x004b8570, 0x2b bytes; PS2 0x0021d8d0) -- the current input
// frame: elapsed ticks / the input-frame divisor (fieldC) + 1 (unsigned divide). Random.cpp seeds its streams
// with it.
int cControlInterface::GetRealTimeInputFrame()
{
    unsigned int sec, usec, ticks;
    GetRealTimePhysicsFrame(sec, usec, ticks);
    return ticks / fieldC + 1;
}

// cControlInterface::PollInputDevices(int)  (OG 0x004b85a0, 0x14e bytes; PS2 0x0021d940). Under the interface lock:
// when the real-time input frame has moved on (or nothing was captured yet) the frames since the last poll are new;
// on new frames or `force` refresh the two devices, poll the input system and decode every live controller, then
// append the new frames to each real controller's buffer. Returns whether there were new frames.
// The controller-sample reset is cControlData::ClearData's body (the PS2 inlines that same-TU function); the PC
// keeps its out-of-line copy in Secondaries.cpp, so it is spelled out here -- TODO: make ClearData a header inline.
int cControlInterface::PollInputDevices(int force)
{
    unsigned int lock = LockControlInterface();
    if (lock == 0)
        return 0;
    unsigned int frame = GetRealTimeInputFrame();
    int newData;
    unsigned int first;
    unsigned int last;
    int numFrames;
    if (frame > (unsigned int)field4 || field4 == -1) {
        newData = 1;
        last = frame;
        if (field4 == -1)
            first = 0;
        else
            first = field4 + 1;
        numFrames = frame - first + 1;
    } else {
        newData = 0;
        numFrames = 0;
    }
    field4 = frame;
    int i;
    if (newData | force) {
        m_device1 = g_inputManager->GetDevice(0, 1);
        m_device2 = g_inputManager->GetDevice(0, 2);
        g_inputManager->Poll();
        for (i = 0; i < count; i++) {
            cController *c = controllers[i];
            if (c->f178 == 0) {
                for (int j = 0; j < 2; j++)
                    c->sample.m_axis[j] = 0;
                c->sample.m_buttons[0] = 0;
                c->sample.m_buttons[1] = 0;
                PollInputDevice(c, numFrames);
            }
        }
    }
    if (newData == 1) {
        for (i = 0; i < count; i++) {
            cController *c = controllers[i];
            if (c->deviceId == 1 && c->isNull == 0 && c->f178 == 0)
                c->AddNewData(c->sample, first, last);
        }
    }
    UnlockControlInterface(lock);
    return newData;
}

// cControlInterface::SetPaused(int)  (OG 0x004b8f40, 0xeb bytes; PS2 0x0021eeb0). Pausing snapshots the clock
// into m_pausedTime (GetTime then reports that frozen elapsed time); un-pausing moves the recorded start
// (field84/88/94) forward by the paused span, borrowing/carrying microseconds like GetTime.
void cControlInterface::SetPaused(int paused)
{
    if (field64 != paused) {
        if (paused == 1) {
            GetTime(m_pausedTime);
        } else {
            cPhysicsTimeInfo now;
            GetTime(now);
            now.m_usec -= m_pausedTime.m_usec;
            while (now.m_usec & 0x80000000) {
                now.m_usec += 1000000;
                now.m_sec--;
            }
            now.m_sec -= m_pausedTime.m_sec;
            field88 += now.m_usec;
            while (field88 >= 1000000) {
                field88 -= 1000000;
                field84++;
            }
            field84 += now.m_sec;
            now.m_ticks -= m_pausedTime.m_ticks;
            field94 += now.m_ticks;
        }
        field64 = paused;
    }
}
// ---------------------------------------------------------------------------------------------------
// ---------------------------------------------------------------------------------------------------
// cControlInterface::PollInputDevice(cController *, unsigned int)  (OG 0x004b86f0, 0x80d bytes;
// PS2 cControlInterface::PollInputDevice(cController*,unsigned int) 0x0021dc00, Control Generic.cpp).
//
// Decode ONE controller for ONE frame: walk ctl->mappings[0..mapCount), resolve each mapping's input
// device, poll it through the device vtable, and write the decoded result into ctl->f10 (button byte B,
// bits 8..15), ctl->f11 (button byte A, bits 0..7) and ctl->f12[] (axis bytes). Returns 1, or 0 when
// ctl->f178 is set. Called once per controller by cControlInterface::PollInputDevices (0x004b85a0) at
// 0x004b8674 -- the only call site in the image; two stack dwords, callee-cleaned (`ret 0x8` at both
// exits), and NOT a vtable slot (no imm32 == 0x004b86f0 exists anywhere file-backed).
//
// m->key picks the device (1 -> this+0x5c, 2 -> this+0x60, 3 -> the resolver virtual, 0/>3 -> skip),
// m->c (0..7) picks the DECODE, m->type picks the field a value lands in (0 = axis, 3/4 = button,
// 1/2 = ignored), m->a is DUAL-ROLE (axis index 0/1 in the value paths, bit index 0..15 in the button
// paths: <=7 addresses ctl->f11, >=8 addresses ctl->f10 at bit m->a-8), m->d is the element id handed
// to every device poll, m->b the hardware id handed to the resolver.
//
// flags[i] bit0 = the axis was seen this frame, bit1 = it was driven past the dead-zone edge; the tail
// loop turns those into ctl->f12[i] = clamp(values[i],-1,+1) * 127 rounded by __ftol. `forceNeutral`
// (ctl->isNull or the singleton's +0x64) pins a driven axis to +-1.0f instead of ramping it by the
// frame scale.
//
// EXTENT: terminator `c2 08 00` RET 8 at 0x004b8efa, last body byte 0x004b8efc; the three jump tables
// at 0x004b8f00/0x004b8f20/0x004b8f30 are this body's data and stay OUTSIDE the row (6-exclude /
// 0-include byte-gate convention), so --og-size is 0x80d and NOT 0x850/0x940.

// The device object behind +0x5c/+0x60 and the resolver. 25 vtable slots -- PROVEN from the PS2
// cInputDevice::__vt size 0x6C at LR2.MAP L21974 ((0x6C-8)/4 = 25), independently matching the retail
// pointer run that ends on data at 0x005359f0. This body uses slot 2 (+0x08, 2 sites) and slot 3
// (+0x0c, 6 sites) only; both take one stack arg and return a float in ST0, callee-cleaned (no
// ADD ESP,N follows any of the 8 sites). Class name [inferred]: the PC side is the dinput TU which has
// no PS2 twin, so PS2 cannot attest it -- do not canonicalize from here.
struct cInputDeviceView {
    virtual float vf0();
    virtual float vf1();
    virtual float PollValue(int id);   // vtable +0x08
    virtual float PollState(int id);   // vtable +0x0c
};

// ONE TU-local view of the fields this body needs from cControlInterface, so every access goes
// through the same cast: +0x20/+0x24 are FLOAT frame scales and +0x28 an int axis mode (the spine has
// `int field20_28[3]`), and +0x5c/+0x60 read as device objects (include/ControlInterface.h models that
// range as the tail of controllers[]; see its TODO-3 -- this view does not decide that question).
struct sPollIfaceView {
    char             pad[0x20];
    float            scale20;    // +0x20
    float            scale24;    // +0x24
    int              mode28;     // +0x28
    char             pad2c[0x30];
    cInputDeviceView *dev1;      // +0x5c
    cInputDeviceView *dev2;      // +0x60
};


// Button bit: m->a <= 7 addresses ctl->f11, m->a >= 8 addresses ctl->f10 at bit (m->a - 8). The OG
// emits SIX copies of these two blocks (0x4b8aa0/0x4b896c clear-f11, 0x4b8dbb/0x4b8bb5 set-f11,
// 0x4b8984/0x4b8dc4 clear-f10, 0x4b899a/0x4b8ddc set-f10), so they are written out per site here.
#define POLL_SET_BIT(BIT)  do { if ((BIT) <= 7) ctl->f11 |= (unsigned char)(1 << (BIT));            \
                                else ctl->f10 |= (unsigned char)(1 << ((BIT) - 8)); } while (0)
#define POLL_CLR_BIT(BIT)  do { if ((BIT) <= 7) ctl->f11 &= (unsigned char)~(1 << (BIT));           \
                                else ctl->f10 &= (unsigned char)~(1 << ((BIT) - 8)); } while (0)

// An axis driven past the positive / negative dead-zone edge: clamp-ramp by the frame scale, or pin to
// +-1.0f when the controller is neutral-forced.
#define POLL_AXIS_UP(AX)   do { if (forceNeutral) values[AX] = g_one52f2d0;                          \
                                else { values[AX] = scale20 + values[AX];                            \
                                       if (values[AX] > g_one52f2d0) values[AX] = g_one52f2d0; } } while (0)
#define POLL_AXIS_DOWN(AX) do { if (forceNeutral) values[AX] = g_neg1_52f2d4;                        \
                                else { values[AX] = values[AX] - scale20;                            \
                                       if (values[AX] < g_neg1_52f2d4) values[AX] = g_neg1_52f2d4; } } while (0)

// clamp(SRC,-1,+1) * 127 -> (char) via __ftol -> ctl->f12[IDX], WITHOUT writing the clamp back.
// MEASURED: every OG clamp arm multiplies its OWN operand and converts it in place -- the `< -1` arm
// loads the -1.0f GLOBAL rather than storing -1.0f into the datum: 0x4b886d `fld [0052f2d4]`,
// 0x4b8871 `fmul [00531934]`, call __ftol, 0x4b8876 `mov byte ptr [esi+edi+18],al`. SEVEN such
// multiply+ftol+store sites: 0x4b8876 (c3), 0x4b8904 (c4), 0x4b89d6 and 0x4b8a03 (c5), 0x4b8d23 and
// 0x4b8d69 (c7), 0x4b8ebd (tail loop). Assigning `EXPR = -1.0f` back makes the seven sites textually
// identical, so VC6 MERGES them into TWO shared blocks (2 __ftol calls, 587 insns vs OG 599) -- and
// it also corrupts the raw datum, which the OG leaves untouched.
#define POLL_AXIS_BYTE(EXPR, IDX)  do { if ((EXPR) < g_neg1_52f2d4)                                   \
                                ((unsigned char *)&ctl->f12)[(IDX)] =                                 \
                                    (char)(g_neg1_52f2d4 * g_127_531934);                              \
                                else if ((EXPR) > g_one52f2d0)                                        \
                                ((unsigned char *)&ctl->f12)[(IDX)] =                                 \
                                    (char)(g_one52f2d0 * g_127_531934);                                \
                                else ((unsigned char *)&ctl->f12)[(IDX)] =                            \
                                    (char)((EXPR) * g_127_531934); } while (0)

int cControlInterface::PollInputDevice(cController *ctl, unsigned int frame)
{
    // The raw datum doubles as the float temp every device poll stores into: ONE 4-byte slot (the OG
    // puts it in the dead arg1 slot) read both as bytes and as a float.
    union { int i; float f; unsigned char b[4]; } raw;
    raw.i = *(int *)ctl->GetLastUsedData();

    // The OG converts the frame count with a 32-bit `fild dword`, i.e. a SIGNED widening -- the source
    // cast through int even though the attested parameter type is unsigned int.
    float scale20 = (float)(int)frame * ((sPollIfaceView *)this)->scale20;
    float scale24 = (float)(int)frame * ((sPollIfaceView *)this)->scale24;

    if (ctl->f178 != 0) return 0;
    int flags[2] = { 0, 0 };
    float values[2];
    unsigned i;
    for (i = 0; i < 2; ++i)
        values[i] = (float)(signed char)raw.b[i + 2] * gAnalogScale;

    int seen = 1;
    int forceNeutral;
    if (ctl->isNull == 0 && g_controlInterface->field64 == 0) forceNeutral = 0;
    else forceNeutral = seen;

    for (i = 0; i < (unsigned)ctl->mapCount; ++i) {
        cControllerMapper *m = ctl->GetMapping(i);
        cInputDeviceView *dev;
        if (ctl->f168 != 0) {
            dev = (cInputDeviceView *)ctl->f168;
        } else switch (m->key) {
        case 1: dev = ((sPollIfaceView *)this)->dev1; break;
        case 2: dev = ((sPollIfaceView *)this)->dev2; break;
        case 3: dev = (cInputDeviceView *)g_inputManager->GetDevice(m->b, 3); break;
        default: continue;
        }
        if (dev == 0) continue;

        switch (m->c) {

        // ---- c == 3 (0x004b8800): poll +0x0c, store it, axis -> f12 / button -> f10|f11 ----
        case 3:
            raw.f = dev->PollState(m->d);
            switch (m->type) {
            case 0:  POLL_AXIS_BYTE(raw.f, m->a); break;
            case 3:
            case 4: {
                int bit = m->a;
                if (raw.f * g_half52f408 + g_one52f2d0 >= g_half52f408) POLL_SET_BIT(bit);
                else                                                    POLL_CLR_BIT(bit);
                break;
            }
            default: break;
            }
            break;

        // ---- c == 4 (0x004b888b): same, but only when the poll is negative (button value negated) ----
        case 4:
            raw.f = dev->PollState(m->d);
            if (raw.f >= g_zero52f2f0) continue;
            switch (m->type) {
            case 0:  POLL_AXIS_BYTE(raw.f, m->a); break;
            case 3:
            case 4: {
                int bit = m->a;
                if (raw.f * g_neg1_52f2d4 >= g_half52f408) POLL_SET_BIT(bit);
                else                                      POLL_CLR_BIT(bit);
                break;
            }
            default: break;
            }
            break;

        // ---- c == 5 (0x004b8919): same, but only when the poll is non-negative ----
        case 5:
            raw.f = dev->PollState(m->d);
            if (raw.f < g_zero52f2f0) continue;
            switch (m->type) {
            case 0:  POLL_AXIS_BYTE(raw.f, m->a); break;
            case 3:
            case 4: {
                int bit = m->a;
                if (raw.f >= g_half52f408) POLL_SET_BIT(bit);
                else                       POLL_CLR_BIT(bit);
                break;
            }
            default: break;
            }
            break;

        // ---- c == 0 (0x004b8a0f): axis ramp, or a bit-trick |v| threshold on a button ----
        case 0: {
            float v = dev->PollState(m->d);
            switch (m->type) {
            case 0: {
                int ax = m->a;
                flags[ax] |= seen;
                if (v < g_half52f408) {
                    if (v > gAnalogThreshLo) continue;
                    flags[ax] |= 2;
                    POLL_AXIS_DOWN(ax);
                } else {
                    flags[ax] |= 2;
                    POLL_AXIS_UP(ax);
                }
                break;
            }
            case 4: {
                int bit = m->a;
                raw.f = v;
                *(int *)&raw.f &= 0x7fffffff;
                if (raw.f >= g_half52f408) POLL_SET_BIT(bit);
                else                       POLL_CLR_BIT(bit);
                break;
            }
            case 3: {
                int bit = m->a;
                raw.f = v;
                *(int *)&raw.f &= 0x7fffffff;
                if ((raw.f >= g_half52f408 ? g_one52f2d0 : g_zero52f2f0) >= g_half52f408) POLL_SET_BIT(bit);
                else POLL_CLR_BIT(bit);
                break;
            }
            default: break;
            }
            break;
        }

        // ---- c == 1 (0x004b8b06): the negative-edge twin of c == 2 ----
        case 1:
            raw.f = dev->PollState(m->d);
            switch (m->type) {
            case 0: {
                int ax = m->a;
                flags[ax] |= seen;
                if (raw.f > gAnalogThreshLo) continue;
                flags[ax] |= 2;
                POLL_AXIS_DOWN(ax);
                break;
            }
            case 3:
            case 4: {
                int bit = m->a;
                if (raw.f <= gAnalogThreshLo) {
                    if (-raw.f >= g_half52f408) POLL_SET_BIT(bit);
                    else                        POLL_CLR_BIT(bit);
                }
                break;
            }
            default: break;
            }
            break;

        // ---- c == 2 (0x004b8b77): positive edge; a button is SET only, never cleared ----
        case 2: {
            raw.f = dev->PollState(m->d);
            switch (m->type) {
            case 0: {
                int ax = m->a;
                flags[ax] |= seen;
                if (raw.f < g_half52f408) continue;
                flags[ax] |= 2;
                POLL_AXIS_UP(ax);
                break;
            }
            case 3:
            case 4:
                if (raw.f >= g_half52f408) { int bit = m->a; POLL_SET_BIT(bit); }
                break;
            default: break;
            }
            break;
        }

        // ---- c == 6 (0x004b8c05): the +0x08 device poll, sub-switch on (type - 1) ----
        case 6: {
            raw.f = dev->PollValue(m->d);
            switch (m->type - 1) {
            case 0: {
                int ax = m->a;
                flags[ax] |= seen;
                if (raw.f < g_half52f408) continue;
                flags[ax] |= 2;
                POLL_AXIS_DOWN(ax);
                break;
            }
            case 1: {
                int ax = m->a;
                flags[ax] |= seen;
                if (raw.f < g_half52f408) continue;
                flags[ax] |= 2;
                POLL_AXIS_UP(ax);
                break;
            }
            case 2:
            case 3: {
                int bit = m->a;
                if (raw.f >= g_half52f408) POLL_SET_BIT(bit);
                else                   POLL_CLR_BIT(bit);
                break;
            }
            default: break;
            }
            break;
        }

        // ---- c == 7 (0x004b8ce7): the +0x08 poll again; type 1 goes to the axis byte ----
        case 7:
            raw.f = dev->PollValue(m->d);
            switch (m->type - 1) {
            case 0: {
                int ax = m->a;
                flags[ax] |= seen;
                if (raw.f < g_half52f408) continue;
                flags[ax] |= 2;
                POLL_AXIS_DOWN(ax);
                break;
            }
            case 1:  POLL_AXIS_BYTE(raw.f, m->a); break;
            case 2:
            case 3: {
                int bit = m->a;
                if (raw.f >= g_half52f408) POLL_SET_BIT(bit);
                else                       POLL_CLR_BIT(bit);
                break;
            }
            default: break;
            }
            break;

        default: continue;
        }
    }

    for (unsigned ax = 0; ax < 2; ++ax) {
        if (flags[ax] == seen) {
            if (forceNeutral) values[ax] = g_zero52f2f0;
            else switch (((sPollIfaceView *)this)->mode28) {
            case 1:
                if (values[ax] < g_zero52f2f0) {
                    values[ax] += scale24;
                    if (values[ax] > g_zero52f2f0) values[ax] = g_zero52f2f0;
                } else if (values[ax] > g_zero52f2f0) {
                    values[ax] -= scale24;
                    if (values[ax] < g_zero52f2f0) values[ax] = g_zero52f2f0;
                }
                break;
            case 2:
                values[ax] *= g_half52f408;
                break;
            default: break;
            }
        }
        if (flags[ax] != 0) {
            if (values[ax] < g_neg1_52f2d4) values[ax] = g_neg1_52f2d4;
            else if (values[ax] > g_one52f2d0) values[ax] = g_one52f2d0;
            ((unsigned char *)&ctl->f12)[ax] = (char)(values[ax] * g_127_531934);
        }
    }

    if (ctl->deviceId != 0) ctl->mapMax = field4;
    return seen;
}

// 0x004b8250, PAL 0x0021d140. The local replay path reads a captured cell
// directly. It does not poll a new device sample once the file has been loaded.
void cControlInterface::ReadController(void *obj, void *data, int mode, int force)
{
    static sNullControlData nullData;
    const cControlData &neutral = nullData.data;
    unsigned int frame = (unsigned int)field18 / fieldC;
    cController *controller = GetController(obj, (void *)mode, 0, 1);
    cControlData &out = *(cControlData *)data;
    out = neutral;
    if (controller != 0) {
        if (controller->f178 != 0 && frame > (unsigned int)field1c &&
            gpNetworkManager->AreWeBroadcastingControlData() &&
            !gpNetworkManager->IsFrameAvailable(controller, frame - field1c)) {
            gpNetworkManager->StopForData(controller, frame - field1c);
        }
        if (field64 == 1 || controller->isNull == 1 || force == 1) {
            PollInputDevices(1);
            out = controller->sample;
        } else {
            if (controller->f178 == 0) {
                while ((unsigned int)field4 < frame || field4 == -1) {
                    if (controller->deviceId != 1)
                        return;
                    PollInputDevices(0);
                }
            }
            if (controller->deviceId == 1) {
                if (gpNetworkManager->AreWeBroadcastingControlData() && controller->f178 == 0) {
                    cControlData sample = *(const cControlData *)controller->GetData(frame);
                    gpNetworkManager->BroadcastControlData(controller, sample, frame);
                }
                if (frame >= (unsigned int)field1c)
                    out = *(const cControlData *)controller->GetData(frame - field1c);
            } else {
                out = *(const cControlData *)controller->GetData(frame);
            }
        }
    }
    if (field68 == 1) {
        float steer = (float)out.m_axis[0] * (1.0f / 127.0f) * -1.0f;
        if (steer < -1.0f)
            steer = -1.0f;
        if (steer > 1.0f)
            steer = 1.0f;
        out.m_axis[0] = (signed char)(int)(steer * 127.0f);
    }
}

// cControlInterface::StartStopWatch() [inferred]  (OG 0x004b9030, 0x0d bytes)
void cControlInterface::StartStopWatch()
{
    GetTime(m_stopWatchStart);
}

// cControlInterface::GetStopWatch(unsigned int &, unsigned int &) [inferred]  (OG 0x004b9040, 0x6c bytes) -- the time since
// StartStopWatch, borrowing whole seconds like GetTime.
void cControlInterface::GetStopWatch(unsigned int &sec, unsigned int &usec)
{
    GetClock_4b2960()->GetRawTime(&m_stopWatchTime.m_sec, &m_stopWatchTime.m_usec);
    m_stopWatchTime -= m_stopWatchStart;
    sec = m_stopWatchTime.m_sec;
    usec = m_stopWatchTime.m_usec;
}

// PC 0x004b90b0 [inferred name]. The PAL Control Generic.cpp cluster goes
// from SetPaused straight to ReplayAllowed, and its race finish has no save call.
void cControlInterface::SaveControlData(int, const sFileName &name)
{
    struct {
        unsigned int signature;
        int version;
        int controllerCount;
        int frameCount;
    } header;
    int opened;
    cFile file(name.name, kFileWrite, &opened);
    if (opened != 0) {
        header.signature = 0x12344321;
        header.version = 1;
        if (field4 == -1) {
            header.controllerCount = 0;
            header.frameCount = 0;
        } else {
            header.controllerCount = count;
            header.frameCount = field4 + 1;
        }
        file.Write(&header, sizeof(header));
        for (int i = 0; i < count; ++i) {
            int recorded;
            if (controllers[i]->state == 1 && controllers[i]->dataBuffer != 0) {
                recorded = 1;
                file.Write(&recorded, sizeof(recorded));
                file.Write(controllers[i]->dataBuffer, 0x10000);
            } else {
                recorded = 0;
                file.Write(&recorded, sizeof(recorded));
            }
        }
    }
}

// PC 0x004b9190. PAL's race phase 0 goes directly from replay-checker setup
// to the story/restart logic. Only the PC race manager reads ControlData.dat.
void cControlInterface::LoadControlData(int, const sFileName &name)
{
    struct {
        unsigned int signature;
        int version;
        int controllerCount;
        int frameCount;
    } header;
    int opened;
    cFile file(name.name, kFileRead, &opened);
    if (opened != 0) {
        file.Read(&header, sizeof(header), 1);
        if (header.signature == 0x12344321 && header.version == 1 &&
            header.controllerCount == count) {
            Restart(0);
            for (int i = 0; i < count; ++i) {
                int recorded;
                file.Read(&recorded, sizeof(recorded), 1);
                if (recorded == 1) {
                    controllers[i]->deviceId = 0;
                    file.Read(controllers[i]->dataBuffer, 0x10000, 1);
                }
            }
        }
        if (header.frameCount == 0) {
            field4 = -1;
            return;
        }
        field4 = header.frameCount - 1;
    }
}
