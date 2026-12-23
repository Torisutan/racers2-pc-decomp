// Rain.cpp — cWorldRain (per-camera rain effect). PS2 twin Rain.cpp / cWorldRain.
// One instance per player camera, created by cWorldRainManager. Base cEffectRenderer (abstract).

#include "FloatToInt.h"   // FloatToInt (attested header inline)
#include "Rain.h"
#include "Overlay.h"          // cOverlay::Free (0x4b2e00)
#include "SoundInterface.h"   // cSoundInterface::GetSoundSystem + SfxRemoveAllFromObj (slot 16, vtable +0x40)
#include "MemorySystem.h"     // cMemorySystem::GetMemorySys / FreeMemory
#include "Renderer.h"         // cRenderer::UnloadTexture (0x4c0ee0) / UnloadMaterial (0x4c1050)
#include "MathsConstants.h"


#include "RenderGroup.h"   // cRenderGroup spine -- ~cRenderGroup() 0x004a7cc0 (shared prim teardown)
#include "Camera.h"
#include "Random.h"
#include "TerrainOcclusion.h"   // cOcclusionDeterminer
#include "ReverbArea.h"         // cReverbAreaManager::IsOutsideAllAreas
#include "MobilePhysics.h"      // cAtomPhysics
#include "SoundEffect.h"        // cSoundEffect::StartSound
#include "ActiveLights.h"
#include "Lighting.h"           // sColour
#include "Textures.h"           // cMaterial
#include "VertexBuffer.h"
#include "LegoCheats.h"         // cLegoCheatDetector
#include "Secondaries.h"        // cSecondaryManager
#include "GameControl.h"        // gTheGameManager

// cWorldRain::RenderDirectly(void*)  (OG 0x0046cba0, 0x72e; PS2 0x002f32c0) -- keep the rain 10 units tip of the camera,
// write one centre (and, with full detail, a small cross at its tip) for every drop that is not too close to the eye, and
// draw both groups as bright as the rain is heavy.
// OPEN: retail calls Vector::Dot 0x00431ef0 inside move.GetLength(), ours expands it.
void cWorldRain::RenderDirectly(void *pView)
{
    Vector ahead;
    camera->MobilePhysics()->GetRotationMat()->GetColumn(2, ahead);
    ahead *= 10.0f;
    const Vector &position = *camera->MobilePhysics()->GetPosition();
    Vector eye = position;
    Vector centre = position;
    centre += ahead;
    Vector move = origin;
    move -= centre;
    origin = centre;
    if (move.GetLength() > 5.0f)
        SetupRainDrops();

    if (intensity > 0.0f) {
        int count = 0;
        cActiveLights lights;
        cMaterial *mat = gpRenderer->GetMaterial(material);
        sColour colour(0.75f, 0.75f, 1.0f, 1.0f);
        Quaternion identity(Vector(0.0f, 0.0f, 0.0f), 1.0f);
        Vector zero(0.0f, 0.0f, 0.0f);
        gpRenderer->SetWorldMatrix(&identity, &zero);
        lights.mask = 0;
        gpRenderer->SetupLights(&Vector(0.0f, 0.0f, 0.0f), 0.0f, 0, lights);

        centre = eye;
        centre -= origin;
        centre.y = 0.0f;
        if (centre.x * centre.x + centre.z * centre.z == 0.0f)
            centre = Vector(1.0f, 0.0f, 1.0f);
        if (gTheGameManager.m_secondaryMgr->m_cheatDetector->activeCheats & 0x400)
            centre = Vector(0.0f, -1.0f, 0.0f);
        centre.Normalise();
        centre *= cameraSpeed < 0.5f ? cameraSpeed : 0.5f;
        move.y = 0.0f;
        ahead = wind;
        ahead *= 1.5f;
        centre += ahead;
        ahead = centre;
        ahead *= 0.8f;

        cVertexBuffer *buffer = rainGroup->fc;
        buffer->SetDirectAccess(1);
        if (buffer->Open(0, 0, 1, 1) == 1) {
            char *vertex = buffer->GetVertexOffset(0) + buffer->GetVectorOffset();
            int stride = buffer->GetVertexSize();
            Vector *drop = dropPositions;
            for (int i = 0; i < dropCount; i++, drop++) {
                move.x = drop->x - eye.x;
                move.z = drop->z - eye.z;
                if (move.GetLengthSquared() >= 2.25f) {
                    *(Vector *)vertex = *drop;
                    vertex += stride;
                    ((Vector *)vertex)->x = drop->x + centre.x;
                    ((Vector *)vertex)->y = drop->y + centre.y;
                    ((Vector *)vertex)->z = drop->z + centre.z;
                    vertex += stride;
                    if (drawTips) {
                        Vector along;
                        Vector across;
                        along.y = across.y = drop->y + ahead.y;
                        float x;
                        along.x = x = drop->x + ahead.x;
                        float z = drop->z + ahead.z;
                        along.z = z - 0.015f;
                        across.x = x - 0.015f;
                        across.z = z;
                        *(Vector *)vertex = along;
                        vertex += stride;
                        *(Vector *)vertex = across;
                        vertex += stride;
                        along.z += 0.03f;
                        across.x += 0.03f;
                        *(Vector *)vertex = along;
                        vertex += stride;
                        *(Vector *)vertex = across;
                        vertex += stride;
                    } else {
                        vertex += stride * 4;
                    }
                    count++;
                }
            }
            buffer->Close(1);
        }
        buffer->SetDirectAccess(0);
        rainGroup->SetNumPrimitives(count);
        rainGroup->SetNumVertices(count * 6);

        if (count > 0) {
            if (drawStreaks) {
                float fade = drawTips ? intensity / 8.0f : intensity / 4.0f;
                sColour shade = colour;
                shade *= fade;
                mat->SetLightColour(shade);
                gpRenderer->ProcessAndRenderGeometry(*rainGroup);
            }
            if (drawTips) {
                secondaryGroup->SetNumPrimitives(count * 4);
                secondaryGroup->SetNumVertices(count * 6);
                float fade = drawStreaks ? intensity / 8.0f : intensity / 4.0f;
                sColour shade = colour;
                shade *= fade;
                mat->SetLightColour(shade);
                gpRenderer->ProcessAndRenderGeometry(*secondaryGroup);
            }
        }
    }
}

