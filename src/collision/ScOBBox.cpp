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

// scOBox::FindMax(const Vector&, Vector*) const  (OG 0x00505370, 0x160; PS2 0x0034e490) -- the SUPPORT
// POINT: the box vertex furthest along `dir`. Project `dir` onto each of the three box axes (the rot
// rows at float indices 3/6/9), pick +halfExtent / 0 / -halfExtent for that axis by where the
// projection falls relative to the symmetric -0.05..+0.05 dead-zone, then walk out from the centre by
// the chosen multiples of each axis.
//
// The three accumulate blocks are written as READ-MODIFY-WRITE on the out Vector, one component per
// statement, because that is what the OG does -- each line is a self-contained fld/fmul/fadd/fstp.
void scOBox::FindMax(const Vector &dir, Vector *out) const
{
    const float *m = (const float *)this;

    // TERM ORDER IS z, y, x -- read off the OG, not the decompiler (which reassociates to x, y, z):
    // `fld m[5] / fmul dir.z`, `fld m[4] / fmul dir.y`, `faddp`, then `fld dir.x / fmul m[3]`, `faddp`.
    // Note the third term alone is written dir-first; the first two are matrix-first.
    float p0 = m[5] * dir.z + m[4] * dir.y + dir.x * m[3];
    float p1 = m[8] * dir.z + m[7] * dir.y + dir.x * m[6];
    float p2 = m[11] * dir.z + m[10] * dir.y + dir.x * m[9];

    // A TRUE THREE-WAY, with the arms laid out he / -he / 0. The OG's first test (`fcom` vs -0.05,
    // `test ah,1`, `jz`) FALLS THROUGH to the +halfExtent arm; the second (`fcomp` vs +0.05,
    // `test ah,0x41`, `jnz`) falls through to `fld he / FCHS`; the zero case is the jump target.
    // Writing it as `if (-eps <= p) { s = 0; if (eps < p) s = -he; } else s = he;` is the same logic but
    // the wrong LAYOUT and scored 32.7%. The three results stay on the x87 stack -- which is why the OG
    // needs no `sub esp,12`.
    float s0, s1, s2;
    if (p0 < g_negpt05_5321f8)
        s0 = m[0xc];
    else if (p0 > g_pt05_52fae0)
        s0 = -m[0xc];
    else
        s0 = g_zero52f2f0;
    if (p1 < g_negpt05_5321f8)
        s1 = m[0xd];
    else if (p1 > g_pt05_52fae0)
        s1 = -m[0xd];
    else
        s1 = g_zero52f2f0;
    if (p2 < g_negpt05_5321f8)
        s2 = m[0xe];
    else if (p2 > g_pt05_52fae0)
        s2 = -m[0xe];
    else
        s2 = g_zero52f2f0;

    // A WHOLE-VECTOR ASSIGNMENT, not three component stores: the OG copies the centre with an INTEGER
    // 3-dword move through esi/edi (`push esi` / `push edi` / `mov edi,[edx]` / `mov [esi],edi` ...),
    // which is the implicit Vector copy-assign. Writing out->x/y/z separately emits float loads instead.
    *out = *(const Vector *)this;
    out->x = s0 * m[3] + out->x;
    out->y = s0 * m[4] + out->y;
    out->z = s0 * m[5] + out->z;
    out->x = s1 * m[6] + out->x;
    out->y = s1 * m[7] + out->y;
    out->z = s1 * m[8] + out->z;
    out->x = s2 * m[9] + out->x;
    out->y = s2 * m[10] + out->y;
    out->z = s2 * m[11] + out->z;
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
// products are TU-local inlines [inferred names]. Evidence for their shape (VC6 SP5, 2026-12-20 sweep):
// term/operand order inside the dot is canonicalised away (48 orders score identically); walking the
// axes through `const Vector *A/B` is what spills &A[1],&A[2],&B[1],&B[2] like the OG (30.9 -> 41.3%);
// the cross computes all three components BEFORE storing (OG: three fsubp, then the stores) -- a
// Vector-returning cross adds a temp copy (41%), the locals-then-store form is 56.8%.
// OPEN: regalloc (eax/edx roles swapped from insn #7) and the store order inside the cross (the OG
// stores z, x, y; only a source written in that order reproduces it, which no evidence supports).
static inline float OBoxDot(const Vector &u, const Vector &v)
{
    return u.x * v.x + u.y * v.y + u.z * v.z;
}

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
    float r00 = OBoxFAbs(OBoxDot(A[0], B[0]));
    float r01 = OBoxFAbs(OBoxDot(A[0], B[1]));
    float r02 = OBoxFAbs(OBoxDot(A[0], B[2]));
    *axes = A[0];
    *overlaps = m_halfExtent.x + box.m_halfExtent.x * r00 + box.m_halfExtent.y * r01 + box.m_halfExtent.z * r02 - OBoxFAbs(OBoxDot(offset, *axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    float r10 = OBoxFAbs(OBoxDot(A[1], B[0]));
    float r11 = OBoxFAbs(OBoxDot(A[1], B[1]));
    float r12 = OBoxFAbs(OBoxDot(A[1], B[2]));
    *axes = A[1];
    *overlaps = m_halfExtent.y + box.m_halfExtent.x * r10 + box.m_halfExtent.y * r11 + box.m_halfExtent.z * r12 - OBoxFAbs(OBoxDot(offset, *axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    float r20 = OBoxFAbs(OBoxDot(A[2], B[0]));
    float r21 = OBoxFAbs(OBoxDot(A[2], B[1]));
    float r22 = OBoxFAbs(OBoxDot(A[2], B[2]));
    *axes = A[2];
    *overlaps = m_halfExtent.z + box.m_halfExtent.x * r20 + box.m_halfExtent.y * r21 + box.m_halfExtent.z * r22 - OBoxFAbs(OBoxDot(offset, *axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    *axes = B[0];
    *overlaps = m_halfExtent.x * r00 + m_halfExtent.y * r10 + m_halfExtent.z * r20 + box.m_halfExtent.x - OBoxFAbs(OBoxDot(offset, *axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    *axes = B[1];
    *overlaps = m_halfExtent.x * r01 + m_halfExtent.y * r11 + m_halfExtent.z * r21 + box.m_halfExtent.y - OBoxFAbs(OBoxDot(offset, *axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    *axes = B[2];
    *overlaps = m_halfExtent.x * r02 + m_halfExtent.y * r12 + m_halfExtent.z * r22 + box.m_halfExtent.z - OBoxFAbs(OBoxDot(offset, *axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    OBoxCrossOut(*axes, A[0], B[0]);
    *overlaps = m_halfExtent.y * r20 + m_halfExtent.z * r10 + box.m_halfExtent.y * r02 + box.m_halfExtent.z * r01 - OBoxFAbs(OBoxDot(offset, *axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    OBoxCrossOut(*axes, A[1], B[0]);
    *overlaps = m_halfExtent.z * r00 + m_halfExtent.x * r20 + box.m_halfExtent.y * r12 + box.m_halfExtent.z * r11 - OBoxFAbs(OBoxDot(offset, *axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    OBoxCrossOut(*axes, A[2], B[0]);
    *overlaps = m_halfExtent.x * r10 + m_halfExtent.y * r00 + box.m_halfExtent.y * r22 + box.m_halfExtent.z * r21 - OBoxFAbs(OBoxDot(offset, *axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    OBoxCrossOut(*axes, A[0], B[1]);
    *overlaps = m_halfExtent.y * r21 + m_halfExtent.z * r11 + box.m_halfExtent.z * r00 + box.m_halfExtent.x * r02 - OBoxFAbs(OBoxDot(offset, *axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    OBoxCrossOut(*axes, A[1], B[1]);
    *overlaps = m_halfExtent.z * r01 + m_halfExtent.x * r21 + box.m_halfExtent.z * r10 + box.m_halfExtent.x * r12 - OBoxFAbs(OBoxDot(offset, *axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    OBoxCrossOut(*axes, A[2], B[1]);
    *overlaps = m_halfExtent.x * r11 + m_halfExtent.y * r01 + box.m_halfExtent.z * r20 + box.m_halfExtent.x * r22 - OBoxFAbs(OBoxDot(offset, *axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    OBoxCrossOut(*axes, A[0], B[2]);
    *overlaps = m_halfExtent.y * r22 + m_halfExtent.z * r12 + box.m_halfExtent.x * r01 + box.m_halfExtent.y * r00 - OBoxFAbs(OBoxDot(offset, *axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    OBoxCrossOut(*axes, A[1], B[2]);
    *overlaps = m_halfExtent.z * r02 + m_halfExtent.x * r22 + box.m_halfExtent.x * r11 + box.m_halfExtent.y * r10 - OBoxFAbs(OBoxDot(offset, *axes));
    if (*overlaps < 0.0f)
        return 0;
    axes++;
    overlaps++;
    OBoxCrossOut(*axes, A[2], B[2]);
    *overlaps = m_halfExtent.x * r12 + m_halfExtent.y * r02 + box.m_halfExtent.x * r21 + box.m_halfExtent.y * r20 - OBoxFAbs(OBoxDot(offset, *axes));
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

// The component-wise accumulators BuildBoundingBox drives. They take the corner as THREE LOOSE FLOATS
// because their feeders (scOBox::GetPmin/GetPmax) return a Vector BY VALUE, so the components arrive
// already unpacked -- distinct from BoundingBox.cpp's AABB_ExpandMin/Max (0x004f9170/0x004f91b0), which
// take a `const Vector *` and are separately byte-matched.
//
// [INFERRED names, PC-ONLY.] Both are __cdecl free helpers (terminator `c3`, receiver loaded from
// [esp+4]) with no oracle symbol of their own -- the PS2 twin inlines these comparisons. The ROLE is
// certain from the bodies; the NAMES are ours.

// 0x00507120 -- pull `dst` down to the component-wise minimum against a loose (x,y,z).
void OBoxExpandMin(Vector *dst, float x, float y, float z)
{
    if (x < dst->x)
        dst->x = x;
    if (y < dst->y)
        dst->y = y;
    if (z < dst->z)
        dst->z = z;
}

// 0x00507170 -- push `dst` up to the component-wise maximum. Same shape as the minimum above; the only
// difference in the OG is the status-word mask: `test ah,1` (C0 = "less") for the minimum versus
// `test ah,0x41` (C0|C3 = "less or equal") plus an inverted branch here, which is exactly what `>`
// compiles to. VERIFIED INDIVIDUALLY, not assumed from its twin.
void OBoxExpandMax(Vector *dst, float x, float y, float z)
{
    if (x > dst->x)
        dst->x = x;
    if (y > dst->y)
        dst->y = y;
    if (z > dst->z)
        dst->z = z;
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
