// Renderer.cpp -- cRenderer core (PS2 owner: Renderer.cpp, LR2.MAP).
// First reconstructed member: cRenderer::InitialiseGeneric().
//   PS2 twin: cRenderer::InitialiseGeneric() @ SLES 0x002f6f80 (Renderer.cpp, own .obj).
//   PC OG:    FUN_004be0a0 (0x24d bytes code). Called first from InitialiseEngine
//             (FUN_004f6310 @0x4f6316); returns whatever the renderer's vtable[0]
//             (InitialiseD3D8) returns.
//
// The function brings up the renderer's per-frame bookkeeping before the D3D8 device:
//   * three growable object arrays (materials / passes / shade elements),
//   * three animator lists allocated through the tagged engine heap,
//   * three embedded render-group caches (cRenderGroupCache::Initialise, factored out
//     on PC = FUN_004bd5f0; inlined on PS2),
//   * a 0x400-byte scratch table cleared with the game's inline-asm memset,
//   * a cSimpleList header,
// then tail-calls its own vtable[0] (InitialiseD3D8). Backend base.

#include "MemorySystem.h"

// Engine operator-new wrapper (tagged "Memory for New" heap alloc). OG FUN_004a4190.
extern void *operator new(unsigned int size);

// --- declared-only callees (call targets are masked in byte-matching) -------------

// Array element sub-object ctor for the 0x5c-stride material array. OG FUN_004be320
// (__fastcall: element base in ecx, zeros +0x48/+0x4c/+0x54).
extern "C" void __fastcall RGMaterialElemInit(void *elem);

// Shade-element sub-object ctor for the 0x194-stride array. OG FUN_004be2f0
// (__thiscall(this, byte): installs base vtable @0x53570c + packs a nibble @+6).
struct cShadeElem { void Construct(unsigned char kind); };   // FUN_004be2f0

// Embedded render-group cache; its Initialise is a distinct .obj helper on PC
// (inlined on PS2). OG FUN_004bd5f0(this, a, b, c, d).
struct cRenderGroupCache { void Initialise(int a, int b, int c, int d); };

// A cSimpleList header (16 bytes). Its ctor zeroes data/f8/stride and sets count=4.
struct cSimpleList {
    void *data;     // +0x00
    int   count;    // +0x04
    int   f8;       // +0x08
    int   stride;   // +0x0c
    cSimpleList() { data = 0; count = 4; f8 = 0; stride = 0; }
};

// vtable view for the tail InitialiseD3D8 (own vtable slot 0).
struct cRendererVtbl { virtual int Slot0_InitialiseD3D8(); };

// --- 0x004be050 cRenderer::LoadMaterial(const cShadeProps&,int) ---------------------------------
// TU-LOCAL VIEW of the 0x1c-byte shade-property record this overload takes by const reference. There is
// NO shared cShadeProps type in include/ yet: where it belongs (the Renderer.h spine vs a per-TU view)
// is an ESCALATED SPINE DECISION, so this stays TU-local and the only other 0x1c view in the tree
// (sAIShadeProps, src/ai/AISystem.cpp) keeps its own name. The names below are deliberately NEUTRAL fXX:
// every dword is UNATTRIBUTED. What the image DOES attest is (i) the 0x1c size -- `mov ecx,7` +
// `rep movsd` at 0x004be066 copies exactly seven dwords -- and (ii) that the argument is a POINTER to it
// (callers push a pointer, e.g. 0x004c8564 `push edx`, and the callee reads [esi]).
struct cShadePropsView {                           // 0x1c
    int f00;                                       // +0x00
    int f04, f08, f0c;                             // +0x04 .. +0x0c
    float f10, f14, f18;                           // +0x10 .. +0x18
};

// cMaterialProps view carrying ONLY the method this body calls; the record itself is the attested
// 0x58-byte cMaterialProps of include/Textures.h, not duplicated under this name.
struct cMatPropsShadeConvert {
    void Convert(cShadePropsView props);           // 0x004c11e0  __thiscall; the 0x1c argument is BY
                                                   //   VALUE and the callee pops it (`ret 0x1c` at
                                                   //   0x004c14e9, matsz1, re-read by kix1)
};

// cRenderer view: the cShadeProps overload ONLY. The cMaterialProps overload at 0x004c0770 is already on
// the spine header; this one is not, and adding it there is a header edit this run does not make.
struct cRendererShadeMaterial {
    int LoadMaterial(const cShadePropsView &props, int flag);   // 0x004be050
};

// -----------------------------------------------------------------------------------

