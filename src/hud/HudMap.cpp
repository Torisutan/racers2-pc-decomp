// HUD Map.cpp — cMapMarker (in-race HUD mini-map marker). PS2 twin HUD Map.cpp. Backend base.
// See include/HudMap.h for the anchor + ICF-fold attribution note.

#include "HudMap.h"
#include "MathsConstants.h"
#include "MiniFigConstants.h"
#include "RaceStartConstants.h"

// cMapMarker::GetObjectSize()  (OG 0x0042d260, 6B) — sizeof cMapMarker (vtable slot). PS2 twin
// cMapMarker::GetObjectSize @0x3378b0. `mov eax,imm; ret` is opt/backend-invariant.
// ICF/COMDAT-folded body: cFoyerHotSpot (Hotspots.cpp) folds onto this PC address (identical bytes);
// the linker kept THIS (HUD Map.cpp) copy — the fold body is adjacent to 0x0042d270, which loads the
// "cMapMarker" string @0x0053fb94. CORRECTED 2026-07-31: that neighbour is NOT "the cMapMarker
// positioning method" — it is cHUDManager::CalcMapParameters (body-confirmed against PS2
// CalcMapParameters__11cHUDManagerFv @0x336fd0), which sprintf-formats marker names to look the four
// map-corner objects up by name. The string reference is real; the label was not. cFoyerHotSpot recorded as alias.
// Now the header inline (LR2.MAP multidef): emitted here as the COMDAT of cMapMarker's vtable, which the
// inline cMapMarker ctor inside cRegisterMapMarker::MakeGameObj instantiates.

// cRegisterMapMarker (include/HudMap.h). Its load-time initializer (OG 0x0042d1c0, 0x1a; jmp thunk 0x0042d1b0)
// is the inlined ctor: push the class name (string @0x0053fb94), `mov ecx,<object>`, call the
// cClassRegistration base ctor 0x004bd200, then store this class's vtable (0x005306b4).
cRegisterMapMarker RegisterMapMarker;   // 0x0056bb08 (NAME ATTESTED: PS2 RegisterMapMarker, via pRegisterMapMarker)

#include "Hud.h"          // cHUD + cHUDManager
#include "Point.h"        // sPoint
#include "Maths.h"        // Vector
#include "RaceControl.h"  // cRaceManager *g_raceMgr @0x00554474
#include "RaceData.h"   // sRaceData *gpRaceData @0x0053e3c0 (canonical, PS2-attested layout)
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)
#include "CheckPoint.h"    // cCheckPointSupervisor / cCheckPointObjectInfo -- the entity table
#include "GenMobile.h"     // cGeneralMobile -- its cMobilePhysics base (@+0x58) gives the position
#include "LegoRacer.h"     // cLegoRacer::m_ghostCar / cRacerGhostCar

