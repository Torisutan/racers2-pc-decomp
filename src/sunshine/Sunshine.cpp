#include "Sunshine.h"
#include "ArrayConstruct.h"
#include "MobilePhysics.h"
#include "ObjectList.h"
#include "Renderer.h"

// 0x0046ebc0. The PAL factory inlines this constructor.
cSunFlare::cSunFlare(sInitSun *init)
    : cObject(eObjType(13), init, 0)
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

struct sFlareColourTable {
    union Entry {
        unsigned int  dw;
        cBGRA colour;
    } e[cSunFlare::FlareCount];
    sFlareColourTable() {
        e[5].dw = 0xffc08040;
        e[8].dw = 0xffc08040;
        e[0].dw = 0xffffff80;
        e[1].dw = 0xffd08040;
        e[2].dw = 0xffa08040;
        e[3].colour.b = 0; e[3].colour.g = 0; e[3].colour.r = 0; e[3].colour.a = 0;
        e[4].dw = 0xffffffb0;
        e[6].dw = 0xff808020;
        e[7].dw = 0xff808020;
        e[9].dw = 0xffffffb0;
        e[10].colour.b = 0; e[10].colour.g = 0; e[10].colour.r = 0; e[10].colour.a = 0;
        e[11].dw = 0xffa08040;
        e[12].dw = 0xffd08040;
        e[13].dw = 0xff808040;
        e[14].colour.b = 0; e[14].colour.g = 0; e[14].colour.r = 0; e[14].colour.a = 0;
        e[15].dw = 0xff808040;
        e[16].dw = 0xffffffb0;
        e[17].dw = 0xff808040;
        e[18].dw = 0xff808020;
        e[19].colour.b = 0; e[19].colour.g = 0; e[19].colour.r = 0; e[19].colour.a = 0;
        e[20].dw = 0xff808040;
    }
    ~sFlareColourTable() {}
};

// The PAL map names all three tables in cSunFlare::InitialiseObject.
static float FlareSizes[cSunFlare::FlareCount] = { // 0x005471a0
    0.33333334f, 0.06666667f, 0.055555556f, 0.0f, 0.013333334f, 0.05f, 0.06666667f,
    0.06666667f, 0.05f, 0.013333334f, 0.0f, 0.055555556f, 0.06666667f, 0.04f,
    0.0f, 0.05f, 0.013333334f, 0.04f, 0.025f, 0.0f, 0.013333334f
};
static int FlareTextures[cSunFlare::FlareCount] = { // 0x005471f4
    0, 1, 2, 1, 3, 2, 1, 1, 2, 3, 1, 2, 1, 1, 1, 1, 3, 1, 1, 1, 1
};

extern cOverlayManager gOverlayMgr; // 0x00655228

// InitialiseObject, 0x0046ec10
void cSunFlare::InitialiseObject()
{
    sOverlayProps props = {0};
    sPoint t;
    sPoint topLeft, bottomRight, uvMin, uvMax;

    ArrayConstruct(&props.pos, 8, 2, TrivialElementCtor);
    ArrayConstruct(&props.at10, 8, 2, TrivialElementCtor);
    props.colour28 = -1;
    props.d2c = 0;
    ArrayConstruct(&props.u_min, 8, 2, TrivialElementCtor);

    t.x = 0.0f; t.y = 0.0f;
    props.pos = t;
    t.x = 0.0f; t.y = 0.0f;
    props.far_corner = t;
    props.at10.x = 0.0f;
    props.at10.y = 0.0f;
    t.x = 1.0f; t.y = 1.0f;
    props.at18 = t;
    props.angle40 = 0.0f;
    props.i44 = 0;
    props.d48 = 0;
    props.layer = 0;

    cObjectList *objList = cObjectList::GetpObjList();

    static sFlareColourTable FlareColours; // 0x00571bc4

    cObject::InitialiseObject();

    m_textures[0] = gpRenderer->LoadTexture(
        "game data\\common\\effects\\common\\textures\\flares\\big_flare.tga", 0, -1, 1, 1);
    m_textures[1] = gpRenderer->LoadTexture(
        "game data\\common\\effects\\common\\textures\\flares\\sml_flare.tga", 0, -1, 1, 1);
    m_textures[2] = gpRenderer->LoadTexture(
        "game data\\common\\effects\\common\\textures\\flares\\sml_flare2.tga", 0, -1, 1, 1);
    m_textures[3] = gpRenderer->LoadTexture(
        "game data\\common\\effects\\common\\textures\\flares\\sml_flare3.tga", 0, -1, 1, 1);

    topLeft.x = 0.0f; topLeft.y = 0.0f;
    bottomRight.x = 0.0f; bottomRight.y = 0.0f;

    uvMin.x = 0.0f; uvMin.y = 0.0f;
    uvMax.x = 1.0f; uvMax.y = 1.0f;

    for (int i = 0; i < FlareCount; ++i) {
        sPoint sp;
        sp.x = FlareSizes[i];
        sp.y = FlareSizes[i];
        m_sizes[i] = sp;
        m_colours[i] = FlareColours.e[i].colour;

        props.pos = topLeft;
        props.far_corner = bottomRight;
        props.colour28 = 0;
        props.d2c = m_textures[FlareTextures[i]];
        props.u_min = uvMin.x; props.v_min = uvMin.y;
        props.u_max = uvMax.x; props.v_max = uvMax.y;
        props.angle40 = 0.0f;
        props.i44 = 4;
        props.d48 = 1;

        cOverlay *ov = gOverlayMgr.GetOverlay(props);
        m_overlays[i] = ov;
        ov->SetVisibility(0);
    }

    sPoint u;

    u.x = 0.0f; u.y = 0.0f; props.pos = u;
    u.x = 1.0f; u.y = 1.0f; props.far_corner = u;
    u.x = 0.0f; u.y = 0.0f;
    props.u_min = u.x; props.v_min = u.y;
    u.x = 1.0f; u.y = 1.0f;
    props.u_max = u.x; props.v_max = u.y;
    props.colour28 = 0;
    props.d2c = -1;
    props.angle40 = 0.0f;
    props.i44 = 2;
    props.d48 = 0;

    cOverlay *ov2 = gOverlayMgr.GetOverlay(props);
    m_overlays[FlareCount] = ov2;
    ov2->SetVisibility(0);

    m_maxAlpha = 1.0f;
    m_alpha = 0.0f;
    m_visible = 0;
    m_numWorldCameras = objList->GetNumWorldCameras();
}
