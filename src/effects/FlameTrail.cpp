// Flame Trail.cpp — cEffectFlameTrails (car flame-trail particle effect). PS2 twin Flame Trail.cpp /
// cEffectFlameTrails. Backend base. Created by cEffectsManager::InitialiseObject (+0x88, new 0x4440).

#include <math.h>
#include "FlameTrail.h"
#include "PoolConstants.h"

// cEffectRenderer base subobject init (inlined into the derived ctor): install the base vtable, clear field4,
// buffer-init the 32 trail records, clear field4428. Forceinline places this member-init BETWEEN the two
// vtable stores so the base store stays live (same lever as cWorldRain/cWorldSnow).
cEffectRenderer::cEffectRenderer()
{
    field4 = 0;
    for (int i = 0; i < 32; i++)
        ArrayConstruct(&trails[i], 0x20, 0x10, TrivialElementCtor);
    primitive = 0;
}

// cEffectFlameTrails::cEffectFlameTrails()  (OG 0x00475c90; PS2 __ct__18cEffectFlameTrails) -- base-construct
// then install the cEffectFlameTrails vtable.
cEffectFlameTrails::cEffectFlameTrails()
{
}

// cEffectFlameTrails::Render()  (OG 0x004761e0, vtable slot 2; PS2 cEffectFlameTrails::Render) -- when any trail
// record is live (field4 > 0), dispatch the trail batch through the renderer's context (cRenderer+0x7c) slot 0,
// with a fold mask ((field1c-1) << field14) - 1 derived from the context.
// REIMPLEMENTED floor (functionally equivalent, ~53% reg-normalized, CF 100%): the OG spills this/mask/vtable
// into 3 callee-saved regs (esi/ebx/edi); our source shape lets MSVC allocate leaner (fewer saves). No vendored
// backend (base/sp5/pack/pack5/rtm) reproduces the OG's heavier allocation -- a source-shape floor, not blessed.
void cEffectFlameTrails::Render()
{
    if (field4 > 0) {
        sRenderContext *dev = gpRenderer->device;
        dev->DrawBatch(4, 0, this, ((dev->field1c - 1) << dev->field14) - 1);
    }
}

// cEffectFlameTrails::Shutdown()  (OG 0x00475fe0, vtable slot 4; PS2 cEffectFlameTrails::Shutdown) -- release
// all render resources the paired Initialise (slot 0, 0x00475ce0) acquired: destroy + free the +0x4428 trail
// geometry primitive, unload the 8 flame textures high->low, then free the trail material. Uses the renderer
// singleton gpRenderer (0x00549dfc).
void cEffectFlameTrails::Shutdown()
{
    sRenderPrimitive *prim = primitive;
    if (prim) {
        prim->Teardown();
        ::operator delete(prim);
        primitive = 0;
    }
    int *p = &textures[7];
    int n = 8;
    do {
        gpRenderer->UnloadTexture(*p, 1);
        p--;
    } while (--n);
    gpRenderer->UnloadMaterial(material);
}

// cAtomPhysics::PhysicsDeltaMS — the per-tick physics delta in ms (global @0x00579114).
extern float PhysicsDeltaMS;
// The two time-scale factors are SEPARATE pooled floats in the OG (two fmuls, not folded). Our VC6 folds
// literals into one constant, so reference them as externs to force the two `fmul [mem]`. Values from the
// PS2 source `PhysicsDeltaMS / 80.0 * 65536.0`: kFlameInv80 = 1/80 (@0x531680), kFlame65536 = 65536 (@0x5325a4).
extern const float kFlameInv80;
extern const float kFlame65536;

