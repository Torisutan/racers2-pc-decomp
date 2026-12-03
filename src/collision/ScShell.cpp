// ScShell.cpp — cCollisionObject / cCollisionShell lifecycle (the "scShell.cpp" .obj, PC cluster
// ~0x004d7bc0-0x004d81xx, audited BY ADDRESS; sits after cRegisterSpinner in the image). PS2 twin:
// scShell.cpp. cCollisionObject embeds an scPartitionerInfo record @+0x3c and owns a heap array of
// child cCollisionObjects @+0x8c (count @+0x90). Backend: base.

#include <string.h>            // memcpy -> the /Oi generic inline expansion cCollisionShell::Write uses
#include "CollisionSystem.h"    // cCollisionObject; cCollisionSystem::Delete (0x4b9870, static)
#include "PartitionerInfo.h"    // scPartitionerInfo::Disable (0x4fb690), embedded @cCollisionObject+0x3c
#include "Maths.h"              // Vector / Matrix — the transform cCollisionObject::Update stores

extern void operator delete(void *p);   // 0x004a41b0 engine op-delete

// cCollisionShell embedded sub-objects (declared-only views, reloc-masked): an scShape record @+0x4 and an
// scChilds collection @+0x38, torn down by the shell dtor.
// scShape::Write RETURNS the advanced write cursor (its result is fed straight into scChilds::Write).
// The scShape record @cCollisionShell+0x4 BEGINS with a cBoundingBox, so &shape == &shape.bbox and the
// ctor's first two calls land on the same address: 0x004f9100 = cBoundingBox::cBoundingBox() and
// 0x004f9150 = cBoundingBox::Reset() (both rowed DONE, src/collision/BoundingBox.cpp). Allocate takes
// four ints, matching the oracle's scShape::Allocate(int,int,int,int) [INFERRED from arity + receiver].
// 03.12.2026: the scShapeDelView / scChildsView / scPhysicsView / local scBoundingVolume views are
// retired -- cCollisionShell, cCollisionObject, scShape, scChilds, scPhysics and scBoundingVolume carry
// their real members in include/CollisionSystem.h (layouts from the PS2 scShell.cpp ctors).

// 0x004a4ea0 -- a Matrix method taking TWO const Matrix& and writing the product into `this`.
// [INFERRED, not attested] Maths.h lists `GetMatMul` (PS2 0x002e3bb0) as attested-but-unreconstructed
// and this is the right shape and the right PC neighbourhood (0x004a4d30 operator=(Quaternion),
// 0x004a4e00 Vector::operator*=(Matrix), then this, then 0x004a4f60 RotAnglesToMatrix). Declared as a
// local view so Maths.h -- and every TU that includes it -- stays untouched.
struct scMatMulView { void GetMatMul(const Matrix &x, const Matrix &y); };   // 0x004a4ea0


// cCollisionObject::Update(const scPhysics&, const scPhysics&, const int&)  (OG 0x004d8090, 0x72 bytes)
// -- recompute this object's world transform from two physics records and re-register it.
//
// Note the ARGUMENT ORDER: `b` supplies the position that is copied in and rotated, `a` supplies the
// rotation and the translation added afterwards. The OG reads arg2 first (mov eax,[esp+8] before any
// push) and arg1 only after the four pushes.
void cCollisionObject::Update(const scPhysics &a, const scPhysics &b, const int &group)
{
    Vector *v = &m_physics.pos;
    *v = b.pos;
    *v *= a.mat;
    ((scMatMulView *)&m_physics.mat)->GetMatMul(a.mat, b.mat);
    v->x += a.pos.x;
    v->y += a.pos.y;
    v->z += a.pos.z;
    scPartitionerInfo *pi = &m_partInfo;
    pi->SetGroup(group);
    pi->Update();
}

// cCollisionShell::Write [declared-only] -- the body moved to src/scfilewrite/scFileWrite.cpp at
// t1249. LR2.MAP attests `Write__15cCollisionShellFPcRii (func,global) found in scFile Write.cpp`,
// and the PC address says the same thing: 0x004fab00 opens the scFile Write.cpp block (every rowed
// body below it through 0x004fade0 is scFile Write.cpp, every one above it is scFile Read.cpp),
// 0x23000 away from this file's own cluster at 0x004d7xxx. THAT TU's file header had recorded the
// debt since tick 220. The `sShellHeader` view went with it; scShapeDelView/scChildsView stay
// because this file's ctors and dtor still use their other members.

// cCollisionShell::cCollisionShell(const scOBox&)  (OG 0x004d78b0, 0x5e bytes) -- the scOBox overload,
// reached only from ciCollisionSystem::GenerateBoundingBoxInternal 0x004f4ff0 via placement new.
// Tag the shell (0x82), bring up the two embedded sub-objects (the scShape record @+0x4 and the
// scChilds collection @+0x38), clear the shape's seven scalars and the +0x4c slot, then reset and
// allocate a single-box shape and seed it from the caller's oriented box.
//
// The seven zero stores land BETWEEN the two sub-object ctors, which is what a member-initialiser list
// in declaration order looks like: tag, scShape (its cBoundingBox ctor + own scalars), scChilds, +0x4c.
// They are written here as explicit statements because cCollisionShell is modelled opaquely (cast
// access) -- the calls are reloc-masked, so the skeleton is identical either way.
//
// The OG materialises the shared zero into a CALLEE-SAVED register (`xor ebx,ebx`) because it is used
// eight times (seven scalars + the +0x4c slot).
// 03.12.2026: the member-initialisation order IS the OG's: m_type, scShape() (0x004f9100), the
// seven scBoundingVolume zero stores (its inline default ctor -- the scrambled order lives there),
// scChilds() (0x004fa5e0), m_unk4c -- then the body.
cCollisionShell::cCollisionShell(const scOBox &box)
    : m_type(0x82), m_unk4c(0)
{
    m_shape.Reset();
    m_shape.Allocate(0, 1, 0, 0);
    ResetBoundingBox(box);
}

