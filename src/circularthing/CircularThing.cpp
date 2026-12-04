// Circular Thing.cpp — cCircularThing (radial icon selector for the front-end menus). PS2 twin
// Circular Thing.cpp / cCircularThing. Backend base. See include/CircularThing.h for the layout.

#include "CircularThing.h"
#include <string.h>
#include <math.h>
#include "PoolConstants.h"  // g_pi52fa20
#include "Overlay.h"   // cOverlay::Free (0x4b2e00) — the elements of the four overlay arrays
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)

// The overlay/text-string manager singleton (gOverlayMgr @0x00655228; see Overlay.h). Declared locally
// so this TU does not force a spine edit to Overlay.h. GrabOverlays claims its icon overlays through it.
extern cOverlayManager gOverlayMgr;   // 0x00655228

// The cMENU manager singleton POINTER at 0x005544a8 (NOT the secondary manager @0x00554470). Update reads
// the currently-selected menu (+0x1a0) and the selection index (+0x198) from it. Same name/type as
// DemoMode.h / MenuBox.h / NameEntry.cpp use. Declared TU-locally to avoid a spine edit.
// g_menuManager: storage is a cGameManager member -- reached as gTheGameManager.<member> (split-variable fix 2026-12-04)

// File-scope FP pool constants Update loads by name (declared TU-locally; the OG folds none of these, so
// each must be its own memory operand rather than a compile-time literal). Addresses in the comment.
extern float g_pt5_52fa2c;     // 0x0052fa2c  (= 0.5f)  cross-fade duration
extern float g_255_52f89c;        // 0x0052f89c  (= 255.0f)
extern float g_neg1_52f2d4;      // 0x0052f2d4  (= -1.0f)
extern float g_pt01_52f3bc;         // 0x0052f3bc  (= 0.01f)  spin epsilon (one definition: src/data/PoolConstants.cpp)
extern float g_ctRound52f8a0;       // 0x0052f8a0  (= 0.49999f) round-nearest bias
extern float g_pt30000001_52fa48;   // 0x0052fa48  (= 0.3f)  pulse half-duration
extern float g_1pt10000002_52fa4c;  // 0x0052fa4c  (= 1.1f)  pulse peak scale
float g_ctSpinSpeed55e650 = 0.0f;   // 0x0055e650  (= 4.712389f = 1.5*PI)  spin rate
// THE SEVEN FILE-SCOPE sPoint TABLES. All seven are ORACLE-NAMED (LR2.MAP lists Pos/Size/
// IconSize/CentreOffset/XAxis/YAxis/ShadowOffsetMult as objects of Circular Thing.cpp, and PS2
// keeps them in .rodata), and this compiland defines them. But on PC they are NOT constants:
// every one of the seven slots sits in .data (0x0055e610..0x0055e64c) and reads 0x00000000 in the
// image, and each has WRITE cross-references -- a run of MSVC STATIC-INITIALISER STUBS in
// 0x004120c0..0x004122c4, just below the 0x004122d0 method cluster this TU models, one stub per
// table, each computing it from the FP pool constants and storing the result (e.g. 0x004120fc
// stores 0x3ed9999a = 0.425016f to Pos.x; 0x004122b0/0x004122ba store 0x3c75c28f/0x3d23d70a into
// ShadowOffsetMult; Pos 0x004120fc+0x00412106, Size 0x0041212c+0x0041213e, XAxis 0x004121dc+
// 0x004121ee, CentreOffset 0x004121a0+0x004121aa, YAxis 0x0041221c+0x0041222e, IconSize from
// 0x0041216c). So a plain (zero-initialised) definition IS the OG load-time image, and folding the
// stub-computed numbers into the declaration would be a fabrication.
// TODO: the stubs themselves are unreconstructed functions (they are the writer of every value here);
// until they land, CalcIconPos/GrabOverlays/SetUpFadeIcons read zeros, exactly as the exe does
// before the CRT global-constructor chain has run. Their bodies + the runtime values each one writes
// are now evidenced in docs/evidence/circularthing/evidence-sinit-stubs.md (10 stubs, __xt entries
// 0x0053d110..0x0053d134, reached entry 0x0051a33b -> do_cinit 0x0051b175 -> _initterm 0x0051b27b):
// Pos (0.425016, 0.554), Size (0.684, 0.703), ShadowOffsetMult (0.015, 0.04), XAxis (0.642788, 0.766)
// = 1.0f*sin40 / 1.0f*cos40, CentreOffset (0.0205, -0.0169), YAxis (0.766, -0.642788), IconSize
// (0.125, 0.167). The same run also writes an unnamed sPoint at 0x0055e638 = (2*PI, PI/2) [name
// UNATTESTED -- no LR2.MAP entry, so it stays undefined here] and g_ctSpinSpeed55e650 = 1.5*PI.
sPoint CircularThingPos;               // 0x0055e610
sPoint CircularThingSize;              // 0x0055e618
sPoint CircularThingShadowOffsetMult;  // 0x0055e620
sPoint CircularThingXAxis;             // 0x0055e628
sPoint CircularThingCentreOffset;      // 0x0055e630
sPoint CircularThingYAxis;             // 0x0055e640
sPoint CircularThingIconSize;          // 0x0055e648


