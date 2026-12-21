// Weapon Nemesis.cpp — cWeaponNemesis. PS2 twin Weapon Nemesis.cpp / cWeaponNemesis. Backend base.

#include "InitSoundEffect.h"   // sInitSoundEffect -- the four SFX group statics
#include "FloatToInt.h"   // FloatToInt (attested header inline)
#include "WeaponNemesis.h"
#include "FileName.h"   // sDirectoryName (128-byte path value type) -- the four SFXFile statics
#include "String24.h"   // String24 + its two ctors (0x004a2170 / 0x004a2130)
#include "MathsConstants.h"
#include "MiniFigConstants.h"

// The tornado's reach, one over it, and the step between the sixteen funnel slices. Names [inferred].
const float NemesisReach = 30.0f;                    // 0x00533830
static float NemesisReachScale = 1.0f / NemesisReach;   // 0x005753f8
static float NemesisSliceAngle = (PI + PI) * 0.0625f;   // 0x00575260
const float cWeaponNemesis::m_GrowTime = 2.0f;      // 0x00533834
const float cWeaponNemesis::m_ReleaseTime = 6.0f;   // 0x00533838
const float cWeaponNemesis::m_FadeTime = 3.0f;      // 0x0053383c

// cWeaponNemesis::GetObjectSize()  (OG 0x00486c30; PS2 cWeaponNemesis::GetObjectSize) -- the object size.
int cWeaponNemesis::GetObjectSize()
{
    return 0x45a8;
}

// cWeaponNemesis::GetTotalWeaponEffectTime()  (OG 0x00486c40; PS2 cWeaponNemesis::GetTotalWeaponEffectTime) -- sum of the effect-time
// components (3 static floats). Operand order from the PS2 twin (computes Grow+Release, then +Fade);
// VC6 loads a `+` chain right to left, matching the OG Fade(0x53383c), Release(0x533838), Grow(0x533834).
float cWeaponNemesis::GetTotalWeaponEffectTime()
{
    return m_GrowTime + m_ReleaseTime + m_FadeTime;
}

// cWeaponNemesis::ShutDownObject()  (OG 0x00487690, 0x94 bytes; PS2 0x002df080, vtable slot 7) — run the
// cLegoWeapon base teardown, stop the 4 tracking sounds (@+0x4598..+0x45a4), then unload the two texture banks:
// 6 @+0x4590 and 16 @+0x3318, both high index first.
void cWeaponNemesis::ShutDownObject()
{
    cLegoWeapon::ShutDownObject();   // cLegoWeapon::ShutDownObject 0x00451be0 (PS2 0x002e7a40)
    cSoundInterface *ss = cSoundInterface::GetSoundSystem(1);
    ss->SfxRemoveSound((cSoundEffect *)m_sounds[0]);
    ss->SfxRemoveSound((cSoundEffect *)m_sounds[1]);
    ss->SfxRemoveSound((cSoundEffect *)m_sounds[2]);
    ss->SfxRemoveSound((cSoundEffect *)m_sounds[3]);
    int *p = &m_whispTextures[5];
    int i = 6;
    do { gpRenderer->UnloadTexture(*p, 1); --p; --i; } while (i != 0);
    int *q = &m_textures[15];
    int j = 16;
    do { gpRenderer->UnloadTexture(*q, 1); --q; --j; } while (j != 0);
}

// cWeaponNemesis::cWeaponNemesis(sInitLegoWeapon*)  (OG 0x00486b90, 0x9e bytes; PS2 0x002ddf10) -- the two
// loops are the compiler's construction of m_ringQuads and m_whispQuads.
cWeaponNemesis::cWeaponNemesis(sInitLegoWeapon *init) : cLegoWeapon(init)
{
    m_kind = 1;
}

#include "LegoRacer.h"     // cLegoRacer::GetPosition
#include "Random.h"        // cRandomWrapper + cRandqfloat::GetScaledRand (header inline)
#include "PoolConstants.h" // g_zero52f2f0

// cWeaponNemesis::UseWeapon()  (OG 0x00487730, 0x12d; PS2 0x002df170) -- launch the tornado: show the weapon,
// wake its collision, start it 2.0 above the racer and give each ring row a random starting angle.
void cWeaponNemesis::UseWeapon()
{
    state = 5;
    unsigned int *pf = &m_objControl;
    unsigned int f = *pf;
    if ((f & 8) != 0) {
        f &= ~8;
        *pf = f;
        if ((f & 8) == 0)
            *pf = f | 0x2000000;
    }
    f = *pf;
    if ((f & 2) != 0) {
        f &= ~2;
        *pf = f;
    }
    f188 = 1;
    m_i194 = 0;
    m_origin = *m_target->GetPosition();
    m_f1a4 = 0;
    m_f1b4 = 0;
    m_f1b8 = 0;
    m_origin.y += 2.0f;
    m_f1bc = 0;
    m_f1ac = 0;
    m_f1b0 = 0;
    m_growRate = 0.4f / m_GrowTime;
    for (int i = 6; i >= 0; i--) {
        cRandomWrapper *random = cRandomWrapper::GetRandomWrapper();
        float range = PI + PI;
        m_angles[i] = random->m_randomEnabled == 0 ? g_zero52f2f0 : random->a0.GetScaledRand(range);
    }
    _unk4594 = 1;
    m_sounds[0]->StartSound();
    m_sounds[1]->StartSound();
}

