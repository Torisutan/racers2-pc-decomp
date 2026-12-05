// cFlare.cpp — cFlare (lens-flare game object). PS2 twin cFlare.cpp / cFlare. Backend base.

#include "cFlare.h"
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190, DONE)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

// cFlare::InitialiseObject()  (OG 0x0043c650, 0x8e bytes; PS2 0x35bc20, vtable slot 4) -- if this flare has
// no active handle yet (@+0x58 == -1), fill an sInitFlare from the descriptor block at @+0x44 and hand it to
// cEffectFlares::StartFlare, keeping the returned handle. Then run the cObject base init either way.
//
// SIZE 0x8e RE-DERIVED AND CONFIRMED CORRECT: `ret` at 0x0043c6dd, two `90` bytes, next function
// ShutDownObject at the 16-byte-aligned 0x0043c6e0.
//
// THE `sub esp,0x1c` IS THE sInitFlare TEMP, and its DEFAULT CTOR is the reason this body is 0x8e bytes.
// The OG writes -1, 0, 0 and 0.5f into the temp and then OVERWRITES three of them from the descriptor --
// dead stores VC6 keeps and GCC removed, which is why the PS2 twin shows only the surviving `= 0`. Writing
// `sInitFlare init;` with the ctor in the header reproduces them.
//
// THE COLOUR BYTES ARE SWAPPED, NOT COPIED. src+0x44 -> col[2], +0x45 -> col[1], +0x46 -> col[0],
// +0x47 -> col[3]: the first three reversed and the fourth straight, i.e. a BGRA/RGBA channel swap. The
// twin's CONCAT13(src[0x47], CONCAT21(CONCAT11(src[0x44], src[0x45]), src[0x46])) says the same thing --
// low byte first is src[0x46]. Copying them straight through would be a silent behavioural bug that a
// green golden would NOT catch.
void cFlare::InitialiseObject()
{
    if (m_handle == -1) {
        sInitFlare init;
        sInitFlareObj *src = (sInitFlareObj *)m_objInit;
        init.pos = src->pos;
        init.size = src->size;
        init.col[2] = src->col[0];
        init.col[1] = src->col[1];
        init.col[0] = src->col[2];
        init.col[3] = src->col[3];
        init.type = src->type;
        cEffectFlares *fx = ((cFlareMgr *)gTheGameManager.m_effectsMgr)->flares;
        m_handle = fx->StartFlare(init);
    }
    cObject::InitialiseObject();                    // cObject::InitialiseObject 0x004a2f10
}

// cFlare::ShutDownObject()  (OG 0x0043c6e0, 0x32 bytes; PS2 0x0035bce0, vtable slot 7) — run the cObject base
// teardown, then if this flare is still active (@+0x58 != -1) and the effects-manager singleton + its cEffectFlares
// sub-object both exist, stop the active flare; finally mark the handle inactive.
void cFlare::ShutDownObject()
{
    cObject::ShutDownObject();                      // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
    if (m_handle != -1) {
        cFlareMgr *mgr = (cFlareMgr *)gTheGameManager.m_effectsMgr;
        if (mgr != 0) {
            cEffectFlares *fx = mgr->flares;
            if (fx != 0)
                fx->StopFlare(m_handle);
        }
        m_handle = -1;
    }
}

// cFlareCircle::ShutDownObject()  (OG 0x0043c8d0, 0x5b bytes; PS2 0x0035ba80, vtable slot 7) — run the cObject base
// teardown, then if the first flare is active (@+0x5c != -1) and the effects-manager + its cEffectFlares exist,
// stop every flare in the @+0x5c handle array (count @+0x58) and reset each handle to -1.
void cFlareCircle::ShutDownObject()
{
    cObject::ShutDownObject();                      // cObject::ShutDownObject 0x004a2fe0 (real base teardown)
    int *p = m_handles;
    if (*p != -1 && gTheGameManager.m_effectsMgr != 0 && ((cFlareMgr *)gTheGameManager.m_effectsMgr)->flares != 0) {
        int i = 0;
        while (i < m_count) {
            ((cFlareMgr *)gTheGameManager.m_effectsMgr)->flares->StopFlare(*p);
            *p = -1;
            i++;
            p++;
        }
    }
}

