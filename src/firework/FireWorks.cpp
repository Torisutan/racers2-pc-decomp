// FireWorks.cpp -- cFireWorkManager, the firework-effect subsystem (LR2, PC). PS2 oracle: FireWorks.cpp.
// The manager owns 4 cFireWork instances (0x470 bytes each) as a pointer array @+0x00..+0x0c, with a
// running flag @+0x10, and drives their lifecycle by iterating and calling the matching virtual on each.
// Identified via the firework sound/name strings ("Game Data\sounds\Firework\launch01.vag" etc.) that
// cFireWork::Initialise (vtable[0] @0x474350) registers. cFireWork here is a placeholder for the vtable
// slot layout only (its own methods live elsewhere in this .obj). Backend base.

#include "Maths.h"      // Vector -- SetNextTrailParticle takes the spawn position BY VALUE (3 pushed dwords)
#include "Overlay.h"    // cBGRA -- the trail colour is built BYTE-WISE in a 4-byte local, then stored as one dword
#include "Random.h"
#include "Renderer.h"   // cRenderer (device @+0x7c) + the renderer singleton gpRenderer @0x00549dfc
#include "SoundInterface.h"   // cSoundInterface::GetSoundSystem(int) @0x004af2f0 + StopSound (slot 15) -- Shutdown
#include "Particles.h"        // cParticleManager + gParticleManager @0x0067a318; FreeParticle @0x004bd590
#include "RenderBatchVT.h"    // the shared batch-draw vtable view RenderDirectly vcalls (+0x124/+0x144/+0x148)
extern cRenderer *gpRenderer;   // *(cRenderer**)0x00549dfc

// Same unattested renderer helper cGeyserObject::Render uses (see src/geyser/Geyser.cpp): __thiscall on the
// renderer singleton, takes a Vector, returns the value consumed as DrawBatch's 4th argument. **NAME NOT
// ATTESTED** -- kept as a local address-anchored view rather than invented into the shared cRenderer spine.
// **NAME RESOLVED 2026-08-13: 0x004bdf00 is cRenderer::GetZOrder(const Vector*)**, attested by the PS2 twin
// of cWeaponCorkScrew::Render (`GetZOrder__9cRendererFPC6Vector`). The placeholder below literally contained
// its own address; the canonical declaration now lives in include/Renderer.h. Left as-is deliberately --
// renaming is byte-neutral (masked reloc) but churns byte-DONE source for no gain.
struct cRendererFireWorkView { int PrepareBatch4bdf00(const Vector *pos); };   // 0x004bdf00 = GetZOrder     // cRandomWrapper -- the trail colour draws from the SECOND SHORT stream (b1 @+0x34)

// The engine-wide value stamped into every trail particle's +0x4c slot. Read from ~35 sites across the
// image, so it is NOT owned by this TU; left address-anchored rather than given an invented name.
// **TYPE CORRECTED 2026-07-31 to float** (was `int`): cMagnaTrack::Update 0x0044cbe0 SUBTRACTS it from a
// float timer, and it reads UNINIT at load (runtime-written), i.e. a per-frame delta -- it sits one dword
// after cAtomPhysics::PhysicsDeltaTime @0x005790d0 and is very likely another of that class's statics.
// A different type is a DIFFERENT mangled symbol, so the two spellings would have been one object counted
// twice; the store below is a bit-pattern copy, which is codegen-identical either way.  [name unidentified]
extern float DAT_005790d4;

// **VIRTUAL ORDER CORRECTED 2026-08-26 (tick 38j) FROM THE PS2 TWIN.** It previously read
// Initialise / Render / Shutdown / V3 / Update, which mis-labelled three slots. The vtable at 0x00532ee4
// is [0]=0x00474350 [1]=0x00474e70 [2]=0x004758d0 [3]=0x00475900 [4]=0x00474d20, and PS2 FireWorks.cpp
// defines its methods in the address order Initialise, Shutdown, SetNextTrailParticle, Update, Render,
// RenderDirectly, GetParticles -- which lines up 1:1 with the PC addresses, anchored at five rows that
// were already independently attested. **THE RENAME IS BYTE-NEUTRAL: the old names were a consistent
// PERMUTATION, so every `(*p)->X()` call site kept its slot index, which is exactly why every one of
// these functions byte-matched while carrying the wrong name.**
struct cFireWork {
    virtual void Initialise();      // vtable[0] 0x00474350  (PS2 Initialise__9cFireWorkFv, 0xd44)
    virtual void Update();          // vtable[1] 0x00474e70  (PS2 Update__9cFireWorkFv, 0xe90)
    virtual void Render();          // vtable[2] 0x004758d0  (PS2 Render__9cFireWorkFv, 0x58)
    virtual void RenderDirectly(void *p);   // vtable[3] 0x00475900  (PS2 RenderDirectly__9cFireWorkFPv, 0xf0)
    virtual void Shutdown();        // vtable[4] 0x00474d20  (PS2 Shutdown__9cFireWorkFv, 0xdc)

    // DATA +0x04..+0x37 (03.12.2026; was char pad04[0x34]). Names [inferred] from GetParticles/Render/Initialise.
    Vector m_pos;                // +0x04  spawn position (GetParticles: pos; Initialise: origin; Render -> GetZOrder)
    char  _unk10[0x2c - 0x10];   // +0x10  not touched by any reconstructed body (TODO)
    int   m_f2c;                 // +0x2c  GetParticles: 0 [meaning TODO]
    int   m_f30;                 // +0x30  GetParticles: 0 [meaning TODO]
    int   _unk34;                // +0x34
    int   m_nextTrail;           // +0x38  ring cursor into m_trail, wraps after 0xff
    // +0x3c..+0x4f -- FIVE sound handles. This was `char pad3c[0x50-0x3c]` (0x14 bytes) until 39q; the hole
    // is EXACTLY 5 ints, and Shutdown stops all five through cSoundInterface::StopSound (slot 15) in
    // DESCENDING order 0x4c,0x48,0x44,0x40,0x3c. **THE ARRAY SPELLING AND THE NAME ARE OURS** -- five
    // separate int members would be codegen-identical, so the byte match does NOT attest that this is one
    // array. What IS attested: the extent, the element width, and that all five are StopSound arguments.
    int   m_sounds[5];           // +0x3c  (role: sound handles; name ours)
    cParticle *m_trail[256];     // +0x50 .. +0x44f  (object is 0x470)
    // +0x450 the 0x14-byte sParticleTex every trail particle receives at +0x20 (GetParticles copies it WHOLE;
    // Initialise builds it as {ember texture, 0, 1, 1, 0}). m_field450 is the ctor's view of its first dword --
    // the ctor's init-list store is what orders it before the vptr store (see cFireWork::cFireWork).
    union {
        int          m_field450;  // +0x450  ctor 0
        sParticleTex m_trailTex;  // +0x450..+0x463
    };
    int   m_texture;             // +0x464  handle passed to cRenderer::UnloadTexture(h, 1) by Shutdown (39q).
                                 //         DESCRIPTIVE ROLE ONLY -- the name is ours, not attested.
    void *m_field468;            // +0x468  the manager's IN-USE test: a free slot is the one with 0 here
    float m_field46c;            // +0x46c  the manager stamps MakeFireWork's 2nd argument here (object ends)

    cFireWork();                             // 0x00474330 (PS2 __ct__9cFireWorkFv -- ORACLE-ATTESTED)
    void SetNextTrailParticle(Vector pos);   // 0x00474db0 (PS2 SetNextTrailParticle__9cFireWorkF6Vector)

