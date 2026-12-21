// Overlay.cpp — cTextString (on-screen text-string widget). PS2 twin: Overlay.cpp / cTextString (LR2.MAP).
// PC cluster 0x4b3920-0x4b3fd0, anchored BEHAVIORALLY: FUN_004b3980 = cTextString::SetText(ushort*,int,float)
// (inline wchar string @+4, dirty flags @+0x204, font* @+0x208, colour @+0x20c/alpha @+0x20f, style flags
// @+0x228, scale @+0x230, special-char count @+0x244). This method fingerprint (SetText/SetColour/SetAlpha/
// SetFont/GetScale/GetStringHeight/GetNumChars) matches cTextString's LR2.MAP inventory. Names derived from
// LR2.MAP + behavior; class anchor is behavioral (no PC string), so [MEDIUM] on the class, HIGH per-method.

#include "Fonts.h"   // cFont -- CANONICAL (oracle name, Fonts.cpp). Was duplicated here as a local
#include "MathsConstants.h"
                    // `struct cFont { char pad[0x24]; }`; only +0x18/+0x20 are read, and always by raw
                    // offset, so including the real declaration is codegen-neutral.
#include <string.h>
#include "Overlay.h"   // cTextString + sPoint (via Point.h) + cBGRA spine defs (attested; owner defs are below)
#include "Renderer.h"    // gpRenderer @0x00549dfc (oracle-attested singleton; Render uses its vtable)
#include "SpecialChars.h"// cSpecialCharManager::SetSpecialCharOverlayInfo 0x004c4fc0 (declared, DONE)
#include "PoolConstants.h"
#include "Camera.h"       // gCurrentCamera @0x00679ef0 (RenderOverlay reads its camera type / m_affectsWorld)
#include "TextureBlends.h"// cTextureBlends (RenderOverlay builds one on the stack)
extern "C" double sin(double);
#pragma intrinsic(sin)   // /Oi: a bare `fsin` with no CRT call -- the OG body has zero libc calls

// cOverlay — sibling sprite widget in Overlay.cpp. Fields: clip min @+0x14/+0x18, clip max @+0x1c/+0x20,
// colour @+0x2c (alpha @+0x2f), texture page @+0x30, angle @+0x44, layer @+0x54. Correlated by PS2 order
// (SetTexturePage < SetColour < SetAlpha < SetAngle < SetLayer) + behavior.
// (cTextureUV moved to include/Overlay.h 2026-11-30 -- cOverlay embeds two.)

// cOverlay is the spine definition in Overlay.h (included above); its method bodies are below.

// cOverlayManager singleton (object at 0x655228); its UpdateOverlayLists re-buckets an overlay by layer.
// cOverlayManager is the spine definition in Overlay.h (included above); its method bodies are below.

cOverlayManager gOverlayManager(&sInitCObject(11, String24("Global Overlay Manager"), String24("")));   // 0x00655228

// cOverlayManager::GetObjectSize()  (OG 0x004b3320, 6B) — sizeof cOverlayManager (vtable slot; the class
// embeds the 128-slot overlay banks, hence the large size). PS2 twin cOverlayManager::GetObjectSize
// @0x22fc00. `mov eax,imm; ret` is opt/backend-invariant.
int cOverlayManager::GetObjectSize() { return 0x24950; }



extern "C" double fabs(double);
#pragma intrinsic(fabs)

// vtable-view for cTextString's slot-0 virtual, which recomputes the cached string width (@+0x250).
// Slot 1 (+0x4) added 2026-08-13 for cOverlayManager::UpdateObject, which ticks every live text string.
// EXTENDING this view is byte-neutral for the existing users: appending a second virtual leaves slot 0 at
// offset 0, so every RecalcWidth() call site emits exactly as before (re-gated to confirm).
// (retired 15.12.2026: cTextString now declares its real virtuals CalcStringWidth/Update/Render)

// The raw-offset macros F/FB/FF (cTextString), O/OB/OF (cOverlay) and M (cOverlayManager) were REMOVED
// 2026-11-30: every field they addressed is now a named member in include/Overlay.h.

// ---- cOverlay (sprite widget) ----

void cOverlay::SetVisibility(int v)                                        // FUN_004b2e20
{
    if (v == 1) { state |= 2; return; }
    state &= ~2;
}
// cOverlay::Free() — OG FUN_004b2e00. Mark unused (flags@+0=0) + unregister from the manager (layer -1).
// cOverlay::CopyProps(const sOverlayProps&)  (OG 0x004b2de0, 0x1d bytes, `ret 4` at 0x004b2dfa then THREE
// `90`, with Free starting at 0x004b2e00) -- seat a caller's draw props into the overlay's own props block
// at +0x04 and mark the overlay ACTIVE by setting the state word @+0 to 3.
//
// **THE COPY IS A STRUCT ASSIGNMENT OF sOverlayProps, NOT A memcpy CALL: `rep movsd` with the LITERAL
// count 0x15 and no call (33b/34s).** 0x15 dwords = 0x54 bytes, which is exactly sizeof(sOverlayProps)
// as Overlay.h models it -- float f[20] (0x50) plus the `layer` int at +0x50. That size agreement is what
// confirms the props block really does start at +0x04.
//
// The state store comes AFTER the copy (the OG puts it between `pop edi` and `pop esi`), so keep it last.
void cOverlay::CopyProps(const sOverlayProps &props)
{
    this->props = props;
    state = 3;
}

void cOverlay::Free()
{
    state = 0;
    gOverlayManager.UpdateOverlayLists(this, props.layer, -1);
}

// cOverlay::SetPosition(const sPoint&) — OG FUN_004b2e40. Move to p, preserving size; flag@+0x4c bit0
// => centre on p, else top-left anchored. Shape from the OG frame: `size` is a whole sPoint copied from
// farCorner by two dword moves and then reduced in place, and `half` is a second whole copy of it (the
// 0x10-byte frame holds both). The 0.5f is a literal (PS2 twin multiplies by an inline 0.5); spelled as the
// extern g_half52f408 VC6 swaps the fld/fmul operands.
void cOverlay::SetPosition(const sPoint &p)
{
    sPoint size = props.corner[1];
    size.x -= props.corner[0].x;
    size.y -= props.corner[0].y;
    props.corner[0] = p;
    props.corner[1] = p;
    if ((unsigned char)props.flags & 1) {
        sPoint half = size;
        half.x *= 0.5f;
        half.y *= 0.5f;
        props.corner[0].x -= half.x;
        props.corner[0].y -= half.y;
        props.corner[1].x += half.x;
        props.corner[1].y += half.y;
        return;
    }
    props.corner[1].x += size.x;
    props.corner[1].y += size.y;
}

void cOverlay::MovePosition(const sPoint &d)                              // FUN_004b2f00
{
    props.corner[0] += d;
    props.corner[1] += d;
}
// cOverlay::SetSize(const sPoint&) — OG FUN_004b2f30. Resize each axis whose requested extent is >= 0:
// top-left anchored (flag@+0x4c bit0 clear) just moves the far edge; centred (bit0 set) grows both edges
// by half the delta. g_half52f408 = _DAT_0052f408 (0.5).
void cOverlay::SetSize(const sPoint &s)
{
    if (s.x >= 0.0f) {
        float d;
        if ((unsigned char)props.flags & 1) {
            d = (s.x - (props.corner[1].x - props.corner[0].x)) * g_half52f408;
            props.corner[0].x = props.corner[0].x - d;
            d = d + props.corner[1].x;
        } else {
            d = props.corner[0].x + s.x;
        }
        props.corner[1].x = d;
    }
    if (s.y >= 0.0f) {
        float d;
        if ((unsigned char)props.flags & 1) {
            d = (s.y - (props.corner[1].y - props.corner[0].y)) * g_half52f408;
            props.corner[0].y = props.corner[0].y - d;
            d = d + props.corner[1].y;
        } else {
            d = props.corner[0].y + s.y;
        }
        props.corner[1].y = d;
    }
}

