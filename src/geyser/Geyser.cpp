// Geyser.cpp -- cEffectGeyser, the geyser-effect subsystem (LR2, PC). PS2 oracle: Geyser.cpp.
// The manager owns 8 cGeyserObject instances (0x298 bytes each) as a pointer array @+0x04..+0x20, with a
// running flag @+0x00, and drives their lifecycle by iterating and calling the matching virtual on each.
// Identified via the geyser texture string ("game data\common\textures\geyser01.tga") that
// cGeyserObject::Initialise (vtable[0] @0x4775a0) loads. cGeyserObject here is a placeholder for the
// vtable slot layout only (its own methods live elsewhere in this .obj). Backend base.

#include "Particles.h"   // cParticleManager + gParticleManager (FreeParticle / UnregisterRenderer)
#include "Renderer.h"    // cRenderer::UnloadTexture (0x4c0ee0)
#include "Maths.h"       // Vector (the spawn position copied into +0xc)
#include "Overlay.h"     // cBGRA (the particle tint stored at +0x24)
extern void Fatal(const char *fmt, ...);   // 0x004ab2a0 (Debug Handling.cpp)
// The starvation message is a pooled literal, homed in src/data/StringConstants.cpp. Our text was
// "Not enough Particals to generate a Geyser\n" (0 occurrences in the whole image); the OG pushes
// 0x0054788c at 0x00477ed0, i.e. "...the Geyser effect\r\n" -- a CR+LF terminator, not a bare LF.
extern char g_geyserParticals54788c[];   // 0x0054788c
extern cRenderer *gpRenderer;   // *(cRenderer**)0x00549dfc

struct cGeyserObject {
    // ROTATION FIXED t539. The declaration now matches the REAL vtable at .rdata 0x00532f80, which was
    // read TWICE this tick by independent routes -- Ghidra (`memory read` / `listing`) and a direct
    // PE-section decode of `docs/reference/LR2/LEGO Racers 2.exe` -- and both agree slot for slot:
    //   [0] 0x004775a0 Initialise   [1] 0x00477830 Update   [2] 0x00477f20 Render
    //   [3] 0x00477f50 RenderDirectly                       [4] 0x004777a0 Shutdown
    // (Slot 5 onward is not vtable: 0x3c872b02 / 0x3e924925 are floats, so the table is 5 slots.)
    // The vtable ORIGIN is anchored independently of the byte read: cEffectGeyser::Initialise
    // (0x00478030), a row whose name is not in dispute, dispatches slot +0x00 to each child -- so slot 0
    // is Initialise on the undisputed row's authority alone. That is the second anchor the layout rule
    // requires. Everything else follows, and the result is self-checking: each cEffectGeyser forwarder
    // now dispatches the SAME-NAMED cGeyserObject method.
    //
    // WHY THIS SURVIVED A GREEN BYTE GATE FOR SO LONG -- the defect was a COMPENSATING PAIR. The old
    // declaration was rotated AND the cEffectGeyser forwarders below were misnamed by the same rotation,
    // so `Update()` resolving to the wrong slot index produced exactly the OG's `call [eax+0x10]`. Two
    // naming errors composed to correct codegen; the golden validates codegen, so it stayed green. The
    // v1 goldens could not have caught it either way -- they mask the immediate in
    // `call dword ptr [eax+#]` and in `lea esi,[ecx+#]`, i.e. precisely the slot index and the start
    // offset that distinguish these four bodies.
    virtual void Initialise();                // slot 0 = 0x004775a0
    virtual void Update();                    // slot 1 = 0x00477830
    virtual void Render();                    // slot 2 = 0x00477f20
    virtual void RenderDirectly(void *ctx);   // slot 3 = 0x00477f50 -- VTABLE-ATTESTED (was `V3`)
    virtual void Shutdown();                  // slot 4 = 0x004777a0

