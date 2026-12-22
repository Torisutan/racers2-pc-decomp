#include "Sunshine.h"
#include "Overlay.h"   // gOverlayManager (0x00655228, declared in its compiland header)
#include "ArrayConstruct.h"
#include "MobilePhysics.h"
#include "ObjectList.h"
#include "Renderer.h"
#include "MathsConstants.h"

// 0x0046ebc0. The PAL factory inlines this constructor.
cSunFlare::cSunFlare(sInitSun *init)
    : cObject(13, init, 0)
{
    m_orientation = init->m_orientation;
}

// 0x0046f6f0
void *cRegisterSunFlare::MakeGameObj(int version, void *initData)
{
    return new cSunFlare((sInitSun *)initData);
}

// UpdateObject, 0x0046f0a0. The clock comes from the physics system.
int cSunFlare::UpdateObject(float dt)
{
    float step = 1.0f / (150.0f / cAtomPhysics::PhysicsDeltaMS) * m_maxAlpha;
    if (!m_visible) {
        if (m_alpha > 0.0f)
            m_alpha -= step;
        if (m_alpha < 0.0f)
            m_alpha = 0.0f;
    } else {
        if (m_alpha < m_maxAlpha)
            m_alpha += step;
        if (m_alpha > m_maxAlpha)
            m_alpha = m_maxAlpha;
    }
    return 0;
}

// ShutDownObject, 0x0046f670
void cSunFlare::ShutDownObject()
{
    for (int i = 0; i < OverlayCount; ++i)
        m_overlays[i]->Free();
    for (int t = TextureCount - 1; t >= 0; --t)
        gpRenderer->UnloadTexture(m_textures[t], 1);
    cObject::ShutDownObject();
}

inline cRegisterSunFlare::cRegisterSunFlare()
    : cClassRegistration((char *)"cSunFlare")
{
}

cRegisterSunFlare gRegisterSunFlare; // 0x00571c20

// The PAL map names all three tables in cSunFlare::InitialiseObject.
static float FlareSizes[cSunFlare::FlareCount] = { // 0x005471a0
    0.33333334f, 0.06666667f, 0.055555556f, 0.0f, 0.013333334f, 0.05f, 0.06666667f,
    0.06666667f, 0.05f, 0.013333334f, 0.0f, 0.055555556f, 0.06666667f, 0.04f,
    0.0f, 0.05f, 0.013333334f, 0.04f, 0.025f, 0.0f, 0.013333334f
};
static int FlareTextures[cSunFlare::FlareCount] = { // 0x005471f4
    0, 1, 2, 1, 3, 2, 1, 1, 2, 3, 1, 2, 1, 1, 1, 1, 3, 1, 1, 1, 1
};


// InitialiseObject, 0x0046ec10
void cSunFlare::InitialiseObject()
{
    sOverlayProps props;
    cObjectList *objList = cObjectList::GetpObjList();

    static cBGRA FlareColours[FlareCount] = { // 0x00571bc4
        0xffffff80, 0xffd08040, 0xffa08040, 0, 0xffffffb0, 0xffc08040, 0xff808020,
        0xff808020, 0xffc08040, 0xffffffb0, 0, 0xffa08040, 0xffd08040, 0xff808040,
        0, 0xff808040, 0xffffffb0, 0xff808040, 0xff808020, 0, 0xff808040
    };

    cObject::InitialiseObject();

    m_textures[0] = gpRenderer->LoadTexture(
        "game data\\common\\effects\\common\\textures\\flares\\big_flare.tga", 0, -1, 1, 1);
    m_textures[1] = gpRenderer->LoadTexture(
        "game data\\common\\effects\\common\\textures\\flares\\sml_flare.tga", 0, -1, 1, 1);
    m_textures[2] = gpRenderer->LoadTexture(
        "game data\\common\\effects\\common\\textures\\flares\\sml_flare2.tga", 0, -1, 1, 1);
    m_textures[3] = gpRenderer->LoadTexture(
        "game data\\common\\effects\\common\\textures\\flares\\sml_flare3.tga", 0, -1, 1, 1);

    int i;
    for (i = 0; i < FlareCount; ++i) {
        m_sizes[i] = sPoint(FlareSizes[i], FlareSizes[i]);
        m_colours[i] = FlareColours[i];

        props.corner[0] = sPoint(0.0f, 0.0f);
        props.corner[1] = sPoint(0.0f, 0.0f);
        props.colour = cBGRA(0);
        props.angle = 0.0f;
        props.flags = 1;
        props.i44 = 4;
        props.texture.m_handle = m_textures[FlareTextures[i]];
        props.texture.m_uv[0] = cTextureUV(0.0f, 0.0f);
        props.texture.m_uv[1] = cTextureUV(1.0f, 1.0f);
        m_overlays[i] = gOverlayManager.GetOverlay(props);
        m_overlays[i]->SetVisibility(0);
    }

    // The last one covers the whole screen, without a picture.
    props.corner[0] = sPoint(0.0f, 0.0f);
    props.corner[1] = sPoint(1.0f, 1.0f);
    props.colour = cBGRA(0);
    props.angle = 0.0f;
    props.flags = 0;
    props.i44 = 2;
    props.texture.m_handle = -1;
    props.texture.m_uv[0] = cTextureUV(0.0f, 0.0f);
    props.texture.m_uv[1] = cTextureUV(1.0f, 1.0f);
    m_overlays[i] = gOverlayManager.GetOverlay(props);
    m_overlays[i]->SetVisibility(0);

    m_maxAlpha = 1.0f;
    m_alpha = 0.0f;
    m_visible = 0;
    m_numWorldCameras = objList->GetNumWorldCameras();
}
