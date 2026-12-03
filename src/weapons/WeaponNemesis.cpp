// Weapon Nemesis.cpp — cWeaponNemesis. PS2 twin Weapon Nemesis.cpp / cWeaponNemesis. Backend base.

#include "WeaponNemesis.h"
#include "FileName.h"   // sDirectoryName (128-byte path value type) -- the four SFXFile statics
#include "String24.h"   // String24 + its two ctors (0x004a2170 / 0x004a2130)

// cWeaponNemesis::GetObjectSize()  (OG 0x00486c30; PS2 cWeaponNemesis::GetObjectSize) -- the object size.
int cWeaponNemesis::GetObjectSize()
{
    return 0x45a8;
}

// cWeaponNemesis::GetTotalWeaponEffectTime()  (OG 0x00486c40; PS2 cWeaponNemesis::GetTotalWeaponEffectTime) -- sum of the effect-time
// components (3 static floats). Names from SLES; addresses are relocs (masked).
float cWeaponNemesis::GetTotalWeaponEffectTime()
{
    return m_FadeTime + m_GrowTime + m_ReleaseTime;
}

// cWeaponNemesis::ShutDownObject()  (OG 0x00487690, 0x94 bytes; PS2 0x002df080, vtable slot 7) — run the
// cLegoWeapon base teardown, stop the 4 tracking sounds (@+0x4598..+0x45a4), then unload the two texture banks:
// 6 @+0x4590 and 16 @+0x3318, both high index first.
void cWeaponNemesis::ShutDownObject()
{
    ((cLegoWeapon *)this)->ShutDownObject();   // cLegoWeapon::ShutDownObject 0x00451be0 (PS2 0x002e7a40)
    cSoundInterface *ss = cSoundInterface::GetSoundSystem(1);
    ss->StopSound(*(int *)((char *)this + 0x4598));
    ss->StopSound(*(int *)((char *)this + 0x459c));
    ss->StopSound(*(int *)((char *)this + 0x45a0));
    ss->StopSound(*(int *)((char *)this + 0x45a4));
    int *p = (int *)((char *)this + 0x4590);
    int i = 6;
    do { gpRenderer->UnloadTexture(*p, 1); --p; --i; } while (i != 0);
    int *q = (int *)((char *)this + 0x3318);
    int j = 16;
    do { gpRenderer->UnloadTexture(*q, 1); --q; --j; } while (j != 0);
}

// cWeaponNemesis::cWeaponNemesis(sInitLegoWeapon*) -- DOCUMENTED FLOOR, models no reconstructed OG body.
// Forces MSVC to emit cWeaponNemesis' vtable so the `@88@` adjustor thunk 0x00488890 exists to be matched.
#pragma auto_inline(off)
cWeaponNemesis::cWeaponNemesis(sInitLegoWeapon *init)
    : cLegoWeapon(init)
{
}
#pragma auto_inline(on)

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
    unsigned int *pf = (unsigned int *)((char *)this + 8);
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
    ((cLegoWeapon *)this)->DeactivateWeapon();   // cLegoWeapon::DeactivateWeapon 0x00481500
    (*(cNemesisSub459c **)((char *)this + 0x459c))->Stop();   // vtable slot 14 (+0x38)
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

// The 0x118-byte SFX "group" static. PS2 .bss attests SFXGrow$1812 / SFXLoop$1815 / SFXFade$1818 /
// SFXDrop$1821 at 0x118 each (LR2.MAP .bss rows) and this body writes exactly that extent, so the
// size is oracle-backed; the FIELD names are not (no oracle names the type).
struct cNemesisSFXGroup {
    String24 racerName;       // +0x00  <- bitwise copy of the owner name (@+0x10)
    String24 sfxName;         // +0x18  <- bitwise copy of the SFX-name static
    sDirectoryName sfxFile;   // +0x30  <- bitwise copy of the .vag path static
    String24 altName;         // +0xB0  default-ctor'd, THEN assigned String24("Empty")
    float fC8, fCC, fD0;      // +0xC8  = 1.0f, 1.0f, 1.0f
    int iD4;                  // +0xD4  = 0
    int iD8, iDC;             // +0xD8  = 1, 1
    int iE0;                  // +0xE0  = 5
    float fE4;                // +0xE4  = 30.0f
    float fE8;                // +0xE8  = 150.0f
    int zeroEC[11];           // +0xEC .. +0x114 = 0

