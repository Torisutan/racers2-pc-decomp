// Textures.cpp — cTexture / cRenderer / cBaseTexture / cMultiFrameTexture (PC reconstruction).
// PS2 oracle: Textures.cpp / class cTexture,cRenderer,cBaseTexture,cMultiFrameTexture (LR2.MAP).
// Reconstructed leaf-up; see include/Textures.h for layout/anchors. Backend: base (SP6) unless noted.

#include "Textures.h"

// strcmp / strcpy inlined as MSVC intrinsics (unrolled compare / strlen + rep movs, as the OG does).
extern "C" int strcmp(const char *a, const char *b);
extern "C" char *strcpy(char *dst, const char *src);
#pragma intrinsic(strcmp, strcpy)

// cBaseTexture::ComputeHash(const char*)  (OG 0x004bffb0, 0x1f bytes)
// Name hash: sum of the (signed) name bytes, masked to a byte. Static (__cdecl, no `this`); the
// low byte is what gets packed into cBaseTexture's flags @+0x06 (bits 6..13).
int cBaseTexture::ComputeHash(const char *name)
{
    int hash = 0;
    while (*name != 0)
        hash += *name++;
    return hash & 0xff;
}

// cMaterialProps::SetAnimName(char*) [inferred]  (OG 0x004c04e0, 0x2b bytes)
// Copy the material name into the record's name field @+0x4c (inline strcpy).
void cMaterialProps::SetAnimName(char *name)
{
    strcpy(this->name, name);
}

// cBaseTexture::UsesDefaultSkyBox()  (OG 0x004abe80, 0x0c bytes)
// Return bit 1 of the flag byte @+0x90.
int cBaseTexture::UsesDefaultSkyBox()
{
    // Only ever called on a cTexture (the flag byte is cTexture's @+0x90; cMultiFrameTexture keeps its frame
    // table there), so the base method reads it through the derived class.
    return (static_cast<cTexture *>(this)->m_texFlagsLo >> 1) & 1;
}

// cTexture::Initialise(name, type, flag)  (OG 0x004bfce0, 0x8d bytes)
// Fill a texture record: set the in-use bit (bit0 @+0x90) from `flag`, inline-strcpy `name` into the
// @+8 buffer, clear the pending-delayed-load bit (bit1 @+0x90), store the map `type` @+0x8c (and clear
// @+0x8e), then compute the name hash and pack it into flags @+6 (bits 6..13).
void cTexture::Initialise(char *name, short type, unsigned char flag)
{
    unsigned short *pf90 = &m_texFlags;
    *pf90 = (short)(char)(flag & 1) | (*pf90 & 0xfffe);
    strcpy(m_name, name);
    *pf90 &= 0xfffd;
    m_type = type;
    m_i8e = 0;
    unsigned char hash = (unsigned char)cBaseTexture::ComputeHash(m_name);
    unsigned short *pf6 = &flags6;
    *pf6 = (unsigned short)((unsigned short)hash << 6) | (*pf6 & 0xc03f);
}

// cTexture::IsAnimated()  (OG 0x00403910, 3B) — a plain texture is never animated (vtable slot 4).
int cTexture::IsAnimated()
{
    return 0;
}

// cMultiFrameTexture::IsAnimated()  (OG 0x00403920, 6B) — always animated (slot 4 override).
int cMultiFrameTexture::IsAnimated()
{
    return 1;
}

// The singleton pointer @0x00549dfc is `gpRenderer` (Textures.h declares it; src/render/Rendering.cpp
// defines it). This TU used to DEFINE its own `g_texMgr` for the same address -- two objects for one OG
// global (alias/duplicate-definition fix 2026-07-30). The cTextureManager view is reached by cast below.

// cAtomPhysics::PhysicsDeltaMS — the per-frame physics delta in ms (PS2: Rigid Physics.cpp @0x387908).
extern float PhysicsDeltaMS;                        // @0x00579114