    // 0x004759a0 -- **NAME RESOLVED 2026-08-26 (tick 38j), no longer the address-anchored `Fn4759a0`.**
    // 38i left it unnamed because the call operand is a masked reloc. The PS2 address-order alignment
    // settles it independently of the codegen: this is the 7th function in the TU on both platforms, and
    // PS2's 7th is `GetParticles__9cFireWorkFRC6Vector` (0xd8; PC 0x004759a0..0x00475a50 is 0xb0). It is
    // non-virtual on both, consistent with its absence from the 5-slot vtable. STILL UNROWED.
    void GetParticles(const Vector &pos);
};

// cFireWork::Render()  (OG 0x004758d0, 0x2e bytes; effect-family vtable slot 2) -- when the trail ring holds
// anything (@+0x50), dispatch the batch through the renderer context (cRenderer+0x7c) vtable slot 0, passing the
// value the renderer derives from this firework's position (@+0x04). Identical 46-byte shape to
// cGeyserObject::Render 0x00477f20 -- SAME TEMPLATE, only the two offsets differ.
// cFireWork::RenderDirectly(void*)  (OG 0x00475900, 0xa0 = 160 bytes; PS2 RenderDirectly__9cFireWorkFPv
// 0x00349770, 0xf0; vtable slot 3) -- draw the trail ring through the shared batch template. Open the batch
// (mode 5), SCAN the 256 trail slots for the first live particle (non-null AND its +0x50 set) and bind the
// batch from ITS parameters, then draw the rest.
//
// DIFFERS FROM cEffectDustPuffs::RenderDirectly IN ONE WAY THAT IS IN THE OG, NOT AN ACCIDENT: the draw
// loop CONTINUES from where the scan stopped -- the OG never reloads the base pointer, it keeps walking
// `esi` and counts `0x100 - i` iterations -- whereas DustPuffs restarts from its ring base. Same template,
// different induction.
//
// The two float args go through NAMED FLOAT LOCALS on purpose (the float-local lever, same as DustPuffs):
// a named float routes the copy through the FPU and emits the OG's `fld`/`fstp` pair, where an inline
// `*(float *)` read would compile to an integer `mov`.
void cFireWork::RenderDirectly(void *ctx)
{
    cParticle **p = m_trail;
    ((cRenderBatchVT *)gpRenderer)->SetBatchMode(5);

    int i = 0;
    for (; i < 0x100; i++, p++) {
        if (*p != 0 && (*p)->m_live != 0) {
            float b = (*p)->m_size;
            float a = (*p)->m_f38;
            ((cRenderBatchVT *)gpRenderer)->BeginBatch((*p)->m_tex.handle, (*p)->m_mode, a, b);
            break;
        }
    }

    if (i < 0x100) {
        int n = 0x100 - i;
        do {
            if (*p != 0 && (*p)->m_live != 0)
                ((cRenderBatchVT *)gpRenderer)->DrawItem((int)*p);
            p++;
        } while (--n != 0);
    }

    ((cRenderBatchVT *)gpRenderer)->SetBatchMode(6);
}

void cFireWork::Render()
{
    if (m_trail[0] != 0) {
        // NAMED LOCAL (see Geyser.cpp): a nested call lets MSVC hoist the device/vtable load above the helper.
        int v = ((cRendererFireWorkView *)gpRenderer)->PrepareBatch4bdf00(&m_pos);
        gpRenderer->device->DrawBatch(4, 0, this, v);
    }
}

// cFireWork::Shutdown()  (OG 0x00474d20, 0x81 bytes; vtable slot 4; PS2 `Shutdown__9cFireWorkFv`, 0xdc) --
// stop this firework's five sounds, hand all 256 trail particles back to the global particle manager
// (zeroing each slot), then unload the texture. **SAME TEMPLATE AS cEffectCarSmoke::Shutdown 0x00470140**
// (src/effects/CarSmoke.cpp): identical FreeParticle/zero/advance loop body and the same trailing
// `gpRenderer->UnloadTexture(h, 1)`. Only two things differ: the count is the CONSTANT 256 (so the
// `if (n > 0)` guard CarSmoke needs is folded away and the do/while stands alone), and the five StopSound
// calls come first.
//
// EXTENT: read from the bytes, ending at the `c3` at +0x80 -- 15 bytes of 0x90 filler then follow before
// SetNextTrailParticle at 0x00474db0. No trailing jump table. NOT gap-derived.
//
// `snd` IS A REAL LOCAL, not a repeated getter call: the sound system stays in ESI across all five calls.
// The five member loads are DESCENDING (0x4c,0x48,0x44,0x40,0x3c), which is source order -- VC6 /O2 does
// not unroll, so these are five statements, not a reverse loop.
void cFireWork::Shutdown()
{
    cParticle **p = m_trail;
    cSoundInterface *snd = cSoundInterface::GetSoundSystem(1);
    snd->StopSound(m_sounds[4]);
    snd->StopSound(m_sounds[3]);
    snd->StopSound(m_sounds[2]);
    snd->StopSound(m_sounds[1]);
    snd->StopSound(m_sounds[0]);

    int n = 256;
    do {
        gParticleManager.FreeParticle(*p);
        *p = 0;
        p++;
    } while (--n);

    gpRenderer->UnloadTexture(m_texture, 1);
}
// The 20-byte block at cFireWork+0x450 (m_trailTex) is an sParticleTex, copied WHOLE into each trail particle
// (VC6 emits `rep movsd` ecx=5 for the 20-byte struct assignment).

// cFireWork::GetParticles(const Vector &)  (OG 0x004759a0, 0xa4 bytes; PS2 `GetParticles__9cFireWorkFRC6Vector`
// 0x349860, 0xd8) -- arm this firework at `pos` and claim its 256 trail particles, but ONLY if the ring is
// empty (`m_trail[0] == 0`); a firework that already holds particles is left alone.
// **SAME TEMPLATE AS cGeyserObject::GetParticles 0x00477e70** (src/geyser/Geyser.cpp, 0xa8 bytes) -- the same
// family that already supplied cFireWork::Render's template. Identical GetParticle loop, identical
// +0x4c..+0x5c zero block, identical +0x48 mode / +0x34 size stores. FOUR differences: the whole loop is
// wrapped in the empty-ring guard; there is NO `Fatal` on pool exhaustion (a null particle is stored and its
// init simply skipped, and the loop continues); the per-particle payload is a 20-byte `rep movsd` from
// this+0x450 rather than a single tint dword; and the constants are 256 / mode 4 / size 1.0f (Geyser: 128 /
// mode 2 / size 5.0f).
//
// EXTENT: read from the bytes -- `c2 04 00` at +0xa1, then 12 bytes of 0x90 filler before
// cFireWorkManager::cFireWorkManager at 0x00475a50. No trailing jump table.
//
// SHAPE: `*slot = p` is emitted BEFORE the null test, so the store is unconditional and only the init is
// guarded. `slot++` / `n--` sit OUTSIDE the guard. Both loop variables are stack-homed (esp+0x18, esp+0x10)
// because ebx is pinned to the zero constant and esi/edi are consumed by the block copy.
void cFireWork::GetParticles(const Vector &pos)
{
    m_field468 = 0;
    m_pos = pos;
    m_f2c = 0;
    m_nextTrail = 0;
    m_f30 = 0;

    if (m_trail[0] == 0) {
        cParticle **slot = m_trail;
        int n = 0x100;
        do {
            cParticle *p = gParticleManager.GetParticle();
            *slot = p;
            if (p != 0) {
                p->m_f4c = 0.0f;
                p->m_live = 0;
                p->m_f54 = 0.0f;
                p->m_user58 = 0.0f;
                p->_unk5c = 0;
                p->m_mode = TRANSPARENCY_ADDITIVE;
                p->m_size = 1.0f;
                p->m_tex = m_trailTex;
            }
            slot++;
            n--;
        } while (n != 0);
    }
}

