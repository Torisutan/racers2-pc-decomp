#ifndef LR2_RENDEROBJECT_H
#define LR2_RENDEROBJECT_H

// Render Object.cpp — cRenderObject, a shared renderable-instance helper (0xe4 bytes, vtable
// 0x00530f98). Created by many owners (e.g. cGoldenBrick::InitialiseObject, terrain generic),
// which is why its ctor lives in Terrain Generic.cpp in the PS2 map. PS2 oracle: Render Object.cpp
// (~cRenderObject 0x0020cf70). The RealDtor 0x004a9870 just stores the vtable and returns (no
// cObject base dtor call — cRenderObject is a lightweight root, not a cObject-derived game object).

void operator delete(void *p);                        // 0x004a41b0
#include "Maths.h"   // Vector / Quaternion by value (position, orientation, bbox)
#include "ActiveLights.h"
#include "TextureBlends.h" // cTextureBlend forced override at +0xac

struct cObject;
struct cModel;
struct sRacerForcedTexture;

extern float g_fadeNear549c74; // 0x00549c74
extern float g_fadeFar549c78;  // 0x00549c78

struct cRenderObject {
    // DATA HEAD (named 27.11.2026, cObject spine run). PS2 ctor
    // __ct__13cRenderObjectFP7cObjectRC9sFileNamePC6VectorPC10Quaternioni 0x003076a0 stores the owner
    // (ctor param 1) at its +0x00 and zeroes the model at +0x04, vptr LAST; the PC keeps the vptr first, so
    // both shift by +4. +0x08 = cModel* is PC-attested by ShutDown 0x004a9b40 (SetShadowable/free on it) and
    // by every `obj->+0x48->+0x08` cModel chain (cLegoMiniFig::Pick*). Size stays 0xe4 (only the head is
    // named; nothing embeds or allocates a cRenderObject by value in this tree).
    // 03.12.2026: the vptr is now the COMPILER's (virtual ~cRenderObject below emits ??_7 = 0x00530f98).
    // Fields past the head read off PS2 cRenderObject::Initialise 0x0020cfc0 (every PS2 offset + 4):
    // orientation +0x8c / position +0x9c feed the bounding-box transform, the flag byte +0xb4 (bit0 = model
    // owned, bit1 = shadowable, bit2 = shadow registered, bit3 = sphere clipped), the fade band
    // +0xc4/+0xc8/+0xcc (8192.0f = disabled), and `new cBoundingBox` (0x74) into +0xd0.
    virtual ~cRenderObject();   // slot 0  (0x004a9870: vptr store + ret; no base)
    virtual void Render();      // slot 1  0x004a9bd0 (PS2 Render__13cRenderObjectFv 0x0020d340; vtable 0x00530f9c)
    cObject *m_owner;    // +0x04  owning game object (ctor param 1)
    cModel  *m_model;    // +0x08  the rendered model instance
    char     _pad0c[0x8c - 0x0c];   // +0x0c  (model file name etc.; not read by reconstructed bodies)
    Quaternion m_orientation;      // +0x8c
    Vector     m_position;         // +0x9c
    int      m_forcedMaterial;     // +0xa8, -1 disables the material override
    int      m_forcedTextureType;  // +0xac, map type copied from cTextureBlend
    sTextureBlendState m_forcedTextureState; // +0xb0, remaining four bytes of that blend
    unsigned int m_flags;          // +0xb4
    float    m_depth;              // +0xb8  depth source without a bbox (cModel::Render) [inferred]
    float    m_shadowSignificance; // +0xbc  cached by RenderShadow
    float    m_fadeAmount;         // +0xc0, cObject::IsVisible computes the fade fraction
    float    m_fadeScale;          // +0xc4  1 / (far - near), 0 = no fade
    float    m_fadeNear;           // +0xc8
    float    m_fadeFar;            // +0xcc
    struct cBoundingBox *m_bbox;   // +0xd0  world-space box; centre @ +0x64
    cActiveLights m_activeLights;  // +0xd4, RenderDirectly / SetupLights

    // 0x004a9d20 (PS2 GetCentreOffset__13cRenderObjectCFv 0x0020d4e0, body-confirmed): the bbox centre,
    // or a function-local zeroed `Centre` when there is no box.
    const Vector *GetCentreOffset() const;

    void  ShutDown();                                // 0x004a9b40  free the owned model/instance data
    void  Initialise();                               // 0x004a9880  bring the render instance online
    void  SetFading(int fade);                        // 0x004aa360
    static float DistanceScalar;                     // 0x00549c7c, LR2.MAP global
    // ATTESTED: LR2.MAP has cRenderObject::SetShadowable(int,char*,int) (Render Object.cpp); the OTHER
    // SetShadowable, cModel::SetShadowable, is 0x004a9630 (status.json). FIVE TUs each invented a
    // *RenderObj view for this one function -- five mangled names (alias collapse 2026-07-30).
    void  SetShadowable(int a, const char *b, int c);  // 0x004aa260  [PS2-attested cRenderObject]
    // [inferred] Both calls in PAL cLegoCar::UpdateObject inline this material override.
    void UpdateForcedMaterialFlag();                 // 0x0043ff70 [inferred]
    void SetForcedMaterial(int material)
    {
        m_forcedMaterial = material;
        if (m_forcedMaterial == -1 && m_forcedTextureType == -1)
            m_flags &= ~0x10;
        else
            m_flags |= 0x10;
    }
    void  SetForcedTexture(sRacerForcedTexture &texture); // 0x004aa2a0, PAL takes cTextureBlend&
    void  SetPosition(const Vector &pos);             // 0x004a9d90  (render-obj pos @+0x9c..+0xa4)
    void  SetOrientation(const Quaternion &rot);      // 0x004a9ff0  (render-obj quat @+0x8c..+0x98)
    // 0x004a9cb0. **NAME ORACLE-ATTESTED 2026-08-13**: the PS2 twin of cGeneralMobileFadable::Render calls
    // it as `RenderShadow__13cRenderObjectFv`. It had no row and no view anywhere in the tree.
    // Declared-only and non-virtual, so it adds no data member and no vtable slot.
    void  RenderShadow();                             // 0x004a9cb0 (PS2 RenderShadow__13cRenderObjectFv)
    void *ScalarDeletingDtor(char flags);             // 0x0043b8a0  ??_G scalar deleting dtor
};
typedef char _chk_renderobject_size[(sizeof(cRenderObject) == 0xe4) ? 1 : -1];

// cBoundingBox (0x74; PS2 Initialise: 8 corner Vectors, an int = 1 @+0x60, the centre @+0x64 computed as
// the mid-point of corners 1 and 6, a float @+0x70; then CalculateCircular__12cBoundingBoxFv).
struct cBoundingBox {
    Vector m_corners[8];   // +0x00
    int    m_unk60;        // +0x60  (= 1)
    Vector m_centre;       // +0x64
    float  m_unk70;        // +0x70
    cBoundingBox() : m_unk60(1), m_unk70(0.0f) {} // PC/PAL cModel::operator= inlines this
    void CalculateCircular(); // PC 0x004a8ed0, PAL Models.cpp 0x0020be90
};
typedef char _chk_bbox_size[(sizeof(cBoundingBox) == 0x74) ? 1 : -1];

#endif // LR2_RENDEROBJECT_H
