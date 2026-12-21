// Renderer.cpp -- cRenderer core (PS2 owner: Renderer.cpp, LR2.MAP).
// First reconstructed member: cRenderer::InitialiseGeneric().
//   PS2 twin: cRenderer::InitialiseGeneric() @ SLES 0x002f6f80 (Renderer.cpp, own .obj).
//   PC OG:    FUN_004be0a0 (0x24d bytes code). Called first from InitialiseEngine
//             (FUN_004f6310 @0x4f6316); returns whatever the renderer's vtable[0]
//             (Initialise) returns.
//
// The function brings up the renderer's per-frame bookkeeping before the D3D8 device:
//   * the material, texture-bind and animated-texture arrays,
//   * three animator lists allocated through the tagged engine heap,
//   * three embedded render-group caches (cRenderCache::Initialise, factored out
//     on PC = FUN_004bd5f0; inlined on PS2),
//   * a 0x400-byte table cleared one dword at a time,
//   * a cSimpleList header,
// then calls its virtual Initialise entry point.

#include "MemorySystem.h"

// Engine operator-new wrapper (tagged "Memory for New" heap alloc). OG FUN_004a4190.
extern void *operator new(unsigned int size);

// --- declared-only callees (call targets are masked in byte-matching) -------------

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

#include "Renderer.h"   // cRenderer god-object spine
#include "File.h"
#include "PrimitiveBuffer.h"
#include "Textures.h"   // cMaterialProps (the attested 0x58 record) for the 0x004be050 frame local
#include <new>

// cPrimitiveBuffer::AddIndicesFromFile(cFile&, int) (OG 0x004be020) -- read `count` 16-bit indices
// behind the ones already in the buffer.
void cPrimitiveBuffer::AddIndicesFromFile(cFile &file, int count)
{
    file.Read(nextIndex, count * sizeof(unsigned short), 1);
    nextIndex += count;
}

// cPrimitiveBuffer::SetRectangleStripIndices(int,int)  (OG 0x004bdf80, 0x9e bytes; PS2 0x002f6da0)
// Fills the index stream with a strip covering a width x height grid of rectangles: each row writes
// `width` vertex pairs, then a degenerate join, then `width` more pairs walking back, then another join.
void cPrimitiveBuffer::SetRectangleStripIndices(int width, int height)
{
    int rowCount = height - 1;
    int needed = (2 * width + 1) * rowCount;
    int used = nextIndex - indexBase;
    int top = 0;
    int bot = width;
    if (used < needed) {
        nextIndex = indexBase + needed;
    }

    unsigned short *p = indexBase;
    int rows = rowCount >> 1;
    if (rows > 0) {
        int n = rows;
        do {
            if (width > 0) {
                int m = width;
                do {
                    *p++ = (unsigned short)top++;
                    *p++ = (unsigned short)bot++;
                } while (--m);
            }
            p[0] = p[-1];
            p++;

            int lo = bot - 1;
            top = width + lo;
            if (width > 0) {
                bot = width;
                do {
                    *p++ = (unsigned short)lo--;
                    *p++ = (unsigned short)top--;
                } while (--bot);
            }
            p[0] = p[-1];
            p++;
            top++;
            bot = width + top;
        } while (--n);
    }
}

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
    m_detailLevel = 8;
    field_4d4 = 8;
    field_4d8 = 3;

    // Material array: the material ctor initializes its props, name and animator;
    // InitialiseGeneric clears the remaining state in each 0x5c-byte record.
    cMaterial *mat = (cMaterial *)operator new(sizeof(cMaterial) * 0x7d);
    cMaterial *matBase;
    if (mat) {
        cMaterial *p = mat;
        int n = 0x7d;
        do {
            new (p) cMaterial;
            p->inUse = 0;
            p->refcount = 0;
            ++p;
        } while (--n);
        matBase = mat;
    } else {
        matBase = 0;
    }
    materials = matBase;

    // Pass array: 0x340 elements of 8 bytes, all zeroed.
    sTextureBind *pass = (sTextureBind *)operator new(sizeof(sTextureBind) * 0x340);
    sTextureBind *passBase;
    if (pass) {
        sTextureBind *p = pass;
        int n = 0x340;
        do {
            p->tex = 0;
            p->refcount = 0;
            ++p;
        } while (--n);
        passBase = pass;
    } else {
        passBase = 0;
    }
    binds = passBase;

    // Animated texture table: construct each record through its real class constructor.
    multiFrameTextures = new cMultiFrameTexture[0x20];

    // Animator lists through the tagged engine heap.
    releaseList = (sTextureBind **)cMemorySystem::GetMemorySys()->GetMemoryHigh(0x80,  (char *)"Animated textures");
    resourceList = (cMaterial **)cMemorySystem::GetMemorySys()->GetMemoryHigh(0x80, (char *)"Animated materials");
    animators = (sMatAnimEntry *)cMemorySystem::GetMemorySys()->GetMemoryHigh(0x180, (char *)"Material animators");
    animatorCount = 0;
    resourceCount = 0;
    releaseCount = 0;
    bindCount = 0;

    // Three embedded render-group caches. c1 is kept live (reused for its &cache store);
    // c2/c3 are computed inline at both the call and the store so the this-lea schedules
    // into the arg-push sequence exactly as the OG does.
    cRenderCache *c1 = &sortedRenderCache;
    c1->Initialise(0x800, 3000, 2, 0);
    groupedRenderCache.Initialise(0x321, 0x200, 0, 1);
    shadowRenderCache.Initialise(2, 0x100, 0, 0);
    device = (sRenderContext *)c1;
    groupedCache = &groupedRenderCache;
    shadowCache = &shadowRenderCache;

    delayedFlag = 0;
    field_4dc = 0;
    cTexture **clear = m_textureHash;
    int count = 0x100;
    do {
        *clear = 0;
        ++clear;
    } while (--count);

    // cSimpleList header + its element storage.
    cSimpleList *lst = (cSimpleList *)operator new(sizeof(cSimpleList));
    if (lst) {
        lst->data = 0;
        lst->stride = 4;
        lst->count = 0;
        lst->capacity = 0;
    }
    terrainShadowList = lst;
    lst->capacity = 0x10;
    cMemorySystem *ms = cMemorySystem::GetMemorySys();
    lst->data = (char *)ms->GetMemoryHigh(lst->stride * lst->capacity, (char *)"Elements in a cSimpleList");

    m_shadowRefCount = 0;
    m_shadowGroup = 0;
    return Initialise();
}