extern "C" void free_004a41b0(void *p);
extern "C" void *malloc_004a4190(unsigned int n);
// FUN_00474330 -- cFireWork placement ctor (__thiscall: raw mem in ecx, returns the cFireWork*).
// Kept as a view because cFireWorkManager::cFireWorkManager (byte-DONE) calls it through this cast; the
// call target is a MASKED RELOC, so re-spelling that call site as a placement-new would be byte-neutral
// churn on a matched function. The real ctor is now written out below.
struct cFireWorkStorage { cFireWork *Construct(); };

// cFireWork::cFireWork()  (OG 0x00474330, 0x13 bytes; PS2 `__ct__9cFireWorkFv`, FireWorks.cpp).
//   mov eax,ecx / mov dword [eax+0x450],0 / mov dword [eax],0x00532ee4 / ret     (2+10+6+1 == 0x13)
// NAME IS ORACLE-ATTESTED, and the ADDRESS is pinned by two independent facts rather than by position
// alone: (1) containment -- the nearest rowed rows either side, 0x00474300 and 0x00474db0, are both this
// file; (2) the stored vtable 0x00532ee4 is cFireWork's own, proved by reading .rdata there -- its slot 0
// is 0x00474350, which this TU already attributes to cFireWork::Initialise, and the four dwords in front
// of it are cRegisterFireWork's 4-slot registry vtable (slot 1 == MakeGameObj 0x00474300, the banked one).
// No base-class ctor call and no other stores, so this is the most-derived class's own ctor.
// **THE INITIALISER LIST IS LOAD-BEARING, AND IT IS THE OPPOSITE OF WHAT 38g NEEDED.** In the OG the
// member store comes BEFORE the vptr store. Measured in a scratch TU this tick, on all five backends:
// an init list `: m_field450(0)` emits the member store FIRST, then the vptr; a ctor BODY assignment
// `{ m_field450 = 0; }` emits the vptr first and mismatches (75% skeleton, one transposed instruction).
// So the pair of levers is: init list vs body decides MEMBER-vs-VPTR order, while (38g) a body decides
// the order AMONG several member stores. Do not "tidy" this into an assignment.
cFireWork::cFireWork()
    : m_field450(0)
{
}

struct cFireWorkManager {
    cFireWork *m_fireworks[4];   // +0x00..+0x0c
    int        m_running;        // +0x10

    cFireWorkManager();          // FUN_00475a50
    ~cFireWorkManager();         // FUN_00475a90
    void Initialise();           // 0x00475ab0
    // **THE NEXT THREE WERE ROTATED UNTIL 38j** -- 0x00475ad0 was called Update, 0x00475afd Render and
    // 0x00475b20 Shutdown. PS2 address order (Mgr::Initialise, Mgr::Shutdown, Mgr::Update, Mgr::Render)
    // and the vtable now agree 4/4: each of these dispatches to the SAME-NAMED cFireWork virtual.
    void Shutdown();             // 0x00475ad0 -> cFireWork::Shutdown, vtable[4] (`ff 50 10`)
    int  Update();               // 0x00475afd -> cFireWork::Update,   vtable[1] (`ff 50 04`)
    void Render();               // 0x00475b20 -> cFireWork::Render,   vtable[2] (`ff 50 08`)
    void SwitchFireWorks(int enable);   // FUN_00475b80
    void MakeFireWork(const Vector &pos, float scale);   // 0x00475b40 (PS2 MakeFireWork__16cFireWorkManagerFRC6Vectorf)
};

// FUN_00475a50 -- construct the 4 fireworks (0x470 bytes each).
cFireWorkManager::cFireWorkManager()
{
    cFireWork **p = m_fireworks;
    int i = 4;
    do {
        void *mem = malloc_004a4190(0x470);
        *p = mem ? ((cFireWorkStorage *)mem)->Construct() : 0;
        p++;
        i--;
    } while (i != 0);
}

// FUN_00475a90 -- free the 4 fireworks (back to front).
cFireWorkManager::~cFireWorkManager()
{
    cFireWork **p = &m_fireworks[3];
    int i = 4;
    do {
        free_004a41b0(*p);
        p--;
        i--;
    } while (i != 0);
}

// FUN_00475ab0 -- clear the running flag, then Initialise() each firework.
// NEAR-FLOOR (85.7%): the extra m_running=0 store makes MSVC push the loop's callee-saved reg in the
// prologue while the OG defers it (2-instruction scheduling; the storeless siblings byte-match).
void cFireWorkManager::Initialise()
{
    cFireWork **p = m_fireworks;
    ((int *)p)[4] = 0;          // m_running @ this+0x10, stored via the walk pointer (esi) so MSVC reuses one reg
    int i = 4;
    do {
        (*p)->Initialise();
        p++;
        i--;
    } while (i != 0);
}

// 0x00475ad0 -- Shutdown() each firework.  (RENAMED FROM Update IN 38j; slot index unchanged, so the
// emitted bytes are unchanged.)
void cFireWorkManager::Shutdown()
{
    cFireWork **p = m_fireworks;
    int i = 4;
    do {
        (*p)->Shutdown();
        p++;
        i--;
    } while (i != 0);
}

// 0x00475af0, 0x2b -- if running, Update() each firework; returns 1 either way.
// (RENAMED FROM Render IN 38j; ENTRY AND GUARD CORRECTED t552.)
//
// ⚠ THE EARLY-OUT GUARD WAS MISSING FROM THIS BODY UNTIL t552, AND THE LEDGER ROW HID IT. The row
// carried pc_addr 0x00475afd, which is 0xd bytes INSIDE this function -- it is the jump TARGET of the
// guard, a real instruction boundary, so the OG slice disassembled cleanly and the golden matched the
// loop half perfectly. A correct-looking byte gate over a body that starts mid-function.
// The OG opens: 8b 41 10 MOV EAX,[ECX+0x10] / 85 c0 TEST / 75 06 JNZ 0x00475afd / b8 01 00 00 00
// MOV EAX,1 / c3 RET -- i.e. bail out returning 1 without touching any firework.
// THE SIBLING PROVED IT INDEPENDENTLY: cFireWorkManager::Render at 0x00475b20 is the structurally
// parallel function, its row spans 0x20 covering guard AND loop, and its source below ALREADY had the
// m_running test. Two parallel methods, one with the guard and one without, was the tell.
int cFireWorkManager::Update()
{
    if (m_running == 0)
        return 1;
    cFireWork **p = m_fireworks;
    int i = 4;
    do {
        (*p)->Update();
        p++;
        i--;
    } while (i != 0);
    return 1;
}

// 0x00475b20 -- if running, Render() each firework.  (RENAMED FROM Shutdown IN 38j.)
void cFireWorkManager::Render()
{
    if (m_running != 0) {
        cFireWork **p = m_fireworks;
        int i = 4;
        do {
            (*p)->Render();
            p++;
            i--;
        } while (i != 0);
    }
}