// The global flare-release helper (@0x0067a318) whose method @0x4bd590 tears down one flare instance.
// That address is the particle-manager singleton -- ORACLE-ATTESTED as `gParticleManager (object,global)
// found in Particles.cpp` -- and 0x004bd590 is cParticleManager::FreeParticle, which Particles.h already
// declares. This TU used to add `extern cFlareReleaser g_flareReleaser` for the same object, a second
// symbol under a third name. Collapsed 2026-07-30: the VIEW TYPE below stays (it keeps this TU's
// `Release` spelling and the reloc-masked call shape), only its global is gone.
struct cFlareReleaser { void Release(void *flare); };   // 0x004bd590 (= cParticleManager::FreeParticle)
#include "Particles.h"   // cParticleManager + gParticleManager @0x0067a318 (OBJECT, not a pointer)


// ⛔⛔ 0x00477350 MOVED TO src/effects/FlareFX.cpp AT t1244, AND RENAMED
// cFlareEffect::StopFlare -> cEffectFlares::StopFlare. [declared-only] here now.
//
// `cFlareEffect` IS A REPO-LOCAL DUPLICATE OF THE ORACLE'S `cEffectFlares`, and the tree
// already said so in three places before this tick:
//   include/cFlare.h  "0x00477350 cEffectFlares::StopFlare(int) [byte-DONE]" on the declaration
//   include/cFlare.h  cFlareMgr's comment: "cEffectsManager: cEffectFlares* @+0x84"
//   the golden itself: cEffectFlares.StopFlare.match
// and the LAYOUTS are the same object: the body indexes `this + handle*0x18 + 4` and
// `this + 0x1804`, which include/FlareFX.h models as sFlareContainer flares[256] at +0x04,
// stride 0x18, and int field1804. LR2.MAP attests StopFlare__13cEffectFlaresFi in FlareFX.cpp.
//
// The cFlareEffect VIEW was COLLAPSED onto cEffectFlares 2026-10-16 (queue spine-unify-sinitflare):
// include/cFlare.h now includes include/FlareFX.h and cFlareMgr::flares is cEffectFlares *, so this
// TU's two call sites (StartFlare / StopFlare) reach the canonical cEffectFlares directly -- same
// addresses, and the ?StartFlare@cFlareEffect / ?StopFlare@cFlareEffect link externals are gone.

#include "Renderer.h"   // gpRenderer @0x00549dfc -- its +0x4d0 is the detail/quality level

extern "C" double cos(double);
extern "C" double sin(double);
#pragma intrinsic(cos, sin)

extern float g_pi531038;      // 0x00531038 (= 3.14159274f). NOTE the PC computes the full turn as PI + PI
                              // where the PS2 twin carries 6.2831855 as a single literal.
extern float g_pt1_531104;   // 0x00531104 (= 0.1f). The PS2 twin DIVIDES by 10.0 here; the PC multiplies
                              // by the reciprocal -- the two builds fold this constant in opposite
                              // directions from each other.

