// Camera.cpp — cCamera (game camera, cObject/cMobilePhysics subclass). PS2 twin: Camera.cpp / cCamera (LR2.MAP).
// PC cluster anchored by the class-registration factory: sinit @0x4b9a50 registers "cCamera" (0x54a354) → the
// cRegisterCamera object @0x679e98 (vtable 0x535ff0); its MakeGameObj @0x4b9a70 does `new(0x350)` then calls the
// cCamera ctor @0x4b9e40 (main vtable 0x536050, cMobilePhysics sub-vtable 0x536000 @+0x58). Accessors below are
// map-named against the PS2 cCamera method inventory by exact behavioral fingerprint (HIGH per-method).
//
// Field offsets used: +0x180 = target-object pointer (a cObject-family object; its GetCameraMode is virtual
// at vtable+0x40, same slot cCamera uses).
//
// *** THIS FILE WAS RECONSTRUCTED 2026-08-07 after an unsafe write truncated it to 0 bytes (a non-latin-1
// character in a Python `open(p,'w')` payload: the open truncates, then the encode raises). Lines 1..115 are
// verbatim from a pre-truncation dump; everything below was rebuilt against the surviving goldens in
// src/camera/goldens/ and the evidence preserved in status.json. USE THE Write/Edit TOOLS FOR SOURCE --
// never `io.open(path,'w').write(...)`. ***

void operator delete(void *p);                   // @0x004a41b0

#include "Camera.h"   // cCamera spine (this TU owns the accessor/dtor bodies below)
#include "Maths.h"    // Vector / Matrix / Quaternion — needed this high up for cCamera::Use's locals and
                      // for the renderer vtable view's SetViewTransform signature below
#include "TerrainOcclusion.h"  // pOcclusionDeter @0x0067bafc + SetViewpoint (cCamera::Use retargets it)