    // Inline so VC6 auto-inlines it at all four guard sites, which is what the image shows
    // (no `call` to a ctor anywhere in the body).
    cNemesisSFXGroup(const String24 &name, const String24 &sfx, const sDirectoryName &file)
        : racerName(name), sfxName(sfx), sfxFile(file)
    {
        iD8 = 1;
        iDC = 1;
        fC8 = 1.0f;
        fCC = 1.0f;
        fD0 = 1.0f;
        iD4 = 0;
        iE0 = 5;
        fE4 = 30.0f;
        fE8 = 150.0f;
        zeroEC[0] = 0;  zeroEC[1] = 0;  zeroEC[2] = 0;  zeroEC[3] = 0;  zeroEC[4] = 0;
        zeroEC[5] = 0;  zeroEC[6] = 0;  zeroEC[7] = 0;  zeroEC[8] = 0;  zeroEC[9] = 0;
        zeroEC[10] = 0;
        altName = String24("Empty");
    }
};

// The sound SYSTEM, seen through the two slots this body vcalls. Same singleton as the spine
// cSoundInterface (getter 0x004af2f0); the repo convention for extra slots of that object is a
// per-TU view struct, so the spine's pinned-slot list stays untouched.
struct cNemesisSoundSystem {
    virtual void vp00(); virtual void vp01(); virtual void vp02(); virtual void vp03();
    virtual void vp04(); virtual void vp05(); virtual void vp06(); virtual void vp07();
    virtual void vp08(); virtual void vp09(); virtual void vp10(); virtual void vp11();
    virtual void vp12();
    virtual void fn34(cNemesisSFXGroup *group, cWeaponNemesis *w, int flags);  // +0x34, result DISCARDED
    virtual void vp14(); virtual void vp15(); virtual void vp16();
    virtual int  fn44(String24 *name, cWeaponNemesis *w);                      // +0x44, returns the handle
};

// The per-sound handle objects stored at +0x4598 .. +0x45a4. Arity is from the PUSH COUNT at each
// site (evidence s8/s10). This SUPERSEDES the cNemesisSub459c placeholder view in the header, which
// modelled ONE sub-object with all-no-arg virtuals; the image shows FOUR handles with these shapes.
struct cNemesisSound {
    virtual void vp00(); virtual void vp01();
    virtual void fn08(int ms);            // +0x08  0x1c0 / 0x5c0   [meaning TODO, evidence T7]
    virtual void vp03(); virtual void vp04(); virtual void vp05();
    virtual void fn18(float a, float b);  // +0x18
    virtual void fn1c(float a);           // +0x1c
    virtual void vp08(); virtual void vp09(); virtual void vp10(); virtual void vp11();
    virtual void vp12(); virtual void vp13();
    virtual void fn38();                  // +0x38  (the slot cNemesisSub459c::Stop models)
};