// cCircularThing::ReturnOverlays(int,int,int)  (OG 0x004126e0, 0x8b bytes; PS2 0x00317af0) — hand the
// icon overlays back to the overlay manager. The first flag releases the two 7th elements (b[6]@+0x34,
// a[6]@+0x18); then indices 5..0 are walked DOWN, releasing d[i]/c[i] under the third flag and
// b[i]/a[i] under the second. Each slot is null-guarded and cleared after Free().
// Body-confirmed vs PS2 0x317af0 (identical flag/array pairing and walk direction).
void cCircularThing::ReturnOverlays(int a, int b, int c)
{
    if (a != 0) {
        if (this->b[6] != 0) {
            this->b[6]->Free();
            this->b[6] = 0;
        }
        if (this->a[6] != 0) {
            this->a[6]->Free();
            this->a[6] = 0;
        }
    }
    // Indices 5..0 walked DOWN. MSVC strength-reduces the four indexed arrays to ONE moving pointer
    // (d/c/b/a = p[6]/p[0]/p[-7]/p[-14] off &c[i]) -- the OG shape; no hand-written pointer walk needed.
    int i = 5;
    do {
        if (c != 0) {
            if (this->d[i] != 0) {
                this->d[i]->Free();
                this->d[i] = 0;
            }
            if (this->c[i] != 0) {
                this->c[i]->Free();
                this->c[i] = 0;
            }
        }
        if (b != 0) {
            if (this->b[i] != 0) {
                this->b[i]->Free();
                this->b[i] = 0;
            }
            if (this->a[i] != 0) {
                this->a[i]->Free();
                this->a[i] = 0;
            }
        }
        i = i - 1;
    } while (i >= 0);
}

// cCircularThing::cCircularThing()  (OG 0x004122d0, 0x2e bytes; PS2 0x00317550) — zero the four index
// arrays in two paired loops: a[7] with b[7] (@+0/+0x1c), then c[6] with d[6] (@+0x38/+0x50).
// Body-confirmed vs PS2 0x317550 (identical loop pairing and counts).
cCircularThing::cCircularThing()
{
    int i;
    for (i = 0; i < 7; i++) {
        a[i] = 0;
        b[i] = 0;
    }
    for (i = 0; i < 6; i++) {
        c[i] = 0;
        d[i] = 0;
    }
}

// cCircularThing::Initialise()  (OG 0x00412300, 0x53 bytes; PS2 0x003175a0) — reset the state block
// (@+0x80..+0x94 = 0, the two selection indices @+0x98/+0x9c = -1, @+0xa0/+0xa4 = 0) and set every
// element of the float array @+0x68 to -1.0f. Body-confirmed vs PS2 0x3175a0.
void cCircularThing::Initialise()
{
    m_texturesLoaded = 0;
    m_on = 0;
    m_iconCount = 0;
    m_prevIconCount = 0;
    m_angle = 0.0f;
    m_targetAngle = 0.0f;
    m_menu = -1;
    m_highlight = -1;
    m_pulseTimer = 0.0f;
    m_fading = 0;
    for (int i = 0; i < 6; i++)
        e[i] = -1.0f;
}

// cCircularThing::SwitchOnOff(int)  (OG 0x00412f20, 0x48 bytes; PS2 0x003185e0) — store the on/off flag
// @+0x84; when switching OFF, hand every overlay back (ReturnOverlays(1,1,1)) and clear the selection
// state (@+0xa4 = 0, @+0x98 = -1, @+0x88/+0x8c = 0). Body-confirmed vs PS2 0x3185e0.
void cCircularThing::SwitchOnOff(int on)
{
    m_on = on;
    if (on == 0) {
        ReturnOverlays(1, 1, 1);
        m_fading = 0;
        m_menu = -1;
        m_iconCount = 0;
        m_prevIconCount = 0;
    }
}