// The global camera-system manager object @0x549dfc; ~cCamera vcalls its vtable slot +0xbc (index 47) with
// the camera's target/pole record (+0x1c4) to detach the dying camera. Placeholder-virtual view (47 pad
// slots) so the slot lands at +0xbc; names of the pads are irrelevant (declared-only).
struct cCamSysMgr {
    virtual void p00(); virtual void p01(); virtual void p02(); virtual void p03(); virtual void p04();
    virtual void p05(); virtual void p06(); virtual void p07(); virtual void p08(); virtual void p09();
    // Slot 10 (+0x28) and slot 14 (+0x38) are cCamera::Use's two renderer calls. PS2 uses +0x30 / +0x40 —
    // the PS2 = PC + 8 rule. Slot 10 takes SIX args on PC but only five on PS2: the PC build appends the
    // camera's mode field (@+0x314) as a trailing argument. Follow the PC.
    virtual void SetProjection(float fov, int a, int b, float c, int d, int mode); // slot 10 -> +0x28
    virtual void p11(); virtual void p12(); virtual void p13();
    virtual void SetViewTransform(const Matrix &m, const Vector &v);            // slot 14 -> +0x38
    virtual void p15(); virtual void p16(); virtual void p17(); virtual void p18(); virtual void p19();
    virtual void p20(); virtual void p21(); virtual void p22(); virtual void p23(); virtual void p24();
    virtual void p25(); virtual void p26(); virtual void p27(); virtual void p28(); virtual void p29();
    virtual void p30(); virtual void p31(); virtual void p32(); virtual void p33(); virtual void p34();
    virtual void p35(); virtual void p36(); virtual void p37(); virtual void p38(); virtual void p39();
    virtual void p40(); virtual void p41(); virtual void p42(); virtual void p43(); virtual void p44();
    virtual void p45(); virtual void p46();
    virtual void DetachCamera(void *rec);   // slot 47 -> vtable +0xbc
};
// Slot 44 (vtable +0xb0) is the ATTACH side of DetachCamera: InitialiseObject hands it the camera's
// full-screen viewport rect BY VALUE and stores the record it returns at +0x1c4, which is exactly what
// ~cCamera later passes to DetachCamera. PS2 uses slot +0xb8 and passes the rect by POINTER — the PS2 =
// PC + 8 slot rule again. Declared as a separate view so the 47-pad one above stays untouched.
struct cCamSysMgrAttach {
    virtual void q00(); virtual void q01(); virtual void q02(); virtual void q03(); virtual void q04();
    virtual void q05(); virtual void q06(); virtual void q07(); virtual void q08(); virtual void q09();
    virtual void q10(); virtual void q11(); virtual void q12(); virtual void q13(); virtual void q14();
    virtual void q15(); virtual void q16(); virtual void q17(); virtual void q18(); virtual void q19();
    virtual void q20(); virtual void q21(); virtual void q22(); virtual void q23(); virtual void q24();
    virtual void q25(); virtual void q26(); virtual void q27(); virtual void q28(); virtual void q29();
    virtual void q30(); virtual void q31(); virtual void q32(); virtual void q33(); virtual void q34();
    virtual void q35(); virtual void q36(); virtual void q37(); virtual void q38(); virtual void q39();
    virtual void q40(); virtual void q41(); virtual void q42(); virtual void q43();
    virtual void *AttachCamera(sViewRect r);   // slot 44 -> vtable +0xb0
    // Slot 45 (+0xb4) is what cCamera::SetDimensions calls -- a VIRTUAL call on the same renderer object
    // (`mov ecx,[0x00549dfc]; mov eax,[ecx]; call [eax+180]`), not the direct call an earlier
    // reconstruction assumed. The rect goes in the outgoing arg area FIRST and the camera's viewport
    // record (+0x1c4) is pushed last, so the record is the leftmost parameter.
    virtual void SetViewportRect(void *rec, cRect r);   // slot 45 -> vtable +0xb4
};
// 0x00549dfc is the cRenderer god-object singleton. This TU's view type is kept (it encodes the slots
// this consumer uses) but reaches the ONE canonical global by cast -- a cast-only view adds no symbol.
struct cRenderer;
extern cRenderer *gpRenderer;   // 0x00549dfc (the canonical name for this object)
extern cCamera   *gCurrentCamera;     // 0x00679ef0
extern int cCamera_vt;                // 0x00536050  primary
extern int cCamera_vt58;              // 0x00536000  derived secondary @+0x58
extern int cFadableBase_vt58;         // 0x00531c3c  base secondary vtable restored before base dtor

// cRenderObject::SetDistanceScalar(float,float) — STATIC on PS2 (the twin passes no `this`), so a free
// function here; that is what emits the OG's bare `call` + `add esp,8`. [declared-only]
extern void SetDistanceScalar(float scalar, float ref);   // 0x004aa3c0

// cCamera::Use()  (OG 0x004ba280, 0xef bytes; PS2 0x00208140, 244B) — make this the current camera and push
// its transform to the renderer. Body-confirmed 1:1 against the twin, which names every callee. Build the
// view matrix from the camera's quaternion (@+0x194) into a LOCAL Matrix, copy the eye position (@+0x188)
// into a LOCAL Vector, and hand both to renderer slot +0x38. Then pick the field of view -- @+0x1a4 when the
// mode field (@+0x314) is set, else @+0x31c -- and push it with four more fields plus the mode itself to
// slot +0x28. Finally, if the "affects world" flag (@+0x1cc) is set, retarget the occlusion determiner (when
// one exists) and set the render distance scalar, using 90.0f in mode 1.
void cCamera::Use()
{
    gCurrentCamera = this;
    SetCameraActive();
    Matrix m;
    m = m_eyeQuat;
    // The OG forms ONE pointer to the eye position and reads y/z through it (`[ecx+4]`, `[ecx+8]`).
    Vector v = m_eyePos;
    ((cCamSysMgr *)gpRenderer)->SetViewTransform(m, v);
    // Written mode-FIRST so the non-zero case is the FALLTHROUGH, as the OG has it (`test/jz` to the
    // zero case) — the common-branch-fallthrough lever.
    float fov;
    if (m_projMode != 0)
        fov = m_fov;
    else
        fov = m_altFov;
    ((cCamSysMgr *)gpRenderer)->SetProjection(fov, m_proj1d0, m_proj1d4, m_viewDist, _unk1ac, m_projMode);
    if (m_affectsWorld != 0) {
        if (pOcclusionDeter != 0)
            pOcclusionDeter->SetViewpoint(*this);
        float s;
        if (m_projMode == 1)
            s = 90.0f;
        else
            s = m_fov;
        SetDistanceScalar(s, 90.0f);   // OG: `push 0x42b40000` -- a constant, not the +0x1a8 field
    }
}