// cCollisionShell::~cCollisionShell()  (OG 0x004d7bc0, 0x15 bytes; PS2 0x229520, non-virtual RealDtor) —
// destroy the embedded scChilds collection (@+0x38) then release the embedded scShape record (@+0x4). The
// this-null-guard + op-delete of the shell itself live in the caller's scalar-deleting wrapper. == PS2.
// 03.12.2026: an EMPTY body -- the two calls are the implicit member destructors in reverse declaration
// order: ~scChilds() (0x004fa600), then the inline ~scShape() { Delete(); } (0x004f9640), exactly the PS2
// twin's shape (which also null-guards the inlined scShape sub-object).
cCollisionShell::~cCollisionShell()
{
}

// cCollisionObject::~cCollisionObject()  (OG 0x004d7fa0, 0x50 bytes; PS2 0x229840, non-virtual RealDtor) —
// if this object owns a child-object array (@+0x8c), Delete every child through the collision system
// (backward, reloading the base each iteration), op-delete the array, and clear the count (@+0x90); then
// run the embedded scPartitionerInfo record's Disable (@+0x3c) to unregister from the spatial partitioner.
// The scalar-deleting half (this-null-guard + op-delete of the object itself) lives in the caller,
// cCollisionSystem::DeleteInternal 0x004f4dc0. Body-confirmed == PS2 ~cCollisionObject.
cCollisionObject::~cCollisionObject()
{
    cCollisionObject **arr = m_children;
    if (arr != 0) {
        int i = m_numChildren - 1;
        for (; i >= 0; i--)
            cCollisionSystem::Delete(m_children[i]);
        operator delete(m_children);
        m_numChildren = 0;
    }
    // m_partInfo's destructor (0x004fb680) runs implicitly here -- the OG tail-jumps to it, and the old
    // view-based body's explicit "Disable" call was standing in for exactly that (same masked reloc).
}

// cCollisionObject::Update(const Vector&, const Matrix&, const int&)  (OG 0x004d7ff0, 0x95 bytes;
// PS2 0x002298f0, 284B) — store the object's new world transform (position @+0x04, 3x3 matrix @+0x10),
// re-register its scPartitionerInfo record (@+0x3c) under `group` and refresh its partitioner bounds, then
// push the same transform down to every child (array @+0x8c, count @+0x90) through the OTHER Update
// overload. Each child's own physics record is looked up by the id at child+0x88 (top bit masked off) in
// the shell's embedded scChilds collection (shell @+0x00, collection @+0x38). Body-confirmed 1:1 against
// the twin, which names all four callees: scPartitionerInfo::SetGroup / ::Update, scChilds::GetPhysics and
// the scPhysics Update overload.
void cCollisionObject::Update(const Vector &pos, const Matrix &mat, const int &group)
{
    scPhysics *dst = &m_physics;      // TWO-PTR-DERIVE: the matrix store is addressed off this pointer
    dst->pos = pos;
    dst->mat = mat;
    m_partInfo.SetGroup(group);
    m_partInfo.Update();
    if (m_numChildren != 0) {
        int i = 0;
        while (i < m_numChildren) {
            // The child pointer is re-derived from m_children at BOTH uses, not cached — the OG reloads
            // the array base for each one.
            const scPhysics *ph = m_shell->m_childs.GetPhysics(m_children[i]->m_childIndex);
            m_children[i]->Update(*dst, *ph, group);
            i++;
        }
    }
}

// cCollisionObject::Disable()  (OG 0x004d8110, 0x38 bytes; PS2 0x229ad0) — unregister this object's
// scPartitionerInfo record (@+0x3c) from the spatial partitioner, then recursively Disable every child in
// the owned array (@+0x8c, count @+0x90). Body-confirmed == PS2 cCollisionObject::Disable.
void cCollisionObject::Disable()
{
    m_partInfo.Disable();
    if (m_numChildren != 0) {
        for (int i = 0; i < m_numChildren; i++)
            m_children[i]->Disable();
    }
}

// cCollisionObject::Enable()  (OG 0x004d8150, 0x38 bytes; PS2 0x229bb0) — register this object's
// scPartitionerInfo record (@+0x3c) with the spatial partitioner (Enable 0x4fb710), then recursively Enable
// every child in the owned array (@+0x8c, count @+0x90). Twin of Disable. Body-confirmed == PS2.
void cCollisionObject::Enable()
{
    m_partInfo.Enable();
    if (m_numChildren != 0) {
        for (int i = 0; i < m_numChildren; i++)
            m_children[i]->Enable();
    }
}

// cCollisionObject::UpdateBox(int, const Vector&, const Quaternion&)  (OG 0x004d8300, 0x2f bytes;
// PS2 0x00229E80) -- write this object's slot in the shell's packed OBB array: shell = [this+0x00],
// element = [shell+0x0c] + index*0x14, and store the three Vector floats at +0x00/+0x04/+0x08.
// Guards (BOTH platforms): reject index < 0, reject index > [shell+0x14] -- the INCLUSIVE upper bound
// is an off-by-one in the original; reproduced, not fixed. The Quaternion is IGNORED on both
// platforms (PC pops 0xc and never reads the third stack arg; PS2 only uses the float).
void cCollisionObject::UpdateBox(int index, const Vector &v, const Quaternion &q)
{
    if (index < 0)
        return;
    cCollisionShell *shell = m_shell;
    if (index > shell->m_shape.m_numSpheres)
        return;
    // ⚠ still raw: m_spheres is untyped until include/ScSphere.h's scSphere (0x10) is reconciled with the
    // 0x14 stride PS2 scShape::Allocate constructs (open item `scsphere-size`).
    Vector *dst = (Vector *)((char *)shell->m_shape.m_spheres + index * 0x14);
    *dst = v;
}

// =====================================================================================
// SetupAsRay support views. Declared-only; every call reloc is masked; NO shared header is
// touched, so no other TU has to be re-gated for this row.
// =====================================================================================