// PC 0x0046d2d0, PAL 0x002f3990. The two draw groups share a vertex buffer.
void cWorldRain::Shutdown()
{
    cSoundInterface::GetSoundSystem(1)->SfxRemoveAllFromObj(this);
    flashOverlay->Free();
    for (int i = 0; i < ScreenDropCount; ++i) {
        drops[i].overlay1->Free();
        drops[i].overlay2->Free();
    }
    gpRenderer->UnloadTexture(dropTexture2, 1);
    gpRenderer->UnloadTexture(dropTexture1, 1);

    if (secondaryGroup) {
        secondaryGroup->fc = 0;
        delete secondaryGroup;
        secondaryGroup = 0;
    }
    if (rainGroup) {
        delete rainGroup;
        rainGroup = 0;
    }
    gpRenderer->UnloadTexture(rainTexture, 1);
    gpRenderer->UnloadMaterial(material);
    if (dropPositions) {
        cMemorySystem *memory = cMemorySystem::GetMemorySys();
        memory->FreeMemory(dropPositions);
    }
}

// cWorldRain::SetupRainDrops()  (OG 0x0046d3c0, 0x174 bytes; PS2 0x002f3aa0) -- find out whether the camera is outside,
// which sets the intensity, and scatter the drops up to 10 units around the origin along each axis.
void cWorldRain::SetupRainDrops()
{
    if (cOcclusionDeterminer::pOcclusionDeter != 0)
        outside = cOcclusionDeterminer::pOcclusionDeter->m_underground != 1;
    if (outside == 1)
        outside = ((cReverbAreaManager *)gTheGameManager.m_reverbAreaMgr)->IsOutsideAllAreas(camera);
    intensity = outside == 0 ? 0.0f : 1.0f;
    Vector *drop = dropPositions;
    for (int i = 0; i < dropCount; i++) {
        Vector spread((cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat() - 0.5f) * 20.0f, (cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat() - 0.5f) * 20.0f, (cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat() - 0.5f) * 20.0f);
        *drop = origin;
        *drop += spread;
        drop++;
    }
}

// cScreenRain::Regenerate(float)  (OG 0x0046b310, 0x15b; PS2 expands it in cWorldRain::Update 0x002f2400) -- start a new drop
// on the lens: random size and place, 100 to 200 updates to live. `aspect` stretches it for the shape of the screen.
// OPEN (93.5%): the order of a few loads and one add in the inlined random draws.
void cScreenRain::Regenerate(float aspect)
{
    float size = cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat(0.01f) + 0.015f;
    sPoint position((cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat() - 0.1f) * 1.2f, (cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat() - 0.1f) * 1.2f);
    overlay1->SetPosition(position);
    overlay1->SetSize(sPoint(size, size * aspect));
    overlay2->SetPosition(position);
    overlay2->SetSize(sPoint(size, size * aspect));
    life = FloatToInt(cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat() * 100.0f + 100.0f);
    speed = 0;
    age = 0;
    targetSpeed = 0;
}

// PC 0x0046b470, PAL 0x002f0e70. Each screen drop constructs its two overlays as null.
cWorldRain::cWorldRain(sInitRain *pInit, cCamera *cam)
    : dropPositions(0), flashOverlay(0), rainGroup(0), secondaryGroup(0)
{
    dropCount = pInit->dropCount;
    camera = cam;
}