// cMultiFrameTexture::SetAnimationFrame(frame)  (OG 0x004c04a0, 0x3b bytes)
// Map the 16-bit `frame` phase onto the frame table: idx = (frameCount * (frame & 0xffff)) >> 16, then
// hand the manager (slot 71) this texture's id @+4 and the selected frame-table entry @+0x88.
//
// THE PARAMETER IS `int`, NOT `unsigned int` -- the oracle says so and the bytes agree:
//   * LR2.MAP has BOTH `cMultiFrameTexture::SetAnimationFrame(int)` (Textures.cpp, this function) and
//     `cBaseTexture::SetAnimationFrame(int)` (an 8B stub), i.e. this is an OVERRIDE of a base virtual;
//   * the OG shifts the product with `c1 ff 10` = `sar edi,0x10`, an ARITHMETIC shift. Were `frame`
//     unsigned, `frame & 0xffff` would be unsigned, the product unsigned, and `>>16` would emit `shr`.
// It was previously declared `unsigned int` with `(int)(frame & 0xffff)` -- a cast round-trip whose only
// purpose was to drag the expression back to signed so the `sar` came out. With `int` the cast is
// unnecessary and the bytes are unchanged.
//
// This matters more than a spelling: the function is reached ONLY through the vtable slot @0x005363a8
// (no `e8` call site anywhere in .text). We model cMultiFrameTexture as a base-less struct, so nothing
// depends on the override today -- but the moment cBaseTexture is modelled as its base, an `unsigned int`
// parameter would NOT override `cBaseTexture::SetAnimationFrame(int)`; it would be a separate overload
// and the slot would silently keep the base stub.
void cMultiFrameTexture::SetAnimationFrame(int frame)
{
    int idx = (m_numFrames * (frame & 0xffff)) >> 16;
    ((cTextureManager *)gpRenderer)->SetFrame(field4, m_frames[idx]);
}

// cMultiFrameTexture::Update()  (OG 0x004c03c0, 0x81 bytes)
// Advance the .IFL animation. If there are frames: capture the current playback phase
// (position @+0x18c modulo the loop period @+0x190), advance the position by the rounded
// per-frame physics delta, then scan the cumulative per-frame thresholds @+0x108 for the first
// one strictly greater than the phase and bind that frame's texture (@+0x88) via the manager.
void cMultiFrameTexture::Update()
{
    if (m_numFrames > 0) {
        short phase = (short)(m_time % m_period);
        int rounded;
        __asm { fld PhysicsDeltaMS
                fistp rounded }
        m_time += rounded;
        int count = m_numFrames;
        for (int i = 0; i < count; i++) {
            if (phase < m_frameEnd[i]) {
                ((cTextureManager *)gpRenderer)->SetFrame(field4, m_frames[i]);
                return;
            }
        }
    }
}

// cTexture::Remove()  (OG 0x004c0050, 0x16 bytes)
// Release this texture's handle @+4 through the manager (virtual slot 57 / vtbl+0xe4). PS2
// cTexture::Remove@0x20e650 dispatches the same handle through the renderer's release path.
void cTexture::Remove()
{
    ((cTextureManager *)gpRenderer)->v57(field4);
}

// cMultiFrameTexture::Initialise(name)  (OG 0x004c0070, 0x50 bytes)
// Copy the animation name into the @+8 buffer, then load the (currently-staged) texture named by the
// shared scratch buffer and store its handle @+4. Returns 1. (PS2 cMultiFrameTexture::Initialise@0x20e670.)
int cMultiFrameTexture::Initialise(char *name)
{
    strcpy(m_name, name);
    field4 = gpRenderer->LoadTexture(DAT_553888, 0, 0, 0, 0);
    return 1;
}

// cMultiFrameTexture::Remove()  (OG 0x004c0450, 0x4c bytes)
// Release the animated texture: unload the base handle @+4, then unload every frame in the
// table @+0x88 (maptype 1). frameCount @+0x188 is re-read each iteration (aliased across the call).
void cMultiFrameTexture::Remove()
{
    gpRenderer->UnloadTexture(field4, 0);
    for (int i = 0; i < m_numFrames; i++)
        gpRenderer->UnloadTexture(m_frames[i], 1);
}

// cRenderer::GetMaterial(int)  (OG 0x004c06d0, 0x18 bytes)
// Index the material array at this+0x88 (0x5c-byte stride).
cMaterial *cRenderer::GetMaterial(int index)
{
    cMaterial *base = materials;
    return base + index;
}