// cMaterial::cMaterial()  (OG FUN_004be320, PS2 cMaterial::cMaterial() @0x2f7480, 14 bytes).
// Zero the blend mode, animator callback and first name byte; InitialiseGeneric
// clears inUse and refcount after constructing each array element.
cMaterial::cMaterial()
{
    props.m_blendMode = 0;
    animator = 0;
    name[0] = 0;
}

// Base subobject initializer used by cMultiFrameTexture's array constructor (PC 0x004be2f0).
// The high two flag bits survive construction; the in-use, delayed-load, kind and hash bits reset.
cBaseTexture::cBaseTexture(unsigned char bits)
{
    unsigned short flags = flags6;
    flags6 = (unsigned short)(((bits & 0xf) << 2) | (flags & 0xc000));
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

// cRenderer::AddTerrainToShadowList(cTerrain2*)  (OG 0x004be5b0) — append to the projected-shadow
// terrain growable-array. Twin of PS2 @SLES 0x2f7620.
// The slot pointer is formed before the count bump, the same append idiom as cForceObjects' contact records
// (src/force/ForceObjects.cpp, byte-identical); that gives the OG's imul/add before the inc. Writing count first
// (the PS2 decompile's order; GCC is free to reorder it) was the old 26% 'instruction-selection floor'.
// Lever evidence: PC idiom precedent only, the PS2 twin cannot show it [unevidenced in PS2].
void cRenderer::AddTerrainToShadowList(void *terrain)
{
    cSimpleList *l = terrainShadowList;
    void **slot = (void **)(l->data + l->stride * l->count);
    l->count++;
    *slot = terrain;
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
    cSimpleList *l = terrainShadowList;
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

// cRenderer::InitialiseProjectedShadows()  (OG 0x004be650, 0x206 bytes; PS2 InitialiseProjectedShadows__9cRendererFv
// 0x002f7740, Renderer.cpp) -- the counterpart of ShutdownProjectedShadows below. Refcounted: only the first
// caller builds the shared shadow resources (a blend-mode-6 material, the shadow texture and one render group
// with a 0x400-vertex / 0x1686-index buffer pair), every caller bumps the count.
// Statement shape is the PS2 twin's: the material record is constructed before the test (its three inline-ctor
// stores lead the PC body), the group is filled through the renderer's own virtuals, then the blend block is
// cleared and given the one texture stage, and the group is finalised. Same header inlines as
// cShootingStars::InitialiseObject 0x00479100 (cMaterialProps / cRenderGroup / cTextureBlends).
void cRenderer::InitialiseProjectedShadows()
{
    cMaterialProps props;
    if (m_shadowRefCount == 0) {
        props.props.m_colour0 = sColour(0, 0, 0, 0);
        props.props.m_colour10 = sColour(0, 0, 0, 0);
        props.props.m_colour20 = sColour(0, 0, 0, 0);
        props.props.m_lightColour = sColour(0, 0, 0, 0);
        props.props.m_unknown40 = 0;
        props.props.m_unknown44 = 0.5f;
        props.props.m_blendMode = 6;
        m_shadowMaterial = LoadMaterial(&props, 0);
        m_shadowTexture = LoadTexture("game data\\common\\effects\\shadow\\shadow.tga", 0, -1, 1, 1);
        m_shadowGroup = new cRenderGroup;
        m_shadowGroup->fc = CreateVertexBuffer(0xd, 0x400, 1, 1);
        m_shadowGroup->f10 = CreatePrimitiveBuffer(PRIMITIVE_TYPE_0, 0x1686);
        m_shadowGroup->m_flag6 = 1;
        m_shadowGroup->SetMaterial(m_shadowMaterial);
        m_shadowGroup->m_textureBlends.Clear();
        m_shadowGroup->m_textureBlends.AddBlend(0, m_shadowTexture, 0, 0);
        FinaliseRenderGroup(*m_shadowGroup);
    }
    m_shadowRefCount++;
}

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

void InitConst67a3cc() { g_twopi67a3cc = g_pi536380 + g_pi536380; }

// 0x004bd5f0; MAP Initialise__12cRenderCacheFiiii, inlined into PAL
// InitialiseGeneric. Existing ASM zeroing fixture remains unaccepted.
void cRenderCache::Initialise(int a, int b, int c, int d)
{
    capacity = b;                                 // +0x18
    tableSize = a;                                     // +0x1c
    field14 = c;                                       // +0x14
    field10 = d;                                       // +0x10
    pool = new cRenderLink[b];                     // +0x0c : b records of 16 bytes

    // Split GetMemorySys() into a local so the size arg is evaluated AFTER the call (re-reads
    // tableSize from the field), matching the OG's call-object-then-args order.
    cMemorySystem *ms1 = cMemorySystem::GetMemorySys();
    orderTable  = (cRenderLink **)ms1->GetMemoryHigh(tableSize * 4 + 4, (char *)"Render group cache order table");
    cMemorySystem *ms2 = cMemorySystem::GetMemorySys();
    lookupTable = (cRenderLink **)ms2->GetMemoryHigh(tableSize * 4 + 4, (char *)"Render group cache lookup table");

    // Zero the order table (inline __asm memset, DIRECT eax=0 variant; forces the EBP frame).
    int   sz1 = tableSize * 4 + 4;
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
    int   sz2 = tableSize * 4 + 4;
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

    count = 1;                                   // +0x20
    Clear();
}

// 0x004bd6d0; LR2.MAP names Shutdown__12cRenderCacheFv in Renderer.cpp.
// Release the two tagged heap tables, then the link pool.
void cRenderCache::Shutdown()
{
    cMemorySystem *ms = cMemorySystem::GetMemorySys();
    ms->FreeMemory(lookupTable);
    cMemorySystem *ms2 = cMemorySystem::GetMemorySys();
    ms2->FreeMemory(orderTable);
    ::operator delete(pool);
}

// 0x004bd710; PAL 0x2f6120. Existing ASM fixture remains FLOOR-NEEDS-ASM.
// Ordinary memset and both PAL pointer/index loops were measured; none reproduces
// the guarded PC stos block. No byte-DONE claim is made for this body.
void cRenderCache::Clear()
{
    if (count > 0) {
        int byteCount = tableSize << 2;   // top 2 flag bits shift out -> low 30 bits * 4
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
        count = 0;
        groupCount = 0;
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
                    int hasVolume = object->m_model->HasShadowVolume();
                    if (hasVolume == 0)
                        gpRenderer->RenderShadowTexture(*object);
                    item = item->next;
                } while (item != 0);
                ++head;
                item = *head;
            }
            gpRenderer->SetRenderPipeline((eRenderPipeline)3);
            for (head = orderTable; *head != 0; ++head) {
                cRenderLink *item = *head;
                do {
                    cRenderObject *object = (cRenderObject *)item->object;
                    cModel *model = object->m_model;
                    int hasVolume = model->HasShadowVolume();
                    if (hasVolume == 1)
                        model->BuildShadowVolume(*object);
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

#include "Camera.h"       // gCurrentCamera
#include "FloatToInt.h"

// PC 0x004bdf00, PAL 0x002f6c90.
int cRenderer::GetZOrder(const Vector *pos)
{
    return GetZOrder(gCurrentCamera->GetZOrder(pos));
}

// PC 0x004bdf30, PAL 0x002f6cd0. Near depths get most of the 0..8192 sort keys.
int cRenderer::GetZOrder(float depth)
{
    if (*(unsigned int *)&depth & 0x80000000)   // behind the camera: the sign bit
        return 0;
    float t = 8192.0f - depth;
    t = t * t;
    return FloatToInt(8192.0f - t * t * (1.0f / (8192.0f * 8192.0f * 8192.0f)));
}

// PC 0x004bec30, PAL 0x002f7f00. The two low detail levels use the smallest mips everywhere, the
// highest ones the full textures.
void cRenderer::SetOptions(int detailLevel, int option4d4, int option4d8)
{
    m_detailLevel = detailLevel;
    field_4d4 = option4d4;
    field_4d8 = option4d8;
    cRenderObject::ChangeDetailLevel(detailLevel);
    int level = m_detailLevel;
    if (level <= 2) {
        cModel::MipScreenSize = 2147483648.0f;
        cModel::NoMipping = 1;
    } else {
        cModel::MipScreenSize = 0.2f;
        if (level > 8)
            cModel::MipScreenSize = 0.0f;
        cModel::NoMipping = 0;
    }
    SetVideoRAMScheme(GetVideoRAMScheme());
}