// Byte-identical on sp5 since the cOverlay members replaced the raw-offset macros (re-measured 2026-12-06).
void cOverlay::GetSize(sPoint &out) const                                 // FUN_004b2fb0
{
    out.x = props.corner[1].x - props.corner[0].x;
    out.y = props.corner[1].y - props.corner[0].y;
}
void cOverlay::GetOverlayBounds(sPoint &mn, sPoint &mx) const             // FUN_004b2fd0
{
    mn = props.corner[0];
    mx = props.corner[1];
}
void cOverlay::SetTexture(const cTextureUV &a, const cTextureUV &b, int page) // FUN_004b3000
{
    if (page != -1) props.texture.m_handle = page;
    props.texture.m_uv[0] = a;
    props.texture.m_uv[1] = b;
}
void cOverlay::SetTexturePage(int page)  { props.texture.m_handle = page; }               // FUN_004b3030
void cOverlay::SetColour(const cBGRA &c) { props.colour = c; }                   // FUN_004b3040
void cOverlay::SetAlpha(unsigned char a) { props.colour.a = a; }                 // FUN_004b3050
void cOverlay::SetAngle(float angle)     { props.angle = angle; }          // FUN_004b3060
void cOverlay::SetLayer(int layer)       { gOverlayManager.UpdateOverlayLists(this, props.layer, layer); props.layer = layer; } // FUN_004b3070
void cOverlay::SetClipWindow(const sPoint &mn, const sPoint &mx)           // FUN_004b3090
{
    props.clip[0] = mn;
    props.clip[1] = mx;
}

// cOverlayManager::cOverlayManager(sInitCObject*)  (OG 0x004b30c0, 0x25b; PS2 0x0022db40). The 300 overlays and
// 200 text strings run their inline ctors; then each pool is threaded into its free list (node i holds item i
// and points at node i+1, the last node ends the list) and the 16 layer heads start empty.
cOverlayManager::cOverlayManager(sInitCObject *init)
    : cObject(9, init, 0), numLayersOnTop(0), field_24944(1), locMgr(0), specialMgr(0)
{
    int i;
    sOverlayNode *node = overlayNodes;
    for (i = 0; i < 300; i++) {
        node->item = &overlayBank[i];
        node->next = node + 1;
        node++;
    }
    overlayNodes[299].next = 0;
    overlayFree = overlayNodes;
    for (i = 0; i < 16; i++)
        overlayLayers[i] = 0;

    sTextStringNode *tnode = textNodes;
    for (i = 0; i < 200; i++) {
        tnode->item = &textBank[i];
        tnode->next = tnode + 1;
        tnode++;
    }
    textNodes[199].next = 0;
    textFree = textNodes;
    for (i = 0; i < 16; i++)
        textLayers[i] = 0;
}

// ---- cOverlayManager small accessors (PS2-confirmed by exact mangled symbols; same field offsets on both
// platforms) ----

// cOverlayManager::SetNumLayersOnTop(int) — OG FUN_004b3530. Store the "layers rendered on top" count @+0x24940.
void cOverlayManager::SetNumLayersOnTop(int n) { numLayersOnTop = n; }

// cOverlayManager::RegisterLocalisationManager(cLocalisationStringsManager*) — OG FUN_004b3880. Store the
// localisation-strings manager pointer @+0x24948.
void cOverlayManager::RegisterLocalisationManager(cLocalisationStringsManager *m) { locMgr = m; }

// cOverlayManager::UnregisterLocalisationManager(cLocalisationStringsManager*) — OG FUN_004b3890. Clear the
// localisation-strings manager pointer @+0x24948 only if it currently equals m.
void cOverlayManager::UnregisterLocalisationManager(cLocalisationStringsManager *m)
{
    if (locMgr == m)
        locMgr = 0;
}

// cOverlayManager::RenderOverlay(int)  (OG 0x004b3540, 0x33b bytes; PS2 0x0022e2d0)
// Draws the layer lists: onTop == 0 renders the layers below the top numLayersOnTop, onTop != 0 only those
// top layers (nothing when there are none). Overlays and text strings are drawn only for the current
// camera's type (type 3 = whenever the camera affects the world), only when visible; overlays are culled
// against their clip window, and a flags4c == 2 overlay is tiled across its rect in tileSize steps.
// Each list walk is capped (300 overlays / 200 text strings per layer). Pipeline 9..10 brackets the pass
// with the Z buffer off. eRenderPipeline has no enumerators for 9/10 yet (RenderEnums.h TODO).
void cOverlayManager::RenderOverlay(int onTop)
{
    int last = 15 - numLayersOnTop;
    int first = 0;
    if (onTop) {
        if (numLayersOnTop == 0)
            return;
        first = 16 - numLayersOnTop;
        last = 15;
    }
    int camType = gCurrentCamera->_unk1c8;
    if (camType == -1)
        return;
    cTextureBlends blends;
    blends.Clear();
    blends.AddBlend(0, 0, 0, 0);
    gpRenderer->SetRenderPipeline((eRenderPipeline)9);
    gpRenderer->SetZBuffer(0);
    for (int layer = first; layer <= last; layer++) {
        sOverlayNode *node = overlayLayers[layer];
        int i;
        for (i = 0; i < 300; i++) {
            if (node == 0)
                break;
            cOverlay *ov = node->item;
            if (ov->props.cameraType == 3) {
                if (!gCurrentCamera->m_affectsWorld)
                    goto nextOverlay;
            } else if (ov->props.cameraType != camType) {
                goto nextOverlay;
            }
            if (!(ov->state & 2))
                goto nextOverlay;
            if (ov->props.corner[1].x < ov->props.clip[0].x || ov->props.corner[1].y < ov->props.clip[0].y ||
                ov->props.corner[0].x > ov->props.clip[1].x || ov->props.corner[0].y > ov->props.clip[1].y)
                goto nextOverlay;
            blends.m_blends[0].m_state.m_texture = (short)ov->props.texture.m_handle;
            if (ov->props.flags != 2) {
                gpRenderer->RenderOverlay(ov->props, blends);
            } else {
                sOverlayProps props = ov->props;
                float endX = props.corner[1].x - props.tileSize.x * 0.5f;
                float endY = props.corner[1].y - props.tileSize.y * 0.5f;
                for (float x = ov->props.corner[0].x; x < endX; x += props.tileSize.x) {
                    for (float y = ov->props.corner[0].y; y < endY; y += props.tileSize.y) {
                        props.corner[0].x = x;
                        props.corner[0].y = y;
                        props.corner[1] = sPoint(x + props.tileSize.x, y + props.tileSize.y);
                        gpRenderer->RenderOverlay(props, blends);
                    }
                }
            }
        nextOverlay:
            node = node->next;
        }
        sTextStringNode *tnode = textLayers[layer];
        for (i = 0; i < 200; i++) {
            if (tnode == 0)
                break;
            cTextString *ts = tnode->item;
            if (ts->props.scalingEnabled == 3) {
                if (!gCurrentCamera->m_affectsWorld)
                    goto nextText;
            } else if (ts->props.scalingEnabled != camType) {
                goto nextText;
            }
            if ((ts->stateFlags & 2) && ts->text[0] != 0)
                ts->Render(blends);
        nextText:
            tnode = tnode->next;
        }
    }
    gpRenderer->SetRenderPipeline((eRenderPipeline)10);
    gpRenderer->SetZBuffer(1);
}

