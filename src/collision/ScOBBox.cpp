// ScOBBox.cpp — scOBox, the oriented bounding box. PC cluster 0x00505300-0x005071c0, audited BY ADDRESS;
// the cluster's upper boundary is scPartitionerList.cpp at 0x00507310 (scNodePtr::scNodePtr). PS2 oracle:
// LR2.MAP carries scOBox::BuildBoundingBox (0x00350750) and scOBox::GetBoundingSphere(scSphere&) const
// (0x00350450), so this .obj is scOBox.cpp. Backend: base.
//
// LAYOUT — scOBox is 0x3c = { Vector centre @+0x00; float rot[9] @+0x0c; Vector halfExtent @+0x30 }.
// NOT min/max, which is how it first read: BuildBoundingBox accumulates a min/max pair in LOCALS and
// only converts on the way out (centre = (min + max) * 0.5, halfExtent = (max - min) * 0.5), and
// GetBoundingSphere 0x005069e0 copies +0x00 as the sphere centre and stores |+0x30| as its radius.
//
// Cluster inventory (sized via Ghidra end_address, for whoever picks this up next):
//   0x00505300 0x65   scOBox::scOBox()            — value-init dance (two zero Vectors, one rebuilt slot)
//   0x00505370 0x160  }
//   0x005054d0 0x160  }  unidentified
//   0x00505630 0x4b0  }
//   0x00505ae0 0xaa0  }
//   0x00506580 0x170  }
//   0x005066f0 0x2f0  }
//   0x005069e0 0x43   scOBox::GetBoundingSphere(scSphere&) const   [PARKED 93.3%, x87 st(i) floor]
//   0x00506a30 0x159  scOBox::GetPmin() const   <- OBB->AABB extent projection, 9 fabs + 9 mul, x87-heavy
//   0x00506b90 0x159  scOBox::GetPmax() const   <- twin of GetPmin
//   0x00506cf0 0x170  scOBox::FindCollisionDepth(const Vector&,const Vector&) const  [ATTESTED 2026-08-08j]
//   0x00506e60 0x2bf  scOBox::BuildBoundingBox(cCollisionObject**,int,const Vector*,const Vector*)
//   0x00507120 0x42   OBoxExpandMin  [this file, BANKED]
//   0x00507170 0x42   OBoxExpandMax  [this file, BANKED]
//   0x005071c0 0x127  scEdge::ComputeDepthAndNormal(scOBox*,cCollisionInfo*)
//
// CLUSTER FULLY RESOLVED 2026-08-08q. All 12 oracle symbols are placed and the arithmetic closes
// exactly: 15 PC functions - 12 oracle symbols = 3 PC-ONLY (0x005054d0, OBoxExpandMin 0x00507120,
// OBoxExpandMax 0x00507170). Every placement rests on PC-order == PS2-order plus the
// TERMINATOR ARITY, which is decisive here because the five candidates have five different arg counts:
//   0x005054d0 0x15b  ret 8     PC-ONLY helper [INFERRED -- no oracle name left]
//   0x00505630 0x481  ret 8     Intersect(scSphere&,int)                    PS2 0x0034e6a0 1616
//   0x00505ae0 0xa91  ret 0x10  Overlap(const scOBox&,Vector&,Vector*,float*) const  PS2 0x0034ecf0 2736
//                               ^ 2705 vs 2736 -- the strongest size correspondence in the cluster
//   0x00506580 0x170  ret 0x14  FindMinBoxOverlap(...) -- the ONLY 5-arg symbol  PS2 0x0034f7a0 508
//   0x005066f0 0x2cf  ret 4     Intersect(scOBox&) -- the ONLY 1-arg symbol     PS2 0x0034f9a0 2732
//                               ^ 719 vs 2732 (ratio 0.26): size does NOT corroborate, arity/order do
// ALL SIZES ABOVE ARE end_address-DERIVED, not adjacent-entry deltas.

#include "Maths.h"           // Vector
#include "CollisionSystem.h" // scOBox (scSphere is forward-declared there, defined below)
#include "MathsConstants.h"

extern "C" double sqrt(double x);   // CRT; MSVC /O2 folds this to a bare FSQRT, as in cHUD::UpdateSpeedo