// cFlareCircle::InitialiseObject()  (OG 0x0043c7a0, 0x123; PS2 InitialiseObject__12cFlareCircleFv
// 0x35b860, vtable slot 4) -- body-confirmed. Lay out a ring of lens flares, once: if the first handle
// (+0x5c) is still -1, read the ring descriptor at +0x44 (centre +0x34/+0x38/+0x3c, radius +0x40, the
// flare appearance bytes +0x48..+0x50, count +0x44) and copy the appearance into a stack sInitFlare. The
// count is scaled down on low detail levels -- below quality 7 it becomes count * (quality + 3) / 10 --
// then N flares are started evenly around the circle, each at centre + radius * (cos t, ., sin t) with t
// stepping by a full turn divided by the count. Every returned handle lands in the +0x5c array. Finally
// the cObject base initialise runs.
//
// **THE LOCAL MUST BE A REAL `sInitFlare` (28 bytes, ctor'd) - NOT A RAW BYTE ARRAY. DO NOT "SIMPLIFY".**
// It was `unsigned char init[0x20]` (32 bytes), which made the frame `sub esp,44` against the OG's
// `sub esp,40` - the one-dword-too-many this row recorded for ages. The real struct also supplies the
// ctor's four default stores, which the OG emits and a byte array cannot. Measured 24z, base+/Oy-:
// 47.0 -> 53.8. Decoded from the OG's own stack map: the colour bytes land at [ebp-24..-21], so `col` is
// at ebp-24 and the struct base is ebp-40, and the stores [ebp-28]=0 / [ebp-24]=-1 / [ebp-20]=0.5f /
// [ebp-16]=0 are exactly sInitFlare::sInitFlare().
//
// **THE COLOUR MAPPING IS THE SAME BGRA SWAP AS THE SIBLING cFlare::InitialiseObject - AND IT WAS WRONG
// HERE UNTIL 24z.** The OG stores cfg+0x4c -> [ebp-22] = col[2], +0x4d -> [ebp-23] = col[1],
// +0x4e -> [ebp-24] = col[0], +0x4f -> [ebp-21] = col[3]: first three REVERSED, fourth straight. This
// source previously wrote cfg+0x4c into col[1] and cfg+0x4d into col[0] - a silent channel bug a green
// golden would NOT have caught. Correcting it COSTS 1.1 (53.8 -> 52.7) because our block burns three
// scratch registers where the OG alternates two, which no C++ construct can name (23z/24b). **CORRECTNESS
// WINS; DO NOT REVERT THE MAPPING TO BUY THE POINT BACK.**
void cFlareCircle::InitialiseObject()
{
    int  *slot = m_handles;
    if (*slot == -1) {
        sInitFlareCircle *cfg = (sInitFlareCircle *)m_objInit;
        sInitFlare init;
        *(int *)&init.size = *(int *)&cfg->size;
        init.col[2] = cfg->col[0];
        init.col[1] = cfg->col[1];
        init.col[0] = cfg->col[2];
        init.col[3] = cfg->col[3];
        init.type = cfg->type;
        int count = cfg->count;
        m_count = count;
        if (gpRenderer->m_detailLevel < 7)
            m_count = (int)((float)(gpRenderer->m_detailLevel + 3)
                            * (float)count * g_pt1_531104);
        float a = 0.0f;
        float step = (g_pi531038 + g_pi531038) / (float)m_count;
        int   i = 0;
        if (m_count > 0) {
            do {
                float c = (float)cos(a);
                *(int *)&init.pos.y = *(int *)&cfg->centre.y;
                init.pos.x = c * cfg->radius + cfg->centre.x;
                float s = (float)sin(a);
                init.pos.z = s * cfg->radius + cfg->centre.z;
                int h = ((cFlareMgr *)gTheGameManager.m_effectsMgr)->flares->StartFlare(init);
                a = a + step;
                *slot = h;
                i++;
                slot++;
            } while (i < m_count);
        }
    }
    cObject::InitialiseObject();
}

// ---------------------------------------------------------------------------------------------------
// cRegisterFlare -- the object-registry factory object for "cFlare".
//
// **OWNER AND CLASS NAME ARE ORACLE-ATTESTED, NOT INFERRED.** LR2.MAP places all of these in
// `cFlare.cpp`, the same TU this file already reconstructs:
//   gRegisterFlare / pRegisterFlare        (object,global)
//   __vt__14cRegisterFlare                 (object,multidef)
//   MakeGameObj__14cRegisterFlareFiPv      (func,multidef)
// So this belongs here rather than in a new file -- one OG .obj, one src file.
//
// The dynamic initializer: OG 0x0043c5e0, 0x1a bytes, `ret` at 0x0043c5f9, then SIX `90` before the next
// function at 0x0043c600. An incremental-link trampoline sits at 0x0043c5d0 just ahead of it.
//
// EXACTLY the shape already byte-matched for cRegisterMiniFig (src/minifigs/CDFMiniFigs.cpp 0x0043c590,
// also 0x1a) and cRegisterWeaponPickup: run the cClassRegistration base ctor 0x004bd200 with the
// registry name, then overwrite the base vtable with this class's own.
//
// The pushed literal lives at 0x00542214 and READS "cFlare" -- read from the bytes directly, not taken
// from the sibling file's comment. **THE MATCH CANNOT CONFIRM IT: the push operand is a masked reloc, so
// any string would score identically.** ("cFlareCircle" follows at 0x0054221c and belongs to
// cRegisterFlareCircle, which the oracle lists in this same TU.)
//
// `push <name>` comes BEFORE `mov ecx,<global>`: the argument is pushed first, the receiver loaded
// second. `mov ecx,0x0056ccf0` is a BARE IMMEDIATE INTO ecx, so the global is the OBJECT, not a pointer.
#include "ClassRegistration.h"   // cClassRegistration base + its ctor 0x004bd200 (declared-only)