// cEffectFlameTrails::Reset()  (OG 0x00476040, 0x49; PS2 Reset__18cEffectFlameTrailsFv 0x35a340) — reset the
// trail run state: clear the run flag (+4) and counters (+0x4430/+0x443c), seed the step budget (+0x4438 =
// 0x80000), and set the per-tick advance (+0x4434) = round(PhysicsDeltaMS/80 * 65536).
void cEffectFlameTrails::Reset()
{
    field4 = 0;
    field4430 = 0;
    float v = PhysicsDeltaMS * kFlameInv80 * kFlame65536;
    int i;
    __asm { fld v      // OG float->int is an inline-asm fld/fistp (round-to-nearest), not __ftol
            fistp i }
    field4438 = 0x80000;
    field4434 = i;
    field443c = 0;
}

// Out-of-line so the vtable (and the ctor's vtable-pointer stores) are emitted; not a byte-match target.
void cEffectFlameTrails::RenderDirectly(void *pView) { (void)pView; }

// ---------------------------------------------------------------------------------------------
// TU-LOCAL CAST-ONLY VIEW. 0x00476a90 is a fourth cEffectFlameTrails member that is UNROWED and
// DECLARED NOWHERE -- adding it to FlameTrail.h would pay that header's (large) closure for one call,
// so it is reached through a flat view instead. POSITIONAL NAME: nothing attests it. Its arity and
// argument types come from the call site alone (`ret 0x10` on a __thiscall, arguments pushed
// pos/dir/half/trail). It appends the new point to an existing trail record -- the arm DropTrail takes
// when the emitter has NOT moved far enough to warrant a fresh trail.
struct cFlameTrailAppend {
    void Fn476a90(Vector &pos, Vector &dir, int half, sFlameTrail *tr);
};

// cEffectFlameTrails::DropTrail(Vector&, Vector&, cAtomPhysics*, int)  (OG 0x004766c0, 0xfc bytes;
// PS2 DropTrail__18cEffectFlameTrailsFR6VectorR6VectorP12cAtomPhysicsi @0x35acf0) -- the per-frame
// entry point: find this emitter's live trail and either extend it, cap it, or start a new one.
//
// Search the live records for one whose owner is this cAtomPhysics. If there is none, start a fresh
// trail. If there is one, measure from its LAST point: past 25.0 units the trail is closed (mode 2) and
// a new one started from scratch; at the 16-point cap it is closed and a new one started CONTINUING it;
// otherwise the point is appended in place.
//
// SHAPES PINNED FROM THE LISTING:
//  (1) +0x443c IS SET FIRST, before anything else in the body.
//  (2) THE MATCH TEST IS A `&&`: `cmp [edx+0x200],1` / `jnz <increment>` then `cmp [edx+0x214],ebx` /
//      `jz <found>` -- both failures fall through to the SAME increment, which is the 41x signature.
//  (3) THE 25.0f COMPARE IS THE CinematicOperator/ExplosionScreenFlash REGISTER-SQUARING RUN, COPIED
//      VERBATIM: `fld st(0)` / `fmul st,st(1)` / `fld st(2)` / `fmul st,st(3)` / `faddp` / `fld st(3)`
//      / `fmul st,st(4)` / `faddp`. Summation order dz, dy, dx. There is NO sqrt -- the squared length
//      is compared directly, so the threshold is 25.0f (0x00532f1c = 0x41c80000), i.e. 5 units.
//  (4) `test ah,0x41` after the `fcomp` is C0|C3, so `jnz` means NOT GREATER -- the FALL-THROUGH arm is
//      the "too far, close it and start over" one.
//  (5) THE POSITION IS COPIED BY VALUE into three stack slots by INTEGER moves (28c/28e), with the
//      16-bit count load SCHEDULED between the second and third -- scheduling, not source order.
//  (6) The point array is stride 0x20 from the record base and the count is a WORD at +0x204, so the
//      last point is `tr + cnt * 0x20 - 0x20`; the OG spells that `shl eax,5` + `[eax+edx-0x20]`.
//  (7) THE POINTER ADVANCE BELONGS IN THE for-HEADER, NOT AT THE END OF THE BODY. Written as a
//      trailing `tr += 0x220;` the whole function was 98.8%% with exactly one instruction misplaced
//      (`add edx,544` emitted BEFORE `inc eax` instead of after). `for (i = 0; i < n; i++, tr += 0x220)`
//      puts the counter first and took it to 100%%. The comma operator's order is the emitted order.
void cEffectFlameTrails::DropTrail(Vector &pos, Vector &dir, cAtomPhysics *phys, int half)
{
    field443c = 1;
    char *tr = (char *)trails;
    int n = field4;
    for (int i = 0; i < n; i++, tr += 0x220) {
        if (*(int *)(tr + 0x200) == 1 && *(cAtomPhysics **)(tr + 0x214) == phys) {
            Vector p = pos;
            short cnt = *(short *)(tr + 0x204);
            float *last = (float *)(tr + cnt * 0x20 - 0x20);
            float dx = p.x - last[0];
            float dy = p.y - last[1];
            float dz = p.z - last[2];
            if (dz * dz + dy * dy + dx * dx > 25.0f) {
                *(int *)(tr + 0x200) = 2;
                break;
            }
            if (cnt == 0x10) {
                *(int *)(tr + 0x200) = 2;
                StartANewTrail(pos, dir, phys, half, (sFlameTrail *)tr);
                return;
            }
            ((cFlameTrailAppend *)this)->Fn476a90(pos, dir, half, (sFlameTrail *)tr);
            return;
        }
    }
    StartANewTrail(pos, dir, phys, half, 0);
}