#include "MobilePhysics.h"   // cMobilePhysics spine -- this TU owns the accessor bodies below
#include "PoolConstants.h"   // g_zero52f2f0, g_one52f2d0
float g_timeStep5790d4 = 0.0f;   // 0x005790d4 -- the frame timestep StoreCamVel divides by

// --- cCamera accessors -------------------------------------------------------------------------
// Constants below are READ FROM THE OG, not remembered: GetObjectSize `b8 50 03 00 00` = 0x350,
// GetCameraMode `b8 03 00 00 00` = 3, GetPoleParams stores 0xc0800000/0x3fc00000 = -4.0f/1.5f, and
// GetBackAndAboveParams stores 0xc0e00000/0x40200000 = -7.0f/2.5f. Note the OG writes those floats with
// `mov dword ptr [eax],imm32`, which is what VC6 /O2 does for a constant store.
int cCamera::GetObjectSize() { return 0x350; }
int cCamera::GetCameraMode() { return 3; }
// Tail-jumps through the target object's slot 16 (`mov ecx,[ecx+0x180]; mov eax,[ecx]; jmp [eax+0x40]`).
int cCamera::GetTargetCameraMode() { return m_target->objSlot16(); }   // cObject slot 16 = GetCameraMode
// Both are the SAME 7-byte body `fld [0x0052f2f0]; ret` and ICF-fold onto one address (0x004ba130).
// 0x0052f2f0 is the pooled 0.0f (PoolConstants.h g_zero52f2f0) -- VC6 sources a float literal from the
// constant pool rather than emitting fldz.
float cCamera::GetRequiredQuatInterpolant() { return 0.0f; }
float cCamera::GetTargetInterpolant()       { return 0.0f; }
void cCamera::GetPoleParams(float &pole, float &height)        { pole = -4.0f; height = 1.5f; }
void cCamera::GetBackAndAboveParams(float &back, float &above) { back = -7.0f; above = 2.5f; }