    void GetParticles(const Vector &pos, cBGRA colour, float t);   // 0x00477e70 (PS2 0x0032e9f0)

    // DATA (03.12.2026, from GetParticles/Shutdown/Render/RenderDirectly; size 0x298 = the ctor's malloc).
    // Names [inferred] from the writes in GetParticles unless noted.
    int        _unk04;              // +0x004  not touched by any reconstructed body (TODO)
    int        m_active;            // +0x008  GetParticles: 1
    Vector     m_pos;               // +0x00c  spawn position (Render hands &m_pos to cRenderer::GetZOrder)
    char       _unk18[0x24 - 0x18]; // +0x018  not touched by any reconstructed body (TODO)
    cBGRA      m_tint;              // +0x024  particle tint
    float      m_life;              // +0x028  lifetime argument
    int        m_age;               // +0x02c  GetParticles: 0 (int store)
    float      m_rateA;             // +0x030  GetParticles: 30.0f
    float      m_rateB;             // +0x034  GetParticles: 10.0f
    cParticle *m_particles[0x80];   // +0x038  the 128 claimed water particles
    char       _unk238[0x288 - 0x238];
    int        m_textures[4];       // +0x288  texture handles (Shutdown unloads them back to front)
};
typedef char _chk_cGeyserObject_particles[((unsigned)&((cGeyserObject *)0)->m_particles == 0x38) ? 1 : -1];
typedef char _chk_cGeyserObject_size[(sizeof(cGeyserObject) == 0x298) ? 1 : -1];

// The renderer entry cGeyserObject::Render calls with the geyser's spawn position before dispatching the
// batch: __thiscall on the renderer singleton (ecx = gpRenderer is loaded immediately before the call), takes
// the Vector at +0xc, and returns a value consumed as DrawBatch's 4th argument. **NAME NOT ATTESTED** -- it is
// absent from LR2.MAP and from status.json, so it is kept as a LOCAL VIEW with an address-anchored name rather
// than invented into the shared cRenderer spine. TODO: attest and promote. Internally it computes a float via
// 0x004ba370 and hands it to 0x004bdf30.
// **NAME RESOLVED 2026-08-13: 0x004bdf00 is cRenderer::GetZOrder(const Vector*)**, attested by the PS2 twin
// of cWeaponCorkScrew::Render (`GetZOrder__9cRendererFPC6Vector`). Canonical declaration is now in
// include/Renderer.h. Left as-is deliberately -- renaming is byte-neutral but churns byte-DONE source.
struct cRendererGeyserView { int PrepareBatch4bdf00(const Vector *pos); };   // 0x004bdf00 = GetZOrder

// cGeyserObject::Render()  (OG 0x00477f20, 0x2e bytes; vtable slot 2 of the cEffectRenderer family) -- when the
// geyser owns particles (@+0x38), dispatch the batch through the renderer context (cRenderer+0x7c) vtable slot 0,
// passing the value the renderer derives from this geyser's spawn position (@+0xc).
void cGeyserObject::Render()
{
    if (m_particles[0] != 0) {
        // NAMED LOCAL, not a nested call: the OG evaluates the renderer helper FIRST and only then reloads
        // gpRenderer for the DrawBatch dispatch. Written as one nested expression MSVC hoists the
        // `device`/vtable load above the inner call (13 control-flow diffs).
        int v = ((cRendererGeyserView *)gpRenderer)->PrepareBatch4bdf00(&m_pos);
        gpRenderer->device->DrawBatch(4, 0, this, v);
    }
}

#include "RenderBatchVT.h"    // cRenderBatchVT: SetBatchMode @+0x124 (slot 73), DrawItem @+0x148 (slot 82)
#include "PoolConstants.h"    // g_zero52f2f0 @0x0052f2f0 (= 0.0f) -- the fcomp is against MEMORY, not an imm

