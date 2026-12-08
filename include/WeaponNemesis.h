// Weapon Nemesis.cpp — cWeaponNemesis. PS2 twin Weapon Nemesis.cpp / cWeaponNemesis. Stringless cLegoWeapon subclass anchored by GetObjectSize
// = `mov eax,0x45a8; ret` (unique @0x00486c30). See [[legoweapons-subsystem]].

#ifndef WEAPONNEMESIS_H
#define WEAPONNEMESIS_H

#include "Renderer.h"   // cRenderer spine + the attested singleton gpRenderer (0x00549dfc)

#include "LegoWeapon.h"   // cLegoWeapon base -- ShutDownObject PC 0x00451be0 (5-byte tail-jump to the folded base body 0x004bcef0), PS2 0x002e7a40

#include "RenderQuad.h"   // sRenderQuad -- the 0x70 quad records (both banks)
#include "SoundInterface.h"   // cSoundInterface::GetSoundSystem + StopSound (slot 15) — ShutDownObject stops 4 sounds
extern cRenderer *gpRenderer;                               // 0x00549dfc

extern float m_FadeTime;   // 0x53383c
extern float m_GrowTime;   // 0x533838
extern float m_ReleaseTime;   // 0x533834

// **`cWeaponNemesis : cLegoWeapon`, attested 2026-08-07 from .rdata.** Primary vtable 0x00533898, anchored
// by slot 20 = 0x00486c30 = cWeaponNemesis::GetObjectSize (byte-matched); slot 4 = 0x00486c60, slot 6 =
// 0x004878b0, slot 7 = 0x00487690, slot 12 = 0x004882e0 all already rowed to this class. Secondary vtable
// 0x00533848, slot 0 = 0x0042f210 IsMobile. It had NO fields, so deriving shifts nothing.
// The per-sound handle objects stored at cWeaponNemesis+0x4598 .. +0x45a4 (moved here 04.12.2026 from the
// .cpp, superseding the single-object cNemesisSub459c placeholder). Arity from the PUSH COUNT at each site
// (evidence s8/s10). DeactivateWeapon vcalls slot 14 (PC +0x38; the PS2 twin calls +0x40 -- the documented
// 2-slot PS2->PC vtable shift). Slot names TODO [inferred shapes only].
struct cNemesisSound {
    virtual void vp00(); virtual void vp01();
    virtual void fn08(int ms);            // +0x08  0x1c0 / 0x5c0   [meaning TODO, evidence T7]
    virtual void vp03(); virtual void vp04(); virtual void vp05();
    virtual void fn18(float a, float b);  // +0x18
    virtual void fn1c(float a);           // +0x1c
    virtual void vp08(); virtual void vp09(); virtual void vp10(); virtual void vp11();
    virtual void vp12(); virtual void vp13();
    virtual void fn38();                  // +0x38  stop (DeactivateWeapon on the +0x459c handle)
};

struct cWeaponNemesis : cLegoWeapon {
    // ⚠ PreparePhysics ONLY -- the MIRROR of cWeaponIcespikes, and the reason a singleton thunk must never
    // be assumed to be slot 11. Secondary slot 12 -> `@88@` thunk 0x00488890 (target 0x00487e20, which also
    // occupies PRIMARY slot 9). UpdatePhysics is NOT overridden: primary slot 8 = 0x004bcf10 and secondary
    // slot 11 = 0x00433480 are both INHERITED. Thunk occurs ONCE in .rdata -> unambiguous.
    virtual int PreparePhysics();    // secondary slot 12 -> @88@ thunk 0x00488890
    // Defined in the .cpp purely to force vtable emission -- a converted BASE alone emits nothing.
    cWeaponNemesis(struct sInitLegoWeapon *init);
    // 0x00486c60 (PS2 cWeaponNemesis::InitialiseObject() 0x002de080). Overrides cLegoWeapon's
    // slot 4 -- the pointer dword at .rdata 0x005338a8 (vtable base 0x00533898 + 0x10) is the ONLY
    // file-backed dword in the image equal to 0x00486c60, i.e. the vtable is its sole entry.
    void  InitialiseObject();           // 0x00486c60
    void  ShutDownObject();            // 0x00487690 (slot 7) base + stop 4 sounds + unload 6+16 textures
    // 0x00487860 (PS2 DeactivateWeapon__14cWeaponNemesisFv 0x002df360). RE-ATTRIBUTED 2026-08-13 (tick 13x):
    // this address was filed as `src/unknown/tu_00487860.cpp` under an invented `cUnk487860::Activate`, on
    // the premise that it was an anonymous data-table callback. It is a plain cWeaponNemesis method --
    // LR2.MAP names it, and it sits between this class's ShutDownObject (0x00487690) and UpdateObject
    // (0x004878b0). Note it HIDES cLegoWeapon::DeactivateWeapon, which the body calls through a base cast.
    void  DeactivateWeapon();          // 0x00487860
    int   GetObjectSize();              // 0x00486c30 (PS2 cWeaponNemesis::GetObjectSize) -- return 0x45a8
    float GetTotalWeaponEffectTime();   // 0x00486c40 (PS2 cWeaponNemesis::GetTotalWeaponEffectTime) sum of 3 static float(s)

    // Own data (04.12.2026), from ShutDownObject's two unload loops and the four StopSound calls.
    // The two quad banks (08.12.2026): the PS2 ctor __ct__14cWeaponNemesisFP15sInitLegoWeapon 0x002ddf10
    // runs the sRenderQuad construction loop over EXACTLY +0x1dc..+0x32dc and +0x331c..+0x457c, and
    // InitialiseObject (PS2 0x002de080) fills them as 7 rows x 16 and 7 rows x 6 (row strides 0x700 /
    // 0x2a0). Dimensions from those loops; names [inferred].
    char           _unk194[0x1dc - 0x194];
    sRenderQuad    m_ringQuads[7][16];    // +0x1dc   material m_textures[0]
    int            m_textures[16];        // +0x32dc  texture bank (ShutDownObject unloads high index first)
    sRenderQuad    m_whispQuads[7][6];    // +0x331c  material m_whispTextures[col]
    int            m_whispTextures[6];    // +0x457c  second texture bank (unloaded high index first)
    int            _unk4594;              // +0x4594
    cNemesisSound *m_sounds[4];           // +0x4598  tracking sound handles (StopSound on each at ShutDown)
};
typedef char _chk_cWeaponNemesis_size[(sizeof(cWeaponNemesis) == 0x45a8) ? 1 : -1];

#endif // WEAPONNEMESIS_H
