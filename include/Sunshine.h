#ifndef LR2_SUNSHINE_H
#define LR2_SUNSHINE_H

#include "ClassRegistration.h"
#include "Maths.h"
#include "Object.h"
#include "Overlay.h"

struct sInitSun : sInitCObject {
    Quaternion m_orientation;
};

struct cSunFlare : cObject {
    enum { TextureCount = 4, FlareCount = 21, OverlayCount = FlareCount + 1 };

    cSunFlare(sInitSun *init);        // 0x0046ebc0
    virtual void InitialiseObject();         // InitialiseObject, 0x0046ec10
    virtual int ReInitialisable() { return 0; } // ReInitialisable, folded at 0x00403910
    virtual int UpdateObject(float dt);  // UpdateObject, 0x0046f0a0
    virtual void ShutDownObject();         // ShutDownObject, 0x0046f670
    virtual void objSlot12();        // Render, 0x0046f130

    Quaternion m_orientation;              // +0x058
    float m_maxAlpha;                      // +0x068
    float m_alpha;                         // +0x06c
    int m_textures[TextureCount];          // +0x070
    cOverlay *m_overlays[OverlayCount];    // +0x080
    sPoint m_sizes[FlareCount];            // +0x0d8
    cBGRA m_colours[FlareCount];           // +0x180
    int m_visible;                         // +0x1d4
    int m_numWorldCameras;                 // +0x1d8
};

typedef char sInitSun_size[(sizeof(sInitSun) == 0x44) ? 1 : -1];
typedef char cSunFlare_size[(sizeof(cSunFlare) == 0x1dc) ? 1 : -1];

struct cRegisterSunFlare : cClassRegistration {
    cRegisterSunFlare();
    virtual void *MakeGameObj(int version, void *initData);
};

#endif // LR2_SUNSHINE_H
