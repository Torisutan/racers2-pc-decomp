// FlareFX.cpp — cEffectFlares. PS2 twin FlareFX.cpp / cEffectFlares. Backend base.

#include "FlareFX.h"
#include "Sparkles.h"   // sSparkleQuad + sSparkleUVs -- the particle tex/UV block, first modelled there
#include "Maths.h"      // Vector -- position and the zero velocity move as whole Vectors, not scalars
#include "Random.h"     // cRandomWrapper -- the flare rotation seed draws from full stream a1 (@+0x14)

// The three flare textures, homed in src/data/StringConstants.cpp. The case -> texture mapping was READ
// off the OG switch at 0x004770d0 rather than derived from our source: `sub eax,0 / jz 0x0047712e` is
// case 0 (push 0x00547734, store +0x1808), `dec eax / jz 0x0047710c` is case 1 (push 0x0054775c,
// +0x180c), and the fallthrough is case 2 (push 0x0054779c, +0x1810) -- the store offsets already matched
// our three cases, so only the texts change. The texts this file passed for cases 1 and 2
// ("Game Data/Common/Effects/Common/flare1" and ".../flare2") occur 0 times in the whole image.
extern char g_bhFlare547734[];    // 0x00547734  "game data\common\textures\bh_flare.tga"
extern char g_lightFlare54775c[]; // 0x0054775c  "Game Data\Common\Effects\Common\Textures\flares\light_flare.tga"
extern char g_floatyFlare54779c[]; // 0x0054779c  "Game Data\Common\Effects\Common\Textures\flares\floaty_flare.tga"

// cEffectFlares::Initialise()  (OG 0x00476f30, vtable slot 0; PS2 cEffectFlares::Initialise) -- stop the 3
// flare channels, clear the two housekeeping fields, then clear the particle handle (+0) and +4 field of all
// 256 flare slots.
void cEffectFlares::Initialise()
{
    for (int i = 0; i < 3; i++)
        LoadFlareTexture(i, 1);
    field1804 = 0;
    field1814 = 0;
    sFlareContainer *r = flares;
    int n = 256;
    do {
        r->particle = 0;
        r->parent = 0;
        r++;
    } while (--n);
}

// cEffectFlares::Update()  (OG 0x00476fc0, 0x28 bytes; vtable slot 1 -- VTABLE-ATTESTED at 0x00532cdc;
// PS2 `Update__13cEffectFlaresFv` 0x32f3a0, 0x3c) -- walk the 256 flare containers until `field1804` LIVE
// ones have been seen, then return 1.
//
// **THE LOOP BODY IS GENUINELY EMPTY APART FROM THE COUNTER, AND THAT IS WHAT THE BYTES SAY.** There is no
// call, no store and no other read in the whole function: the only work is `cmp dword [eax],0` per slot.
// Note the counter is what the loop test uses, and it advances ONLY on a live slot -- `for (i = 0; i < n; )`
// with the increment INSIDE the `if`, not a plain `for (i = 0; i < 256; i++)`. The pointer advances every
// iteration; the counter does not. Do not "tidy" this into a normal for-loop.
//
// EXTENT: TEN bytes of 0x90 filler precede the entry (Shutdown ends at 0x00476fb6, the entry is
// 0x00476fc0), and 8 bytes follow before Render at 0x00476ff0. So the HOLE is 0x3a and the CODE EXTENT is
// 0x28. Zero x87 bytes. No trailing jump table.
//
// The two exits each get their OWN `mov eax,1 / ret` -- VC6 duplicated the tail rather than jumping to a
// shared epilogue, which is why the byte count is 0x28 and not 0x22.
int cEffectFlares::Update()
{
    sFlareContainer *r = flares;
    int n = field1804;

    for (int i = 0; i < n; ) {
        if (r->particle != 0)
            i++;
        r++;
    }

    return 1;
}

// cEffectFlares::Shutdown()  (OG 0x00476f70, vtable slot 4; PS2 cEffectFlares::Shutdown) -- return every live
// flare particle to the global manager (zeroing each slot), reset the housekeeping field, then stop the 3 flare
// channels (high->low).
void cEffectFlares::Shutdown()
{
    sFlareContainer *r = flares;
    int n = 256;
    do {
        gParticleManager.FreeParticle((cParticle *)r->particle);
        r->particle = 0;
        r++;
    } while (--n);
    field1804 = 0;
    for (int i = 2; i >= 0; i--)
        LoadFlareTexture(i, 0);
}