// cTexture::IsTextureTheSame(const char*, unsigned int, eMapType)  (OG 0x004bffd0, 0x7c bytes)
// True when this in-use texture matches all of: the packed name-hash (flags@+6 bits 6..13), the name
// string @+8, and the map type @+0x8c. Flags@+6 bit0 = in-use; @+0x90 bit0 = a second in-use guard.
int cTexture::IsTextureTheSame(const char *name, unsigned int hash, int type)
{
    unsigned short flags = flags6;
    if ((flags & 1) && (m_texFlagsLo & 1) &&
        (unsigned int)((flags & 0x3fc0) >> 6) == hash) {
        if (strcmp(m_name, name) == 0 &&
            m_type == type)
            return 1;
    }
    return 0;
}

// cRenderer::GetMaterial(unsigned char*)  (OG 0x004c06f0, 0x7b bytes)
// Linear search of the material array (base@+0x88, 0x5c stride) for an in-use slot (flag @+0x58)
// whose name @+0x4c matches; return the material pointer, or 0 after slot 0x7c.
// BYTE-IDENTICAL since 02.12.2026: walking a typed cMaterial* (instead of a char* biased to +0x4c)
// closes the loop-rotation residual described below, which is kept as history.
// (was) FUNCTIONAL FLOOR (85.2% skeleton, behaviorally exact): the whole body matches; only the outer
// loop-exit rotates — the OG emits `cmp i,0x7d; jl top` (fall-through to `return 0`), our base build
// emits `jge exit; jmp top` (a 2-insn tail). Invariant across 4 source shapes (do-while </!=, goto,
// while(true)+if). pack/pack5 DO reach 100% here, but the TU backend is base (cMaterialProps::SetAnimName
// proves it — pack emits the wrong strcpy form), so this is a base loop-rotation residual.
cMaterial *cRenderer::GetMaterial(unsigned char *name)
{
    int i = 0;
    cMaterial *rec = materials;
    do {
        if (rec->inUse != 0) {
            if (strcmp(rec->name, (const char *)name) == 0)
                return materials + i;
        }
        i++;
        rec++;
    } while (i < 0x7d);
    return 0;
}

// ============================================================================================
// cRenderer texture-bind + cMaterial surface — folded back from src/render/PCRendering.cpp on
// 2026-07-08 (render/textures de-dup; see docs/ai/kickoff-textures-render-dedup.md). These are
// Textures.cpp .obj functions; the render TU had reconstructed them as a naming-session byproduct.
// ============================================================================================

// cRenderer::GetTextureBind(cBaseTexture*)  (OG 0x004c0b30) — linear-scan the bind handle array for
// a live (maptype!=0) record whose texture ptr matches. Twin of PS2 GetTextureBind__9cRendererFP12cBaseTexture
// @SLES 0x20f3a0.
// LOOP ROTATION -- BACKEND-CLASS, NOT A FLOOR, AND IT IS BLESSED. `base` rotates the found/exit tail
// blocks (jge+jmp with the found tail first) against the OG's `jl` with the found tail last -> 78.4%;
// `pack`/`pack5` reproduce the OG's rotation exactly. The row is banked DONE with backend=pack and a
// golden (cRenderer.GetTextureBind.match), verified 100% here again 2026-08-29.
// [This note previously read "SOURCE-SHAPE FLOOR (not blessed)", which contradicted its own status.json
//  row. Corrected -- and worth keeping visible, because the two-key overload below was matched first try
//  by trusting the pack/pack5 half of this note. Tried on base and abandoned: &binds[i] vs binds+i,
//  i++/p++ order swap, ++i-in-condition -- base stays 74-78%.]
sTextureBind *cRenderer::GetTextureBind(void *tex)
{
    int i = 0;
    if (bindCount > 0) {
        sTextureBind *p = binds;
        do {
            if (p->tex == tex && p->maptype != 0)
                return &binds[i];
            i++;
            p++;
        } while (i < bindCount);
    }
    return 0;
}

