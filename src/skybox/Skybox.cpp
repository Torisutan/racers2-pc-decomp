// Skybox.cpp
#include "Skybox.h"
#include "Renderer.h"
#include "RenderObject.h"
#include "ClassRegistration.h"
#include "MathsConstants.h"

void *operator new(unsigned int size);   // 0x004a4190

// 0x004e8ea0, PAL __ct__7cSkyBoxFP11sInitSkyBox (inlined there into the factory).
cSkyBox::cSkyBox(sInitSkyBox *init)
    : cObject(2, init, 0), m_texture(-1)
{
    if (((cSkyEditorQuery *)&m_objControl)->GetEditorSleepAll() == 0)
        gpRenderer->SetSkyBoxClearsZBuffer(1);
    CreateRenderObject(init->modelFile, &Vector(0.0f, 0.0f, 0.0f), &Quaternion(Vector(0.0f, 0.0f, 0.0f), 1.0f), 1);
}

// 0x004e8f80, PAL 0x003027f0. Slot 41 controls whether the sky clears depth.
cSkyBox::~cSkyBox()
{
    if (((cSkyEditorQuery *)&m_objControl)->GetEditorSleepAll() == 0)
        gpRenderer->SetSkyBoxClearsZBuffer(0);
    DeleteRenderObject();
}

// 0x004e9360, PAL 0x00302da0, cSkyBox::ShutDownObject.
void cSkyBox::ShutDownObject()
{
    gpRenderer->UnloadTexture(m_texture, 1);
    cObject::ShutDownObject();
    m_renderObject->ShutDown();
}

// 0x004e9390, PAL 0x00302de0.
void cSkyBox::SetPosition(const Vector &pos)
{
    m_renderObject->SetPosition(pos);
}

struct cRegisterSkyBox : cClassRegistration {
    cRegisterSkyBox() : cClassRegistration("cSkyBox") {}
    virtual void *MakeGameObj(int version, void *initData);
};

// 0x004e93b0, PAL __sinit_Skybox.cpp 0x00396080.
cRegisterSkyBox gRegisterSkyBox;   // 0x006844e0

// 0x004e93d0, PAL 0x00302e00. The PAL compiler inlines the cSkyBox constructor here.
void *cRegisterSkyBox::MakeGameObj(int version, void *initData)
{
    return new cSkyBox((sInitSkyBox *)initData);
}