// cEffectFlares::LoadFlareTexture(FlareEnum, int)  (OG 0x004770d0, 0x9d bytes; PS2 0x0032f560) — load (load!=0)
// or unload (load==0) one of the 3 flare textures (@+0x1808/+0x180c/+0x1810, indexed by type 0/1/2). The load
// path is a type switch (distinct texture name per case); the unload path indexes the handle directly.
void cEffectFlares::LoadFlareTexture(int type, int load)
{
    if (load != 0) {
        switch (type) {
        case 0:
            *(int *)((char *)this + 0x1808) = gpRenderer->LoadTexture(g_bhFlare547734, 0, -1, 1, 1);
            break;
        case 1:
            *(int *)((char *)this + 0x180c) = gpRenderer->LoadTexture(g_lightFlare54775c, 0, -1, 1, 1);
            break;
        case 2:
            *(int *)((char *)this + 0x1810) = gpRenderer->LoadTexture(g_floatyFlare54779c, 0, -1, 1, 1);
            break;
        }
    } else {
        gpRenderer->UnloadTexture(*(int *)((char *)this + type * 4 + 0x1808), 1);
    }
}

// cEffectFlares::StartFlare(sInitFlare&)  (OG 0x00477170, 0x1d7; PS2 StartFlare__13cEffectFlaresFR10sInitFlare
// @0x32f660) -- claim a free flare slot and arm a particle for it; returns the slot index, or -1 if the bank
// is full or the global particle pool is empty.
//
// Where the PC and the twin DIVERGE (the PC is the simpler build on both counts):
//   * the twin INLINES a 3-way type switch that loads one of three named textures; the PC OUTLINES the whole
//     thing into cEffectFlares::LoadFlareTexture(type, 1), so this body just tests the handle and calls it.
//   * the twin copies the colour as FOUR separate bytes into both destinations; the PC copies it as one dword.
// The twin's empty per-slot ctor loop is likewise absent from the PC build.
int cEffectFlares::StartFlare(sInitFlare &init)
{
    int i = 0;
    sFlareContainer *c = flares;
    do {
        if (c->particle == 0)
            break;
        i++;
        c++;
    } while (i < 0x100);
    if (i == 0x100)
        return -1;

    cParticle *p = gParticleManager.GetParticle();
    if (p == 0)
        return -1;

    sFlareContainer *slot = &flares[i];
    field1804 = field1804 + 1;
    slot->particle = p;
    slot->parent = init.f0c;

    if (textures[init.type] == -1)
        LoadFlareTexture(init.type, 1);

    char *q = (char *)p;
    *(unsigned int *)(q + 0x1c) = *(unsigned int *)init.col;
    slot->colour = *(unsigned int *)init.col;
    *(int *)(q + 0x48) = 2;
    *(float *)(q + 0x38) = init.size;
    *(float *)(q + 0x34) = 1.0f;
    *(float *)(q + 0x3c) = init.size;

    // The particle's texture + UV quad (5 dwords @+0x20). Same block cEffectSparkles::StartSparkle fills;
    // its types are modelled in Sparkles.h.  [TODO(promote): this is a cParticle-level block, not a
    // sparkle-specific one -- it belongs in Particles.h once something else needs it.]
    sSparkleQuad quad;
    sSparkleUVs uv = { 0, 1.0f, 1.0f, 0 };
    quad.tex = textures[init.type];
    quad.uv = uv;
    *(sSparkleQuad *)(q + 0x20) = quad;

    // Whole-Vector assignments, not scalar stores: the OG builds the zero velocity in a stack temp and
    // copies it out (three 0-stores followed by three reloads), and moves each position as a lea + 3 dwords.
    *(Vector *)q = Vector(0.0f, 0.0f, 0.0f);

    if (init.f0c == 0) {
        *(Vector *)(q + 0x10) = init.pos;
    } else {
        *(Vector *)&slot->px = init.pos;
        PositionFlareAtParent(slot);
    }

    // Full stream a1 (@+0x14): [0]=mult [1]=inc [2]=bias(1.0f) [3]=mask [4]=state. As in
    // cScriptActor::SetNextExpression, the OG reads the MULTIPLIER through the UNBIASED wrapper pointer and
    // only then biases the base by 20 == &a1; the masked state OR'd with the bias reinterprets as a float in
    // [1,2), which is rescaled here to [0,0.5).
    cRandomWrapper *rw = cRandomWrapper::GetRandomWrapper();
    unsigned int m = ((unsigned int *)rw)[5];   // rw+0x14 == a1.mult, via the UNBIASED pointer
    unsigned int *st = (unsigned int *)&rw->a1;
    unsigned int s = m * st[4] + st[1];
    st[4] = s;
    union { unsigned int u; float f; } bits;
    bits.u = (st[3] & s) | st[2];
    *(float *)(q + 0x50) = 0.5f;
    *(int *)(q + 0x54) = i;
    *(float *)(q + 0x4c) = (bits.f - 1.0f) * 0.5f;
    return i;
}