// cRenderer::GetTextureBind(int, int)  (OG 0x004c0ae0, 0x4f; PS2 0x5c) — the TWO-KEY overload of the scan
// above: find the live bind whose texture's short id (@tex+4, SIGNED) equals `idx` AND whose maptype
// (@bind+6, ZERO-extended, so read unsigned) equals `maptype`; return &binds[i], else 0.
//
// NAME IS ORACLE-ATTESTED AND THE OVERLOAD PAIR IS COMPLETE: LR2.MAP's Textures.cpp carries BOTH
// cRenderer::GetTextureBind(int,int) (PS2 0x5c, this one) and cRenderer::GetTextureBind(cBaseTexture*)
// (PS2 0x54, the 0x004c0b30 sibling above). `ret 8` = two stack args, and ecx is used as `this`
// (`[ecx+0x90]` = bindCount, `[ecx+0x8c]` = binds), so it is __thiscall, not the __stdcall the
// LoadTexture_i view below assumes -- see the note there.
//
// SIZE 0x4f RE-DERIVED: `c2 08 00` at 0x004c0b2c, then no padding — GetTextureBind(cBaseTexture*) starts
// immediately at 0x004c0b30.
//
// **RECEIVER IS A TU-LOCAL VIEW, DELIBERATELY.** cRenderer is declared in include/Renderer.h, which reaches
// 104 TUs across 73 directories (measured closure) — far too wide to gate for one added overload. The view
// below carries only the two fields this scan touches, at their attested offsets, so the emitted code is
// identical; promoting the overload onto cRenderer is a recorded deferral.
struct cRendererBindScan {
    char          _pad[0x8c];
    sTextureBind *binds;       // +0x8c
    int           bindCount;   // +0x90
    sTextureBind *GetTextureBind(int idx, int maptype);   // 0x004c0ae0
};

sTextureBind *cRendererBindScan::GetTextureBind(int idx, int maptype)
{
    int i = 0;
    if (bindCount > 0) {
        sTextureBind *p = binds;
        do {
            if (p->tex->field4 == idx && (unsigned short)p->maptype == maptype)
                return &binds[i];
            i++;
            p++;
        } while (i < bindCount);
    }
    return 0;
}

// cRenderer::AddTexture(cBaseTexture*, maptype)  (OG 0x004c0a60) — return -1 for a null texture;
// otherwise reuse the existing bind handle or append a new one (tex, refcount 0, maptype), registering
// the texture with the device and tracking it for release if OnRegister() reports so; then bump the
// handle refcount and return the texture's short id. Twin of PS2 AddTexture (bind-record insert
// inlined into the caller on PS2).
int cRenderer::AddTexture(cBaseTexture *tex, unsigned short maptype)
{
    if (tex == 0)
        return -1;
    sTextureBind *b = GetTextureBind(tex);
    if (b == 0) {
        b = &binds[bindCount];
        bindCount++;
        b->tex = tex;
        b->refcount = 0;
        b->maptype = maptype;
        if (tex->OnRegister() != 0) {
            releaseList[releaseCount] = b;
            releaseCount++;
        }
    }
    b->refcount++;
    return (short)tex->field4;
}

// cRenderer::SetDelayedTextureLoading(flag)  (OG 0x004c14f0) — store the flag; when turning delayed
// loading OFF, flush every bound texture that has a pending delayed load (byte6 bit1) via its vtable
// slot 1. Twin of PS2 SetDelayedTextureLoading @SLES 0x210920. bindCount/binds are re-read each
// iteration (the vcall may alias them).
void cRenderer::SetDelayedTextureLoading(int flag)
{
    delayedFlag = flag;
    if (flag == 0) {
        for (int i = 0; i < bindCount; i++) {
            cBaseTexture *tex = binds[i].tex;
            if ((tex->byte6 & 2) == 2)
                tex->slot1();
        }
    }
}

// cRenderer::LoadTexture(int idx)  (OG 0x004c0ec0) — bump the refcount of the (idx, maptype=1)
// texture-bind handle, if the index is valid and a live bind exists. Twin of PS2 LoadTexture__9cRendererFi
// @SLES 0x20faf0. Compiled __stdcall (no `this` used): resolves the handle via GetTextureBind_ii
// (FUN_004c0ae0, __stdcall, the 2-key idx+maptype scan) — the OG pushes maptype=1 then idx and the
// callee cleans its own args, so both are __stdcall. `refcount++` is a short -> INC word[eax+4].
extern "C" {
sTextureBind *__stdcall GetTextureBind_ii(int idx, int maptype);   // FUN_004c0ae0

void __stdcall LoadTexture_i(int idx)
{
    if (idx != -1) {
        sTextureBind *b = GetTextureBind_ii(idx, 1);
        if (b)
            b->refcount++;
    }
}
} // extern "C"