// Slot 83 (+0x14c) is NOT in the shared cRenderBatchVT spine, and this TU is the only place that needs it,
// so it is added by DERIVING LOCALLY rather than by editing the spine header (which would re-gate every
// dependent dir for one caller). Appending a virtual leaves slots 0..82 at their existing indices.
// **THE NAME IS OURS, A DESCRIPTIVE ROLE ONLY** -- attested is the slot (+0x14c), the __thiscall receiver
// (gpRenderer) and the single pointer argument. What it does is inferred from position: it is called for
// the FIRST live particle only, where the DustPuffs/FlameTrail template calls BeginBatch to bind the
// texture/material, so it is the bind-from-a-particle variant of that.
struct cGeyserBatchVT : cRenderBatchVT {
    virtual void BindFromItem(int item);    // slot 83 -> +0x14c  [name ours]
};

// cGeyserObject::RenderDirectly(void *)  (OG 0x00477f50, 0x76 bytes; vtable slot 3 -- VTABLE-ATTESTED at
// 0x00532f8c; PS2 `RenderDirectly__13cGeyserObjectFPv` 0x32eb90, 0xdc) -- draw the geyser's 128 water
// particles (@+0x38). Nothing happens at all unless the first slot is occupied. Open the batch (mode 5),
// then walk all 128 slots: skip an empty slot, and skip a particle whose float at +0x50 is not strictly
// greater than zero. The FIRST particle that survives both tests BINDS the batch through slot 83; every
// later survivor is drawn through DrawItem. Close the batch (mode 6).
//
// Same family as cEffectDustPuffs::RenderDirectly 0x00470a00 and cEffectFlameTrails::RenderDirectly, and
// the same bind-once-then-draw shape -- but this one carries the "have I bound yet" state in a FLAG rather
// than in a separate scan loop, so it is a single pass, not two.
//
// EXTENT: `c2 04 00` at +0x73, then 10 bytes of 0x90 filler before cEffectGeyser::cEffectGeyser at
// 0x00477fd0. Two bytes of 0x90 filler precede the entry, so the function starts at 0x00477f50, NOT at
// 0x00477f4e where cGeyserObject::Render ends. No trailing jump table.
//
// SHAPE: ebx is pushed INSIDE the guarded branch (the `jz` at +0x0c lands on `pop edi`, past `pop ebx`),
// the same shrink-wrap the FireWork pair shows. The float test is `fld`/`fcomp`/`fnstsw`/`test ah,0x41`,
// i.e. a `>` against the shared zero constant in MEMORY -- an immediate 0.0f would not emit the fcomp.
void cGeyserObject::RenderDirectly(void *ctx)
{
    cParticle **slot = m_particles;
    int bound = 0;

    if (slot[0] != 0) {
        ((cGeyserBatchVT *)gpRenderer)->SetBatchMode(5);

        int n = 0x80;
        do {
            cParticle *q = *slot;
            if (q != 0 && q->m_fade > g_zero52f2f0) {
                if (bound == 0) {
                    ((cGeyserBatchVT *)gpRenderer)->BindFromItem((int)q);
                    bound = 1;
                } else {
                    ((cGeyserBatchVT *)gpRenderer)->DrawItem((int)q);
                }
            }
            slot++;
            n--;
        } while (n != 0);

        ((cGeyserBatchVT *)gpRenderer)->SetBatchMode(6);
    }
}

// cGeyserObject::Shutdown()  (OG 0x004777a0, 0x85; PS2 0x32e060, vtable slot 2) -- return the 128 owned water
// particles (@+0x38) to the global manager (zeroing each slot), unload the 4 geyser textures (+0x294..+0x288),
// then unregister as a particle renderer.
void cGeyserObject::Shutdown()
{
    cParticle **p = m_particles;
    int i = 0x80;
    do {
        gParticleManager.FreeParticle(*p);
        *p = 0;
        p++;
    } while (--i);
    gpRenderer->UnloadTexture(m_textures[3], 1);
    gpRenderer->UnloadTexture(m_textures[2], 1);
    gpRenderer->UnloadTexture(m_textures[1], 1);
    gpRenderer->UnloadTexture(m_textures[0], 1);
    gParticleManager.UnregisterRenderer((cEffectRenderer *)this);
}