#define NEMESIS_FIELD(type, off) (*(type *)((char *)this + (off)))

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
// The __asm { fld / fistp } below is the repo's established lever for the OG's fistp conversion
// (same spelling and same reason as the byte-matched Rain/Snow twins, src/snow/Snow.cpp:216-223):
// a plain C (int) cast emits a __ftol CALL instead (measured: 11 probe spellings, every one of them
// either constant-folded away or routed through __ftol).
// cWeaponNemesis::InitialiseObject()  (OG 0x00486c60, 0x96f bytes, 627 instructions;
// PS2 cWeaponNemesis::InitialiseObject() 0x002de080 / LR2.MAP:17439 "Weapon Nemesis.cpp").
// Sole entry: .rdata vtable 0x00533898 slot 4 (the pointer dword itself is at 0x005338a8, which an
// image-wide 4-byte-aligned dword scan shows is the ONLY file-backed dword in the image equal to
// 0x00486c60 -- there is no direct call site anywhere in .text).
void cWeaponNemesis::InitialiseObject()
{
    if ((NEMESIS_FIELD(unsigned int, 8) & 0x800000) == 0) {
        // 1. Two fixed-size texture-name templates, copied whole into the frame and patched IN PLACE.
        char texName[60] = "game data\\common\\effects\\common\\textures\\tornado\\test01.tga";
        char whispName[61] = "game data\\common\\effects\\common\\textures\\tornado\\whisp01.tga";
        int *tex = (int *)((char *)this + 0x32dc);
        int i;
        for (i = 0; i < 16; i++) {
            int n = i + 1;
            texName[53] = (char)('0' + n / 10);
            texName[54] = (char)('0' + n % 10);
            *tex++ = gpRenderer->LoadTexture(texName, 0, -1, 1, 1);
        }
        int *whisp = (int *)((char *)this + 0x457c);
        for (i = 0; i < 6; i++) {
            int n = i + 1;
            whispName[54] = (char)('0' + n / 10);
            whispName[55] = (char)('0' + n % 10);
            *whisp++ = gpRenderer->LoadTexture(whispName, 0, -1, 1, 1);
        }

        // 2. The sound system, kept in a frame slot (it is re-read after every group block).
        cNemesisSoundSystem *sound =
            (cNemesisSoundSystem *)cSoundInterface::GetSoundSystem(1);

        // 3. Twelve once-only statics. VC6 packs their one-time flags as BITS of two bytes, which is
        //    exactly the image's `mov al,[g] / test al,N / or al,N / mov [g],al` idiom.
        static String24 SFXName1("Grow");
        static String24 SFXName2("Loop");
        static String24 SFXName3("Fade");
        static String24 SFXName4("Drop");
        static sDirectoryName SFXFile1("Game Data\\sounds\\weapons\\ncharge.vag");
        static sDirectoryName SFXFile2("Game Data\\sounds\\common\\looped\\cavewind.vag");
        static sDirectoryName SFXFile3("Game Data\\sounds\\weapons\\ndissap.vag");
        static sDirectoryName SFXFile4("Game Data\\sounds\\weapons\\ndrop.vag");
        static cNemesisSFXGroup SFXGrow(NEMESIS_FIELD(String24, 0x10), SFXName1, SFXFile1);
        static cNemesisSFXGroup SFXLoop(NEMESIS_FIELD(String24, 0x10), SFXName2, SFXFile2);
        static cNemesisSFXGroup SFXFade(NEMESIS_FIELD(String24, 0x10), SFXName3, SFXFile3);
        static cNemesisSFXGroup SFXDrop(NEMESIS_FIELD(String24, 0x10), SFXName4, SFXFile4);

        // 4. Register each group with the sound system (result discarded) and take the four handles.
        sound->fn34(&SFXGrow, this, 0);
        sound->fn34(&SFXLoop, this, 0);
        sound->fn34(&SFXFade, this, 0);
        sound->fn34(&SFXDrop, this, 0);
        NEMESIS_FIELD(int, 0x4598) = sound->fn44(&SFXName1, this);
        NEMESIS_FIELD(int, 0x459c) = sound->fn44(&SFXName2, this);
        NEMESIS_FIELD(int, 0x45a0) = sound->fn44(&SFXName3, this);
        NEMESIS_FIELD(int, 0x45a4) = sound->fn44(&SFXName4, this);

        // 5. Per-handle quartet; every call RE-LOADS the handle (the image reloads before each vcall).
        (*(cNemesisSound **)((char *)this + 0x4598))->fn18(1.0f, 1.0f);
        (*(cNemesisSound **)((char *)this + 0x4598))->fn1c(1.0f);
        (*(cNemesisSound **)((char *)this + 0x4598))->fn08(0x1c0);
        (*(cNemesisSound **)((char *)this + 0x4598))->fn38();
        (*(cNemesisSound **)((char *)this + 0x459c))->fn18(1.0f, 1.0f);
        (*(cNemesisSound **)((char *)this + 0x459c))->fn1c(1.0f);
        (*(cNemesisSound **)((char *)this + 0x459c))->fn08(0x5c0);
        (*(cNemesisSound **)((char *)this + 0x459c))->fn38();
        (*(cNemesisSound **)((char *)this + 0x45a0))->fn18(1.0f, 1.0f);
        (*(cNemesisSound **)((char *)this + 0x45a0))->fn1c(1.0f);
        (*(cNemesisSound **)((char *)this + 0x45a0))->fn08(0x1c0);
        (*(cNemesisSound **)((char *)this + 0x45a0))->fn38();
        (*(cNemesisSound **)((char *)this + 0x45a4))->fn18(1.0f, 1.0f);
        (*(cNemesisSound **)((char *)this + 0x45a4))->fn1c(1.0f);
        (*(cNemesisSound **)((char *)this + 0x45a4))->fn08(0x1c0);
        (*(cNemesisSound **)((char *)this + 0x45a4))->fn38();
    }

    // 6. The base-class initialiser runs on BOTH paths.
    cLegoWeapon::InitialiseObject();

    // 7. Three flag read-modify-write blocks. The bit-3 block carries the never-taken 0x02000000
    //    re-test arm (same idiom cWeaponNemesis::DeactivateWeapon already byte-matches); bits 4 and 2
    //    use the same reload/and/cmp/or/store shape without the arm.
    unsigned int *pf = (unsigned int *)((char *)this + 8);
    unsigned int f = *pf;
    if ((f & 8) != 8) {
        f |= 8;
        *pf = f;
        if ((f & 8) == 0)
            *pf = f | 0x2000000;
    }
    f = *pf;
    if ((f & 4) != 4) {
        f |= 4;
        *pf = f;
    }
    f = *pf;
    if ((f & 2) != 2) {
        f |= 2;
        *pf = f;
    }

    // 8. First colour, built byte-wise, plus the (int)0.0f whose low byte fills the second colour.
    float zero = 0.0f;
    int truncated;
    cNemesisColour colour;
    colour.r = 0x30;
    colour.g = 0x90;
    colour.b = 0xff;
    colour.a = 0xff;
    __asm { fld  zero
            fistp truncated }
    cNemesisColour cleared;
    cleared.a = (unsigned char)truncated;
    cleared.r = (unsigned char)truncated;
    cleared.g = (unsigned char)truncated;
    cleared.b = (unsigned char)truncated;

    // 9. Record pass 1: the pointer is anchored ONCE and walked 112 times; the OUTER counter lives in
    //    memory, the inner one in a register counting down.
    float *rec = (float *)((char *)this + 0x1fc);
    int row = 7;
    while (row != 0) {
        for (int col = 16; col != 0; col--) {
            int handle = NEMESIS_FIELD(int, 0x32dc);
            rec[6] = 1.0f;
            ((int *)rec)[-5] = handle;
            rec[0] = 0.0f;
            rec[12] = 0.0f;
            rec[18] = 1.0f;
            rec[1] = 0.0f;
            rec[7] = 0.0f;
            rec[13] = 1.0f;
            rec[19] = 1.0f;
            ((int *)rec)[-7] = 2;
            ((int *)rec)[-1] = *(int *)&colour;
            ((int *)rec)[5] = *(int *)&colour;
            ((int *)rec)[11] = *(int *)&colour;
            ((int *)rec)[17] = *(int *)&colour;
            rec += 0x1c;
        }
        row--;
    }

    // 10. The 16-record pass, two stores each, from a DIFFERENT anchor (misaligned 0xC against
    //     pass 1 -- evidence s7; reproduced, not tidied).
    int *mid = (int *)((char *)this + 0x2c40);
    for (int k = 16; k != 0; k--) {
        mid[-6] = *(int *)&cleared;
        mid[0] = *(int *)&cleared;
        mid += 0x1c;
    }

    // 11. Record pass 2: SECOND colour, INDEXED handle, and BOTH pointer and counter in memory; the
    //     outer step is a whole row (6 records = 0x2a0). The i==0 / i==5 arms re-store two of the
    //     four colour slots with the cleared colour.
    colour.r = 0xff;
    colour.g = 0x70;
    colour.b = 0x70;
    colour.a = 0xff;
    float *rec2 = (float *)((char *)this + 0x333c);
    int row2 = 7;
    while (row2 != 0) {
        float *cur = rec2;
        for (int col2 = 0; col2 < 6; col2++) {
            int handle2 = ((int *)((char *)this + 0x457c))[col2];
            cur[6] = 1.0f;
            ((int *)cur)[-5] = handle2;
            cur[0] = 0.0f;
            cur[12] = 0.0f;
            cur[18] = 1.0f;
            cur[1] = 0.0f;
            cur[7] = 0.0f;
            cur[13] = 1.0f;
            cur[19] = 1.0f;
            ((int *)cur)[-7] = 2;
            ((int *)cur)[-1] = *(int *)&colour;
            ((int *)cur)[5] = *(int *)&colour;
            ((int *)cur)[11] = *(int *)&colour;
            ((int *)cur)[17] = *(int *)&colour;
            if (col2 == 0) {
                ((int *)cur)[-1] = *(int *)&cleared;
                ((int *)cur)[11] = *(int *)&cleared;
            } else if (col2 == 5) {
                ((int *)cur)[5] = *(int *)&cleared;
                ((int *)cur)[17] = *(int *)&cleared;
            }
            cur += 0x1c;
        }
        rec2 += 0xa8;
        row2--;
    }

    // 12. The single epilogue's flag update: clear 0x001f6000, set 0x00008000.
    NEMESIS_FIELD(unsigned int, 8) = (NEMESIS_FIELD(unsigned int, 8) & ~0x1f6000u) | 0x8000u;
}
