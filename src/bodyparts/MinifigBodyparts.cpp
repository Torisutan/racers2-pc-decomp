// Minifig Bodyparts.cpp — cBodypartManager clean getters (PC reconstruction).
// PS2 oracle: Minifig Bodyparts.cpp. See include/Bodyparts.h for layout/anchors. Backend: base.

#include "Bodyparts.h"
#include "MathsConstants.h"
#include "MiniFigConstants.h"

// cBodypartManager::GetObjectSize()  (OG 0x00407f30, 6B) — sizeof cBodypartManager (vtable slot). PS2 twin
// cBodypartManager::GetObjectSize @0x28dc40. `mov eax,imm; ret` is opt/backend-invariant.
int cBodypartManager::GetObjectSize() { return 0x49c; }

// cBodypartManager::GetHeadModelName(int, int)  (OG 0x0044d870, 0x4c bytes)
// Return the head record for (index, variant) -- its first member is the name, hence the attested name.
char *cBodypartManager::GetHeadModelName(int a, int variant)
{
    if (variant == 1)
        return m_heads1[a].m_name;
    if (variant == 2)
        return m_heads2[a].m_name;
    return m_heads[a].m_name;
}

// cBodypartManager::GetTorsoTextureID(int, int)  (OG 0x0044d8c0, 0x58 bytes)
int cBodypartManager::GetTorsoTextureID(int a, int variant)
{
    if (variant == 1)
        return m_torsos1[a].m_texture;
    if (variant == 2)
        return m_torsos2[a].m_texture;
    return m_torsos[a].m_texture;
}

// cBodypartManager::GetLegTextureID(int)  (OG 0x0044d920, 0x1a bytes)
int cBodypartManager::GetLegTextureID(int i)
{
    return m_legs[i].m_texture;
}

// cBodypartManager::GetFaceTextureID(int, int)  (OG 0x0044d940, 0x27 bytes)
int cBodypartManager::GetFaceTextureID(int a, int b)
{
    return m_faces[m_facesPerRow * a + b].m_texture;
}

// cBodypartManager::GetHeadModel(int)  (OG 0x0044da70, 0x2d bytes)
// Return the head model if the record is loaded (flag &2), else 0.
cModel *cBodypartManager::GetHeadModel(int i)
{
    sBodypartHead *rec = &m_heads[i];
    if (rec->m_flags & 2)
        return rec->m_model;
    return 0;
}

// The shared renderer singleton (@0x00549dfc). CacheFace's texture load/unload used to go through a local
// cBPRenderer view, which minted duplicate mangled names for cRenderer::LoadTexture/UnloadTexture; it now
// calls the real class (alias collapse 2026-07-30).
#include "Renderer.h"   // cRenderer spine -- LoadTexture 0x004c0b70 / UnloadTexture 0x004c0ee0
extern cRenderer *gpRenderer;   // 0x00549dfc (the canonical name for this object)

// cBodypartManager::CacheFace(int set, int slot, int flag)  (OG 0x0044e190, 0x7b bytes) — for face record
// `set*rowStride(@+0x474) + slot`: if flag, load its texture (LoadTexture on the record @faces(@+0x478)+idx*0x84)
// and store the handle @+0x80; else unload the stored handle. Called cross-TU by cGameManager.
void cBodypartManager::CacheFace(int set, int slot, int flag)
{
    int idx = m_facesPerRow * set + slot;
    if (flag != 0) {
        int tex = gpRenderer->LoadTexture(m_faces[idx].m_name, 0, -1, 1, 1);
        m_faces[idx].m_texture = tex;
    } else {
        gpRenderer->UnloadTexture(m_faces[idx].m_texture, 1);
    }
}

// cBodypartManager::CacheLegs(int idx, int flag)  (OG 0x0044dfe0, 0x72 bytes, `ret 8` at 0x0044e04f then
// FOURTEEN `90`) -- the same load/unload pair as CacheFace above, one tier simpler: the legs array @+0x46c
// is indexed DIRECTLY by `idx` (no row-stride multiply), same 0x84 record, same handle @+0x80, same
// LoadTexture(name,0,-1,1,1) / UnloadTexture(handle,1).
//
// **WHICH ARGUMENT IS WHICH IS DECIDED BY WHERE ESP WAS WHEN EACH WAS READ.** The OG reads `[esp+8]`
// TWICE and they are DIFFERENT VARIABLES: the first read is at the very first instruction, before any
// push, so it is arg2 (the flag it branches on); the second is after `push edi`, so the same displacement
// now names arg1 (the index). Reading those two as one re-read value would invert the signature.
void cBodypartManager::CacheLegs(int idx, int flag)
{
    if (flag != 0) {
        int tex = gpRenderer->LoadTexture(m_legs[idx].m_name, 0, -1, 1, 1);
        m_legs[idx].m_texture = tex;
    } else {
        gpRenderer->UnloadTexture(m_legs[idx].m_texture, 1);
    }
}

// cBodypartManager::CacheTorso(int idx, int which, int flag)  (OG 0x0044e060, 0x124 bytes, `ret 0xc` at
// 0x0044e181 then TWELVE `90`, with CacheFace starting at 0x0044e190) -- the third and widest member of
// the Cache family: same 0x84 record and same handle @+0x80, but `which` picks one of THREE torso arrays.
// 1 -> @+0x488, 2 -> @+0x498, anything else -> @+0x464, which confirms the header's "+0x464 torso(default)".
//
// **THE TWO PATHS HAVE DIFFERENT SHAPES AND THAT IS SOURCE, NOT SCHEDULING.** The load path TAIL-DUPLICATES:
// each of the three arms computes its own offset, makes its own LoadTexture call and has its OWN `ret 0xc`.
// The unload path CONVERGES: the three arms select nothing but the base pointer, then fall into ONE shared
// load-handle / UnloadTexture / return tail at 0x0044e16c.
//
// **THE FRAME SHIFTS THREE TIMES HERE (the CacheLegs lever, thrice).** `[esp+0xc]` is read at entry with no
// pushes (arg3, the flag), again after `push esi` (arg2, `which`), and again after `push edi` (arg1, `idx`)
// -- three reads of ONE displacement naming THREE DIFFERENT ARGUMENTS. The unload arm for `which == 1` then
// reads `[esp+0x10]` because a `push eax` precedes it; MSVC pushes the mode through EAX there because the
// `cmp eax,1` already proved EAX holds 1.
void cBodypartManager::CacheTorso(int idx, int which, int flag)
{
    if (flag != 0) {
        if (which == 1) {
            int tex = gpRenderer->LoadTexture(m_torsos1[idx].m_name, 0, -1, 1, 1);
            m_torsos1[idx].m_texture = tex;
        } else if (which == 2) {
            int tex = gpRenderer->LoadTexture(m_torsos2[idx].m_name, 0, -1, 1, 1);
            m_torsos2[idx].m_texture = tex;
        } else {
            int tex = gpRenderer->LoadTexture(m_torsos[idx].m_name, 0, -1, 1, 1);
            m_torsos[idx].m_texture = tex;
        }
    } else {
        if (which == 1)
            gpRenderer->UnloadTexture(m_torsos1[idx].m_texture, 1);
        else if (which == 2)
            gpRenderer->UnloadTexture(m_torsos2[idx].m_texture, 1);
        else
            gpRenderer->UnloadTexture(m_torsos[idx].m_texture, 1);
    }
}