extern "C" void free_004a41b0(void *p);
extern "C" void *malloc_004a4190(unsigned int n);
// FUN_00477550 -- cGeyserObject placement ctor (__thiscall: raw mem in ecx, returns the cGeyserObject*).
struct cGeyserStorage { cGeyserObject *Construct(); };

struct cEffectGeyser {
    int            m_running;      // +0x00
    cGeyserObject *m_geysers[8];   // +0x04..+0x20

    cEffectGeyser();     // FUN_00477fd0
    ~cEffectGeyser();    // FUN_00478010
    // NAMES CORRECTED t539 -- these were rotated by one against the oracle. See the block comment on
    // cEffectGeyser::Shutdown below for the four independent signals that decide the mapping.
    void Initialise();   // FUN_00478030
    void Shutdown();     // FUN_00478050  (was mis-named Update)
    int  Update();       // FUN_00478070  (was mis-named Render)
    void Render();       // FUN_00478090  (had NO row at all before t539)

    // 0x004780b0 -- DECLARED ONLY. ORACLE-ATTESTED: LR2.MAP 12413
    // `MakeGeyser__13cEffectGeyserFRC6VectorRC5cBGRAf` is a Geyser.cpp symbol, and the signature it demangles
    // to -- (const Vector&, const cBGRA&, float) -- is exactly the three arguments the factory below pushes.
    // The address itself is INFERRED from the factory's call displacement, not attested.
    void MakeGeyser(const Vector &pos, const cBGRA &colour, float t);
};

// FUN_00477fd0 -- construct the 8 geyser objects (0x298 bytes each).
cEffectGeyser::cEffectGeyser()
{
    cGeyserObject **p = m_geysers;
    int i = 8;
    do {
        void *mem = malloc_004a4190(0x298);
        *p = mem ? ((cGeyserStorage *)mem)->Construct() : 0;
        p++;
        i--;
    } while (i != 0);
}

// FUN_00478010 -- free the 8 geyser objects (back to front).
cEffectGeyser::~cEffectGeyser()
{
    cGeyserObject **p = &m_geysers[7];
    int i = 8;
    do {
        free_004a41b0(*p);
        p--;
        i--;
    } while (i != 0);
}

// FUN_00478030 -- clear the running flag, then Initialise() each geyser.
// NEAR-FLOOR (92.9%): the extra m_running=0 store defers the loop's callee-saved push vs OG (same
// 2-instruction scheduling as cFireWorkManager::Initialise). Behaviourally exact.
void cEffectGeyser::Initialise()
{
    cGeyserObject **p = m_geysers;   // lea esi,[ecx+4] first, keeping this in ecx for the store
    m_running = 0;                    // mov [ecx],0
    int i = 8;
    do {
        (*p)->Initialise();
        p++;
        i--;
    } while (i != 0);
}

// FUN_00478050 -- Shutdown() each geyser, BACK TO FRONT (0x1a; PS2 0x0032ee20, 0x50).
//
// NAME CORRECTED t539 (was `Update`). The three forwarders below are nullary and all end in a bare `c3`,
// so ARITY CANNOT DISCRIMINATE THEM; four other signals do, and all four agree:
//   1. VTABLE SLOT -- `ff 50 10` = child slot 4 = cGeyserObject::Shutdown (vtable read, see above).
//   2. DIRECTION   -- `lea esi,[ecx+0x20]` starts at m_geysers[7] and `sub esi,4` walks BACKWARD. This is
//      the only one of the four that runs in reverse, and it exactly mirrors Initialise walking forward.
//      Reverse-order teardown is what a Shutdown does; a per-frame Update has no reason to.
//   3. RETURN TYPE -- void, where the real Update returns 1.
//   4. LINK ORDER  -- Geyser.cpp preserves PS2 order across its first nine rowed entries, and entry 9
//      (Initialise, 0x1f) ends at 0x0047804f with 0x00478050 starting immediately: no gap for Shutdown
//      anywhere else, so entries 10/11/12 must be Shutdown/Update/Render in address order.
// Established over t394/t395/t457 and re-derived independently at t539; t457's one open item (read the
// child vtable directly rather than infer the slot map) is what t539 closed.
void cEffectGeyser::Shutdown()
{
    cGeyserObject **p = &m_geysers[7];
    int i = 8;
    do {
        (*p)->Shutdown();
        p--;
        i--;
    } while (i != 0);
}