// PC 0x0046d540, PAL cWorldRainManager::cWorldRainManager(sInitRain *). Keep a copy of the spawn block; the
// per-camera effects are built later by InitialiseObject.
cWorldRainManager::cWorldRainManager(sInitRain *pInit)
    : cObject(9, pInit, 0), count(0)
{
    init = *pInit;
}

// cWorldRainManager::UpdateObject(float)  (OG 0x0046d6f0, slot 6; PS2 cWorldRainManager::UpdateObject @0x2f3e30)
// -- tick every per-camera child rain effect (its virtual Update, slot 1); returns 0. `dt` is unused.
int cWorldRainManager::UpdateObject(float dt)
{
    (void)dt;
    for (int i = 0; i < count; i++)
        children[i]->Update();
    return 0;
}

// cWorldRainManager::ShutDownObject()  (OG 0x0046d730, slot 7; PS2 @0x2f3f10) -- shut down and delete every
// per-camera child (highest index first), then run the cObject base teardown.
void cWorldRainManager::ShutDownObject()
{
    for (int i = count - 1; i >= 0; i--) {
        children[i]->Shutdown();
        delete children[i];
    }
    cObject::ShutDownObject();
}

// PAL 0x002f3ea0. Both weather managers share the PC body at 0x0046ead0.
void cWorldRainManager::Render()
{
    for (int i = 0; i < count; ++i)
        children[i]->Render();
}

// cRegisterWorldRain::MakeGameObj(type, pInit)  (OG 0x0046d7a0; PS2 cRegisterWorldRain @0x2f4010) -- allocate
// and construct the rain manager from the spawn descriptor; the ctor self-registers it.
void *cRegisterWorldRain::MakeGameObj(int type, void *pInit)
{
    (void)type;
    return new cWorldRainManager((sInitRain *)pInit);
}


// cWorldRain::Update()  (OG 0x0046c360, 0x765; PS2 0x002f2400) -- fade the rain in or out as the camera leaves or enters a
// shelter, change the wind now and then, move the drops and keep them within 10 units of the origin, and run the drops on
// the lens and the thunder.
// OPEN: retail calls Vector::Dot 0x00431ef0 inside move.GetLength(), ours expands it.
int cWorldRain::Update()
{
    Vector move;
    int splash = 0;
    Vector high = origin;
    Vector low = origin;

    if (cOcclusionDeterminer::pOcclusionDeter != 0)
        outside = cOcclusionDeterminer::pOcclusionDeter->m_underground != 1;
    if (outside == 1)
        outside = ((cReverbAreaManager *)gTheGameManager.m_reverbAreaMgr)->IsOutsideAllAreas(camera);
    if (outside == 1) {
        if (intensity < 1.0f)
            intensity += cAtomPhysics::Physics30FPSRatio * (1.0f / 120.0f);
        if (intensity > 1.0f)
            intensity = 1.0f;
    } else {
        if (intensity > 0.0f)
            intensity -= cAtomPhysics::Physics30FPSRatio * (1.0f / 15.0f);
        if (intensity < 0.0f)
            intensity = 0.0f;
    }

    high.x += 10.0f;
    high.y += 10.0f;
    high.z += 10.0f;
    low.x -= 10.0f;
    low.y -= 10.0f;
    low.z -= 10.0f;

    if (windTimer == -300) {
        if (cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat() > 0.995f) {
            windStep = Vector((cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat() - 0.5f) * 0.15f, -0.3f, (cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat() - 0.5f) * 0.15f);
            windStep -= wind;
            windTimer = 400;
            windStep *= 0.0025f;
        }
    } else {
        windTimer--;
        if (windTimer > 0)
            wind += windStep;
    }

    Vector *drop = dropPositions;
    for (int i = 0; i < dropCount; i++, drop++) {
        if (drop->x > high.x)
            drop->x -= 20.0f;
        else if (drop->x < low.x)
            drop->x += 20.0f;
        if (drop->y > high.y)
            drop->y -= 20.0f;
        else if (drop->y < low.y)
            drop->y += 20.0f;
        if (drop->z > high.z)
            drop->z -= 20.0f;
        else if (drop->z < low.z)
            drop->z += 20.0f;
        *drop += wind;
    }

    if (camera != 0) {
        move = *camera->GetPosition();
        move -= cameraPosition;
        cameraPosition = *camera->GetPosition();
        cameraSpeed = move.GetLength();
        Matrix rotation = *camera->GetRotationMat();
        Vector forward;
        rotation.GetColumn(2, forward);
        if (cameraSpeed > 0.005f) {
            if (forward.Dot(move) > 0.0f) {
                float chance = cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat();
                if (chance > 1.0f - (cameraSpeed < 1.0f ? cameraSpeed : 1.0f) * 0.5f)
                    splash = 1;
            }
        } else if (forward.Dot(wind) < 0.0f) {
            if (cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat() > 0.95f)
                splash = 1;
        }
    }

    for (int j = 0; j < ScreenDropCount; j++) {
        if (drops[j].visible == 1) {
            if (drops[j].age++ >= 30) {
                drops[j].targetSpeed = FloatToInt(cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat() * 8.0f) + 2;
                drops[j].age = 0;
            }
            if (drops[j].speed < drops[j].targetSpeed)
                drops[j].speed++;
            else if (drops[j].speed > drops[j].targetSpeed)
                drops[j].speed--;
            sPoint fall(0.0f, drops[j].speed * 0.000125f);
            sPoint position = drops[j].overlay1->props.corner[0];
            sPoint slide((position.x - 0.5f) * (cameraSpeed * 0.012f), (position.y + 1.0f) * (cameraSpeed * 0.005f) + fall.y);
            drops[j].overlay1->MovePosition(slide);
            drops[j].overlay2->MovePosition(slide);
            if (--drops[j].life <= 0)
                drops[j].visible = 0;
        } else if (splash == 1) {
            splash = 0;
            if (outside == 1) {
                drops[j].Regenerate(aspect);
                drops[j].visible = 1;
            }
        }
        cBGRA colour;
        colour.a = drops[j].life;
        colour.b = drops[j].life;
        colour.g = drops[j].life;
        colour.r = drops[j].life;
        drops[j].overlay1->SetColour(colour);
        drops[j].overlay2->SetColour(colour);
    }

    thunderTimer--;
    if (thunderTimer < -120 && outside == 1)
        thunderTimer = FloatToInt(cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat() * cAtomPhysics::PhysicsFPS * 30.0f);
    if (thunderTimer == 0) {
        flashEnabled = FloatToInt(cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat());
        thunder[flashEnabled]->StartSound();
        if (flashEnabled == 1) {
            if (cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat() * 4.0f <= 2.5f)
                flashEnabled = 0;
        }
    }
    if (thunderTimer == -120)
        thunder[2]->StartSound();
    return 1;
}

