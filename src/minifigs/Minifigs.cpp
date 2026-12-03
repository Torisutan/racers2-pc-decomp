// Minifigs.cpp — cLegoMiniFig (PC reconstruction). PS2 oracle: Minifigs.cpp / class cLegoMiniFig.
// Reconstructed leaf-up; see include/Minifigs.h for layout/anchors. Backend: TBD (sweep the batch).

#include "CollisionSystem.h"   // cCollisionSystem::Enable/DisableCollisions @0x004b9850/0x004b9830
#include "Minifigs.h"
#include "Maths.h"     // Vector (hit->z)
#include "Skeleton.h"  // cSkeleton::HeadOverride (0x4c26e0) — head look-override
#include "AnimMaster.h" // cAnimMaster::InitAnimIntoSlot/SetManualBlend/SetManualSpeed + cAnimElem (SetNextBuilderAnim)
#include "Bodyparts.h"   // cBodypartManager::CacheFace 0x0044e190 (attested)
#include "Foyer.h"   // cFoyerManager @0x0055447c (full type for the calls below)
#include "Textures.h"   // cMaterialProps / cMatPropBlock -- InitialiseShield builds one
#include "ControlInterface.h"   // cControlInterface::GetController 0x004b7f60 (plan row 56)
#include "ControlGeneric.h"     // cController::GetRealDevice 0x004b7dd0 (plan row 55)
#include "LegoRacer.h"          // cLegoRacer fields (ShutDownObject, ModeInitDriving, UpdatePhysics)
#include "StoryControl.h"       // RaceData() -- the typed gpRaceData view (player records)
extern cControlInterface *g_controlInterface;   // 0x0054a330 (same spelling as include/GameControl.h:29)

#define F(o)  (*(int *)((char *)this + (o)))

// shared pooled float const @0x0052f2f0 (0.0f; the car-hit z threshold — PS2 body compares against 0.0).
// Was `extern const float gFloat_52f2f0;` -- see the note in src/car/LegoCar.cpp (const mangles as @@3MB).
extern float g_zero52f2f0;   // 0x0052f2f0 (= 0.0f; shared pool constant, see PoolConstants.h)

// cLegoMiniFig::TellMiniFigAboutCarHit(Vector*)  (OG 0x0044fe60, 0x5d; PS2 0x28f980) -- set the minifig's lean
// (+0x108 sideways, +0x10c forward) from the car-hit direction: lean right (+0.2) when the hit z (+8) is
// positive, else lean left (-0.2); the forward lean (+0x10c) is always +0.2. (PC duplicates the +0x10c store
// into each branch with an early return.)
void cLegoMiniFig::TellMiniFigAboutCarHit(Vector *hit)
{
    Vector v = *hit;
    if (v.z > g_zero52f2f0) {
        leanSide = 0.2f;
        leanFwd = 0.2f;
        return;
    }
    leanSide = -0.2f;
    leanFwd = 0.2f;
}

// Each Pick* re-skins a model reached through the pointer chain `this-><o>->0x48->0x8`. There are TWO
// sub-objects on the minifig, confirmed from the OG `mov reg,[esi+off]` first hop of each Pick*:
// the BODY group @+0x64 (Torso @+0x98, Legs @+0x9c) and the HEAD group @+0x68 (Head/Expression @+0xa0).
// The chain ENDS in a cModel * and that pointer is the callee's `this`: the OG PickLegs 0x0044f610 is
//   mov ecx,[0x00554494]; push idx; call 0x0044d920 GetLegTextureID; mov edx,[esi+0x64]; mov edi,eax;
//   mov ecx,[esi+0x9c]; mov eax,[edx+0x48]; push edi; push ecx; mov ecx,[eax+8];
//   call 0x004a95b0; mov [esi+0x9c],edi; ret 4      (e8 74 9f 05 00 at 0x0044f637)
// and 0x004a95b0 is cModel::ReplaceTexture(int,int) per LR2.MAP -- NOT an invented cPartSwapper::SwapPart.
// (These offsets are masked by the all-immediates-masked legacy skeleton, so a wrong one passes verify_tu;
// use tools/audit_bytematch.py to catch it. A prior shared-0x64 macro had Head/Expression off-by-4.)
// (27.11.2026: the chain is now spelled through real members -- cObject::m_renderObject (+0x48) and
// cRenderObject::m_model (+0x08) -- instead of the former PART_MODEL offset macro.)

// cLegoMiniFig::GetObjectSize()  (OG 0x0044f530, 6B) — the object size, for the game-object allocator.
int cLegoMiniFig::GetObjectSize()
{
    return 0x198;
}

// The Pick* part setters (OG 0x0044f5d0/610/650/690). Each resolves a part from the global part
// manager and swaps it in for the current part, storing the new one. All four are behaviorally exact
// but FLOOR at 66.7% skeleton (100% control-flow): the part-swap target's pointer chain
// (this-><group>->0x48->0x8) and the lookup args get a different whole-function register coloring than
// the OG — invariant across all 5 backends and source variants (explicit `old` local, chain macro).
// A register-allocation floor, not source-controllable.

// cLegoMiniFig::PickTorso(int category, int index)  (OG 0x0044f5d0, 0x3c bytes) — torso part @+0x98.
void cLegoMiniFig::PickTorso(int category, int index)
{
    int part = gBodypartMgr->GetTorsoTextureID(category, index);
    ((cObject *)skeleton)->m_renderObject->m_model->ReplaceTexture(torsoTex, part);
    torsoTex = part;
}

// cLegoMiniFig::PickLegs(int index)  (OG 0x0044f610, 0x37 bytes) — legs part @+0x9c.
void cLegoMiniFig::PickLegs(int index)
{
    int part = gBodypartMgr->GetLegTextureID(index);
    ((cObject *)skeleton)->m_renderObject->m_model->ReplaceTexture(legsTex, part);
    legsTex = part;
}

// cLegoMiniFig::PickFace(int index)  (OG 0x0044f690, 0x41 bytes; PS2 PickFace 0x0028ed20) — swap the face
// texture @+0xa0, remembering the face index @+0x90. Body-correlated to the PS2 twin, which calls
// GetFaceTextureID + ReplaceTexture; Minifigs.h formerly had this SWAPPED with PickHead (0x0044f570).
void cLegoMiniFig::PickFace(int index)
{
    int part = gBodypartMgr->GetFaceTextureID(index, 0);
    ((cObject *)head)->m_renderObject->m_model->ReplaceTexture(faceTex, part);
    faceTex = part;
    curFace = index;
}

// cLegoMiniFig::PickExpression(int index)  (OG 0x0044f650, 0x3e bytes) — head part @+0xa0 for the
// current head index @+0x90.
void cLegoMiniFig::PickExpression(int index)
{
    int part = gBodypartMgr->GetFaceTextureID(curFace, index);
    ((cObject *)head)->m_renderObject->m_model->ReplaceTexture(faceTex, part);
    faceTex = part;
}

// The +0x64 sub-object's shield/effect toggle (OG FUN_004c1e10, __thiscall on this->[0x64]) [declared-only] -- DEFINED in src/skeleton/Skeleton.cpp.
// [declared-only] HERE: 0x004c1e10 is cSkeleton::SetSkeletonDisplayOff(int) (LR2.MAP:14011, compiland
// skeleton.cpp) and is DEFINED in src/skeleton/Skeleton.cpp. This is a CALLER-side forward decl from
// cLegoMiniFig::ChangeMiniFigMode, tagged so the shared def-marker harvester does not read it as a body.
struct cModeSub64 { void ShieldToggle(int on); };   // 0x004c1e10 [declared-only]
struct cSub58 { char _pad[0xc]; unsigned f; };       // a sub-record at [0x64]+0x58, flag word @+0xc

// cLegoMiniFig::ChangeMiniFigMode(int mode)  (OG 0x0044f6e0, 0xbe bytes; PS2 ChangeMiniFigMode 0x0028ed90) --
// toggle the shield sub-object (+0x64) on iff mode==5, flip the corresponding bit3/0x2000000 render flags on
// the +0x68 sub-object, clear bit0 of the [0x64]+0x58 record, then dispatch to the per-mode ModeInit*. Switch
// cases written in the OG's physical block order (Driving/OnFoot/Builder/CarBuilder/NoAnimation/Standing).
// REIMPLEMENTED floor (skeleton 71.2%, CF 95.2%, behaviorally exact). The SWITCH DISPATCH is right (source
// order = OG block order); the FLAG PROLOGUE floors on the documented redundant-test-store idiom (cf.
// tu_00487860): the OG keeps `or al,8; test al,8; mov [ecx],eax; jnz` per bit where VC6 folds our
// `if((f&8)!=8) f|=8;` to a plain or+store -- not source-steerable. Plus the [0x64]+0x58+0xc field folds to
// `[+0x64]` (VC6 isel) where the OG materialises `add 0x58; [+0xc]`. Not blessed.
void cLegoMiniFig::ChangeMiniFigMode(int mode)
{
    // BOTH ARMS END IN THE SAME never-taken RE-TEST, and VC6 SHARES the tail: the mode==5 arm `jmp`s into
    // the `or eax,0x2000000; mov [ecx],eax` block that the else arm falls through to. Writing the construct
    // identically in both arms is what lets it merge (the 13o shared-jump-target lever). The old body had
    // it in NEITHER arm -- the set arm stopped at `|= 8` and the else arm applied 0x2000000 unguarded.
    if (mode == 5) {
        ((cModeSub64 *)*(int *)((char *)this + 0x64))->ShieldToggle(1);
        unsigned int *pf = (unsigned int *)(*(int *)((char *)this + 0x68) + 8);
        unsigned int f = *pf;
        if ((f & 8) != 8) {
            f |= 8;
            *pf = f;
            if ((f & 8) == 0)
                *pf = f | 0x2000000;
        }
    } else {
        ((cModeSub64 *)*(int *)((char *)this + 0x64))->ShieldToggle(0);
        unsigned int *pf = (unsigned int *)(*(int *)((char *)this + 0x68) + 8);
        unsigned int f = *pf;
        // `!= 0`, NOT `== 8`: the OG tests this arm with a bare `test al,8; jz`, while the set arm above
        // uses the `!= M` form (`mov edx,eax; and edx,8; cmp dl,8`). Semantically identical for one bit,
        // different codegen -- the two arms genuinely differ in the source.
        if ((f & 8) != 0) {
            f &= ~8;
            *pf = f;
            if ((f & 8) == 0)
                *pf = f | 0x2000000;
        }
    }
    // The OG MATERIALISES the +0x58 base (`mov eax,[esi+0x64]; add eax,0x58`) and folds only the +0xc,
    // so the record pointer has to be its own value rather than one nested expression.
    {
        unsigned int *rec = (unsigned int *)(*(int *)((char *)this + 0x64) + 0x58);
        rec[3] &= ~1u;
    }
    switch (mode) {
    case 1: ModeInitDriving();     return;
    case 2: ModeInitOnFoot();      return;
    case 3: ModeInitBuilder();     return;
    case 4: ModeInitCarBuilder();  return;
    case 6: ModeInitStanding();     return;   // 0x450c30 (IDLE_LOOP)
    default: ModeInitNoAnimation(); return;   // 0x450c10 (mode 5)
    }
}

