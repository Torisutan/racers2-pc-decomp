#ifndef LR2_OVERLAY_H
#define LR2_OVERLAY_H

// Overlay.cpp — cTextString, the engine's on-screen text-string widget. PS2 oracle: Overlay.cpp owns
// cTextString (26 methods) + cOverlay + cOverlayManager (LR2.MAP). PC cluster 0x004b3920-0x004b3fd0.
//
// SPINE HEADER (cTextString). `cTextString` previously had SIX definitions (Overlay.cpp owner,
// BonusGames.h, BuilderCommon.h, SpecialChars.h, MenuItems.h, Menu.cpp) — each a thin per-TU view
// declaring only the handful of methods that TU called, several under INVENTED names. This header is
// the ONE definition; every method name/address below is the PS2/retail-attested one (LR2.MAP):
//   SetText / CatText   (NOT the invented SetString/AppendString/SetStringRaw of BuilderCommon)
//   Free                (NOT the invented Destroy of MenuItems)
//   SetFont(cFont&)     (NOT the loose SetFont(void*) of Menu.cpp)
//
// cTextString is reached ONLY through pointers here (never embedded), so no field layout is needed —
// the owner's method bodies (Overlay.cpp) address fields by raw offset. The value types in the
// signatures (sPoint / cBGRA / cFont) are FORWARD-DECLARED so each consumer keeps its own copy; their
// own spine unification (sPoint x4, etc.) is a later pass.

#include "Object.h"   // cObject (cOverlayManager base)
#include "Point.h"   // sPoint (spine value type: float x, y)
// cBGRA — 4-byte colour. PROMOTED to a real definition 2026-07-21 (was forward-declared, with the owner TU
// keeping a private copy): cOverlay::SetColour takes it BY CONST REFERENCE (PS2 SetColour__8cOverlayFRC5cBGRA),
// so any TU that calls SetColour needs the complete type. Layout is the owner's (src/overlay/Overlay.cpp).
#include "BGRA.h"   // cBGRA (moved to its own header 30.11.2026; layout unchanged)
#include "TextureUV.h"
struct cFont;    // font metrics block (0x24 bytes)
// cTextureBlends is FORWARD-DECLARED only, never defined here: the canonical 0x28-byte definition is
// .cpp-local in src/water/Water.cpp:9 and include/RenderGroup.h:33 rules that it must be PROMOTED, not
// re-declared in a third TU (a third definition would add a duplicate spine type). cTextString::Render
// takes it by reference and touches only its +0x0C ushort, so an incomplete type is sufficient here and
// keeps the mangled name oracle-correct (?Render@cTextString@@QAEXAAVcTextureBlends@@@Z).
struct cTextureBlends;

// sTextStringProps — MOVED ABOVE cTextString 2026-11-30 (cTextString now embeds one at +0x208; see there).
// The full note on its layout is kept with the definition.
// sTextStringProps — the 52-byte creation-properties block cOverlayManager::GetTextString takes by const
// reference (PS2 GetTextString__15cOverlayManagerFRC16sTextStringPropsi). LAYOUT is evidence (LR2.MAP +
// three call sites: cDemoManager::StateActive, cCharacterBuilderManager::Initialise, cStringSelect::Begin).
// RESOLVED 2026-08-01: the three dword-PAIRS at +0x08/+0x10/+0x18 are 8-byte VALUE-TYPE (sPoint) members.
// A BUILDER that assigns a whole pair from an address-taken temp (`p18 = temp`) reproduces the store-reload
// "dance" (`mov [tmp],imm; mov reg,[tmp]; mov [field],reg` per component, scratch reused round-robin) that
// the flat floats could not; a builder that sets .x/.y component-wise emits direct stores. Which form each
// site uses is MEASURED per site (StateActive: p08+p18 via temp, p10 component; Initialise: p18 via temp,
// p10 component; Begin: p10+p18 component). This is why the earlier sPoint attempt "scored worse": it used
// an NRV MAKER returning by value (control-flow noise), not a plain address-taken temp. Non-pair fields
// (f00/f04/f20/f24/f28/f2c/f30) stay loose since only they were ever stored directly.
// Observed values: f00 = (font table)+4, f04 = -1, p08 = {0.5,0.8}, p10 = {0,0}, p18 = {1,1}, f20 = 0,
// f24 = 9, f28 = 0.5f (site-dependent), f2c = 0, f30 = 0.
struct sTextStringProps {
    int   f00; int   f04;
    sPoint p08;              // f08/f0c -- 8-byte value-type PAIR (see note above)
    sPoint p10;              // f10/f14 -- 8-byte value-type PAIR
    sPoint p18;              // f18/f1c -- 8-byte value-type PAIR
    int   f20; int   f24;
    float f28; int   f2c; int   f30;
};