#include "Renderer.h"   // cRenderer god-object spine (this TU owns InitialiseGeneric; raw-offset R() body)
#include "Textures.h"   // cMaterialProps (the attested 0x58 record) for the 0x004be050 frame local

#define R(o) (*(unsigned int *)((char *)this + (o)))

// cRenderer::LoadMaterial(const cShadeProps&,int)  (OG 0x004be050, 0x49 bytes code; PS2 0x002F6F30,
// Renderer.cpp)  -- the cShadeProps overload.
// The cShadeProps entry point is an adapter: it materialises a stack cMaterialProps, seeds three of its
// fields to zero, asks cMaterialProps::Convert to fill the record from a BY-VALUE copy of the caller's
// 0x1c props, and tail-returns the cMaterialProps overload at 0x004c0770, handing back the material
// handle that overload returns in EAX (callers store it unmodified -- 0x0047a4ca, 0x004c856e -- or
// truncate it to a word at 0x004d194b).
//
// STORE ORDER IS LOAD-BEARING: the OG writes +0x48, then +0x54, then +0x4c (0x004be06e / 0x004be072 /
// 0x004be076). A source that zeroes name[0] before field_54 will not byte-match.
//
// The two seeded dwords keep PLACEHOLDER names: +0x48 and +0x54 are SEMANTICS-UNATTRIBUTED (matsz1 5d --
// no OG reader of +0x54 has been found). +0x4c is the name buffer, so name[0] = 0 is an empty-name seed.
// Do not "tidy" these names here.
int cRendererShadeMaterial::LoadMaterial(const cShadePropsView &props, int flag)
{
    cMaterialProps mp;                                     // sub esp,0x58 -- the SOLE frame local, whose
                                                           //   base IS the reservation start (E-0x58): one
                                                           //   and the same slot is Convert's `this`
                                                           //   (lea ecx,[esp+0x28] @0x004be06a) and the
                                                           //   &props argument (lea ecx,[esp+0xc] @0x004be083)
    mp.props.w[18] = 0;                                    // X+0x48  dword, semantics UNATTRIBUTED
    mp.field_54    = 0;                                    // X+0x54  dword, semantics UNATTRIBUTED
    mp.name[0]     = 0;                                    // X+0x4c  byte: empty name
    ((cMatPropsShadeConvert *)&mp)->Convert(props);        // 0x004c11e0  by-value 0x1c copy, callee pops it
    return ((cRenderer *)this)->LoadMaterial(&mp, flag);   // 0x004c0770  the material handle is the result
}