// --- cMobilePhysics accessors (this TU owns them; see status.json, audited BY ADDRESS) -----------
// Field map used below, all read off the OG: +0x0c flags, +0x10 quaternion, +0x20 position,
// +0x2c rotation matrix, +0x5c old position, +0x68 old quaternion, +0x9c physics group,
// +0xa4 parent-physics pointer. Every one of the parent-aware accessors has the same shape: when a
// parent exists the call is FORWARDED to it as a TAIL JUMP, otherwise a pointer to this object's own
// field is returned.
int cMobilePhysics::GetPhysicsGroup()   { return m_physGroup; }
int cMobilePhysics::GetpParentPhysics() { return (int)m_parentPhysics; }
// `cmp [esp+4],0; jne; push 1; pop eax; jmp; mov eax,[ecx+0xc]; not eax; and eax,1`.
int cMobilePhysics::IsMobile(int checkMobileFlag) const
{
    if (checkMobileFlag == 0)
        return 1;
    return ~m_physFlags & 1;
}
// THE PARENT BRANCH DELEGATES TO A SIBLING HELPER, IT DOES NOT RECURSE. Two wrong readings were tried and
// measured before the bytes settled it: calling the same method through the parent pointer emits a VIRTUAL
// dispatch (`mov edx,[eax]`) where the OG has a direct `jmp`, and qualifying it (`p->cMobilePhysics::...`)
// lets MSVC turn the tail recursion into a LOOP (control flow 100% -> 40%). The OG's `jmp` at 0x0042f2be
// resolves to 0x004A6E00, which MobilePhysics.h already names GetAttachedPos -- and `ecx` is UNCHANGED at
// the jump, so the callee receives `this`, not the parent. Each of the five delegates to its own
// GetAttached*/SetAttached* helper. Reading the +0xa4 field ONCE (just for the test) is what emits the
// OG's `mov eax,[ecx+0A4h]; test eax,eax`.
Vector *cMobilePhysics::GetPosition() const
{
    if (m_parentPhysics == 0)
        return (Vector *)&m_pos;
    return GetAttachedPos();
}
Matrix *cMobilePhysics::GetRotationMat() const
{
    if (m_parentPhysics == 0)
        return (Matrix *)&m_rotMat;
    return GetAttachedMat();
}
Quaternion *cMobilePhysics::GetQuaternion() const
{
    if (m_parentPhysics == 0)
        return (Quaternion *)&m_quat;
    return GetAttachedQ();
}
// Struct assignments, NOT copy loops: the OG emits inline `movs` runs (3 dwords for the Vector, 4 for
// the Quaternion), which is what a whole-struct assign compiles to.
int cMobilePhysics::GetOldPQ(Vector &pos, Quaternion &q) const
{
    pos = m_oldPos;
    q   = m_oldQuat;
    return 1;
}
void cMobilePhysics::SetPosition(const Vector &p)
{
    if (m_parentPhysics == 0)
        m_pos = p;
    else
        SetAttachedPos(p);
}
// The no-parent arm ALSO refreshes the rotation matrix from the new quaternion: after the 16-byte copy
// the OG does `add ecx,0x2c` and calls with the quaternion pushed -- Matrix::operator=(const Quaternion&).
void cMobilePhysics::SetOrientation(const Quaternion &q)
{
    if (m_parentPhysics == 0) {
        m_quat = q;
        m_rotMat = m_quat;
    } else {
        SetAttachedQ(q);
    }
}
// Latch position and orientation through the VIRTUAL getters (slots 5 and 7 -> `call [eax+0x14]` and
// `call [eax+0x1c]`), so a parented object stores its parent's values.
void cMobilePhysics::StoreOldPQ()
{
    m_oldPos  = *GetPosition();
    m_oldQuat = *GetQuaternion();
}

// cCamera::GetZOrder(const Vector *v)  (OG 0x004ba370, 0x3a bytes) -- painter's-order depth key: the
// vector from the camera's eye to `v`, projected onto the camera's forward axis (+0x308..+0x310, the
// third matrix column StoreSubFrameState writes). The eye comes from the SECONDARY base's virtual
// GetPosition (`mov eax,[esi+0x58]; lea ecx,[esi+0x58]; call [eax+0x14]`). Terms are emitted z, y, x
// with two `faddp`s, so they are written in that order here.
float cCamera::GetZOrder(const Vector *v)
{
    Vector *eye = GetPosition();
    return (v->z - eye->z) * m_forward.z
         + (v->y - eye->y) * m_forward.y
         + (v->x - eye->x) * m_forward.x;
}