// The two Vector ops SetupAsRay calls out-of-line. NEITHER HAS AN ORACLE NAME: LR2.MAP carries no
// Vector member that takes a float and no Vector subtract-assign, and the PS2 INLINES both, so the
// names below are [inferred] and POSITIONAL. The shapes are read off the bodies themselves, both
// 0x21 bytes with `ret 4`:
//   0x0043d1d0  d9 44 24 04 | 8b c1 | (d8 08 / d9 18), (d8 48 04 / d9 58 04), (d8 48 08 / d9 58 08)
//               == fld [esp+4]; mov eax,ecx; three fmul/fstp pairs  ->  this *= s
//   0x0043d230  8b c1 | 8b 4c 24 04 | (d9 00 / d8 21 / d9 18), (+4), (+8)
//               == mov eax,ecx; mov ecx,[esp+4]; three fld/fsub/fstp pairs  ->  this -= v
// Both are __thiscall with `this` copied into EAX and ONE 4-byte stack argument, which is what the
// call sites in 0x004d8460 push (a 0.5f immediate, and the address of a Vector) -- operands that
// prove the ARGUMENT TYPES even though no oracle names the functions.
struct sVecOpView {
    float x, y, z;                                       // layout == Vector (Maths.h Vector{x,y,z})
    void sScaleBy(float s);                              // 0x0043d1d0  [inferred] operator*=(float)
    void sSubFrom(const sVecOpView &v);                  // 0x0043d230  [inferred] operator-=(Vector&)
};

// 0x00404100 -- Vector::Vector(float,float,float) (ledger ps2_name, PS2 0x00209a50). Its 0x19-byte
// body is `mov edx,[esp+8]; mov eax,ecx; mov ecx,[esp+4]; mov [edx],ecx; mov ecx,[esp+0xc];
// mov [eax+4],ecx; mov [eax+8],ecx; ret 0xc` -- three dword stores, no x87, callee cleans 0xc.
// Maths.h:44 declares that ctor INLINE, so a source-level `Vector(a,b,c)` gives three MOVs and NO
// call; the OG emits EIGHT calls here, so the construction goes through this view instead.
struct sVecCtorView { void sVec3(float x, float y, float z); };         // 0x00404100

// 0x00431ef0 -- the two-operand Vector dot: `mov eax,[esp+4]; fld [eax+8]; fmul [ecx+8];
// fld [eax+4]; fmul [ecx+4]; faddp; fld [eax]; fmul [ecx]; faddp; ret 4` = z*z + y*y + x*x with
// ECX = this and one pushed Vector&. NO NAME IS ATTESTABLE (the ledger row says PS2 inlines it and
// leaves the owner UNATTRIBUTED), and it is NOT GetLengthSquared -- the caller hands it the SAME
// address twice. Same idiom as src/car/LegoCar.cpp sVecDot.
struct sVecDotView { float sDot(const sVecDotView &other) const; };    // 0x00431ef0  [inferred]

// 0x004a5290 -- Matrix::CreateReorientationMatrix(const Vector&,const Vector&) (ledger ps2_name, PS2
// 0x002e4070, maths.cpp): __thiscall, two Vector& args, `ret 8`, writes the 0x24-byte matrix into
// `this`. NOT declared in Maths.h (which lists it only as attested-unreconstructed), so the call goes
// through a Matrix-sized view. Same shape as src/viz/VisualizationObjects.cpp cVizOri24.
struct sMatrixView {
    float m[9];                                          // layout == Matrix (Maths.h float m[9])
    void CreateReorientationMatrix(const Vector &from, const Vector &to);
    // CODEGEN IDIOM, NOT AN ATTESTED Matrix MEMBER -- it exists only because VC6 lowers a
    // float-RETURNING read of a float to fld/fstp, while a plain lvalue-to-lvalue float copy goes
    // through two integer MOVs. MEASURED: ox->raw[3] = mtx.m[0] compiles to
    // mov eax,[mtx]; mov [box+0Ch],eax; the same nine reads through sElem compile to the
    // ld dword ptr [mtx+0] / fstp dword ptr [box+0Ch] pairs the OG actually has at 0x004d8480.
    // The OG's real source shape for the transpose is UNATTESTED (TODO T5 -- closed only if a
    // caller's codegen or LR2.MAP names the accessor the transpose really used).
    float sElem(int i) const { return m[i]; }
};

// 0x004f9340 / 0x004f91f0 -- scShape::GetPmax() const / GetPmin() const, the embedded scShape record
// at shell+0x04. Both return a Vector BY VALUE, i.e. hidden out-pointer pushed and EAX = that buffer.
// T4 CLOSED 2026-10-21 by the PS2 twins: GetPmin__7scShapeCFv (0x00261860) ends
// `*param_1 = fVar5; param_1[1] = fVar7; param_1[2] = fVar8;` -- exactly one 3-float Vector written
// through the hidden buffer -- and GetPmax__7scShapeCFv (0x00261aa0) is its rowed sibling, called
// here through include/scFileRead.h:19 for the same PC address.
// DECLARED with an explicit out-pointer instead of Vector GetPmax() const. It is the SAME
// convention, not a different one: a by-value struct return on this ABI is a hidden pointer pushed
// as the last argument with EAX = that pointer (T4 CLOSED above), so an explicit out-pointer emits
// byte-identical code -- lea reg,[buf] / push reg / call with EAX coming back the same address.
// The explicit form is used because the implicit one makes VC6 mint an ANONYMOUS temporary whose
// frame slot it then packs wherever its liveness pass likes: measured, Vector maxBuf = GetPmax()
// put the buffer at F+0x50 and F+0x28 and pushed mtx to F+0x5C, against the OG's F+0xC8 / F+0xD4.
struct sShapeBoundsView {
    Vector *sGetPmax(Vector *out) const;                 // 0x004f9340  [inferred wrapper name]
    Vector *sGetPmin(Vector *out) const;                 // 0x004f91f0  [inferred wrapper name]
};