// cCircularThing::ShutDown()  (OG 0x00412360, 0x2f bytes; PS2 0x00317600) — return all overlays, then, if this
// widget still owns its secondary textures (@+0x80), ask the overlay-texture manager to drop them and clear the
// flag.
void cCircularThing::ShutDown()
{
    ReturnOverlays(1, 1, 1);
    if (m_texturesLoaded != 0) {
        gTheGameManager.m_overlayTextureMgr->RemoveSecondaryCircularThingTextures();
        m_texturesLoaded = 0;
    }
}

// cCircularThing::Begin()  (OG 0x00412390, 0x20 bytes; PS2 0x00317650) — first activation only (guarded by the
// @+0x80 flag): set the flag and tail-call the overlay-texture manager to load this widget's secondary textures.
void cCircularThing::Begin()
{
    if (m_texturesLoaded == 0) {
        m_texturesLoaded = 1;
        gTheGameManager.m_overlayTextureMgr->LoadSecondaryCircularThingTextures();
    }
}

// cCircularThing::End()  (OG 0x004123b0, 0x2f bytes; PS2 0x00317690) — return all overlays, then, if this widget
// owns its secondary textures (@+0x80), clear the flag and drop the textures. (Same as ShutDown but clears the
// flag BEFORE the drop.)
void cCircularThing::End()
{
    ReturnOverlays(1, 1, 1);
    if (m_texturesLoaded != 0) {
        m_texturesLoaded = 0;
        gTheGameManager.m_overlayTextureMgr->RemoveSecondaryCircularThingTextures();
    }
}

// ---------------------------------------------------------------------------------------------
// cCircularThing::SetUpIconsForMenu(eMenuType menu)  (OG 0x00412f70, 0x201 bytes; PS2
// SetUpIconsForMenu__14cCircularThingF9eMenuTypeF @0x318630) -- body-confirmed against the twin.
//
// Choose which icons the radial selector shows for a given menu, spread them evenly around the circle,
// then re-grab the overlays and stamp each icon's texture rectangle onto its overlay pair.
//
// Slots left at -1 are unused: they get angle -1.0f as a sentinel and are SKIPPED when spacing the rest,
// which is what `i - skipped` does -- the visible icons stay evenly spaced no matter which slots are holes.
//
// NB THE PC BUILD DIFFERS FROM THE PS2 TWIN for menu 1: the PC shows SIX icons (count 6, including 0x10b)
// where the twin shows five (count 5, no 0x10b). PC behaviour is final for the PC deliverable.
int cCircularThing::SetUpIconsForMenu(int menu)
{
    char *t = (char *)this;
    int count = 0;

    int ids[6];
    memset(ids, -1, 6 * sizeof(int));

    switch (menu) {
    case 1:
        ids[0] = 0xfa;
        ids[1] = 0xfb;
        ids[2] = 0xfc;
        ids[3] = 0xfd;
        ids[4] = 0xfe;
        ids[5] = 0x10b;
        count = 6;
        break;
    case 2:
        count = 6;
        ids[0] = 0xff;
        ids[1] = 0x100;
        ids[2] = 0x101;
        ids[3] = 0x102;
        ids[4] = 0x103;
        ids[5] = 0x10b;
        break;
    case 0x13:
    case 0x15:
        count = 4;
        ids[0] = 0x100;
        ids[1] = 0x105;
        ids[2] = 0x104;
        ids[5] = 0x10b;
        break;
    case 0x1b:
        count = 6;
        ids[0] = 0x106;
        ids[1] = 0x108;
        ids[2] = 0x109;
        ids[3] = 0x107;
        ids[4] = 0x10a;
        ids[5] = 0x10b;
        break;
    }

    int skipped = 0;
    int *id = ids;
    float *angle = (float *)(t + 0x68);
    for (int i = 0; i < 6; i++) {
        if (*id == -1) {
            skipped++;
            *angle = -1.0f;
        } else {
            *angle = ((g_pi52fa20 + g_pi52fa20) / (float)count) * (float)(i - skipped);
        }
        id++;
        angle++;
    }

    ReturnOverlays(0, 1, 0);
    GrabOverlays(0);

    char *tbl = (char *)gTheGameManager.m_overlayTextureMgr;
    int *slot = (int *)t;
    int *cur = ids;
    for (int j = 6; j != 0; j--) {
        if (((float *)slot)[0x1a] != -1.0f) {
            if (slot[0] != 0) {
                int *src = (int *)(tbl + 4 + *cur * 0x14);
                int *dst = (int *)(slot[0] + 0x30);
                for (int k = 5; k != 0; k--) {
                    *dst = *src;
                    src++;
                    dst++;
                }
            }
            if (slot[7] != 0) {
                int *src = (int *)(tbl + 4 + *cur * 0x14);
                int *dst = (int *)(slot[7] + 0x30);
                for (int k = 5; k != 0; k--) {
                    *dst = *src;
                    src++;
                    dst++;
                }
            }
            if (slot[0] != 0) {
                sPoint pos;
                pos.x = 0.5f;
                pos.y = 0.5f;
                ((cOverlay *)slot[0])->SetPosition(pos);
                sPoint size;
                size.x = 0.2f;
                size.y = 0.2f;
                ((cOverlay *)slot[0])->SetSize(size);
            }
        }
        slot++;
        cur++;
    }
    return count;
}