// cFireWork::SetNextTrailParticle(Vector)  (OG 0x00474db0, 0xba; PS2 SetNextTrailParticle__9cFireWorkF6Vector
// @0x348750) -- claim the next particle in the 256-entry trail ring and (re)arm it at `pos`.
//
// The ring cursor is read-then-bumped, and only wrapped AFTER the RNG draw, so the wrap test sees the
// already-incremented value. The particle pointer is fetched with the OLD cursor and may legitimately be
// null (the ring is sparsely populated), which is why every field write sits behind the null test.
//
// The colour is a 4-byte cBGRA built FIELD BY FIELD in a stack local (hence the `push ecx` that opens the
// function) and then copied into the particle as one dword: blue 0x34, green a fresh 7-bit random value,
// red 0xfc, alpha 0xff.
//
// Two constants here are load-bearing, and both were found by matching rather than guessed:
//   * the wrap test is `>= 256`, NOT `> 255`. Spelling it `> 255` makes MSVC hoist 255 into a register and
//     share it with the alpha byte (`mov eax,255` / `cmp ebx,eax` / `mov [..],al`), which costs a
//     callee-saved push and derails the whole tail. With 256 the compare is a plain immediate and alpha
//     stays an immediate too.
//   * the green mask runs on the FULL dword (`and ecx,127`), so it is kept in an unsigned int; masking the
//     byte-typed field directly narrows it to `and cl,127`.
void cFireWork::SetNextTrailParticle(Vector pos)
{
    cParticle *p = m_trail[m_nextTrail];
    m_nextTrail = m_nextTrail + 1;

    // Second SHORT stream (cRandomWrapper::b1 @+0x34) indexed as unsigned int[]: [0]=mult [1]=inc [2]=state.
    // b1 (the 2nd SHORT stream, @+0x34) indexed as unsigned int[]: [0]=mult [1]=inc [2]=state. MSVC derives
    // the OG's "read state through the unbiased wrapper pointer, then bias the base by 52" shape by itself.
    // The increment is written as the LEFT operand so it is evaluated (and loaded into a register) BEFORE the
    // multiply, which is what the OG does; as the right operand MSVC folds it into the add instead.
    unsigned int *c = (unsigned int *)&cRandomWrapper::GetRandomWrapper()->b1;
    unsigned int s = c[1] + c[2] * c[0];
    c[2] = s;
    s = s & 0x7f;                               // masked IN PLACE, so the AND stays 32-bit

    if (m_nextTrail >= 0x100)
        m_nextTrail = 0;

    cBGRA col;
    col.b = 0x34;
    col.g = (unsigned char)s;
    col.r = 0xfc;
    col.a = 0xff;

    if (p != 0) {
        *(cBGRA *)&p->m_tint = col;
        p->m_user58 = 0.0f;
        p->m_f4c = DAT_005790d4;
        p->m_pos = pos;
        // The OG zeroes the incoming `pos` slots and reads them straight back, so the source REUSES the
        // by-value parameter as the zero velocity rather than declaring a second Vector.
        pos = Vector(0.0f, 0.0f, 0.0f);
        p->m_vel = pos;
        p->m_live = 1;
        p->m_f54 = 0.15f;
    }
}

// cFireWorkManager::MakeFireWork(const Vector &, float)  (OG 0x00475b40, 0x38 bytes; PS2
// `MakeFireWork__16cFireWorkManagerFRC6Vectorf`, FireWorks.cpp -- NAME AND SIGNATURE BOTH ORACLE-ATTESTED,
// including that the first parameter is a const REFERENCE, which the codegen alone could not tell us).
// Hand the first NOT-ACTIVE firework (+0x468 == 0, the same slot SwitchFireWorks writes) the scale at
// +0x46c and fire it at `pos`; if all four are active, do nothing.
//
// **SIZE: the terminator at 0x00475b59 is NOT the end.** `ret 8` there is the loop's fall-through exit and
// the `jz` at 0x00475b4d jumps PAST it, to 0x00475b5c. The real last terminator is the second `ret 8` at
// 0x00475b75, so the function is 0x00475b40..0x00475b77 == 0x38, followed by EIGHT `90` up to the rowed
// 0x00475b80. Stopping at the first `ret` would have sliced 0x1a and mis-scored the whole thing -- 37w's
// null-tail trap, in a plain non-factory function this time.
//
// The loop counts UP with the test at the BOTTOM (`cmp eax,4` / `jl`), unlike this TU's other four loops
// which count a register DOWN to zero -- so it is written as a `do/while (++i < 4)`, not as their idiom.
//
// **NEAR-FLOOR, NOT A BYTE MATCH -- 95.2% skeleton / 100.0% control flow on the `pack` backend, 20 of 21
// instructions identical, the single residual being that VC6 emits `xor eax,eax` BEFORE `push esi` while
// the OG defers the counter init until after the push. Same 2-instruction prologue-scheduling class as
// cFireWorkManager::Initialise above (85.7%).** The 100% control-flow score plus 20/21 says the STRUCTURE,
// every offset and every constant are right; only the schedule is not.
//
// TWO SOURCE SHAPES WERE MEASURED AND REJECTED, so do not "simplify" this back into either:
//   - `while ((*p)->m_field468 != 0) { i++; p++; if (i >= 4) return; }` with the tail after the loop:
//     71.4% / 44.4% on BOTH base and pack -- VC6 rotates it and duplicates the loop head.
//   - declaring `int i` BEFORE `p`: 41.9% on pack, 14.6% on base -- the declaration order flips the whole
//     allocation (VC6 copies `this` into eax and counts in edx, where the OG counts in eax and walks ecx).
// The `base` backend rotates even the shape kept below (71.4% / 44.4%), which is what identifies this as a
// loop-rotation floor rather than a wrong reconstruction.
void cFireWorkManager::MakeFireWork(const Vector &pos, float scale)
{
    cFireWork **p = m_fireworks;
    int i = 0;
    do {
        if ((*p)->m_field468 == 0) {
            (*p)->m_field46c = scale;
            (*p)->GetParticles(pos);
            return;
        }
        i++;
        p++;
    } while (i < 4);
}

// FUN_00475b80 -- record the enable flag (+0x10) then set each firework's +0x468 "active" flag to
// bool(enable).
void cFireWorkManager::SwitchFireWorks(int enable)
{
    cFireWork **p = m_fireworks;                        // p walks this (ecx); m_running @ p+0x10
    *(int *)((char *)p + 0x10) = enable;                // m_running = enable via the walk pointer
    unsigned int active = (unsigned int)(enable != 0);  // xor edx,edx; test; setne dl
    int i = 4;
    do {
        cFireWork *fw = *p;
        p++;
        i--;
        *(unsigned int *)((char *)fw + 0x468) = active;
    } while (i != 0);
}