// cLegoMiniFig::PickHead(int index)  (OG 0x0044f570, 0x5f bytes; PS2 PickHead 0x0028eb70) -- swap the head
// MODEL for `index`: on first call remember the original head model @+0x6c; swap the current head part
// (+0xa0 -> +0xdc) via the head group's model; look up the new head model from gBodypartMgr and store it
// into the model slot ([0x68]->[0x48]->[8], the cModel * that ReplaceTexture is called on); +0xa0 = +0xdc.
void cLegoMiniFig::PickHead(int index)
{
    cBodypartManager *mgr = gBodypartMgr;   // OG hoists the global into edi at entry
    if (origHeadModel == 0)
        origHeadModel = ((cObject *)head)->m_renderObject->m_model;
    ((cObject *)head)->m_renderObject->m_model->ReplaceTexture(faceTex, defTex[1]);
    cModel *newModel = mgr->GetHeadModel(index);
    ((cObject *)head)->m_renderObject->m_model = newModel;
    faceTex = defTex[1];
}

// cLegoMiniFig::ForceMinifigPosition(const Vector&)  (OG 0x0044f7c0, 0x5d bytes; PS2 0x0028ef40) -- snap the
// minifig to `pos`: in seat mode (+0x58 == 1) run the seat-placement path on a local copy of pos; otherwise
// push pos straight into the skeleton root node's SetPosition (slot 8 on the node embedded @skeleton+0x58).
// Either way, re-seat the head afterwards. The Vector is copied to a stack local unconditionally (the OG
// keeps the original ref in a register for the else path).
void cLegoMiniFig::ForceMinifigPosition(const Vector &pos)
{
    Vector v = pos;
    if (mode == 1)
        DoSeatPositionThing(&v);
    else
        skeleton->SetPosition(pos);   // cMobilePhysics slot 8 on the skeleton's physics base @+0x58
    PositionFigHead();
}

// cLegoMiniFig::PositionFigHead()  (OG 0x0044f920, 0x3f bytes; PS2 0x0028f170) -- re-seat the minifig's head:
// ask the skeleton (+0x64) for the current head position + orientation, then push them into the head node
// (@+0x68 sub-object's +0x58 node) via SetPosition (slot 8) and SetOrientation (slot 9).
void cLegoMiniFig::PositionFigHead()
{
    Vector pos;
    Quaternion orient;
    skeleton->GetHeadPosAndOrient(pos, orient);   // cSkeleton::GetHeadPosAndOrient 0x004c2b60
    head->SetPosition(pos);                       // cMobilePhysics slot 8 (head's physics base @+0x58)
    head->SetOrientation(orient);                 // cMobilePhysics slot 9
}

// cLegoMiniFig::ModeStanding(float)  (OG 0x00450d10, 0x4d; PS2 0xb8) -- the mode-6 (IDLE_LOOP) per-frame
// tick: re-seat the head, then, ONLY while the game is in state 6 with no jump-point transition pending and
// the minifig un-parented, keep the walker skeleton ticking at full rate.
//
// NAME PINNED BY A FOUR-DEEP ONE-TO-ONE ORACLE BRACKET. LR2.MAP's Minifigs.cpp runs ModeInitStanding /
// ModeStanding(float) / MakeTheMiniFigLookSomewhereInteresting / SpecialCameraControl, and the PC addresses
// run ModeInitStanding's / THIS / MakeTheMiniFig...'s / (SpecialCameraControl) in exactly that order (addresses
// not spelled here: demote_asm_raw maps by any OG address in this block) -- the other three are already
// rowed with those names. `ret 4` matches the single float parameter, and the first call is
// cLegoMiniFig::PositionFigHead (defined above, banked) on `this`, which is what an idle tick does.
//
// **THE `dt` PARAMETER IS ACCEPTED AND NEVER READ.** The OG's `ret 4` reserves the argument slot but no
// instruction touches [esp+4]; the skeleton call passes a literal 1.0f, not dt. Do not "use" it.
//
// SIZE 0x4d RE-DERIVED: `c2 04 00` at 0x00450d5a, then three 0x90 up to
// MakeTheMiniFigLookSomewhereInteresting at 0x00450d60.
//
// The global at 0x005544b4 is DELIBERATELY LEFT UNNAMED, following src/racer/LegoRacer.cpp:798 -- three TUs
// already spell it three different ways, so this file adds a fourth address-suffixed view rather than
// inventing a fifth name. Its +0xf8 field is a play-mode selector here (1 or 2 both allow the tick).
struct sWalkerMove5b0 { void MoveWalkerSkeleton(float t, int flag); };   // 0x004525b0 [declared-only]
extern void *g_obj5544b4;   // 0x005544b4 -- unnamed by convention; see LegoRacer.cpp
void cLegoMiniFig::ModeStanding(float dt)
{
    PositionFigHead();

    if (g_quitState.a != 6)
        return;
    // BOTH globals are read up front, before any of the three remaining tests: the OG loads gpRaceData and
    // g_obj5544b4 back-to-back and only then starts branching. Reading `mode` at its point of use instead
    // sinks the load past two branches and costs the match.
    int pending = gpRaceData->m_world;
    int mode = *(int *)((char *)g_obj5544b4 + 0xf8);

    if (pending != 0)
        return;
    if (racer != 0)
        return;
    if (mode != 1 && mode != 2)
        return;

    ((sWalkerMove5b0 *)this->skeleton)->MoveWalkerSkeleton(1.0f, 1);
}

// cLegoMiniFig::ModeInitNoAnimation()  (OG 0x00450c10, 0x15 bytes; PS2 0x00290bb0) -- the trivial mode-5 init:
// set the mode field @+0x58 to 5 and disable the minifig's collision object (this->[0x64]->[0x60]).
void cLegoMiniFig::ModeInitNoAnimation()
{
    mode = 5;
    cCollisionSystem::DisableCollisions(skeleton->m_collObj);
}

// 0x00452a40 on the SKELETON is cWalkerSkeleton::SetForwardDirFromQuat (include/WalkerSkeleton.h; was a
// TU-local `cMiniFigSkelOrient::SetOrientation` view until 27.11.2026).

// cLegoMiniFig::ModeInitStanding()  (OG 0x00450c30, 0xe0 bytes, bare `ret` at 0x00450d0c then THREE `90`;
// PS2 ModeInitStanding 0x00290be0) -- the idle-standing mode init: mode 6 (+0x58), wake the cAnimMaster
// (skeleton+0x1e4, flag +0x84), bind "IDLE_LOOP" into slots 0/1/2, prime two slots' manual parameters and
// the manual blend, RE-ENABLE collisions (the mirror of ModeInitNoAnimation, which disables them), then
// fix up two flag words and re-seat the skeleton's orientation from the minifig's quaternion @+0xc8.
//
// **"IDLE_LOOP" IS READ FROM THE BYTES AT 0x0054233c, not taken from the header comment that predicted it.**
//
// The two flag fix-ups are the two documented flag idioms, side by side:
//   - node@skeleton+0x58, +0xc: **SET BIT 0 TO A BOOL, UNGUARDED** -- `x ^ ((x ^ b) & 1)`, which is what
//     MSVC emits for a plain `(x & ~1) | (b & 1)`. Note this is the UNGUARDED form, NOT BonusVortex's
//     compare-first variant.
//   - skeleton+8, bit 1: the **32e/32q REDUNDANT RE-TEST** -- test, and only OR the bit in if it is clear.
void cLegoMiniFig::ModeInitStanding()
{
    mode = 6;
    cAnimMaster *am = skeleton->m_animMaster;
    am->m_mode = 1;

    am->InitAnimIntoSlot("IDLE_LOOP", 0);
    am->InitAnimIntoSlot("IDLE_LOOP", 1);
    am->InitAnimIntoSlot("IDLE_LOOP", 2);
    am->SetManualParameters(0, 0x3f800000, 0, 0);
    am->SetManualParameters(1, 0x3f800000, 0x3f800000, 0);
    am->SetManualBlend(1.0f);

    cCollisionSystem::EnableCollisions(skeleton->m_collObj);

    cMobilePhysics *node = skeleton->MobilePhysics();   // the physics subobject @skeleton+0x58
    unsigned int on = 1;
    if (node->IsMobile(0) == 0)
        on = 0;
    unsigned int *nf = &node->m_physFlags;
    *nf = (*nf & ~1u) | (on & 1);

    unsigned int *sf = &skeleton->m_objControl;
    if ((*sf & 2) != 2)
        *sf = *sf | 2;

    skeleton->SetForwardDirFromQuat(startOrient);   // cWalkerSkeleton 0x00452a40
}