// One overlay-quad UV corner. The cOverlayTextureManager ctor builds each record's 2-element corner pool with
// ArrayConstruct(rec+8, 8, 2, TrivialElementCtor), so the corner is an 8-byte element. Names [inferred].
struct sOverlayUV {
    float u;                                      // +0
    float v;                                      // +4
};

// One texture record (stride 0x14): the renderer texture handle plus the quad's two UV corners {u0,v0,u1,v1}.
// SetNewSpecialCharIconTexture names cTextureRect in LR2.MAP. The overlay holds one at +0x30.
struct cTextureRect {
    int        m_handle;                          // +0x00  cRenderer texture handle
    sOverlayUV m_uv[2];                           // +0x04
};

typedef cTextureRect sOverlayTexture;

// cTextString — on-screen text widget (Overlay.cpp). Slot-0 virtual recomputes the cached string width.
// Every address is the PC callee; the PS2 twin is noted where it differs meaningfully.
struct cTextString {
    // LAYOUT APPLIED 2026-10-17 from docs/evidence/_audit/layout-cmenubox-ctextstring-lay2-2026-10-17.md.
    // sizeof == 0x254, CONFIRMED twice: the cOverlayManager bank stride is 0x254 (src/overlay/Overlay.cpp
    // UpdateObject, 200 slots) and GetStringBounds reaches the float at +0x250.
    //
    // THE OFFSET TRAP FOR THIS CLASS, and it is NOT the usual +8 single-inheritance rule: the PS2 build
    // puts this class's VPTR LAST (PS2 ctor 0x0022DDC0 stores __vt__11cTextString at PS2 +0x250) while PC
    // puts it FIRST at +0x00. So EVERY PS2 field offset here is PC - 4. Never annotate this class straight
    // off the PS2 struct.
    //
    // Safe to add: nothing anywhere holds a cTextString BY VALUE (measured across all of src/ + include/),
    // and the only two `sizeof(cTextString)` occurrences in the tree are in comments -- so no allocation
    // size and no stack frame changes. Existing bodies address fields through raw-offset macros and
    // generate identical instructions.
    //
    // REAL VIRTUALS since 15.12.2026 (was an explicit `void *vptr` member + a cTextStringVT cast view in
    // Overlay.cpp). PS2 cTextString::__vt 0x0039b570 is 0x14 = 2 header + 3 slots, and the PC table 0x00535CA0
    // holds exactly { 0x004b44e0, 0x004b43d0, 0x004b3fd0 } = { CalcStringWidth, Update, Render } in PS2
    // declaration order -- so the compiler-placed vptr is at +0x000 exactly where the explicit member was.
    // Non-virtual, empty, header-inline dtor: PS2 __dt__11cTextStringFv 0x0022dd70 only re-stores
    // __vt__11cTextString (no slot in the 3-entry vtable), and PC ??_GcOverlayManager 0x004b3330 inlines it
    // as the 200-slot reverse loop storing 0x00535ca0 over textBank.
    ~cTextString() {}
    virtual float CalcStringWidth();                // slot 0  0x004b44e0 (PS2 0x22F990); returns the width (`fld` at ret)
    virtual void  Update(float dt);                  // slot 1  0x004b43d0 (PS2 0x22F870) -- see the note below
    virtual void  Render(cTextureBlends &blends);    // slot 2  0x004b3fd0 (PS2 0x22F210) [void inferred]
    unsigned short text[0x100];          // +0x004  the inline widechar string, 0x200 B [CONFIRMED]
    int   stateFlags;                    // +0x204  bit1 = visible [CONFIRMED]
    // +0x208..+0x23b is the widget's OWN COPY of its sTextStringProps: cTextString::ReInitialise 0x004b38c0
    // assigns the whole 0x34-byte struct here (`lea edi,[ebx+0x208]` / `mov ecx,13` / `rep movsd`) and then
    // reads +0x228/+0x234 back as the props' f20/f2c. Modelled as a UNION (2026-11-30) so the copy is a
    // struct assignment and every reader keeps its named field -- same bytes, no layout change.
    union {
        struct { sTextStringProps props; };   // +0x208  the whole-struct view (ReInitialise)
        struct {
            cFont *font;                 // +0x208  props.f00 [CONFIRMED]
            cBGRA colour;                // +0x20c  props.f04; read as a dword; .a is the +0x20f byte [CONFIRMED]
            sPoint position;             // +0x210  props.p08 [CONFIRMED]
            sPoint clipMin;              // +0x218  props.p10 [CONFIRMED]
            sPoint clipMax;              // +0x220  props.p18 [CONFIRMED]
            int   styleFlags;            // +0x228  props.f20; b0-1 align, b3 scaleIsOne, b4 typewriter,
                                         //         b5 per-char y jitter, b6 wobble, 0x70 = any animation
            int   layer;                 // +0x22c  props.f24 [CONFIRMED]
            float scale;                 // +0x230  props.f28 [CONFIRMED]
            float charPeriod;            // +0x234  props.f2c; float CONFIRMED, NAME TODO
            int   scalingEnabled;        // +0x238  props.f30; int CONFIRMED, name INFERRED
        };
    };
    unsigned char specialIdx[8];         // +0x23c  byte array CONFIRMED; LENGTH 8 INFERRED (the gap
                                         //         before +0x244) TODO
    int   specialCount;                  // +0x244  [CONFIRMED]
    float animTime;                      // +0x248  the Render "phase" [CONFIRMED]
    int   charCursor;                    // +0x24c  index into text[] [CONFIRMED, NEW in lay2]
    float cachedWidth;                   // +0x250  [CONFIRMED]
    // +0x254 == sizeof. Every member above is 4-byte aligned at its offset, so this struct tiles with
    // ZERO padding and needs no filler.
    void  SetText(unsigned short *s, int flags, float f);  // 0x004b3980 (PS2 0x22e9a0, widechar)
    void  SetText(unsigned char *s, int flags, float f);   // 0x004b3b70 (PS2 0x22ec50, ASCII wrapper)
    void  SetText(int id, int flags, float f);             // 0x004b3b10 (PS2 0x22ebd0, id lookup)
    void ReInitialise(int slot, const sTextStringProps &props);   // 0x004b38c0 (LR2.MAP; Overlay.cpp)
    void  CatText(unsigned short *s, int flags);           // 0x004b3bb0 (PS2 0x22ec80, widechar)
    void  CatText(unsigned char *s, int flags);            // 0x004b3d00 (PS2 0x22ee50, ASCII wrapper)
    void  CatText(int id, int flags);                      // 0x004b3cc0 (PS2 0x22edf0, id lookup)
    void  SetVisibility(int v);                            // 0x004b3950
    void  SetPosition(const sPoint &pos, int align);       // 0x004b3d40
    void  MovePosition(const sPoint &d);                   // 0x004b3dc0
    void  SetColour(const cBGRA &c);                       // 0x004b3df0
    void  SetAlpha(unsigned char a);                       // 0x004b3e00
    void  SetFont(cFont &f);                               // 0x004b3e40
    void  SetScale(float scale);                           // 0x004b3e50
    float GetScale() const;                                // 0x004b3ea0
    float GetStringHeight() const;                         // 0x004b3ec0
    int   GetNumChars() const;                             // 0x004b3f10
    void  GetStringBounds(sPoint &mn, sPoint &mx) const;   // 0x004b3f30
    void  SetLayer(int layer);                             // 0x004b3e10
    void  Free();                                          // 0x004b3920
    void  SetClipWindow(const sPoint &mn, const sPoint &mx);  // 0x004b3ee0
    // 0x004b3fd0 -- cTextString vtable slot +2 (0x00535CA0 + 8; the table has exactly three slots).
    // ORACLE-NAMED twice in LR2.MAP: :14349 plain `cTextString::Render(cTextureBlends&)` and :648
    // decorated `Render__11cTextStringFR14cTextureBlends`. PS2 twin 0x0022F210 (0x654). RETURN TYPE
    // IS [inferred] void TODO: EAX holds font products / the loop cursor at the `ret 4` and is never
    // deliberately set, and both callers are statement-level -- do not promote this to int.
    // (declared virtual at the top of the class, slot 2)
    // 0x004b43d0 -- cTextString vtable SLOT +1 (table 0x00535CA0 + 4; the table has exactly three slots).
    // ORACLE-NAMED LR2.MAP:14350 (`cTextString::Update(float)`, compiland Overlay.cpp); PS2 twin 0x0022f870
    // whose body is 0x120 -- the PC body is 0x103, so 0x120 is NEVER a valid PC size for this row.
    // SLOT IDENTITY IS CONSUMER-PROVEN, not inferred: the only `call dword ptr [eax+4]` in the band
    // 0x004b2d00..0x004b47ff is 0x004b3390, inside cOverlayManager::UpdateObject, which ticks the 200-slot
    // text-string bank once per frame. EVIDENCE: docs/evidence/overlay/
    // evidence-004b43d0-Update-2026-10-20-goodall-ix.md sections 5.1-5.3 (it also upgrades the [INFERRED-strong]
    // note that used to sit on the `vptr` comment above).
    // (declared virtual at the top of the class, slot 1; body in src/overlay/Overlay.cpp)
};