// --- the mode-dispatch views -------------------------------------------------------------------
struct cCamSelfView {
    virtual void s00(); virtual void s01(); virtual void s02(); virtual void s03();
    virtual void s04(); virtual void s05(); virtual void s06(); virtual void s07();
    virtual void s08(); virtual void s09(); virtual void s10(); virtual void s11();
    virtual void s12(); virtual void s13(); virtual void s14(); virtual void s15();
    virtual void s16(); virtual void s17(); virtual void s18(); virtual void s19();
    virtual void s20();
    virtual int  GetTargetCameraMode();   // slot 21 -> call [edx+0x54]
    // Slots 22..24 READ OUT OF cCamera's PRIMARY VTABLE 0x00536050 (bytes at 0x005360a4), not guessed:
    //   +0x58 slot 22 -> 0x004ba130  GetRequiredQuatInterpolant
    //   +0x5c slot 23 -> 0x00403910  the SHARED `xor eax,eax; ret` stub -- cCamera does NOT override it,
    //                                so for a plain cCamera this returns NULL and only a subclass that
    //                                overrides it (e.g. cCinematicCamera) takes the interpolating arm.
    //   +0x60 slot 24 -> 0x004ba130  GetTargetInterpolant, ICF-folded onto slot 22's body
    // Slot 23's NAME is by elimination: it returns a Quaternion* (LookFromObjectCentre null-tests it and
    // dereferences it), and cCamera::GetRequiredQuat() is the only unrowed oracle cCamera method of that
    // shape (PS2 0x00208B40, 8 bytes = a bare return). [name INFERRED]
    virtual float       GetRequiredQuatInterpolant2();  // slot 22 -> call [eax+0x58]
    virtual Quaternion *GetRequiredQuat();              // slot 23 -> call [eax+0x5c]
    virtual float       GetTargetInterpolant2();        // slot 24 -> call [eax+0x60]
};
// The per-mode handlers the switch dispatches to. ALL FIVE ARE NOW NAMED (2026-08-07) -- see Camera.h and
// status.json: case 3 is cCamera::FlyCamera, and the other four are the four Camera.cpp methods taking
// cAtomPhysics*, pinned by arity plus the adjacent Get*Params getters. [declared-only; masked relocs]
// These four handlers are cCamera OWN METHODS, all four oracle-attested (LR2.MAP: 
// LookFromObjectCentre 002089F0, CameraOnPole 00208B70, CameraBackAbove 00208D20,
// PointAtObjectFromHost 00209210). They are declared on cCamera in Camera.h, so UpdatePhysics calls
// them directly -- no invented-view alias class (the old cCamModeHandlers view made even the already
// implemented LookFromObjectCentre an unresolved external).
// --- views used to reproduce the OG's VIRTUAL dispatch in cCamera::UpdatePhysics ------------------
// The object cCamera holds at +0x180 (its current target). Only slot 17 is reached, and the OG calls it
// with (this, &mode) -- exactly the SpecialCameraControl(cCamera*, int&) that slot 17 was pinned to.
struct cCamTargetView {
    virtual void t00(); virtual void t01(); virtual void t02(); virtual void t03();
    virtual void t04(); virtual void t05(); virtual void t06(); virtual void t07();
    virtual void t08(); virtual void t09(); virtual void t10(); virtual void t11();
    virtual void t12(); virtual void t13(); virtual void t14(); virtual void t15();
    virtual void t16();
    virtual int  SpecialCameraControl(cCamera *cam, int &mode);   // slot 17 -> call [eax+0x44]
};