// cLegoMiniFig::SetForcedTexture(const int*)  (OG 0x00451250, 0x18 bytes) and SetForcedMaterial(int)
// (OG 0x00451270, 0x0d bytes) -- the setter counterparts of the Reset* pair below, writing the exact
// fields those clear (+0x180 and +0x188).
//
// NAMES INFERRED, NOT ORACLE-ATTESTED: the PS2 map has nothing between ShutdownFootsteps (0x2914b0) and
// ResetForcedTexture (0x291520), so PS2 inlines both and only MSVC emitted them out-of-line. The ROLE is
// certain from the offsets and the sibling pair; the spelling is ours. Found in the 62-byte hole between
// ShutdownFootsteps and ResetForcedTexture (14 bytes of padding, then 0x00451250, then 9 more, then
// 0x00451270, then 3 more).
void cLegoMiniFig::SetForcedTexture(const int *pair)
{
    forcedTex[0] = pair[0];
    forcedTex[1] = pair[1];
}

void cLegoMiniFig::SetForcedMaterial(int mat)
{
    forcedMat = mat;
}

// cLegoMiniFig::ResetForcedTexture()  (OG 0x00451280, 0x0b bytes) — clear the forced-texture id @+0x180.
void cLegoMiniFig::ResetForcedTexture()
{
    forcedTex[0] = -1;
}

// cLegoMiniFig::ResetForcedMaterial()  (OG 0x00451290, 0x0b bytes) — clear the forced-material id @+0x188.
void cLegoMiniFig::ResetForcedMaterial()
{
    forcedMat = -1;
}

// cLegoMiniFig::SetNextBuilderAnim(char*, float, int)  (OG 0x00450300, 219B; PS2 0x0028ffe0) -- queue the next
// builder animation. While the current builder anim is still fading in (+0x138 > 0.25), start `anim` in the
// free slot (+0x144) of the skeleton's cAnimMaster (skeleton+0x1e4): load it, set its manual blend to 1.0 when
// slot 1 is active else 0, reset the fade timer, seed the fade rate (+0x13c) from the clip length (elem's
// data +0x144) over `speed`, apply the manual speed, then flip the active slot. Finally, if the head look-at
// target changed, push it through cSkeleton::HeadOverride. If the anim is not yet fading (+0x138 <= 0.25),
// just remember it in the pending slot (+0x140) and return.
//
// REIMPLEMENTED (not blessed): operationally exact (the direct twin of the byte-matched
// cScriptActor::SetNextAnim, 0x47c... in src/events -- same InitAnimIntoSlot / `int blend=1.0f-bits else 0` /
// clip-length-over-speed fade seed / SetManualSpeed / slot flip), 75.2% skel (base=sp5; pack 65%). The residual
// is a global register-allocation cascade: the OG lands `blend` in a stack temp (which frees EAX so the +0x144
// toggle uses SETZ AL and +0x16c loads after it), whereas our VC6 keeps blend in a register -- a choice driven
// by the twins' differing live-value pressure (SetNextAnim spills a String24 + two floats), not by the body,
// which matches instruction-for-instruction modulo register names. IDENTIFIED 0x531b24 = 0.25f (fade window).
void cLegoMiniFig::SetNextBuilderAnim(char *anim, float speed, int head)
{
    if (builderFade <= 0.25f) {
        pendingAnim = anim;
        return;
    }
    cAnimMaster *am = this->skeleton->m_animMaster;
    am->InitAnimIntoSlot(anim, builderSlot);
    float blend = 1.0f;
    if (builderSlot != 1)
        blend = 0.0f;
    am->SetManualBlend(blend);
    builderFade = 0.0f;
    cAnimElem *elem = am->Elem(builderSlot);
    builderFadeRate =
        elem->m_entry->length / speed - 0.25f;
    am->SetManualSpeed(builderSlot, *(int *)&speed);
    builderSlot = (builderSlot == 0);
    if (head != headLook) {
        this->skeleton->HeadOverride(head);
        headLook = head;
    }
}

// cLegoMiniFig::ShutdownFootsteps()  (OG 0x00451210, 0x32 bytes) — stop the two footstep sound handles held
// on the skeleton (@+0x64) at +0x310 and +0x30c, via the sound system.
void cLegoMiniFig::ShutdownFootsteps()
{
    cSoundInterface *ss = cSoundInterface::GetSoundSystem(1);
    sWalkerFootsteps *fs = &skeleton->m_footsteps;        // footstep block on the skeleton (+0x304)
    ss->StopSound(fs->sounds[1]);                         // +0x310
    ss->StopSound(fs->sounds[0]);                         // +0x30c
}

// **"A SCRIPTED EVENT LIST IS ACTIVE."** (PS2 reads it gp-relative, so it carries no PS2 name.)
//
// SCOPE CORRECTED 2026-08-13. This comment used to read "the global that suppresses shield updates",
// which is what the one reader in THIS file does with it -- but that is far too narrow. It has EIGHT
// readers and gates at least four unrelated behaviours: cLegoMiniFig::UpdateShield below,
// cBonusAIObject's retargeting (whose own comment already says "while updates are enabled (== 0)"),
// cLegoSkeleton::CollisionEffectCallBack 0x00451640, and cScriptTrigger::UpdateObject 0x0047eab0;
// the remaining reads are at 0x0040b5a3, 0x0044f26b, 0x00451540, 0x004557a0 and 0x004569aa.
//
// THE WRITERS SETTLE WHAT IT MEANS, WHICH THE READERS COULD NOT. `references_to` reports exactly TWO
// WRITE sites and they are mirror images, both inside Scripted Event List.cpp:
//   cEventList::Activate(cLegoRacer*, int)  0x0047fa00 -- `mov [g],1`,   then CLEARS bit 0x4 of [esi+8]
//   cEventList::DeActivate()                0x0047fb70 -- `mov [g],edi`, then SETS   that same bit
// An enter/leave pair, not a mode value. So every reader is coherent: shield visuals, AI retargeting,
// script triggers and skeleton collision effects are all suppressed while a scripted event runs.
//
// NOT ASSERTED: that DeActivate writes ZERO. `edi`'s value at that store was never read out of the
// bytes -- only that the two writes mirror each other.
#include "EventList.h"   // cEventList::m_bAnyScriptActive (LR2.MAP static; address on the declaration)
#include "PoolConstants.h"   // g_zero52f2f0/g_one52f2d0/g_fifth52f6e4/g_two52f8a4/g_five530930/g_thirtieth5309d0
#include "MobilePhysics.h"   // cAtomPhysics::Physics30FPSRatio @0x00579128

// cLegoMiniFig::UpdateShield()  (OG 0x00451440, 0xf8; PS2 UpdateShield__12cLegoMiniFigFv 0x2916e0) --
// body-confirmed. The minifig twin of cLegoRacer::UpdateShield (0x0044aec0): same 0.2s ramp-down /
// 2.0s ramp-up curve, but it drives TWO render objects (skeleton @+0x64 and object @+0x68, each +0x48)
// and bleeds the timer by Physics30FPSRatio * (1/30) rather than by a raw tick. Written with the twin's
// EARLY RETURNS; the OG's single shared Reset tail is MSVC merging the two exit paths.
void cLegoMiniFig::UpdateShield()
{
    if (shieldTimer <= g_zero52f2f0)
        return;
    if (cEventList::m_bAnyScriptActive == 1) {
        ResetForcedTexture();
        ResetForcedMaterial();
        return;
    }
    float v;
    if (shieldDuration - g_fifth52f6e4 < shieldTimer) {
        v = g_one52f2d0 - (shieldDuration - shieldTimer) * g_five530930;
    } else {
        float span = shieldDuration - g_two52f8a4;
        if (span < shieldTimer)
            v = 0.0f;
        else
            v = (span - shieldTimer) / span;
    }
    cGameManager *gm = &gTheGameManager;
    gm->SetShieldAnimator(((cObject *)head)->m_renderObject, v);
    gm->SetShieldAnimator(((cObject *)skeleton)->m_renderObject, v);
    float t = shieldTimer - g_thirtieth5309d0 * cAtomPhysics::Physics30FPSRatio;
    shieldTimer = t;
    if (t < g_zero52f2f0) {
        shieldTimer = 0.0f;
        ResetForcedTexture();
        ResetForcedMaterial();
    }
}

// Both round-tripped from the image (19y); named here rather than spelled as literals so the addresses
// stay attached to the values.
extern float g_minusTen52f8a0;         // 0x0052f8a0 = -10.0f
extern float g_negpt40000001_531c8c;   // 0x00531c8c = -0.400000006f

// ---------------------------------------------------------------------------------------------------
// cLegoSkeleton::CollisionEffectCallBack and the three helpers it shares with cLegoWheel/cLegoCarBrick.
//
// 0x004403a0 / 0x004403d0 / 0x004403f0 are called by EXACTLY the three CollisionEffectCallBacks and
// nothing else (references_to, 19w): the PC outlines them, the PS2 inlined them into all three copies.
// Neither 0x004403d0 nor 0x004403f0 has an oracle symbol under any permutation of its mangled signature,
// so both are ADDRESS-NAMED here exactly as in src/car/LegoWheel.cpp. The declarations are deliberately
// spelled the same in both TUs so they name ONE type and ONE function, not two.
// PROMOTED 2026-08-14 to include/CollisionEffectSpawner.h, which src/car/LegoWheel.cpp also includes. The
// deliberate `struct cBGRA;` forward declaration moved with them, so this TU's include graph is unchanged.
#include "CollisionEffectSpawner.h"

// 0x004403d0 -- reverses the first three bytes of a 4-byte colour and copies the fourth, returning
// `this`. Modelled as a converting ctor because that is what BOTH call sites prove: the caller reserves
// four bytes with a push, points ECX at that outgoing argument slot, and constructs in place.
// (sReorderedColour now comes from the header included above.)

// 0x004403f0 -- (const Vector&, float, 4-byte colour BY VALUE, float), `ret 0x10`, __thiscall on the
// global at 0x005430f8. Signature derived by tracing esp push-by-push at the cLegoWheel call site (19w)
// and attested again by this one (19y).
// (sCollisionEffectSpawner and g_collisionEffectSpawner5430f8 now come from the header included above.)