// sOverlayProps — overlay creation properties. PROMOTED here 2026-08-01 from a .cpp-adjacent definition in
// SpecialChars.h that declared it `float f[16]` (0x40) -- too SMALL. Two independent pieces of evidence put
// the size at 0x54: cOverlayManager::GetOverlay reads the layer at +0x50 (which is why it had to reach it
// through a byte-offset cast, `*(int *)((char *)&props + 0x50)` -- a cast that existed only because the
// declared type could not express the field), and cTimeBar::cTimeBar 0x004e74c0 writes the block from +0x00
// UPDATE 2026-10-18: the size is now TOOLCHAIN-PROVEN at 0x54 (negative-array typedef asserts, controls
// 0x50/0x58 refuse to compile) and the PROVEN fields are named in the third view of the union below.
// through +0x50 before every GetOverlay call. Indices 0..15 are unchanged, so existing users are unaffected.
// Field NAMES stay neutral apart from `layer`, which two call sites agree on; naming the rest would be
// inventing meaning from one site.
// The first four dword-PAIRS (+0x00..+0x1f) are 8-byte value-type members (sPoint): every BUILDER of a
// local sOverlayProps assigns them whole from a temporary, which MSVC lowers to the store-reload "dance"
// (`mov [tmp],imm; mov reg,[tmp]; mov [field],reg` per component) rather than a direct field store -- the
// same construction-codegen signature that caps every props builder when the pairs are typed as loose
// floats. Modelled as a UNION so READERS that index the flat `f[n]` view (SpecialChars.cpp, and Fonts.cpp
// via a raw float*) are byte-for-byte UNCHANGED, while builders can assign the named pairs.
struct sOverlayProps {
    union {
        float f[20];   // +0x00..+0x4f  flat view (readers)
        struct {
            sPoint p00;   // f[0]/f[1]   +0x00
            sPoint p08;   // f[2]/f[3]   +0x08
            sPoint p10;   // f[4]/f[5]   +0x10
            sPoint p18;   // f[6]/f[7]   +0x18
            float  rest[12]; // f[8]..f[19]  +0x20..+0x4f (incl. the +0x30 UV-pair array region)
        };
        // ---- PROVEN VIEW (added 2026-10-18). Same 0x50 bytes; f[]/rest[] above are UNCHANGED because
        // blessed builders (BuilderCommon, Menu, MenuBox, Overlay, ScreenFades) index them by dword.
        // Evidence: docs/evidence/render/evidence-004df260-renderoverlay-soverlayprops-layout-2026-10-18-ovl1.md
        // (cRenderer vtable slot 61 = 0x004df260, plus cFont::GetCharacter 0x004c3db0).
        // sizeof(sOverlayProps) == 0x54 is PROVEN by the VC6 TOOLCHAIN (negative-array typedef asserts,
        // recorded in docs/evidence/_audit/verify-soverlayprops-2026-10-18-ovl1.log; the WRONG sizes 0x50
        // and 0x58 both FAIL to compile), and independently by the whole-struct copy attestation
        // `mov ecx,0x15` 0x004df368 + `rep movsd` 0x004df371 = 21 dwords passed on as ONE pointer.
        // BYTE-RANGE CAVEAT: three "gaps" the packet lists -- +0x29/+0x2a, +0x3d..+0x3f, +0x45..+0x47 --
        // are the UPPER BYTES of the proven dwords at +0x28/+0x3c/+0x44. They are NOT free space and must
        // not be modelled as sequential members. SetSpecialCharOverlayInfo copies the icon texture
        // rectangle into +0x2c..+0x3f on both PC and PAL.
        struct {                                  // +0x00..+0x4f, exactly 0x50 bytes
            sPoint         pos;            // +0x00 quad POSITION pair [PROVEN: fld [ESI] 0x004df2cb, fld [ESI+4] 0x004df341; GetCharacter READS +0x00/+0x04]
            sPoint         far_corner;     // +0x08 position + glyph size [PROVEN far corner] -- NOT the position (see include/Fonts.h correction)
            sPoint         at10;           // +0x10 FCOMP partners of +0x00/+0x04 [floats PROVEN 0x004df2cd/0x004df344; semantics UNPROVEN, so position-named]
            sPoint         at18;           // +0x18 FCOMP partners of +0x08/+0x0c [floats PROVEN 0x004df351/0x004df35e; semantics UNPROVEN, so position-named]
            sPoint         tileSize;       // +0x20 [inferred] tile step: cOverlayManager::RenderOverlay 0x004b3540 (PS2 0x0022e2d0) repeats a
                                           //       flags4c==2 overlay across its rect in steps of this pair. (Was pad_20_24; sInitOverlayProps.uv0 arrow, BuilderCommon.h:59)
            unsigned int   colour28;       // +0x28 COLOUR dword, lands in vertex diffuse [PROVEN: mov [ESI+0x28] 0x004df5fa -> 0x004df645]. Channel ORDER UNPROVEN. Byte views INSIDE it: +0x29/+0x2a never read individually; +0x2b read as `cmp byte [ESI+0x2b],0xff` 0x004df393
            union {
                cTextureRect textureRect;  // +0x2c  handle and two UV corners
                struct {
                    unsigned int d2c;
                    float u_min, v_min;
                    float u_max, v_max;
                };
            };
            float          angle40;        // +0x40 rotation angle [PROVEN: fld [ESI+0x40] 0x004df3e4 + fchs + fsin 0x004df3eb / fcos 0x004df40c]; radians [inferred]
            int            i44;            // +0x44 selector int, 7 special-cased [PROVEN int: cmp 0x004df38e, forwarded to vtable slot 50]; NAME UNPROVEN, position-named (+0x45..+0x47 = upper bytes)
            unsigned int   d48;            // +0x48 PADDING - UNPROVEN: untouched by 0x004df260. Sole claim is the sInitOverlayProps.d3c arrow (BuilderCommon.h:71)
            unsigned char  pad_4c_4f[4];   // +0x4c PADDING - UNPROVEN GAP: nothing reads these 4 bytes. (The packet said +0x4c..0x53; +0x50..+0x53 is `layer`, attested below.)
        };                                  // 0x50 -- +0x50 is `layer`, which lives outside the union
    };
    int   layer;   // +0x50  requested layer (GetOverlay passes it to UpdateOverlayLists)
};

