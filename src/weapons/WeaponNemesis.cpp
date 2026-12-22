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

// cWeaponNemesis::InitialiseObject()  (OG 0x00486c60, 0x96f bytes; PS2 0x002de080) -- the first time only: load the
// pictures of the tornado and its whisps and the four sounds. Every time: hide the weapon and set up both quad banks.
void cWeaponNemesis::InitialiseObject()
{
    if ((m_objControl & 0x800000) == 0) {
        char texName[60] = "game data\\common\\effects\\common\\textures\\tornado\\test01.tga";
        int i;
        for (i = 0; i < 16; i++) {
            int n = i + 1;
            texName[53] = (char)('0' + n / 10);
            texName[54] = (char)('0' + n % 10);
            m_textures[i] = gpRenderer->LoadTexture(texName, 0, -1, 1, 1);
        }
        char whispName[61] = "game data\\common\\effects\\common\\textures\\tornado\\whisp01.tga";
        for (i = 0; i < 6; i++) {
            int n = i + 1;
            whispName[54] = (char)('0' + n / 10);
            whispName[55] = (char)('0' + n % 10);
            m_whispTextures[i] = gpRenderer->LoadTexture(whispName, 0, -1, 1, 1);
        }

        cSoundInterface *sound = cSoundInterface::GetSoundSystem(1);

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


        sound->SfxAddSound(&SFXGrow, this, 0);
        sound->SfxAddSound(&SFXLoop, this, 0);
        sound->SfxAddSound(&SFXFade, this, 0);
        sound->SfxAddSound(&SFXDrop, this, 0);
        m_sounds[0] = sound->SfxGetSound(this, &SFXName1);
        m_sounds[1] = sound->SfxGetSound(this, &SFXName2);
        m_sounds[2] = sound->SfxGetSound(this, &SFXName3);
        m_sounds[3] = sound->SfxGetSound(this, &SFXName4);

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

    cLegoWeapon::InitialiseObject();

    // Hidden and asleep until it is used.
    m_control.SetSleepingRender(1);
    m_control.SetSleepingUpdate(1);
    m_control.SetFlag1(1);

    cBGRA colour;
    colour.b = 0x30;
    colour.g = 0x90;
    colour.r = 0xff;
    colour.a = 0xff;
    unsigned char c = FloatToInt(0.0f);
    cBGRA cleared;
    cleared.a = c;
    cleared.b = c;
    cleared.g = c;
    cleared.r = c;

    // The 7 x 16 ring quads.
    int row, column;
    for (row = 0; row < 7; row++) {
        sRenderQuad *quad = m_ringQuads[row];
        for (column = 0; column < 16; column++, quad++) {
            quad->SetTexture(cTextureRect(m_textures[0]));
            quad->m_mode = 2;
            quad->SetColour(colour);
        }
    }

    // The last ring row fades out at its far edge.
    for (column = 0; column < 16; column++) {
        m_ringQuads[6][column].v[2].colour = cleared;
        m_ringQuads[6][column].v[3].colour = cleared;
    }

    // The 7 x 6 whisp quads: a picture for each column, and faded side edges.
    colour.b = 0xff;
    colour.g = 0x70;
    colour.r = 0x70;
    colour.a = 0xff;
    for (row = 0; row < 7; row++) {
        sRenderQuad *quad = m_whispQuads[row];
        for (column = 0; column < 6; column++, quad++) {
            quad->SetTexture(cTextureRect(m_whispTextures[column]));
            quad->m_mode = 2;
            quad->SetColour(colour);
            if (column == 0) {
                quad->v[0].colour = cleared;
                quad->v[2].colour = cleared;
            } else if (column == 5) {
                quad->v[1].colour = cleared;
                quad->v[3].colour = cleared;
            }
        }
    }

    m_control.SetFlags13_20(4);
}