// The 7-dword record the body builds and block-copies to shell+0x1c. PS2 CLASS NAME ATTESTED (the PS2
// twin calls scBoundingVolume's ctor at 0x00228720; PC INLINES it). Layout = the order the OG's
// `mov ecx,7 / rep movsd` emits: radius, then min.xyz, then max.xyz. Field NAMES are ours.
// scBoundingVolume itself now lives in include/CollisionSystem.h (same layout). Its INLINE default ctor
// zeroes the record, which the shell ctors need -- but SetupAsRay's frame must NOT run it (the OG builds
// the record without a zeroing pass; PS2 uses the (min,max) ctor). So the frame tile is this ctor-less
// twin. ⚠ Layout twin = raw; SetupAsRay stays FLOOR-RAW (it has other raw accesses too).
struct sRayBound {
    float  radius;                                       // +0x00
    Vector min;                                          // +0x04
    Vector max;                                          // +0x10
};

// The whole 0xE0 frame, tiled to the OG's MEASURED slot map, held in ONE local. VC6's frame
// allocator does NOT follow declaration order -- measured on this very function, seven locals
// declared in the OG's own order came out at F+0x00/0x0C/0x18/0x1C/0x28/0x44/0x68 (right) but the
// same seven PLUS two more landed the originals at 0x00/0x0C/0x18/0x1C/0x34/0x5C/0x80 and shoved the
// new ones to 0x28 and 0x50, because its liveness pass re-packs every slot it can. One struct local
// is the only shape that pins the displacements: the struct IS the frame, so every access is
// [esp + field-offset] -- which is exactly how the OG addresses all of them. The field offsets are
// evidence (each tile is named by the instruction that touches it); the field NAMES are ours.
struct sVec3Raw { float x, y, z; };      // layout == Vector. POD ON PURPOSE: Vector has a
                                      //     user-declared default ctor and a union member
                                      //     may not have one (C2620).
struct sRayFrame {
    union {                             // F+0x00 -- ONE slot carrying THREE successive
        sVec3Raw scratch;               //     Vectors, exactly as the OG tiles it: the axis
        sVec3Raw halfExtent;            //     {1,0,0} written at 0x004d8470, the halfExtent
    } u;                                //     triple into the SAME three slots at
                                    //     0x004d84a4 / 0x004d84ac / 0x004d84c1, and the
                                    //     extent landing there again at 0x004d855e. The
                                    //     union is what makes the halfExtent a DIFFERENT
                                    //     object, which is what keeps VC6 from folding its
                                    //     two zero stores away: re-assigning the same
                                    //     object lets VC6 prove they are already zero and
                                    //     delete both (measured: 211 instructions vs 221).

    Vector centre;                      // F+0x0C written from max at 0x004d84f1, adds at 0x004d8518
    float  best;                        // F+0x18 the MEMORY-RESIDENT running max (fcom/fstp target)
    Vector point;                       // F+0x1C the loop's corner point, and both operands of the dot
    sRayBound bound;                    // F+0x28 (0x1c) -- block-copied to shell+0x1c by `rep movsd`
    Matrix mtx;                         // F+0x44 (0x24)  the reorientation matrix
    Vector corners[8];                  // F+0x68 (0x60)  the eight sign triples
    Vector maxBuf;                      // F+0xC8 GetPmax's return buffer -- see sShapeBoundsView
    Vector minBuf;                      // F+0xD4 GetPmin's return buffer
};

extern "C" double sqrt(double);
#pragma intrinsic(sqrt)      // /Oi: a bare `fsqrt`, no CRT call -- the body has ZERO libc calls