// cOverlayManager::RegisterSpecialCharManager(cSpecialCharManager*) — OG FUN_004b38b0. Store the special-char
// manager pointer @+0x2494c.
void cOverlayManager::RegisterSpecialCharManager(cSpecialCharManager *m) { specialMgr = m; }

// cTextString::SetVisibility(int) — OG FUN_004b3950. Visibility = bit 2 of the flags @+0x204.
void cTextString::SetVisibility(int v)
{
    if (v == 1) { stateFlags |= 2; return; }
    stateFlags &= ~2;
}

// A shared widechar scratch buffer the string-conversion overloads assemble into (0x00654e20).

// The global localized-string table cTextString::SetText(int) resolves ids through.
#include "Localisation.h"   // cLocalisationStringsManager::GetString (0x004b78c0); the table is this
                            // manager's own locMgr (+0x24948 = 0x00679b70)

// cTextString::SetText(unsigned short*,int,float)  (OG 0x004b3980, 0x18d bytes; PS2 0x0022e9a0)
// Copies the widechar text into the inline buffer: special-char strings recognised by the overlay manager's
// cSpecialCharManager are either expanded by it in place (IsCharASpecialCharString advances the output) or
// collapsed to one icon code 0xD903+index whose buffer position is recorded in specialIdx[]; line feeds are
// dropped. Resets the typewriter state, optionally starts the string empty (style bit 4) and turns the
// wobble period into an angular rate (bit 5), then re-anchors the position for the OLD alignment bits.
// `p` is a copy of the argument declared before `out`: MSVC then keeps p in EDI and gives the dead arg-1
// home to the address-taken `out` (OG [esp+20h]); with out declared first the frame grows by a slot.
void cTextString::SetText(unsigned short *s, int flags, float f)
{
    unsigned short *p = s;
    unsigned short *out = text;
    int done = 0;
    int oldStyle = props.styleFlags;
    props.styleFlags = flags;
    props.charPeriod = f;
    animTime = 0.0f;
    charCursor = 0;
    specialCount = 0;
    stateFlags |= 2;
    if (props.styleFlags & 0x10) {
        *out = 0;
        out++;
    }
    if ((props.styleFlags & 0x20) && f != 0.0f)
        props.charPeriod = g_pi535c94 * 2.0f / f;
    cSpecialCharManager *mgr = gOverlayManager.specialMgr;
    do {
        int len = 1;
        if (mgr == 0 || !mgr->IsCharASpecialCharString(p, len, out)) {
            int idx = -1;
            if (mgr != 0)
                idx = mgr->GetSpecialCharIconIndex(p, len);
            if (idx > -1) {
                specialIdx[specialCount++] = out - text;
                *out = idx + 0xD903;
                out++;
            } else if (*p != 0x0A) {
                *out = *p;
                out++;
            }
        }
        if (*p == 0)
            done = 1;
        p += len;
    } while (!done);
    sPoint pos = props.position;
    if (oldStyle & 1)
        pos.x += cachedWidth * 0.5f;
    else if (oldStyle & 2)
        pos.x += cachedWidth;
    SetPosition(pos, flags);
}

// cTextString::SetText(int,int,float) — OG FUN_004b3b10; PS2 cTextString::SetText @0x22ebd0. Resolve a string
// id to widechar text via the global string table, then set it; id -1 sets an empty string.
void cTextString::SetText(int id, int flags, float f)
{
    if (id == -1) {
        unsigned short empty = 0;
        SetText(&empty, flags, f);
    } else {
        cLocalisationStringsManager *loc = gOverlayManager.locMgr;
        unsigned short *str;
        if (loc->GetString(id, str))
            SetText(str, flags, f);
    }
}

// A second shared widechar scratch buffer the CatText overloads assemble into (0x00654c20).

// The special-char manager whose icon codes CatText substitutes is this manager's own specialMgr
// (+0x2494c = 0x00679b74, set by RegisterSpecialCharManager(cSpecialCharManager*)).

// TODO-1: the third shared widechar staging buffer, 0x00655020 -- the widechar CatText assembles the
// concatenated result here. LR2.MAP exports no data symbol for it, so the name below is REPO-LOCAL
// (address-derived), NOT an oracle name. Its size is not derivable from any observed body: TODO.

// cTextString::CatText(unsigned short*,int) -- OG 0x004b3bb0, size 0x10a (87 instructions); PS2 twin
// 0x0022EC80 (LR2.MAP:14334, compiland Overlay.cpp). Re-expands the special-char tokens ALREADY present in
// the widget's own string (this+0x04 -- NOT the text argument) into the staging buffer: the byte array
// @+0x23c (count @+0x244) lists the string positions that are special, and each of those is replaced by the
// wide-char icon code the manager returns for index (char - 0xD903). Then an optional space (written only
// when arg2 != 0) and text are appended, and the buffer is committed through SetText.
//
// CODEGEN NOTE -- the statement ORDER below is load-bearing, not style. The OG assigns
// EDI=this, EBX=p, ESI=out, EBP=limit, EDX=k, and parks i in the REUSED arg-1 home with the wide-text
// cursor relocated to [esp+0x10]; MSVC 6 only reproduces that (and its instruction schedule) for exactly
// this order: p, out, t, k, i, limit-test, mgr, w. Measured across permutations of the same statements:
// 100.0 here, 98.9 with p/out moved later, 95.4/93.1/90.8 when k precedes t, 82-88 when i precedes p/out,
// 69.8 with no t copy at all (t is what forces MSVC to relocate arg-1's home, which frees it for i).
// Two further levers, each worth real instructions: the count test is written != 0 and MSVC folds it into
// cmp eax,edx only once k is live in EDX there; and the SetText scale arg uses a typed float view -- a
// char*+offset float lvalue costs fld/fstp, the typed lvalue costs a plain mov ecx,[edi+234h] as the OG has.
void cTextString::CatText(unsigned short *text, int flags)
{
    unsigned short *p = this->text;
    unsigned short *out = g_scratchW655020;
    unsigned short *t = text;
    int k = 0;
    int i = 0;
    int limit = -1;
    if (specialCount != 0)
        limit = (int)specialIdx[0];
    cSpecialCharManager *mgr = gOverlayManager.specialMgr;
    unsigned short w = *p;
    while (w != 0) {
        if (i == limit) {
            if (++k < specialCount)
                limit = (int)specialIdx[k];
            else
                limit = -1;
            unsigned short *rep = mgr->GetSpecialCharIconCode((w & 0xffff) - 0xd903);
            while (*rep != 0) {
                *out = *rep;
                out++;
                rep++;
            }
        } else {
            *out++ = w;
        }
        p++;
        i++;
        w = *p;
    }
    if (flags != 0) {
        *out = 0x20;
        out++;
    }
    do {
        *out = *t;
        out++;
    } while (*t++ != 0);
    SetText(g_scratchW655020, props.styleFlags, props.charPeriod);
}

// cTextString::CatText(unsigned char*,int) — OG FUN_004b3d00; PS2 0x22ee50. Widen ASCII into the CatText
// scratch, then append via the widechar CatText.
void cTextString::CatText(unsigned char *s, int flags)
{
    unsigned short *w = gCatScratchW;
    do {
        *w = *s;
        w++;
    } while (*s++ != 0);
    CatText(gCatScratchW, flags);
}