// ---------------------------------------------------------------------------------------------
// cCircularThing::CalcIconPos(float angle, sPoint &outPos, float &outScale)  (OG 0x00412ca0, 0x12b bytes;
// PS2 CalcIconPos__14cCircularThingFfR6sPointRf) -- body-confirmed against the twin.
//
// Map an angle around the ring to a screen position and a scale. The angle is first wrapped into
// [0, 2*PI) by repeated add/subtract (not fmod), then two sines of it drive a 2D basis:
//   pos = (XAxis * sin(a + phase - PI/2) + YAxis * -(sin(a + phase) * squash)) * radius
//       + CircularThingPos + CircularThingCentreOffset
// sin(a - PI/2) is -cos(a), so the first term is the horizontal sweep and the second the (squashed)
// vertical one -- the ring is drawn as a flattened ellipse seen at an angle.
//
// The scale keys off cos(a) = sin(a + PI/2): icons at the FRONT of the ring (cos > 0) grow by one gain,
// icons BEHIND it by another, so the near side reads as closer.
//
// The PC body never touches `this`.
void cCircularThing::CalcIconPos(float angle, sPoint &outPos, float &outScale)
{
    float twoPi = g_pi52fa20 + g_pi52fa20;
    if (angle < g_zero52f2f0) {
        do {
            angle = angle + twoPi;
        } while (angle < g_zero52f2f0);
    }
    if (twoPi < angle) {
        do {
            angle = angle - twoPi;
        } while (twoPi < angle);
    }

    float u = (float)sin((angle + g_ctPhase55e63c) - g_pi52fa20 * g_half52f408);
    float v = (float)sin(angle + g_ctPhase55e63c);

    outPos.x = (CircularThingXAxis.x * u
                + CircularThingYAxis.x * -(v * g_ctSquash52fa3c)) * g_ctRadius52fa38;
    outPos.y = (CircularThingXAxis.y * u
                + CircularThingYAxis.y * -(v * g_ctSquash52fa3c)) * g_ctRadius52fa38;
    outPos.x = CircularThingPos.x + outPos.x;
    outPos.y = CircularThingPos.y + outPos.y;
    outPos.x = CircularThingCentreOffset.x + outPos.x;
    outPos.y = CircularThingCentreOffset.y + outPos.y;

    float w = (float)sin(g_pi52fa20 * g_half52f408 + angle);
    if (g_zero52f2f0 < w) {
        outScale = g_ctScaleUp52fa40 * w + g_one52f2d0;
        return;
    }
    outScale = g_ctScaleDn52fa44 * w + g_one52f2d0;
}