// cOverlay — sibling sprite widget (Overlay.cpp). Every name/address below is LR2.MAP-attested + PS2-ordered.
// LAYOUT (2026-11-30): a state word at +0x00, then the overlay's OWN COPY of its sOverlayProps at +0x04 --
// CopyProps 0x004b2de0 assigns the whole 0x54-byte struct there (`rep movsd`, literal count 0x15). The
// field view below is that same block, named by what the cOverlay methods do with each slot; offsets in
// the comments are cOverlay offsets (= props offset + 4). Nothing holds a cOverlay by value and the
// manager reaches them only through list nodes, so adding the layout changes no allocation.
struct cOverlay {
    int state;                       // +0x00  0 free, 3 active (CopyProps); bit1 = visible (SetVisibility)
    union {
        struct { sOverlayProps props; };   // +0x04  whole-struct view (CopyProps)
        struct {
            sPoint pos;              // +0x04  props.pos       top-left (SetPosition/MovePosition/SetSize)
            sPoint farCorner;        // +0x0c  props.far_corner bottom-right
            sPoint clipMin;          // +0x14  props.at10      (SetClipWindow)
            sPoint clipMax;          // +0x1c  props.at18      (SetClipWindow)
            int    pad24[2];         // +0x24  props.pad_20_24 (unread here)
            cBGRA  colour;           // +0x2c  props.colour28  (SetColour; .a = +0x2f, SetAlpha)
            union {
                struct {
            int    texPage;          // +0x30  props.d2c       (SetTexturePage / SetTexture)
            cTextureUV uvMin;        // +0x34  props.u_min/v_min (SetTexture)
            cTextureUV uvMax;        // +0x3c  props.u_max/v_max (SetTexture)
                };
                sOverlayTexture texture;   // +0x30  the whole record (cHUD copies one in from the table)
            };
            float  angle;            // +0x44  props.angle40   (SetAngle)
            int    i48;              // +0x48  props.i44       (unread here)
            unsigned int flags4c;    // +0x4c  props.d48       bit0 = centre-anchored (SetPosition/SetSize)
            int    cameraType;       // +0x50  props.pad_4c_4f -- cHUD::SetOverlayCameraType (PS2-attested name) stamps
                                     //        it on every HUD overlay; name [inferred] from that writer
            int    layer;            // +0x54  props.layer     (SetLayer / Free)
        };
    };