// scSphere -- the spine type (include/ScSphere.h, 0x14). GetBoundingSphere writes the 3-dword centre and
// the fsqrt radius @+0x0c. (Was a TU-local 0x10 copy until 2026-12-05.)
#include "ScSphere.h"
#include "ScMesh.h"          // scEdge
#include "PoolConstants.h"

// 0x005321f8 -- the NEGATIVE companion of g_pt05_52fae0 (== -0.05 at runtime): FindMax brackets each
// axis projection between the two, so the pair forms a symmetric dead-zone. Address-named; nothing in
// the tree or the oracle attests it. TODO name it when a second writer turns up.

// The projection of a direction on an axis, z first as the OG sums it. [inferred] helper.
static inline float Project(const Vector &dir, const Vector &axis)
{
    float r = dir.z * axis.z;
    r += dir.y * axis.y;
    r += dir.x * axis.x;
    return r;
}

// scOBox::FindMin(const Vector&, Vector*) const  (OG 0x00505370, 0x15b; no PS2 body: LR2.MAP lists it as
// unreferenced and MWCC expands it in scOBox::Intersect(scOBox&) 0x0034f9a0) -- the corner of the box furthest
// against `dir`. An axis within 0.05 of square to `dir` contributes nothing, so the answer can be the middle of an
// edge or a face. (Was rowed as FindMax until 2026-12-22; the signs and all call sites say FindMin.)
void scOBox::FindMin(const Vector &dir, Vector *out) const
{
    float p0 = Project(dir, m_axis[0]);
    float p1 = Project(dir, m_axis[1]);
    float p2 = Project(dir, m_axis[2]);
    float s0, s1, s2;
    if (p0 < -0.05f)
        s0 = m_halfExtent.x;
    else if (p0 > 0.05f)
        s0 = -m_halfExtent.x;
    else
        s0 = 0.0f;
    if (p1 < -0.05f)
        s1 = m_halfExtent.y;
    else if (p1 > 0.05f)
        s1 = -m_halfExtent.y;
    else
        s1 = 0.0f;
    if (p2 < -0.05f)
        s2 = m_halfExtent.z;
    else if (p2 > 0.05f)
        s2 = -m_halfExtent.z;
    else
        s2 = 0.0f;
    *out = m_centre;
    out->AddScaled(s0, m_axis[0]);
    out->AddScaled(s1, m_axis[1]);
    out->AddScaled(s2, m_axis[2]);
}

// scOBox::FindMax(const Vector&, Vector*) const  (OG 0x005054d0, 0x15b; PS2 0x0034e490) -- the same along `dir`.
void scOBox::FindMax(const Vector &dir, Vector *out) const
{
    float p0 = Project(dir, m_axis[0]);
    float p1 = Project(dir, m_axis[1]);
    float p2 = Project(dir, m_axis[2]);
    float s0, s1, s2;
    if (p0 < -0.05f)
        s0 = -m_halfExtent.x;
    else if (p0 > 0.05f)
        s0 = m_halfExtent.x;
    else
        s0 = 0.0f;
    if (p1 < -0.05f)
        s1 = -m_halfExtent.y;
    else if (p1 > 0.05f)
        s1 = m_halfExtent.y;
    else
        s1 = 0.0f;
    if (p2 < -0.05f)
        s2 = -m_halfExtent.z;
    else if (p2 > 0.05f)
        s2 = m_halfExtent.z;
    else
        s2 = 0.0f;
    *out = m_centre;
    out->AddScaled(s0, m_axis[0]);
    out->AddScaled(s1, m_axis[1]);
    out->AddScaled(s2, m_axis[2]);
}

// This TU's absolute-value helper. The OG does NOT call fabs(): it type-puns the float and clears bit
// 31 with an integer `and eax,0x7fffffff` through a stack slot. `fabs()` emits the single x87 `fabs`
// instruction and cannot match. Taking the argument BY VALUE is what forces the round trip.
// Same idiom (and the same lesson) as CarFAbs in src/car/LegoCar.cpp, which is byte-matched.
// NOTE the difference from CarFAbs: this one masks into a SEPARATE output, not in place. The OG keeps
// the by-value copy in one slot (`mov [esp],eax`, left dead) and writes the masked bits to a DIFFERENT
// slot via a register (`mov edx,eax` / `and edx,0x7fffffff` / `mov [esp+N],edx` / `fld [esp+N]`).
// An in-place `*(int*)&f &= mask` collapses to `and dword ptr [esp],mask` and is 19 instructions short.
static inline float OBoxFAbs(float f)
{
    int i = *(int *)&f & 0x7fffffff;
    return *(float *)&i;
}