// =====================================================================================
// cCollisionObject::SetupAsRay(const Vector&, const Vector&, float)  (OG 0x004d8460, 0x37A bytes;
// PS2 SetupAsRay__16cCollisionObjectFRC6VectorRC6Vectorf @0x0022a0b0, scShell.cpp)
// =====================================================================================
// Spin this object's shell OBB into a RAY: centre it on `origin`, rotate it so its X axis points along
// `dir`, give it halfExtent (length, 0, 0); then take the shape's own axis-aligned box (GetPmin/GetPmax),
// turn it into a centre+extent pair, and store the bounding-sphere record {radius, min, max} that the
// partitioner keeps at shell+0x1c. The score field at this+0x94 is recomputed from the shell, and the
// bit-31 "set up" flag at this+0x88 is set at the end.
//
// Evidence: docs/evidence/collision/evidence-004d8460-cCollisionObject-SetupAsRay-2026-10-21-
// evcol204d8460.md. ONE caller (0x0048d69c, cWeaponSensor::InitialiseObject), not virtual, no IAT thunk
// and ZERO disp32/pool reads in the whole extent -- every constant here is an immediate.
//
// FRAME is 0xE0 exactly and FULLY TILED: 12 + 12 + 4 + 12 + 28 + 36 + 96 + 12 + 12. The last two 12-byte
// slots are the hidden return buffers of the GetPmax / GetPmin calls. `scratch` does TRIPLE duty -- it is
// the Vector{1,0,0} axis, then the halfExtent source, then the extent -- because the OG reuses the ONE
// slot at F+0x00 for all three; spelling those as three locals allocates three slots and shifts every
// displacement from 0x004d8480 onward.
void cCollisionObject::SetupAsRay(const Vector &origin, const Vector &dir, float length)
{
    sRayFrame fr;                                   // the entire frame -- see sRayFrame above

    scOBox *box = *(scOBox **)((char *)*(cCollisionShell **)this + 0x10);

    fr.u.scratch.x = 1.0f;
    fr.u.scratch.y = 0.0f;
    fr.u.scratch.z = 0.0f;
    ((sMatrixView *)&fr.mtx)->CreateReorientationMatrix(*(const Vector *)&fr.u.scratch, dir);

    // THE TRANSPOSE. dest[j*3+i] = src[i*3+j], written in DEST order so that each element is one
    // fld/fstp pair (see sMatrixView::sElem for why the reads go through a float-returning accessor).
    // Matrix::Transpose (0x004a5040) is a DIFFERENT address -- calling it would add a tenth callee and
    // change the frame.
    box->raw[3]  = ((const sMatrixView *)&fr.mtx)->sElem(0);
    box->raw[4]  = ((const sMatrixView *)&fr.mtx)->sElem(3);
    box->raw[5]  = ((const sMatrixView *)&fr.mtx)->sElem(6);
    box->raw[6]  = ((const sMatrixView *)&fr.mtx)->sElem(1);
    box->raw[7]  = ((const sMatrixView *)&fr.mtx)->sElem(4);
    box->raw[8]  = ((const sMatrixView *)&fr.mtx)->sElem(7);
    box->raw[9]  = ((const sMatrixView *)&fr.mtx)->sElem(2);
    box->raw[10] = ((const sMatrixView *)&fr.mtx)->sElem(5);
    box->raw[11] = ((const sMatrixView *)&fr.mtx)->sElem(8);

    // CODEGEN DEVICE (measured). VC6 DELETES both zero stores when the halfExtent is written as a
    // plain member-wise assignment into the union: re-assigning the same object lets it prove the
    // slots are already zero (211 instructions vs the OG's 221). Taking a POINTER to the union
    // member defeats that proof and keeps the [esp+12],0 / [esp+16],0 stores -- the stores at
    // 0x004d84a4 and 0x004d84ac -- while preserving the attested const signature of
    // CreateReorientationMatrix. A volatile instead moves the two stores to the WRONG slots, and
    // three other statement orders measured worse (197 / 204 / 202); Y,Z,X here is the best at 206.
    sVec3Raw *he = &fr.u.halfExtent;
    *(Vector *)&box->raw[0] = origin;
    he->y = 0.0f;
    he->z = 0.0f;
    he->x = length;
    *(Vector *)&box->raw[12] = *(const Vector *)he;

    // The score ladder (this+0x94, an int). Offsets are evidence, NAMES are not: T2 stays open.
    // CODEGEN DEVICE (measured): the last two steps must accumulate IN PLACE on the memory lvalue
    // (*(int *)(this+0x94) += ...), not through an int score temp. The temp makes VC6 load
    // shell+0x14 into ECX and this+0x94 into EDX; the OG has them the other way round
    // (mov edx,[eax+20] then mov ecx,[ebx+148] at 0x004d8583). Flipping the OPERAND ORDER of the
    // temp form does not change the allocation; the in-place form does (+2 instructions, measured).
    // Both
    // branches of the flag test end by storing the score, which is what lets the OG tail-merge them
    // into the single `mov [ebx+00000094h],ecx` at 0x004d8574 that the bit-31 branch jumps INTO with
    // ecx = 0.
    // The shell is RE-READ from this+0x00 at every use and never cached in a local: the OG loads
    // [ebx] at 0x004d8525, again at 0x004d8583 and again at 0x004d8794. Caching it in a local makes
    // VC6 keep it live across the six calls in this function, which costs a fourth saved register --
    // push ebp at 0x004d8583 against the OG's three pushes -- and shifts the whole body.
    *(int *)((char *)this + 0x94) = 0;
    if (*(cCollisionShell **)this != 0) {
        if ((*(unsigned int *)((char *)this + 0x88) & 0x80000000u) != 0) {
            *(int *)((char *)this + 0x94) = 0;
        } else {
            if (*(int *)((char *)*(cCollisionShell **)this + 0x08) != 0)
                *(int *)((char *)this + 0x94) = 100000000;
            if (*(int *)((char *)*(cCollisionShell **)this + 0x04) != 0)
                *(int *)((char *)this + 0x94) += 100000;
            *(int *)((char *)this + 0x94) += *(int *)((char *)*(cCollisionShell **)this + 0x14);
            *(int *)((char *)this + 0x94) += *(int *)((char *)*(cCollisionShell **)this + 0x18) * 8;
        }
    }

    // The shape's own axis-aligned bounds, straight into the two buffers at the end of the frame.
    const Vector *pmax = ((sShapeBoundsView *)((char *)*(cCollisionShell **)this + 0x04))
                            ->sGetPmax(&fr.maxBuf);                  // 0x004f9340
    const Vector *pmin = ((sShapeBoundsView *)((char *)*(cCollisionShell **)this + 0x04))
                            ->sGetPmin(&fr.minBuf);                  // 0x004f91f0
    fr.bound.max = *pmax;
    fr.bound.min = *pmin;
    fr.centre = fr.bound.max;
    fr.centre.x = fr.bound.min.x + fr.bound.max.x;
    fr.centre.y = fr.bound.min.y + fr.bound.max.y;
    fr.centre.z = fr.bound.min.z + fr.bound.max.z;

    ((sVecOpView *)&fr.centre)->sScaleBy(0.5f);     // 0x004d8548

    *(Vector *)&fr.u.scratch = fr.bound.max;   // F+0x00's third job: the extent
    ((sVecOpView *)&fr.u.scratch)->sSubFrom(*(const sVecOpView *)&fr.bound.min);  // 0x004d8560
    ((sVecOpView *)&fr.u.scratch)->sScaleBy(0.5f);        // 0x004d8572

    // The eight sign triples, in the order the OG builds them -- the same 24 sign values the PS2 ctor
    // reads out of its static array, in the same order. Each is one 0x00404100 call. The `best`
    // initializer sits BEFORE them because the OG's `mov dword ptr [esp+36],0C9742400h` lands at
    // 0x004d864f, inside the first ctor's three-push window (between its `lea ecx,[F+0x68]` and its
    // `call`).
    fr.best = -1000000.0f;
    ((sVecCtorView *)&fr.corners[0])->sVec3(-1.0f, -1.0f, -1.0f);
    ((sVecCtorView *)&fr.corners[1])->sVec3( 1.0f, -1.0f, -1.0f);
    ((sVecCtorView *)&fr.corners[2])->sVec3(-1.0f,  1.0f, -1.0f);
    ((sVecCtorView *)&fr.corners[3])->sVec3( 1.0f,  1.0f, -1.0f);
    ((sVecCtorView *)&fr.corners[4])->sVec3(-1.0f, -1.0f,  1.0f);
    ((sVecCtorView *)&fr.corners[5])->sVec3( 1.0f, -1.0f,  1.0f);
    ((sVecCtorView *)&fr.corners[6])->sVec3(-1.0f,  1.0f,  1.0f);
    ((sVecCtorView *)&fr.corners[7])->sVec3( 1.0f,  1.0f,  1.0f);

    // The MAX of |point|^2 over the eight corners, where point = centre + extent * sign. Both operands
    // of the dot are the SAME address (0x004d8741 pushes what 0x004d874a loads into ECX), and `best`
    // never leaves memory while the dot result stays on the x87 stack.
    // CODEGEN DEVICE (measured): the X product is hoisted into prod BEFORE the point copy. Inline
    // in the assignment VC6 sinks ld [esp+12] / mul [esi-4] below the first store and emits the
    // second &point before the push; hoisting reproduces the OG's order (0x004d8700 fld / 0x004d8704
    // fmul / 0x004d8735 lea ecx,[esp+44] after the push). Four other spellings measured worse:
    // all three products hoisted (90), per-component assignment from centre with no struct copy
    // (197), no hoist at all (201), and reading centre instead of point (201).
    for (int i = 0; i < 8; i++) {
        float prod = fr.u.scratch.x * fr.corners[i].x;
        fr.point = fr.centre;
        fr.point.x = fr.point.x + prod;
        fr.point.y = fr.point.y + fr.u.scratch.y * fr.corners[i].y;
        fr.point.z = fr.point.z + fr.u.scratch.z * fr.corners[i].z;
        float len2 = ((const sVecDotView *)&fr.point)->sDot(*(const sVecDotView *)&fr.point);
        if (len2 > fr.best)
            fr.best = len2;
    }

    fr.bound.radius = (float)sqrt(fr.best);         // written LAST, then the whole record moves
    *(sRayBound *)((char *)*(cCollisionShell **)this + 0x1c) = fr.bound;

    // PS2 inlines what PC keeps out-of-line: both of these are already byte-DONE in this file.
    if (*(int *)((char *)this + 0x44) != -1) {
        Disable();                                // 0x004d8110
        Enable();                                 // 0x004d8150
    }
    *(unsigned int *)((char *)this + 0x88) |= 0x80000000u;
}