// (sSkelContactParty / sSkelEffectParams were views of cAtomPhysics and sPhysicalSurfaceProps; replaced
// 30.11.2026 by the real types -- MobilePhysics.h.)

// cLegoSkeleton::CollisionEffectCallBack(cCollisionInfo *)  (OG 0x00451640, 0x1b8, `ret 4`;
// PS2 CollisionEffectCallBack__13cLegoSkeletonFP14cCollisionInfo 0x291830, 1300 bytes)
//
// Spawn the skeleton's collision effect, then two follow-ups. Suppressed entirely while a scripted event
// is running. `ecx`/`edi` in the OG are always "my party" and "the other party" respectively -- the swap
// below is exact rather than defensive, because if bodyB is not mine then bodyA is.
//
// The 0.26/0.38/0.34 PC-vs-PS2 size ratios across this family have ONE cause: the three shared helpers
// above, which the PS2 inlined into every copy.
void cLegoSkeleton::CollisionEffectCallBack(cCollisionInfo *info)
{
    if (cEventList::m_bAnyScriptActive)
        return;

    Vector scratch;              // tail only; lowest in the frame
    Vector a;
    sPhysicalSurfaceProps p;     // inline ctor seeds {1.0f, 0, 0, colour 0, id 0, bits 0/1/0}

    // Override of cMobilePhysics slot 4: `this` is the +0x58 subobject, `[ebx-4]` is m_physics.
    cAtomPhysics *first = info->bodyA;
    cAtomPhysics *other = info->bodyB;
    cAtomPhysics *mine  = first;
    if (other == m_physics) {
        mine  = other;
        other = first;
    }

    a = info->hitPoint;
    Vector *pos = mine->GetPosition();
    a.x = a.x + pos->x;
    a.y = a.y + pos->y;
    a.z = a.z + pos->z;
    other->GetSurfacePropsAtPos(p, a, 1.0f);

    const Vector *rel = &info->impulse;
    g_collisionEffectSpawner5430f8->Fn4403f0(a, rel->GetLength(), sReorderedColour(p.m_colour), p.m_magnitude);

    // m_minifig is RE-READ at each use, not cached in a local: the OG loads `[ebx+0x344]` three separate
    // times (the guard, the TriggerShield call, and the tail store).
    if (!m_minifig)
        return;

    if (other->IsMobile(0)) {
        float d = rel->z * info->cz + rel->y * info->cy + rel->x * info->cx;
        if (d < g_minusTen52f8a0)
            m_minifig->TriggerShield(5.0f);
    }

    if (!(info->hitPoint.y < g_negpt40000001_531c8c))
        return;

    Vector *p2 = info->bodyA->GetPosition();
    scratch = *p2;
    scratch.x = scratch.x + info->hitPoint.x;
    scratch.y = scratch.y + info->hitPoint.y;
    scratch.z = scratch.z + info->hitPoint.z;
    m_minifig->hitPos = scratch;
}

// [inferred] the 8 bytes SetForcedTexture copies as two dwords. Only TriggerShield builds one, and it
// writes the second dword as a SHORT plus two separate zero bytes, so the second dword is not a plain int.
// The field NAMES are ours; the widths and offsets are read off the stores.
struct sForcedTexturePair {
    int   mode;      // +0x00  always 1 here; ResetForcedTexture clears the destination @+0x180 to -1
    short texture;   // +0x04  the shield texture id, read as a WORD from +0x178
    char  pad6;      // +0x06
    char  pad7;      // +0x07
};

// cLegoMiniFig::TriggerShield(float)  (OG 0x00451540, 0x7b, `ret 4`) -- start the shield for `duration`
// seconds. Refuses while a scripted event is running, and refuses to retrigger while the previous shield
// is still counting down (+0x170 > 0). Otherwise it forces the shield texture and material onto the
// minifig, runs one UpdateShield immediately, and arms both timers.
//
// NAME from LR2.MAP's `.mwcats` section (`mwcats_TriggerShield__12cLegoMiniFigFf`) -- the ADDRESSED oracle
// has nothing between UpdateShield and cLegoSkeleton::CollisionEffectCallBack, which is why this function
// had no row until the 0x108 hole at 0x00451538 was read. The class is proven by the direct call to
// cLegoMiniFig::UpdateShield below, not inferred. cLegoRacer::TriggerShield(float) is the separate
// racer-side twin at 0x0044afb0.
void cLegoMiniFig::TriggerShield(float duration)
{
    if (cEventList::m_bAnyScriptActive == 1)
        return;
    if (shieldTimer > g_zero52f2f0)
        return;

    // The address is taken, so this really is the whole 8-byte frame the OG's `sub esp,8` allocates.
    sForcedTexturePair pair;
    pair.mode = 1;
    pair.texture = (short)shieldTex;   // read as a WORD from +0x178
    pair.pad6 = 0;
    pair.pad7 = 0;
    SetForcedTexture(&pair.mode);
    SetForcedMaterial(shieldMat);
    UpdateShield();

    shieldTimer = duration;
    shieldDuration = duration;
}

// cLegoMiniFig::ShutdownShield()  (OG 0x004513f0, 0x4d bytes) — remove the two shield render-objects (reached
// via skeleton@+0x64 and object@+0x68, each at +0x48) from the game manager's shield animator, then free the
// shield texture (@+0x178) and material (@+0x17c).
void cLegoMiniFig::ShutdownShield()
{
    cGameManager *gm = &gTheGameManager;
    gm->RemoveFromShieldAnimator(((cObject *)skeleton)->m_renderObject);
    gm->RemoveFromShieldAnimator(((cObject *)head)->m_renderObject);
    gpRenderer->UnloadTexture(shieldTex, 1);
    gpRenderer->UnloadMaterial(shieldMat);
}

// cLegoMiniFig::~cLegoMiniFig()  (OG 0x0044f560, 0x0b bytes) — restore the vtable (0x00531be4) @+0 then
// tail-call (jmp) the cObject base dtor 0x004a2ed0. auto_inline(off) keeps the body out-of-line so the
// ??_G thunk emits a real masked-reloc CALL.
// The compiler emits the vptr store + base jmp itself, and generates ??_GcLegoMiniFig (OG 0x0044f540).
cLegoMiniFig::~cLegoMiniFig()
{
}

// cLegoMiniFig::ShutDownObject()  (OG 0x0044f0d0, 0x17c bytes; PS2 0x28e490, vtable slot 7) — tear the minifig
// down: hand the head/body swapper sub-objects (@+0x68/+0x64) their ShutDownObject (slot 7) then scalar-dtor
// (slot 0); clear the body render-obj shadow flag; run the cObject base ShutDownObject; stop footsteps/shield;
// unload the 3 (or 1) forced textures; and, if the bodypart manager is live, re-cache this minifig's face/legs/
// torso back into it (from the player-table record when a player owns it, else from the direct fields).
// HEAD/BODY are re-derived inline at every use (no local cache) so MSVC reloads *(this+0x68)/*(this+0x64)
// each time instead of promoting them into callee-saved ebx/ebp — matching the OG's per-use `mov ecx,[esi+off]`.
void cLegoMiniFig::ShutDownObject()
{
    if (origHeadModel != 0)
        head->m_renderObject->m_model = origHeadModel;
    head->objSlot7();
    ShutdownShield();
    skeleton->m_renderObject->SetShadowable(0, 0, 1);
    skeleton->objSlot7();
    ((cObject *)this)->ShutDownObject();
    ShutdownFootsteps();
    if (figType <= 0 || 2 < figType) {
        gpRenderer->UnloadTexture(defTex[2], 1);
        gpRenderer->UnloadTexture(defTex[1], 1);
    }
    gpRenderer->UnloadTexture(defTex[0], 1);
    cBodypartManager *bpm = (cBodypartManager *)gBodypartMgr;   // attested class for CacheFace 0x0044e190   // OG caches the manager once (ebp) and reuses it per call
    if (bpm != 0) {
        if (racer != 0) {
            int i = racer->m_playerSlot;
            if (figType == 0) {
                bpm->CacheFace(RaceData()->m_players[i].m_character.face, 0, 0);
                bpm->CacheLegs(RaceData()->m_players[i].m_character.legs, 0);
            }
            bpm->CacheTorso(RaceData()->m_players[i].m_character.torso, figType, 0);
        } else {
            if (figType == 0) {
                bpm->CacheFace(initFace, 0, 0);
                bpm->CacheLegs(initLegs, 0);
            }
            bpm->CacheTorso(initTorso, figType, 0);
        }
    }
    delete head;
    delete skeleton;
}

// Placeholder-virtual view of the physics sub-record the racer and the skeleton both carry at +0x58.
// Only the four slots this file reaches are named; the rest are unnamed placeholders so the vtable
// indices stay honest rather than inventing an interface.
struct cSeatPhysV {
    virtual void s00(); virtual void s01(); virtual void s02(); virtual void s03();
    virtual void s04(); virtual void GetPosition();                       // slot 5  (+0x14)
    virtual void s06(); virtual void GetQuaternion();                     // slot 7  (+0x1c)
    virtual void SetPosition(const Vector &v);                            // slot 8  (+0x20)
    virtual void SetOrientation(const Quaternion &q);                     // slot 9  (+0x24)
};

// The racer's own vtable is reached at slots 21/22 rather than through the +0x58 sub-record.
struct cSeatRacerV {
    virtual void v00(); virtual void v01(); virtual void v02(); virtual void v03();
    virtual void v04(); virtual void v05(); virtual void v06(); virtual void v07();
    virtual void v08(); virtual void v09(); virtual void v10(); virtual void v11();
    virtual void v12(); virtual void v13(); virtual void v14(); virtual void v15();
    virtual void v16(); virtual void v17(); virtual void v18(); virtual void v19();
    virtual void v20(); virtual Vector *GetPosition();                    // slot 21 (+0x54)
    virtual Quaternion *GetQuaternion();                                  // slot 22 (+0x58)
};