// RegisterFireWork's file-scope dynamic initializer  (OG 0x004742e0, 0x1a bytes; `ret` at 0x004742f9,
// then SIX `90` before the factory at 0x00474300 -- the +0x20 spacing, CONFIRMED FROM THE BYTES.)
//
// ORACLE: LR2.MAP 3052 places `RegisterFireWork` in `FireWorks.cpp`, this TU; 3054 names
// __vt__17cRegisterFireWork and 3055 MakeGameObj__17cRegisterFireWorkFiPv there too.
// **The object has NO `g` prefix** -- the second registry naming family (37r/37s); the object below
// carries the oracle's spelling exactly.
//
// **THE OWNING .obj WAS RESOLVED BY ADDRESS BEFORE WRITING (37r's rule).** The nearest preceding rowed
// address is 0x00474280 (src/explosion/ExplosionManager.cpp -- this comment said Explosion.cpp, which
// was wrong about the FILE as well as stale after t1252's rename; checked against the row, t1252),
// whose pc_size 0x21 ends it at 0x004742a1 -- clear
// of this initialiser. This TU's own rowed cluster is 0x00474db0..0x00475b80, and the file header above
// already attributes cFireWork::Initialise @0x00474350 to this same .obj, which sits between the
// initialiser and that cluster. Oracle TU and address cluster agree.
//
// The sixteenth instance of the 0x1a registration idiom and the FIFTEENTH in the absolute-addressing
// encoding: `b9 <imm32>` receiver (5B) + `c7 05 <abs32> <imm32>` store (10B). 5+5+5+10+1 == 0x1a.
// The call displacement is forward (0x004742ef + 0x48f11 == 0x004bd200); direction carries no meaning.
//
// The pushed literal at 0x005475d4 was READ FROM THE BYTES and decodes to "cFireWork" (9 chars, distinct
// from the cFireWorkManager the TU also defines -- RECORDED, NOT INTERPRETED).
// **The match cannot confirm that string, nor WHICH FUNCTION this is: four of the five instructions are
// masked relocs (37m). Identity rests on the string search, the oracle TU, the decoded operands and the
// COFF relocation table.**
//
// The runtime object address 0x00572180 is taken from `mov ecx,<imm32>`. The stored vtable 0x00532ed4 is
// the REGISTRY's own; NO SLOTS WERE READ.
//
// **THE FACTORY AT +0x20 (0x00474300, UNROWED) AGAIN DOES NOT OPEN WITH `push <sizeof>`:**
// `8b 44 24 08` mov eax,[esp+8] / `8b 15 9c 44 55 00` mov edx,[0x0055449c] / `8b 48 40` mov ecx,[eax+0x40]
// / `83 c0 34` add eax,0x34 -- it unpacks initData (and reads a global) before any allocation. **THIS IS
// THE SECOND CASE OF THE SHAPE 37s FIRST SAW AT 0x00477520, so it is a recurring form, not a one-off.
// TERMINATOR NOT READ; STILL NOT CLASSIFIED, AND NO SIZE IS CLAIMED FOR cFireWork.**
#include "ClassRegistration.h"   // cClassRegistration base + its ctor 0x004bd200 (declared-only)

extern int cRegisterFireWork_vt;      // 0x00532ed4 -- slots NOT read

struct cRegisterFireWorkReg : cClassRegistration {
    cRegisterFireWorkReg();
    void *MakeGameObj(int version, void *initData);   // vtable slot 1 [declared-only; body not yet reconstructed]
};

inline cRegisterFireWorkReg::cRegisterFireWorkReg()
    : cClassRegistration((char *)"cFireWork")
{
}

cRegisterFireWorkReg RegisterFireWork;    // 0x00572180

// cRegisterFireWork::MakeGameObj(int, void *)  (OG 0x00474300, 0x25 bytes; terminator `c2 08 00` ret 8 at
// 0x00474322, then ELEVEN `90` of padding -- SIZE READ FROM THE BYTES, 0x00474300..0x00474325.)
// ORACLE: LR2.MAP 3055 MakeGameObj__17cRegisterFireWorkFiPv, FireWorks.cpp.
//
// **THIS CLOSES THE SHAPE 37s AND 37t FLAGGED AS UNCLASSIFIED.** Both this and the Geyser factory open with
// NO `push <sizeof>`, and the reason is now read from the bytes rather than guessed: **THIS MakeGameObj DOES
// NOT ALLOCATE AT ALL.** It forwards into the already-existing manager and returns a non-null token:
//   mov eax,[esp+8] / mov edx,[0x0055449c] / mov ecx,[eax+0x40] / add eax,0x34 / push ecx
//   / mov ecx,[edx+0x80] / push eax / call 0x00475b40 / mov eax,1 / ret 8
// `ret 8` confirms the two declared args and `mov eax,1` is the whole return value -- the caller only needs
// non-null. `version` is therefore a DEAD PARAMETER (35b, 36n): declared, never read, and `ret 8` needs it.
//
// **CORRECTED 2026-08-26 (38i/38j): THE CALLEE 0x00475b40 DOES HAVE AN ORACLE NAME --
// `MakeFireWork__16cFireWorkManagerFRC6Vectorf`.** The reasoning below was right about the evidence and
// wrong about the conclusion: LR2.MAP's FireWorks.cpp **.text** list runs ctor / dtor / Initialise /
// Shutdown / Update / Render / SwitchFireWorks / MakeGameObj with no two-argument manager method, and
// PS2's MakeGameObj is 0x68 against this 0x25 -- because **the PS2 build INLINED MakeFireWork, which is
// exactly why it has no .text row**. An absent .text row is not an absent symbol: MakeFireWork sits in the
// oracle's ADDRESS-LESS symbol class. `Fn475b40` in the view struct below is still our placeholder
// spelling, kept only because renaming it is pure churn (the call operand is a masked reloc).
// The address is clean either way: cFireWorkManager::Render (0x00475b20, renamed from Shutdown in 38j)
// is 0x20 long and ends exactly at 0x00475b40, so the call target is a real neighbour and not inside a
// rowed range (37c's check).
//
// 0x0055449c is `g_effectsManager`, class cEffectsManager attested in Effects Manager.cpp and already
// declared in src/mech/StomperMech.cpp and src/weapons/WeaponBloodhound.cpp. **THE +0x80 SLOT HOLDING THE
// FIREWORK MANAGER IS AN INFERENCE from this one call site -- the field is not otherwise attested.**
// Push order gives the argument order: `push ecx` then `push eax`, so arg1 is initData+0x34 and arg2 is
// the dword already loaded from initData+0x40 (36o).
//
// `cRegisterFireWork` is spelled out here as its own .cpp-local type so the method carries the ORACLE'S
// class name in its mangling; the registry OBJECT above needs the `: cClassRegistration` base and keeps the
// separate `cRegisterFireWorkReg` spelling. Two local types, one per job -- neither is in a header.
struct cFireWorkMgrView {
    void Fn475b40(void *initBlock, int handle);   // 0x00475b40 [OUR PLACEHOLDER; declared-only]
};

#include "EffectsManager.h"   // g_effectsManager @0x0055449c (cEffectsManager*)
#include "EffectsManager.h"   // cEffectsManager::firework @+0x80 (the Geyser.cpp spelling: cast the global, read the member)
#include "InitCObject.h"      // sInitCObject (0x34-byte spawn descriptor head)
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)

// The firework spawn descriptor [type name inferred: the PS2 MakeGameObj inlines MakeFireWork and the oracle
// names no sInit type for it]. The factory reads exactly two fields past the sInitCObject head.
struct sInitFireWork : sInitCObject {
    Vector pos;     // +0x34  launch position (MakeFireWork arg 1, by reference)
    float  scale;   // +0x40  MakeFireWork arg 2 (stamped into cFireWork::m_field46c)
};

struct cRegisterFireWork {
    void *MakeGameObj(int version, void *initData);   // 0x00474300
};

