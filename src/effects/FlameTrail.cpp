// Flame Trail.cpp — cEffectFlameTrails (car flame-trail particle effect). PS2 twin Flame Trail.cpp /
// cEffectFlameTrails. Backend base. Created by cEffectsManager::InitialiseObject (+0x88, new 0x4440).

#include "FloatToInt.h"   // FloatToInt (attested header inline)
#include <math.h>
#include "FlameTrail.h"
#include "PoolConstants.h"
#include "MathsConstants.h"

// Trail fade and segment values, worked out from the trail's two base constants. Names [inferred].
static const float FlameTrailFadeStart = g_three532f14 - g_three532f14 * 0.05f;      // 0x00572688
static const float FlameTrailFadeTime = g_three532f14 * 0.3f;                        // 0x0057268c
static const float FlameTrailInvSegmentLength = 1.0f / g_three532f18;                // 0x00572698
static const float FlameTrailSegmentLengthSq = g_three532f18 * g_three532f18;        // 0x00572694

// OG 0x00475c90; PS2 __ct__18cEffectFlameTrailsFv 0x00359f20.
// Vector members give every point its implicit constructor; MSVC emits
// the array construction loop instead of a hand-written helper call.
cEffectFlameTrails::cEffectFlameTrails() : field4(0), primitive(0)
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
    cRenderGroup *prim = primitive;
    if (prim) {
        delete prim;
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
#include "MobilePhysics.h"   // cAtomPhysics::PhysicsDeltaMS (0x00579114)
#include "PoolConstants.h"   // g_65536_5325a4, g_pt0125_531680
// The two time-scale factors are SEPARATE pooled floats in the OG (two `fmul [mem]`, not one folded
// literal). PS2 source `PhysicsDeltaMS / 80.0 * 65536.0`; the PC load order fld delta / fmul 1/80 /
// fmul 65536 comes from writing the product with the constants first (reloc-checked).

// cEffectFlameTrails::Reset()  (OG 0x00476040, 0x49; PS2 Reset__18cEffectFlameTrailsFv 0x35a340) — reset the
// trail run state: clear the run flag (+4) and counters (+0x4430/+0x443c), seed the step budget (+0x4438 =
// 0x80000), and set the per-tick advance (+0x4434) = round(PhysicsDeltaMS/80 * 65536).
void cEffectFlameTrails::Reset()
{
    field4 = 0;
    field4430 = 0;
    float v = g_65536_5325a4 * g_pt0125_531680 * cAtomPhysics::PhysicsDeltaMS;
    int i = FloatToInt(v);   // dev inline (include/FloatToInt.h): fld/fistp, round-to-nearest
    field4438 = 0x80000;
    field4434 = i;
    field443c = 0;
}

// cEffectFlameTrails::Update()  (OG 0x00476090, 0x144; PS2 Update__18cEffectFlameTrailsFv 0x35a3d0) -- step the
// texture animation, burn every trail point's width down by the physics step and drop each trail that has
// burnt out: the last trail takes its slot, and links to either are patched first.
int cEffectFlameTrails::Update()
{
    float dt = cAtomPhysics::PhysicsDeltaTime;
    field4430 += field4434;
    if (field4430 >= field4438)
        field4430 -= field4438;
    int texture = textures[field4430 >> 16];
    primitive->m_textureBlends.m_blends[0].m_state.m_texture = (unsigned short)texture;

    sFlameTrail *tr = trails;
    for (int i = 0; i < field4; i++, tr++) {
        int alive = 0;
        for (int j = 0; j < tr->m_count; j++) {
            float &width = tr->m_points[j].m_width;
            width -= dt;
            if (*(unsigned int *)&width & 0x80000000)   // the sign bit: burnt out
                width = 0.0f;
            alive |= *(int *)&width;
        }
        if (alive == 0) {
            if (field4 > 1) {
                sFlameTrail *last = &trails[field4 - 1];
                for (int k = 0; k < field4; k++) {
                    if (&trails[k] != tr) {
                        if (trails[k].m_prev == tr)
                            trails[k].m_prev = 0;
                        else if (trails[k].m_prev == last)
                            trails[k].m_prev = tr;
                        if (trails[k].m_next == tr)
                            trails[k].m_next = 0;
                        else if (trails[k].m_next == last)
                            trails[k].m_next = tr;
                    }
                }
                *tr = *last;
            }
            i--;
            field4--;
            tr--;
        }
    }
    return 1;
}

#include "ActiveLights.h"   // cActiveLights (SetupLights' 4th argument)
#include "VertexBuffer.h"   // cVertexBuffer (the group's +0xc buffer: Open/SetVector/SetColour/...)
#include "TextureUV.h"      // cTextureUV
#include "BGRA.h"           // cBGRA::operator*= (inlined colour fade)

// MIN/MAX as macros [inferred names]: both builds evaluate the winning operand TWICE (PC re-runs the
// compare chain, PS2 re-runs the c.olt/c.ole ladder), which only a macro expansion produces.
#define MIN(a, b)   (((a) < (b)) ? (a) : (b))
#define MAX(a, b)   (((a) > (b)) ? (a) : (b))

// cEffectFlameTrails::RenderDirectly(void*)  (OG 0x00476220, 0x491; PS2 RenderDirectly__18cEffectFlameTrailsFPv
// 0x0035a650) -- draw every live trail as a triangle strip of three vertices per point.
//
// When a trail was added since the last draw (+0x443c == 1) the remaining-length value (f210) is rebuilt
// for every trail chain: walk from each chain's newest trail back through m_prev, summing 0.2 * segment
// length from the last point down. Then, for each trail with at least two points, open the render group's
// vertex buffer for count*3 vertices and emit per point: the centre (top UV), centre+side lifted by the
// trail height, centre-side (bottom UV). The colour fades over the point's last FlameTrailFadeTime of life
// and with the trail's run-in (f20c, grows 0.05/len) and run-out (f210, shrinks 0.2/len); the height
// follows the same two values clamped below at 0.5, scaled by m_mode * 0.75. Close the buffer, store the
// counts in the group, draw it.
void cEffectFlameTrails::RenderDirectly(void *)
{
    cVertexBuffer *vb = primitive->fc;
    cActiveLights lights;
    int i;

    lights.mask = -1;
    lights.direction.x = 0.0f;
    lights.direction.y = 0.0f;
    lights.direction.z = 0.0f;
    cTextureUV uvTop(0.0f, 0.0f);
    cTextureUV uvBottom(0.0f, 0.9f);

    if (field443c == 1) {
        field443c = 0;
        sFlameTrail *trail;
        for (i = 0, trail = trails; i < field4; i++, trail++) {
            if (trail->m_next == 0) {
                float length = 0.0f;
                for (sFlameTrail *t = trail; t; t = t->m_prev) {
                    for (int j = t->m_count - 1; j > 0; j--)
                        length += g_fifth532f3c * t->m_points[j].m_length;
                    t->f210 = length;
                }
            }
        }
    }

    lights.mask = 0;
    {
        Vector centre(0.0f, 0.0f, 0.0f);
        gpRenderer->SetupLights(&centre, 0.0f, 0, lights);
    }
    gpRenderer->SetNoWorldMatrix();

    sFlameTrail *trail = trails;
    for (i = 0; i < field4; i++, trail++) {
        if (trail->m_count >= 2 && vb->Open(0, trail->m_count * 3, 1, 1) == 1) {
            uvTop.u = uvBottom.u = trail->f208;
            float runIn = trail->f20c;
            float runOut = trail->f210;
            float scale = g_pt75_532f24 * trail->m_mode;
            vb->SetVertex(0);

            sFlameTrailPoint *pt = trail->m_points;
            for (int j = trail->m_count - 1; j >= 0; j--) {
                float fade = (pt->m_width < FlameTrailFadeTime) ? (1.0f / FlameTrailFadeTime) * pt->m_width : 1.0f;
                fade *= MIN(MIN(runIn, runOut), 1.0f);
                float height = scale * MIN(MIN(runIn, MAX(runOut, 0.5f)), 1.0f);
                cBGRA colour(0xffffffff);
                colour *= fade;
                Vector &pos = pt->m_position;
                Vector side = pt->m_side;

                vb->SetVector(pos);
                vb->SetColour(colour);
                vb->SetTextureCoord(0, uvTop);
                vb->SetNextVertex();

                Vector v(pos.x + side.x, pos.y + height, pos.z + side.z);
                vb->SetVector(v);
                vb->SetColour(colour);
                vb->SetTextureCoord(0, uvBottom);
                vb->SetNextVertex();

                v.x = pos.x - side.x;
                v.z = pos.z - side.z;
                vb->SetVector(v);
                vb->SetColour(colour);
                vb->SetTextureCoord(0, uvBottom);
                vb->SetNextVertex();

                pt++;
                uvTop.u += g_pt25_532f34 * pt->m_length;
                uvBottom.u = uvTop.u;
                if (j > 0) {
                    runIn += g_pt05_532f38 * pt->m_length;
                    runOut -= g_fifth532f3c * pt->m_length;
                }
            }

            vb->Close(1);
            primitive->f2 = trail->m_count * 3;
            primitive->f0 = (trail->m_count - 1) * 4;
            gpRenderer->ProcessAndRenderGeometry(*primitive);
        }
    }
}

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
    sFlameTrail *tr = trails;
    int n = field4;
    for (int i = 0; i < n; i++, tr++) {
        if (tr->m_state == 1 && tr->m_phys == phys) {
            Vector p = pos;
            short cnt = tr->m_count;
            sFlameTrailPoint *last = &tr->m_points[cnt - 1];
            float dx = p.x - last->m_position.x;
            float dy = p.y - last->m_position.y;
            float dz = p.z - last->m_position.z;
            if (dz * dz + dy * dy + dx * dx > 25.0f) {
                tr->m_state = 2;
                break;
            }
            if (cnt == 0x10) {
                tr->m_state = 2;
                StartANewTrail(pos, dir, phys, half, tr);
                return;
            }
            ExtendTrail(pos, dir, half, tr);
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
    int n = field4;
    if (n == 0x20)
        return;

    sFlameTrail *tr = &trails[n];
    field4 = n + 1;
    tr->m_state = 1;
    tr->m_mode = (short)((half != 1) + 1);
    tr->m_phys = phys;
    tr->f208 = 0.0f;
    tr->f20c = 0.0f;
    tr->f210 = 0.0f;
    tr->m_prev = prev;
    tr->m_next = 0;

    sFlameTrailPoint *pt = &tr->m_points[0];
    if (prev != 0) {
        pt = &tr->m_points[1];
        tr->f208 = prev->f208;
        tr->f20c = prev->f20c;
        prev->m_next = tr;
        for (int i = 1; i < prev->m_count; i++) {
            tr->f208 = g_pt25_532f34 * prev->m_points[i].m_length + tr->f208;
            tr->f20c = g_pt05_532f38 * prev->m_points[i].m_length + tr->f20c;
        }
        tr->f208 = (float)fmod(tr->f208, 1.0);
    }

    pt->m_position = pos;
    pt->m_width = g_three532f14;
    if (half != 0)
        pt->m_width = pt->m_width * g_half52f408;

    if (prev != 0) {
        tr->m_count = 2;
        sFlameTrailPoint *last = &prev->m_points[prev->m_count - 1];
        tr->m_points[0] = *last;
        // dx/dy/dz ARE one Vector in the source: the twin passes the same three slots to
        // IsFlameVertical and then squares them for the length. A separate temporary costs a frame slot.
        Vector d;
        d.x = pos.x - last->m_position.x;
        d.y = pos.y - last->m_position.y;
        d.z = pos.z - last->m_position.z;
        if (IsFlameVertical(d) == 1) {
            field4 = field4 - 1;
            return;
        }
        float len = (float)sqrt(d.z * d.z + d.x * d.x + d.y * d.y);
        if (g_three532f18 < len) {
            len = g_three532f18 / len;
            float ly = last->m_position.y;
            float lz = last->m_position.z;
            pt->m_position.x = len * d.x + last->m_position.x;
            pt->m_position.y = d.y * len + ly;
            pt->m_position.z = len * d.z + lz;
            pt->m_length = g_three532f18;
            UpdateFlamePoint(dir, tr);
            DropTrail(pos, dir, phys, half);
            return;
        }
        pt->m_length = len;
        UpdateFlamePoint(dir, tr);
        return;
    }
    tr->m_count = 1;
    pt->m_length = 0.0f;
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