// cLegoMiniFig::DoSeatPositionThing(Vector*)  (OG 0x0044f820, 0xf1 bytes; PS2 0x28efc0) -- place the
// minifig at its seat: take the seat offset for this racer out of the race-data record, rotate it by
// the racer's orientation, add the racer's position (or the caller's override), and push the result
// into the skeleton's physics sub-record.
//
// The record stride is 0x344 and the seat offset lives at +0x360 -- the same indexing the bodypart
// cache above already does (gpRaceData + i * 0x344 + 0x374).
void cLegoMiniFig::DoSeatPositionThing(Vector *pos)
{
    Quaternion q = *(*(cSeatRacerV **)((char *)this + 0x5c))->GetQuaternion();
    int i = *(int *)(*(char **)((char *)this + 0x5c) + 0x58);
    Vector v = *(const Vector *)gpRaceData->m_players[i].m_seat;
    v.y += g_fifth52f6e4;
    v.z -= g_tenth52f3c8;
    Matrix m;
    m = q;
    v *= m;
    if (pos == 0)
        pos = (*(cSeatRacerV **)((char *)this + 0x5c))->GetPosition();
    v.x = v.x + pos->x;
    v.y = v.y + pos->y;
    v.z = v.z + pos->z;
    cSeatPhysV *skel = (cSeatPhysV *)(*(char **)((char *)this + 0x64) + 0x58);
    skel->SetPosition(v);
    skel->SetOrientation(q);
}

struct cCamera;
#include "LegoRacer.h"   // cLegoRacer::ProcessNormalRacerCamera 0x00449750 (declared-only; masked reloc)

// cLegoMiniFig::SpecialCameraControl(cCamera*, int&)  (OG 0x00450e40, 0x24 bytes; PS2 0x00290F40, 0x30)
// -- vtable slot 17. Hand the camera request straight to the racer at +0x5c with the two fixed tuning
// constants, and report that it was handled (return 1). Discovered by the vtable walk (slot 17, no row);
// see include/Minifigs.h for the four-strand attestation of the name.
int cLegoMiniFig::SpecialCameraControl(cCamera *cam, int &mode)
{
    racer->ProcessNormalRacerCamera(cam, mode, 6.0f, 1.0f);
    return 1;
}

// cLegoMiniFig::MakeTheMiniFigLookSomewhereInteresting()  (OG 0x00450d60, 0xd9 bytes; PS2 0x290e10) — point the
// minifig's head at a mode-dependent target: in foyer mode (3) at the foyer manager's target position; in race
// mode (4) at the position of the race object selected by the racer's look index. Both set the head-look vector
// (@skeleton+0x19c/+0x1a0/+0x1a4) plus the look weight (@+0x1cc = 1.0f) and enable the head override.
void cLegoMiniFig::MakeTheMiniFigLookSomewhereInteresting()
{
    skeleton->HeadOverride(0);
    if (g_quitState.a == 3) {
        Vector v;
        if (g_foyerManager->GetTargetPos(v)) {
            cSkeleton *sk = skeleton;
            *(int *)&sk->m_headTarget.x = *(int *)&v.x;
            *(int *)&sk->m_headTarget.y = *(int *)&v.y;
            *(int *)&sk->m_headBlend = 0x3f800000;   // 1.0f (interleaved before z, matching the OG order)
            *(int *)&sk->m_headTarget.z = *(int *)&v.z;
            skeleton->HeadOverride(1);
        }
    } else if (g_quitState.a == 4) {
        int racer = *(int *)(F(0x5c) + 0x120);
        if (racer != 0) {
            int idx = *(int *)(racer + 0x14);
            if (idx == 0)
                idx = *(int *)(*(int *)((char *)g_raceMgr + 0x64) + 0x134);
            int obj = *(int *)(*(int *)((char *)g_raceMgr + 0x64) + 0x68 + idx * 4);
            int x = *(int *)(obj + 0x168);
            int y = *(int *)(obj + 0x16c);
            int z = *(int *)(obj + 0x170);
            skeleton->HeadOverride(1);
            cSkeleton *sk = skeleton;
            *(int *)&sk->m_headBlend = 0x3f800000;   // 1.0f (stored first in this branch)
            *(int *)&sk->m_headTarget.x = x;
            *(int *)&sk->m_headTarget.y = y;
            *(int *)&sk->m_headTarget.z = z;
        }
    }
}

// cLegoSkeleton::GetObjectSize()  (OG 0x00445ee0, 0x6 bytes; PS2 0x00292230) -- the cObject size of a
// cLegoSkeleton. LR2.MAP marks it multidef (ICF-folded across 3 skeleton vtables); Minifigs.cpp is its owner.
int cLegoSkeleton::GetObjectSize() { return 0x3a0; }

// cLegoMiniFig::ModeInitDriving()  (OG 0x0044f960, 0x15f bytes; PS2 ModeInitDriving__12cLegoMiniFigFv
// 0x0028f1d0) -- switch the minifig into the in-car driving pose. Set the mode flag (+0x58) and clear the
// four lean/state words, wake the skeleton's cAnimMaster (skeleton+0x1e4, its +0x84 flag), resolve the seven
// driving/crash/run animation ids by NAME and cache them on the minifig, bind DRIVE_CENTRE into slot 0 plus
// the DRIVE_RIGHT/CRASH_FRONT ids into slots 1 and 2, prime the four slots' manual blend parameters, then
// hand the skeleton the car's collision reference (+0x5c -> +0x60) and disable its own collisions.
// Body-confirmed 1:1 vs PS2 0x28f1d0 -- that twin names FindAnimationID (0x4c5560) and InitAnimIDIntoSlot
// (0x4c5640), both now declared in include/AnimMaster.h.
void cLegoMiniFig::ModeInitDriving()
{
    mode = 1;
    _unke4[2] = 0;
    _unke4[0] = 0;
    _unke4[1] = 0;
    leanFwd = 0.0f;
    leanSide = 0.0f;

    cAnimMaster *am = skeleton->m_animMaster;
    am->m_mode = 1;

    animCrashFront = am->FindAnimationID("CRASH_FRONT", 1);
    animCrashRear  = am->FindAnimationID("CRASH_REAR", 1);
    animDriveLeft  = am->FindAnimationID("DRIVE_LEFT", 1);
    animDriveRight = am->FindAnimationID("DRIVE_RIGHT", 1);
    animRunLoop    = am->FindAnimationID("RUN_LOOP", 1);
    animRunLeft    = am->FindAnimationID("RUN_LEFTTURN_LOOP", 1);
    animRunRight   = am->FindAnimationID("RUN_RIGHTTURN_LOOP", 1);

    am->InitAnimIntoSlot("DRIVE_CENTRE", 0);
    am->InitAnimIDIntoSlot(animDriveRight, 1);
    am->InitAnimIDIntoSlot(animCrashFront, 2);
    am->SetManualParameters(0, 0x3f800000, 0x3f800000, 0);
    am->SetManualParameters(1, 0x3f800000, 0, 0);
    am->SetManualParameters(2, 0x3f800000, 0, 0);
    am->SetManualParameters(3, 0x3f800000, 0, 0);

    _unkf4 = 1;
    _unkf0 = 1;
    // skeleton+0xf4 is the physics subobject's m_physGroup (0x58 + 0x9c); the racer side is still flat/raw.
    skeleton->m_physGroup = racer->m_i60;
    cCollisionSystem::DisableCollisions(skeleton->m_collObj);
}

// cLegoMiniFig::ModeInitCarBuilder()  (OG 0x004503e0, 0xbf bytes; PS2 ModeInitCarBuilder__12cLegoMiniFigFv
// 0x002900f0) -- put the minifig into the car-builder pose: mode 6 -> 4 (+0x58), wake the cAnimMaster
// (skeleton+0x1e4, flag +0x84), bind DRIVE_CENTRE into slot 0 and prime all four slots' manual parameters
// exactly as ModeInitDriving does, park the skeleton's placement node at the origin, re-seat the head, and
// disable collisions. Body-confirmed vs PS2 0x2900f0 -- the twin INLINES PositionFigHead (defined above;
// PS2 0x28f170) where the PC build calls it, which is what accounts for the size difference.
void cLegoMiniFig::ModeInitCarBuilder()
{
    mode = 4;
    cAnimMaster *am = skeleton->m_animMaster;
    am->m_mode = 1;

    am->InitAnimIntoSlot("DRIVE_CENTRE", 0);
    am->SetManualParameters(0, 0x3f800000, 0x3f800000, 0);
    am->SetManualParameters(1, 0x3f800000, 0, 0);
    am->SetManualParameters(2, 0x3f800000, 0, 0);
    am->SetManualParameters(3, 0x3f800000, 0, 0);

    // The OG zero-fills this Vector with three `mov [esp+N],0` IMMEDIATES, not from a hoisted zero
    // register — so the documented const-0 hoisting floor does not apply and the plain ctor is correct.
    Vector origin(0.0f, 0.0f, 0.0f);
    skeleton->SetPosition(origin);   // cMobilePhysics slot 8 (physics base @+0x58)
    PositionFigHead();
    cCollisionSystem::DisableCollisions(skeleton->m_collObj);
}

