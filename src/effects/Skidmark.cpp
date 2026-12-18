// Skidmark.cpp — cEffectSkidmarks. PS2 twin Skidmark.cpp / cEffectSkidmarks. Backend base.

#include "Skidmark.h"
#include "Textures.h"   // cMaterial (props.m_blendMode @+0x48) -- RenderDirectly's cork-furrow pass
#include "MathsConstants.h"

// IsPower2(int)  (OG 0x0047a2b0, 0x20 bytes) -- strip the trailing zero bits; a power of two leaves at most
// bit 0. Zero counts as a power of two.
int IsPower2(int value)
{
    if (value == 0)
        return 1;
    while ((value & 1) == 0)
        value >>= 1;
    return (value & ~1) == 0;
}

// cEffectSkidmarks::Update()  (OG 0x0047a8d0, vtable slot 1; PS2 cEffectSkidmarks::Update) -- advance the tick
// counter and report success. PS2 body identical (field +0x30).
int cEffectSkidmarks::Update()
{
    frame++;
    return 1;
}

// cEffectSkidmarks::Render()  (OG 0x0047a8e0, 0x32 bytes; vtable slot 2 -- ALREADY NAMED by this header's own
// vtable map at 0x00533100, re-confirmed from .rdata and the PS2 order; PS2 `Render__16cEffectSkidmarksFv`
// 0x2fb3e0, 0x50) -- when the render group at +0x1c holds anything, dispatch the effect batch through the
// render context (cRenderer+0x7c) vtable slot 0.
//
// SAME FAMILY as cEffectSparkles::Render / cFireWork::Render / cGeyserObject::Render, but the FOURTH
// DrawBatch argument is neither 0 (Sparkles) nor a GetZOrder call (FireWork, Geyser): it is computed from
// the render context itself as `(field1c - 1) << field14`. The context is read ONCE into a local -- it is
// used for the shift operands AND as the call receiver, which is the "global read >1x = a LOCAL" lever.
//
// **THE GUARD DEREFERENCES A POINTER**: +0x1c is not a count, it is a POINTER whose FIRST field is an
// `unsigned short` count -- `mov eax,[esi+0x1c]` then `cmp word ptr [eax],0`. The `jbe` (not `jle`) is what
// makes the count UNSIGNED. **THE +0x1c FIELD IS STILL UNNAMED** -- it sits inside `pad1c` and is reached
// by a base cast here rather than invented into the struct; the class already owns a cRenderGroup-shaped
// relationship (see sSkidQuad::SetQuad(cRenderGroup*) in the oracle) but that is NOT attested for THIS
// slot, so no name is claimed.
//
// EXTENT: THREE bytes of 0x90 leading filler (Update ends 0x0047a8dd, entry is 0x0047a8e0); ends `c3` at
// +0x31. **THIS FUNCTION SHARES ITS HOLE WITH RenderDirectly at 0x0047a920** -- see the 39u hazard note.
//
// **NOT BYTE-MATCHED: REGISTER-ALLOCATION FLOOR (39v). 46.8% skeleton, 100% CONTROL FLOW, 22 insns vs 25.**
// The logic is right and the shape is right; only the register assignment differs. The OG parks `this` in
// callee-saved ESI from the first instruction (`push esi` / `mov esi,ecx`) and keeps a SECOND copy of the
// render context in EDX for the call receiver -- three instructions ours does not emit, because ours keeps
// `this` in volatile EDX and uses EAX directly.
// **THREE SOURCE SPELLINGS WERE MEASURED AND ALL THREE COMPILE TO THE IDENTICAL 22 INSTRUCTIONS**: (1) the
// nested 4th-argument expression below, (2) a named `int v` for the shift result, (3) fully nested with no
// local at all. VC6 normalises all three, so this is NOT the "named local vs nested" lever that
// cGeyserObject::Render turns on. **ALL FIVE BACKENDS (base/sp5/pack/pack5/rtm) give the same 46.8%** --
// by the standing triage rule, pack failing to help means a DEEP REGISTER-ALLOCATION floor, not a
// loop-rotation or source-shape one. Row is REIMPLEMENTED with NO golden. Do not re-chase it with another
// argument spelling; the next thing to try is a different EXPRESSION for the guard or a differently-typed
// +0x1c member, which changes what is live across the branch.
void cEffectSkidmarks::Render()
{
    if (m_renderGroup->f0 > 0) {
        sRenderContext *d = gpRenderer->device;
        d->DrawBatch(4, 0, this, (d->field1c - 1) << d->field14);
    }
}

