// Weapon ThunderBall.cpp — cWeaponThunderBall. PS2 twin Weapon ThunderBall.cpp / cWeaponThunderBall. Backend base.

#include "WeaponThunderBall.h"

// cWeaponThunderBall::~cWeaponThunderBall()  (OG 0x0048e550, 0x12 bytes) — restore both vtables (primary
// 0x00533ed8 @+0, secondary 0x00533e88 @+0x58) then tail-call (jmp) the cGeneralMobile base dtor 0x004bcea0.
// The body is EMPTY on purpose: all 0x12 bytes are compiler-generated from the class shape, and MSVC
// derives ??_G (0x0048e530) and the adjustor{88} thunk (0x0048fd20) from this one definition.
// auto_inline(off) keeps it out-of-line so ??_G emits a real masked-reloc CALL.
#pragma auto_inline(off)
cWeaponThunderBall::~cWeaponThunderBall()
{
}
#pragma auto_inline(on)

// The 4-byte beam colour this TU builds as a temporary. Same four fields as Overlay.h's cBGRA and
// Explosion.h's cExplBGRA, but with the component ctor neither of those carries. TU-LOCAL and
// ADDRESS-FREE: it is a value type, not a layout claim about any object.
struct cTBColour {
    unsigned char b, g, r, a;
    cTBColour(unsigned char b_, unsigned char g_, unsigned char r_, unsigned char a_)
    { b = b_; g = g_; r = r_; a = a_; }
};

// cWeaponThunderBall::ActivateWeapon(cLegoRacer*)  (OG 0x0048f060, 0x63 bytes, ends 0x0048f0c3 then
// THIRTEEN `90`; PS2 ActivateWeapon__18cWeaponThunderBallFP10cLegoRacer 0x003016c0) -- run the cLegoWeapon
// base activation, then seed the beam state: the 2.0f @+0x1a0, the two beam colours @+0x210/+0x214, and two
// zeroed counters @+0x1b0/+0x1b8.
//
// THE TWO COLOURS ARE BY-VALUE TEMPORARIES BUILT BYTE-BY-BYTE IN ONE REUSED STACK SLOT, then read back as
// dwords: `mov cl,0xff` / `mov al,0x80` and four `mov byte ptr [esp+N]` for the first, a partial rewrite
// (`mov cl,0x10`) for the second. BOTH are built before EITHER is stored -- that is MSVC scheduling, not
// source order. The second temporary re-writes [esp+8] with 0xff even though the slot already holds it,
// because it is a fresh object, not an edit of the first.
//
// The base call leaves ecx alone: `push esi` / `mov esi,ecx` / `push eax` / `call` -- the entry `this`
// flows into cLegoWeapon::ActivateWeapon (0x004814b0) unchanged, the same shape 32c read on cWeaponStealth.
// cWeaponThunderBall::DeactivateWeapon()  (OG 0x0048f190, 0x34 bytes, ends 0x0048f1c3 then twelve `90`;
// next function cWeaponThunderBall::UpdateObject at the 16-byte-aligned 0x0048f1d0) -- raise the bit-3
// hide/sleep flag on the flags word @+8, run the cLegoWeapon base deactivate, then clear the counter @+0x1b0.
//
// THE FLAG BLOCK IS THE ESTABLISHED "DEAD `or eax,0x2000000`" IDIOM, not a floor: the never-taken re-test
// `if ((f & 8) == 0)` must be written LITERALLY or VC6 emits nothing for it (see the note on
// cLegoBrickObject::Deactivate in src/brick/BrickBuilder.cpp). The flags word is CACHED in a local across
// the block -- the OG loads `[esi+8]` once into EAX and stores it back twice.
//
// The base call leaves ecx alone (`mov ecx,esi` / `call 0x00481500`), the same shape ActivateWeapon uses.
void cWeaponThunderBall::DeactivateWeapon()
{
    unsigned int *pf = (unsigned int *)((char *)this + 8);
    unsigned int f = *pf;
    if ((f & 8) != 8) {
        f |= 8;
        *pf = f;
        if ((f & 8) == 0)
            *pf = f | 0x2000000;
    }
    ((cLegoWeapon *)this)->DeactivateWeapon();   // cLegoWeapon::DeactivateWeapon 0x00481500
    *(int *)((char *)this + 0x1b0) = 0;
}

void cWeaponThunderBall::ActivateWeapon(cLegoRacer *racer)
{
    ((cLegoWeapon *)this)->ActivateWeapon(racer);   // cLegoWeapon::ActivateWeapon 0x004814b0
    *(float *)((char *)this + 0x1a0) = 2.0f;
    *(cTBColour *)((char *)this + 0x210) = cTBColour(0xff, 0x80, 0x80, 0x80);
    *(cTBColour *)((char *)this + 0x214) = cTBColour(0xff, 0x10, 0x10, 0x80);
    *(int *)((char *)this + 0x1b8) = 0;
    *(int *)((char *)this + 0x1b0) = 0;
}