int cRenderer::InitialiseGeneric()
{
    R(0x4d0) = 8;
    R(0x4d4) = 8;
    R(0x4d8) = 3;

    // Material array: 0x7d elements of 0x5c bytes; per-element ctor + two tail zeros.
    char *mat = (char *)operator new(0x2cec);
    char *matBase;
    if (mat) {
        char *p = mat + 0x5a;
        int n = 0x7d;
        do {
            RGMaterialElemInit(p - 0x5a);
            *(unsigned char  *)(p - 2) = 0;
            *(unsigned short *)p       = 0;
            p += 0x5c;
        } while (--n);
        matBase = mat;
    } else {
        matBase = 0;
    }
    R(0x88) = (unsigned int)matBase;

    // Pass array: 0x340 elements of 8 bytes, all zeroed.
    char *pass = (char *)operator new(0x1a00);
    char *passBase;
    if (pass) {
        char *p = pass;
        int n = 0x340;
        do {
            *(unsigned int   *)p       = 0;
            *(unsigned short *)(p + 4)  = 0;
            p += 8;
        } while (--n);
        passBase = pass;
    } else {
        passBase = 0;
    }
    R(0x8c) = (unsigned int)passBase;

    // Shade-element array: 0x20 elements of 0x194 bytes; ctor + three zeros + derived vtable.
    char *shade = (char *)operator new(0x3280);
    char *shadeBase;
    if (shade) {
        char *p = shade + 0x18c;
        int n = 0x20;
        do {
            ((cShadeElem *)(p - 0x18c))->Construct(1);
            *(unsigned int *)(p - 4)     = 0;
            *(unsigned int *)p           = 0;
            *(unsigned int *)(p + 4)     = 0;
            *(void **)(p - 0x18c)        = (void *)0x536394;
            p += 0x194;
        } while (--n);
        shadeBase = shade;
    } else {
        shadeBase = 0;
    }
    R(0x94) = (unsigned int)shadeBase;

    // Animator lists through the tagged engine heap.
    R(0x98) = (unsigned int)cMemorySystem::GetMemorySys()->GetMemoryHigh(0x80,  (char *)"Animated textures");
    R(0xa0) = (unsigned int)cMemorySystem::GetMemorySys()->GetMemoryHigh(0x80,  (char *)"Animated materials");
    R(0xa8) = (unsigned int)cMemorySystem::GetMemorySys()->GetMemoryHigh(0x180, (char *)"Material animators");
    R(0xac) = 0;
    R(0xa4) = 0;
    R(0x9c) = 0;
    R(0x90) = 0;

    // Three embedded render-group caches. c1 is kept live (reused for its &cache store);
    // c2/c3 are computed inline at both the call and the store so the this-lea schedules
    // into the arg-push sequence exactly as the OG does.
    cRenderGroupCache *c1 = (cRenderGroupCache *)((char *)this + 0x04);
    c1->Initialise(0x800, 3000, 2, 0);
    ((cRenderGroupCache *)((char *)this + 0x2c))->Initialise(0x321, 0x200, 0, 1);
    ((cRenderGroupCache *)((char *)this + 0x54))->Initialise(2, 0x100, 0, 0);
    R(0x7c) = (unsigned int)c1;
    R(0x80) = (unsigned int)((char *)this + 0x2c);
    R(0x84) = (unsigned int)((char *)this + 0x54);

    // 0x400-byte scratch table cleared with the game's hand-written inline-asm memset.
    R(0xb0)  = 0;
    R(0x4dc) = 0;
    void *clr = (char *)this + 0xb4;
    __asm {
        mov edx, 0x400
        mov eax, 0
        mov ecx, edx
        mov edi, clr
        shr ecx, 2
        jecxz cd
        rep stosd
    cd:
        mov ecx, edx
        and ecx, 3
        jz  cb
        rep stosb
    cb:
    }

    // cSimpleList header + its element storage.
    cSimpleList *lst = new cSimpleList;
    R(0x4c4) = (unsigned int)lst;
    lst->stride = 0x10;
    // Split GetMemorySys() so the count*stride product is evaluated AFTER the call, forcing
    // both fields to be re-read from memory (imul-from-mem) rather than folding stride=0x10.
    cMemorySystem *ms = cMemorySystem::GetMemorySys();
    lst->data = ms->GetMemoryHigh(lst->count * lst->stride, (char *)"Elements in a cSimpleList");

    R(0x4c0) = 0;
    R(0x4b4) = 0;
    return ((cRendererVtbl *)this)->Slot0_InitialiseD3D8();
}


// cMaterial::cMaterial()  (OG FUN_004be320, PS2 cMaterial::cMaterial() @0x2f7480, 14 bytes).
// Zero the three "in use / animator / refcount" fields; the array-ctor loop in
// InitialiseGeneric zeroes the remaining +0x58/+0x5a fields inline.
class cMaterialCtorView {
public:
    cMaterialCtorView();
};
cMaterialCtorView::cMaterialCtorView()
{
    *(unsigned int  *)((char *)this + 0x48) = 0;
    *(unsigned int  *)((char *)this + 0x54) = 0;
    *(unsigned char *)((char *)this + 0x4c) = 0;
}


// cMultiFrameTexture::cMultiFrameTexture(unsigned char)  (OG FUN_004be2f0,
// PS2 cMultiFrameTexture::cMultiFrameTexture() @0x2f73e0, 37 bytes, __thiscall + 1 stack arg).
// Install the base vtable (@0x53570c) and pack the low nibble of `kind` into bits 2..5 of the
// half-word @+6, preserving its top two bits (0xc000).
//
// REIMPLEMENTED (no golden): byte-identical under base/sp5/rtm, but this .obj (Renderer.cpp)
// is pinned to `pack` by InitialiseGeneric, and under pack the compiler schedules the
// independent 6-byte `mov [this],vtbl` store into a different slot (20 bytes reorder, invariant
// across every source ordering tried). Behaviorally exact; a pack-only scheduling floor.
// `kind` is modelled as unsigned int (masked so the OG's byte-load `mov cl,[esp+4]` + dword
// `and ecx,0xf` are reproduced; an `unsigned char` param instead emits a byte-AND + zero-extend).
class cMultiFrameTextureCtorView {
public:
    cMultiFrameTextureCtorView(unsigned int kind);
};
cMultiFrameTextureCtorView::cMultiFrameTextureCtorView(unsigned int kind)
{
    unsigned int w = *(unsigned short *)((char *)this + 6);
    *(void **)this = (void *)0x53570c;
    *(unsigned short *)((char *)this + 6) = (unsigned short)(((kind & 0xf) << 2) | (w & 0xc000));
}