// cEffectSkidmarks::RenderDirectly(void *)  (OG 0x0047a920, 0x6f bytes; vtable slot 3, and the header's
// vtable map at 0x00533100 already named it). FOURTEEN bytes of 0x90 leading filler (Render ends
// 0x0047a912); ends `c2 04 00` at +0x6c, so the CODE EXTENT is 0x6f. Ownership by CONTAINMENT: Render
// 0x0047a8e0 and GetTextureAspectRatio 0x0047a990 bracket it, both rows of this file.
//
// Draw the trail twice for the CORK-FURROW flavour only: open the pass (renderer slot 13), draw the group
// at +0x1c, and then -- if `type == 1` -- fetch that group's material by its `short` id at +4, force the
// material's blend field @+0x48 to 2, swap the group's `short` @+0x20 to the +0x28 value, draw again, and
// restore both (@+0x48 back to 6, @+0x20 back to the +0x24 value). The second pass is what gives cork
// furrows their doubled look; skid (0) and ice-cracks (2) fall straight through.
//
// **THE ctx ARGUMENT IS ACCEPTED AND NEVER READ** -- the fourth in-tree RenderDirectly to do that.
// **+0x1c, +0x24 and +0x28 SIT INSIDE `pad1c` AND ARE REACHED BY A BASE CAST**, exactly as Render() does
// for +0x1c: the spine struct is not reshaped for one function. **THE OG RE-READS [esi+0x1c] AT EVERY USE**
// (four times), so the source re-derives it each time rather than caching a local -- the member-re-read
// lever. `movsx` on the +4 id is what makes it a SIGNED short.
//

void cEffectSkidmarks::RenderDirectly(void *ctx)
{
    gpRenderer->SetNoWorldMatrix();                   // slot 13 (+0x34)
    gpRenderer->ProcessAndRenderGeometry(*m_renderGroup);   // slot 19 (+0x4c)

    if (type == 1) {
        cMaterial *mat = gpRenderer->GetMaterial((int)(short)m_renderGroup->f4);
        mat->props.m_blendMode = 2;
        int on = m_texture2;
        m_renderGroup->m_textureBlends.m_blends[0].m_state.m_texture = (short)on;
        gpRenderer->ProcessAndRenderGeometry(*m_renderGroup);   // slot 19 (+0x4c)
        mat->props.m_blendMode = 6;
        int off = m_texture;
        m_renderGroup->m_textureBlends.m_blends[0].m_state.m_texture = (short)off;
    }
}

// cEffectSkidmarks::IsInitialised()  (OG 0x0047a9b0; PS2 cEffectSkidmarks::IsInitialised const) -- initialised
// once the quad BUFFER has been allocated (field +0x4 != 0). PS2 body identical.
int cEffectSkidmarks::IsInitialised() const
{
    return quads != 0;
}

// cEffectSkidmarks::GetNewQuadIndex()  (OG 0x0047a770; PS2 cEffectSkidmarks::GetNewQuadIndex) -- hand out the
// next ring-buffer quad slot: return the current cursor masked to the ring size, then advance the cursor. PS2
// body identical (cursor +0xc, mask +0x18).
unsigned int cEffectSkidmarks::GetNewQuadIndex()
{
    return indexMask & writeIndex++;
}

// cEffectSkidmarks::GetTextureAspectRatio()  (OG 0x0047a990; PS2 cEffectSkidmarks::GetTextureAspectRatio const)
// -- skid (0) and cork-furrow (1) trails use a 4:1 texture; ice-cracks (2) and anything else use 1:1.
// REIMPLEMENTED floor (functionally exact, 52.6%): the OG lowers the {0,1}->4.0f / else->1.0f dispatch as a
// per-value `sub eax,0 / jz / dec / jz / dec` cascade (case 2 folded into default, leaving a dead dec). VC6
// instead emits a RANGE check for the contiguous {0,1} cases (`test eax; jl def; cmp eax,1; jg def; fld`), and
// jump-tables the explicit 3-case form. RE-TESTED 2026-07-25 with the sparse-switch lever (which cracked the
// 0/8 SetShotParameters switch) -- it does NOT help here: contiguous case values force VC6's range-check, not
// the OG's decrement cascade. Genuine switch-lowering floor -- not blessed.
float cEffectSkidmarks::GetTextureAspectRatio() const
{
    switch (type) {
    case 0:
    case 1:
        return 4.0f;
    default:
        return 1.0f;
    }
}

