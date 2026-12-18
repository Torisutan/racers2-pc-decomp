#ifndef LR2_SPLINE_H
#define LR2_SPLINE_H

// Spline.h - cSpline, the engine path object (PS2 oracle: Splines.cpp, LR2.MAP). SHARED since 03.12.2026:
// it used to be a TU-local, base-less view inside src/splines/Splines.cpp while every consumer
// (SplineSkeleton, CinematicSpline) reached its cached length through `(char *)spline + 0x68`.
//
// BASE: cObject. cSpline is a registry-spawned game object -- cRegisterSpline (vtable 0x005369d8, name
// literal "cSpline") is its factory and cSplineSkeleton::InitialiseObject resolves it BY NAME through
// cObject::GetcObject -- and LR2.MAP sizes __vt__7cSpline at 0x58 bytes = the 8-byte CodeWarrior header +
// cObject's 20 slots. Its own members therefore start at +0x58 = sizeof(cObject); PS2 agrees on every own
// offset (+0x58/+0x5c/+0x60/+0x68, measured on ReCalculateSplineLength 0x004d1a70 / PS2 0x0021B180).
// Member names are inferred. Both factories allocate 0x17c bytes (PC 0x004d0b90, PAL 0x0021c820).

#include "Object.h"   // cObject spine (0x58)
#include "Maths.h"    // Vector
#include "SplinePoint.h"   // the default point
#include <stddef.h>   // offsetof

// CreateBasisMatrix and CreateFirstDerivative use four rows of polynomial coefficients.
// The PAL initializer constructs gMySpline, a 0x88-byte object in LR2.MAP. Field names are inferred.
struct cCubicSpline {
    cCubicSpline(int type, float tension);        // 0x004d15e0 (PAL 0x0021ad20)
    void CreateBasisMatrix();                     // 0x004d1610 (PAL 0x0021ad50)
    void CreateFirstDerivative();                 // 0x004d17d0 (PAL 0x0021af30)

    float m_basis[4][4];                          // +0x00
    float m_firstDerivative[4][4];                // +0x40
    int   m_type;                                 // +0x80  selects the spline basis
    float m_tension;                              // +0x84  scale for the variable-tension basis
};
typedef char _chk_cCubicSpline_size[(sizeof(cCubicSpline) == 0x88) ? 1 : -1];

// One spline section (stride 0x20, the cSpline::m_sections array). MakeModel reads the two Vectors;
// ReCalculateSplineLength sums the cached per-section length at +0x18.
struct cSplSection {
    Vector a;          // +0x00
    Vector b;          // +0x0c
    float  m_length;   // +0x18  cached section arc length (ReCalculateSplineLength sums it)
    int    m_flags;    // +0x1c  bit 0: the section is a straight line (GetPoint lerps a->next a) [inferred]
};
typedef char _chk_cSplSection_size[(sizeof(cSplSection) == 0x20) ? 1 : -1];

// The spawn record: cSpline's ctor 0x004d0c80 reads these and copies the sections out. Names [inferred].
struct sInitSpline : sInitCObject {
    int         closed;        // +0x34  -> cSpline::m_closed
    int         numSections;   // +0x38  -> cSpline::m_numSections
    int         unk3c;         // +0x3c  not read by the ctor (TODO)
    float       tension;       // +0x40  -> cSpline::m_tension
    cSplSection sections[1];   // +0x44  numSections entries
};

struct cSpline : cObject {
    cSpline(sInitSpline *init);                   // 0x004d0c80 (PS2 0x00219f90) [declared-only]
    // Hand-written ??_G stand-in kept from the TU-local view (src/splines/Splines.cpp); see the
    // handwritten-sdd-standins open item. Both declared non-virtual, so they add no slot.
    void  RealDtor();                             // 0x004d0ee0 [declared-only; masked reloc]
    void *ScalarDeletingDtor(char flags);         // 0x004d0e70 (vtable slot 0 of 0x005369d8's class)
    void  InitialiseObject();                     // 0x004d0e90 (PS2 0x0021a2e0) -- overrides cObject slot 4
    float CalculateSplineLength();                // 0x004d1a20 (PS2 0x0021b0f0)
    float ReCalculateSplineLength();              // 0x004d1a70 (PS2 0x0021B180)
    float CalculateCurveLength(int section, float end, float start, int cacheLength); // 0x004d1aa0 (PS2 0x0021b1d0)
    void  MakeModel(class cModel *pModel);        // 0x004d2670 (PS2 0x0021BFB0; PAV -> class-tagged cModel)
    void  MakeSectionVertices(int &idx, int seg) const;   // 0x004d1980 (LR2.MAP 13976)
    void  GetPoint(Vector &out, int section, float t) const;       // 0x004d0f60 (PS2 0x0021a480)
    void  GetDirection(Vector &out, int section, float t) const;   // 0x004d11c0 (PS2 0x0021a7a0)
    float GetPointAtDistance(Vector &out, float distance, int &section) const;  // 0x004d1d90 (PS2 0x0021b4c0) [declared-only]
    void  GetNormal(Vector &out, int section, float t) const;      // 0x004d1390 (PS2 0x0021aa10) [declared-only]
    void  AddVerticesForCrossSection(int &idx, const Vector &pos, const Vector &dir, const Vector &up) const; // 0x004d1fc0 (PS2 0x0021b770)
    void  AddStartVertices(int &idx) const;       // 0x004d1f70 -- PC-only, name [inferred]
    // Header inline (no PS2 symbol, so name [inferred]): cCinematicSpline::GetPoint 0x0045db10 reads
    // m_length through it -- the OG loads m_length first, after the arg pushes, which no direct
    // member read in any matched golden does.
    float GetLength() const { return m_length; }
    static short MaterialIndex;                   // 0x0067b798 (LR2.MAP 23190, .sbss size 2)
    static short BitMapNum;                       // 0x0067b7c4 (LR2.MAP 23191, .sbss size 2)

    cSplSection *m_sections;      // +0x58  section array (stride 0x20)
    int          m_closed;        // +0x5c  nonzero = closed loop (the last section joins the first);
                                  //        zero drops the last section from the length sum
    int          m_numSections;   // +0x60  section count
    float        m_tension;       // +0x64  handed to the cCubicSpline ctor (0x004d0c80)
    float        m_length;        // +0x68  cached total arc length (ReCalculateSplineLength publishes it;
                                  //        cSplineSkeleton / cCinematicSpline read it)
    int          m_unk6c;         // +0x6c  the ctor sets -1 (TODO)
    int          m_unk70;         // +0x70  the ctor sets -1 (TODO)
    char         m_unk74[0x100];  // +0x74  not touched by the ctor (TODO)
    cCubicSpline *m_cubic;        // +0x174 the basis the ctor allocates [inferred name]
    class cModel *m_model;        // +0x178 the preview model MakeModel fills [inferred name]
};
typedef char _chk_cSpline_sections[(offsetof(cSpline, m_sections) == 0x58) ? 1 : -1];
typedef char _chk_cSpline_size[(sizeof(cSpline) == 0x17c) ? 1 : -1];
typedef char _chk_cSpline_length[(offsetof(cSpline, m_length) == 0x68) ? 1 : -1];

// 0x004d1800, inlined on PS2: replaces `normal` by its part at right angles to `direction`. [inferred name]
void SquareUpNormal(const Vector &direction, Vector &normal);

#endif // LR2_SPLINE_H