// cHUD::UpdateMap()  (OG 0x0042d6e0, 0x260; PS2 UpdateMap__4cHUDFv @0x337430) -- reposition and recolour
// this HUD's mini-map blips, one per session racer.
//
// Two entirely separate passes depending on the game mode (@g_quitState.a). In mode 5 the blips track the
// RACERS themselves: each racer's world position (vtable slot 21) is mapped to screen space by
// cHUDManager::CalcMapPosition, offset by HUD-position record 0x3a, and coloured red for this HUD's own
// racer or white otherwise. In every other mode the blips track the race manager's ENTITY table instead
// (@g_raceMgr->+0x64, count +0x138, records +0x140 stride 0x44): a blip is hidden when its racer's +0x11c
// block reports state 2 with a zero head word, otherwise it is shown and -- if the index is within the
// entity table -- positioned from the entity's +0x58 transform sub-object (vtable slot 5), offset by HUD
// record 0x0e, and coloured blue for the tracked entity or white otherwise.
void cHUD::UpdateMap()
{
    // The OG's mode compare FALLS THROUGH into the entity path, so `!= 5` is the source's `if` -- both
    // decompilers print it the other way round.
    if (gTheGameManager.m_gameMode != 5) {
        int i = 0;
        cCheckPointSupervisor *cps = gTheGameManager.m_raceMgr->m_checkPoints;
        if (gpRaceData->m_numRacers > 0) {
            cCheckPointObjectInfo *slot = cps->m_objects;
            do {
                cRacerGhostCar *ghost = gpRaceData->m_racers[i]->m_ghostCar;
                cOverlay *ov = m_overlays[0x12 + i];
                if (ghost == 0 || ghost->m_mode != 2 || ghost->m_state != 0) {
                    ov->SetVisibility(1);
                    cCheckPointObjectInfo *ent = (i >= 0 && i < cps->m_numObjects) ? slot : 0;
                    if (ent != 0) {
                        Vector v = *ent->m_mobile->GetPosition();
                        sPoint pt;
                        manager->CalcMapPosition(v, pt);
                        float *hp = (float *)manager->hudPositions.GetHUDPosition(0xe);
                        pt.x = pt.x + hp[0];
                        pt.y = pt.y + hp[1];
                        ov->SetPosition(pt);
                        if (ent == trackedEntity) {
                            cBGRA c;
                            c.b = 0xff; c.g = 0; c.r = 0; c.a = 0xff;
                            ov->SetColour(c);
                        } else {
                            cBGRA c;
                            c.b = 0xff; c.g = 0xff; c.r = 0xff; c.a = 0xff;
                            ov->SetColour(c);
                        }
                    }
                } else {
                    ov->SetVisibility(0);
                }
                i++;
                slot++;
            } while (i < gpRaceData->m_numRacers);
        }
    } else {
        int i = 0;
        if (gpRaceData->m_numRacers > 0) {
            do {
                Vector v = *gpRaceData->m_racers[i]->GetPosition();   // cLegoRacer slot 21 (+0x54)
                sPoint pt;
                manager->CalcMapPosition(v, pt);
                float *hp = (float *)manager->hudPositions.GetHUDPosition(0x3a);
                pt.x = pt.x + hp[0];
                pt.y = pt.y + hp[1];
                m_overlays[0x12 + i]->SetPosition(pt);
                if (ownerRacer == (void *)gpRaceData->m_racers[i]) {
                    cBGRA c;
                    c.b = 0; c.g = 0; c.r = 0xff; c.a = 0xff;
                    m_overlays[0x12 + i]->SetColour(c);
                } else {
                    cBGRA c;
                    c.b = 0xff; c.g = 0xff; c.r = 0xff; c.a = 0xff;
                    m_overlays[0x12 + i]->SetColour(c);
                }
                i++;
            } while (i < gpRaceData->m_numRacers);
        }
    }
}

#include <stdio.h>    // sprintf
#include <math.h>     // sqrt
#include "Terrain2.h" // cTerrain2::GetPmin / GetPmax

extern cObject *EnsureGetcObject(const String24 &name, int mode, cLayerMask *layer);   // 0x004a37f0