// FUN_00478070 -- Update() each geyser, front to back; always returns 1 (0x1f; PS2 0x0032ee70, 0x54).
// NAME CORRECTED t539 (was `Render`). `ff 50 04` = child slot 1 = cGeyserObject::Update, forward, and the
// trailing `b8 01 00 00 00` MOV EAX,1 is a bool return -- a Render in this codebase returns void.
int cEffectGeyser::Update()
{
    cGeyserObject **p = m_geysers;
    int i = 8;
    do {
        (*p)->Update();
        p++;
        i--;
    } while (i != 0);
    return 1;
}

// FUN_00478090 -- Render() each geyser, front to back (0x1a; PS2 0x0032eed0, 0x50).
// NEW AT t539: this body had no ledger row at all. It was invisible to the segmenter because
// cEffectGeyser::Update ends `c3` at 0x0047808e followed by a SINGLE 0x90 pad byte at 0x0047808f, which a
// three-byte `90 90 90` pad search cannot see (the t455 trap) -- so the two bodies looked like one 0x3a
// body. EXTENT: ends `5e c3` at 0x004780a9, then six 0x90 pad bytes before cEffectGeyser::MakeGeyser at
// 0x004780b0. `ff 50 08` = child slot 2 = cGeyserObject::Render; forward; returns void.
void cEffectGeyser::Render()
{
    cGeyserObject **p = m_geysers;
    int i = 8;
    do {
        (*p)->Render();
        p++;
        i--;
    } while (i != 0);
}

// cGeyserObject::GetParticles(const Vector&, cBGRA, float)  (OG 0x00477e70, 0xa8 bytes; PS2 0x0032e9f0)
// -- arm the geyser and claim its 128 water particles. Store the spawn position @+0xc, the tint @+0x24
// and the lifetime @+0x28; mark it running (@+8 = 1), clear the age @+0x2c and set the two rate constants
// (@+0x30 = 30.0f, @+0x34 = 10.0f). Then take 128 particles from the global manager into the slot array
// @+0x38 -- fatal if the pool runs dry -- resetting each particle's velocity/accumulator block
// (+0x4c..+0x5c), its mode (+0x48 = 2) and size (+0x34 = 5.0f), and tinting it from @+0x24.
// Body-confirmed vs PS2 0x32e9f0 (which writes the tint as four byte stores where the PC moves one dword).
void cGeyserObject::GetParticles(const Vector &pos, cBGRA colour, float t)
{
    char *b = (char *)this;

    *(Vector *)(b + 0xc) = pos;
    *(cBGRA *)(b + 0x24) = colour;
    *(float *)(b + 0x28) = t;
    *(int *)(b + 8) = 1;
    *(int *)(b + 0x2c) = 0;
    *(float *)(b + 0x30) = 30.0f;
    *(float *)(b + 0x34) = 10.0f;

    cParticle **slot = (cParticle **)(b + 0x38);
    int n = 0x80;
    do {
        cParticle *p = gParticleManager.GetParticle();
        if (p == 0)
            Fatal(g_geyserParticals54788c);
        *slot = p;
        *(int *)((char *)p + 0x4c) = 0;
        *(int *)((char *)p + 0x50) = 0;
        *(int *)((char *)p + 0x54) = 0;
        *(int *)((char *)p + 0x58) = 0;
        *(int *)((char *)p + 0x5c) = 0;
        *(int *)((char *)p + 0x48) = 2;
        *(float *)((char *)p + 0x34) = 5.0f;
        slot++;
        // Copy the tint as a plain dword: a cBGRA struct copy makes MSVC reload the parameter slot.
        *(int *)((char *)p + 0xc) = *(int *)(b + 0x24);
        n--;
    } while (n != 0);
}