// The 4-byte BGRA cRenderer::ConvertHSVToBGR returns BY VALUE. It needs its own view rather than the
// canonical POD cBGRA (include/Overlay.h) because the OG returns it through a HIDDEN POINTER (sret), and
// MSVC only does that for a type that is not trivially returnable -- a 4-byte POD would come back in EAX.
// The declared-only destructor is what makes it non-trivial; nothing in this function calls it. Uniquely
// named, per the documented dup-ratchet escape already used by cExplBGRA in include/Explosion.h.
struct cRenderBGRA {
    unsigned char b, g, r, a;
    // INLINE EMPTY body, not declared-only: it still makes the type non-trivially-destructible (which
    // is what forces sret), but emits no symbol. A declared-only dtor would mint an unresolved extern
    // that corresponds to NO function in the OG -- a modelling artifact leaking into the link metric.
    ~cRenderBGRA() {}
};

// cRenderer::ConvertHSVToBGR(int, int, int)  (OG 0x004be460, 0x144; PS2 ConvertHSVToBGR__9cRendererFiii
// @0x2f74a0) -- the standard HSV->RGB sector algorithm in 10-bit fixed point (0x400 == 1.0), returning a
// packed BGRA with alpha forced opaque.
//
// `sec` is the hue sector already SCALED by 0x400 -- it is both the switch key and the term subtracted to
// get the fractional part, which is why the OG compares against 0, 0x400 ... 0x1400 rather than 0..5. The
// three interpolants are the usual p/q/t, and each divide by 0x400 carries MSVC's signed-division fixup
// (`>> 31 & 0x3ff` added before the shift), so they are written as plain `/ 0x400` here. Channels are
// finally narrowed 10-bit -> 8-bit by `>> 2`.
cRenderBGRA cRenderer::ConvertHSVToBGR(int h, int s, int v)
{
    int pRaw = (0x400 - s) * v;
    int sec  = (h / 60) * 0x400;
    int frac = (h * 0x400) / 60 - sec;

    int qRaw = frac * s;
    qRaw = (0x400 - (qRaw / 0x400)) * v;
    int tRaw = (0x400 - frac) * s;
    tRaw = (0x400 - (tRaw / 0x400)) * v;

    int p = pRaw / 0x400;
    int q = qRaw / 0x400;
    int t = tRaw / 0x400;

    int bb, gg, rr;
    switch (sec) {
    case 0x0000: bb = p; gg = t; rr = v; break;
    case 0x0400: bb = p; gg = v; rr = q; break;
    case 0x0800: bb = t; gg = v; rr = p; break;
    case 0x0c00: bb = v; gg = q; rr = p; break;
    case 0x1000: bb = v; gg = p; rr = t; break;
    case 0x1400: bb = q; gg = p; rr = v; break;
    default:     bb = s; gg = s; rr = s; break;
    }

    cRenderBGRA out;
    out.b = (unsigned char)(bb >> 2);
    out.g = (unsigned char)(gg >> 2);
    out.r = (unsigned char)(rr >> 2);
    out.a = 0xff;
    return out;
}


// ---------------------------------------------------------------------------------------------------
// THE PROJECTED-SHADOW TERRAIN LIST  (OG 0x004be5b0 / 0x004be5e0)
//
// MOVED HERE FROM src/shadows/Shadows.cpp AT t1238, and the move is the oracle's, not a preference:
// LR2.MAP records both as `(func,global) found in Renderer.cpp`, PS2 .text 0x2F7620 and 0x2F7650 --
// inside Renderer.cpp's block, not Shadows.cpp's (0x265FB0..0x2686A0). Four of their six PC
// neighbours (0x004be460 ConvertHSVToBGR, 0x004be650 InitialiseProjectedShadows) are already in this
// file. Neither carries a golden, so nothing was blessed or re-blessed by the move; the gate was run
// on src/shadows and src/render regardless, because moving a body between TUs changes what each TU
// compiles.

// Growable-array header for the projected-shadow terrain list (@cRenderer+0x4c4).
struct sShadowGrowArray {
    char *data;                                       // +0x00
    int   stride;                                     // +0x04
    int   count;                                      // +0x08
};

// cRenderer::AddTerrainToShadowList(cTerrain2*)  (OG 0x004be5b0) — append to the projected-shadow
// terrain growable-array. Twin of PS2 @SLES 0x2f7620.
// INSTRUCTION-SELECTION FLOOR (not blessed; base 26%, all backends 26%, control-flow 100% -> logic
// correct): the OG materializes the full slot address (imul;add;mov[eax]) before the count++ (which
// clobbers the index reg); MSVC-base here stores count first then base-indexes ([edx+eax]). No source
// shape recovers the OG order.
void cRenderer::AddTerrainToShadowList(void *terrain)
{
    sShadowGrowArray *l = terrainShadowList;
    int i = l->count;
    l->count = i + 1;
    *(void **)(l->data + l->stride * i) = terrain;
}