// cMaterial::Allocate(const cMaterialProps&, maptype)  (OG 0x004c0510; LR2.MAP
// `Allocate__9cMaterialFRC14cMaterialPropsi`, t1194) — mark in-use, clear
// refcount, copy the 0x4c-byte property block, strcpy the name (MSVC inline strcpy intrinsic clears
// exactly), clear the animator, store the maptype — field writes in the OG order.
// COPY-IDIOM FLOOR (not blessed): logic + control-flow 100%. The OG unrolls the 0x4c-byte prop copy
// as inline dword movs with the compiler's register-alternation (edi/ecx) + LEA base-rebase every
// 0x10 bytes. A struct/`memcpy` copy of 0x4c bytes `rep movsd`s on every available backend
// (base/sp5/pack/rtm, 33 insns, 48%); an explicit per-dword copy DOES unroll (67/75 insns) but uses
// indexed disp8 addressing instead of the OG's LEA-rebase, floor ~45%. A toolchain copy-threshold floor.
void cMaterial::Allocate(cMaterialProps *src, unsigned char mt)
{
    inUse = 1;
    refcount = 0;
    props = src->props;             // 0x4c-byte prop block (see floor note above)
    strcpy(name, src->name);
    animator = 0;
    maptype = mt;
}

// cMaterial::IsMaterialTheSame(cMaterial*)  (OG 0x004c05e0) — true iff both materials are in-use + have a
// maptype, their 0x4c-byte property blocks compare equal (dword lockstep), and their names match
// (inline strcmp).
// REGISTER-ALLOC FLOOR (not blessed): logic correct, control-flow 92%. The OG moves `this` into EAX
// at the very top (`mov eax,ecx`) and uses one induction pointer (EAX) for the flag reads, the prop
// loop, and the name — our source keeps `this` in ECX (`mov al,[ecx+0x58]`) so the whole prop-loop
// register choreography shifts. Clean p/q loop = 79%; mirroring the OG single-pointer shape scored
// worse (62%). No source form forces the eax move.
int cMaterial::IsMaterialTheSame(cMaterial *other)
{
    if (inUse == 0 || maptype == 0)
        return 0;
    const int *p = (const int *)props.w;
    const int *pend = (const int *)((const char *)this + 0x4c);
    const int *q = (const int *)other;
    while (p != pend) {
        if (*p != *q)
            return 0;
        p++;
        q++;
    }
    return strcmp(name, other->name) == 0;
}

// cMaterial::SetUpdateCallback(int)  (OG 0x004c0670) — bind a callback if named and currently unbound.
int cMaterial::SetUpdateCallback(int fn)
{
    if (name[0] == '\0') return 0;
    if (animator != 0) return 0;
    animator = fn;
    return 1;
}

// cMaterial::RemoveUpdateCallback(int)  (OG 0x004c06a0) — unbind iff named and the callback matches.
int cMaterial::RemoveUpdateCallback(int fn)
{
    if (name[0] == '\0') return 0;
    if (animator != fn) return 0;
    animator = 0;
    return 1;
}



// The two cBaseTexture vtable slots CreateMultiFrameTexture drives on a freshly-claimed record: slot 0
// takes the name, slot 1 is the delayed-load flush. Uniquely named so it cannot collide with the
// cBaseTexture spine view, which declares these as no-arg placeholders.
struct cMFTexClaim {
    virtual void SetName(const char *name);   // vtable +0x00
    virtual void FlushLoad();                 // vtable +0x04
};