// cCamera::UpdatePhysics()  (OG 0x004ba930; CODE size 0x9d, then a 0x14-byte jump table at 0x004ba9d0)
// -- vtable slot 8 / secondary slot 11 (its @88@ thunk 0x004bb190 jumps here).
// Ask the current target object whether it wants to drive the camera itself (slot 17); if it does, return
// the mode it wrote. Otherwise dispatch on the camera's own target mode to a per-mode handler.
// CASE ORDER IS LOAD-BEARING: the jump table at 0x004ba9d0 lists case0 -> 0x004ba982, case1 -> 0x004ba98e,
// case2 -> 0x004ba9a5, case3 -> 0x004ba99a, case4 -> 0x004ba9b1 -- i.e. case 3's block is emitted BEFORE
// case 2's. The cases are written here in emitted-block order (0, 1, 3, 2, 4) so MSVC lays them out the
// same way; sorting them numerically would swap two blocks.
int cCamera::UpdatePhysics()
{
    cCamTargetView *target = (cCamTargetView *)m_target;
    if (target == 0)
        return 0;

    int mode = 0;
    if (target->SpecialCameraControl(this, mode) != 0)
        return mode;

    cAtomPhysics *ctx = m_target->m_physics;
    if (ctx == 0)
        return 0;

    switch (((cCamSelfView *)this)->GetTargetCameraMode()) {
    case 0:  return LookFromObjectCentre(ctx);
    case 1:  return CameraOnPole(ctx);
    case 3:  return FlyCamera();
    case 2:  return CameraBackAbove(ctx);
    case 4:  {
        cAtomPhysics *aux = m_host->m_physics;
        return PointAtObjectFromHost(aux, ctx);
    }
    }
    return 0;
}

// cCamera::SetDimensions(cRect r)  (OG 0x004ba810, 0x57 bytes; PS2 SetDimensions__7cCameraF5cRect
// 0x002086E0). The rect is taken BY VALUE -- LR2.MAP mangles the parameter `5cRect`, the terminator is
// `ret 16` (four dwords), and the PC body copies those four dwords straight into the outgoing arg area.
// Hand it to renderer slot +0xb4 together with the camera's viewport record (+0x1c4), then store the
// rect at +0x1b0.
void cCamera::SetDimensions(cRect r)
{
    ((cCamSysMgrAttach *)gpRenderer)->SetViewportRect(m_viewport, r);
    m_viewRect = r;
}

// cCamera::StoreSubFrameState(const Vector &pos, const Quaternion &quat)
//   OG 0x004ba870, 0xb7 bytes; PS2 0x00208760/0xB8. Name AND signature attested (LR2.MAP 7484 + 13677);
//   the terminator `c2 08 00` = two pushed args confirms the signature from the binary.
// The body is STRAIGHT-LINE and its 0x30 frame is fully accounted for by Vector(12) + Matrix(36) = 48.
// The scaled position is ONE Vector local (contiguous slots, then rewritten in place) -- `Vector p = pos;`
// then three in-place `+=`. The operator is ADD: `d8 /0` is fadd and `d8 /1` is fmul, so +0x330..+0x338 is
// a position OFFSET, not a scale. The call at 0x004ba8c2 is 0x004a4d30 = Matrix::operator=(const
// Quaternion&). The three trailing flds read the Matrix at +8/+0x14/+0x20 = m[2],m[5],m[8] = column 2.
// PARKED at 88.0% skeleton / 100% control-flow, 50 vs 50 insns -- a REGISTER-ALLOCATION FLOOR (all five
// backends return exactly 88.0%). Rejected levers, do not retry: naming m[5]/m[8] as locals (-> 76.0),
// swapping the +0x188/+0x194 store order (-> 66.0).
void cCamera::StoreSubFrameState(const Vector &pos, const Quaternion &quat)
{
    Vector p = pos;
    p.x += m_eyeOffset.x;
    p.y += m_eyeOffset.y;
    p.z += m_eyeOffset.z;

    Matrix m;
    m = quat;

    // NAMED LOCAL, load-bearing: the OG issues `fld [m+8]` IMMEDIATELY after the operator= call and only
    // then copies the quaternion, so the first column element is read into a local up here.
    float fwd = m.m[2];

    m_eyeQuat = quat;
    m_eyePos = p;

    m_forward.x = fwd;
    m_forward.y = m.m[5];
    m_forward.z = m.m[8];
}