    void CopyProps(const sOverlayProps &props);            // 0x004b2de0 (copy props in + mark active) [inferred]
    void Free();                                            // 0x004b2e00
    void SetVisibility(int v);                              // 0x004b2e20
    void SetPosition(const sPoint &p);                      // 0x004b2e40
    void MovePosition(const sPoint &d);                     // 0x004b2f00
    void SetSize(const sPoint &s);                          // 0x004b2f30
    void GetSize(sPoint &out) const;                        // 0x004b2fb0
    void GetOverlayBounds(sPoint &mn, sPoint &mx) const;    // 0x004b2fd0
    void SetTexture(const cTextureUV &a, const cTextureUV &b, int page); // 0x004b3000
    void SetTexturePage(int page);                          // 0x004b3030
    void SetColour(const cBGRA &c);                         // 0x004b3040
    void SetAlpha(unsigned char a);                         // 0x004b3050
    void SetAngle(float angle);                             // 0x004b3060
    void SetLayer(int layer);                               // 0x004b3070
    void SetClipWindow(const sPoint &mn, const sPoint &mx); // 0x004b3090
};

struct cLocalisationStringsManager;
struct cSpecialCharManager;
struct sOverlayProps;

// (sTextStringProps is defined above cTextString, which embeds one.)

// One node of the manager's singly-linked overlay / text-string bucket lists: {item, next}. The list
// walkers compare node+0 against the item and follow node+4 (UpdateOverlayLists / UpdateTextStringLists).
struct sOverlayNode    { cOverlay    *item; sOverlayNode    *next; };
struct sTextStringNode { cTextString *item; sTextStringNode *next; };