// cRegisterFlare's own vtable, 0x00531044. Its slots are deliberately NOT enumerated: .rdata was not
// read for them, and the initializer only stores the table's address.
extern int cRegisterFlare_vt;        // 0x00531044

struct cRegisterFlare : cClassRegistration {
    cRegisterFlare();
    void *MakeGameObj(int version, void *initData);   // 0x0043c470's counterpart; NOT YET WRITTEN
};

inline cRegisterFlare::cRegisterFlare()
    : cClassRegistration((char *)"cFlare")
{
}

cRegisterFlare gRegisterFlare;   // 0x0056ccf0

// cRegisterFlare::MakeGameObj(int, void*)  (OG 0x0043c600, 0x42 bytes; terminator at 0x0043c642).
//
// **THIS IS NOT THE 0x22/0x25 `new + ctor-call` FACTORY SHAPE the ten other registries use.** cFlare's own
// ctor is INLINED here: the cObject base ctor runs in this body, then the derived fields and vtable are
// stored. It is the SAME shape as the already-byte-matched cRegisterReverbInit::MakeGameObj
// (src/reverb/cReverbArea.cpp, OG 0x0043dd20, 0x3b) -- and 0x42 == 0x3b + 7, exactly the seven bytes of the
// extra `mov dword [esi+0x58],0xffffffff` this one has and that one does not.
//
// **THE eObjType TEMPORARY IS BUILT DIRECTLY IN THE OUTGOING ARGUMENT SLOT** -- `push 0` (arg3) /
// `push eax` (arg2) / `push ecx` (a bare slot RESERVATION for arg1; the pushed value is garbage) /
// `mov ecx,esp` / `push 9` / `call 0x00401410`. **THAT TELL IS THE eObjType-BYVAL FLOOR FAMILY'S, BUT THE
// FLOOR IS A PROPERTY OF CONSTRUCTORS, NOT OF FACTORIES**: the family blocks because a derived ctor would
// need a real init-list base call with every field re-homed onto a polymorphic base. Here the temp is just
// an ARGUMENT to a placement-new expression, so the construct-in-arg-slot form falls out for free.
// cObject's ctor cleans all twelve bytes on return (`ret 0xc`), which is why the epilogue is a bare
// `pop esi`.
//
// The type tag is eObjType(9) = 0x900. The handle field @+0x58 is initialised to -1 ("no active flare"),
// which is precisely the sentinel cFlare::InitialiseObject above tests for -- INDEPENDENT CONFIRMATION of
// that field's meaning from a second function. The derived vtable 0x00531054 is stored AFTER the base ctor,
// and after the +0x58 store; both orders are the OG's.
//
// `ret 8` = two arguments, and `version` is DEAD -- the same dead parameter as every other MakeGameObj.
// `add esp,4` after the allocator confirms operator new is __cdecl.
//
// **NOT CLAIMED: the calls to 0x00401410, 0x004a2e20 and the vtable address are masked relocs, so a byte
// match is not evidence for any of those targets.**
//
// De-rawed 2026-12-05: written as the dev's `new cFlare(init)` with the inline cFlare ctor (cFlare.h). The
// handle-then-vptr order is MSVC's own (mem-initializers run before the vptr store; the PS2 twin 0x35bb20
// stores the vptr first because CodeWarrior orders it the other way). cFlare vtable = 0x00531054.

void *cRegisterFlare::MakeGameObj(int version, void *initData)
{
    return new cFlare((sInitCObject *)initData);
}