// cEffectSkidmarks::Shutdown()  (OG 0x0047a6d0, 0x95 bytes; vtable slot 4; PS2 0x002faf50) — assert the effect
// is still live, tear down + free its render group (@+0x1c), unload the trail textures per trail-type (@+0x2c:
// type 1 uses two textures @+0x28/+0x24, types 0/2 just @+0x24), free the material (@+0x20), and delete the
// quad buffer (@+0x4). PS2 shape: `delete m_renderGroup` and one case per type, each unloading its own
// textures; VC6 tail-merges the identical case bodies into the OG layout (the old shared-tail goto was the floor).
void cEffectSkidmarks::Shutdown()
{
    if (!IsInitialised())
        FatalError(g_skidmarkShutMsg);
    delete m_renderGroup;
    m_renderGroup = 0;
    switch (type) {
    case 0:
        gpRenderer->UnloadTexture(m_texture, 1);
        break;
    case 1:
        gpRenderer->UnloadTexture(m_texture2, 1);
        gpRenderer->UnloadTexture(m_texture, 1);
        break;
    case 2:
        gpRenderer->UnloadTexture(m_texture, 1);
        break;
    }
    gpRenderer->UnloadMaterial(m_material);
    operator delete(quads);
    quads = 0;
}

// cEffectSkidmarks::StartSkidmark(float, const Vector&, const Vector&, const cBGRA&)
// (OG 0x0047a780, 0x8f bytes; PS2 0x002fb050) — begin a new skidmark quad. Reuse the first free slot
// (the in-use word is @quad+0x44) if there is one; otherwise append at the end when the buffer still has
// room (@+0x14), bumping the live count. Returns the slot index, or -1 when the buffer is full.
// The PS2 DUPLICATES the whole 0x50-byte field-fill inline in both arms (which is why it is 468 bytes
// against this 143); the PC extracted it into 0x00479f30, a __thiscall on the SLOT taking the four
// arguments plus the owning effect. That helper has no PS2 name and stays declared-only.
int cEffectSkidmarks::StartSkidmark(float t, const Vector &a, const Vector &b, const cBGRA &c)
{
    int count = quadCount;
    int i = 0;
    if (count > 0) {
        sSkidQuad *q = quads;
        do {
            if (q->inUse == 0) {
                quads[i].Fill(t, a, b, c, this);
                return i;
            }
            i++;
            q++;
        } while (i < count);
    }

    if (count >= quadCapacity)
        return -1;

    quads[count].Fill(t, a, b, c, this);
    quadCount = quadCount + 1;
    return count;
}

// --- AddSkidmark support ------------------------------------------------------------------------
// Two CAST-ONLY views for callees this TU dispatches but nothing declares. Both add no member,
// so no layout moves and no header changes -- the gate stays this directory.
//
// The 0x64-byte stack local is a **cWheelTrack**: LR2.MAP names that class in Skidmark.cpp
// (__ct__11cWheelTrackFv, CalculateDirections, GenerateStrip) and `sub esp,0x64` is exactly one of them.
// The OG never calls its ctor here, so it is modelled as plain storage -- giving it a constructor would
// emit one.
struct sWheelTrackBuf { char pad[0x64]; };

// 0x0047a000, a __thiscall on the QUAD taking (cWheelTrack*, a, b, c, owner) -- the same shape as the
// already-modelled sSkidQuad::Fill 0x00479f30, whose first argument is a float where this one's is the
// track. POSITIONAL NAME, and deliberately not `GenerateStrip`: LR2.MAP does carry
// GenerateStrip__11cWheelTrackFR9sSkidQuadRC6VectorRC6VectorRC5cBGRAP16cEffectSkidmarks with exactly
// these five parameter types -- but with THE ROLES SWAPPED (its `this` is the cWheelTrack and its first
// argument the sSkidQuad&, while here `this` is the quad and the track is the argument). Same cast of
// characters, different receiver; that is a candidate, not an identification.
struct sSkidQuadFn { int Fn47a000(sWheelTrackBuf *track, const Vector &a, const Vector &b,
                                  const cBGRA &c, cEffectSkidmarks *owner); };