#include "Renderer.h"        // cRenderer spine + sRenderContext (device @+0x7c) + GetZOrder
extern cRenderer *gpRenderer;   // *(cRenderer**)0x00549dfc

// Placeholder view of cRenderer's vtable covering only the two slots this function vcalls by byte
// offset. Slot 24 (+0x60) projects a world position and fills a two-float screen result, returning a
// value the OG DISCARDS (`fstp st(0)`); slot 26 (+0x68) is a no-argument setup call made once before
// the loop. cRenderBatchVT models other slots of this same vtable but declares p24/p26 as void/no-arg,
// which is the wrong shape here, so this TU keeps its own view rather than changing a shared header.
struct cFlareRendererVT {
    virtual void p00(); virtual void p01(); virtual void p02(); virtual void p03();
    virtual void p04(); virtual void p05(); virtual void p06(); virtual void p07();
    virtual void p08(); virtual void p09(); virtual void p10(); virtual void p11();
    virtual void p12(); virtual void p13(); virtual void p14(); virtual void p15();
    virtual void p16(); virtual void p17(); virtual void p18(); virtual void p19();
    virtual void p20(); virtual void p21(); virtual void p22(); virtual void p23();
    virtual float Project(const Vector *pos, float *out);   // slot 24 -> +0x60
    virtual void p25();
    virtual void BeginFlares();                             // slot 26 -> +0x68
};

// The three .rdata constants the alpha computation reads. **They must be EXTERNS, not literals: the
// OG computes `256.0f / (PI + PI)` AT RUNTIME (`fld` / `fadd st,st` / `fdivr`), which literals would
// let MSVC constant-fold away -- the 28c block-constant-folding lever, measured here at +25.6.**
extern float g_3pt14159274_532f54;      // 0x00532f54 (= 3.14159274f)
extern float g_256_532f60;    // 0x00532f60 (= 256.0f)
extern float g_half52f408;    // 0x0052f408 (= 0.5f)

// cEffectFlares::Render()  (OG 0x00476ff0, 0xde = 75 insns, no padding -- the row's size was flagged
// UNVERIFIED by the 28i sweep and is CONFIRMED here by byte accounting).
// Owner "cEffectFlares (FlareFX.cpp)", read from the row. NOTE the class is SPLIT across TUs --
// cEffectFlares::StopFlare lives in src/flare/cFlare.cpp -- so this was audited by address.
//
// **BUILD VARIANT `/Oy- /QIfist`, the same pair 28t needed: `push ebp` / `mov ebp,esp` gives /Oy-,
// and the bare `fistp` (no __ftol call) gives /QIfist. Both were chosen from the dump BEFORE the
// first measurement.**
//
// SHAPES PINNED FROM --dump-og:
//  (1) `this` AND THE WALKING POINTER LIVE IN STACK SLOTS ([ebp-8] and [ebp-4]) and are RELOADED at
//      the bottom of every iteration, with the index in ebx -- offset and counter both live (28a/28d).
//  (2) THE SLOT-24 RETURN IS DISCARDED (`fstp st(0)`), i.e. the call is an expression statement whose
//      value is thrown away -- the 26x lever.
//  (3) THE LIVE COUNT IS RE-READ: once for the entry guard, again after the slot-26 setup call, and
//      again as the loop's bottom test.
//  (4) TWO NESTED GUARDS: a null `particle` skips the whole body to the loop tail, while a null
//      `parent` skips ONLY the PositionFlareAtParent call.
void cEffectFlares::Render()
{
    if (field1804 == 0)
        return;

    ((cFlareRendererVT *)gpRenderer)->BeginFlares();

    if (field1804 == 0)
        return;

    sFlareContainer *c = flares;
    int i = 0;
    do {
        char *p = (char *)c->particle;
        if (p != 0) {
            if (c->parent != 0)
                PositionFlareAtParent(c);

            float out[2];
            ((cFlareRendererVT *)gpRenderer)->Project((const Vector *)(p + 16), out);

            float k = g_256_532f60 / (g_3pt14159274_532f54 + g_3pt14159274_532f54);
            float t = (out[1] + out[0]) * g_3pt14159274_532f54 * g_half52f408 * k;
            *(int *)(p + 64) = (int)t & 255;

            int v = gpRenderer->GetZOrder((const Vector *)(p + 16));
            gpRenderer->device->DrawBatch(2, 0, p, v);
        }
        i++;
        c++;
    } while (i != field1804);
}