// cRenderer::CreateMultiFrameTexture(const char*, int)  (OG 0x004c09a0, 0xbc bytes; PS2 0x0020f1f0, 328B)
// — find-or-claim an animated-texture slot. The table @+0x94 is 32 records of 0x194 bytes (a
// cMultiFrameTexture each): flags byte @+0x06, name @+0x08, vtable @+0x00. First scan for a LIVE record
// (flag bit 0) whose name matches — strcmp is the MSVC intrinsic here, which is what produces the OG's
// unrolled two-bytes-per-iteration compare and the `sbb eax,eax; sbb eax,-1` result. On a miss, claim the
// first record whose live bit is clear, set bits 0|1 in one `or`, hand it the name, and flush it when the
// caller asked. Body-confirmed 1:1 against the twin. PC/PS2 layout differs by the usual +4 (PS2 table
// @+0x90, flags @+2, name @+4) and PS2 keeps the vtable at record+0x84 where PC has it at record+0.
cMultiFrameTexture *cRenderer::CreateMultiFrameTexture(const char *name, int flush)
{
    // CFG TAKEN FROM THE TWIN: the claim scan is NESTED INSIDE the search loop's body under a `for(;;)`,
    // not sequential after it. Writing them as two sibling do-whiles makes MSVC lay the second loop out
    // elsewhere and exit the first with a forward `jge` + `jmp`, where the OG falls straight through on a
    // `jl` back-edge.
    char *tbl = *(char **)((char *)this + 0x94);
    int i = 0;
    char *rec = tbl + 8;
    for (;;) {
        if ((rec[-2] & 1) != 0 && strcmp(name, rec) == 0)
            return (cMultiFrameTexture *)(tbl + i * 0x194);
        i++;
        rec += 0x194;
        if (i >= 0x20) {          // `>= 0x20`, not `> 0x1f`: the OG tests `cmp 32; jl`, not `cmp 31; jle`
            int j = 0;
            unsigned char *f = (unsigned char *)(tbl + 6);
            do {
                if ((*f & 1) == 0) {
                    // Single read-modify-write on the INDEXED address (`or byte ptr [edx+eax*4+6],3`),
                    // not a load/or/store through a cached slot pointer.
                    // No `slot` local: caching the record address lets MSVC route the `or` through it as
                    // load/or/store. Re-derive `tbl + j*0x194` at EVERY use, as the OG does.
                    *(unsigned char *)(tbl + j * 0x194 + 6) |= 3;
                    ((cMFTexClaim *)(tbl + j * 0x194))->SetName(name);
                    if (flush != 0)
                        ((cMFTexClaim *)(tbl + j * 0x194))->FlushLoad();
                    return (cMultiFrameTexture *)(tbl + j * 0x194);
                }
                j++;
                f += 0x194;
            } while (j < 0x20);
            return 0;
        }
    }
}

// cRenderer::UpdateResources()  (OG 0x004c0910, 0x8c bytes; PS2 0x0020f0e0) — pump the renderer's two
// resource lists after a device change: first reset every entry of the release list (each entry POINTS AT
// a pointer to the object, so it is dereferenced twice before the vtable slot-2 call), then run every
// resource's optional hook @+0x54 twice over — mode 3 for the whole list, then mode 1 for the whole list
// (two separate passes, not one pass calling both). Body-confirmed vs PS2 0x20f0e0, whose list fields sit
// at +0x94/+0x98 and +0x9c/+0xa0 against the PC's +0x98/+0x9c and +0xa0/+0xa4 (the expected shift).
void cRenderer::UpdateResources()
{
    int i;

    for (i = 0; i < releaseCount; i++)
        (*(cTexResetable **)releaseList[i])->Reset();

    for (i = 0; i < resourceCount; i++) {
        cTexResource *r = resourceList[i];
        if (r->hook != 0)
            r->hook(r, 3);
    }

    for (i = 0; i < resourceCount; i++) {
        cTexResource *r = resourceList[i];
        if (r->hook != 0)
            r->hook(r, 1);
    }
}