// ---------------------------------------------------------------------------------------------------
// cRegisterFlareCircle -- the object-registry factory object for "cFlareCircle".
//
// **ORACLE-ATTESTED, SAME TU.** LR2.MAP lists gRegisterFlareCircle / pRegisterFlareCircle,
// __vt__20cRegisterFlareCircle and MakeGameObj__20cRegisterFlareCircleFiPv in `cFlare.cpp`, alongside
// cRegisterFlare -- so both initialisers belong in this one file.
//
// OG 0x0043c730, 0x1a bytes: `ret` at 0x0043c749, then SIX `90` before the next function at 0x0043c750.
// An incremental-link trampoline sits at 0x0043c720.
//
// **IT IS NOT ADJACENT TO cRegisterFlare's INITIALISER (0x0043c5e0) -- it is 0x150 further on, past
// what is almost certainly cRegisterFlare::MakeGameObj at 0x0043c600 (`push 0x5c` + operator new).
// It was located by SEARCHING FOR THE PUSH OF ITS NAME STRING (`68 1c 22 54 00`), which is the one
// byte sequence the initialiser is guaranteed to contain.**
//
// The pushed literal is at 0x0054221c and READS "cFlareCircle" (read from the bytes in the previous
// tick). **The match cannot confirm that: the push operand is a masked reloc.**
//
// **THE GLOBAL IS AT 0x0056ccd0, WHICH IS *BELOW* cRegisterFlare's 0x0056ccf0 -- the registry objects
// are NOT laid out in declaration order.** The three known ones sit on a 0x20 stride
// (cRegisterMiniFig 0x0056ccb0, cRegisterFlareCircle 0x0056ccd0, cRegisterFlare 0x0056ccf0) even
// though cClassRegistration is only 0x1c bytes.
extern int cRegisterFlareCircle_vt;  // 0x005310a4 -- slots NOT read

struct cRegisterFlareCircle : cClassRegistration {
    cRegisterFlareCircle();
    void *MakeGameObj(int version, void *initData);   // oracle-named; NOT YET WRITTEN
};

inline cRegisterFlareCircle::cRegisterFlareCircle()
    : cClassRegistration((char *)"cFlareCircle")
{
}

cRegisterFlareCircle gRegisterFlareCircle;   // 0x0056ccd0

// cRegisterFlareCircle::MakeGameObj(int, void*)  (OG 0x0043c750, 0x4e bytes; terminator at 0x0043c79e,
// then two `90`).
//
// The INLINED-CTOR factory shape again (cRegisterFlare's 0x42 above, cRegisterReverbInit's 0x3b in
// src/reverb), plus one extra statement: a `rep stosd` that fills the handle ARRAY with -1.
//
// **THE FILL PROVES THE ARRAY'S EXACT EXTENT, INDEPENDENTLY OF THE HEADER'S NOTE.** `lea edi,[esi+0x5c]`
// / `mov ecx,0x80` / `or eax,-1` / `rep stosd` writes 0x80 dwords = 0x200 bytes starting at +0x5c, and
// 0x5c + 0x200 == 0x25c == sizeof(cFlareCircle) EXACTLY. So the array is 0x80 int handles and it runs to
// the very end of the object. (`or eax,-1` is VC6's 3-byte way to load 0xffffffff.)
//
// **NOTE WHAT IS *NOT* WRITTEN: the count at +0x58.** cObject's ctor covers +0 .. +0x58 and the fill
// starts at +0x5c, so nothing in this body touches +0x58. That is a real observation about the OG, not a
// gap in the reconstruction.
//
// The vtable store `mov [esi],0x005310b4` is SCHEDULED BETWEEN the memset setup and the `rep stosd` --
// MSVC filling a slot in the intrinsic's expansion.
//
// **REIMPLEMENTED FLOOR, 96.7% skeleton / 96.7% register-normalized / 100.0% CONTROL FLOW, 30 vs 30
// instructions EXACT (tick 37d). The ENTIRE residual is ONE instruction's POSITION: the OG emits
// `lea edi,[esi+0x5c]` BEFORE the vtable store, we emit it after. Everything else is byte-identical.**
// STATEMENT ORDER IS A REAL LEVER AND IT PAID ONCE HERE: writing the memset first scored 93.3% (two
// instructions out of place); moving the vtable store ABOVE the memset took it to 96.7%. What did NOT
// work was a named `void *handles = (char *)obj + 0x5c;` local to pin the address computation ahead of
// the store -- **MEASURED INERT, byte-for-byte the same output**, which is the 36g rule (a named local
// does not always pin evaluation order) confirmed a second time. RESIDUAL = OBSERVATION; the remaining
// gap is where MSVC chose to sink the `lea` inside the intrinsic's expansion, and NO source construct
// has been found that moves it. NO further hypothesis.
//
// `ret 8` = two arguments, `version` DEAD. `add esp,4` after the allocator confirms operator new is
// __cdecl. Both exit tails are separate (`pop edi` / `xor eax,eax` / `pop esi` / `ret 8` at 0x0043c797).
//
// **NOT CLAIMED: the calls to 0x00401410 and 0x004a2e20 and the vtable address are masked relocs.**
extern int cFlareCircle_vt;          // 0x005310b4 -- cFlareCircle's own vtable; slots NOT read

