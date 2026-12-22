// ForceEffect.cpp -- PC DirectInput 8 force-feedback effect wrapper (LR2, PC).
// Cluster 0x004ed520-0x004ed7c0: a cForceEffect owning an IDirectInputEffect (@+0x04). Each setter
// builds a DIEFFECT parameter block (a per-parameter Build_* helper) and pushes it to the effect via
// IDirectInputEffect::SetParameters (vtable[0x18]) with effect-specific DIEP_* flags; Stop() calls
// IDirectInputEffect::Stop (vtable[0x20]). No PS2 twin (PS2 rumble = pad API) -> local ordinal names
// ApplyA..ApplyG + TODO. **This .obj keeps frame pointers -> compile with /Oy- (base flags + /Oy-).**
// Uses the DX8 SDK dinput.h.

#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>

#include "ForceEffect.h"

// Per-parameter DIEFFECT builders (return the parameter block). cdecl.
extern "C" void *Build_004ec820(int numAxes, float a, float b);
extern "C" void *Build_004eca50(int numAxes, float a);
extern "C" void *Build_004ecbe0(int numAxes, float a);
extern "C" void *Build_004ecd70(int numAxes, float a, float b);
extern "C" void *Build_004ed030(int numAxes, float a, float b);
extern "C" void *Build_004ed250(int numAxes, float a, float b, float c);
extern "C" void *Build_00473140(int numAxes, float a, float b, float c);
// FUN_004aed00 -- log a failed DirectInput HRESULT with the API-name string. cdecl.
extern "C" void  LogError_004aed00(void *errCtx, HRESULT hr, const char *api);
extern "C" HRESULT g_lastHR;   // 0x006e4634  (shared last-HRESULT scratch; C linkage, as DInput*.cpp)

#define FE_SETP "IDirectInputEffect_SetParameters"

// Per-kind data-format descriptor builders (external; called by the cForceEffect ctor).
extern "C" void *BuildAxisFormat(unsigned type, int a, int b);         // FUN_004ec820
extern "C" void *BuildButtonFormat(unsigned type, int a);              // FUN_004ecbe0
extern "C" void *BuildPovFormat(unsigned type, int a);                 // FUN_004eca50
extern "C" void *BuildScaledFormat(unsigned type, int a, int b);       // FUN_004ed030
extern "C" void *BuildCurveFormat(unsigned type, int a, int b, int c); // FUN_00473140
extern "C" void *BuildRelFormat(unsigned type, int a, int b);          // FUN_004ecd70
extern "C" void *BuildDualFormat(unsigned type, int a, int b, int c);  // FUN_004ed250

// cForceEffect::cForceEffect()  (OG 0x004ec670, 0x10 bytes) -- the default ctor: zero the first four
// dwords and return `this`.
//   mov eax,ecx / xor ecx,ecx / mov [eax+0xc],ecx / mov [eax+4],ecx / mov [eax+8],ecx / mov [eax],ecx / ret
// The class is known from cGameController (DInputController.cpp), whose array of these also gets the
// ForceEffect.cpp methods.
// STORE ORDER IS +0xc, +4, +8, +0 -- NOT declaration order, so this must be a BODY of assignments; a
// member-init list would emit declaration order and mismatch.
cForceEffect::cForceEffect()
{
    m_numAxes = 0;
    m_effect = 0;
    m_dirty = 0;
    m_device = 0;
}

// cForceEffect::cForceEffect(device, kind, type)  (OG FUN_004ec680, 0x004ec680, 378B; [inferred])
// Build the parameter block for `kind` and let the device make the effect.
cForceEffect::cForceEffect(IDirectInputDevice8A *device, int kind, unsigned type)
{
    if (type > 2)
        type = 2;
    m_numAxes = type;
    m_fieldE0 = 0;
    m_effect = 0;
    m_dirty = 0;
    m_device = device;
    if (m_device == 0)
        return;
    void *desc;
    switch (kind) {
    case 0:
        desc = BuildAxisFormat(type, 0, 0);
        g_lastHR = device->CreateEffect(GUID_ConstantForce, (LPCDIEFFECT)desc, &m_effect, 0);
        return;
    case 1:
        desc = BuildButtonFormat(type, 0);
        g_lastHR = device->CreateEffect(GUID_Friction, (LPCDIEFFECT)desc, &m_effect, 0);
        return;
    case 2:
        desc = BuildPovFormat(type, 0);
        g_lastHR = device->CreateEffect(GUID_Spring, (LPCDIEFFECT)desc, &m_effect, 0);
        return;
    case 3:
        desc = BuildScaledFormat(type, 0x3f800000, 0);
        g_lastHR = device->CreateEffect(GUID_Sine, (LPCDIEFFECT)desc, &m_effect, 0);
        return;
    case 4:
        desc = BuildCurveFormat(type, 0x3f800000, 0, 0x3f000000);
        g_lastHR = device->CreateEffect(GUID_Square, (LPCDIEFFECT)desc, &m_effect, 0);
        return;
    case 5:
        desc = BuildRelFormat(type, 0, 0);
        g_lastHR = device->CreateEffect(GUID_ConstantForce, (LPCDIEFFECT)desc, &m_effect, 0);
        return;
    case 6:
        desc = BuildDualFormat(type, 0, 0, 0);
        g_lastHR = device->CreateEffect(GUID_Sine, (LPCDIEFFECT)desc, &m_effect, 0);
        break;
    }
}