// 0x00479bc0, a __thiscall on the TRACK taking the +0x1c pointer. Unnamed in the oracle.
struct sWheelTrackFn { int Fn479bc0(void *p); };

// cEffectSkidmarks::GetNumRingQuads()  (OG 0x0047a810, 0xd; the PS2 has no such function, name [inferred])
int cEffectSkidmarks::GetNumRingQuads()
{
    int n = writeIndex;
    if (n > m_ringQuads)
        n = m_ringQuads;
    return n;
}

// cEffectSkidmarks::AddSkidmark(int, const Vector&, const Vector&, const cBGRA&)
// (OG 0x0047a820, 0x77 bytes; PS2 AddSkidmark__16cEffectSkidmarksFiRC6VectorRC6VectorRC5cBGRA) --
// extend an EXISTING trail rather than starting one. Bails out entirely below detail level 6 or on a
// negative handle; otherwise builds the strip for slot `handle` into a stack cWheelTrack, and on success
// stamps two 16-bit counts derived from the clamped ring cursor into the object at +0x1c.
// **SIGNATURE NOW ORACLE-ATTESTED** -- Skidmark.h had it marked [SIGNATURE FROM THE CALL SITE ONLY].
// The +0x1c pointer is RE-READ for each of the two stores, so it is not cached in a local.
void cEffectSkidmarks::AddSkidmark(int handle, const Vector &a, const Vector &b, const cBGRA &c)
{
    sWheelTrackBuf track;

    if (gpRenderer->m_detailLevel > 5 && handle >= 0) {
        if (((sSkidQuadFn *)&quads[handle])->Fn47a000(&track, a, b, c, this) != 0) {
            if (((sWheelTrackFn *)&track)->Fn479bc0(m_renderGroup) != 0) {
                int n = GetNumRingQuads();
                m_renderGroup->f0 = (unsigned short)(n + n);
                m_renderGroup->f2 = (unsigned short)(n * 4);
            }
        }
    }
}

// --- Reset support ---------------------------------------------------------------------------
// cEffectSkidmarks::Reset drives a device-ish object reached as *(*(this+0x1c) + 0xc): the render-group
// pointer at +0x1c carries, at its own +0xc, a pointer to something with a vtable of AT LEAST 37 slots.
// The oracle names neither that object nor any of the slots this body uses, so this is a TU-LOCAL
// placeholder-virtual view (the standing pattern -- the retired cRendererSkidVT was one). Every slot number below
// is BYTE OFFSET / 4 read straight off the OG bytes (`call dword ptr [EDX+0x78]` == slot 30); none is
// inferred from a vtable length or a mangled name.
//
// The three out-parameters are TEMPORARIES bound to const references, which is what the OG bytes prove:
// it pushes the address of a frame temporary, MOVES THE RECEIVER INTO ECX, and only THEN writes the
// zero pattern, then calls (0x0047a36d-0x0047a38c). A zeroing default ctor spelled that way reproduces
// the order exactly; a plain local assigned before the call does NOT (measured: it zeroes first, and with
// int members it zeroes through a register `mov [x],ebx` instead of the OG's 8-byte
// `mov dword ptr [x],0`). Hence the float spelling below -- the store WIDTHS are evidence:
//   +0x18 temp: three 8-byte immediate-zero dword stores  -> 3 floats
//   +0x0c temp: four 1-byte stores of BL                  -> 4 unsigned chars
//   +0x10 temp: two 8-byte immediate-zero dword stores    -> 2 floats
// Types and names are [INFERRED] from those widths; no oracle name exists for any of the three.
struct sResetVec3 { sResetVec3() { x = 0.0f; y = 0.0f; z = 0.0f; } float x, y, z; };
struct sResetBGRA { sResetBGRA() { b = 0; g = 0; r = 0; a = 0; } unsigned char b, g, r, a; };
struct sResetUV2  { sResetUV2()  { u = 0.0f; v = 0.0f; } float u, v; };