extern "C" void *memset(void *, int, unsigned int);
#pragma intrinsic(memset)

void *cRegisterFlareCircle::MakeGameObj(int version, void *initData)
{
    cFlareCircle *obj = (cFlareCircle *)::operator new(0x25c);
    if (obj != 0) {
        new ((cObject *)obj) cObject(eObjType(9), (sInitCObject *)initData, 0);
        *(int *)obj = (int)&cFlareCircle_vt;
        memset((char *)obj + 0x5c, 0xff, 0x200);
        return obj;
    }
    return 0;
}

// UNNAMED file-scope constant initialiser  (OG 0x0043c5c0, 0xf bytes; `c3` at 0x0043c5ce, ONE `90`, then
// the CRT thunk at 0x0043c5d0 that jumps to cRegisterFlare's initialiser at 0x0043c5e0). Its OWN thunk is
// at 0x0043c5b0 (`e9 0b 00 00 00` + eleven `90`), so this TU's .init layout is thunk/initialiser PAIRS
// spaced 0x20 apart -- 0x0043c5b0/0x0043c5c0 here, 0x0043c5d0/0x0043c5e0 for the registry.
//
// **CONTIGUITY DID NOT SETTLE THE OWNER HERE (unlike 37x): this pair sits BETWEEN CDFMiniFigs.cpp's
// initialiser (0x0043c590, byte-DONE) and cFlare.cpp's (0x0043c5e0, byte-DONE), so it could have belonged
// to either .obj. WHAT SETTLED IT WAS A REFERENCE COUNT: the pi it reads, 0x00531038, has exactly TWO
// references in the whole .text -- this initialiser and 0x0043c83d, which lies inside
// cFlareCircle::InitialiseObject (0x0043c7a0, 0x123). That constant is this TU's, so this is too.**
//
// `FADD ST0,ST0` is `x + x`, NOT `2.0f * x` (14c, 29u/29y, 36s, 37x). The PC cannot fold it because pi is
// an extern const -- see BuilderCommon.cpp:841 for the same mechanism.
//
// **THE DESTINATION IS A DEAD STORE, AND THAT WAS MEASURED, NOT ASSUMED: a hex search for the address
// 0x0056cd0c across 0x00400000..0x00520000 returns EXACTLY ONE hit -- the `fstp` operand at 0x0043c5ca.
// Nothing in .text ever reads it.** The game still needs a full turn, and computes it a SECOND time
// inline at cFlareCircle::InitialiseObject (the `(g_pi531038 + g_pi531038)` above) rather than loading
// this precomputed copy. Both facts are observations; WHY the compiler kept the unread global is not
// claimed here.
//
// 0x0056cd0c is also exactly 0x1c past cRegisterFlare's object at 0x0056ccf0, i.e. the next slot in this
// TU's data -- corroboration, not attestation (36p). **NEITHER GLOBAL IS ORACLE-NAMED**; `g_twopi56cd0c`
// is our address-anchored placeholder, as ScriptedEventList.cpp and ShootingStars.cpp both do.
float g_twopi56cd0c = 0.0f;    // 0x0056cd0c (= pi + pi). WRITTEN ONCE AT STARTUP, NEVER READ.

void InitConst56cd0c()
{
    g_twopi56cd0c = g_pi531038 + g_pi531038;
}