// cEffectFlameTrails::StartANewTrail(Vector&, Vector&, cAtomPhysics*, int, sFlameTrail*)
// (OG 0x004767c0, 0x2c8 bytes; PS2 @0x35adf0) -- body-confirmed against the twin.
//
// Claim the next free trail slot (32 max) and seed it. A trail is an array of points at stride 0x20
// (position, length, ..., width) with its point COUNT at +0x204 and its mode at +0x206.
//
// When `prev` is null this is a fresh trail: one point at `pos`, zero length. When `prev` is given the new
// trail CONTINUES it -- the previous trail's last point is copied in as point 0 and the new position
// becomes point 1, so the two join seamlessly. The continuation also inherits the previous trail's texture
// UV and advances it by 0.25/0.05 per point along that trail, wrapping the U with fmod(u, 1.0).
//
// A continuation is CAPPED at 3.0 units: a longer gap is clamped back along the direction and the
// remainder handed to DropTrail, which starts yet another trail -- that is how a fast-moving emitter still
// produces evenly-spaced segments instead of one long stretched quad.
void cEffectFlameTrails::StartANewTrail(Vector &pos, Vector &dir, cAtomPhysics *phys, int half,
                                        sFlameTrail *prev)
{
    char *t = (char *)this;
    int n = *(int *)(t + 4);
    if (n == 0x20)
        return;

    char *tr = (char *)&trails[n];
    *(int *)(t + 4) = n + 1;
    *(int *)(tr + 0x200) = 1;
    *(unsigned short *)(tr + 0x206) = (unsigned short)((half != 1) + 1);
    *(cAtomPhysics **)(tr + 0x214) = phys;
    *(float *)(tr + 0x208) = 0.0f;
    *(float *)(tr + 0x20c) = 0.0f;
    *(float *)(tr + 0x210) = 0.0f;
    *(sFlameTrail **)(tr + 0x218) = prev;
    *(float *)(tr + 0x21c) = 0.0f;

    float *pt = (float *)tr;
    if (prev != 0) {
        char *pv = (char *)prev;
        pt = (float *)(tr + 0x20);
        *(float *)(tr + 0x208) = *(float *)(pv + 0x200);
        *(float *)(tr + 0x20c) = *(float *)(pv + 0x204);
        *(char **)(pv + 0x214) = tr;
        int i = 1;
        if (1 < *(short *)(pv + 0x1fc)) {
            float *q = (float *)(pv + 0x24);
            do {
                i++;
                *(float *)(tr + 0x208) = g_pt25_532f34 * *q + *(float *)(tr + 0x208);
                *(float *)(tr + 0x20c) = g_pt05_532f38 * *q + *(float *)(tr + 0x20c);
                q = q + 8;
            } while (i < *(short *)(pv + 0x1fc));
        }
        *(float *)(tr + 0x208) = (float)fmod(*(float *)(tr + 0x208), 1.0);
    }

    pt[0] = ((float *)&pos)[0];
    pt[1] = ((float *)&pos)[1];
    pt[2] = ((float *)&pos)[2];
    pt[7] = g_three532f14;
    if (half != 0)
        pt[7] = pt[7] * g_half52f408;

    if (prev != 0) {
        char *pv = (char *)prev;
        *(unsigned short *)(tr + 0x204) = 2;
        float *last = (float *)(pv + (*(short *)(pv + 0x1fc) - 1) * 0x20);
        float *src = last;
        float *dst = (float *)tr;
        for (int k = 8; k != 0; k--) {
            *dst = *src;
            src++;
            dst++;
        }
        // dx/dy/dz ARE one Vector in the source: the twin passes the same three slots to
        // IsFlameVertical and then squares them for the length. A separate temporary costs a frame slot.
        Vector d;
        d.x = ((float *)&pos)[0] - last[0];
        d.y = ((float *)&pos)[1] - last[1];
        d.z = ((float *)&pos)[2] - last[2];
        if (IsFlameVertical(d) == 1) {
            *(int *)(t + 4) = *(int *)(t + 4) - 1;
            return;
        }
        float len = (float)sqrt(d.z * d.z + d.x * d.x + d.y * d.y);
        if (g_three532f18 < len) {
            len = g_three532f18 / len;
            float ly = last[1];
            float lz = last[2];
            pt[0] = len * d.x + last[0];
            pt[1] = d.y * len + ly;
            pt[2] = len * d.z + lz;
            pt[3] = g_three532f18;
            UpdateFlamePoint(dir, (sFlameTrail *)tr);
            DropTrail(pos, dir, phys, half);
            return;
        }
        pt[3] = len;
        UpdateFlamePoint(dir, (sFlameTrail *)tr);
        return;
    }
    *(unsigned short *)(tr + 0x204) = 1;
    pt[3] = 0.0f;
}
// cEffectFlameTrails::IsFlameVertical(Vector)  (OG 0x00476d40, 0x86 bytes / 39 insns; PS2
// IsFlameVertical__18cEffectFlameTrailsF6Vector @0x35b510, 0xF4 -- ratio 0.549) -- does this trail step
// point VERTICALLY?  True iff the delta is long enough AND its NORMALISED y is past 0.75:
//   len2 = d.y*d.y + d.z*d.z + d.x*d.x   (SUMMATION ORDER y, z, x -- 0x00476d40..0x00476d5a, NOT x first);
//   false when len2 is NOT > 1e-4f (0x0052fb5c), i.e. a step shorter than 0.01 units;
//   else normalise by 1/sqrt(len2) and answer |d.y| > 0.75f (0x0052f498).
// THE VECTOR ARRIVES BY VALUE (three pushed dwords; the `ret 0xC` cleans them) AND THE BODY HAS NO FRAME
// OF ITS OWN -- no push, no `sub esp` -- so the three ARGUMENT SLOTS are its only store: the normalisation
// happens IN PLACE at [ESP+4]/[ESP+8]/[ESP+0xc] (0x00476d77/7d/87) and the caller cannot observe it because
// the ret pops the block. Mutate the parameter; do not force MSVC to copy it.
// THE FIRST COMPARE IS `fcom` (NON-popping) BECAUSE len2 MUST SURVIVE ON THE FP STACK FOR THE `fsqrt`; the
// not-greater arm pays for that with the out-of-line `fstp st0` at 0x00476dbf. `test ah,0x41` is C0|C3, so
// `jnz` = NOT GREATER and the FALL-THROUGH is the normalise path. The second compare is `fcomp` (pop), so
// its arm needs no fixup and both false exits share `xor eax,eax / ret 0xC` at 0x00476dc1.
// THE TESTED COMPONENT IS COPIED OVER d.x FIRST (`fld d.y / fstp d.x` at 0x00476d91-95) and the absolute
// value is the INTEGER sign-bit clear through that same slot (`mov eax,[slot]` / `and eax,0x7fffffff` /
// `mov [slot],eax` at 0x00476d99-a2). `fabs()` would emit the one-byte x87 `fabs` and cannot match, and a
// single in-place `&=` expression is what collapses to a memory AND -- so the mask is spelled as a separate
// int local that is loaded, masked and stored back (same lesson as src/collision/ScOBBox.cpp:119-131).
// `this` (ECX) is NEVER read; the member signature is kept because the call sites set ECX. The three
// constants are pool slots referenced as externs (include/PoolConstants.h) so VC6 keeps the OG
// `fcom/fdivr/fcomp dword ptr [mem]` operand form instead of folding a literal: 1e-4f @0x0052fb5c (the
// canonical name for that slot is gRepeatWidthThreshold -- its role prefix belongs to the builder, the
// VALUE is what this row uses), 1.0f @0x0052f2d0 as the NUMERATOR (`fdivr`, so 1.0/len), 0.75f @0x0052f498.
//
// REIMPL FLOOR 2026-10-16: 75.8 skeleton / 75.8 register-normalized / 100.0 control-flow, ours 27 insns
// vs OG 39, and sp5/base/rtm agree exactly. Insns #0-#13 are BYTE-IDENTICAL -- the statement-wise
// `len2 = len2 + ...` accumulation below is what forces the OG y,z,x order (a flat `a+b+c` makes VC6 emit
// x,z,y). Everything from #14 is ONE divergence class in three parts, all x87 store-forwarding with no
// source lever found: (a) the OG scales all three components in place (`fld m32 / fmul st(1) / fstp m32`
// x3, then `fstp st0` retires `inv`), while VC6 proves d.z is never read and that d.x's surviving value
// comes only from d.y, so it folds the three stores into the single live product; (b) the `fld d.y /
// fstp d.x` copy then disappears into that product; (c) the load/mask/store collapses to
// `and dword ptr [esp+4],imm`. Shapes tried, each worse or identical: volatile float* alias (71.1); a
// real 3-iteration float* loop (it DOES keep the stores, the `fstp st0` and the GPR mask, but VC6 does
// not unroll it -- lea/mov ecx/add/dec/jnz overhead instead of three constant-displacement bodies);
// Vector* and float* pointer aliases (folded away); a static inline reference-parameter scaling helper
// (inlined, then folded); flat sum (63.6); pack/pack5 backends (69.7, they also swap `test ah,41` for
// `and eax,4100`); `/Og-` and `/O1` (both add a `push ebp` prologue the OG does not have, which also
// disproves them as the OG's flags). FUNCTIONAL EQUIVALENCE ACCEPTED: identical predicate, identical pool
// slots, and the folded stores wrote only the caller's popped argument block -- nothing observable.
int cEffectFlameTrails::IsFlameVertical(Vector d)
{
    float len2 = d.y * d.y;
    len2 = len2 + d.z * d.z;
    len2 = len2 + d.x * d.x;
    if (len2 > gRepeatWidthThreshold) {
        float inv = g_one52f2d0 / (float) sqrt(len2);
        d.x = d.x * inv;
        d.y = d.y * inv;
        d.z = d.z * inv;
        d.x = d.y;
        int bits = *(int *) &d.x;
        bits = bits & 0x7fffffff;
        *(int *) &d.x = bits;
        if (d.x > g_pt75_52f498)
            return 1;
    }
    return 0;
}
// cEffectFlameTrails::UpdateFlamePoint(Vector&,sFlameTrail*)  (OG 0x00476dd0, 0x134 bytes / 99 insns;
// PS2 UpdateFlamePoint__18cEffectFlameTrailsFR6VectorP11sFlameTrail @0x35b610, 304 -- ratio 1.013) -- give the
// NEWEST trail point its half-width quad offset: the side vector at +0x10..+0x18 is the perpendicular of the
// last two points in the XZ plane, scaled to 0.4 units. If the newest segment is degenerate the side vector is
// zeroed so the quad collapses; if the trail holds exactly 2 points the side vector is copied back to
// point[cnt-2] so the first segment is not left with an empty offset. [semantics INFERRED -- offsets and
// constants are measured; LR2.MAP names no fields]
// BOTH PARAMETERS ARE DEAD: nothing in the slice reads E0+4 (`dir` is recomputed from the last two points) and
// ECX (`this`) is never read. Do not use either one -- an extra load changes the instruction count. Arity is
// from the `ret 8` terminator; the signature is the attested one at include/FlameTrail.h:70.
// SHAPE NOTES (measured 0x00476dd0..0x00476f03):
//  (1) point[cnt-1] is `movsx eax,word [tr+204] / shl eax,5 / lea ecx,[eax+edx-20]` -- the point[cnt-1] idiom
//      DropTrail pins. prev is pf[-8..-6] and the side vector pf[4..6]. Index with FLOAT subscripts: a Vector*
//      here is 12-byte strided and silently produces [ecx-12]/[ecx+12] instead of [ecx-32]/[ecx+16].
//  (2) THE DELTAS ARE A VECTOR COPY. The prologue materialises them with three GPR dword moves into
//      [esp+4]/[esp+8]/[esp+0xc] (`mov esi,[eax]` / `mov [esp+4],esi`) -- MSVC6's POD struct copy, not
//      fld/fstp. Spelling them as three plain floats lets VC6 delete the dy term (it is dead) and drop the
//      frame to 8 bytes; the copy is what forces the 12-byte frame AND the dy product.
//  (3) THE TEST IS `fcomp` (pop): `test ah,0x41` (C0|C3) + `jnz` = NOT GREATER, so the FALL-THROUGH is the
//      normal path. THE GATE CONSTANT IS 0.01f, not 0.02f: slot 0x0052f3bc holds retail bytes 0a d7 23 3c =
//      bits 0x3c23d70a (re-read 2026-10-16 with read_data_consts.py). The evidence packet's prose called it
//      0.02f; the image is the authority for a value.
//  (4) The side vector is the CROSS PRODUCT of the normalised delta with the unit up vector, which folds to
//      x = 0 - z, y = 0, z = x - 0 (settled from the PS2 twin by an earlier cycle: pf[6]=fVar3*1.0-fVar2,
//      pf[4]=fVar2-fVar4*1.0, pf[5]=fVar4*0.0-fVar3*0.0, then pf[5]=0.0). The 0.0 operand must be the POOL
//      SLOT (g_zero52f2f0): a literal 0.0f lets VC6 fold `x - 0.0` to `x` and `0.0 - z` to `fchs`, which
//      deletes the dy product and the shared `fld [0.0f]`. Writing the rotate directly (-dz, 0, dx) is worse
//      still -- it folds to fchs plus a copy and loses the second zero store.
//  (5) side.y is stored ZERO TWICE, through two bases ([eax+4] then [ecx+0x14] = the twin's second pf[5]=0).
//      Reproduce both; deleting one is an instruction-count regression though it is semantically identical.
//  (6) The length is sqrt(side.x^2 + side.y^2 + side.z^2) with the components loaded from memory in reverse
//      (z, y, x) and squared/summed forward (x, y, then +z), scaled by 0.4f @0x00532f30, then three in-place
//      scale stores with the multiplier held on the FP stack.
//  (7) cnt is RE-READ from [edx+0x204] for the `== 2` test, not kept in a register. Keeping it live pins `tr`
//      in a different register and moves the whole frame; the reload is the lever that fixed the prologue.
// FLOOR (2026-10-16, impl-flamept-1): 56.5% skeleton / 56.5% register-normalized / 100.0% control-flow, ours
// 92 insns vs OG 99, backend base, flags /nologo /c /O2 /Gd /Gy- /GF- /Zl. Insns #0-#16 are byte-identical and
// control flow is EXACT, so the residual is x87 FP-stack shape plus register allocation, NOT logic: the OG
// materializes the zero in ESI (`xor esi,esi` at #29, its two side[1] zero stores at #30/#46), which is why its
// `pop esi` sits LAST in both epilogues, while our ESI dies with the delta copy and is popped at #17 -- that
// single scheduling difference tilts every later [esp+disp] rendering by 4 and cascades the whole diff. The OG
// also keeps the 0.4 scale on the FP stack across the three in-place scale stores.
// LEVER THAT WORKED (55.4 -> 56.5): note (5) really is TWO statements -- `side[1] = 0.0f;` AND `pf[5] = 0.0f;`.
// MEASURED DEAD ENDS (each a full rebuild, do not re-run): literal 0.0f in the cross product 49.2 (VC6 folds
// `x - 0.0` to `x` and `0.0 - x` to fchs and then deletes the dead dy product); a `float z0` local seeded from
// the pool slot 49.7; `float z = g_zero52f2f0` feeding BOTH zero stores 54.1 and control flow drops to 85.7;
// `int z = 0` feeding both zero stores 54.8 (the value constant-folds to immediate stores, ESI still dies);
// the OG's literal two-term shape `side[2] = d.x - 0.0; side[0] = 0.0 - d.z;` 53.6 (drops to 84 insns: without
// the `* g_zero52f2f0` products VC6 deletes the dy multiply, so the products ARE load-bearing for the count);
// the plain-rotate spelling (-dz, 0, dx) folds to fchs; plain float deltas instead of the Vector copy 24.2;
// a `Vector z` staged zero-fill 36.3. NEUTRAL at 56.5 (kept out for source clarity): staging the zero-fill
// through the delta locals (`d.x = 0.0f; side[0] = d.x;`) and splitting the scale statement-wise
// (`s = sqrt(...); s = s * g_pt4_532f30;`). The IsFlameVertical probe list (volatile alias, float* loop,
// pointer alias, inline reference helper, backends sp5/rtm/pack/pack5, flags /Og- and /O1) is documented as
// EXHAUSTED on the sibling's identical x87 store-forwarding floor and was NOT re-run.
// NOT blessed (below 100%).
extern float g_pt01_52f3bc;   // 0x0052f3bc  (= 0.01f)  (one definition: src/data/PoolConstants.cpp)
extern float g_pt4_532f30;    // 0x00532f30  (= 0.4f)   (one definition: src/data/PoolConstants.cpp)