void *cRegisterFireWork::MakeGameObj(int version, void *initData)
{
    cFireWorkManager *mgr = (cFireWorkManager *)((cEffectsManager *)gTheGameManager.m_effectsMgr)->firework;
    sInitFireWork *init = (sInitFireWork *)initData;
    mgr->MakeFireWork(init->pos, init->scale);
    return (void *)1;
}

// ================================================================================================
// cFireWork::Initialise()  (OG 0x00474350, 0x92d = 2349 bytes, 560 instructions; vtable SLOT 0 of the
// 5-slot table at 0x00532ee4, so it has ZERO direct `e8` call sites -- it is only ever reached through
// cFireWorkManager. PS2 oracle: `Initialise__9cFireWorkFv`, FireWorks.cpp).
//
// WHAT IT DOES: registers this firework's five sounds with the sound system (one launch, one squeal and
// three explosions/crackle), primes each returned effect at full volume / unit pitch / flag 0x80 /
// direction (1,0,0), loads the ember texture, and initialises the per-particle payload block at +0x450,
// the position Vector at +0x04 and the 256-slot trail ring.
//
// EXTENT IS READ FROM THE BYTES, NOT GUESSED: `sub esp,0B0h` opens it; the sole terminator is a bare
// `c3` at 0x00474c7c, and the 16-aligned `c3` at 0x00474c80 is the FIRST of the ten bare-ret atexit
// thunks this function's statics register, NOT part of this body. A loose pad scan over-sizes to 0x9d0.
// ZERO stack arguments (no `ret N`), no jump table, no FPU and no SSE anywhere in 560 instructions --
// every float here is a literal `mov dword ptr [...], imm32`. ff15/ff25/ff24 are all zero: the only
// indirect calls are 13 `ff 50` + 17 `ff 52` vtable calls (the `ff 6a` at 0x00474bc9 is a false positive
// straddling a `6a ff` push).
//
// TEN ONE-TIME STATIC, FIVE GUARD BITS EACH, PACKED INTO TWO BYTES. MSVC's one-time-init guard bits run
// in DECLARATION ORDER eight to a byte, so bits .01 .02 .04 .08 .10 .20 .40 .80 land in 0x00571ee1 and
// the ninth and tenth spill into the byte BELOW it, 0x00571ee0, as .01 and .02. Declaration order is
// therefore pinned by the object code: the five path statics first, then the five sound descriptors. Each
// of the ten also registers a bare-ret destructor thunk (0x00474c80..0x00474d10) through 0x00519f5e,
// which is what forces a non-trivial destructor on every one of these types (see the note on
// sInitSoundEffect below). The two guard BYTES are NOT part of the descriptor dword range
// 0x00572130..0x00572684 -- they are separate one-byte objects at 0x00571ee0/0x00571ee1.
//
// THE GUARD TEST ITSELF ALTERNATES SHAPE between the ten blocks (`mov al,[g] / test al,N` for .01 .02
// .10 .20 .80 versus `mov cl,[g] / mov al,N / test al,cl / or cl,al / mov [g],cl` for .04 .08 .40 .01
// .02). Both spellings compute the same thing; which one appears is residual register allocation, not a
// source fact.
//
// TWO STACK TEMPORARIES PER DESCRIPTOR BLOCK, AND THEIR SLOTS ALTERNATE. The "NON C OBJECT"
// String24 temporary takes slot [esp+0x60] in blocks 1/3/5 and [esp+0x48] in 2/4; the "Empty" temporary
// takes the other one. That alternation is the allocator's, not the source's.
//
// **THE "Empty" CONSTRUCTOR CALL IS SUNK BELOW ALL TWENTY FIELD STORES.** The `push 0x53ea54` and the
// `lea ecx,[esp+N]` that set it up appear immediately after the +0xd8/+0xdc stores, but the
// `call 0x004a2130` that actually runs the ctor is the LAST instruction of the block, after all 20
// scalar stores, because those stores consume ECX and EAX. So `m_group = String24("Empty")` has to be
// the LAST statement of the ctor body -- moving it up front would float the call with it.
//
// THE FIELD STORES ARE 14 REGISTER STORES AND 6 IMMEDIATE STORES, AND THAT IS WHY +0xd4 IS AN INT.
// VC6 keeps ECX=1 and EAX=0 live across the whole run: +0xd8/+0xdc come from ECX, +0xd4 and the eleven
// +0xec..+0x114 zeroes come from EAX, and only +0xc8/+0xcc/+0xd0 (1.0f), +0xe0 (5), +0xe4 (30.0f) and
// +0xe8 (150.0f) are 10-byte `c7 05` immediate stores. A `float m_d4 = 0.0f` would emit a 10-byte
// immediate store where the OG spends 5 bytes, so m_d4 is declared `int` HERE. (src/legobergracer/
// LegoBergRacer.cpp keeps its own local copy of this type with m_d4 as float on measured grounds that
// are specific to that TU -- the two spellings are per-TU views of one OG type, and only this one is
// adjudicated by this function's bytes.)
//
// THE TAIL IS THREE AGGREGATE WRITES, AND ITS STORE/RELOAD PAIRS ARE NAMED FLOAT LOCALS. The 20-byte
// block at +0x450 is `{texture, 0.0f, 1.0f, 1.0f, 0.0f}` (measured from the linked bytes), staged in
// five consecutive slots [esp+0x30..0x40] and copied with `rep movsd` ecx=5; the four floats reach it
// through four named locals (two pairs, at [esp+0x28]/[esp+0x2c] and [esp+0x10]/[esp+0x14]) whose
// stores the OG then reads back. The +0x04 Vector is a THREE-float local written 0.0f x3 at
// [esp+0x10/0x14/0x18] and copied with three plain `mov`s (not rep movsd -- VC6 only uses the string
// op for the 20-byte aggregate), and the three stores are INTERLEAVED with the rep movsd and its setup.
// `xor eax,eax` feeds BOTH the `rep stosd` that clears the 256-slot ring AND the final +0x468 store,
// so the +0x468 write must come after the memset in source.

#include "FileName.h"   // String24 (+0x00/+0x18/+0xb0 of the descriptor) and sFileName (+0x30)

extern "C" void *memset(void *, int, unsigned int);
#pragma intrinsic(memset)