// ---------------------------------------------------------------------------------------------
// cCircularThing::SetUpFadeIcons(eMenuType menu)  (OG 0x00412dd0, 0x142 bytes; PS2
// SetUpFadeIcons__14cCircularThingF9eMenuType @0x00318440) -- body-confirmed against the twin.
//
// Build the fade-OUT icon set for the OLD menu when a menu change starts: grab a fresh overlay set
// (GrabOverlays(1) -> the c[]/d[] arrays), then for every still-visible slot (angle e[i] >= 0) copy the
// live a[i] icon's size/position/texture onto its c[i] fade twin, and place a half-size-offset shadow
// d[i] behind it (offset by CircularThingShadowOffsetMult * size). The two overlay pairs get the SAME
// five-dword texture rectangle (a[i]+0x30) as the on-screen icon so the cross-fade looks seamless.
//
// The OG walks a SINGLE base pointer at &c[0] (+0x38), reaching a[i]=p[-0xe], c[i]=p[0], d[i]=p[6],
// e[i]=p[0xc], down-counting from 6 -- the same one-register walk as ReturnOverlays.
void cCircularThing::SetUpFadeIcons(int menu)
{
    if (menu == -1)
        return;
    GrabOverlays(1);

    int *p = (int *)((char *)this + 0x38);   // &c[0]
    int n = 6;
    do {
        if (*(float *)(p + 0xc) >= g_zero52f2f0) {   // e[i] >= 0 -- slot is visible
            sPoint size;
            ((cOverlay *)p[-0xe])->GetSize(size);
            ((cOverlay *)p[0])->SetSize(size);

            sPoint half = size;
            half.x = size.x * g_half52f408;
            half.y = size.y * g_half52f408;
            sPoint pos;
            pos.x = *(float *)(p[-0xe] + 4) + half.x;
            pos.y = *(float *)(p[-0xe] + 8) + half.y;
            ((cOverlay *)p[0])->SetPosition(pos);

            memcpy((void *)(p[0] + 0x30), (void *)(p[-0xe] + 0x30), 20);

            ((cOverlay *)p[6])->SetSize(size);
            sPoint shadow = size;
            shadow.x = CircularThingShadowOffsetMult.x * size.x;
            shadow.y = CircularThingShadowOffsetMult.y * size.y;
            pos.x = pos.x + shadow.x;
            pos.y = pos.y + shadow.y;
            ((cOverlay *)p[6])->SetPosition(pos);

            memcpy((void *)(p[6] + 0x30), (void *)(p[-0xe] + 0x30), 20);
        }
        p = p + 1;
        n = n - 1;
    } while (n != 0);
}