// File-scope constant initialiser (OG 0x004d78a0, 0xf bytes) -- fld [0x00536b94] / fadd st(0),st(0) /
// fstp [0x0067bb60] / ret. 0x00536b94 was READ from the image and holds 0x40490fdb == 3.14159274f, so
// this precomputes a full turn into 0x0067bb60. `fadd st(0),st(0)` is x + x, never x * 2.0f; VC6 cannot
// fold it because pi is an extern const. Thirteenth instance of the shape.
//
// NEITHER GLOBAL IS ORACLE-NAMED -- both names below are our address-anchored placeholders.
//
// TU ATTRIBUTION: this sits ON a TU boundary (the row before is src/spinner/cSpinner.cpp), so containment
// settles nothing. Placed here by the AFTER-SIDE rule under its 0x10-proximity guard, checked BOTH ways:
// the next rowed function is 0x004d78b0, exactly 0x10 later (this 0xf body plus its single 0x90 pad runs
// straight into it), AND no other unrowed member of the family resolves to that same next-row. One 2*PI
// per TU: none is claimed for this src -- note src/collision holds TWELVE translation units and none of
// them owns one yet, which is why that check is per-SOURCE-FILE and not per-directory. An inference from
// consistent cases, not an attested fact.
//
// Written as a NAMED function, not a file-scope global: the global form emits a `$E<n>` thunk whose
// number shifts when the TU gains another global. A named function has a stable mangled label.
extern float g_pi536b94;
extern float g_twopi67bb60;

void InitConst67bb60() { g_twopi67bb60 = g_pi536b94 + g_pi536b94; }

// =====================================================================================
// cCollisionObject::GetOBox(scOBox&) const  (OG 0x004d8330, 0x12b bytes)  and
// cCollisionObject::RayIntersect(const Vector&, const Vector&, cCollisionInfo&)  (OG 0x004d81b0,
// 0x14b bytes). Oracle names (LR2.MAP / PS2 twins GetOBox__16cCollisionObjectCFR6scOBox @0x00229ee0
// and RayIntersect__16cCollisionObjectFRC6VectorT1R14cCollisionInfo @0x00229c90, both scShell.cpp).
//
// NEITHER IS DECLARED in include/CollisionSystem.h, which is FROZEN this cycle, so both are written
// as out-of-line members of a local declared-only view -- the established tree idiom
// (src/control/ControlGeneric.cpp cRandSeedView::ReadSysClock, src/models/Models.cpp
// sROCullView::Helper4a9680). No header is touched, so no other TU has to be re-gated.
// =====================================================================================

// The cCollisionObject surface these two bodies touch. EVERY OFFSET IS EVIDENCE (each one is named
// below by the instruction that reads or writes it); NO FIELD NAME IS ATTESTED, and the offsets stop
// short of the scPartitionerInfo record already pinned at +0x3c.
struct cCollisionObjectObbView {
    cCollisionShell *shell;      // +0x00 -- mov ecx,[ebp]/[ebx]; NULL means "no geometry"
    Vector           position;   // +0x04 -- fadd [ebp+4/8/Ch] @0x004d8423, fadd [edi+0/4/8] @0x004d82bf
    Matrix           rotation;   // +0x10 -- lea ebx,[ebp+10h] @0x004d8416, lea ecx,[ebx+10h] @0x004d82c1. m[9] ENDS at +0x34.
    void            *pointer34;  // +0x34 -- mov edx,[ebx+34h] twice, stored to ci+0x28 AND ci+0x2c
    void GetOBox(scOBox &box) const;                                          // 0x004d8330
    unsigned RayIntersect(const Vector &a, const Vector &b, cCollisionInfo &ci); // 0x004d81b0
};