// cTextString::CatText(int,int) — OG FUN_004b3cc0; PS2 0x22edf0. Resolve a string id and append it; ignore -1.
// The string manager goes into a named local first (the OG loads it before forming &str): the same habit makes
// cScrollingTextString::SetText 0x4639d0 (BuilderCommon.cpp) byte-identical too -- journal overlay-loc-local-lever.
void cTextString::CatText(int id, int flags)
{
    unsigned short *str;
    if (id != -1) {
        cLocalisationStringsManager *loc = gOverlayManager.locMgr;
        if (loc->GetString(id, str))
            CatText(str, flags);
    }
}

// cTextString::SetText(unsigned char*,int,float) — OG FUN_004b3b70; PS2 cTextString::SetText @0x22ec50. Widen
// the ASCII string (including its terminator) into the shared scratch, then hand it to the widechar SetText.
void cTextString::SetText(unsigned char *s, int flags, float f)
{
    unsigned short *w = gTextScratchW;
    do {
        *w = *s;
        w++;
    } while (*s++ != 0);
    SetText(gTextScratchW, flags, f);
}

// cTextString::SetPosition(const sPoint&, int) — OG FUN_004b3d40. Store the anchor position @+0x210, set
// the alignment (low 2 bits of the style flags @+0x228) unless align==-1, then recompute the cached width
// (slot-0 virtual) and shift the anchor: centred (bit0) left by half the width, right-aligned (bit1) by
// the full width.
void cTextString::SetPosition(const sPoint &pos, int align)
{
    props.position.x = pos.x;
    props.position.y = pos.y;
    if (align != -1)
        props.styleFlags = (props.styleFlags & ~3) | align;
    // The half is the LITERAL 0.5f (PS2 twin: `* 0.5` inline). Spelled as the extern g_half52f408 it was an
    // ~85% "FP-stack floor": VC6 orders x87 operands differently for a named global than for a __real
    // constant. The literal pools to the same 0x0052f408 (reloc-addend verified).
    float w = CalcStringWidth();
    cachedWidth = w;
    int flags = props.styleFlags;
    if (flags & 1)
        props.position.x -= w * 0.5f;
    else if (flags & 2)
        props.position.x = props.position.x - w;
}

// cTextString::MovePosition(const sPoint&) — OG FUN_004b3dc0. Add a delta to the position @+0x210/+0x214.
void cTextString::MovePosition(const sPoint &d)
{
    props.position += d;
}

// cTextString::Free() — OG FUN_004b3920. Clear the flags@+0x204 and truncate the inline string (@+4 = 0), then
// unregister from the overlay manager (layer -1). Mirrors cOverlay::Free.
void cTextString::Free()
{
    stateFlags = 0;
    text[0] = 0;
    gOverlayManager.UpdateTextStringLists(this, props.layer, -1);
}

// cTextString::SetClipWindow(const sPoint&, const sPoint&) — OG FUN_004b3ee0. Copy the clip min/max points
// to +0x218 / +0x220.
void cTextString::SetClipWindow(const sPoint &mn, const sPoint &mx)
{
    props.clip[0] = mn;
    props.clip[1] = mx;
}

// cTextString::SetLayer(int) — OG FUN_004b3e10. Re-bucket the text-string in the overlay manager (old→new layer),
// then store the new layer @+0x22c. Same shape as cOverlay::SetLayer, same gOverlayManager singleton.
void cTextString::SetLayer(int layer)
{
    gOverlayManager.UpdateTextStringLists(this, props.layer, layer);
    props.layer = layer;
}

// cTextString::SetColour(const cBGRA&) — OG FUN_004b3df0. Copy the 4-byte colour to +0x20c.
void cTextString::SetColour(const cBGRA &c) { props.colour = c; }

// cTextString::SetAlpha(unsigned char) — OG FUN_004b3e00. Alpha = the 4th byte of the colour (+0x20f).
void cTextString::SetAlpha(unsigned char a) { props.colour.a = a; }

// cTextString::SetFont(cFont&) — OG FUN_004b3e40. Store the font pointer at +0x208.
void cTextString::SetFont(cFont &f) { props.font = &f; }

// cTextString::SetScale(float) — OG FUN_004b3e50. Store the scale @+0x230, then flag it as an explicit
// (non-default) scale (style bit 8 @+0x228) when it differs from the default by more than 0.01f,
// and finally recompute the cached string width via the slot-0 virtual.
void cTextString::SetScale(float scale)
{
    // Both constants are LITERALS, as on PS2 (`1.0 - scale`, and the epsilon 0x3f847ae140000000 = 0.01f
    // widened to double). The extern spellings (g_one52f2d0 / a double global at 0x0052f3c0) cost the
    // store schedule; the literals pool to the same retail slots.
    props.scale = scale;
    if (fabs(1.0f - scale) < 0.01f)
        props.styleFlags &= ~8;
    else
        props.styleFlags |= 8;
    cachedWidth = CalcStringWidth();
}

// cTextString::GetScale() const — OG FUN_004b3ea0. Style flag 8 => explicit scale @+0x230, else default.
float cTextString::GetScale() const
{
    if ((unsigned char)props.styleFlags & 8) return props.scale;
    return g_one52f2d0;
}

// cTextString::GetStringHeight() const — OG FUN_004b3ec0. font.charHeight * font.scaleY * scale.
float cTextString::GetStringHeight() const
{
    return GetScale() * (props.font->charHeight * props.font->scaleY);
}

// cTextString::GetNumChars() const — OG FUN_004b3f10. Length of the inline wchar string @+4 (cap 0x100).
// 100% byte-match (pack; golden blessed). Was a 55.6% REIMPL floor on base (jge+re-check loop rotation); CRACKED via
// (1) pack backend -> the OG's single `jl` back-edge (88.9%), and (2) declaring `int n=0` BEFORE `const short *p` so
// XOR EAX,EAX (n=0) emits before ADD ECX,4 (p=this+4), fixing the last transposed pointer-init insn (-> 100%).
int cTextString::GetNumChars() const
{
    int n = 0;
    const unsigned short *p = text;
    do {
        if (*p == 0)
            break;
        n++;
        p++;
    } while (n < 0x100);
    return n;
}

// cTextString::GetStringBounds(sPoint&, sPoint&) const — OG FUN_004b3f30. Empty string -> the inverted
// {1,1}..{0,0} sentinel; otherwise min = position (+0x210), max = position + (cached width +0x250,
// string height).
void cTextString::GetStringBounds(sPoint &mn, sPoint &mx) const
{
    if (text[0] == 0) {
        sPoint tmp;
        tmp.x = 1.0f;
        tmp.y = 1.0f;
        mn = tmp;
        tmp.x = 0.0f;
        tmp.y = 0.0f;
        mx = tmp;
        return;
    }
    mn = props.position;
    mx = props.position;
    mx.x = cachedWidth + mx.x;
    mx.y = GetStringHeight() + mx.y;
}