// ---------------------------------------------------------------------------------------------
// cCircularThing::GrabOverlays(int which)  (OG 0x004123e0, 0x2f1 bytes; PS2 GrabOverlays__14cCircularThingFi
// @0x003176e0) -- body-confirmed against the twin, call for call.
//
// Claim the radial selector's overlays from the overlay manager. A local sOverlayProps is built once
// (size 1x1, layer/flag fields 7/1, a -1 sentinel at f[10]) and handed to GetOverlay for every slot.
// For each of the 6 slots whose angle e[i] (@+0x68) is >= 0, grab TWO overlays at CircularThingIconSize and
// give the second (the drop shadow) colour (0,0,0,0x80): which==0 fills a[i] (@+0x00, layer 4) and b[i]
// (@+0x1c, layer 3); otherwise c[i] (@+0x38, layer 4) and d[i] (@+0x50, layer 3). The shadow SetColour is
// tail-merged across both arms (ecx = whichever shadow overlay the arm last touched).
// Then, only when which==0 and at least one slot filled, the CENTRE pair is grabbed into the SEVENTH
// elements a[6] (@+0x18, layer 2) and b[6] (@+0x34, layer 1): a[6] sits at CircularThingPos / CircularThingSize,
// b[6] the shadow at CircularThingPos + CircularThingSize*CircularThingShadowOffsetMult (component-wise), also
// (0,0,0,0x80). Both copy five dwords of texture rectangle from g_overlayTexMgr+0x1378.
//
// The OG walks a single base pointer at &d[0] (this+0x50): e[i]=p[6], a[i]=p[-0x14], b[i]=p[-0xd], c[i]=p[-6],
// d[i]=p[0], down-counting from 6.
void cCircularThing::GrabOverlays(int which)
{
    char *texmgr = (char *)gTheGameManager.m_overlayTextureMgr;   // holds the +0x1378 centre-icon texture rectangle

    sOverlayProps props;
    props.f[0] = 0.0f;
    props.f[1] = 0.0f;
    props.f[2] = 0.0f;
    props.f[3] = 0.0f;
    props.f[4] = 0.0f;
    props.f[5] = 0.0f;
    props.f[6] = 1.0f;
    props.f[7] = 1.0f;
    props.f[8] = 0.0f;
    props.f[9] = 0.0f;
    *(int *)&props.f[10] = -1;
    props.f[11] = 0.0f;
    props.f[12] = 0.0f;
    props.f[13] = 0.0f;
    props.f[14] = 0.0f;
    props.f[15] = 0.0f;
    props.f[16] = 0.0f;
    *(int *)&props.f[17] = 7;
    *(int *)&props.f[18] = 1;
    props.f[19] = 0.0f;
    props.layer = 0;

    int filled = 0;
    int *p = (int *)((char *)this + 0x50);   // &d[0]; e[i] = p[6]
    int n = 6;
    do {
        if (*(float *)(p + 6) >= g_zero52f2f0) {   // e[i] >= 0 -- slot is visible
            cOverlay *shadow;
            cBGRA col;
            if (which == 0) {
                p[-0x14] = (int)gOverlayMgr.GetOverlay(props);   // a[i], front
                ((cOverlay *)p[-0x14])->SetLayer(4);
                ((cOverlay *)p[-0x14])->SetSize(CircularThingIconSize);
                p[-0xd] = (int)gOverlayMgr.GetOverlay(props);    // b[i], shadow
                ((cOverlay *)p[-0xd])->SetLayer(3);
                ((cOverlay *)p[-0xd])->SetSize(CircularThingIconSize);
                shadow = (cOverlay *)p[-0xd];
                *(float *)&col = -0.0f;   // (0,0,0,0x80) materialised as one -0.0f dword
            } else {
                p[-6] = (int)gOverlayMgr.GetOverlay(props);      // c[i], front
                ((cOverlay *)p[-6])->SetLayer(4);
                ((cOverlay *)p[-6])->SetSize(CircularThingIconSize);
                p[0] = (int)gOverlayMgr.GetOverlay(props);       // d[i], shadow
                ((cOverlay *)p[0])->SetLayer(3);
                ((cOverlay *)p[0])->SetSize(CircularThingIconSize);
                shadow = (cOverlay *)p[0];
                col.b = 0;
                col.g = 0;
                col.r = 0;
                col.a = 0x80;
            }
            shadow->SetColour(col);
            filled = filled + 1;
        }
        p = p + 1;
        n = n - 1;
    } while (n != 0);

    if (which == 0 && filled > 0) {
        *(int *)&props.f[17] = 1;   // centre pair uses flag 1, not 7
        if (*(int *)((char *)this + 0x18) == 0) {   // a[6]
            *(int *)((char *)this + 0x18) = (int)gOverlayMgr.GetOverlay(props);
            ((cOverlay *)*(int *)((char *)this + 0x18))->SetLayer(2);
            ((cOverlay *)*(int *)((char *)this + 0x18))->SetPosition(CircularThingPos);
            ((cOverlay *)*(int *)((char *)this + 0x18))->SetSize(CircularThingSize);
            memcpy((void *)(*(int *)((char *)this + 0x18) + 0x30), texmgr + 0x1378, 20);
        }
        if (*(int *)((char *)this + 0x34) == 0) {   // b[6], centre shadow
            *(int *)((char *)this + 0x34) = (int)gOverlayMgr.GetOverlay(props);
            ((cOverlay *)*(int *)((char *)this + 0x34))->SetLayer(1);
            sPoint pos;
            pos.x = CircularThingPos.x + CircularThingSize.x * CircularThingShadowOffsetMult.x;
            pos.y = CircularThingPos.y + CircularThingSize.y * CircularThingShadowOffsetMult.y;
            ((cOverlay *)*(int *)((char *)this + 0x34))->SetPosition(pos);
            ((cOverlay *)*(int *)((char *)this + 0x34))->SetSize(CircularThingSize);
            cBGRA col;
            col.b = 0;
            col.g = 0;
            col.r = 0;
            col.a = 0x80;
            ((cOverlay *)*(int *)((char *)this + 0x34))->SetColour(col);
            memcpy((void *)(*(int *)((char *)this + 0x34) + 0x30), texmgr + 0x1378, 20);
        }
    }
}