// cWeaponNemesis::DeactivateWeapon()  (OG 0x00487860, 0x47 bytes; PS2 0x002df360, 0xc8) -- raise the two
// hide/sleep flag bits on the weapon's flags word @+8, run the cLegoWeapon base deactivation, then stop the
// sub-object at +0x459c through its vtable slot 14.
//
// SIZE 0x47 RE-DERIVED AND CONFIRMED: `ret` at 0x004878a6, nine `90` bytes, next function
// cWeaponNemesis::UpdateObject at the 16-byte-aligned 0x004878b0.
//
// *** RE-ATTRIBUTED, AND THE OLD PREMISE WAS WRONG TWICE OVER. *** This lived in
// src/unknown/tu_00487860.cpp as `cUnk487860::Activate`, with a note asserting it was NOT a class method
// but an anonymous callback registered in a data table at 0x005338f8. LR2.MAP names it outright --
// `DeactivateWeapon__14cWeaponNemesisFv` -- and it sits between this class's own ShutDownObject
// (0x00487690) and UpdateObject (0x004878b0). Its appearance in that table is a REGISTRATION of a real
// method, not evidence against one. The `mov ecx,esi` before `call 0x00481500` was the tell: that is a
// THISCALL to cLegoWeapon::DeactivateWeapon, i.e. a base-class call, which only makes sense from a member.
//
// *** AND THE FLOOR WAS THE SAME INCOMPLETE TRANSCRIPTION AS 13v/13w. *** The old body wrote
// `if ((*lo & 8) != 8) *(unsigned *)(...) |= 8;` -- no inner re-test -- and scored 46.8%. Writing the
// never-taken re-test literally gives it exactly. Third instance of that class, third byte match.
//
// PER-BLOCK ASYMMETRY, as always: the bit-3 block carries the re-test and the 0x2000000 follow-up; the
// bit-1 (0x2) block does not. Value cached in a local per block, re-loaded between them, offset left
// FOLDED into the addressing mode because the base is `this`.
void cWeaponNemesis::DeactivateWeapon()
{
    unsigned int *pf = &m_objControl;
    unsigned int f = *pf;
    if ((f & 8) != 8) {
        f |= 8;
        *pf = f;
        if ((f & 8) == 0)
            *pf = f | 0x2000000;
    }
    f = *pf;
    if ((f & 2) != 2) {
        f |= 2;
        *pf = f;
    }
    cLegoWeapon::DeactivateWeapon();   // cLegoWeapon::DeactivateWeapon 0x00481500
    m_sounds[1]->StopSound();               // vtable slot 14 (+0x38)
}
// ---------------------------------------------------------------------------
// TU-local views for cWeaponNemesis::InitialiseObject (OG 0x00486c60).  These stay in the .cpp
// on purpose: the record and group layouts are measured from ONE body (evidence packet
// docs/evidence/Weapon Nemesis.cpp/evidence-00486c60-InitialiseObject-2026-10-20-agent486c60.md
// sections 6/7/T4/T5) and NEITHER oracle names either type, so they must not enter include/.
// ---------------------------------------------------------------------------

// A 4-byte colour. The body builds both of its colours BYTE-wise (never a dword immediate) and
// then reads the whole thing back as one dword, so it is a byte struct read through an int.
struct cNemesisColour { unsigned char r, g, b, a; };

// (The four sound handles @+0x4598..+0x45a4 are cSoundEffect*, include/WeaponNemesis.h.)