// cRenderer::RemoveTerrainFromShadowList(cTerrain2*)  (OG 0x004be5e0, 0x62 bytes, `ret 4` at 0x004be63f
// then THREE `90`; PS2 @SLES 0x2f7650) -- the erase half of the pair above: linear-search the
// projected-shadow growable array for `terrain`, and on a hit drop the count by one and slide the tail
// down over the removed slot.
//
// **THE HOIST LEVER CUTS BOTH WAYS INSIDE THIS ONE LOOP.** `count` is read ONCE into a register before the
// loop and the bottom test compares against that register -- so it is a LOCAL. But `stride` and `data` are
// RE-READ from the header on EVERY iteration (`mov edi,[ecx+4]` / `mov ebx,[ecx]` at the top of the body),
// so those two must stay BARE member reads. Hoisting all three, or none, diverges either way.
//
// The tail slide is a BYTE copy, not a `rep movs` and not a memmove call: the OG counts
// `(last - i) * stride` bytes and moves them one at a time with `mov dl,[ecx]` / `mov [eax],dl`, guarded by
// a `test`/`jle` before the do-while.
//
// **BOTH LOOPS USE A COMPILER-GENERATED GUARD, NOT A HAND-WRITTEN ONE (the 35h lever).** The OG's two
// `test`/`jle` guards in front of bottom-tested loops are what /O2 makes of a plain `for`. This body used
// to spell all three exits by hand -- `if (n <= 0) return;`, a `for (;;)` with `break`/`return` arms, and a
// `while (bytes > 0)` -- and that cost control flow 75.0. Written as two plain `for`s with the found block
// inline and ending in `return`, control flow is 100.0 and skeleton went 42.2 -> 46.3.
//
// **RESIDUAL AT 46.3, STATED AS AN OBSERVATION: ours HOISTS `data` and `stride` out of the search loop and
// then STRENGTH-REDUCES the indexed address into a cursor it advances by `stride` (`add esi,edx`), while
// the OG re-reads both fields and does a fresh `imul` every iteration.** The two are one mechanism, not
// two: MSVC can only strength-reduce the multiply BECAUSE it hoisted the stride, and a variable stride is
// otherwise irreducible. The extra live value is also why ours burns a fourth callee-saved register
// (`push ebp` / `pop ebp`, 48 insns against the OG's 47) where the OG keeps the header pointer in ECX
// itself. **No source spelling that defeats the invariant-load hoist is known; `volatile` would change
// semantics and is not it.**
void cRenderer::RemoveTerrainFromShadowList(void *terrain)
{
    sShadowGrowArray *l = terrainShadowList;
    int n = l->count;
    int i;
    for (i = 0; i < n; i++) {
        if (*(void **)(l->data + l->stride * i) == terrain) {
            int last = l->count - 1;
            l->count = last;
            if (i < last) {
                int bytes = (last - i) * l->stride;
                char *dst = l->data + l->stride * i;
                char *src = dst + l->stride;
                for (; bytes > 0; bytes--) {
                    *dst = *src;
                    dst++;
                    src++;
                }
            }
            return;
        }
    }
}


// ---------------------------------------------------------------------------------------------------
// cRenderer::ShutdownProjectedShadows()  (OG 0x004be860, 0x66 bytes; PS2 0x002f7930, Renderer.cpp)
//
// LR2.MAP: ShutdownProjectedShadows__9cRendererFv (func,global) found in Renderer.cpp. Statement shape
// is the PS2 twin's: decrement the refcount only when non-zero, and on the 1->0 edge delete the shadow
// render group (non-virtual dtor -> dtor 0x4a7cc0 + operator delete 0x4a41b0), then release the texture
// and material through gpRenderer (both bodies reload the global for those receivers, like the PS2).
// Sole caller: cModel::DeleteShadowInfo 0x004c6c90 (src/shadows/Shadows.cpp, tail step).

#include "RenderGroup.h"   // cRenderGroup (the projected-shadow render group deleted here)

void operator delete(void *p);   // 0x004a41b0

void cRenderer::ShutdownProjectedShadows()
{
    if (m_shadowRefCount != 0 && --m_shadowRefCount == 0) {
        if (m_shadowGroup != 0) {
            delete m_shadowGroup;
            m_shadowGroup = 0;
        }
        gpRenderer->UnloadTexture(m_shadowTexture, 1);
        gpRenderer->UnloadMaterial(m_shadowMaterial);
    }
}