// ---------------------------------------------------------------------------------------------
// cCircularThing::Update(float dt)  (OG 0x00412770, 0x528 bytes; PS2 Update__14cCircularThingFf @0x00317bf0)
// -- body-confirmed against the twin.
//
// Drive the radial selector each frame: detect a menu change, run the cross-fade of the old icon set,
// spin the ring toward the selected icon by the shorter way round, then place/scale/fade every icon and
// its shadow. Gated on the on/off flag (+0x84) and the active flag (+0x80).
//
// State fields (all dword @this+off): +0x88 count, +0x8c old count, +0x90 current angle, +0x94 target
// angle, +0x98 current menu, +0x9c pulsing-icon index, +0xa0 pulse timer, +0xa4 fade-active flag,
// +0xa8 fade timer; e[i] = +0x68 + i*4. Overlays: a[i]=+0x00, b[i]=+0x1c, c[i]=+0x38, d[i]=+0x50,
// centre a[6]=+0x18, b[6]=+0x34. Menu + selection come from the cMENU manager singleton (g_menuManager).
//
// This is the TU's largest function (1320B) and it floors: x87 angle wrapping, an fistp-rounded alpha
// ramp, and byte alpha arithmetic (`~x` = -x-1, then `>>1` for each shadow) put it in the large-fn FP
// class where byte-matching is not reachable. Reconstructed for functional equivalence.
void cCircularThing::Update(float dt)
{
    if (*(int *)((char *)this + 0x84) != 0 && *(int *)((char *)this + 0x80) != 0) {
        char *mm = ((char *)gTheGameManager.m_menuMgr);
        int newMenu = *(int *)(mm + 0x1a0);
        int sel;
        if (*(int *)(mm + 0x198) == 0)
            sel = -1;
        else
            sel = *(int *)(mm + (*(int *)(mm + 0x198) * 5 + 0x14) * 4);

        int cur = sel;
        if (newMenu != *(int *)((char *)this + 0x98)) {
            *(int *)((char *)this + 0xa4) = 1;
            *(float *)((char *)this + 0xa8) = g_pt5_52fa2c;
            SetUpFadeIcons(*(int *)((char *)this + 0x98));
            *(int *)((char *)this + 0x8c) = *(int *)((char *)this + 0x88);
            *(int *)((char *)this + 0x88) = SetUpIconsForMenu(newMenu);
            *(int *)((char *)this + 0x90) = *(int *)((char *)this + 0x68 + cur * 4);
            *(int *)((char *)this + 0xa0) = 0;
            *(int *)((char *)this + 0x98) = newMenu;
        }

        unsigned char fadeAlpha = 0;
        int alpha = 0;
        if (*(int *)((char *)this + 0xa4) != 0) {   // cross-fade running
            float ft = *(float *)((char *)this + 0xa8) - dt;
            *(float *)((char *)this + 0xa8) = ft;
            if (ft <= g_zero52f2f0) {
                *(int *)((char *)this + 0xa4) = 0;
                ReturnOverlays(*(int *)((char *)this + 0x88) == 0, 0, 1);
            }
            float r = (g_one52f2d0 / g_pt5_52fa2c) * *(float *)((char *)this + 0xa8) * g_255_52f89c;
            if (r > g_zero52f2f0)
                r = r + g_ctRound52f8a0;
            else
                r = r - g_ctRound52f8a0;
            alpha = (int)r;
            fadeAlpha = (unsigned char)alpha;

            int *pp = (int *)((char *)this + 0x50);   // &d[0]; c[i]=pp[-6], d[i]=pp[0]
            int cnt = 6;
            do {
                if (pp[-6] != 0)
                    ((cOverlay *)pp[-6])->SetAlpha((unsigned char)alpha);
                if (pp[0] != 0)
                    ((cOverlay *)pp[0])->SetAlpha(fadeAlpha >> 1);
                pp = pp + 1;
                cnt = cnt - 1;
            } while (cnt != 0);

            cur = sel;
            if (*(int *)((char *)this + 0x8c) > 0 && *(int *)((char *)this + 0x88) == 0) {
                if (*(int *)((char *)this + 0x18) != 0)
                    ((cOverlay *)*(int *)((char *)this + 0x18))->SetAlpha((unsigned char)alpha);
                if (*(int *)((char *)this + 0x34) != 0)
                    ((cOverlay *)*(int *)((char *)this + 0x34))->SetAlpha(fadeAlpha >> 1);
            }
        }

        if (*(int *)((char *)this + 0x88) != 0) {
            int idx = cur;
            if (cur > -1 && cur < 6) {
                float ang = *(float *)((char *)this + 0x68 + cur * 4);
                while (ang < g_zero52f2f0) {
                    idx = idx + 1;
                    if (idx > 5)
                        idx = 0;
                    if (idx == cur)
                        break;
                    ang = *(float *)((char *)this + 0x68 + idx * 4);
                }
                if (*(float *)((char *)this + 0x68 + idx * 4) >= g_zero52f2f0)
                    *(int *)((char *)this + 0x94) = *(int *)((char *)this + 0x68 + idx * 4);
            }

            float diff = *(float *)((char *)this + 0x94) - *(float *)((char *)this + 0x90);
            float ad = (diff < g_zero52f2f0) ? -diff : diff;
            if (g_pi52fa20 < ad)
                ad = (g_pi52fa20 + g_pi52fa20) - ad;
            int spinning;
            if (ad <= g_pt01_52f3bc) {
                spinning = 0;
            } else {
                float step = g_ctSpinSpeed55e650 * dt;
                spinning = 1;
                float as = (step < g_zero52f2f0) ? -step : step;
                if (as <= ad) {
                    float t = *(float *)((char *)this + 0x94);
                    if (t < *(float *)((char *)this + 0x90)) {
                        do {
                            t = g_pi52fa20 + g_pi52fa20 + t;
                        } while (t < *(float *)((char *)this + 0x90));
                    }
                    float dir = g_neg1_52f2d4;
                    if (t - *(float *)((char *)this + 0x90) < g_pi52fa20)
                        dir = g_one52f2d0;
                    float na = dir * step + *(float *)((char *)this + 0x90);
                    *(float *)((char *)this + 0x90) = na;
                    if (na < g_zero52f2f0)
                        *(float *)((char *)this + 0x90) = g_pi52fa20 + g_pi52fa20 + na;
                    if (g_pi52fa20 + g_pi52fa20 < *(float *)((char *)this + 0x90))
                        *(float *)((char *)this + 0x90) = *(float *)((char *)this + 0x90) - (g_pi52fa20 + g_pi52fa20);
                } else {
                    *(int *)((char *)this + 0x90) = *(int *)((char *)this + 0x94);
                }
            }

            float pt = *(float *)((char *)this + 0xa0) - dt;
            *(float *)((char *)this + 0xa0) = pt;
            if (pt <= g_zero52f2f0) {
                if (spinning) {
                    *(int *)((char *)this + 0x9c) = -1;
                    *(int *)((char *)this + 0xa0) = 0;
                } else {
                    *(int *)((char *)this + 0x9c) = idx;
                    *(float *)((char *)this + 0xa0) = g_pt30000001_52fa48 + g_pt30000001_52fa48;
                }
            }

            int i = 0;
            int *pv = (int *)this;   // a[i]=pv[0], b[i]=pv[7], e[i]=pv[0x1a]
            do {
                if (*(float *)(pv + 0x1a) >= g_zero52f2f0) {
                    sPoint pos;
                    CalcIconPos(*(float *)((char *)this + 0x90) - *(float *)(pv + 0x1a), pos, dt);
                    ((cOverlay *)pv[0])->SetPosition(pos);
                    if (i == *(int *)((char *)this + 0x9c)) {
                        float p = *(float *)((char *)this + 0xa0);
                        if (p > g_pt30000001_52fa48)
                            p = (g_pt30000001_52fa48 + g_pt30000001_52fa48) - p;
                        dt = (((g_1pt10000002_52fa4c - g_one52f2d0) / g_pt30000001_52fa48) * p + g_one52f2d0) * dt;
                    }
                    sPoint size;
                    size.x = CircularThingIconSize.x * dt;
                    size.y = CircularThingIconSize.y * dt;
                    ((cOverlay *)pv[0])->SetSize(size);
                    unsigned int a = 0xff;
                    if (*(int *)((char *)this + 0xa4) != 0)
                        a = (0xff - (unsigned int)fadeAlpha) & 0xff;
                    ((cOverlay *)pv[0])->SetAlpha((unsigned char)a);
                    pos.x = pos.x + size.x * CircularThingShadowOffsetMult.x;
                    pos.y = pos.y + size.y * CircularThingShadowOffsetMult.y;
                    ((cOverlay *)pv[7])->SetPosition(pos);
                    ((cOverlay *)pv[7])->SetSize(size);
                    ((cOverlay *)pv[7])->SetAlpha((unsigned char)(a >> 1));
                }
                i = i + 1;
                pv = pv + 1;
            } while (i < 6);

            if (*(int *)((char *)this + 0xa4) != 0 && *(int *)((char *)this + 0x8c) == 0) {
                unsigned char inv = (unsigned char)(-(int)fadeAlpha - 1);
                ((cOverlay *)*(int *)((char *)this + 0x18))->SetAlpha(inv);
                ((cOverlay *)*(int *)((char *)this + 0x34))->SetAlpha(inv >> 1);
                return;
            }
            ((cOverlay *)*(int *)((char *)this + 0x18))->SetAlpha(0xff);
            ((cOverlay *)*(int *)((char *)this + 0x34))->SetAlpha(0x80);
        }
    }
}