// RegisterGeyser's file-scope dynamic initializer  (OG 0x00477500, 0x1a bytes; `ret` at 0x00477519, then
// SIX `90` before the factory at 0x00477520 -- the +0x20 spacing, CONFIRMED FROM THE BYTES.)
//
// ORACLE: LR2.MAP 3061 places `RegisterGeyser` in `Geyser.cpp`, this TU; 3063 names __vt__15cRegisterGeyser
// there too; the .bss line 24091 gives the object 0x1c bytes, exactly sizeof(cClassRegistration).
//
// **NOTE THE NAME: `RegisterGeyser`, with NO `g` PREFIX.** It belongs to the second registry naming family
// the 37r census turned up -- 38 `Register*` objects alongside 32 `gRegister*`, against 76 distinct
// `cRegisterX` classes in the oracle. The object below therefore carries the oracle's spelling exactly.
//
// **THE OWNING .obj WAS RESOLVED BY ADDRESS BEFORE WRITING (the 37r lesson).** This TU's rowed cluster runs
// 0x004777a0..0x00478070, and the file header above already attributes cGeyserObject::Initialise @0x4775a0
// to this same .obj -- so 0x00477500 sits at the .obj's head, 0xa0 before that, not in the neighbour
// (the previous rowed address is 0x00477350, src/flare/cFlare.cpp). Oracle TU and address cluster agree.
//
// The fifteenth instance of the 0x1a registration idiom and the FOURTEENTH in the absolute-addressing
// encoding: `b9 <imm32>` receiver (5B) + `c7 05 <abs32> <imm32>` store (10B). 5+5+5+10+1 == 0x1a.
// The call displacement is forward (0x0047750f + 0x45cf1 == 0x004bd200); direction carries no meaning.
//
// The pushed literal at 0x005477e4 was READ FROM THE BYTES and decodes to "cGeyser".
// **The match cannot confirm that string, nor WHICH FUNCTION this is: four of the five instructions are
// masked relocs (37m). Identity rests on the string search, the oracle TU, the decoded operands and the
// COFF relocation table.**
//
// The runtime object address 0x005726a8 is taken from `mov ecx,<imm32>`. The stored vtable 0x00532f70 is
// the REGISTRY's own; NO SLOTS WERE READ.
//
// **THE FACTORY AT +0x20 (0x00477520, UNROWED) DOES NOT OPEN WITH `push <sizeof>` AT ALL** -- it begins
// `mov eax,[esp+8]` / `mov ecx,[eax+0x40]` / `lea edx,[eax+0x44]` / `push ecx` / `add eax,0x34` / `push edx`
// / `push eax`, i.e. it unpacks the initData block into arguments.
// **CLASSIFIED 37v, by reading the terminator: there is no allocation AT ALL** -- see the factory at the
// bottom of this file. No object size is claimed for cGeyser, and none can be: the factory never allocates
// one.
#include "ClassRegistration.h"   // cClassRegistration base + its ctor 0x004bd200 (declared-only)

extern int cRegisterGeyser_vt;      // 0x00532f70 -- slots NOT read

struct cRegisterGeyserReg : cClassRegistration {
    cRegisterGeyserReg();
    void *MakeGameObj(int version, void *initData);   // vtable slot 1 [declared-only; body not yet reconstructed]
};

