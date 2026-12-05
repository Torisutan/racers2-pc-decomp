#ifndef LR2_LIGHTING_H
#define LR2_LIGHTING_H

// PS2Lighting.cpp (this header serves BOTH oracle compilands: Lighting.cpp and PS2 Lighting.cpp)
// -- the real cLightSpot registry is NOT YET LOCATED ON PC.
//
// **CORRECTION 2026-08-01.** This header used to declare `cLightSpot` @0x478110 and
// `cRegisterLightSpot::MakeGameObj` @0x478b60. Both were MIS-ATTRIBUTED: those addresses are
// cLaserEffect's ctor and cRegisterLaser::MakeGameObj, and they now live in include/Laser.h. The original
// disambiguation had the 0xc8 size collision resolved BACKWARDS -- it argued "the ctor builds a direction
// vector and calls Normalise, therefore cLightSpot", but the cLaserEffect twin does precisely that.
//
// Three independent checks settle it: LR2.MAP lists `MakeGameObj__14cRegisterLaserFiPv (Laser.cpp)`
// directly above `__ct__12cLaserEffectFP10sInitLaser` as its caller; the PS2 sizes differ enormously
// (cRegisterLaser::MakeGameObj 0x38 bytes vs cRegisterLightSpot::MakeGameObj **0x1E4**) and our PC function
// is 0x25; and the ctor body matches the cLaserEffect twin field for field.
//
// So the genuine cRegisterLightSpot::MakeGameObj is a ~484-byte function still to be found on PC -- do NOT
// re-attach either of those addresses to it.

// cLight -- a scene light. NAME AND SIGNATURE ATTESTED: LR2.MAP has cLight::SwitchLight(unsigned int)
// (PS2 Lighting.cpp). SPINE HOME created 2026-07-30: the declaration previously lived .cpp-LOCAL in TWO
// TUs under two names (`cLight` in Secondaries.cpp with an `int` param, `cNRLight` in LegoNormalRacer.cpp),
// i.e. two mangled names for one function and neither reachable by the other TU.
//
// LAYOUT (03.12.2026). Every concrete light is `cObject` (0x58) + `cLight` at +0x58 -- MULTIPLE
// INHERITANCE, not a member: the OG converts `this` to the cLight base with MSVC's null-guarded
// adjustment (`test esi,esi / jz / lea eax,[esi+0x58]`) when it passes it to 0x004beef0, which only a
// base conversion emits, while a plain inherited call (SwitchLight) gets the unguarded `lea ecx,[x+0x58]`
// (cCarBuilderManager::SetUpLights 0x00469920). PS2 agrees: cLight::SwitchLight / CreateLight address
// +0x30/+0x38 of the cLight, cPointLight::SetLightInfo the same fields at +0x88/+0x90 of the object, and
// hands sPS2SrcCol::Set(const sColour&) the three colours at object +0x58/+0x68/+0x78.
// Colour NAMES follow the PC D3DLIGHT8 slot each one is copied into by 0x004beef0 [inferred]:
// +0x00 -> Ambient, +0x10 -> Diffuse, +0x20 -> Specular.
#include "Maths.h"
#include "Object.h"

// sColour -- NAME PS2-attested (sColour::sColour(const sColour&), Lighting.cpp; sPS2SrcCol::Set(const
// sColour&)). Four floats, 16 bytes (the PS2 cLight stride between the three colours).
struct sColour {
    float r, g, b, a;
    sColour() {}
    // [inferred] Component constructor; PC SetLightColour constructs then copies a float4.
    sColour(float red, float green, float blue, float alpha)
        : r(red), g(green), b(blue), a(alpha) {}
    // [inferred] Per-component scale followed by a colour copy in PC 0x410229.
    sColour &operator*=(float scale) {
        r *= scale; g *= scale; b *= scale; a *= scale;
        return *this;
    }
    // PAL 0x003347a0 copies four words; PC light construction also copies words.
    // Leave the copy constructor implicit, as for Vector.

};