// The axis-aligned pair 0x004d8330 reads out of the shell at shell+0x20 / shell+0x2c. The ROLE is
// read off the arithmetic, which is the textbook AABB-to-OBB conversion: the two are SUMMED and
// scaled by 0.5 to make the centre, and [+0x2c] is the MINUEND of the difference scaled by 0.5 to
// make the half-extent -- so +0x2c is the max and +0x20 the min. Only that ROLE is inferred;
// NEITHER NAME IS ATTESTED, and no other row in this TU touches either offset.
struct scShellMinMaxView {
    char   pad[0x20];
    Vector min;                  // +0x20 -- the fadd addend and the fsub subtrahend
    Vector max;                  // +0x2c -- the block-copied base and the fsub minuend
};

// The sub-layout 0x004d8330 writes into the caller's scOBox. include/CollisionSystem.h:165 defines
// scOBox as a bare `float raw[15]` (with the layout evidence recorded there), so a second VIEW is
// needed to spell the fields -- this adds no offsets of its own, it only names the ones that header
// already documents: centre, the 3x3 row-major rotation, half-extent. 12 + 36 + 12 = 60 = 0x3c, the
// size that header corroborates three ways.
struct sOBoxWriteView {
    sVec3Raw pos;                // +0x00 raw[0..2]
    float    rot[3][3];          // +0x0c raw[3..11] -- three row-vectors, each scaled by the Matrix
    sVec3Raw half;               // +0x30 raw[12..14]
};

// 0x004f50e0 scPhysics::scPhysics() (ledger ps2_name; PS2 0x002292e0; rowed DONE in
// src/collision/ScPhysics.cpp, whose real `struct scPhysics` is file-local and so unusable here).
// Reached as a plain thiscall view method: lea ecx,[frame slot] / call, which is the OG's shape.
struct scPhysicsCtorView { void Ctor(); };

// 0x004d8190 -- cCollisionShell::RayIntersect(const Vector&, const Vector&, cCollisionInfo&), the
// row IMMEDIATELY before this one in the image (0x1a bytes, per its ledger row an ADJUSTED FORWARD to
// the same method on the shell's base class). NO BODY IS RECONSTRUCTED HERE: declared-only, so the
// call site emits one reloc-masked direct E8, exactly what the OG has at 0x004d82a0.
struct cShellRayView {
    unsigned RayIntersect(const Vector &a, const Vector &b, cCollisionInfo &ci);
};

// POOL SCALARS ARE WRITTEN AS FLOATING-POINT LITERALS HERE, NOT as externs to the banked copies.
// Measured with match_function_2.py: the OG shape is `fld dword ptr [mem] / fmul dword ptr [#]`,
// and only a literal produces it -- `x * g_half52f408` (extern float) emits the REVERSED
// `fld [#] / fmul [mem]`, a 12-instruction diff spread over 0x004d8330 and 0x004d81b0.
// 0.5f: the literal is NOT a second constant. It folded to the SAME pool slot -- the DIR32
//       reloc-addend check on 0x004d8330 reports 6/6 VERIFIED-RELOC-ADDEND against the OG's own
//       0x0052f408, so the linker resolved the literal to the banked address. Measured 2026-10-22.
// -1.0f: same literal form is used because it reproduces the OG's fld/fmul ORDER and emits no
//       fchs. Its resolved pool address is UNPROVEN for now: this function's instruction count
//       does not yet agree with the OG, and match_function_2.py skips RELOC-FIELD VERIFY in that
//       case, so no addend has been checked. TODO(C184): re-check once the counts align.
// Either way nothing is redefined here: src/data/PoolConstants.cpp keeps both definitions.

// cCollisionObject::GetOBox(scOBox&) const  (OG 0x004d8330, 0x12b bytes; PS2 0x00229ee0).
// Frameless: `push ebp / mov ebp,ecx`, NO sub esp, and ONE epilogue shared by the guard -- the early
// `jz` at 0x004d8338 lands on the `pop ebp` at 0x004d8457, ONE BYTE before `ret 4` at 0x004d8458, so the null check
// must be a single-return shape; a second `return` in the middle of the body splits the epilogue and
// cannot byte-match.
void cCollisionObjectObbView::GetOBox(scOBox &box) const
{
    const scShellMinMaxView *sh = (const scShellMinMaxView *)shell;
    if (sh == 0)
        return;
    sOBoxWriteView *ob = (sOBoxWriteView *)&box;
    const sVec3Raw *mn = (const sVec3Raw *)&sh->min;
    sVec3Raw &ce = ob->pos;
    ce = *(const sVec3Raw *)&sh->max;
    ce.x = mn->x + ce.x;
    ce.y = mn->y + ce.y;
    ce.z = sh->min.z + ce.z;
    ce.x = ce.x * 0.5f;
    ce.y = ce.y * 0.5f;
    ce.z = ce.z * 0.5f;
    sVec3Raw *hf = &ob->half;
    *hf = *(const sVec3Raw *)&sh->max;
    hf->x = hf->x - mn->x;
    hf->y = hf->y - mn->y;
    hf->z = hf->z - mn->z;
    hf->x = hf->x * 0.5f;
    hf->y = hf->y * 0.5f;
    hf->z = hf->z * 0.5f;
    float (*basis)[3] = (float (*)[3])ob->rot;
    for (unsigned row = 0; row < 3; ++row)
        for (unsigned col = 0; col < 3; ++col)
            if (row == col)
                basis[row][col] = 1.0f;
            else
                basis[row][col] = 0.0f;
    (*(Vector *)&ob->pos) *= rotation;
    ce.x = ce.x + position.x;
    ce.y = ce.y + position.y;
    ce.z = ce.z + position.z;
    (*(Vector *)&ob->rot[0][0]) *= rotation;
    (*(Vector *)&ob->rot[1][0]) *= rotation;
    (*(Vector *)&ob->rot[2][0]) *= rotation;
}

