#ifndef LR2_CULLINGPLANES_H
#define LR2_CULLINGPLANES_H

#include "Maths.h"   // Vector

// cCullingPlanes::IsSphereInside -- the PS2 calls it out of line, and the PC inlines it at the call sites
// below. Proven byte-for-byte reproducible in tick 15u (cWeaponThunderBall::Render 0x0048fbf0) and reused
// by cSteamPoint::Render 0x004d0890.
//
// **CORRECTED 2026-09-02 (tick 178): the PC does NOT inline it at EVERY call site.** This header used to
// say it did, and that claim was load-bearing -- it is why no row was ever cut for the out-of-line copy.
// There IS one, at **0x004aa730** (0x5d, `ret 8`, thiscall), and cWaterSheet::Render 0x004f8050 calls it.
// The out-of-line body is this exact algorithm: end pointer at `this+0x90` (which is `cam+0x300` once
// `this` is `cam+0x270`), normals at `this+0x00`, positions at `this+0x48`, stride 12, `test ah,0x41`,
// bail on `<=`, return 1 only if every plane passes. That last part is what settles the oracle's two
// same-signature candidates: **returning 1 for NOT-clipped is IsSphereInside, not IsSphereClipped.**
// So BOTH forms exist in the PC image and both are correct: the inline one below for the three TUs that
// inline it, and the real member declared just under it for callers that call it.
//
// The inline free function keeps its `(radius, cam, pos)` parameter order because three TUs reproduce it
// byte-for-byte that way. The out-of-line member takes `(pos, radius)` with `this` already at `cam+0x270`,
// which is the ORACLE's signature: cCullingPlanes::IsSphereInside(const Vector*,float).
//
// THE PLANE BLOCK hangs off the current camera and is DERIVED FROM THE LISTING ONLY -- the oracle has no
// `cCullingPlanes` symbol, so this layout is PC evidence, not attestation:
//   NORMALS   at cam+0x270 + i*12
//   POSITIONS at cam+0x270+0x48 + i*12     (two PARALLEL arrays sharing ONE cursor, stride 12)
//   cam+0x300 holds the **END POINTER**, not a count.
//
// The camera is passed in rather than read from a global here on purpose: `gCurrentCamera` (0x00679ef0) is
// declared with a different pointer type in almost every TU that touches it (cCamera* in Camera.cpp,
// void* in GenMobile.cpp), so declaring it in a shared header would collide. Each caller keeps its own
// extern and hands the pointer over.
//
// Three source shapes below are load-bearing and were each measured in 15u -- do not "clean them up":
//   * `cam += 0x270` MUTATES the parameter, which emits `add reg,624`; a fresh `char *p = cam + 0x270`
//     emits `lea reg2,[reg+624]` instead.
//   * the dot product is THREE statements, not one expression: collapsed, VC6 evaluates it z,y,x; split,
//     it evaluates x,y,z like the OG.
//   * the OG biases its cursor (`lea ecx,[eax+80]`, negative displacements, `lea eax,[ecx-80]` to
//     un-bias). Writing that bias into the source is MEASURED INERT -- VC6 canonicalises it straight back
//     to this form, byte for byte. Leave it alone.
inline int IsSphereInside(float radius, char *cam, const Vector *pos)
{
    char *end  = *(char **)(cam + 0x300);
    cam += 0x270;
    float negR = -radius;
    while (cam < end) {
        float d = (pos->x - *(float *)(cam + 0x48)) * *(float *)(cam + 0x00);
        d = d + (pos->y - *(float *)(cam + 0x4c)) * *(float *)(cam + 0x04);
        d = d + (pos->z - *(float *)(cam + 0x50)) * *(float *)(cam + 0x08);
        if (d <= negR)          // `test ah,0x41` + `jnz` TAKEN => bail on `<=`
            return 0;
        cam += 12;
    }
    return 1;
}

// The real, out-of-line member (OG 0x004aa730; PS2 IsSphereInside__14cCullingPlanesFPC6Vectorf 0x20d000).
// `this` is the plane block itself, i.e. `cam + 0x270`, so the end pointer the inline form reads at
// cam+0x300 is at this+0x90 here. Defined in src/object/ObjectRendering.cpp, beside its PC caller IsVisible.
// Layout from IsSphereInside: two parallel stride-12 arrays (plane normals @+0, a point on each plane @+0x48,
// six of each), then the end cursor of the live normals @+0x90. Member names repo-local [inferred].
struct cCullingPlanes {
    Vector  m_normal[6];        // +0x00
    Vector  m_point[6];         // +0x48
    Vector *m_normalEnd;        // +0x90  one past the last live plane normal
    int     m_numPlanes;       // +0x94, PAL IsPointInside / PC cObject::IsVisible
    int IsSphereInside(const Vector *pos, float radius);   // 0x004aa730
    int IsSphereClipped(const Vector *pos, float radius);  // PC 0x004a74b0, PAL 0x00209df0
    // PAL 0x00218b20, multidef. PC IsVisible inlines the IEEE sign-bit test,
    // including negative zero; the returned mask names the first rejecting plane.
    int IsPointInside(const Vector *pos, int &planeMask) {
        const Vector *normal = m_normal;
        const Vector *point = m_point;
        for (int i = 0; i < m_numPlanes; ++i) {
            union { float value; unsigned int bits; } distance;
            distance.value = (pos->x - point->x) * normal->x;
            distance.value += (pos->y - point->y) * normal->y;
            distance.value += (pos->z - point->z) * normal->z;
            if (distance.bits & 0x80000000u) {
                planeMask = 1 << i;
                return 0;
            }
            ++normal;
            ++point;
        }
        planeMask = 0;
        return 1;
    }
};

#endif // LR2_CULLINGPLANES_H
