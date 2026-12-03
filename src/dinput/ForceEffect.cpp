// ForceEffect.cpp -- PC DirectInput 8 force-feedback effect wrapper (LR2, PC).
// Cluster 0x004ed520-0x004ed7c0: a cForceEffect owning an IDirectInputEffect (@+0x04). Each setter
// builds a DIEFFECT parameter block (a per-parameter Build_* helper) and pushes it to the effect via
// IDirectInputEffect::SetParameters (vtable[0x18]) with effect-specific DIEP_* flags; Stop() calls
// IDirectInputEffect::Stop (vtable[0x20]). No PS2 twin (PS2 rumble = pad API) -> local ordinal names
// ApplyA..ApplyG + TODO. **This .obj keeps frame pointers -> compile with /Oy- (base flags + /Oy-).**
// Uses the DX8 SDK dinput.h.
//
// cForceEffect: m_errCtx @+0x00 | IDirectInputEffect* m_effect @+0x04 | int m_dirty @+0x08 |
//   void* m_buildCtx @+0x0c | ... | int m_fieldE0 @+0xe0.

#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>

struct cForceEffect {
    void               *m_errCtx;    // +0x00
    IDirectInputEffect *m_effect;    // +0x04
    int                 m_dirty;     // +0x08
    void               *m_buildCtx;  // +0x0c

    void ApplyA(int a, int b);       // FUN_004ed520 (flags 0x20000140, no null-guard)
    void ApplyB(int a);              // FUN_004ed580 (flags 0x20000100)
    void ApplyC(int a);              // FUN_004ed5e0 (flags 0x20000100)
    void ApplyD(int a, int b);       // FUN_004ed640 (flags 0x20000141)
    void ApplyE(int a, int b);       // FUN_004ed6a0 (flags 0x20000100)
    void ApplyF(int a, int b, int c);// FUN_004ed700 (flags 0x20000101)
    void ApplyG(int a, int b, int c);// FUN_004ed760 (flags 0x20000140)

    char m_pad[0xe0 - 0x10];         // +0x10..+0xdf
    int  m_fieldE0;                  // +0xe0
    bool Stop();                     // FUN_004ed7c0
};

// Per-parameter DIEFFECT builders (return the parameter block). cdecl.
extern "C" void *Build_004ec820(void *ctx, int a, int b);
extern "C" void *Build_004eca50(void *ctx, int a);
extern "C" void *Build_004ecbe0(void *ctx, int a);
extern "C" void *Build_004ecd70(void *ctx, int a, int b);
extern "C" void *Build_004ed030(void *ctx, int a, int b);
extern "C" void *Build_004ed250(void *ctx, int a, int b, int c);
extern "C" void *Build_00473140(void *ctx, int a, int b, int c);
// FUN_004aed00 -- log a failed DirectInput HRESULT with the API-name string. cdecl.
extern "C" void  LogError_004aed00(void *errCtx, HRESULT hr, const char *api);
extern "C" HRESULT g_lastHR;   // 0x006e4634  (shared last-HRESULT scratch; C linkage, as DInput*.cpp)

#define FE_SETP "IDirectInputEffect_SetParameters"

// FUN_004ed520 -- push a parameter update to the effect (no null-guard; flags 0x20000140).
void cForceEffect::ApplyA(int a, int b)
{
    void *p = Build_004ec820(m_buildCtx, a, b);
    g_lastHR = m_effect->SetParameters((LPCDIEFFECT)p, 0x20000140);
    if (g_lastHR != 0) {
        LogError_004aed00(m_errCtx, g_lastHR, FE_SETP);
        return;
    }
    m_dirty = 1;
}

// FUN_004ed580 -- flags 0x20000100.
void cForceEffect::ApplyB(int a)
{
    if (m_effect != 0) {
        void *p = Build_004eca50(m_buildCtx, a);
        g_lastHR = m_effect->SetParameters((LPCDIEFFECT)p, 0x20000100);
        if (g_lastHR != 0) {
            LogError_004aed00(m_errCtx, g_lastHR, FE_SETP);
            return;
        }
        m_dirty = 1;
    }
}

// FUN_004ed5e0 -- flags 0x20000100.
void cForceEffect::ApplyC(int a)
{
    if (m_effect != 0) {
        void *p = Build_004ecbe0(m_buildCtx, a);
        g_lastHR = m_effect->SetParameters((LPCDIEFFECT)p, 0x20000100);
        if (g_lastHR != 0) {
            LogError_004aed00(m_errCtx, g_lastHR, FE_SETP);
            return;
        }
        m_dirty = 1;
    }
}

// FUN_004ed640 -- flags 0x20000141.
void cForceEffect::ApplyD(int a, int b)
{
    if (m_effect != 0) {
        void *p = Build_004ecd70(m_buildCtx, a, b);
        g_lastHR = m_effect->SetParameters((LPCDIEFFECT)p, 0x20000141);
        if (g_lastHR != 0) {
            LogError_004aed00(m_errCtx, g_lastHR, FE_SETP);
            return;
        }
        m_dirty = 1;
    }
}

// FUN_004ed6a0 -- flags 0x20000100.
void cForceEffect::ApplyE(int a, int b)
{
    if (m_effect != 0) {
        void *p = Build_004ed030(m_buildCtx, a, b);
        g_lastHR = m_effect->SetParameters((LPCDIEFFECT)p, 0x20000100);
        if (g_lastHR != 0) {
            LogError_004aed00(m_errCtx, g_lastHR, FE_SETP);
            return;
        }
        m_dirty = 1;
    }
}

// FUN_004ed700 -- flags 0x20000101.
void cForceEffect::ApplyF(int a, int b, int c)
{
    if (m_effect != 0) {
        void *p = Build_004ed250(m_buildCtx, a, b, c);
        g_lastHR = m_effect->SetParameters((LPCDIEFFECT)p, 0x20000101);
        if (g_lastHR != 0) {
            LogError_004aed00(m_errCtx, g_lastHR, FE_SETP);
            return;
        }
        m_dirty = 1;
    }
}

// FUN_004ed760 -- flags 0x20000140.
void cForceEffect::ApplyG(int a, int b, int c)
{
    if (m_effect != 0) {
        void *p = Build_00473140(m_buildCtx, a, b, c);
        g_lastHR = m_effect->SetParameters((LPCDIEFFECT)p, 0x20000140);
        if (g_lastHR != 0) {
            LogError_004aed00(m_errCtx, g_lastHR, FE_SETP);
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
bool cForceEffect::Stop()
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
    return false;
}