// cOverlayManager — the overlay/text-string manager singleton (gOverlayManager @0x00655228; sizeof 0x24950).
// PS2 owner: Overlay.cpp. LAYOUT (2026-11-30) from this TU's bodies; only extern declarations of
// gOverlayManager exist in the tree (no definition), so the members change no storage. +0x0000..+0x70d7 (the
// overlay bank + node pool) is not reached by any reconstructed body yet and stays padding.
// REBASED onto cObject 15.12.2026 (was `char _pad0[0x70d8]` from +0): PS2 cOverlayManager::__vt 0x0039b590
// (21 slots) pairs slot-for-slot with PC 0x00535cac -- own overrides at 0 (~, ??_G 0x004b3330), 6 UpdateObject
// and 20 GetObjectSize; the rest are cObject's. Real ctor (PC 0x004b3??..0x004b3318, ret 4) not yet written.
struct cOverlayManager : cObject {
    char             _unk58[0x70d8 - 0x58]; // +0x00058  overlay bank + node pool (not reached by a reconstructed body)
    sOverlayNode    *overlayFree;          // +0x070d8  free list (layer -1)
    sOverlayNode    *overlayLayers[16];    // +0x070dc  per-layer lists (ends 0x711c)
    cTextString      textBank[200];        // +0x0711c  stride 0x254 (UpdateObject); ends 0x242bc
    char             _pad1[0x248fc - 0x242bc];
    sTextStringNode *textFree;             // +0x248fc  free list (layer -1)
    sTextStringNode *textLayers[16];       // +0x24900  per-layer lists (ends 0x24940)
    int              numLayersOnTop;       // +0x24940  (SetNumLayersOnTop)
    int              field_24944;          // +0x24944  (unread here)
    cLocalisationStringsManager *locMgr;   // +0x24948  (Register/UnregisterLocalisationManager)
    cSpecialCharManager *specialMgr;       // +0x2494c  (RegisterSpecialCharManager)