// Empty; folded into the shared empty body 0x00479030.
cForceEffect::~cForceEffect()
{
}

// FUN_004ed520 -- push a parameter update to the effect (no null-guard; flags 0x20000140).
void cForceEffect::ApplyA(float a, float b)
{
    void *p = Build_004ec820(m_numAxes, a, b);
    g_lastHR = m_effect->SetParameters((LPCDIEFFECT)p, 0x20000140);
    if (g_lastHR != 0) {
        LogError_004aed00(m_device, g_lastHR, FE_SETP);
        return;
    }
    m_dirty = 1;
}

// FUN_004ed580 -- flags 0x20000100.
void cForceEffect::ApplyB(float a)
{
    if (m_effect != 0) {
        void *p = Build_004eca50(m_numAxes, a);
        g_lastHR = m_effect->SetParameters((LPCDIEFFECT)p, 0x20000100);
        if (g_lastHR != 0) {
            LogError_004aed00(m_device, g_lastHR, FE_SETP);
            return;
        }
        m_dirty = 1;
    }
}

// FUN_004ed5e0 -- flags 0x20000100.
void cForceEffect::ApplyC(float a)
{
    if (m_effect != 0) {
        void *p = Build_004ecbe0(m_numAxes, a);
        g_lastHR = m_effect->SetParameters((LPCDIEFFECT)p, 0x20000100);
        if (g_lastHR != 0) {
            LogError_004aed00(m_device, g_lastHR, FE_SETP);
            return;
        }
        m_dirty = 1;
    }
}

// FUN_004ed640 -- flags 0x20000141.
void cForceEffect::ApplyD(float a, float b)
{
    if (m_effect != 0) {
        void *p = Build_004ecd70(m_numAxes, a, b);
        g_lastHR = m_effect->SetParameters((LPCDIEFFECT)p, 0x20000141);
        if (g_lastHR != 0) {
            LogError_004aed00(m_device, g_lastHR, FE_SETP);
            return;
        }
        m_dirty = 1;
    }
}

// FUN_004ed6a0 -- flags 0x20000100.
void cForceEffect::ApplyE(float a, float b)
{
    if (m_effect != 0) {
        void *p = Build_004ed030(m_numAxes, a, b);
        g_lastHR = m_effect->SetParameters((LPCDIEFFECT)p, 0x20000100);
        if (g_lastHR != 0) {
            LogError_004aed00(m_device, g_lastHR, FE_SETP);
            return;
        }
        m_dirty = 1;
    }
}

// FUN_004ed700 -- flags 0x20000101.
void cForceEffect::ApplyF(float a, float b, float c)
{
    if (m_effect != 0) {
        void *p = Build_004ed250(m_numAxes, a, b, c);
        g_lastHR = m_effect->SetParameters((LPCDIEFFECT)p, 0x20000101);
        if (g_lastHR != 0) {
            LogError_004aed00(m_device, g_lastHR, FE_SETP);
            return;
        }
        m_dirty = 1;
    }
}

// FUN_004ed760 -- flags 0x20000140.
void cForceEffect::ApplyG(float a, float b, float c)
{
    if (m_effect != 0) {
        void *p = Build_00473140(m_numAxes, a, b, c);
        g_lastHR = m_effect->SetParameters((LPCDIEFFECT)p, 0x20000140);
        if (g_lastHR != 0) {
            LogError_004aed00(m_device, g_lastHR, FE_SETP);
            return;
        }
        m_dirty = 1;
    }
}

// FUN_004ed7c0 -- stop the effect if it is armed; brief settle delay; report success.
// FUNCTIONAL FLOOR (82.4%): the OG keeps the 2-iteration busy-wait (`mov eax,2; dec eax; jnz`) and
// zeroes m_fieldE0 through a shared xor'd register, but our /O2 eliminates the empty loop and stores the
// immediate directly. A dead-loop-elimination difference the source can't force without a volatile
// (which would emit a memory loop, not the OG's register loop). Behaviourally exact.
int cForceEffect::Stop()
{
    if (m_effect != 0 && m_dirty != 0) {
        g_lastHR = m_effect->Stop();
        m_dirty = 0;
        int i = 2;
        do {
            i = i - 1;
        } while (i != 0);
        m_fieldE0 = 0;
        return g_lastHR == 0;
    }
    return 0;
}

// FUN_004ed810 -- give the effect back to DirectInput and forget the device.
int cForceEffect::Release()
{
    if (m_effect != 0) {
        m_effect->Unload();
        m_effect->Release();
        m_effect = 0;
    }
    m_device = 0;
    m_dirty = 0;
    m_numAxes = 0;
    return 1;
}
