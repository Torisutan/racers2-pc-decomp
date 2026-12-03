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
//   0x005071c0 0x150  PC-ONLY helper [INFERRED]: fills a collision-info record (Vector@+0x0c,
//                     normal@+0x18, depth@+0x24), normalises, tail-calls FindCollisionDepth. Returns 0/1.
//
// CLUSTER FULLY RESOLVED 2026-08-08q. All 11 oracle symbols are placed and the arithmetic closes
// exactly: 15 PC functions - 11 oracle symbols = 4 PC-ONLY (0x005054d0, OBoxExpandMin 0x00507120,
// OBoxExpandMax 0x00507170, 0x005071c0). Every placement rests on PC-order == PS2-order plus the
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

extern "C" double sqrt(double x);   // CRT; MSVC /O2 folds this to a bare FSQRT, as in cHUD::UpdateSpeedo

// scSphere -- {Vector centre @+0x00; float radius @+0x0c}. Layout read off GetBoundingSphere itself:
// a 3-dword centre copy, then the fsqrt result stored at +0x0c. This TU is its only consumer so far,
// so it is defined here and merely forward-declared in CollisionSystem.h.
struct scSphere { Vector centre; float radius; };

// 0x005321f8 -- the NEGATIVE companion of g_pt05_52fae0 (== -0.05 at runtime): FindMax brackets each
// axis projection between the two, so the pair forms a symmetric dead-zone. Address-named; nothing in
// the tree or the oracle attests it. TODO name it when a second writer turns up.
extern float g_negpt05_5321f8;   // 0x005321f8
extern float g_zero52f2f0;      // 0x0052f2f0  (= 0.0f, shared pool constant)
extern float g_pt05_52fae0;     // 0x0052fae0  (== 0.05 at runtime) [inferred; same global CarAI.cpp names]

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

// scOBox::GetPmin() const  (OG 0x00506a30, 0x159; PS2 0x003504a0) -- the minimum corner of the box's
// axis-aligned bound: for each component, walk in from the centre by the extent of the oriented box
// projected onto that axis, sum(|rot[c + 3k]| * halfExtent[k]).
//
// TERM ORDER IS x, z, y -- read off the LISTING, not the decompiler (which printed y, z, x). Each
// component evaluates |m[3+c]|*he.x first, then |m[9+c]|*he.z, then |m[6+c]|*he.y, left-associated.
Vector scOBox::GetPmin() const
{
    // FRAME SHAPE, read off the OG (0x24 = 9 dwords): a local Vector at [esp+0xc..0x14] seeded with the
    // centre, sum temps at [esp+0x1c]/[esp+0x20], and three fabs temps at [esp]/[esp+4]/[esp+8]. The
    // subtraction is done IN PLACE on the local (`fld local.c` / `fsub sum` / `fstp local.c`) and the
    // local is copied to the hidden out-pointer with integer moves at the end.
    //
    // TWO SOURCE SHAPES DISCONFIRMED against that reading (both scored WORSE than the form below):
    //   * naming the three sums as their own locals -> 0x30 frame, 30.5%
    //   * seeding the local with the centre first, then subtracting in place -> 0x18 frame, 36.8%
    // So the 0x24 frame is NOT simply "one slot per named local"; MSVC's allocation here does not
    // follow from the obvious source spellings. Best known form is the direct one, 42.4%.
    const float *m = (const float *)this;
    Vector out;
    out.x = m[0] - (OBoxFAbs(m[3]) * m[0xc] + OBoxFAbs(m[9]) * m[0xe] + OBoxFAbs(m[6]) * m[0xd]);
    out.y = m[1] - (OBoxFAbs(m[4]) * m[0xc] + OBoxFAbs(m[10]) * m[0xe] + OBoxFAbs(m[7]) * m[0xd]);
    out.z = m[2] - (OBoxFAbs(m[5]) * m[0xc] + OBoxFAbs(m[11]) * m[0xe] + OBoxFAbs(m[8]) * m[0xd]);
    return out;
}

// scOBox::GetPmax() const  (OG 0x00506b90, 0x159; PS2 0x00350550) -- the maximum corner: GetPmin with
// the projected extent ADDED to the centre instead of subtracted.
//
// PINNED FROM THE OG (--dump-og), NOT ASSUMED FROM THE TWIN: the body is instruction-for-instruction
// GetPmin's shape with `fadd` in place of `fsub`. Same nine `and edx,0x7fffffff` sign-bit clears (so the
// same OBoxFAbs helper, masking into a SEPARATE output rather than in place), and the SAME x, z, y term
// order per component -- `[esp+4]*[ecx+48]` (he.x), then `[esp]*[ecx+56]` (he.z), then `[esp+8]*[ecx+52]`
// (he.y). The accumulate is in place on the local exactly as in GetPmin:
//   fld [esp+12] / fadd st,st(1) / fstp [esp+12]      <- component 0, sum still in a register
//   fld [esp+16] / fadd [esp+28]  / fstp [esp+16]     <- components 1 and 2, sums spilled first
// That first-component-from-register / other-two-from-memory asymmetry is the OG's own scheduling; do
// not try to regularise it.
//
// The two source shapes 27z inherited as DISCONFIRMED on the twin (naming the three sums as their own
// locals; seeding the local with the centre and then accumulating in place) are NOT retried here -- see
// GetPmin's comment above. This is the direct form, which is the best known shape for the pair.
Vector scOBox::GetPmax() const
{
    const float *m = (const float *)this;
    Vector out;
    out.x = m[0] + (OBoxFAbs(m[3]) * m[0xc] + OBoxFAbs(m[9]) * m[0xe] + OBoxFAbs(m[6]) * m[0xd]);
    out.y = m[1] + (OBoxFAbs(m[4]) * m[0xc] + OBoxFAbs(m[10]) * m[0xe] + OBoxFAbs(m[7]) * m[0xd]);
    out.z = m[2] + (OBoxFAbs(m[5]) * m[0xc] + OBoxFAbs(m[11]) * m[0xe] + OBoxFAbs(m[8]) * m[0xd]);
    return out;
}

// scOBox::scOBox()  (OG 0x00505300, 0x65) -- zero the centre and the half-extent, leaving the 3x3
// rotation block at +0x0c untouched (BuildBoundingBox writes the identity there itself).
//
// ONE REUSED, REBUILT TEMP: the OG reserves a single 12-byte slot (`sub esp,0xc`), fills it with zeros
// and copies it to +0x00, then REFILLS THE SAME SLOT with zeros and copies it to +0x30. That is the
// lever recovered from cMenuBox::GrabOverlays' sOverlayProps builder (77 -> 94.7 there). The two copies
// are interleaved with the second fill in the OG -- that is MSVC scheduling, not source order.
//
// `Vector()` is an inline EMPTY default ctor (Maths.h) so `Vector v;` costs nothing, and copy-assign is
// implicit -- both copies are plain 3-dword moves.
scOBox::scOBox()
{
    Vector v;
    v.x = 0.0f;
    v.y = 0.0f;
    v.z = 0.0f;
    *(Vector *)this = v;
    v.x = 0.0f;
    v.y = 0.0f;
    v.z = 0.0f;
    *(Vector *)((char *)this + 0x30) = v;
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
    const Vector *he = (const Vector *)((const char *)this + 0x30);
    out.centre = *(const Vector *)this;
    // Reading the three components into named locals first scored WORSE (86.7 vs 93.3) -- it makes MSVC
    // re-load them (`fld [ecx+0x30]` appears an extra time). Direct member reads are the right shape.
    out.radius = (float)sqrt(he->x * he->x + he->y * he->y + he->z * he->z);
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