// scOBox::Overlap(const scOBox&, Vector&, Vector*, float*) const  (OG 0x00505ae0, 0xa91; PS2 0x0034ecf0)
// -- the oriented-box separating-axis test. `offset` gets the centre-to-centre vector; for each of the
// 15 candidate axes (our three, the other box's three, then the nine cross products, other-box axis
// outer) the axis goes to `axes` and the projected overlap (radius sum less the projected distance)
// to `overlaps`. The first negative overlap is a separating axis: stop and report no contact.
// rXY = |our axis X . other axis Y|. The PS2 twin has no jal and LR2.MAP no Dot/Cross symbol, so the
// dot is Vector::Dot (header inline, Maths.h) and the cross a TU-local inline [inferred name]. Evidence for their shape (VC6 SP5, 2026-12-20 sweep):
// term/operand order inside the dot is canonicalised away (48 orders score identically); walking the
// axes through `const Vector *A/B` is what spills &A[1],&A[2],&B[1],&B[2] like the OG (30.9 -> 41.3%);
// the cross computes all three components BEFORE storing (OG: three fsubp, then the stores) -- a
// Vector-returning cross adds a temp copy (41%), the locals-then-store form is 56.8%.
// OPEN: regalloc (eax/edx roles swapped from insn #7) and the store order inside the cross (the OG
// stores z, x, y; only a source written in that order reproduces it, which no evidence supports).
static inline void OBoxCrossOut(Vector &out, const Vector &u, const Vector &v)
{
    float x = v.y * u.z - v.z * u.y;
    float y = v.z * u.x - v.x * u.z;
    float z = v.x * u.y - v.y * u.x;
    out.x = x;
    out.y = y;
    out.z = z;
}