// cLegoSkeleton::cLegoSkeleton(sInitSkeleton&) -- DOCUMENTED FLOOR, models no reconstructed OG body.
// Its only job is to force MSVC to emit cLegoSkeleton's vtable so the `@88@` adjustor thunk
// ?UpdatePhysics@cLegoSkeleton@@WFI@AEHXZ (OG 0x00451a80, attested by LR2.MAP as
// @88@UpdatePhysics__13cLegoSkeletonFv) exists to be matched. Oracle spells the arg as a reference:
// __ct__13cLegoSkeletonFR13sInitSkeleton. Do NOT delete: without it neither vtable nor thunk is emitted.
//
// BASE CORRECTED 2026-08-13 from `cSkeleton(init)` to `cWalkerSkeleton(init)`, following the header. The
// OG ctor at 0x0044ec20 calls 0x00452460 = cWalkerSkeleton::cWalkerSkeleton(sInitSkeleton&), not
// cSkeleton's 0x004c1ee0.
// ** ADDRESS CORRECTED t1165: this said 0x00445ec0, which is cMechSkeleton::cMechSkeleton -- a
// near-identical twin that also calls cWalkerSkeleton's ctor, so the base correction is unaffected.
// The real OG body is 0x0044ec20 (0x2a bytes), which was invisible because MyRamaSkel's extent
// wrongly claimed 0x20a and swallowed it. It installs 0x00531b90/0x00531b40 and zeroes [esi+0x39c],
// the one dword cLegoSkeleton adds over cWalkerSkeleton. ** The mem-initializer HAD to change with the declaration: cWalkerSkeleton
// declares a ctor, which suppresses its implicit default one, so leaving `: cSkeleton(init)` gave
// C2512 "no appropriate default constructor" plus C2614 "cSkeleton is not a base or member".
#pragma auto_inline(off)
// t1168: the +0x39c store moved OUT of the body and into the MEMBER-INITIALIZER slot. t1167
// measured the body shape as a floor -- 11 vs 11 insns, the store transposed past the two vptr
// stores -- and recorded "member inits come after vptr stores" as an explicitly UNTESTED belief.
// It is FALSE: a standalone probe (two-directional, with the body shape as the positive control)
// showed MSVC6 emitting member initializers BEFORE the vptr stores, which is exactly where retail
// puts this store. See include/Minifigs.h for the slot helper and why the offset is raw.
cLegoSkeleton::cLegoSkeleton(sInitSkeleton &init)
    : cWalkerSkeleton(init), m_minifig(0)
{
}
#pragma auto_inline(on)

// cLegoSkeleton::UpdatePhysics()  (OG 0x004518d0, 0x8c bytes; bare `ret` at 0x0045195b then FOUR `90`
// to 0x00451960) -- the target of the `@88@` adjustor thunk 0x00451a80 above, secondary slot 11.
//
// **ALL FOUR GUARDS JUMP TO THE SAME LABEL (0x00451953)** -- verified by computing each displacement,
// not assumed. So the trailing Helper_452fc0() call is UNCONDITIONAL and this is a nested if-chain, NOT
// four early returns. Writing it as `if (...) return;` would put that call inside the guarded region.
//
// `[esi+0x39c]` is cLegoSkeleton's OWN first member: sizeof(cWalkerSkeleton) is 0x39c and
// sizeof(cLegoSkeleton) is 0x3a0, so the four added bytes ARE this pointer. That corroborates the
// `: cWalkerSkeleton` base from a different direction than the GetObjectSize argument above.
//
// The OG re-reads +0x39c and ->+0x5c for the second test rather than reusing the first load, so both
// are spelled as fresh reads here.
//
// 1.0f goes to +0xe4 and +0xe8 from ONE `mov ecx,0x3f800000` (the value-CSE signal), and +0xf4 is a
// 16-BIT store (`mov word ptr [eax+0xf4],0`), so that field is a short.
//
// The x87 block is a self-contained expression tree -- three floats from a 12-byte block at +0x118,
// squared, summed, `fsqrt`, scaled -- with NO frame temporaries and no `sub esp` at all. That is why it
// is not the interleaved-x87 floor shape. The scale constant is 0x400f31cd = 2.2374146f (the old literal 2.2372882f was a mis-decode that
// reloc_target_check caught 02.12.2026: byte-identical code, wrong .rdata value); **its MEANING
// is unknown -- it is close to the m/s-to-mph factor 2.2369363 but not equal, so it is NOT that.**
//
// RETURN TYPE: the header declares `virtual int UpdatePhysics()` (the oracle's slot signature) but NO
// path in the OG sets eax -- the epilogue is a bare `ret`. Declared `int` to match the header, with no
// `return`, which is exactly what the OG emits. [Header clash recorded on the row, not resolved here.]
// Declared rather than #include <math.h> (this TU builds /Zl). `#pragma intrinsic` is what makes /Oi
// lower it to a bare `fsqrt` instead of a CRT call, which is what the OG has.
extern "C" double __cdecl sqrt(double);
#pragma intrinsic(sqrt)

struct cLegoSkelPhysView {
    int  Helper_452fc0();              // 0x00452fc0 [declared-only; __thiscall, nullary]
};

int cLegoSkeleton::UpdatePhysics()
{
    if (_unk300 == 0) {
        cLegoMiniFig *p = m_minifig;
        cLegoRacer *q = p->racer;
        if (q != 0 && p->mode == 2) {
            q->m_surfaceFX.m_surfaceId = 0;
            q->m_surfaceFX.m_f04 = 1.0f;
            q->m_surfaceFX.m_f00 = 1.0f;
            cLegoRacer *r = m_minifig->racer;
            if (r != 0) {
                Vector *v = &r->m_mobile->m_vel;
                Helper_451800((float)sqrt(v->x * v->x + v->y * v->y + v->z * v->z) * 2.2374146f);
            }
        }
    }
    // VC6 makes C4716 ("must return a value") a hard ERROR, so a `return` is unavoidable. `return 0;`
    // would cost an `xor eax,eax` the OG does not have. Returning the trailing call's result costs
    // NOTHING -- eax already holds it when the epilogue runs, which is exactly the OG's tail.
    // [INFERENCE, not attested: this makes 0x00452fc0 an int-returning thiscall.]
    return ((cLegoSkelPhysView *)this)->Helper_452fc0();
}

// cLegoSkelPhysView::Helper_451800(float)  (OG 0x00451800, 0xd0 bytes, NO padding -- 0x004518d0 is
// UpdatePhysics above). `mov edi,ecx` = __thiscall; BOTH exits are `ret 4`. Defined on the view rather
// than on cLegoSkeleton because the view is already what the call site casts to, and Minifigs.h stays
// untouched. The class is still cLegoSkeleton: this reads `[edi+0x39c]`, the same own-dword.
//
// **THE FLOAT PARAMETER IS DEAD.** With `push esi` / `push edi` and no `sub esp`, argument 1 sits at
// [esp+0xc] and NOTHING in the 0xd0 bytes reads it. The floats that appear are pushed LITERALS (0.5f
// twice, 100.0f once). It must still be declared or `ret 4` will not match.
//
// **EIGHT GUARDS ALL REACH 0x004518cb** (`pop edi/pop esi/ret 4`) -- computed, not assumed -- so this is
// a nested-if chain, not early returns. The float compare is the only two-way branch, and its arms each
// end in their own `ret 4` (tail duplication, still a plain if/else): `fld [esi+0x194]` /
// `fcomp [g_zero52f2f0]` / `fnstsw` / `test ah,0x41` / `jz`, i.e. the GREATER path jumps.
//
// The OG RE-READS `[edi+0x39c]->[0x5c]` after the three vcalls rather than reusing the earlier load, so
// that is spelled as a fresh read here.
//
// Push order gives the argument order: `push 0.5f` then `push 100.0f` means 100.0f is arg1.
//
// [NO NAME IS CLAIMED for this function or any callee; the vtable slots below are BYTE OFFSETS only.]
struct cSkelPhysObjV {                 // 0x004b7dd0's result; only slots 9/11/12 are real
    virtual int  q00(); virtual int q01(); virtual int q02(); virtual int q03(); virtual int q04();
    virtual int  q05(); virtual int q06(); virtual int q07(); virtual int q08();
    virtual int  Slot9();              // byte 0x24
    virtual int  q10();
    virtual void Slot11(float a);      // byte 0x2c
    virtual void Slot12(int a);        // byte 0x30
};

struct cSkelPhysCtlV {                 // B->[0x1f0]; only slots 14/21 are real
    virtual int  q00(); virtual int q01(); virtual int q02(); virtual int q03(); virtual int q04();
    virtual int  q05(); virtual int q06(); virtual int q07(); virtual int q08(); virtual int q09();
    virtual int  q10(); virtual int q11(); virtual int q12(); virtual int q13();
    virtual void Slot14(float a, float b);   // byte 0x38
    virtual int  q15(); virtual int q16(); virtual int q17(); virtual int q18(); virtual int q19();
    virtual int  q20();
    virtual void Slot21();                   // byte 0x54
};

struct cSkelPhysIterV {                            // 0x004b7f60's result
    cSkelPhysObjV *Helper_4b7dd0();                // 0x004b7dd0 [declared-only; nullary thiscall]
};

struct cSkelPhysFinderV {                          // the object whose pointer lives at 0x0054a330
    cSkelPhysIterV *Helper_4b7f60(void *node, int a, int b, int c);   // 0x004b7f60 [declared-only]
};

extern cSkelPhysFinderV *g54a330;                  // 0x0054a330

void cLegoSkeleton::Helper_451800(float unusedSpeed)
{
    cLegoMiniFig *a = m_minifig;
    if (a != 0) {
        cLegoRacer *b = a->racer;
        if (b != 0 && b->m_racerControl == 1) {
            cController *it = g_controlInterface->GetController((void *)b, 0, 0, 1);
            if (it != 0) {
                cSkelPhysObjV *o = (cSkelPhysObjV *)it->GetRealDevice();
                if (o != 0 && o->Slot9() != 0) {
                    o->Slot11(0.5f);
                    o->Slot12(0);
                    cLegoRacer *b2 = m_minifig->racer;
                    cSkelPhysCtlV *c = b2->m_effect;
                    if (c != 0) {
                        // ARM ORDER IS THE OG'S: the `<=` body is the FALL-THROUGH and the `>` body is
                        // the jump target, which is what makes the compare `jz` rather than `jnz`.
                        if (b2->m_rageStrength <= 0.0f) {
                            c->Slot21();
                            b2->m_effectActive = 0;
                        } else {
                            if (b2->m_effectActive == 0) {
                                c->Slot14(100.0f, 0.5f);
                                b2->m_effectActive = 1;
                            }
                        }
                    }
                }
            }
        }
    }
}