    cTextString *GetTextString(const sTextStringProps &props, int slot);  // 0x004b3470
    cOverlay  *GetOverlay(const sOverlayProps &props);                  // 0x004b33b0
    // ORACLE NAMES (LR2.MAP, Overlay.cpp), corrected 2026-07-31 -- both were carrying the invented
    // ReLayoutItem/ReLayoutText. Note both take the item by CONST pointer:
    //   UpdateOverlayLists__15cOverlayManagerFPC8cOverlayii      (PS2 0x0022E0C0)
    //   UpdateTextStringLists__15cOverlayManagerFPC11cTextStringii (PS2 0x0022E1F0)
    void UpdateOverlayLists(const cOverlay *ov, int oldLayer, int newLayer);        // 0x004b33f0
    void UpdateTextStringLists(const cTextString *ts, int oldLayer, int newLayer);  // 0x004b34b0
    void SetNumLayersOnTop(int n);                                     // 0x004b3530
    void RenderOverlay(int onTop);                                     // 0x004b3540 (PS2 RenderOverlay__15cOverlayManagerFi 0x0022e2d0)
    void RegisterLocalisationManager(cLocalisationStringsManager *m);   // 0x004b3880
    void UnregisterLocalisationManager(cLocalisationStringsManager *m); // 0x004b3890
    void RegisterSpecialCharManager(cSpecialCharManager *m);           // 0x004b38b0
    virtual int  GetObjectSize();                                      // slot 20  0x004b3320 (ret 0x24950)
    // 0x004b3370 (vtable slot 6; PS2 UpdateObject__15cOverlayManagerFf 0x0022df00) -- tick every ACTIVE
    // entry in the 200-slot cTextString bank at +0x711c. The bank's stride IS sizeof(cTextString) = 0x254,
    // which is how the element type is known: GetStringHeight/GetStringBounds already reach a float at
    // +0x250, so the class runs to 0x254. The bank sits directly after the overlay free-list head @+0x70d8
    // and the 16 per-layer heads @+0x70dc..+0x711b.
    virtual int  UpdateObject(float dt);                               // slot 6
};