// =============================================================================================
// THE HEAD OF THIS TU's RUN, MOVED HERE FROM src/particles/Particles.cpp AT t1299.
// Owed since t1189, which corrected the NAMES and deferred the filing in as many words;
// t1247 recorded it as a FILING DEBT (not a naming question). 110 ticks.
//
// EVIDENCE. LR2.MAP: `Clear__12cRenderCacheFv (func,global) found in Renderer.cpp` -- a
// (func,global) symbol is out-of-line and exists in exactly ONE compiland, so 0x004bd710 is
// this compiland's. `Initialise__12cRenderCacheFiiii` and `Shutdown__12cRenderCacheFv` carry no
// address (they sit in the .mwcats_ discarded-COMDAT list, header inlines on PS2), so they are
// placed by POSITION rather than attestation: the three are consecutive and sit immediately
// before the six cRenderCache-derived cache methods at 0x004bd770..0x004bda1f.
//
// THE WALL AGREES: marker 0x004bd5e0 .. marker 0x004becd0 holds 26 bodies and EVERY attested one
// says Renderer.cpp -- 22 attested, of which 20 are (func,global) and 2 are COMDATs that cannot
// vote (t1298). Below the marker is a solid run of eight
// cParticleManager bodies all attesting Particles.cpp, ending at 0x004bd590. The marker is the
// boundary between the two, and a TU's marker sits at the HEAD of its own run -- so it is ours.
//
// NOT DONE HERE, DELIBERATELY: the CLASS is still spelled cParticleManager. The oracle's class is
// cRenderCache (`__ct__12cRenderCacheFv`, `__vt__12cRenderCache`, both PS2 Rendering.cpp) and the
// real fix embeds a cRenderCache at +0x04 and rewrites field access in every byte-DONE body of
// Particles.cpp. That is a RENAME, it changes three mangled labels and forces a re-bless, and
// t1189 already separated it from the filing. Keeping the spelling is what makes this move
// byte-neutral and golden-preserving. THE NAMING DEBT REMAINS OWED.
// =============================================================================================

#include "Particles.h"   // cParticleManager -- these are its methods by SPELLING; the oracle
                         // calls the class cRenderCache. See the note above.

// File-scope constant initialiser (OG 0x004bd5e0, 0xf bytes) -- fld [0x00536380] / fadd st(0),st(0) /
// fstp [0x0067a3cc] / ret. 0x00536380 was READ from the image and holds 0x40490fdb == 3.14159274f, so
// this precomputes a full turn into 0x0067a3cc. `fadd st(0),st(0)` is x + x, never x * 2.0f; the PC
// cannot fold it because pi is an extern const.
// NEITHER GLOBAL IS ORACLE-NAMED -- both names below are our address-anchored placeholders.
// The owning .obj is settled by CONTAINMENT: this sits between two byte-DONE rows of this file,
// 0x004bd590 and 0x004bd5f0.
extern float g_pi536380;
extern float g_twopi67a3cc;

void InitConst67a3cc() { g_twopi67a3cc = g_pi536380 + g_pi536380; }