// cRenderer::UnloadMaterial(int)  (OG 0x004c1050, 0x78 bytes, `ret 4` at 0x004c10c5 then EIGHT `90`) --
// release one reference to material slot `mat`; on the last reference, drop it from the resource list and
// clear its in-use flag. Three early exits take no action at all: the sentinel index -1, a slot that is
// already free (flag @+0x58), and a refcount @+0x5a that is still non-zero after the decrement.
//
// **THE 0x5c STRIDE IS THE OG'S OWN STRENGTH REDUCTION, NOT A GUESS: `lea edx,[eax+eax*2]` / `shl edx,3` /
// `sub edx,eax` builds mat*23, and the `[base+edx*4]` addressing supplies the final *4 -- 23*4 = 0x5c,
// which is exactly the stride Renderer.h documents for the material array @+0x88.** cMaterial is opaque
// (forward-declared only), so the slot is reached by the same offset-cast idiom GetMaterial uses above.
//
// The resource-list removal is a SWAP-REMOVE: scan for the entry, and on a hit shrink the count and move
// the last element down into the hole.
//
// **THE COUNT IS HOISTED BUT THE LIST BASE IS NOT RE-READ EITHER -- both are loaded ONCE before the loop
// and the bottom test compares against the register, so both are locals here (contrast 35a, where the OG
// re-read two of three fields every iteration).**
//
// **THE SEARCH MUST BE A PLAIN `for` WITH A COMPILER-GENERATED GUARD, NOT A HAND-WRITTEN
// `if (count > 0) do {...} while (i < count);`.** The OG's own shape is a `test edx,edx`/`jle` guard in
// front of a bottom-tested loop -- which is what /O2 makes of a `for` -- and spelling that guard by hand
// gives base's optimiser a join it rotates around: it duplicates the found-compare to the loop bottom and
// makes FOUND the fall-through, where the OG's fall-through is NOT-FOUND (`cmp`/`jz` forward, out of line).
// The hand-written form scores 44.9 with control flow 77.8; the `for` scores 76.1 at control flow 100.0
// and 46 instructions against 46. Diagnosed by the documented backend triage: under `pack`/`pack5` the
// hand-written form already reached control flow 100.0, which is the signature of a loop-rotation
// SOURCE-SHAPE floor rather than a register-allocation one (35e read this residual as EDI-vs-EDX
// allocation and was wrong).
//
// **RESIDUAL (76.1): the OG holds the count in EDX and the index in EAX; ours has them the other way
// round, and the OG duplicates the three-instruction exit tail that ours emits once. Swapping the local
// DECLARATION ORDER changes nothing at all (identical diff composition), so that is not the lever.**
void cRenderer::UnloadMaterial(int mat)
{
    if (mat == -1)
        return;

    char *m = (char *)(*(int *)((char *)this + 0x88) + mat * 0x5c);
    if (*(unsigned char *)(m + 0x58) == 0)
        return;
    if (--*(unsigned short *)(m + 0x5a) != 0)
        return;

    if (*(unsigned char *)(m + 0x4c) != 0) {
        int count = resourceCount;
        cTexResource **p = resourceList;
        int i;
        for (i = 0; i < count; i++) {
            if ((char *)*p == m) {
                count--;
                resourceCount = count;
                resourceList[i] = resourceList[count];
                break;
            }
            p++;
        }
    }
    *(unsigned char *)(m + 0x58) = 0;
}

// cRenderer::UnregisterMaterialAnimator(int (*)(cMaterial*, int))  (OG 0x004c1150, 0x86 bytes;
// PS2 0x00210070) — drop a registered material animator: scan the animator table @+0xa8 (count @+0xac,
// stride 0xc) for the callback; if it is not there, return. Otherwise look up the material that entry
// names (GetMaterial on the entry's name field @+4) and, if it exists, clear its animator slot; then
// shrink the table by one and, unless the removed entry was already last, move the last entry down into
// the hole (a whole-struct 3-dword copy). Body-confirmed vs PS2 0x210070 — note the PS2 INLINES both the
// material lookup (a strcmp scan over 0x7c materials) and the slot clear, where the PC calls out to
// GetMaterial 0x004c06f0 and 0x004c06a0; the PC's extracted helpers are why the bodies differ up top.
void cRenderer::UnregisterMaterialAnimator(cMaterialAnimator fn)
{
    int count = animatorCount;
    int i = 0;
    if (count <= 0)
        return;

    // The NOT-FOUND path is the fall-through: the OG emits `jz found` then `cmp esi,ecx / jl loop`
    // and drops straight into the return. A `while (...) { if (i >= count) return; }` inverts it to jge.
    sMatAnimEntry *e = animators;
    do {
        if (e->animator == fn)
            goto found;
        i++;
        e++;
    } while (i < count);
    return;

found:
    cMaterial *m = GetMaterial(animators[i].name);
    if (m != 0)
        ((cMaterialAnimSlot *)m)->ClearAnimator(fn);

    int last = animatorCount - 1;
    animatorCount = last;
    if (i < last)
        animators[i] = animators[last];
}