// The whole 0x48 frame of 0x004d81b0, tiled to the OG's MEASURED slots and declared in ONE local so
// VC6's liveness pass cannot re-pack them (the sRayFrame precedent above; see its comment). Slot map
// is from `sub esp,48h` + the three pushes, i.e. the steady esp the OG uses throughout (NOTE:
// match_function_2.py prints these displacements in DECIMAL):
//   [esp+12] F+0x00 arg1 transformed   [esp+24] F+0x0C arg2 transformed
//   [esp+36] F+0x18 the record's Vector    [esp+48] F+0x24 ... its Matrix
// F+0x24 + sizeof(Matrix) = 0x48 exactly, so the record ends on the frame and nothing else lives in it.
// The position+rotation PAIR seen as ONE record, cast from the address of `position`. This adds NO
// offset of its own (object +0x04 and +0x10 are already pinned by the view above). It exists because
// the OG materializes that address ONCE (`lea edi,[ebx+4]` @0x004d81c1) and keeps it LIVE IN A
// REGISTER ACROSS FOUR CALLS to its last use @0x004d82d3, deriving the MATRIX from that base as
// `[edi+0ch]` (@0x004d81c8 and @0x004d82b2) while ONE later use of the same address is spelled from
// `this` instead (`lea ecx,[ebx+10h]` @0x004d82c1) -- two bases for one address mean two different
// source expressions. Whether the pair is a real embedded record is UNPROVEN; only the arithmetic is.
struct sPosRotView {
    Vector position;             // record +0x00 (object +0x04)
    Matrix rotation;             // record +0x0c (object +0x10)
};

struct sRay81b0Frame {
    sVec3Raw a;                  // F+0x00 -- [esp+12], the copy of arg1
    sVec3Raw b;                  // F+0x0C -- [esp+24], the copy of arg2
    sVec3Raw recPos;             // F+0x18 -- [esp+36], the scPhysics record @+0x00
    Matrix   recMat;             // F+0x24 -- [esp+48], the record's transpose @+0x0c
};

// cCollisionObject::RayIntersect(const Vector&, const Vector&, cCollisionInfo&)
// (OG 0x004d81b0, 0x14b bytes; PS2 0x00229c90; __thiscall, ret 0Ch = three stack args).
// TWO SEPARATE FULL EPILOGUES -- `pop edi/esi/ebx / add esp,48h / ret 0Ch` FIRST at 0x004d82af (its pops start 0x004d82a9) AND again
// at 0x004d82f8 (its pops start 0x004d82e4), with the hit-path `jnz` at 0x004d82a7 jumping PAST the
// first one. So the source has
// two return statements; one shared epilogue cannot match. The miss epilogue carries NO
// `xor eax,eax` -- the 0 the OG returns IS the shell call's own 0, left in eax.
// WHY A RECORD POINTER AND NOT BARE MEMBER READS: the OG materializes the address of +0x04 ONCE
// (`lea edi,[ebx+4]` @0x004d81c1) and keeps it LIVE IN A REGISTER ACROSS FOUR CALLS to its last use
// @0x004d82d3, deriving the MATRIX from that base as `[edi+0ch]` (@0x004d81c8 and @0x004d82b2) while
// ONE later use of the same address is spelled from `this` instead (`lea ecx,[ebx+10h]` @0x004d82c1).
// Two bases for one address = two different source expressions, which is what this record pointer
// plus the `rotation` member below reproduce. Six spellings were measured on 2026-10-22 (record
// pointer, `Vector *pos` + `pos + 1`, the same non-const, a bound `const Vector &`, a 12-byte struct
// copy, and the matrix taken through the `rotation` MEMBER): four land identically at ours=102 /
// 46 matched, the member form at 101 / 44 and the struct copy at 107 / 41. All five toolchain
// backends give byte-identical output for every one of them.
unsigned cCollisionObjectObbView::RayIntersect(const Vector &a, const Vector &b, cCollisionInfo &ci)
{
    sRay81b0Frame fr;
    ((scPhysicsCtorView *)&fr.recPos)->Ctor();                 // 0x004f50e0
    const sPosRotView *pos = (const sPosRotView *)&position;     // lea edi,[ebx+4] -- live to end
    ((Matrix *)&fr.recMat)->Transpose(pos->rotation);            // 0x004a5040, arg = [edi+0ch]
    fr.recPos.x = pos->position.x;                                      // three dword copies, 0x004d81d5/1e1/1e8
    fr.recPos.y = pos->position.y;
    fr.recPos.z = pos->position.z;
    (*(Vector *)&fr.recPos) *= *(Matrix *)&fr.recMat;          // 0x004a4e00
    fr.recPos.x = fr.recPos.x * -1.0f;                         // negate the transformed position.
    fr.recPos.y = fr.recPos.y * -1.0f;                         //     LITERAL, not the banked extern:
    fr.recPos.z = fr.recPos.z * -1.0f;                         //     see the pool note above.
    fr.a = *(const sVec3Raw *)&a;
    fr.b = *(const sVec3Raw *)&b;
    (*(Vector *)&fr.a) *= *(Matrix *)&fr.recMat;
    fr.a.x = fr.a.x + fr.recPos.x;                             // only arg1 is shifted into the
    fr.a.y = fr.a.y + fr.recPos.y;                             //     record's space; arg2 is not
    fr.a.z = fr.a.z + fr.recPos.z;
    (*(Vector *)&fr.b) *= *(Matrix *)&fr.recMat;
    if (((cShellRayView *)shell)->RayIntersect(*(Vector *)&fr.a, *(Vector *)&fr.b, ci) == 0)
        return 0;                                              // epilogue one, ret at 0x004d82af
    ci.hitPoint *= pos->rotation;                                // lea [edi+0ch] 0x004d82b2, call 0x004d82b8
    ci.hitPoint.x = ci.hitPoint.x + pos->position.x;
    ci.hitPoint.y = ci.hitPoint.y + pos->position.y;
    ci.hitPoint.z = ci.hitPoint.z + pos->position.z;
    (*(Vector *)&ci.cx) *= rotation;                           // 0x004d82c1 -- [ebx+10h], via `this`
    ci.bodyA = (cAtomPhysics *)pointer34;                      // the SAME member is LOADED TWICE
    ci.bodyB = (cAtomPhysics *)pointer34;                      //     (0x004d82e1, 0x004d82e8)
    return 1;                                                  // epilogue two, ret at 0x004d82f8
}