// sInitSoundEffect -- the sound-effect INIT DESCRIPTOR, 0x118 bytes. TYPE NAME ATTESTED BY THE ORACLE:
// LR2.MAP carries `cPS2SoundInterface::SfxAddSound(sInitSoundEffect*,void*,unsigned int)` (Sound
// Engine.cpp), whose signature matches this TU's +0x34 call site argument-for-argument. Every OFFSET
// below is a measured store in this function's own ten static-init blocks; the oracle names no members,
// so every ROLE marked [inferred] is a reading of the code, not an attested name.
//
// TU-LOCAL ON PURPOSE -- COORDINATOR RULING 2026-10-20: this is the SECOND TU to need the type (the
// first is src/legobergracer/LegoBergRacer.cpp). The definition stays in the owning .cpp's and the
// consumer gets a LOCAL copy; it is NOT promoted into include/. The two copies are free to disagree on
// the things a byte match cannot see (member names, m_d4's spelled type) and are obliged to agree on
// layout -- both are 0x118, asserted below by the same compile-time check LegoBergRacer uses.
//
// THE MEMBER ORDER IS ATTESTED BY THE CONSTRUCTION ORDER, not guessed: three memberwise copies in
// declaration order (24-byte rep movsd into +0x00, 24-byte rep movsd into +0x18, 128-byte rep movsd
// into +0x30), then a String24 DEFAULT-CTOR CALL on +0xb0, then the scalar stores. A member that is
// default-constructed after the init-list members is one that is DECLARED AFTER THEM AND ABSENT FROM
// THE INIT LIST -- which is exactly m_group here.
struct sInitSoundEffect {
    String24  m_objName;   // +0x000 "NON C OBJECT" -- no owning object for a firework sound [inferred]
    String24  m_name;      // +0x018 the lookup key; SfxGetSound is handed the SAME String24 local
    sFileName m_file;      // +0x030 the .vag path, copied whole from one of the five path statics
    String24  m_group;     // +0x0b0 default-constructed, then assigned "Empty" [inferred: sound bank]
    float     m_c8;        // +0x0c8 1.0f   [inferred: volume]
    float     m_cc;        // +0x0cc 1.0f   [inferred: volume rate/second]
    float     m_d0;        // +0x0d0 1.0f   [inferred: pitch]
    int       m_d4;        // +0x0d4 0 -- INT, not 0.0f: see the header note on the 14/6 store split.
    int       m_d8;        // +0x0d8 1      (stored FIRST, from the shared ECX=1)
    int       m_dc;        // +0x0dc 1
    int       m_e0;        // +0x0e0 5      [inferred: priority -- cf. cPS2SoundEffect::SetPriority]
    float     m_e4;        // +0x0e4 30.0f  [inferred: min distance -- cf. SetObjectDistances]
    float     m_e8;        // +0x0e8 150.0f [inferred: max distance]
    int       m_ec[11];    // +0x0ec..+0x114 eleven separate zero stores, no memset

    // Inlined by /O2 -- the OG has no out-of-line ctor for this type. The FIRST parameter is a
    // `const char *` for the same reason the other two are not: the +0x00 copy reads from the EAX the
    // String24 ctor returns, i.e. a REAL TEMPORARY was materialised at the call site from the literal,
    // so the parameter is `const String24 &` and the literal converts. Parameters 2 and 3 bind to
    // existing objects (the name local and the path static), which is why their copies read straight
    // from those addresses and no temporary is built for either.
    sInitSoundEffect(const String24 &obj, const String24 &name, const sFileName &file)
        : m_objName(obj), m_name(name), m_file(file)
    {
        m_d8 = 1;
        m_dc = 1;
        m_c8 = 1.0f;
        m_cc = 1.0f;
        m_d0 = 1.0f;
        m_d4 = 0;
        m_e0 = 5;
        m_e4 = 30.0f;
        m_e8 = 150.0f;
        m_ec[0] = 0;   m_ec[1] = 0;   m_ec[2] = 0;   m_ec[3] = 0;   m_ec[4] = 0;
        m_ec[5] = 0;   m_ec[6] = 0;   m_ec[7] = 0;   m_ec[8] = 0;   m_ec[9] = 0;
        m_ec[10] = 0;
        // LAST, on purpose -- see "THE Empty CONSTRUCTOR CALL IS SUNK" above.
        m_group = String24("Empty");
    }

    // Declared ONLY to trigger the atexit registration for the ten statics below (`push <thunk>` /
    // `call 0x00519f5e`, the ten bare-ret thunks 0x00474c80..0x00474d10). String24 and sFileName have
    // non-trivial-looking ctors but no destructors, so without this MSVC emits no registration at all
    // and the guard-bit shape changes. Codegen-attested fact, not decoration.
    ~sInitSoundEffect() {}
};
typedef char _chk_sInitSoundEffect[(sizeof(sInitSoundEffect) == 0x118) ? 1 : -1];

// Wrapper so MSVC emits a guard bit + atexit registration for each of the five .vag path statics (the
// same trick sExplStaticFileName uses in src/explosion/ExplosionManager.cpp). The mem-initializer is
// what makes sFileName's ctor run IN PLACE at the static's own address -- `mov ecx,offset X` /
// `push <literal>` / `call 0x004a2320` -- instead of constructing a temporary and copying.
struct sFireWorkStaticFileName {
    sFileName d;
    sFireWorkStaticFileName(const char *s) : d(s) {}
    ~sFireWorkStaticFileName() {}
};

// The cSoundEffect that SfxGetSound returns (PS2 cPS2SoundEffect, Sound Engine.cpp). PER-TU VTABLE VIEW.
// LR2.MAP lists cPS2SoundEffect's methods in vtable order -- SetPriority, SetFlags, SetOffTimes,
// SetOnTimes, SetFadeTimes, SetVol, SetPitch, SetPosition, SetVelocity, SetDirection,
// SetObjectDistances, GetSoundIndex, StartSound, StopSound, AllowReverb -- and the PS2 displacement is
// the PC displacement PLUS 8 throughout. The four slots this function calls are named by ARITY match:
//   PC +0x08  SetFlags(unsigned int)         <- push 80h            (one dword)
//   PC +0x18  SetVol(float,float)            <- push 3f800000h x2   (two dwords)
//   PC +0x1c  SetPitch(float)                <- push 3f800000h      (one dword)
//   PC +0x28  SetDirection(float,float,float) <- push 0/0/3f800000h (THREE dwords -- measured, and the
//                                               only three-dword float method in the oracle's list)
// **THE SLOT INDICES ARE NOT POINTER-CONSISTENT BETWEEN PLATFORMS.** SetFlags is PS2 slot 5 (+0x14) but
// PC +0x08 (slot 2), so the PC table either drops three leading slots or reorders; the arity argument
// above is what names them, exactly as include/ReverbArea.h's cReverbSoundView does the same job.
// TODO(G4): the class behind these PC displacements is still unnamed -- view only, do not promote.
struct cFireWorkSoundEffect {
    virtual void e00() {} virtual void e01() {}
    virtual void SetFlags(unsigned int flags);                // PC +0x08
    virtual void e03() {} virtual void e04() {} virtual void e05() {}
    virtual void SetVol(float vol, float rate);               // PC +0x18
    virtual void SetPitch(float pitch);                       // PC +0x1c
    virtual void e08() {} virtual void e09() {} virtual void e10() {}
    virtual void SetDirection(float x, float y, float z);     // PC +0x28
};

// The sound singleton as THIS TU vcalls it. Both names ATTESTED from LR2.MAP (Sound Engine.cpp):
//   slot 13 (PC +0x34) SfxAddSound(sInitSoundEffect*,void*,unsigned int) -- register the descriptor
//   slot 17 (PC +0x44) SfxGetSound(void*,String24*)                     -- fetch the effect back by name
// The oracle spells SfxGetSound's second parameter `String24 *`; it is a const reference here purely so
// the call site can pass the String24 local without an explicit cast. Identical ABI either way -- the
// address is pushed. cSoundInterface::GetSoundSystem(1) (0x004af2f0) is the same entry Shutdown uses.
struct cFireWorkSfxSys {
    virtual void s00() {} virtual void s01() {} virtual void s02() {} virtual void s03() {}
    virtual void s04() {} virtual void s05() {} virtual void s06() {} virtual void s07() {}
    virtual void s08() {} virtual void s09() {} virtual void s10() {} virtual void s11() {}
    virtual void s12() {}
    virtual void SfxAddSound(sInitSoundEffect *init, void *obj, unsigned int flags);  // PC +0x34
    virtual void s14() {} virtual void s15() {} virtual void s16() {}
    virtual cFireWorkSoundEffect *SfxGetSound(void *obj, const String24 &name);       // PC +0x44
};