// cWeaponThunderBall::GetObjectSize()  (OG 0x0048e510; PS2 cWeaponThunderBall::GetObjectSize) -- the object size.
int cWeaponThunderBall::GetObjectSize()
{
    return 0x258;
}

// cWeaponThunderBall::GetTotalWeaponEffectTime()  (OG 0x0048e520; PS2 cWeaponThunderBall::GetTotalWeaponEffectTime)
// -- build-up time + fire time. Names from SLES; addresses are relocs (masked).
float cWeaponThunderBall::GetTotalWeaponEffectTime()
{
    return m_ThunderBuildTime + m_ThunderFireTime;
}

// cWeaponThunderBall::ShutDownObject()  (OG 0x0048efc0, 0xa0 bytes; slot 7; PS2 0x00301600) — run the
// cLegoWeapon base teardown, stop the weapon's three looping sounds (@+0x24c/+0x250/+0x254) via the sound
// system, free its material (@+0x1e4) and two textures (@+0x1ec/+0x1e8) through the renderer, then tear down
// and free the effect render group (@+0x1dc).
void cWeaponThunderBall::ShutDownObject()
{
    char *base = (char *)this;
    ((cLegoWeapon *)this)->ShutDownObject();
    cSoundInterface *ss = cSoundInterface::GetSoundSystem(1);
    ss->StopSound(*(int *)(base + 0x24c));
    ss->StopSound(*(int *)(base + 0x250));
    ss->StopSound(*(int *)(base + 0x254));
    gpRenderer->UnloadMaterial(*(int *)(base + 0x1e4));
    gpRenderer->UnloadTexture(*(int *)(base + 0x1ec), 1);
    gpRenderer->UnloadTexture(*(int *)(base + 0x1e8), 1);
    void *rg = *(void **)(base + 0x1dc);
    if (rg != 0) {
        ((cRenderGroup *)rg)->~cRenderGroup();
        operator delete(rg);
        *(int *)(base + 0x1dc) = 0;
    }
}

// cWeaponThunderBall::UseWeapon()  (OG 0x0048f0d0, 0xb9 bytes; PS2 cWeaponThunderBall::UseWeapon) — arm the
// thunderball: state@+0x184 = 5; if the collision-asleep bit (8) is set, clear it and re-arm bit 0x2000000;
// clear one per-racer scratch slot @+0x1bc for each active racer (count @ gpRaceData+0x18); reset the charge
// fields (+0x19c = 0, +0x1b0 = +0x1b4 = 2); notify the fire sink @+0x254 (slot 13); then snapshot the aim
// position from the owning racer's embedded aim source (this+0x190 -> +0x1e8 -> +0x58, slot 5) into +0x218
// and set the build timer +0x1a8 = 1.2f, +0x1ac = 0.
void cWeaponThunderBall::UseWeapon()
{
    char *base = (char *)this;
    *(int *)(base + 0x184) = 5;

    // Read the flags AT the test, not into a local beforehand — otherwise MSVC hoists the load above
    // the state store at +0x184.
    if ((*(unsigned int *)(base + 8) & 8) != 0) {
        unsigned int flags = *(unsigned int *)(base + 8) & ~8u;
        *(unsigned int *)(base + 8) = flags;
        // The OG re-tests bit 3 after clearing it (always false) — a source-level clear-then-verify.
        if ((flags & 8) == 0) {
            flags |= 0x2000000;
            *(unsigned int *)(base + 8) = flags;
        }
    }

    // Guard FIRST, then set up the walking pointer: the OG tests the racer count before the `lea`, so
    // the pointer must not be live across the guard (otherwise it costs a callee-saved register).
    int i = 0;
    if (gpRaceData->m_numRacers > 0) {
        int *slot = (int *)(base + 0x1bc);
        do {
            *slot = 0;
            i++;
            slot++;
        } while (i < gpRaceData->m_numRacers);
    }

    *(int *)(base + 0x19c) = 0;
    *(int *)(base + 0x1b0) = 2;
    *(int *)(base + 0x1b4) = 2;
    ((cTBFireSink *)*(void **)(base + 0x254))->Slot13();

    char *owner = *(char **)(*(char **)(base + 0x190) + 0x1e8);
    Vector *aim = ((cTBAimSource *)(owner + 0x58))->GetAimPos();
    *(Vector *)(base + 0x218) = *aim;
    *(float *)(base + 0x1a8) = 1.2f;
    *(int *)(base + 0x1ac) = 0;
}

#include "GameData.h"   // gpRaceData @0x0053e3c0 -- racer count at +0x18, racer array at +0x28

extern "C" double sqrt(double);
#pragma intrinsic(sqrt)

// [inferred] the racer position source: an MI secondary base embedded at +0x58 of the object at
// racer+0x1e8 (its own vptr lives there); slot 5 (vtable +0x14) returns the position. Same shape as
// the Bloodhound target reader.
struct cTbPosSource {
    virtual void v0() {}
    virtual void v1() {}
    virtual void v2() {}
    virtual void v3() {}
    virtual void v4() {}
    virtual float *GetPosition();   // slot 5 (vtable +0x14)
};