// FLOOR (measured 2026-10-20, not blessed). Best run backend=base: 627/627 instructions,
// skeleton 87.9 % / regnorm 87.9 % / control-flow 100.0 %, 101 changed lines, ours 2407 B vs OG
// 2415 B, so the BYTE LAYER is reachable but RELOC-FIELD VERIFY refuses (no trustworthy offset
// map) -> no BYTE-OK. Three residual classes, each measured on 5 backends (base/sp5/rtm 87.9 %,
// pack/pack5 85.0 %), i.e. a toolchain floor and not a source-shape bug:
//   (1) REGISTER ALLOCATION -- the group ctor's two "=1" stores. The OG holds 1 in ECX and 0 in
//       EAX (mov [g],ecx = 89 0D, 6 B); VC6 gives ours EAX for both (A3, 5 B). 2 stores x 4 blocks
//       = the whole 8-byte length deficit. Re-spelling the stores (named temp, chained assign,
//       reversed order) does not move VC6's choice.
//   (2) SCHEDULING -- VC6 hoists `push "Empty"` above the group's constant stores; the OG emits it
//       after them.
//   (3) EMISSION ORDER -- VC6 emits the two texture-name template copies in frame-slot order
//       (61-byte whisp01 first); the OG emits the 60-byte test01 first and the whisp01 copy at its
//       point of use. Declaration order does not change it, and splitting the buffers into nested
//       scopes fixes the order but destroys the frame (sub esp drops 164 -> 104).
// Also a harness rendering artifact, NOT a real divergence: the exe prints a negative disp32 as
// `[ebp+FFFFFF5Ch]`, whose hex starts with a letter, so norm_insn's _disp32_sign_fix output
// `[ebp-a4h]` is not matched by NUM and masks to `[ebp-#]`; ours prints `[ebp-164]`. Two `lea`
// sites. The bytes are identical, so the byte layer would fold them IF the lengths matched.
//
// The (int)0.0f below is the dev inline FloatToInt (include/FloatToInt.h; LR2.MAP lists a FloatToInt__Ff
// copy for Weapon Nemesis.cpp): a plain C (int) cast emits a __ftol CALL instead.
// cWeaponNemesis::InitialiseObject()  (OG 0x00486c60, 0x96f bytes, 627 instructions;
// PS2 cWeaponNemesis::InitialiseObject() 0x002de080 / LR2.MAP:17439 "Weapon Nemesis.cpp").
// Sole entry: .rdata vtable 0x00533898 slot 4 (the pointer dword itself is at 0x005338a8, which an
// image-wide 4-byte-aligned dword scan shows is the ONLY file-backed dword in the image equal to
// 0x00486c60 -- there is no direct call site anywhere in .text).
void cWeaponNemesis::InitialiseObject()
{
    if ((m_objControl & 0x800000) == 0) {
        // 1. Two fixed-size texture-name templates, copied whole into the frame and patched IN PLACE.
        char texName[60] = "game data\\common\\effects\\common\\textures\\tornado\\test01.tga";
        char whispName[61] = "game data\\common\\effects\\common\\textures\\tornado\\whisp01.tga";
        int *tex = m_textures;
        int i;
        for (i = 0; i < 16; i++) {
            int n = i + 1;
            texName[53] = (char)('0' + n / 10);
            texName[54] = (char)('0' + n % 10);
            *tex++ = gpRenderer->LoadTexture(texName, 0, -1, 1, 1);
        }
        int *whisp = m_whispTextures;
        for (i = 0; i < 6; i++) {
            int n = i + 1;
            whispName[54] = (char)('0' + n / 10);
            whispName[55] = (char)('0' + n % 10);
            *whisp++ = gpRenderer->LoadTexture(whispName, 0, -1, 1, 1);
        }

        // 2. The sound system, kept in a frame slot (it is re-read after every group block).
        cSoundInterface *sound = cSoundInterface::GetSoundSystem(1);

        // 3. Twelve once-only statics. VC6 packs their one-time flags as BITS of two bytes, which is
        //    exactly the image's `mov al,[g] / test al,N / or al,N / mov [g],al` idiom.
        static String24 SFXName1("Grow");
        static String24 SFXName2("Loop");
        static String24 SFXName3("Fade");
        static String24 SFXName4("Drop");
        static sFileName SFXFile1("Game Data\\sounds\\weapons\\ncharge.vag");
        static sFileName SFXFile2("Game Data\\sounds\\common\\looped\\cavewind.vag");
        static sFileName SFXFile3("Game Data\\sounds\\weapons\\ndissap.vag");
        static sFileName SFXFile4("Game Data\\sounds\\weapons\\ndrop.vag");
        static sInitSoundEffect SFXGrow(SFXName1, SFXFile1, m_objName, 1);
        static sInitSoundEffect SFXLoop(SFXName2, SFXFile2, m_objName, 1);
        static sInitSoundEffect SFXFade(SFXName3, SFXFile3, m_objName, 1);
        static sInitSoundEffect SFXDrop(SFXName4, SFXFile4, m_objName, 1);

        // 4. Register each group with the sound system (result discarded) and take the four handles.
        sound->SfxAddSound(&SFXGrow, this, 0);
        sound->SfxAddSound(&SFXLoop, this, 0);
        sound->SfxAddSound(&SFXFade, this, 0);
        sound->SfxAddSound(&SFXDrop, this, 0);
        m_sounds[0] = sound->SfxGetSound(this, &SFXName1);
        m_sounds[1] = sound->SfxGetSound(this, &SFXName2);
        m_sounds[2] = sound->SfxGetSound(this, &SFXName3);
        m_sounds[3] = sound->SfxGetSound(this, &SFXName4);

        // 5. Per-handle quartet; every call RE-LOADS the handle (the image reloads before each vcall).
        m_sounds[0]->SetVol(1.0f, 1.0f);
        m_sounds[0]->SetPitch(1.0f);
        m_sounds[0]->SetFlags(0x1c0);
        m_sounds[0]->StopSound();
        m_sounds[1]->SetVol(1.0f, 1.0f);
        m_sounds[1]->SetPitch(1.0f);
        m_sounds[1]->SetFlags(0x5c0);
        m_sounds[1]->StopSound();
        m_sounds[2]->SetVol(1.0f, 1.0f);
        m_sounds[2]->SetPitch(1.0f);
        m_sounds[2]->SetFlags(0x1c0);
        m_sounds[2]->StopSound();
        m_sounds[3]->SetVol(1.0f, 1.0f);
        m_sounds[3]->SetPitch(1.0f);
        m_sounds[3]->SetFlags(0x1c0);
        m_sounds[3]->StopSound();
    }

    // 6. The base-class initialiser runs on BOTH paths.
    cLegoWeapon::InitialiseObject();

    // 7. Three flag read-modify-write blocks. The bit-3 block carries the never-taken 0x02000000
    //    re-test arm (same idiom cWeaponNemesis::DeactivateWeapon already byte-matches); bits 4 and 2
    //    use the same reload/and/cmp/or/store shape without the arm.
    if ((m_objControl & 8) != 8) {
        m_objControl |= 8;
        if ((m_objControl & 8) == 0)
            m_objControl |= 0x2000000;
    }
    if ((m_objControl & 4) != 4)
        m_objControl |= 4;
    if ((m_objControl & 2) != 2)
        m_objControl |= 2;

    // 8. First colour, plus the (int)0.0f whose low byte fills the cleared colour.
    cBGRA colour;
    colour.b = 0x30;
    colour.g = 0x90;
    colour.r = 0xff;
    colour.a = 0xff;
    unsigned char zero = (unsigned char)FloatToInt(0.0f);
    cBGRA cleared;
    cleared.b = zero;
    cleared.g = zero;
    cleared.r = zero;
    cleared.a = zero;

    // 9. The 7 x 16 ring quads (PS2 0x2de080 shape: nested index loops).
    int row, col;
    for (row = 0; row < 7; row++) {
        for (col = 0; col < 16; col++) {
            sRenderQuad &q = m_ringQuads[row][col];
            q.m_material = m_textures[0];
            q.v[0].u = 0.0f;
            q.v[1].u = 1.0f;
            q.v[2].u = 0.0f;
            q.v[3].u = 1.0f;
            q.v[0].v = 0.0f;
            q.v[1].v = 0.0f;
            q.v[2].v = 1.0f;
            q.v[3].v = 1.0f;
            q.m_mode = 2;
            q.v[0].colour = colour;
            q.v[1].colour = colour;
            q.v[2].colour = colour;
            q.v[3].colour = colour;
        }
    }

    // 10. The last ring row fades out at its far edge.
    for (col = 0; col < 16; col++) {
        m_ringQuads[6][col].v[2].colour = cleared;
        m_ringQuads[6][col].v[3].colour = cleared;
    }

    // 11. The 7 x 6 whisp quads: second colour, per-column texture, faded side edges.
    colour.b = 0xff;
    colour.g = 0x70;
    colour.r = 0x70;
    colour.a = 0xff;
    for (row = 0; row < 7; row++) {
        for (col = 0; col < 6; col++) {
            sRenderQuad &q = m_whispQuads[row][col];
            q.m_material = m_whispTextures[col];
            q.v[0].u = 0.0f;
            q.v[1].u = 1.0f;
            q.v[2].u = 0.0f;
            q.v[3].u = 1.0f;
            q.v[0].v = 0.0f;
            q.v[1].v = 0.0f;
            q.v[2].v = 1.0f;
            q.v[3].v = 1.0f;
            q.m_mode = 2;
            q.v[0].colour = colour;
            q.v[1].colour = colour;
            q.v[2].colour = colour;
            q.v[3].colour = colour;
            if (col == 0) {
                q.v[0].colour = cleared;
                q.v[2].colour = cleared;
            } else if (col == 5) {
                q.v[1].colour = cleared;
                q.v[3].colour = cleared;
            }
        }
    }

    // 12. The single epilogue's flag update: clear 0x001f6000, set 0x00008000.
    m_objControl = (m_objControl & ~0x1f6000u) | 0x8000u;
}