inline cRegisterGeyserReg::cRegisterGeyserReg()
    : cClassRegistration((char *)"cGeyser")
{
}

cRegisterGeyserReg RegisterGeyser;    // 0x005726a8

// cRegisterGeyser::MakeGameObj(int, void *)  (OG 0x00477520, 0x25 bytes; terminator `c2 08 00` at
// 0x00477542, then ELEVEN `90` to the next function at 0x00477550 -- READ FROM THE BYTES.)
//
// **THIS DOES NOT ALLOCATE.** No `operator new`, no sizeof, no placement-new: it unpacks the initData block
// into three arguments, forwards them to the already-existing geyser manager, and returns literal 1 as a
// non-null token. Second confirmed case of that shape after cRegisterFireWork::MakeGameObj (0x00474300),
// which it also happens to match in SIZE (0x25) while differing in body -- twelve instructions here against
// ten there, in tighter encodings.
//
// `ret 8` confirms the two declared arguments, and `version` is a DEAD PARAMETER: declared, never read.
//
// **ARGUMENT ORDER FROM PUSH ORDER (36o), and it pins the initData layout:** `push ecx` (the dword at
// +0x40) is pushed FIRST so it is the LAST argument; then `push edx` (`lea edx,[eax+0x44]`); then
// `push eax` (`add eax,0x34`). So arg1 = &initData[0x34], arg2 = &initData[0x44], arg3 = initData[0x40] by
// value. That agrees exactly with the oracle signature (const Vector&, const cBGRA&, float): a 12-byte
// Vector occupies 0x34..0x3f, the float sits at 0x40 and the cBGRA at 0x44.
//
// **THE CALLEE 0x004780b0 IS ORACLE-NAMED**, unlike its FireWork counterpart 0x00475b40 which had no name
// at all. It is reached with ecx = *(g_effectsManager + 0x7c) -- note +0x7c here against the FireWork
// manager's +0x80; **both slots are inferences from a single call site each** and the masked reloc cannot
// confirm either. The last rowed address below it is cEffectGeyser::Render (0x00478070, 0x1f) ending at
// 0x0047808f, so 0x004780b0 is a genuine unrowed neighbour and not an arithmetic error landing inside a
// rowed body (37c).
//
// PS2's cRegisterGeyser::MakeGameObj is 0x88 bytes (LR2.MAP 18474) against this 0x25 -- the PS2 build
// inlined MakeGeyser, which is why LR2.MAP carries it in the `.mwcats_` list as well as as a plain symbol.
struct cRegisterGeyser {
    void *MakeGameObj(int version, void *initData);   // 0x00477520
};

#include "EffectsManager.h"   // g_effectsManager @0x0055449c (cEffectsManager*)

// The geyser spawn descriptor: the shared sInitCObject header (0x34) + the three MakeGeyser arguments,
// laid out exactly as the factory unpacks them (Vector @+0x34, float @+0x40, cBGRA @+0x44). Name ours.
#include "InitCObject.h"
#include "EffectsManager.h"   // cEffectsManager::geyser @+0x7c
#include "GameControl.h"   // gTheGameManager -- owns the sub-manager pointers (split-variable fix)
struct sInitGeyser : sInitCObject {
    Vector pos;      // +0x34
    float  life;     // +0x40
    cBGRA  colour;   // +0x44
};
typedef char _chk_sInitGeyser[((unsigned)&((sInitGeyser *)0)->colour == 0x44) ? 1 : -1];

void *cRegisterGeyser::MakeGameObj(int version, void *initData)
{
    cEffectGeyser *mgr = (cEffectGeyser *)((cEffectsManager *)gTheGameManager.m_effectsMgr)->geyser;   // +0x7c (cGeyserE view = cEffectGeyser)
    sInitGeyser *init = (sInitGeyser *)initData;
    mgr->MakeGeyser(init->pos, init->colour, init->life);
    return (void *)1;
}