// cParticleManager::InitialiseRenderCache(a,b,c,d)  (OG 0x004bd5f0, 0xe0 bytes; no PS2 twin -- inlined
// on PS2, [inferred] name). Allocate the render-group cache: a `b`-entry pool of 16-byte records
// (+0x0c), plus order/lookup tables of `a`+1 ints each (+0x08/+0x04) zero-filled with the game's inline
// __asm memset, then mark the cache active (+0x20) and ClearRenderCache(). This is a SHARED render-cache
// setup: also invoked 3x by cRenderer::InitialiseGeneric (FUN_004be0a0) on its embedded caches.
//
// ⛔ THE CLAIM "the cache methods live in the Particles.cpp .obj" WAS REFUTED AT t1259 AND REMOVED.
// LR2.MAP attests `Clear__12cRenderCacheFv (func,global) found in Renderer.cpp`, and the ADDRESSES
// agree: every rowed body through 0x004bd590 attests Particles.cpp, every rowed body from 0x004bd770
// up (cSortedRenderCache / cGroupedRenderCache / cShadowRenderCache / cRenderer) attests Renderer.cpp,
// and 0x004bd710 sits among the latter.
//
// ⛔ t1259 SAID 0x004bd5f0 AND 0x004bd6d0 WERE UNDETERMINED AND THEIR NAMES OURS. THAT WAS WRONG,
// CORRECTED AT t1260: `Initialise__12cRenderCacheFiiii` and `Shutdown__12cRenderCacheFv` ARE in
// LR2.MAP -- in the ADDRESS-LESS section (PS2-inlined functions have no `.text`, so no `found in`
// line), both attributed to Renderer.cpp and to nothing else. t1259 asserted their absence from a
// join that reads only the addressed table. **ALL THREE BELONG TO Renderer.cpp.**
//
// ⚠ THAT SECTION IS A USE LIST, NOT AN OWNERSHIP LIST: it names an inlined function once per TU
// that inlined it (cMobilePhysics::StoreOldPQ appears under 29 compilands). It settles ownership
// only when the set is a SINGLETON, which it is for both of these. See audit_src_spelling.
// inlined_owner(), which refuses to answer otherwise.
//
// ⚠ THE MOVE IS OWED AND BLOCKED ON A CLASS EXTRACTION, MEASURED AT t1259: these methods are modelled
// as cParticleManager's because they use its fields, but the oracle's class is `cRenderCache`
// (`__ct__12cRenderCacheFv`, `__vt__12cRenderCache`, both in PS2 Rendering.cpp). The cache occupies
// cParticleManager +0x04..+0x27 -- NINE consecutive dwords, 0x24 bytes -- so extracting it means
// embedding a cRenderCache at +0x04 and rewriting field access in every byte-DONE body in this file.
// Tier 2. include/Renderer.h models no cache at all, so cRenderer's three embeddings are unlocated.
// RET 0x10 (__thiscall, 4 stack args).
void cParticleManager::InitialiseRenderCache(int a, int b, int c, int d)
{
    particleCount = b;                                 // +0x18
    cacheSize = a;                                     // +0x1c
    field14 = c;                                       // +0x14
    field10 = d;                                       // +0x10
    pool = ::operator new(b << 4);                     // +0x0c : b records of 16 bytes

    // Split GetMemorySys() into a local so the size arg is evaluated AFTER the call (re-reads
    // cacheSize from the field), matching the OG's call-object-then-args order.
    cMemorySystem *ms1 = cMemorySystem::GetMemorySys();
    orderTable  = (int *)ms1->GetMemoryHigh(cacheSize * 4 + 4, (char *)"Render group cache order table");
    cMemorySystem *ms2 = cMemorySystem::GetMemorySys();
    lookupTable = (int *)ms2->GetMemoryHigh(cacheSize * 4 + 4, (char *)"Render group cache lookup table");

    // Zero the order table (inline __asm memset, DIRECT eax=0 variant; forces the EBP frame).
    int   sz1 = cacheSize * 4 + 4;
    void *o1  = orderTable;
    __asm {
        mov edx, sz1
        mov eax, 0
        mov ecx, edx
        mov edi, o1
        shr ecx, 2
        jecxz oa
        rep stosd
    oa:
        mov ecx, edx
        and ecx, 3
        jz  ob
        rep stosb
    ob:
    }

    // Zero the lookup table.
    int   sz2 = cacheSize * 4 + 4;
    void *l1  = lookupTable;
    __asm {
        mov edx, sz2
        mov eax, 0
        mov ecx, edx
        mov edi, l1
        shr ecx, 2
        jecxz la
        rep stosd
    la:
        mov ecx, edx
        and ecx, 3
        jz  lb
        rep stosb
    lb:
    }

    cacheActive = 1;                                   // +0x20
    ClearRenderCache();
}

// cParticleManager::FreeRenderCache()  (OG 0x004bd6d0, 0x31 bytes) [inferred; DX8-only, NO PS2 twin] --
// release the two render-group cache tables through the memory system, then delete the render-cache pool
// (@+0xc). REATTRIBUTION 2026-08-05: this was mislabeled cParticleManager::ShutDownObject with a bogus
// "PS2 twin 0x2c5ca0" claim -- but vtable slot 7 (the real ShutDownObject) is 0x004bd380, and PS2 0x2c5ca0
// frees poolBase@+0x9c (which 0x4bd380 does), not these render-cache tables. This helper has no PS2 twin
// (the render-group cache is a PC DX8 addition), so it keeps an [inferred] name.
void cParticleManager::FreeRenderCache()
{
    cMemorySystem *ms = cMemorySystem::GetMemorySys();
    ms->FreeMemory(lookupTable);
    cMemorySystem *ms2 = cMemorySystem::GetMemorySys();
    ms2->FreeMemory(orderTable);
    ::operator delete(pool);
}