int scOBox::Overlap(const scOBox &box, Vector &offset, Vector *axes, float *overlaps) const
{
    const Vector *A = m_axis;
    const Vector *B = box.m_axis;
    offset = box.m_centre;
    offset -= m_centre;
    float r00 = OBoxFAbs(A[0].Dot(B[0]));
    float r01 = OBoxFAbs(A[0].Dot(B[1]));
    float r02 = OBoxFAbs(A[0].Dot(B[2]));
    *axes = A[0];
    *overlaps = m_halfExtent.x + box.m_halfExtent.x * r00 + box.m_halfExtent.y * r01 + box.m_halfExtent.z * r02 - OBoxFAbs(offset.Dot(*axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    float r10 = OBoxFAbs(A[1].Dot(B[0]));
    float r11 = OBoxFAbs(A[1].Dot(B[1]));
    float r12 = OBoxFAbs(A[1].Dot(B[2]));
    *axes = A[1];
    *overlaps = m_halfExtent.y + box.m_halfExtent.x * r10 + box.m_halfExtent.y * r11 + box.m_halfExtent.z * r12 - OBoxFAbs(offset.Dot(*axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    float r20 = OBoxFAbs(A[2].Dot(B[0]));
    float r21 = OBoxFAbs(A[2].Dot(B[1]));
    float r22 = OBoxFAbs(A[2].Dot(B[2]));
    *axes = A[2];
    *overlaps = m_halfExtent.z + box.m_halfExtent.x * r20 + box.m_halfExtent.y * r21 + box.m_halfExtent.z * r22 - OBoxFAbs(offset.Dot(*axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    *axes = B[0];
    *overlaps = m_halfExtent.x * r00 + m_halfExtent.y * r10 + m_halfExtent.z * r20 + box.m_halfExtent.x - OBoxFAbs(offset.Dot(*axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    *axes = B[1];
    *overlaps = m_halfExtent.x * r01 + m_halfExtent.y * r11 + m_halfExtent.z * r21 + box.m_halfExtent.y - OBoxFAbs(offset.Dot(*axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    *axes = B[2];
    *overlaps = m_halfExtent.x * r02 + m_halfExtent.y * r12 + m_halfExtent.z * r22 + box.m_halfExtent.z - OBoxFAbs(offset.Dot(*axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    OBoxCrossOut(*axes, A[0], B[0]);
    *overlaps = m_halfExtent.y * r20 + m_halfExtent.z * r10 + box.m_halfExtent.y * r02 + box.m_halfExtent.z * r01 - OBoxFAbs(offset.Dot(*axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    OBoxCrossOut(*axes, A[1], B[0]);
    *overlaps = m_halfExtent.z * r00 + m_halfExtent.x * r20 + box.m_halfExtent.y * r12 + box.m_halfExtent.z * r11 - OBoxFAbs(offset.Dot(*axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    OBoxCrossOut(*axes, A[2], B[0]);
    *overlaps = m_halfExtent.x * r10 + m_halfExtent.y * r00 + box.m_halfExtent.y * r22 + box.m_halfExtent.z * r21 - OBoxFAbs(offset.Dot(*axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    OBoxCrossOut(*axes, A[0], B[1]);
    *overlaps = m_halfExtent.y * r21 + m_halfExtent.z * r11 + box.m_halfExtent.z * r00 + box.m_halfExtent.x * r02 - OBoxFAbs(offset.Dot(*axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    OBoxCrossOut(*axes, A[1], B[1]);
    *overlaps = m_halfExtent.z * r01 + m_halfExtent.x * r21 + box.m_halfExtent.z * r10 + box.m_halfExtent.x * r12 - OBoxFAbs(offset.Dot(*axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    OBoxCrossOut(*axes, A[2], B[1]);
    *overlaps = m_halfExtent.x * r11 + m_halfExtent.y * r01 + box.m_halfExtent.z * r20 + box.m_halfExtent.x * r22 - OBoxFAbs(offset.Dot(*axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    OBoxCrossOut(*axes, A[0], B[2]);
    *overlaps = m_halfExtent.y * r22 + m_halfExtent.z * r12 + box.m_halfExtent.x * r01 + box.m_halfExtent.y * r00 - OBoxFAbs(offset.Dot(*axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    OBoxCrossOut(*axes, A[1], B[2]);
    *overlaps = m_halfExtent.z * r02 + m_halfExtent.x * r22 + box.m_halfExtent.x * r11 + box.m_halfExtent.y * r10 - OBoxFAbs(offset.Dot(*axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    OBoxCrossOut(*axes, A[2], B[2]);
    *overlaps = m_halfExtent.x * r12 + m_halfExtent.y * r02 + box.m_halfExtent.x * r21 + box.m_halfExtent.y * r20 - OBoxFAbs(offset.Dot(*axes));
    if (*overlaps < 0.0f)
        return 0;
    return 1;
}


// scOBox::GetPmin() const  (OG 0x00506a30, 0x159 bytes; PS2 0x003504a0) -- the minimum corner of the box's
// axis-aligned bound: the centre less the half extents projected onto each axis.
Vector scOBox::GetPmin() const
{
    Vector extent;
    extent.x = OBoxFAbs(m_axis[0].x) * m_halfExtent.x + OBoxFAbs(m_axis[1].x) * m_halfExtent.y +
               OBoxFAbs(m_axis[2].x) * m_halfExtent.z;
    extent.y = OBoxFAbs(m_axis[0].y) * m_halfExtent.x + OBoxFAbs(m_axis[1].y) * m_halfExtent.y +
               OBoxFAbs(m_axis[2].y) * m_halfExtent.z;
    extent.z = OBoxFAbs(m_axis[0].z) * m_halfExtent.x + OBoxFAbs(m_axis[1].z) * m_halfExtent.y +
               OBoxFAbs(m_axis[2].z) * m_halfExtent.z;
    Vector corner = m_centre;
    corner.x -= extent.x;
    corner.y -= extent.y;
    corner.z -= extent.z;
    return corner;
}

// scOBox::GetPmax() const  (OG 0x00506b90, 0x159 bytes; PS2 0x00350550) -- the maximum corner of the box's
// axis-aligned bound: the centre plus the half extents projected onto each axis.
Vector scOBox::GetPmax() const
{
    Vector extent;
    extent.x = OBoxFAbs(m_axis[0].x) * m_halfExtent.x + OBoxFAbs(m_axis[1].x) * m_halfExtent.y +
               OBoxFAbs(m_axis[2].x) * m_halfExtent.z;
    extent.y = OBoxFAbs(m_axis[0].y) * m_halfExtent.x + OBoxFAbs(m_axis[1].y) * m_halfExtent.y +
               OBoxFAbs(m_axis[2].y) * m_halfExtent.z;
    extent.z = OBoxFAbs(m_axis[0].z) * m_halfExtent.x + OBoxFAbs(m_axis[1].z) * m_halfExtent.y +
               OBoxFAbs(m_axis[2].z) * m_halfExtent.z;
    Vector corner = m_centre;
    corner.x += extent.x;
    corner.y += extent.y;
    corner.z += extent.z;
    return corner;
}

// scOBox::scOBox()  (OG 0x00505300, 0x65) -- zero the centre and the half-extent, leaving the 3x3
// rotation block at +0x0c untouched (BuildBoundingBox writes the identity there itself).
//
// The OG reserves one 12-byte slot (`sub esp,0xc`), fills it with zeros, copies it to +0x00, refills
// and copies it to +0x30: that is simply what VC6 emits for two `= Vector(0,0,0)` temporaries (measured
// 2026-12-05 on the real members; the earlier hand-reused local `v` was a stand-in). PS2 0x34e440 zeroes
// the same two Vectors and leaves the rotation (empty Vector ctors) alone.
scOBox::scOBox()
{
    m_centre = Vector(0.0f, 0.0f, 0.0f);
    m_halfExtent = Vector(0.0f, 0.0f, 0.0f);
}

// scOBox::GetBoundingSphere(scSphere&) const  (OG 0x005069e0, 0x43; PS2 0x00350450) -- the sphere that
// encloses the box: the box's centre, and a radius equal to the LENGTH OF THE HALF-EXTENT (the corner
// distance). This is the function that proves +0x00/+0x30 are centre/halfExtent rather than min/max --
// |max| would be a meaningless radius, |halfExtent| is exactly the circumradius.
//
// The magnitude is `Vector::GetLength()` INLINED: Maths.h records GetLength as PS2-attested
// (0x00291fc0) but deliberately NOT declared, because the PC build inlines it everywhere. Written here
// as the explicit sqrt, matching the byte-matched precedent in cHUD::UpdateSpeedo 0x00430f60.
void scOBox::GetBoundingSphere(scSphere &out) const
{
    out.centre = m_centre;
    // Reading the three components into named locals first scored WORSE (86.7 vs 93.3) -- it makes MSVC
    // re-load them (`fld [ecx+0x30]` appears an extra time). Direct member reads are the right shape.
    out.radius = (float)sqrt(m_halfExtent.x * m_halfExtent.x + m_halfExtent.y * m_halfExtent.y + m_halfExtent.z * m_halfExtent.z);
}

// The component-wise accumulators of BuildBoundingBox, which hands them the corners by value (0x00506f09, 0x00506f31).
// Free helpers, names [inferred]: the PS2 twin has the comparisons in place.

// 0x00507120 -- pull `dst` down to the component-wise minimum.
void OBoxExpandMin(Vector *dst, Vector v)
{
    if (v.x < dst->x)
        dst->x = v.x;
    if (v.y < dst->y)
        dst->y = v.y;
    if (v.z < dst->z)
        dst->z = v.z;
}

// 0x00507170 -- push `dst` up to the component-wise maximum. Same shape as the minimum above; the only
// difference in the OG is the status-word mask: `test ah,1` (C0 = "less") for the minimum versus
// `test ah,0x41` (C0|C3 = "less or equal") plus an inverted branch here, which is exactly what `>`
// compiles to. VERIFIED INDIVIDUALLY, not assumed from its twin.
void OBoxExpandMax(Vector *dst, Vector v)
{
    if (v.x > dst->x)
        dst->x = v.x;
    if (v.y > dst->y)
        dst->y = v.y;
    if (v.z > dst->z)
        dst->z = v.z;
}

// scOBox::FindCollisionDepth(const Vector&, const Vector&) const  (OG 0x00506cf0, 0x16d bytes; PS2 0x00350600) -- how
// far `point` has to move along `normal` to leave the box; 0 when it is outside.
float scOBox::FindCollisionDepth(const Vector &point, const Vector &normal) const
{
    const float *extent = &m_halfExtent.x;
    const Vector *side = m_axis;
    float depth = 1e7f;
    int hit = 0;
    for (int i = 0; i < 3; i++) {
        Vector axis = *side;
        if (axis.y * normal.y + axis.x * normal.x + axis.z * normal.z > 0.0f) {
            axis.x *= -1.0f;
            axis.y *= -1.0f;
            axis.z *= -1.0f;
        }
        Vector offset = point;
        offset.x -= m_centre.x;
        offset.y -= m_centre.y;
        offset.z -= m_centre.z;
        float speed = axis.y * normal.y + axis.x * normal.x + axis.z * normal.z;
        if (speed <= -1e-6f) {
            float distance = (-*extent - (offset.y * axis.y + offset.z * axis.z + offset.x * axis.x)) / speed;
            if (distance < depth) {
                depth = distance;
                hit = 1;
            }
        }
        extent++;
        side++;
    }
    if (!hit)
        return 0.0f;
    if (depth < 0.0f)
        return 0.0f;
    return depth;
}

// scOBox::BuildBoundingBox(cCollisionObject**, int, const Vector*, const Vector*)  (OG 0x00506e60, 0x2bf bytes; PS2
// 0x00350750) -- the axis-aligned box around the objects, clipped to the two optional limits. With nothing to
// enclose it is a cube of side 0.2.
void scOBox::BuildBoundingBox(cCollisionObject **objs, int count, const Vector *mn, const Vector *mx)
{
    Vector low(1000000.0f, 1000000.0f, 1000000.0f);
    Vector high(-1000000.0f, -1000000.0f, -1000000.0f);
    for (int i = 0; i < count; i++) {
        if (objs[i] != 0 && objs[i]->m_shell != 0) {
            scOBox box;
            objs[i]->GetOBox(box);
            Vector boxHigh = box.GetPmax();
            Vector boxLow = box.GetPmin();
            OBoxExpandMin(&low, boxLow);
            OBoxExpandMax(&high, boxHigh);
        }
    }
    if (low.x > high.x || low.y > high.y || low.z > high.z) {
        low = Vector(-0.1f, -0.1f, -0.1f);
        high = Vector(0.1f, 0.1f, 0.1f);
    }
    if (mn != 0) {
        if (low.x < mn->x)
            low.x = mn->x;
        if (low.y < mn->y)
            low.y = mn->y;
        if (low.z < mn->z)
            low.z = mn->z;
    }
    if (mx != 0) {
        if (high.x > mx->x)
            high.x = mx->x;
        if (high.y > mx->y)
            high.y = mx->y;
        if (high.z > mx->z)
            high.z = mx->z;
    }
    SetCorners(low, high);
}

// [inferred] The PC inlines this into ComputeDepthAndNormal.
static inline void ScaleNormal(Vector &normal, float scale)
{
    normal.x *= scale;
    normal.y *= scale;
    normal.z *= scale;
}

// scEdge::ComputeDepthAndNormal(scOBox*, cCollisionInfo*)  (OG 0x005071c0, 0x127 bytes; PS2 0x00350c50) -- the contact
// normal is the mean of the two triangles on the edge, or of its two vertices.
int scEdge::ComputeDepthAndNormal(scOBox *box, cCollisionInfo *contact)
{
    if (box == 0)
        return 0;
    if (otherTriangle && triangle) {
        contact->normal = triangle->normal;
        contact->normal += otherTriangle->normal;
    } else {
        contact->normal = v0->m_b;
        contact->normal += v1->m_b;
    }
    float length = (float)sqrt(contact->normal.GetLengthSquared());
    if (length < 0.0001f)
        return 0;
    ScaleNormal(contact->normal, 1.0f / length);
    ScaleNormal(contact->normal, -1.0f);
    contact->normalCopy = contact->normal;
    contact->dist = box->FindCollisionDepth(contact->hitPoint, contact->normal);
    return 1;
}