// cHUDManager::CalcMapParameters()  (OG 0x0042d270, 0x371; PS2 CalcMapParameters__11cHUDManagerFv 0x00336fd0)
// -- derive the mini-map transform. The level places up to four cMapMarker objects named "cMapMarker1",
// "cMapMarker2", ...; the ones belonging to this track are filed by their 1-based corner number. Corners
// 1..3 span the map: 1 is the origin, 1->2 one edge and 2->3 the other (the terrain's bounding box stands in
// when a marker is missing). From the two edge lengths and the 1->3 diagonal come the rotation terms
// CalcMapPosition applies; the HUD map box (layout record 0x42, or 0x0f in game mode 5) is then shrunk to
// the edges' aspect, the split-screen layouts squashing or stretching it, and the scales follow.
void cHUDManager::CalcMapParameters()
{
    cMapMarker *corners[4] = { 0, 0, 0, 0 };
    int i = 0;
    int found;

    do {
        char name[24] = "cMapMarker";
        sprintf(name, "cMapMarker%d", i + 1);
        cMapMarker *marker = (cMapMarker *)EnsureGetcObject(String24(name), 0, 0);
        if (marker && marker->m_track == gpRaceData->m_track)
            corners[marker->m_corner - 1] = marker;
        i++;
        if (i >= 20)
            break;
        found = 1;
        for (int j = 0; j < 4; j++) {
            if (!corners[j]) {
                found = 0;
                break;
            }
        }
    } while (!found);

    Vector c1, c2, c3;
    c1.x = 0.0f; c1.z = 0.0f;
    c2.x = 1.0f; c2.z = 1.0f;
    c3.x = 2.0f; c3.z = 2.0f;
    cTerrain2 *terrain = (cTerrain2 *)gpRaceData->m_terrain;
    if (terrain) {
        c1 = terrain->GetPmin();
        c3 = terrain->GetPmax();
        c2.x = c1.x;
        c2.z = c3.z;
    }
    if (corners[0])
        c1 = corners[0]->m_position;
    if (corners[1])
        c2 = corners[1]->m_position;
    if (corners[2])
        c3 = corners[2]->m_position;

    // flatten onto the map plane
    c1.y = 0.0f;
    c2.y = 0.0f;
    c3.y = 0.0f;
    m_mapOriginX = c1.x;
    m_mapOriginZ = c1.z;

    // The two edge lengths. The OG's sqrt sequences end `fsqrt; fstp st(3); fstp st(0); fstp st(0)` and spill
    // edge.z (`fst`) before squaring it -- the shape of an INLINED Vector::GetLength() on a fresh temporary
    // each, i.e. the source most likely read `(c3 - c2).GetLength()`. Here GetLength is the out-of-line
    // 0x004403a0 (LegoCarBricks / LegoWheel / Minifigs call it), and Maths.h has no binary operator-, so
    // both are spelled out; the residue (that shuffle and the spill) is the accepted floor.
    Vector edge = c3;
    edge -= c2;
    float width = (float)sqrt(edge.x * edge.x + edge.y * edge.y + edge.z * edge.z);
    Vector edge2 = c1;
    edge2 -= c2;
    float height = (float)sqrt(edge2.x * edge2.x + edge2.y * edge2.y + edge2.z * edge2.z);

    float dx = c3.x - c1.x;
    float dz = c3.z - c1.z;
    float invDiag = 1.0f / (dx * dx + dz * dz);
    m_mapRotA = (dx * width - dz * height) * invDiag;
    m_mapRotB = (dz * width + dx * height) * invDiag;

    float aspect = height / width;
    // One lookup + copy per branch, as the PS2 twin has it; VC6 merges the tails into one call.
    if (gTheGameManager.m_gameMode != 5) {
        sHUDPosition *box = hudPositions.GetHUDPosition(0x0f);
        m_mapWidth = box->x;
        m_mapHeight = box->y;
    } else {
        sHUDPosition *box = hudPositions.GetHUDPosition(0x42);
        m_mapWidth = box->x;
        m_mapHeight = box->y;
    }

    float boxAspect = m_mapHeight / m_mapWidth;
    float squash = 0.75f;
    if (gpRaceData->m_viewportLayout == 1)
        squash *= 0.5f;
    else if (gpRaceData->m_viewportLayout == 2)
        squash *= 2.0f;
    if (squash * boxAspect < aspect)
        m_mapWidth = squash * m_mapHeight / aspect;
    else
        m_mapHeight = aspect * m_mapWidth / squash;

    m_mapScaleX = m_mapWidth / width;
    m_mapScaleY = m_mapHeight / height;
}

#include "PoolConstants.h"   // g_zero52f2f0 / g_half52f408 (the shared 0.0f / 0.5f pool slots)

// cHUDManager::CalcMapPosition(Vector&,sPoint&)  (OG 0x0042d5f0, 0xeb bytes; PS2 0x00337320) -- world (x,z)
// relative to map corner 1, rotated by the CalcMapParameters transform, scaled to the map, clamped to
// [0, size] per axis, then made relative to the map centre.
void cHUDManager::CalcMapPosition(Vector &world, sPoint &out)
{
    sPoint d(world.x, world.z);
    d.x -= m_mapOriginX;
    d.y -= m_mapOriginZ;
    out.x = d.x * m_mapRotA + d.y * m_mapRotB;
    out.y = d.x * m_mapRotB - d.y * m_mapRotA;
    out.x *= m_mapScaleX;
    out.y *= m_mapScaleY;
    if (out.x < g_zero52f2f0)
        out.x = 0.0f;
    else if (out.x > m_mapWidth)
        out.x = m_mapWidth;
    if (out.y < g_zero52f2f0)
        out.y = 0.0f;
    else if (out.y > m_mapHeight)
        out.y = m_mapHeight;
    out.x -= m_mapWidth * g_half52f408;
    out.y -= m_mapHeight * g_half52f408;
}