struct sSkidResetTarget {
    virtual void s0();                                   // +0x00
    virtual int  s1(int a, int b, int c, int d);         // +0x04  the OG compares the result with 1
    virtual void s2(int a);                              // +0x08
    virtual void s3();  virtual void s4();  virtual void s5();  virtual void s6();
    virtual void s7();  virtual void s8();  virtual void s9();  virtual void s10();
    virtual void s11(); virtual void s12(); virtual void s13(); virtual void s14();
    virtual void s15(); virtual void s16(); virtual void s17(); virtual void s18();
    virtual void s19(int a);                             // +0x4c
    virtual void s20();                                  // +0x50
    virtual void s21(); virtual void s22(); virtual void s23(); virtual void s24();
    virtual void s25(); virtual void s26(); virtual void s27(); virtual void s28();
    virtual void s29();
    virtual void s30(const sResetVec3 &v);               // +0x78
    virtual void s31(); virtual void s32(); virtual void s33();
    virtual void s34(const sResetBGRA &c);               // +0x88
    virtual void s35();
    virtual void s36(int a, const sResetUV2 &u);         // +0x90
};

// cEffectSkidmarks::Reset()  (OG 0x0047a330, 0xb8 bytes; PS2 Reset__16cEffectSkidmarksFv 0x002FAA70,
// 0x12c) -- clear the live-quad count and the ring cursor, then ask the device behind the render group
// for a write of (0, count*4, 1, 0); on a 1 answer, open it, replay count*4 VERTICES (field +0x10 is a
// QUAD count -- BOTH platforms multiply it by four) as slot30(pos)/slot34(color)/slot36(0,uv) followed
// by slot20(), and close with slot2(1). PS2 body is the same shape; its vcall displacements are PC + 8
// for slots 1/2/19/20 but PC + 4 for 30/34/36, i.e. the two vtables differ by one slot in that range
// (the documented PC/PS2 vtable-length caveat -- mapped by ADDRESS, not by length).
// The loop counter is UNUSED in the body, which is why VC6 counts DOWN in a register
// (`cmp edi,ebx / jle` guard, `dec edi / jnz` tail) while the PS2 counts up -- same `for`.
// The +0x10 and +0x1c slots sit inside pad10/pad1c and are reached by a base cast, exactly as
// Render()/RenderDirectly() do; the spine struct is not reshaped for one function.
void cEffectSkidmarks::Reset()
{
    cRenderGroup *rg = m_renderGroup;
    int quads = m_ringQuads;
    quadCount = 0;
    writeIndex = 0;
    sSkidResetTarget *t = (sSkidResetTarget *)rg->fc;
    int verts = quads * 4;

    if (t->s1(0, verts, 1, 0) == 1) {
        t->s19(0);
        for (int i = 0; i < verts; i++) {
            t->s30(sResetVec3());
            t->s34(sResetBGRA());
            t->s36(0, sResetUV2());
            t->s20();
        }
        t->s2(1);
    }
}

// cEffectSkidmarks::CloseSkidmark(int&)  (OG 0x0047a8a0; PS2 0x002fb330) -- end a trail and drop the
// caller's handle.
void cEffectSkidmarks::CloseSkidmark(int &handle)
{
    if (handle >= 0) {
        quads[handle].Close();
        handle = -1;
    }
}

// PC 0x0047a2d0, PS2 0x002fa9b0.
cEffectSkidmarks::cEffectSkidmarks(int trailType, int maxQuads, int growth)
{
    type = trailType;
    frame = 0;
    quadCapacity = growth;
    quadCount = 0;
    writeIndex = 0;
    m_ringQuads = maxQuads;
    indexMask = maxQuads - 1;
    quads = 0;
    m_renderGroup = 0;
    if (!IsPower2(maxQuads))
        FatalError("MaxQuads in Skidmark should be power of 2.");
}

// cWheelTrack::cWheelTrack()  (OG 0x00479e80, 0xa6 bytes; PS2 0x002fa650) -- zero every field, in member
// order (the PS2 runs the empty Vector array ctor first, then the body).
cWheelTrack::cWheelTrack()
{
    m_numPoints = 0;
    m_points[0] = Vector(0.0f, 0.0f, 0.0f);
    m_points[1] = Vector(0.0f, 0.0f, 0.0f);
    m_colour = cBGRA(0, 0, 0, 0);
    m_dirA = Vector(0.0f, 0.0f, 0.0f);
    m_dirB = Vector(0.0f, 0.0f, 0.0f);
    m_dirC = Vector(0.0f, 0.0f, 0.0f);
    m_44 = 0;
    m_48 = 0;
    m_4c = 0;
}