// sLightRange -- NAME PS2-attested (sPS2LightRange::Set(const sLightRange&), read from cPointLight +0xa0).
// PC reads +0x00 (-> D3DLIGHT8::Range) and +0x08 (-> Attenuation1); +0x04 is never read on PC.
struct sLightRange {
    float range;            // +0x00
    float unk04;            // +0x04  [unread on PC]
    float attenuation;      // +0x08
    float unk0c;            // +0x0c, copied by the point-light ctor (PC 0x40f3d0)

    sLightRange() {}
    sLightRange(float r, float a0, float a1, float a2)
        : range(r), unk04(a0), attenuation(a1), unk0c(a2) {}
};

struct cLight {
    sColour      m_ambient;       // +0x00 (obj +0x58)
    sColour      m_diffuse;       // +0x10 (obj +0x68)
    sColour      m_specular;      // +0x20 (obj +0x78)
    unsigned int m_on;            // +0x30 (obj +0x88)  SwitchLight caches its argument here (PS2 too)
    unsigned char m_colour[4];    // +0x34 (obj +0x8c)  packed RGBA cAmbientLight::SetLightInfo unpacks [inferred]
    int          m_lightIndex;    // +0x38 (obj +0x90)  renderer light slot (PS2 CreateLight writes it)

    cLight(const sColour &ambient, const sColour &diffuse, const sColour &specular)
        : m_ambient(ambient), m_diffuse(diffuse), m_specular(specular),
          m_on(0), m_lightIndex(-1) {}

    void CreateLight();                  // PC 0x004bece0, PAL 0x00222e80
    void SwitchLight(unsigned int on);   // 0x004bed30  [PS2-attested cLight::SwitchLight(unsigned int)]
};
typedef char _chk_cLight_size[(sizeof(cLight) == 0x3c) ? 1 : -1];

// ---------------------------------------------------------------------------------------------
// THE FOUR SetLightInfo OVERRIDES. All four names are ORACLE-ATTESTED: LR2.MAP lists
// cAmbientLight::SetLightInfo() 0x223080, cPointLight:: 0x2230F0, cDirectionalLight:: 0x2231D0 and
// cSpotLight:: 0x223310, all nullary, all in "PS2 Lighting.cpp".
//
// IDENTIFIED 2026-09-06 (t672) BY THE DIRECT3D LIGHT TYPE each body writes into the renderer record,
// which is a closed documented enum -- 1 POINT, 2 SPOT, 3 DIRECTIONAL:
//     0x004bee30 writes 1, and reads range +0xa0 and attenuation +0xa8   -> cPointLight
//     0x004befe0 writes 2, and reads the cone fields +0xbc/+0xc0/+0xc4   -> cSpotLight
//     0x004bef60 writes 3, pushes the 0x4f000000 range, NO attenuation   -> cDirectionalLight
//     0x004bedb0 writes NO light record at all                           -> cAmbientLight
// The ambient case is not a leftover guess: an ambient light has no D3D light slot, only a colour,
// which is exactly what that body uploads, and it is the smallest of the four oracle bodies (0x6c).
//
// THIS ALSO REFUTED THE OLD cLight::Apply* NAMES. ApplyPosition and ApplyDirection each set a light
// TYPE, a position, a direction AND a range -- not one property. ApplyColour was colour-only and so
// descriptively fair, but its CLASS was wrong: a shared cLight helper would be called by its siblings,
// and NO light body calls 0x004bedb0. The real shared colour helper is 0x004beef0, which the other
// three all call.
//
// Since 03.12.2026 these carry the real hierarchy (cObject + cLight, see the cLight LAYOUT note) and the
// members their SetLightInfo bodies read. cSpotLight stays method-only until its body is reconstructed.
// ---------------------------------------------------------------------------------------------

struct cAmbientLight : cObject, cLight {
    // 0x004bedb0: reads the PACKED colour byte-by-byte at +0x8c..+0x8f, scales each by the shared
    // constant at 0x0053590c (1/255), builds four floats on the stack and hands them to 0x004dfec0.
    // The caller idiom is "store a packed colour dword at +0x8c, then call this to upload it".
    void SetLightInfo();                 // 0x004bedb0 [PS2-attested cAmbientLight::SetLightInfo()]
};