void cEffectFlameTrails::UpdateFlamePoint(Vector &dir, sFlameTrail *tr)
{
    char *rec = (char *)tr;
    float *pf = (float *)(rec + (*(short *)(rec + 0x204)) * 0x20 - 0x20);
    float *side = pf + 4;
    Vector d = *(Vector *)pf;
    d.x = d.x - pf[-8];
    d.y = d.y - pf[-7];
    d.z = d.z - pf[-6];
    if (pf[3] > g_pt01_52f3bc) {
        float inv = g_one52f2d0 / pf[3];
        d.x = d.x * inv;
        d.y = d.y * inv;
        d.z = d.z * inv;
        side[2] = d.x * 1.0f - d.y * g_zero52f2f0;
        side[0] = d.y * g_zero52f2f0 - d.z * 1.0f;
        side[1] = d.z * g_zero52f2f0 - d.x * g_zero52f2f0;
        side[1] = 0.0f;
        pf[5] = 0.0f;
        float s = (float) sqrt(side[0] * side[0] + side[1] * side[1] + side[2] * side[2]) * g_pt4_532f30;
        side[0] = s * side[0];
        side[1] = s * side[1];
        side[2] = s * side[2];
        if (*(short *)(rec + 0x204) == 2) {
            pf[-4] = side[0];
            pf[-3] = side[1];
            pf[-2] = side[2];
        }
        return;
    }
    side[0] = 0.0f;
    side[1] = 0.0f;
    side[2] = 0.0f;
}