// The 20-byte payload stamped into every trail particle at +0x20 is cParticle's sParticleTex (Particles.h):
// Initialise builds it as {ember texture handle, u0 0.0f, v0 1.0f, u1 1.0f, v1 0.0f} (measured), staged in
// a local and copied whole into cFireWork::m_trailTex @+0x450.
void cFireWork::Initialise()
{
    cFireWorkSfxSys *sfx = (cFireWorkSfxSys *)cSoundInterface::GetSoundSystem(1);

    // The five sound LOOKUP KEYS. They are named locals rather than five inline literals because the
    // OG builds each one ONCE at the top of the frame (slots 0x30, 0x10, 0x78, 0x90, 0xa8, in this
    // declaration order) and then uses each twice -- once as the descriptor's +0x18 member and once as
    // the SfxGetSound argument. Five literals would have built five more temporaries.
    String24 launchName("Launch");
    String24 squealName("Squeal");
    String24 explode1Name("Explode1");
    String24 explode2Name("Explode2");
    String24 crackleName("Crackle");

    // DECLARATION ORDER IS ATTESTED BY THE GUARD BITS (.01 .02 .04 .08 .10 of 0x00571ee1) AND BY THE
    // THUNK ORDER; it is not a free choice. Note the file names are NOT alphabetically or positionally
    // ordered -- bang04 precedes bang03, and the pairing launch/squeal/bang04/bang03/bang02 is what the
    // descriptor blocks copy from (Launch<-launch01, Squeal<-squeal01, Explode1<-bang04,
    // Explode2<-bang03, Crackle<-bang02).
    static sFireWorkStaticFileName launchFile("Game Data\\sounds\\Firework\\launch01.vag");
    static sFireWorkStaticFileName squealFile("Game Data\\sounds\\Firework\\squeal01.vag");
    static sFireWorkStaticFileName bang04File("Game Data\\sounds\\Firework\\bang04.vag");
    static sFireWorkStaticFileName bang03File("Game Data\\sounds\\Firework\\bang03.vag");
    static sFireWorkStaticFileName bang02File("Game Data\\sounds\\Firework\\bang02.vag");

    // Guard bits .20 .40 .80 of 0x00571ee1, then .01 .02 of 0x00571ee0.
    static sInitSoundEffect launchInit("NON C OBJECT", launchName, launchFile.d);
    static sInitSoundEffect squealInit("NON C OBJECT", squealName, squealFile.d);
    static sInitSoundEffect explode1Init("NON C OBJECT", explode1Name, bang04File.d);
    static sInitSoundEffect explode2Init("NON C OBJECT", explode2Name, bang03File.d);
    static sInitSoundEffect crackleInit("NON C OBJECT", crackleName, bang02File.d);

    // Five registrations, all AFTER all five descriptors are built -- the OG does not interleave them.
    sfx->SfxAddSound(&launchInit, this, 0);
    sfx->SfxAddSound(&squealInit, this, 0);
    sfx->SfxAddSound(&explode1Init, this, 0);
    sfx->SfxAddSound(&explode2Init, this, 0);
    sfx->SfxAddSound(&crackleInit, this, 0);

    // Five fetches and four priming calls each. THE HANDLE IS RE-LOADED FROM THE MEMBER BEFORE
    // SetPitch, SetFlags AND SetDirection (the OG does `mov ecx,[ebp+3Ch]` three times over), while
    // SetVol runs straight off the returned EAX -- so the first call uses the local and the last three
    // re-read m_sounds[n]. Do not "tidy" this into one local.
    //
    // SetVol takes TWO floats (both 1.0f) and SetDirection takes THREE (1.0f, 0.0f, 0.0f -- the push
    // sequence is `push 0 / push 0 / push 3f800000h`, measured, and it is the reason SetDirection rather
    // than SetPosition or SetVelocity is the better oracle match at arity three).
    cFireWorkSoundEffect *h;

    h = sfx->SfxGetSound(this, launchName);
    m_sounds[0] = (int)h;
    h->SetVol(1.0f, 1.0f);
    ((cFireWorkSoundEffect *)m_sounds[0])->SetPitch(1.0f);
    ((cFireWorkSoundEffect *)m_sounds[0])->SetFlags(0x80);
    ((cFireWorkSoundEffect *)m_sounds[0])->SetDirection(1.0f, 0.0f, 0.0f);

    h = sfx->SfxGetSound(this, squealName);
    m_sounds[1] = (int)h;
    h->SetVol(1.0f, 1.0f);
    ((cFireWorkSoundEffect *)m_sounds[1])->SetPitch(1.0f);
    ((cFireWorkSoundEffect *)m_sounds[1])->SetFlags(0x80);
    ((cFireWorkSoundEffect *)m_sounds[1])->SetDirection(1.0f, 0.0f, 0.0f);

    h = sfx->SfxGetSound(this, explode1Name);
    m_sounds[2] = (int)h;
    h->SetVol(1.0f, 1.0f);
    ((cFireWorkSoundEffect *)m_sounds[2])->SetPitch(1.0f);
    ((cFireWorkSoundEffect *)m_sounds[2])->SetFlags(0x80);
    ((cFireWorkSoundEffect *)m_sounds[2])->SetDirection(1.0f, 0.0f, 0.0f);

    h = sfx->SfxGetSound(this, explode2Name);
    m_sounds[3] = (int)h;
    h->SetVol(1.0f, 1.0f);
    ((cFireWorkSoundEffect *)m_sounds[3])->SetPitch(1.0f);
    ((cFireWorkSoundEffect *)m_sounds[3])->SetFlags(0x80);
    ((cFireWorkSoundEffect *)m_sounds[3])->SetDirection(1.0f, 0.0f, 0.0f);

    h = sfx->SfxGetSound(this, crackleName);
    m_sounds[4] = (int)h;
    h->SetVol(1.0f, 1.0f);
    ((cFireWorkSoundEffect *)m_sounds[4])->SetPitch(1.0f);
    ((cFireWorkSoundEffect *)m_sounds[4])->SetFlags(0x80);
    ((cFireWorkSoundEffect *)m_sounds[4])->SetDirection(1.0f, 0.0f, 0.0f);

    // LoadTexture(path, mapType 0, -1, 1, 1) -- push order is 1, 1, 0FFh, 0, path. __thiscall with FIVE
    // args and CALLEE cleanup (no `add esp` follows), which is why the stack depth in this function
    // never moves around the call.
    m_texture = gpRenderer->LoadTexture("game data\\common\\textures\\Firework_ember.tga", 0, -1, 1, 1);

    // The four payload floats are NAMED LOCALS because the OG stores each one to its own slot and then
    // READS IT BACK into the staged block -- a literal would fold and the reload would disappear.
    float a0 = 0.0f;
    float a1 = 1.0f;
    float b0 = 1.0f;
    float b1 = 0.0f;

    sParticleTex blk;
    blk.handle = m_texture;
    blk.u0 = a0;
    blk.v0 = a1;
    blk.u1 = b0;
    blk.v1 = b1;
    m_trailTex = blk;

    // The spawn position this firework was armed with, reset to the origin. THREE plain `mov`s, not a
    // string op -- VC6 only uses rep movsd for the 20-byte aggregate above.
    Vector origin(0.0f, 0.0f, 0.0f);
    m_pos = origin;

    memset(m_trail, 0, sizeof(m_trail));
    m_field468 = 0;      // after the memset on purpose -- the OG reuses the memset's EAX=0 here
}