// PC 0x0046cad0, PAL 0x002f3190.
void cWorldRain::Render()
{
    if (camera != gCurrentCamera) {
        for (int i = 0; i < ScreenDropCount; ++i) {
            drops[i].overlay1->SetVisibility(0);
            drops[i].overlay2->SetVisibility(0);
        }
    } else {
        for (int i = 0; i < ScreenDropCount; ++i) {
            drops[i].overlay1->SetVisibility(drops[i].visible);
            drops[i].overlay2->SetVisibility(drops[i].visible);
        }
        cRenderer *renderer = gpRenderer;
        renderer->device->DrawBatch(4, 0, this, 1);
    }

    if (thunderTimer <= 0 && thunderTimer > -50 && flashEnabled == 1) {
        int alpha = (thunderTimer + 50) * 4;
        if (alpha >= 255)
            alpha = 255;
        flashOverlay->SetAlpha((unsigned char)alpha);
        flashOverlay->SetVisibility(1);
    } else {
        flashOverlay->SetVisibility(0);
    }
}

#include "ObjectList.h"   // cObjectList::GetpObjList (0x004a2dd0) / GetNumWorldCameras (0x004ab1c0)
                          // / GetWorldCamera (0x004ab220)

// PC 0x0046d5d0, PAL 0x002f3c10. Split the drop count across up to four cameras,
// scale for render detail and initialise one effect for each camera. The existing
// x87 conversion is the dev inline FloatToInt (include/FloatToInt.h, fld/fistp).
void cWorldRainManager::InitialiseObject()
{
    int   detail = gpRenderer->m_detailLevel;
    float f = 1.0f;

    cObjectList *list = cObjectList::GetpObjList();
    cObject::InitialiseObject();

    count = list->GetNumWorldCameras();
    if (count > 4)
        count = 4;
    if (count == 0)
        return;

    int n = init.dropCount / count;
    init.dropCount = n;

    if (detail <= 6)
        f = 1.0f - (6 - detail) * 0.15f;
    else if (detail >= 8)
        f = (detail - 8) * 0.2f + 1.0f;

    init.dropCount = FloatToInt(f * (float)n);

    for (int i = 0; i < count; ++i) {
        children[i] = new cWorldRain(&init, (cCamera *)list->GetWorldCamera(i));
        children[i]->Initialise();
    }
}

// PC 0x0046d780. PAL __sinit_Rain.cpp registers the name cWorldRain.
inline cRegisterWorldRain::cRegisterWorldRain() : cClassRegistration("cWorldRain")
{
}

cRegisterWorldRain gRegisterWorldRain;    // 0x005719f0