// cLegoMiniFig::InitialiseShield()  (OG 0x004512a0, 0x14b bytes) -- build the shield material and
// texture, clear the shield timers, and register BOTH render objects with the game manager's shield
// animator at rate 0. The trio's other two members (ShutdownShield 0x004513f0, UpdateShield 0x00451440)
// are byte-DONE and corroborate every field offset used here.
//
// SIZE 0x14b re-derived from the bytes: bare `c3` (zero args) at 0x004513ea, 5 `90` to ShutdownShield.
// Frame `sub esp,0x68; push ebx; push esi` => esp = E-0x70, and `props` sits at [esp+0x18] = E-0x58.
// `xor ebx,ebx` at the top; ebx stays 0 for the whole body (every zero store and both 0.0f args).
//
// THE FRAME IS NOT "15 SHUFFLED TEMPORARIES" (the recorded reject) -- it is ONE cMaterialProps plus a
// 16-byte scratch quad just below it. cMatPropBlock is an opaque `int w[19]`, so the props block is
// really FOUR 16-byte quads (w[0..15]) then w[16..18]; the OG default-constructs the quad temp FOUR
// times -- three zeroed, one set to 1.0f -- and VC6 constant-propagates the zeros through registers
// instead of copying three of them. The float constants land as INTEGER immediates because the
// destination is an int array, which is expected, not a tell against the struct.
struct sMatQuad {                       // 16-byte aggregate; the default ctor is what zeroes the slots
    float a, b, c, d;
    sMatQuad() { a = 0.0f; b = 0.0f; c = 0.0f; d = 0.0f; }
};

// The OG frame is 0x68 = 0x10 (the scratch quad) + 0x58 and it stores 0 at props+0x54. cMaterialProps IS
// 0x58 (sizeof ATTESTED -- see include/Textures.h), so the record is the struct itself with NO extra
// field. This used to carry `int tail` as a TU-local stand-in for props+0x54 while the shared struct was
// still 0x4c+8 = 0x54; that wrapper is RETIRED now the spine has field_54, because keeping it makes
// sShieldProps 0x5c and this frame `sub esp,0x6c` instead of the OG 0x68. MEASURED all three:
// pre-header-edit 0x68 / header edit + wrapper kept 0x6c / header edit + wrapper retired 0x68.
// That shift was INVISIBLE to verify_tu AND audit_bytematch: this row is REIMPLEMENTED and owns no
// golden, so neither gate reads its frame. Rule earned: a spine SIZE change must be re-measured on every
// BY-VALUE embed in the closure, not only on blessed goldens.
struct sShieldProps { cMaterialProps p; };

extern char g_shieldMatName[];          // 0x005434fc  (SetAnimName)
extern char g_shieldTexName[];          // 0x00542ea8  (LoadTexture) -- a DIFFERENT string

void cLegoMiniFig::InitialiseShield()
{
    sShieldProps props;
    sMatQuad *blk = (sMatQuad *)props.p.props.w;

    sMatQuad one;
    // Assigning these through a `sMatQuad *` instead was MEASURED INERT (16l) -- identical score, count
    // and first divergence. VC6 sees through the indirection and still folds the default ctor away.
    one.a = 1.0f; one.b = 1.0f; one.c = 1.0f; one.d = 1.0f;
    blk[3] = one;

    sMatQuad z0; blk[0] = z0;
    sMatQuad z1; blk[1] = z1;
    sMatQuad z2; blk[2] = z2;

    props.p.props.w[16] = 0;
    props.p.props.w[17] = 0x3f000000;     // 0.5f -- integer immediate, as the OG emits it
    props.p.props.w[18] = 1;
    props.p.name[0] = 0;
    props.p.field_54 = 0;
    props.p.SetAnimName(g_shieldMatName);

    *(int *)((char *)this + 0x17c) = gpRenderer->LoadMaterial(&props.p, 1);
    *(int *)((char *)this + 0x178) = gpRenderer->LoadTexture(g_shieldTexName, 1, 255, 1, 1);
    *(int *)((char *)this + 0x170) = 0;
    *(int *)((char *)this + 0x174) = 0;

    cGameManager *gm = &gTheGameManager;
    gm->AddToShieldAnimator(((cObject *)head)->m_renderObject, 0.0f);
    gm->AddToShieldAnimator(((cObject *)skeleton)->m_renderObject, 0.0f);
}

// ---------------------------------------------------------------------------------------------------
// File-scope static-initialiser scaffolding for the object at 0x0056f638, whose vptr is 0x00531c3c.
// 19z read the whole cluster (init thunk 0x004515c0, ctor 0x004515d0, ??_G 0x00451600, atexit
// registration 0x00451620, dtor body 0x00451630) and recorded that THE CLASS IS NOT IDENTIFIED -- only
// one vptr address and four fields are readable. It stays unidentified here: the layout below is a
// .cpp-LOCAL view with a POSITIONAL name, asserting nothing the tree cannot support.
//
// `ScalarDeletingDtor` is a ROLE name, not a class-specific invention: the MSVC ??_G ABI is what the
// bytes prove (hidden deleting flag, bit-0 test, operator delete, returns `this`), exactly as for
// cLegoMiniFig::ScalarDeletingDtor above.
extern int vt_531c3c;   // 0x00531c3c

struct sStatic56f638 {
    int     *vtable;    // +0x00
    int      f04, f08;  // +0x04, +0x08  zeroed by the initialiser at 0x004515d0
    unsigned f0c;       // +0x0c  a DWORD flags field -- the OG loads it whole into eax, masks AL twice
                        // and stores the dword back, which is the 32-bit-field form, not a byte field
    void *ScalarDeletingDtor(char flags);
};

// (OG 0x00451600, 0x20 bytes) -- the real destructor 0x00451630 does nothing but re-stamp the vptr, so
// MSVC INLINED it here rather than emitting a call, the same collapse as cContactForceController 29f.
void *sStatic56f638::ScalarDeletingDtor(char flags)
{
    vtable = &vt_531c3c;
    if (flags & 1) operator delete(this);
    return this;
}

// The static object itself, at 0x0056f638.
extern sStatic56f638 g_static56f638;

// (OG 0x004515d0, 0x25 bytes) -- the DYNAMIC INITIALISER for that static, NOT a __thiscall constructor:
// every access is an ABSOLUTE address and the function ends in a bare `ret` with ecx never read, which is
// what MSVC emits when an inline constructor is expanded into the file-scope initialiser it generates.
// Written out by hand for the same reason as 29f: the compiler-generated symbol (`??__E...`) cannot be
// targeted, and the codegen is what is being reproduced.
void InitStatic56f638()
{
    g_static56f638.vtable = &vt_531c3c;
    g_static56f638.f04 = 0;
    g_static56f638.f08 = 0;
    g_static56f638.f0c &= 0xfffffffe;   // TWO SEPARATE STATEMENTS on a dword field: VC6 narrows each to
    g_static56f638.f0c &= 0xfffffffd;   // AL and does NOT fold them, which is what the OG shows
}

// (OG 0x00451630, 0xb bytes) -- the matching TEARDOWN, and like the initialiser above it is NOT a
// method: `mov dword ptr [0x0056f638], 0x00531c3c` uses ABSOLUTE addressing, ecx is never read, and it
// ends in a bare `ret`. It is the `void __cdecl(void)` callback that 0x00451620 hands to atexit, with
// the inline destructor -- which does nothing but re-stamp the vptr -- expanded into it.
void DestroyStatic56f638()
{
    g_static56f638.vtable = &vt_531c3c;
}

// (OG 0x00451620, 0xc bytes) -- the atexit registration: `push 0x00451630; call 0x00519f5e; pop ecx;
// ret`. The pushed address is DestroyStatic56f638 above, which is what pins that function's role.
extern "C" int __cdecl atexit(void (__cdecl *f)(void));

void RegisterStatic56f638Dtor()
{
    atexit(DestroyStatic56f638);
}

// (OG 0x004515c0, 0xa bytes) -- the CRT static-init thunk: `call 0x004515d0` then `jmp 0x00451620`,
// both displacements resolved by hand. Run the initialiser, then TAIL-CALL the atexit registration.
void InitThunk56f638()
{
    InitStatic56f638();
    RegisterStatic56f638Dtor();
}

#include "String24.h"   // String24 + its INLINED operator== -- the whole of ProcessMessage below

// ---------------------------------------------------------------------------------------------------
// cLegoSkeleton::ProcessMessage(String24&, void*)  (OG 0x00451960, 0x11f, ends `c2 08 00` at 0x00451a7c
// then ONE `90`; PS2 0x291d00, 548 bytes) -- a FIVE-way message dispatcher, and every arm forwards to
// the same target object: `*(void **)(*(char **)(this + 0x39c) + 0x5c)`.
//
// ORACLE-ATTESTED, and the address is the hole between UpdatePhysics 0x004518d0 (0x8c, ending
// 0x0045195c) and that method's own @88@ adjustor thunk at 0x00451a80 -- both rowed to this TU.
//
//   "PIT SURFACE CONTACT" 0x00576fb0  -> target slot 26 (+0x68) with *(void **)param DEREFERENCED
//   "HIT A PICKUP"        0x00577078  -> NOTHING. The arm exists and consumes the message; the OG
//                                        branches straight to the epilogue.
//   LRMSG_HitRacer        0x00577030  -> slot 15 (+0x3c), but ONLY IF THE TARGET IS NON-NULL --
//                                        this is the one arm that null-checks.
//   0x00577060 / 0x00576f50           -> slot 15 as well, no null check.
//
// **TWO OF THE FIVE NAME STRINGS ARE UNREAD.** 0x00577060 and 0x00576f50 have no `push <lit>; mov ecx,
// <global>` ctor in the block this tick searched, so they are ADDRESS-NAMED here. The literal table at
// 0x00548ff0 runs "PIT SURFACE CONTACT" | "HIT A PICKUP" | "HIT A GOLDEN BRICK" | "HIT A BONUS VORTEX" |
// "PLAYER WANTS WEAPON", and the two middle entries are the only ones not yet bound to a global -- so
// they are the CANDIDATES, but which is which is NOT established and the names below do not claim it.
//
// The last compare uses eax as its own induction pointer (`mov dl,[eax]` / `mov bl,[edi+eax]` /
// `cmp bl,dl`) where the earlier four keep eax as the base and walk edx. Same source, different register
// pressure at the tail -- do not read it as a different comparison.
struct sSkelMsgTarget {
    virtual void v0();  virtual void v1();  virtual void v2();  virtual void v3();
    virtual void v4();  virtual void v5();  virtual void v6();  virtual void v7();
    virtual void v8();  virtual void v9();  virtual void v10(); virtual void v11();
    virtual void v12(); virtual void v13(); virtual void v14();
    virtual void Slot15(String24 &name, void *param);      // vtbl+0x3c
    virtual void v16(); virtual void v17(); virtual void v18(); virtual void v19();
    virtual void v20(); virtual void v21(); virtual void v22(); virtual void v23();
    virtual void v24(); virtual void v25();
    virtual void Slot26(void *what);                        // vtbl+0x68
};