// cEffectFlares::PositionFlareAtParent(sFlareContainer*)  (OG 0x00477440, 0x8f bytes; PS2
// PositionFlareAtParent__13cEffectFlaresFPQ213cEffectFlares15sFlareContainer) -- re-anchor a parented
// flare: take the slot's parent-relative offset, rotate it into world space by the parent's orientation,
// add the parent's world position, and write the result into the particle.
//
// The parent's render sub-object hangs off its +0x48, and carries the orientation QUATERNION at +0x8c and
// the world POSITION at +0x9c. THE OG RE-READS BOTH `c->parent` AND ITS +0x48 after the operator*= call
// rather than keeping either in a callee-saved register, so neither is cached in a local here.
//
// BOTH VECTOR MOVES ARE STRUCT COPIES, NOT THREE FLOAT STORES -- the OG shifts all three components with
// INTEGER movs, which is what a Vector assignment compiles to (the same tell src/force/MaterialPoint.cpp
// documents for GetWorldAcceleration's `Vector w = *(const Vector *)(body + 0x108);`).
void cEffectFlares::PositionFlareAtParent(sFlareContainer *c)
{
    Vector v = *(const Vector *)&c->px;
    Matrix m;

    m = *(const Quaternion *)(*(char **)((char *)c->parent + 0x48) + 0x8c);
    v *= m;

    const Vector *pos = (const Vector *)(*(char **)((char *)c->parent + 0x48) + 0x9c);
    v.x = v.x + pos->x;
    v.y = v.y + pos->y;
    v.z = v.z + pos->z;
    *(Vector *)((char *)c->particle + 0x10) = v;
}

// ---------------------------------------------------------------------------------------------------
// MOVED HERE FROM src/flare/cFlare.cpp AT t1244, and RENAMED off the repo-local duplicate class
// `cFlareEffect` onto the oracle's `cEffectFlares`. LR2.MAP attests StopFlare__13cEffectFlaresFi
// in FlareFX.cpp, PS2 .text 0x0032F9B0 between StartFlare (0x0032F660) and SetBrightness
// (0x0032FA30) -- and the PC holds the same three in the same order at 0x00477170 / 0x00477350 /
// 0x004773a0. The golden was already named cEffectFlares.StopFlare.match.
//
// THE BODY KEEPS ITS RAW-OFFSET ARITHMETIC VERBATIM. Rewriting `this + handle*0x18 + 4` as
// flares[handle] would be the same address by this header's layout, but re-typing a byte-DONE
// body is a codegen risk taken for cosmetics; the equivalence is recorded instead.
struct cFlareReleaser { void Release(void *flare); };   // 0x004bd590 (= cParticleManager::FreeParticle)
// cEffectFlares::StopFlare(int)  (OG 0x00477350, 0x41 bytes) — release the flare in slot `handle` (records @+4,
// stride 0x18): if the handle is in [0,0x100), release the slot's flare via the global helper, clear the slot,
// and drop the active-flare count (@+0x1804).
void cEffectFlares::StopFlare(int handle)
{
    if (handle >= 0 && handle < 0x100) {
        void **slot = (void **)((char *)this + handle * 0x18 + 4);
        ((cFlareReleaser *)&gParticleManager)->Release(*slot);
        *slot = 0;
        *(int *)((char *)this + 0x1804) -= 1;
    }
}