// cCamera::StoreCamVel()  (OG 0x004ba9f0, 0x9a bytes; PS2 StoreCamVel__7cCameraFv 0x00208980)
// NAME INFERRED BY ELIMINATION: LR2.MAP attests cCamera::StoreCamVel() in Camera.cpp and it is the only
// cCamera function in this size class left unaccounted for; corroborated by StoreSubFrameState above,
// which stores the "old" position this differences against. A countdown at +0x348 suppresses the
// calculation and decrements instead -- what you want for the first frames after a camera cut.
// PARKED at 40.0% skeleton / 100% control-flow. ORDER TAKEN FROM THE OG: all THREE subtractions are
// computed FIRST, and only THEN is the reciprocal formed and each component scaled. Next untried lever
// is the single-base-pointer idiom (`add ecx,0x118`, reaching the old position as `[ecx-0x64]`). Note
// there is NO binary Vector::operator-, so the 16-byte temp is not an operator return slot.
void cCamera::StoreCamVel()
{
    if (m_velSuppress != 0) {
        m_velSuppress = m_velSuppress - 1;
        return;
    }
    Vector d(m_pos.x - m_oldPos.x,
             m_pos.y - m_oldPos.y,
             m_pos.z - m_oldPos.z);
    float inv = g_one52f2d0 / g_timeStep5790d4;
    Vector v(d.x * inv, d.y * inv, d.z * inv);
    m_vel = v;
}

// cCamera::LookFromObjectCentre(cAtomPhysics *phys)  (OG 0x004baa90, 0xa6 bytes; PS2 0x002089F0)
//   Camera-mode handler for CASE 0 of the switch in UpdatePhysics above.
// SIZE 0xa6, not the 182-byte address gap: SIX bytes of leading `90` padding and TEN trailing.
// *** THE ARM STRUCTURE WAS MIS-READ ONCE: the `eb 22` ending the first arm does NOT jump to the
// epilogue; it lands at 0x004bab09 = `mov eax,[esi+0x58]`, the head of a SHARED TAIL. Both arms fill the
// SAME 16-byte Quaternion local and the tail consumes it. Reading it as jump-to-exit made the
// interpolated result look computed-then-discarded -- the kind of "the OG does something senseless"
// conclusion that should send you back to the bytes. ***
// Slots 5/7/8/9 on the +0x58 secondary base are already named in MobilePhysics.h; slots 22..24 were read
// out of cCamera's primary vtable (see cCamSelfView). Non-null is the FALL-THROUGH because the OG's
// `test edi,edi` / `jz` sends the NULL case to the branch target.
int cCamera::LookFromObjectCentre(cAtomPhysics *phys)
{
    // NO local for `this + 0x58`. The OG keeps only THREE registers live (esi = this, ebx = phys,
    // edi = the slot-23 result) and re-derives the secondary base each time it needs it -- `lea
    // ecx,[esi+0x58]` for the getter and `add esi,0x58` for the two setters at the tail. Holding it in
    // a local costs a fourth register and MSVC emits an extra `push ebp`.
    cCamSelfView *self = (cCamSelfView *)this;

    Quaternion q;
    Quaternion *req = self->GetRequiredQuat();
    if (req != 0) {
        q = *GetQuaternion();
        q.LinearInterpolatation(*req, q, self->GetTargetInterpolant2());
    } else {
        q = *((cMobilePhysics *)phys)->GetQuaternion();
    }

    SetOrientation(q);
    SetPosition(*((cMobilePhysics *)phys)->GetPosition());
    // Returns 1, NOT 16. The tail is `b8 01 00 00 00` = `mov eax,1`; an earlier hand-decode read those
    // bytes as 0x10 and wrote 16. The matcher caught it as a single clean LOGIC diff at 98.4 percent.
    return 1;
}