// [inferred] the racer itself: slot 32 (vtable +0x80) applies a weapon effect.
struct cTbRacer {
    virtual void v00() {}
    virtual void v01() {}
    virtual void v02() {}
    virtual void v03() {}
    virtual void v04() {}
    virtual void v05() {}
    virtual void v06() {}
    virtual void v07() {}
    virtual void v08() {}
    virtual void v09() {}
    virtual void v10() {}
    virtual void v11() {}
    virtual void v12() {}
    virtual void v13() {}
    virtual void v14() {}
    virtual void v15() {}
    virtual void v16() {}
    virtual void v17() {}
    virtual void v18() {}
    virtual void v19() {}
    virtual void v20() {}
    virtual void v21() {}
    virtual void v22() {}
    virtual void v23() {}
    virtual void v24() {}
    virtual void v25() {}
    virtual void v26() {}
    virtual void v27() {}
    virtual void v28() {}
    virtual void v29() {}
    virtual void v30() {}
    virtual void v31() {}
    virtual void ApplyEffect(int kind, float amount, int flag);   // slot 32 (vtable +0x80)
};

// cWeaponThunderBall::RadiusCollisionCheck(int, int)  (OG 0x0048f710, 0x134; PS2
// RadiusCollisionCheck__18cWeaponThunderBallFii 0x302050) -- body-confirmed.
// Sweep every racer (count gpRaceData+0x18, array gpRaceData+0x28) except the firing racer (+400).
// A racer inside the current blast radius (+0x1a0 of the distance from the ball centre at
// +0x218..+0x220) that has not already been hit this discharge (per-racer flag array at +0x1bc) is
// flagged and takes the shock, at DOUBLE damage during the early stages (stage < 3).
// Returns 1 if anyone was hit.
int cWeaponThunderBall::RadiusCollisionCheck(int stage, int damage)
{
    int  n   = gpRaceData->m_numRacers;
    int  hit = 0;
    if (n > 0) {
        int *flag = (int *)((char *)this + 0x1bc);
        do {
            cTbRacer *racer = (cTbRacer *)gpRaceData->m_racers[flag - (int *)((char *)this + 0x1bc)];
            if (racer != 0 && racer != *(cTbRacer **)((char *)this + 400)) {
                float cx = *(float *)((char *)this + 0x218);
                float cy = *(float *)((char *)this + 0x21c);
                float cz = *(float *)((char *)this + 0x220);
                float *rp = ((cTbPosSource *)(*(int *)((char *)racer + 0x1e8) + 0x58))->GetPosition();
                cx = cx - rp[0];
                cy = cy - rp[1];
                cz = cz - rp[2];
                if ((float)sqrt(cx * cx + cy * cy + cz * cz) <= *(float *)((char *)this + 0x1a0)
                 && *flag == 0) {
                    float amount = (float)damage;
                    *flag = 1;
                    if (stage < 3)
                        racer->ApplyEffect(6, amount + amount, 0);
                    else
                        racer->ApplyEffect(6, amount, 0);
                    hit = 1;
                }
            }
            flag++;
            n--;
        } while (n != 0);
        return hit;
    }
    return 0;
}


// `IsSphereInside` was TU-local here through 15u; PROMOTED to the spine in 15v once cSteamPoint::Render
// 0x004d0890 turned out to inline the identical loop. All the load-bearing source shapes and the
// measured-inert cursor bias are documented in the header.
#include "CullingPlanes.h"
extern void *gCurrentCamera;   // 0x00679ef0 (declared cCamera* in src/camera/Camera.cpp; only walked here)

// The renderer's draw list @gpRenderer+0x7c; slot 0 submits a batch. Declared-only view.
struct cTBRenderListV { virtual void Submit(int mode, int a, void *obj, int z); };

// cWeaponThunderBall::Render()  (OG 0x0048fbf0, 0x8a; PS2 Render__18cWeaponThunderBallFv 0x302670) --
// cull the ball against the current camera's planes using its radius @+0x1a0 and position @+0x218; if it
// survives, key it into the renderer's draw list by depth, biased 10 nearer and clamped at zero.
void cWeaponThunderBall::Render()
{
    // Hoisted: the OG's FIRST instruction after the frame is `mov eax,[0x00679ef0]` -- the camera is
    // loaded BEFORE `this` is parked in edi. Reading the radius off `this` first costs eax (and with it
    // the 1-byte `a1` short encoding that only exists for eax).
    char *cam = (char *)gCurrentCamera;
    if (IsSphereInside(*(float *)((char *)this + 0x1a0), cam,
                       (const Vector *)((char *)this + 0x218))) {
        int z = gpRenderer->GetZOrder((const Vector *)((char *)this + 0x218));
        z = z - 10;
        if (z < 0)
            z = 0;
        // gpRenderer is RE-READ here -- the OG loads 0x00549dfc a SECOND time (Rule 6).
        ((cTBRenderListV *)*(void **)((char *)gpRenderer + 0x7c))->Submit(5, 0, this, z);
    }
}