// cParticleManager::ClearRenderCache()  (OG 0x004bd710, 0x5a bytes) — when the cache is active, zero
// the lookup table, reset the counters, and null the order-table head. Name [inferred]; called from
// InitialiseObject. `cacheSize & 0x3fffffff` masks off the two high flag bits.
void cParticleManager::ClearRenderCache()
{
    if (cacheActive > 0) {
        int byteCount = cacheSize << 2;   // top 2 flag bits shift out -> low 30 bits * 4
        void *p = lookupTable;            // homed at the clear block ([ebp-4])
        __asm {
            mov edx, byteCount
            mov eax, 0
            mov ecx, edx
            mov edi, p
            shr ecx, 2
            jecxz rs1
            rep stosd
        rs1:
            mov ecx, edx
            and ecx, 3
            jz rs2
            rep stosb
        rs2:
        }
        cacheActive = 0;
        field24 = 0;
        *orderTable = 0;
    }
}

// 0x004bd830; PAL 0x2f62e0. Shadow submissions form one reverse-order list.
void cShadowRenderCache::Add(eRenderType type, void *object, void *context, int)
{
    cRenderLink *item = &pool[count++];
    item->type = type;
    item->next = *orderTable;
    item->context = context;
    item->object = object;
    *orderTable = item;
}

// 0x004bd770; PAL 0x2f61b0. The shifted depth selects a reverse-order bucket.
void cSortedRenderCache::Add(eRenderType type, void *object, void *context, int key)
{
    cRenderLink *item = &pool[count++];
    cRenderLink **head = &lookupTable[key >> field14];
    item->type = type;
    item->next = *head;
    item->context = context;
    item->object = object;
    *head = item;
}

// 0x004bd7c0; PAL 0x2f6200. Each new group appends a head to the order table.
void cGroupedRenderCache::Add(eRenderType type, void *object, void *context, int key)
{
    if (count >= capacity)
        Render();
    cRenderLink *item = &pool[count++];
    cRenderLink ***entry = &groupLookupTable[key + 1];
    cRenderLink **head = *entry;
    if (head == 0) {
        head = &orderTable[groupCount++];
        head[1] = 0;
        *entry = head;
    }
    item->type = type;
    item->next = *head;
    item->context = context;
    item->object = object;
    *head = item;
}

// 0x004bd870; PAL 0x2f6320. Render highest depth bucket first.
void cSortedRenderCache::Render()
{
    cRenderLink **head = lookupTable + tableSize - 1;
    if (count > 0) {
        while (head >= lookupTable) {
            for (cRenderLink *item = *head; item != 0; item = item->next)
                gpRenderer->RenderLink(*item);
            --head;
        }
    }
}

// 0x004bd8c0; PAL 0x2f63c0. Traverse each group, then clear the cache.
void cGroupedRenderCache::Render()
{
    cRenderLink **head = orderTable;
    if (count > 0) {
        cRenderLink *item = *head;
        while (item != 0) {
            do {
                gpRenderer->RenderLink(*item);
                item = item->next;
            } while (item != 0);
            ++head;
            item = *head;
        }
        Clear();
    }
}

#include "Models.h"
#include "RenderObject.h"
#include "ShadowInfo.h"

// 0x004bd900; PAL 0x2f64c0. Texture shadows precede the volume pass.
void cShadowRenderCache::Render()
{
    cRenderLink **head = orderTable;
    if (gpRenderer->m_detailLevel >= 3 && count > 0) {
        if (gpRenderer->UsesShadowVolumes() == 1) {
            cRenderLink *item = *head;
            while (item != 0) {
                do {
                    cRenderObject *object = (cRenderObject *)item->object;
                    sShadowInfo *shadow = object->m_model->m_shadowInfo;
                    int hasVolume;
                    if (shadow == 0)
                        hasVolume = 0;
                    else
                        hasVolume = shadow->m_faces != 0;
                    if (hasVolume == 0)
                        gpRenderer->RenderShadowTexture(*object);
                    item = item->next;
                } while (item != 0);
                ++head;
                item = *head;
            }
            gpRenderer->SetRenderPipeline((eRenderPipeline)3);
            for (head = orderTable; (item = *head) != 0; ++head) {
                do {
                    cRenderObject *object = (cRenderObject *)item->object;
                    sShadowInfo *shadow = object->m_model->m_shadowInfo;
                    int hasVolume = 0;
                    if (shadow != 0)
                        hasVolume = shadow->m_faces != 0;
                    if (hasVolume == 1)
                        object->m_model->BuildShadowVolume(*object);
                    item = item->next;
                } while (item != 0);
            }
            gpRenderer->RenderShadow();
            gpRenderer->SetRenderPipeline((eRenderPipeline)4);
        } else {
            for (; *head != 0; ++head) {
                for (cRenderLink *item = *head; item != 0; item = item->next)
                    gpRenderer->RenderShadowTexture(*(cRenderObject *)item->object);
            }
        }
    }
}