// Layout guards (2026-11-30). Negative array size = the VC6-era static assert; header-only, no code.
#include <stddef.h>
typedef char _chk_ovl_tex_rect[(sizeof(cTextureRect) == 0x14 && offsetof(sOverlayProps, textureRect) == 0x2c) ? 1 : -1];
typedef char _chk_ovl_ts_size [(sizeof(cTextString) == 0x254) ? 1 : -1];
typedef char _chk_ovl_ts_props[(offsetof(cTextString, props) == 0x208 && offsetof(cTextString, scalingEnabled) == 0x238) ? 1 : -1];
typedef char _chk_ovl_ov_size [(sizeof(cOverlay) == 0x58) ? 1 : -1];
typedef char _chk_ovl_ov_flds [(offsetof(cOverlay, colour) == 0x2c && offsetof(cOverlay, texPage) == 0x30 &&
                                offsetof(cOverlay, angle) == 0x44 && offsetof(cOverlay, flags4c) == 0x4c &&
                                offsetof(cOverlay, layer) == 0x54) ? 1 : -1];
typedef char _chk_ovl_mgr_size[(sizeof(cOverlayManager) == 0x24950) ? 1 : -1];
typedef char _chk_ovl_mgr_flds[(offsetof(cOverlayManager, textBank) == 0x711c &&
                                offsetof(cOverlayManager, textFree) == 0x248fc &&
                                offsetof(cOverlayManager, specialMgr) == 0x2494c) ? 1 : -1];

// The singleton (LR2.MAP `gOverlayManager`, .bss, Overlay.cpp, 0x24950 B). Declared HERE, its compiland's
// header (Rule 9); BuilderCommon.h / DemoMode.h / MenuItems.h carried copies until 16.12.2026.
extern cOverlayManager gOverlayManager;   // 0x00655228

// Overlay.cpp scratch buffers and .rdata floats [inferred names].
extern unsigned short gTextScratchW[];       // 0x00654e20
extern unsigned short gCatScratchW[];        // 0x00654c20
extern unsigned short g_scratchW655020[];    // 0x00655020
extern float g_pi535c94;         // 0x00535c94 = 3.14159274f   [UNNAMED pool -- address-based name]
extern float g_95_0f535d04;      // 0x00535d04 = 95.0f          [UNNAMED pool -- address-based name]
extern float g_160_0f535d00;     // 0x00535d00 = 160.0f         [UNNAMED pool -- address-based name]

#endif // LR2_OVERLAY_H