// [inferred] Descriptor name; layout/defaults are the complete PC 0x40f3d0 /
// PAL 0x2b3d30 temporary, a copied sInitCObject plus three colours, position, range.
struct sInitPointLight : sInitCObject {
    sColour ambient, diffuse, specular;
    Vector position;
    sLightRange range;
    sInitPointLight(const sInitCObject &base)
        : sInitCObject(base) {
        ambient = sColour(0,0,0,0);
        diffuse = sColour(0,0,0,0);
        specular = sColour(0,0,0,0);
        position = Vector(0,0,0);
        range = sLightRange(30,0,1,0);
    }
};

struct cPointLight : cObject, cLight {
    virtual void objSlot4();             // InitialiseObject, PC 0x0040f740 / PAL 0x002b4130
    // Inlined by both manager initializers; real base and member construction.
    cPointLight(sInitPointLight *init)
        : cObject(eObjType(9), init, 0), cLight(init->ambient, init->diffuse, init->specular),
          m_position(init->position), m_range(init->range) {}
    Vector       m_position;      // +0x94  -> D3DLIGHT8::Position
    sLightRange  m_range;         // +0xa0
    // 0x004bee30: same handle at +0x90 and same null-guarded this+0x58 upcast as the directional and
    // spot bodies, same 0x004beef0 colour bind. Then it tags the record with 1 (D3DLIGHT_POINT),
    // copies +0xa0 and +0xa8 into the record at +0x4c and +0x58, zeroes +0x54/+0x5c, writes 1.0f at
    // +0x50, and hands 0x004bf7c0 the light's vector at +0x94 as `v` with a ZERO vector as `dir`.
    // NULLARY __thiscall (`ret` with no operand, ecx = this, nothing pushed).
    void SetLightInfo();                 // 0x004bee30 [PS2-attested cPointLight::SetLightInfo()]
};

struct cDirectionalLight : cObject, cLight {
    Vector       m_direction;     // +0x94  -> D3DLIGHT8::Direction
    // 0x004bef60: takes the renderer handle at +0x90, resolves this+0x58 (null-guarded), calls
    // 0x004beef0, tags the record with 3 (D3DLIGHT_DIRECTIONAL), then feeds a ZERO vector plus
    // this+0x94 (the direction) and the constant 0x4f000000 to 0x004bf7c0 -- the exact opposite
    // vector pairing from the point-light body, and it has no attenuation at all.
    void SetLightInfo();                 // 0x004bef60 [PS2-attested cDirectionalLight::SetLightInfo()]
};

struct cSpotLight {
    // 0x004befe0: the only one of the four that supplies BOTH a position (this+0x94) and a direction
    // (this+0xa0), tags the record with 2 (D3DLIGHT_SPOT), and copies the cone parameters read at
    // +0xbc, +0xc0 and +0xc4. One of its callers is cSpotLightLinker::FollowSpline(cSpline*,
    // cSpotLight*, float) at 0x00501d42, whose own signature names the class.
    void SetLightInfo();                 // 0x004befe0 [PS2-attested cSpotLight::SetLightInfo()]
};

#include <stddef.h>   // offsetof (guards only; no code)
typedef char _chk_light_base[(offsetof(cPointLight, m_lightIndex) == 0x90) ? 1 : -1];
typedef char _chk_pointlight_size[(sizeof(cPointLight) == 0xb0) ? 1 : -1];
typedef char _chk_light_pos[(offsetof(cPointLight, m_position) == 0x94) ? 1 : -1];
typedef char _chk_light_rng[(offsetof(cPointLight, m_range) == 0xa0) ? 1 : -1];
typedef char _chk_light_dir[(offsetof(cDirectionalLight, m_direction) == 0x94) ? 1 : -1];
typedef char _chk_light_amb[(offsetof(cAmbientLight, m_colour) == 0x8c) ? 1 : -1];

#endif // LR2_LIGHTING_H