// cOverlayManager::UpdateObject(float)  (OG 0x004b3370, 0x34 bytes; PS2 0x0022df00, vtable slot 6) -- tick
// every ACTIVE entry in the 200-slot cTextString bank at +0x711c, dispatching each one's slot-1 virtual.
//
// SIZE CONFIRMED: `ret 4` at 0x004b33a1 ends at 0x004b33a3, 0x004b33a4..0x004b33af is `90` padding, next
// function 0x004b33b0 (GetOverlay) -- exactly 0x34.
//
// THE STRIDE IDENTIFIES THE ELEMENT TYPE, nothing had to be guessed: 0x254 is sizeof(cTextString), because
// GetStringHeight/GetStringBounds in this same file already reach a float at +0x250. The bank also lands
// exactly where the layout predicts -- straight after the overlay free-list head @+0x70d8 and the 16
// per-layer list heads @+0x70dc..+0x711b.
//
// THE COUNTER DIRECTION IS THE COMPILER'S, NOT THE SOURCE'S. The OG counts DOWN (`mov edi,0xc8` / `dec edi`
// / `jnz`), but the PS2 twin counts UP to 200 with a walking pointer. VC6 flips a constant-bound loop to a
// down-counter when the index is dead in the body, which it is here -- the pointer does the addressing. So
// the source keeps the honest up-count.
//
// The `dt` parameter is forwarded as a raw dword (`mov ebp,[esp+8]` once, then `push ebp` per iteration):
// a float parameter passed straight through to another float parameter needs no x87 at all.
int cOverlayManager::UpdateObject(float dt)
{
    cTextString *e = textBank;
    int i = 0;
    do {
        if ((unsigned int)e->stateFlags & 1)
            e->Update(dt);
        e++;
        i++;
    } while (i < 200);
    return 0;
}

// cOverlayManager::GetOverlay(const sOverlayProps&)  (OG 0x004b33b0, 0x35 bytes; PS2 0x0022df80) — pull the
// next free overlay from the pool slot (@this+0x70d8, null if exhausted), re-layer it (UpdateOverlayLists with the
// requested layer @props+0x50), copy the creation props into it and mark it active, and return it.
cOverlay *cOverlayManager::GetOverlay(const sOverlayProps &props)
{
    sOverlayNode *slot = overlayFree;
    if (slot == 0)
        return 0;
    UpdateOverlayLists(slot->item, -1, props.layer);
    cOverlay *overlay = slot->item;
    overlay->CopyProps(props);
    return overlay;
}

// cOverlayManager::GetTextString(const sTextStringProps&, int)  (OG 0x004b3470, 0x3a; PS2 size 0x74)
// -- the cTextString twin of GetOverlay directly above, and structurally the same function: pull the next
// free text string from the pool slot (@this+0x248fc, null if exhausted), re-layer it via
// UpdateTextStringLists with the requested layer (@props+0x24), re-initialise it from the creation props
// for the requested slot, and return it.
//
// NAME AND SIGNATURE ARE BOTH ORACLE-ATTESTED, not inferred: LR2.MAP's Overlay.cpp carries
// `cOverlayManager::GetTextString(const sTextStringProps&,int)`, and the declaration already existed at
// include/Overlay.h:131. `ret 8` = two stack arguments, which matches the attested signature.
//
// SIZE 0x3a RE-DERIVED: `c2 08 00` at 0x004b34a7, then six 0x90 up to UpdateTextStringLists at 0x004b34b0.
//
// **THE POOL SLOT IS DELIBERATELY RE-READ AFTER THE CALL.** The OG loads `[esi]` into edx to pass as the
// argument, then reloads `mov esi,[esi]` once UpdateTextStringLists returns -- that call relinks the node
// between lists, so the pointer that is returned must come from the SECOND read. Caching it in a single
// local would collapse the two reads into one and change what the function returns.
//
// THE CALLEE IS ORACLE-NAMED TOO: 0x004b38c0 is `cTextString::ReInitialise(int,const sTextStringProps&)`
// (LR2.MAP, Overlay.cpp, PS2 0xc4), and its argument order -- slot THEN props -- is exactly what the OG
// pushes. It is spelled here as a TU-LOCAL VIEW rather than added to cTextString itself: include/Overlay.h
// has THIRTY direct includers, and this file already uses that convention (cTextStringVT, above).
// Promoting ReInitialise onto cTextString is a separate change that would have to gate all thirty.

cTextString *cOverlayManager::GetTextString(const sTextStringProps &props, int slot)
{
    sTextStringNode *pool = textFree;
    if (pool == 0)
        return 0;
    UpdateTextStringLists(pool->item, -1, props.layer);
    cTextString *ts = pool->item;
    ts->ReInitialise(slot, props);
    return ts;
}

// cTextString::ReInitialise(int, const sTextStringProps&)  (OG 0x004b38c0, 0x55; PS2 size 0xc4)
// -- store the creation props into the widget's own copy at this+0x208, mark it active (+0x204 = 3), then
// push the text and the position through the widget's normal setters. Called by GetTextString above.
//
// NAME AND SIGNATURE ORACLE-ATTESTED: LR2.MAP's Overlay.cpp carries
// `cTextString::ReInitialise(int,const sTextStringProps&)`, and the argument order -- slot THEN props -- is
// what GetTextString's decoded push order requires. `ret 8` = two stack args, matching.
//
// SIZE 0x55 RE-DERIVED: `c2 08 00` at 0x004b3912, then ELEVEN 0x90 (0x004b3915..0x004b391f) up to
// cTextString::Free at 0x004b3920. (Counted from the PE, not eyeballed -- "ten" was wrong.)
//
// **THE COPY SIZE PINS THE STRUCT.** The OG does `lea edi,[ebx+0x208]` / `mov ecx,13` / `rep movsd` --
// 13 dwords = 0x34 bytes = exactly sizeof(sTextStringProps). That is a whole-struct assignment, and it
// independently confirms the header's layout out to f30.
//
// **EVERY FIELD IS READ BACK FROM THE COPY, NOT FROM THE PARAMETER.** After the rep movsd the OG loads
// `[ebx+0x234]` and `[ebx+0x228]` -- the widget's own members -- rather than re-reading `props`. The two
// are equal here, but the OG's spelling is the member, and writing `props.f2c` instead costs the reload.
// 0x208+0x2c = 0x234 and 0x208+0x20 = 0x228, which is how those two offsets were resolved to f2c and f20.
//
// The third SetText argument is a FLOAT parameter fed from a field the header declares `int`; the OG just
// pushes the raw dword, so it is reinterpreted rather than converted -- an int-to-float conversion would
// emit x87 here and there is none.
void cTextString::ReInitialise(int slot, const sTextStringProps &props)
{
    // NOT a named `sTextStringProps *p`. Naming the copy makes VC6 materialise a second base pointer and
    // address the fields off it (`lea ebx,[ebp+520]` then `[ebx+44]`/`[ebx+32]`, plus an `add ebx,8`);
    // the OG keeps ONE base -- `this` -- and uses absolute displacements throughout.
    this->props = props;
    stateFlags = 3;
    SetText(slot, this->props.styleFlags, this->props.charPeriod);
    SetPosition(this->props.position, this->props.styleFlags);
}

// cOverlayManager::UpdateOverlayLists(const cOverlay*, int oldLayer, int newLayer)  (OG 0x004b33f0, 0x7f bytes; PS2
// name ORACLE-ATTESTED: UpdateOverlayLists__15cOverlayManagerFPC8cOverlayii @0x0022E0C0. Was the invented
// `ReLayoutItem`; corrected 2026-07-31 along with its cTextString sibling. Note the CONST parameter.
// 0x0022e0c0 UpdateOverlayLists) — move the list node whose overlay is `ov` from its current list (the free
// list @+0x70d8 when oldLayer==-1, else the per-layer list @+0x70dc+oldLayer*4) to the destination list
// (free list when newLayer==-1, else per-layer). Each node is {overlay @0, next @4}; the search is capped at
// 300 nodes and tracks the predecessor for the unlink.
void cOverlayManager::UpdateOverlayLists(const cOverlay *ov, int oldLayer, int newLayer)
{
    sOverlayNode **head;
    if (oldLayer == -1)
        head = &overlayFree;
    else
        head = &overlayLayers[oldLayer];
    sOverlayNode *prev = 0;
    int i = 0;
    sOverlayNode *node = *head;
    do {
        if (node == 0 || node->item == ov)
            break;
        i++;
        prev = node;
        node = node->next;
    } while (i < 300);
    if (node != 0) {
        if (prev != 0)
            prev->next = node->next;
        else
            *head = node->next;
        if (newLayer == -1)
            head = &overlayFree;
        else
            head = &overlayLayers[newLayer];
        node->next = *head;
        *head = node;
    }
}