// TU-LOCAL. The first two names are READ FROM THE IMAGE; the last three are ADDRESS-NAMED (LRMSG_HitRacer
// is also declared in include/WeaponStealth.h at the same address).
extern String24 LRMSG_PitSurfaceContact;   // 0x00576fb0 "PIT SURFACE CONTACT"
extern String24 LRMSG_HitAPickup;          // 0x00577078 "HIT A PICKUP"
extern String24 LRMSG_HitRacer;            // 0x00577030
extern String24 LRMSG_Msg577060;           // 0x00577060 [string UNREAD]
extern String24 LRMSG_Msg576f50;           // 0x00576f50 [string UNREAD]

void cLegoSkeleton::ProcessMessage(String24 &msg, void *param)
{
    // The target is the rider's racer (m_minifig +0x39c -> racer +0x5c), seen through its vtable.
    if (msg == LRMSG_PitSurfaceContact) {
        ((sSkelMsgTarget *)m_minifig->racer)->Slot26(*(void **)param);
    } else if (msg == LRMSG_HitAPickup) {
        return;
    } else if (msg == LRMSG_HitRacer) {
        sSkelMsgTarget *t = (sSkelMsgTarget *)m_minifig->racer;
        if (t != 0)
            t->Slot15(LRMSG_HitRacer, param);
    } else if (msg == LRMSG_Msg577060) {
        ((sSkelMsgTarget *)m_minifig->racer)->Slot15(LRMSG_Msg577060, param);
    } else if (msg == LRMSG_Msg576f50) {
        ((sSkelMsgTarget *)m_minifig->racer)->Slot15(LRMSG_Msg576f50, param);
    }
}
// ===================== sInitLegoMiniFig -- the cLegoMiniFig spawn descriptor =====================
// sInitLegoMiniFig::sInitLegoMiniFig(cLegoRacer*,int,int,int,int,const String24&)  (OG 0x0044e420,
// 0x89 = 137 bytes, 44 instructions; PS2 0x0028dc50). Evidence:
// docs/evidence/minifigs/evidence-0044e420-sinitlegominifig-sinitlego-2026-10-20-lawrence-ix.md
//
// ** SIZE CONFLICT, PC WINS ** LR2.MAP:16419 gives the PS2 body 0x164; the PC body measures 0x89 four
// independent ways (terminator `c2 18 00` = ret 0x18 at 0x0044e4a6, then 7 x 90 pad, then a 5-byte
// `e9 0b 00 00 00` JMP THUNK at the 16-aligned 0x0044e4b0 -- NOT a body -- landing on MyInitSkel at
// 0x0044e4c0). Never pass 0x164 as --og-size. The reason PC is 0xAB smaller is UNREAD (Ghidra was down
// for the evidence run); PS2 is the layout oracle, PC is the deliverable.
//
// LAYOUT (0x64, closed): the head +0x00..+0x33 **IS** an sInitCObject -- the consumer
// cLegoMiniFig::cLegoMiniFig(sInitLegoMiniFig&) at 0x0044f450 hands this SAME descriptor pointer over
// UNCHANGED as cObject(eObjType, sInitCObject *, cAtomPhysics *)'s 2nd argument at 0x0044f46b, so a
// sInitLegoMiniFig * is accepted where an sInitCObject * is required. The ten unconditional writes tile
// +0x00..+0x63 with no gaps (4+24+24+4+4+4+4+4+4+24 = 100), and LR2.MAP attests 0x64 on five objects of
// this class (fig_init 24077, InitSparky 24121, InitAlienQueen 24122, InitRocketRacer 24123,
// InitSanister 24125). DERIVATION (not a flat head member) is the [inferred] spelling whose closing
// check is this matcher; the LAYOUT claim does not depend on it.
//
// THE HEAD IS NOT A VPTR. `mov dword ptr [ebx],2` at 0x0044e451 stores the immediate 2 into
// sInitCObject::ctl -- the packed cObjectControl value include/Object.h:55 documents. cLegoMiniFig's own
// vptr is installed separately by the CONSUMER (mov dword ptr [ebx],0x531be4 at 0x0044f51c). Modelling
// this store as a vtable write produces a wrong instruction.
struct cLegoRacer;   // pointer-only 1st parameter (LR2.MAP:1237); NULL at 7 of the 8 retail call sites.

struct sInitLegoMiniFig : sInitCObject {
    cLegoRacer *racer;   // +0x34  arg0  (consumer: cLegoMiniFig+0x5c)
    int         f38;     // +0x38  arg1  -- OFFSET-NAMED: the values are exactly {1,5,6} and the
                         //        meaning is TODO (packet sec.13.2; closing check is the +0x58
                         //        consumers in cLegoMiniFig). Do not name it from that until read.
    int         f3c;     // +0x3c  arg2  -- 0 at every retail site.
    int         f40;     // +0x40  the one field NOT fed by an argument: the immediate 0.
    int         f44;     // +0x44  arg3  -- 0 at every retail site.
    int         f48;     // +0x48  arg4  -- 0 at every retail site.
    String24    f4c;     // +0x4c  arg5, copied in by an inlined 6-dword `rep movsd`. [name TODO]
                         //        +0x4c..+0x63 is the read high-water in the consumer too.
    sInitLegoMiniFig(cLegoRacer *racer, int i1, int i2, int i3, int i4, const String24 &name);
};                        // 0x64 -- and the whole of it is written by this ctor.

// THE CONSTRUCTION-ORDER TRAP. The two temporaries are built EMPTY-FIRST but the fields are STORED
// "NoName"-FIRST, so a source shape that initialises +0x04 from "" and +0x1c from "NoName" is WRONG even
// though it contains the same two literals and the same three `rep movsd`s. Which retail instruction
// proves which slot:
//   * +0x04 = "NoName"  -- `push 0x0053e178` at 0x0044e437 feeds the SECOND ctor call at 0x0044e442; its
//     returned `this` is taken by `mov esi,eax` at 0x0044e44f and the `lea edi,[ebx+4]` at 0x0044e447
//     makes 0x0044e457's `rep movsd` land on +0x04.
//   * +0x1c = ""        -- `push 0x00553888` at 0x0044e429 feeds the FIRST ctor call at 0x0044e432; that
//     `this` is parked by `mov ebp,eax` at 0x0044e440, re-fetched by `mov esi,ebp` at 0x0044e465, and
//     `lea edi,[ebx+0x1c]` at 0x0044e45d makes 0x0044e46b's `rep movsd` land on +0x1c.
// That is exactly what a DELEGATING base initialiser does here, and it is why this is written as
// `: sInitCObject(2, "NoName", "")` rather than as two member initialisers: MSVC evaluates the base
// ctor's arguments RIGHT-TO-LEFT, so the `owner` temporary ("") is built first and the `name` temporary
// ("NoName") second, while the base's own fields are then initialised in DECLARATION order
// (ctl, name, owner) -- the OG's two ctor calls, then the head store, then the two copies in that order.
// Writing them as member initialisers instead would construct IN PLACE (lea ecx,[ebx+4] / call) and put
// the literals in the wrong slots. include/Object.h:62 records the same right-to-left reasoning for the
// 3-argument sInitCObject ctor; this body is the second witness.
//
// THE TEMPORARIES ARE WRITTEN EXPLICITLY, and that is load-bearing, not style.  Writing
//   : sInitCObject(2, "NoName", "")
// and letting the const char* convert IMPLICITLY gives the same two ctor calls and the same three
// copies, but MSVC then folds the temp addresses back into `lea esi,[esp+N]` at the use sites, so EBP
// is never allocated: 41 instructions instead of 44 (it drops push ebp / mov ebp,eax / pop ebp) and
// every later esp displacement shifts by 4.  Writing String24("NoName") / String24("") keeps the
// ctor's returned this live across the second call, which is what parks it in EBP.  Measured: the
// implicit form is 68.2 percent skeleton / counts-agree=no on base, and the SAME 41 insns on sp5,
// pack, pack5 and rtm -- so it is a SOURCE-SHAPE miss, not a register-allocation floor.  The explicit
// form is 100 percent skeleton with the byte layer clean.
//
// The asymmetry that keeps the copy count honest: arg5 is copied by an inlined `rep movsd` (MSVC treats
// String24 as trivially copyable, include/String24.h) while the two LITERALS go through the ctor. Three
// copies, two ctor calls -- do not let the toolchain route a literal through a copy or an arg through a
// ctor. Frame `sub esp,0x30` is exactly the two 24-byte temporaries and nothing else.
sInitLegoMiniFig::sInitLegoMiniFig(cLegoRacer *racer, int i1, int i2, int i3, int i4, const String24 &name)
    : sInitCObject(2, String24("NoName"), String24("")),
      racer(racer), f38(i1), f3c(i2), f40(0), f44(i3), f48(i4), f4c(name)
{
}