// cCamera::~cCamera()  (OG 0x004ba160, 0x59 bytes) -- and, from this ONE definition, three more banked
// symbols: the scalar deleting destructor ??_G 0x004ba140, the `@88@` dtor adjustor thunk 0x004bb1a0 and
// (via the virtual UpdatePhysics above) 0x004bb190. Only the two statements below are source; MSVC emits
// the rest by itself -- both vptr stores at the top (`mov [esi],<vt>` / `mov [edi],<vt58>` with
// edi = this+0x58), the base-secondary-vtable restore through the `neg eax; sbb eax,eax; and eax,edi`
// null-guard idiom, and the base destructor call. Do NOT hand-write any of those.
// The flag test is `test byte ptr [esi+8],1` / `jne` -- it SKIPS the detach when bit 0 is SET, so the
// source condition is `== 0`.
cCamera::~cCamera()
{
    if ((m_objControl & 1) == 0)
        ((cCamSysMgr *)gpRenderer)->DetachCamera(m_viewport);
    if (gCurrentCamera == this)
        gCurrentCamera = 0;
}

// cCamera::InitialiseObject()  (OG 0x004ba1c0, 0xa3 bytes) -- vtable slot 4.
// Unless the "no viewport" flag is set (`test dword ptr [esi+8],0x00800000`), default the camera's rect
// to the full screen when its width (+0x1b8) is still zero, then hand that rect BY VALUE to renderer
// slot +0xb0 (AttachCamera) and keep the record it returns at +0x1c4 -- exactly the record ~cCamera
// later passes to DetachCamera at slot +0xbc. Then run the base initialiser and, if +0x1c0 is set, make
// this camera current.
// Both call targets were resolved from the OG, not assumed: the unconditional one at 0x004ba23f goes to
// 0x004A2F10 = cObject::InitialiseObject (the BASE call), and the conditional one at 0x004ba25a goes to
// 0x004BA3B0 = cCamera::SetCameraActive. The global 0x0065307c is g_screenSize, already in Camera.h.
// NAMED LOCAL for +0x1c0: the OG loads it into eax BEFORE zeroing +0x348 and only then tests it.
void cCamera::InitialiseObject()
{
    if ((m_objControl & 0x00800000) == 0) {
        if (m_viewRect.w == 0) {
            m_viewRect.y = 0;
            m_viewRect.x = 0;
            m_viewRect.w = g_screenSize->w;
            m_viewRect.h = g_screenSize->h;
        }
        m_viewport = ((cCamSysMgrAttach *)gpRenderer)->AttachCamera(m_viewRect);
    }
    cObject::InitialiseObject();
    int active = m_active;
    m_velSuppress = 0;
    if (active != 0)
        SetCameraActive();
}

// cRenderObject's vtable slot 1 is the actual draw. cRenderObject declares no virtuals (adding one
// would change its layout for every owner), so the dispatch goes through a .cpp-local placeholder view.

// cMobilePhysics::ZeroKineticEnergy()  (OG 0x0042f240, 0x6d bytes; PS2 0x002095a0, 88 bytes)
//
// Slot 19 of the physics vtable and the BASE that 26 of the 30 classes take, so this one body serves most
// of the hierarchy. Named from the rowed exemplar cLegoCar::ZeroKineticEnergy 0x004449a0 sitting in the
// same slot, and LR2.MAP attests ZeroKineticEnergy__14cMobilePhysicsFv in Camera.cpp -- which is this TU.
//
// Zero the four velocity/acceleration Vectors at +0xcc, +0xc0, +0xb4 and +0xa8, in that DESCENDING order.
// The `sub esp,0xc` frame plus the `mov [esp+N],0` / `mov reg,[esp+N]` shuffle is ONE stack-built
// `Vector(0,0,0)` being copy-assigned four times -- not twelve separate float stores. Writing it as four
// struct assignments from a single named temporary is what produces that frame.
void cMobilePhysics::ZeroKineticEnergy()
{
    Vector z(0.0f, 0.0f, 0.0f);
    m_angVel      = z;   // +0xcc
    m_vel         = z;   // +0xc0
    m_angMomentum = z;   // +0xb4
    m_linMomentum = z;   // +0xa8
}