// cOverlayManager::UpdateTextStringLists(const cTextString*, int, int)  (OG 0x004b34b0, 0x7f; PS2
// UpdateTextStringLists__15cOverlayManagerFPC11cTextStringii @0x22e1f0) -- move one text string between the
// manager's per-layer bucket lists.
//
// The buckets are singly-linked {item, next} nodes: layer -1 uses the unlayered head @+0x248fc, any other
// layer uses the array @+0x24900. The old layer's list is scanned (capped at 200 nodes) for the node owning
// `ts`; if found it is unlinked and pushed onto the head of the new layer's list. A string that is not in
// the list it claims to be in is simply left alone.
void cOverlayManager::UpdateTextStringLists(const cTextString *ts, int oldLayer, int newLayer)
{
    sTextStringNode **head;
    if (oldLayer == -1)
        head = &textFree;
    else
        head = &textLayers[oldLayer];
    sTextStringNode *prev = 0;
    int i = 0;
    sTextStringNode *node = *head;
    do {
        if (node == 0 || node->item == ts)
            break;
        i++;
        prev = node;
        node = node->next;
    } while (i < 200);
    if (node != 0) {
        if (prev != 0)
            prev->next = node->next;
        else
            *head = node->next;
        if (newLayer == -1)
            head = &textFree;
        else
            head = &textLayers[newLayer];
        node->next = *head;
        *head = node;
    }
}


// ---- pooled constants + cross-TU views needed by cTextString::Render (0x004b3fd0) ----
// Pooling is a BYTE issue: an inline `95.0f` immediate and a based-global load of the SAME value differ in
// the strict skeleton, so every pool slot this body reads is referenced by its retail address, exactly as
// g_half52f408 above already is. g_pt01_52f3bc / g_three52f440 / g_half52f408 / gOverlayManager.specialMgr are
// EXISTING in-tree names (reused, not re-declared); the three below are UNNAMED pools -- the address-based
// spelling is deliberate (LR2.MAP does not name a float pool slot), per the packet s5. The three floats
// are declared in Overlay.h; the NULL-tested dword is gOverlayManager.field_24944 (0x00679b6c).

// The sub-object at sOverlayProps+0x2c. The OG runs 0x0040b840 on it with `lea ecx,[props+0x2c]`, exactly
// as src/builder/BuilderCommon.cpp:1111 (cOverlayTexRef) and src/menu/Menu.cpp:112 (sMenuOvSub) model it.
// Both of those are TU-LOCAL, so this TU has to carry its own view too; reusing BuilderCommon's NAME is
// deliberate -- minting a third spelling would be a fourth invented name for one 0x0040b840 call.
// PROMOTION of this view into include/Overlay.h is the real fix and is NOT done here (spine change ->
// dependent re-verification), TODO.


