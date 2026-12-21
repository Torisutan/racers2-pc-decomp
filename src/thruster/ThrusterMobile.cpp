// Thruster Mobile.cpp — cThrusterMobile object-registry factory. PS2 twin Thruster Mobile.cpp. Backend base.

#include "ThrusterMobile.h"
#include "MathsConstants.h"

// cThrusterMobile::ShutDownObject()  (OG 0x004520d0, 0x40; slot 7) -- run the base teardown, then stop (slot 7)
// and scalar-delete (slot 0) the two thruster effect sub-objects (@+0x188 then @+0x184).
void cThrusterMobile::ShutDownObject()
{
    cGeneralMobile::ShutDownObject();   // PC 0x004bcef0 / PS2 0x00303760
    m_thrusterB->ShutDownObject();            // ShutDownObject (cObject vtable slot 7)
    delete m_thrusterB;
    m_thrusterA->ShutDownObject();
    delete m_thrusterA;
}
extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

// cThrusterMobile::cThrusterMobile(sInitThrusterMobile&)  (OG 0x00451cd0, 0x68; PS2
// __ct__15cThrusterMobileFP19sInitThrusterMobile) -- build the mobile base and copy the effect settings.
cThrusterMobile::cThrusterMobile(sInitThrusterMobile &init)
    : cGeneralMobile(9, &init),
      m_markersPlaced(0),
      m_thrusterFlareColour(init.thrusterFlareColour),
      m_steamColour(init.steamColour),
      m_flareColour(init.flareColour),
      m_flareKind(init.flareKind)
{
}

// cRegisterThrusterMobile::MakeGameObj(int, void*)  (OG 0x4522f0, 0x25 bytes) — allocate a cThrusterMobile (0x19c) and construct it from
// the init data; null on allocation failure. Correlated to PS2 cRegisterThrusterMobile::MakeGameObj by unique object size 0x19c.
void *cRegisterThrusterMobile::MakeGameObj(int version, void *initData)
{
    cThrusterMobile *obj = (cThrusterMobile *)::operator new(0x19c);
    if (obj != 0)
        return new (obj) cThrusterMobile(*(sInitThrusterMobile *)initData);
    return 0;
}

// cThrusterMobile::~cThrusterMobile()  (OG 0x00451d60, 0x12 bytes) -- install cThrusterMobile's own two
// vtables (primary 0x00531db0 @+0, MI secondary 0x00531d60 @+0x58) then TAIL-CALL the cGeneralMobile base
// dtor. auto_inline(off) keeps it out-of-line, as with every other member of the RealDtor vein.
//
// FOUND BY DISPROVING A WORKLIST ROW: this address was proposed as cThrusterMobile::InitialiseObject with
// size 870. It is 18 bytes. The 870 is the distance from here to the next KNOWN symbol
// (ShutDownObject 0x004520d0) -- the worklist merged this dtor with the undisassembled function at
// 0x00451d80, which is the real InitialiseObject.
// **FULLY COMPILER-GENERATED as of 2026-08-06.** Both vptr stores and the tail-jmp used to be written by
// hand; cThrusterMobile is a real `: cGeneralMobile`, so MSVC emits all of it from the class shape and
// derives ??_G (0x00451d40) and the adjustor{88} thunk (0x00452350) from this one definition.
// auto_inline(off) keeps it out-of-line so ??_G emits a real masked-reloc CALL.
#pragma auto_inline(off)
cThrusterMobile::~cThrusterMobile()
{
}
#pragma auto_inline(on)

#include <string.h>
#include "Renderer.h"
#include "RenderObject.h"
#include "Models.h"          // cModel / cDetailLevel
#include "RenderGroup.h"
#include "VertexBuffer.h"
#include "Textures.h"        // cTexture / cMaterial
#include "FileName.h"

// cThrusterMobile::GetEffectPosition(Vector&, char*)  (OG 0x00452110, 0x1d9 bytes; PS2 0x00355980) -- find the
// marker in the model whose texture carries `name`, give back its middle, and make the marker itself invisible.
int cThrusterMobile::GetEffectPosition(Vector &position, char *name)
{
    position = Vector(0.0f, 0.0f, 0.0f);
    cModel *model = m_renderObject->m_model;
    int count = model->m_detailLevels->groupCount;
    for (int i = 0; i < count; i++) {
        cRenderGroup *group = &model->m_detailLevels->groups[i];
        cTextureBlend *blend = group->m_textureBlends.GetBlend(0);
        int texture = blend ? blend->m_state.m_texture : -1;
        sFileName file(gpRenderer->GetTexture(texture)->m_name);
        String24 small;
        file.GetSmallerName(small);
        if (strcmp(name, small.d) == 0) {
            cVertexBuffer *buffer = group->fc;
            int vertices = buffer->GetNumVertices();
            buffer->Open(0, vertices, 0, 0);
            buffer->SetVertex(0);
            for (int j = 0; j < vertices; j++) {
                position += *buffer->GetVector();
                buffer->SetNextVertex();
            }
            buffer->Close(0);
            gpRenderer->GetMaterial((short)group->f4)->props.m_unknown44 = 2.0f;
            position *= 1.0f / vertices;
            return 1;
        }
    }
    return 0;
}

// cRegisterThrusterMobile::cRegisterThrusterMobile()  (OG 0x00452330, 0x1a bytes) -- the 0x1a registration
// idiom. DECODED OPERANDS carry the identity (4 of 5 insns are masked relocs, so the score validates
// codegen only): string 0x00543548 reads "cThrusterMobile"; receiver 0x0056f6e0 is also the store
// destination; call 0x004bd200 is the shared base ctor; stored vtable 0x00531e00 is the registry's.
// ATTRIBUTION: sandwiched between rowed src/thruster functions, corroborated by the oracle -- the PS2
// owner of every cThrusterMobile symbol is "Thruster Mobile.cpp", this TU.

inline cRegisterThrusterMobile::cRegisterThrusterMobile()
    : cClassRegistration((char *)"cThrusterMobile")
{
}

cRegisterThrusterMobile gRegisterThrusterMobile;      // 0x0056f6e0