// cTextString::Render(cTextureBlends&)  (OG 0x004b3fd0, 0x3f1 bytes; PS2 0x22F210 (0x654); vtable slot +2)
//
// ORACLE: LR2.MAP:14349 (plain) and :648 (decorated, `FR14cTextureBlends` = one non-const reference).
// EVIDENCE: docs/evidence/_audit/evidence-004b3fd0-Render-pkt3-2026-10-17.md (pkt3) -- extent PROVEN by
// summed instruction lengths (286 insns, exactly 0x3f1, zero gaps), single `ret 4` at +0x3ee, TERM-CLASS OK,
// 46/46 branch targets recomputed clean, 3/3 direct callees rowed. Do NOT trust the row's census mass 1728:
// that is the entry-delta to 0x004b4690 and skips three sibling rows (0x004b43d0, 0x004b44e0, 0x004b4680).
//
// WHAT IT DOES: walk the inline widechar string at this+4 one code at a time, refresh a stack sOverlayProps
// per character, ask the font (or the special-char manager) to fill the glyph + its advance, cull against the
// clip rect, and hand the props to the renderer's slot +0xF4 -- writing the glyph code into the CALLER's
// cTextureBlends at +0x0C. CR/LF/space move the two cursors instead of drawing.
//
// FIELD SEMANTICS: +0x208 font, +0x20c colour, +0x210/+0x214 the x/y origin, +0x218..+0x224 the four clip
// floats, +0x230 the scale, +0x244 the special-char count and +0x23c its byte array are ATTESTED by this
// TU's header comment. +0x234, +0x238, +0x248 and the four style bits consumed here (2, 3, 5, 6) are [inferred]
// from WHAT EACH ONE GATES -- they are semantics TODO, not layout risk (every access is a raw offset).
void cTextString::Render(cTextureBlends &blends)
{
    // DECLARATION ORDER IS LOAD-BEARING. The OG allocates TWO locals BELOW the props block (an int at
    // [ebp-0x90] and a float at [ebp-0x94]), which is what lands props itself at [ebp-0x8C]. Declaring
    // props first raises it one dword and renumbers EVERY props-relative displacement, which is a
    // cascade across the whole body. Measured: frame 0x94 (OG) vs 0x90 (props-first), skel 22.8 -> 31.2.
    int mgr;                                   // [ebp-0x90] the special-char manager, kept in a slot
    float wobbleF;                             // [ebp-0x94] the sine term, materialised as a FLOAT
    sOverlayProps props;                       // [ebp-0x8c] ONE block: every callee receives &props
    cFont *font;
    float xcur, ycur;                          // the two text cursors
    float scaleA, scaleB;                      // scale factors; both replaced by this+0x230 under style bit 3
    float lineH, spaceW, digitW;               // the three font products
    float advance;                             // the float& out-param SHARED by both callees
    int colour;
    int curSpecial, scCursor, nextSpecial;     // the special-char cursor, its array index, the next index
    unsigned short *p;
    int idx;
    unsigned short ch;
    int code;
    // THE SHARED SLOT. The OG addresses [ebp-0x28] from TWO unrelated paths -- `fistp` in the bit-6 tail
    // and `fiadd` in the bit-5 loop path -- so it is ONE storage location, which in C means ONE variable.
    // Two separately-named locals get two slots and can never re-number back to the OG displacements.
    // Measured hazard from evidence-004b3fd0-Render-pkt3.
    int wobble;                                // [ebp-0x28] fistp target AND the bit-5 fiadd operand
    unsigned char wobbleB;                     // [ebp-0x29] the low-byte copy (write-only in the OG)

    // props+0x28 = -1 BEFORE the sub-object ctor at props+0x2c -- order is measurable, do not swap.
    props.colour = 0xffffffff;

    xcur = 1.0f;  ycur = 1.0f;                 // both start at 1.0f and are then re-anchored below
    scaleA = 1.0f; scaleB = 1.0f;
    props.corner[0].x = 0.0f; props.corner[0].y = 0.0f;
    props.corner[1].x = 0.0f; props.corner[1].y = 0.0f;
    props.clip[0].x = 0.0f; props.clip[0].y = 0.0f;
    props.clip[1].x = 1.0f; props.clip[1].y = 1.0f;    // the pair MSVC leaves at 1.0 until the per-char refresh
    props.angle = 0.0f; props.flags = 0.0f; props.cameraType = 0.0f;   // +0x40/+0x48/+0x4c
    props.layer = 0;

    font     = this->props.font;
    colour   = *(int *)&this->props.colour;          // the 4-byte cBGRA moved as one dword
    mgr      = (int)gOverlayManager.specialMgr;
    xcur     = this->props.position.x;                     // x origin
    ycur     = this->props.position.y;                     // y origin
    p        = text;                           // the inline widechar string
    idx      = 0;
    scCursor = 0;
    nextSpecial = -1;

    // Three font products: line height, space advance, and the (ascent+descent)*cell term the digit path uses.
    lineH   = font->charHeight * font->scaleY;
    spaceW  = font->spaceWidth * font->scaleX;
    digitW  = (font->baseline + font->f24) * font->scaleX;

    // Style bit 3: BOTH scale locals become this+0x230. [inferred: the bit gates the substitution]
    if ((this->props.styleFlags >> 3) & 1) {
        scaleA = this->props.scale;
        scaleB = this->props.scale;
    }
    // The unnamed global 0x00679b6c picks WHICH scale is doubled. scaling_active drives the rest of the body.
    int scaling = 0;
    if (this->props.scalingEnabled != 0) {
        // Measured at 0x004b40d5: `cmp [00679b6c],0 / jz` sends the ZERO case to the scaleB doubling and
        // the NON-ZERO case to the scaleA doubling. Which scale is picked is the global's only observed role.
        if (gOverlayManager.field_24944 == 0) scaleB = scaleB + scaleB;
        else                 scaleA = scaleA + scaleA;
        scaling = 1;
    }
    if (scaling) {
        lineH  *= scaleA;
        spaceW *= scaleB;
        digitW *= scaleB;
    }
    // Special-char priming: the first pending index, or -1 when there are none.
    curSpecial = 0;
    if (specialCount != 0) curSpecial = specialIdx[0];

    // Clip rect staged ONCE, straight into props+0x10..+0x1c.
    props.clip[0].x = this->props.clip[0].x; props.clip[0].y = this->props.clip[0].y;
    props.clip[1].x = this->props.clip[1].x; props.clip[1].y = this->props.clip[1].y;

    // Style bit 6: a sine wobble, quantised to an int and then TRUNCATED TO A BYTE through two slots.
    // [inferred] phase at +0x248. sin(PI * phase * 3.0) * 95.0 + 160.0.
    if (this->props.styleFlags & 0x40) {
        // The float goes through a NAMED local, not a temporary: the OG stores it to its own slot
        // ([ebp-0x94], `fstp` then a fresh `fld`) before quantising. An expression temporary would be
        // consumed on the FP stack and the two-instruction round trip would disappear.
        wobbleF = g_pi535c94 * animTime * g_three52f440;
        wobbleF = (float)sin(wobbleF) * g_95_0f535d04 + g_160_0f535d00;
        wobble = (int)wobbleF;                 // fistp dword ptr [ebp-28h]
        wobbleB = (unsigned char)wobble;       // the low-byte copy, never read back
    }
    props.i44 = 7;                 // props+0x44 = 7 -- stored as an INTEGER (mov dword,7);
                                               // the "layer field 7" that src/menu_box/MenuBox.cpp documents

    for (;; p++, idx++) {
        ch = *p;
        if (ch == 0) break;
        code = (int)ch & 0xFFFF;
        if (code == 0x0A) { ycur += lineH;  continue; }   // line feed advances Y
        if (code == 0x0D) { xcur = this->props.position.x; continue; } // carriage return resets X
        if (code == 0x20) { xcur += spaceW; continue; }   // space advances X

        props.colour = colour;        // props+0x28 = colour -- a RAW DWORD move, not a conversion
        props.corner[0].x   = xcur;                  // props+0x00 = x
        props.corner[0].y   = ycur;                  // props+0x04 = y

        // Style bit 5: a second trig path that jitters Y by a QUARTER-CELL INDEX -- note the addend is an
        // INTEGER (the OG emits `fiadd dword ptr [ebp-28h]` against an `index*4`), which is why `wob` is int.
        if ((unsigned char)this->props.styleFlags & 0x20) {
            wobble = idx * 4;                  // the SAME [ebp-0x28] the bit-6 tail uses
            float a = animTime * this->props.charPeriod + (float)wobble;
            a = (float)sin(a) * g_pt01_52f3bc;
            if (scaling) a *= scaleA;
            props.corner[0].y = a + ycur;
        }

        // Special character? `idx` is compared against the pending index, then the cursor advances.
        if (idx == curSpecial) {
            nextSpecial = scCursor + 1;
            scCursor = nextSpecial;
            if (nextSpecial >= specialCount) curSpecial = -1;
            else { curSpecial = specialIdx[nextSpecial]; }
        }

        if (mgr != 0) {
            // The manager path bias-adjusts the code by -0xD903 (0x004b4254: add eax,0FFFF26FDh).
            ((cSpecialCharManager *)mgr)->SetSpecialCharOverlayInfo(code - 0xD903, this, props, advance);
        } else {
            if (this->props.font->GetCharacter(ch, props, advance) != 1) continue;
        }

        if (scaling) {
            // Re-anchor the props size pair against the scaled advance. The OG leaves the FP stack
            // deliberately unbalanced here (a value is computed, stored, and then discarded).
            advance *= scaleB;
            // Store order read straight off 0x004b42a0..0x004b42cb: dy is written UNSCALED first, then
            // re-read and multiplied by scaleA, while dx (multiplied by scaleB) is held on the FP stack
            // across both -- the OG even discards a value with a second fstp st(0).
            float dx = props.corner[1].x - props.corner[0].x;
            props.corner[1].y = props.corner[1].y - props.corner[0].y;
            dx = dx * scaleB;
            props.corner[1].y = props.corner[1].y * scaleA;
            props.corner[1].x = props.corner[0].x + dx;
            props.corner[1].y = props.corner[1].y + props.corner[0].y;
        }

        // Style bit 2 plus a digit code: advance the line and halve the run-on.
        if (((unsigned char)this->props.styleFlags & 4) && ch >= 0x30 && ch <= 0x39) {
            xcur += digitW;
            float d = (digitW - advance) * g_half52f408;
            props.corner[0].x = props.corner[0].x + props.corner[0].x;
            props.corner[1].x = props.corner[1].x + d;
        } else {
            xcur = advance + xcur;
        }

        // Four-way clip cull: any miss skips the draw for this character.
        if (props.corner[1].x < props.clip[0].x) continue;
        if (props.corner[1].y < props.clip[0].y) continue;
        if (props.corner[0].x > props.clip[1].x) continue;
        if (props.corner[0].y > props.clip[1].y) continue;

        // THE DRAW. The glyph code the callee filled into props+0x2c goes into the CALLER's blend block.
        *(unsigned short *)((char *)&blends + 0x0C) = *(unsigned short *)&props.texture.m_handle;
        gpRenderer->RenderOverlay(props, blends);   // slot 61 (+0xF4)
    }
}

// cTextString::Update(float)  (OG 0x004b43d0, 0x103 bytes / 66 instructions; PS2 0x0022f870 (0x120);
// cTextString vtable slot +1 of 0x00535CA0) -- the TYPEWRITER tick. Adds the frame time to the widget's
// own clock and, while that clock has passed one more character period, shifts the inline widechar string
// one code to the left (revealing the next character), keeps the special-char index array @+0x23c in step
// with the shift, and re-terminates.
//
// EVIDENCE: docs/evidence/overlay/evidence-004b43d0-Update-2026-10-20-goodall-ix.md. The extent is PROVEN
// there (`ret 4` = c2 04 00 at 0x004b44d0, 13 bytes of 0x90 pad, next 16-aligned entry 0x004b44e0), the
// zero-call / zero-IAT / zero-absolute-operand census is measured with positive controls (sections 4, 6, 7)
// and every this-relative field is attested by an instruction in the extent (section 8).
//
// FIVE SOURCE-SHAPE TRAPS, all load-bearing for the strict skeleton (packet sections 3.2, 3.3, 9, 12):
//  1. REAL STRUCT MEMBERS, NOT THE RAW-OFFSET CAST MACROS. A cast lvalue such as *(float *)(this+0x248) is
//     opaque to MSVC 6.0 x87 folding: the compare then comes out fld / fxch / fcompp instead of the OG's
//     fld [esp+10h] / fadd mem / fst mem plus fcomp mem. Every field below is therefore a DECLARED member
//     of cTextString (include/Overlay.h), which is why this body uses no FF()/FB() spelling at all.
//  2. THE FLOAT TEMP IS REAL BUT UNNAMED. The OG reads the argument EXACTLY ONCE (fld [esp+10h]), folds it
//     into the clock with `fst` -- NOT `fstp` -- and leaves the result in ST(0) for the compare at
//     0x004b4418. Writing `animTime = animTime + dt;` immediately before the `animTime > charPeriod`
//     compare lets MSVC keep ST(0); spelling the increment separately and re-loading the member in the
//     predicate materialises a second fld and fails at 0x004b4418. The two early returns that happen while
//     the temp is still live (style bit 4, and the empty-string test) are what force MSVC's shared exit to
//     begin with `fstp st(0)` at 0x004b44cb; paths where the temp is already dead jump past it to
//     0x004b44cd.
//  3. ONE LOAD OF +0x228, TWO TESTS OF AL (0x004b43d9 test al,70h / 0x004b43f8 test al,10h, no reload in
//     between), so the style flags are read into a local once. +0x204 by contrast is a plain masked read:
//     MSVC narrows it to `test byte ptr [ecx+204h],2` itself, so that one stays a direct member test.
//  4. BOTH COMPARES ARE x87 PAIRS -- fcomp mem / fnstsw ax / test ah,41h, NEVER fcomi -- the predicate is
//     `animTime > charPeriod` at both sites, and the clock must be the LEFT operand: test ah,41h isolates
//     C3|C0, whose ZF is set IFF ST(0) > operand, so `charPeriod < animTime` flips which value MSVC flds
//     first at 0x004b44ae. The predicate must also be the LOOP CONDITION with the text[charCursor+1] test
//     as a return INSIDE the body -- that is what puts one compare at the loop head (jne exit) and the
//     other on the back edge (je). Folding the emptiness test into the condition, or using do{}while,
//     bottom-rotates the head test and stalls the matcher at 83-85 percent control-flow.
//  5. THE SPECIAL-CHAR WALK IS AN ARRAY INDEX, NOT A POINTER. MSVC keeps the &specialIdx[k] pointer as the
//     induction variable (lea eax,[ecx+23Ch] / inc eax) and RE-DERIVES k from it with a strength-reduced
//     negative base -- mov esi,0FFFFFDC4h / sub esi,ecx / lea edx,[esi+eax], where 0xFFFFFDC4 == -(0x23C).
//     That 0xFFFFFDC4 sits at ZERO dword-aligned slots image-wide (packet section 7), so it is an inline
//     immediate and this shape is forced, not chosen: a hand-rolled counter or a memcpy never produces it.
//     The count @+0x244 is likewise RE-READ inside the loop (0x004b4493) because the loop writes memory, so
//     the bound stays a field read rather than a hoisted local, and it must be spelled `0 < specialCount`
//     (`specialCount > 0` loses the EDX allocation used for the cursor increment). The element must be an
//     expression (`specialIdx[k] == charCursor`), not a local -- an `unsigned char at` local gets spilled.
// NAMES: +0x234 (charPeriod) and +0x238 are semantic TODOs (packet T1) and specialIdx's declared LENGTH 8
// is INFERRED (T2); every access below is by the offset this body attests, so neither is a layout risk.
void cTextString::Update(float dt)
{
    int style = props.styleFlags;
    int k;
    if ((style & 0x70) == 0)
        return;
    if ((stateFlags & 2) == 0)
        return;
    animTime = animTime + dt;
    if ((style & 0x10) == 0)
        return;
    if (text[charCursor + 1] == 0)
        return;
    while (animTime > props.charPeriod) {
        if (text[charCursor + 1] == 0)
            return;
        animTime = animTime - props.charPeriod;
        text[charCursor] = text[charCursor + 1];
        charCursor = charCursor + 1;
        if (0 < specialCount) {
            for (k = 0; k < specialCount; k++) {
                if (specialIdx[k] == charCursor)
                    specialIdx[k] = specialIdx[k] - 1;
            }
        }
        text[charCursor] = 0;
    }
}

// cTextString::CalcStringWidth()  (OG 0x004b44e0, 0x187 bytes; PS2 0x0022f990; vtable slot +0 of 0x00535CA0)
// Sums the advance of every code in the inline widechar string: special-char icons through the overlay
// manager's cSpecialCharManager (code biased by -0xD903, as in Render), a literal space as the font's
// space advance, a digit under style bit 2 as the fixed (baseline+f24) cell, anything else through
// cFont::GetCharacterWidth (which also reports how many codes it consumed). Style bit 3 and the
// scalingEnabled / gOverlayManager.field_24944 pair scale each advance -- the same gates Render reads.
// Statement shape is the PS2 twin's: one width accumulator, the special-char cursor stepped on a match.
float cTextString::CalcStringWidth()
{
    unsigned short *p = text;
    cSpecialCharManager *mgr = gOverlayManager.specialMgr;
    int nextSpecial = -1;
    int specialIdxPos = 0;
    if (specialCount != 0)
        nextSpecial = specialIdx[0];
    int i = 0;
    float width = 0.0f;
    int scaling = 0;
    float scaleF = 1.0f;
    if (props.styleFlags & 8) {
        scaleF = props.scale;
        scaling = 1;
    }
    if (props.scalingEnabled != 0 && gOverlayManager.field_24944 == 0) {
        scaleF = scaleF * 2.0f;
        scaling = 1;
    }
    while (*p != 0) {
        int len = 1;
        float charW;
        if (i == nextSpecial) {
            specialIdxPos++;
            if (specialIdxPos < specialCount)
                nextSpecial = specialIdx[specialIdxPos];
            else
                nextSpecial = -1;
            if (mgr != 0)
                charW = mgr->GetSpecialCharIconWidth(*p - 0xD903, props.font);
        } else if (*p == 0x20) {
            charW = props.font->spaceWidth * props.font->scaleX;
        } else if ((props.styleFlags & 4) && *p >= 0x30 && *p <= 0x39) {
            charW = (props.font->baseline + props.font->f24) * props.font->scaleX;
        } else {
            props.font->GetCharacterWidth(p, len, charW);
        }
        if (scaling)
            charW = charW * scaleF;
        width = width + charW;
        i++;
        p += len;
    }
    return width;
}
