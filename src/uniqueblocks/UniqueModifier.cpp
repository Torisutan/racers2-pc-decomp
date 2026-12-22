// Unique Modifier.cpp — cLegoUniqueBlocks seat-position query. PS2 twin Unique Modifier.cpp. Backend base.
//
// NEW TU, created 2026-08-12 (tick 14r). status.json had one row owning `src/uniqueblocks/UniqueModifier.cpp`
// and the file did not exist; this is that file. (The screen that nominated it filtered on the DIRECTORY
// having goldens, not the FILE existing — worth tightening.)

#include "UniqueBlocks.h"
#include "Maths.h"           // Vector — the out-parameter and the per-vertex position
#include "PoolConstants.h"   // g_one52f2d0 (= 1.0f) — the reciprocal numerator
#include "Models.h"          // cModel / cDetailLevel — the seat model's group list
#include "RenderGroup.h"     // cRenderGroup (0x3c) — the element walked per seat
#include "MathsConstants.h"

#include "VertexBuffer.h"   // cVertexBuffer: Open/Close, SetVertex/SetNextVertex, GetVector() (slot 22)
#include "Renderer.h"
#include "StringConstants.h"

// cLegoUniqueBlocks::FindSeatPosition(block, seat, out, applyOffset)  (OG 0x00405cf0, 0x1db; PS2 0x2bd770)
// — zero `out`; bail returning 0 if the block's +0x284 type flag is set. Otherwise walk the seat entry's
// element list (head at +0xc, count at +8, elements at +0x10, stride 0x3c) and for the FIRST element whose
// UniqueSeatPosTextureExists returns non-zero, lock its render group, sum every vertex position into `out`
// while tracking the maximum Y, unlock, then scale X and Z by 1/count and write the tracked max into Y.
// Finally, when applyOffset is set AND a group was found, add the per-seat offset at +0x2a4.
//
// SIZE 0x1db CONFIRMED: `ret 0x10` at 0x00405ec5, five `90` bytes, next function (UniqueSeatPosTextureExists)
// at 0x00405ed0. **`ret 0x10` IS the argument count** — 16 bytes = four dwords, with `this` in ECX.
//
// FRAME 0x20 = EIGHT DWORDS, every byte accounted for (low to high): seatOff, blockOff, this, listCount,
// vertexCount, then the three components of one reused Vector temp. **THREE ARGUMENT SLOTS ARE ALSO REUSED
// AS LOCALS** — arg1's slot holds `found`, arg2's the loop index, arg3's the byte cursor and later `maxY`.
// That is the same VC6 behaviour as tick 14q's `y`: once a parameter is dead its slot is fair game. Do not
// try to steer it; write ordinary locals.
//
// THE PS2-vs-PC SLOT PUZZLE IN THE ROW IS A **NAMING** QUESTION, NOT A CODEGEN ONE. The PC vcall
// displacements (0x04/0x4c/0x58/0x50/0x08) are literal bytes in the instruction and were read straight off
// the PC listing, so the reconstruction never depended on pairing them against the PS2 vtable. The pairing
// only decides what the slots are CALLED, which is why the names above are kept TU-local.
//
// PER-SITE OPERAND ORDER (Rule 5 — taken from the listing, not normalised): X and Y accumulate as
// `out.c = out.c + p->c` (`fld [esi]; fadd [ecx]`), but **Z IS COMMUTED** — `fld [ecx+8]; fadd [esi+8]`,
// i.e. `out.z = p->z + out.z`.
//
// THE MAX TEST IS `fcomp; fnstsw; test ah,0x41; jnz skip` — 0x41 is C3|C0, so the jump is taken when
// ST0 < max OR ST0 == max, and the update happens only on strictly greater: `if (p->y > maxY)`. The store
// itself is an INTEGER move (`mov eax,[ecx+4]; mov [slot],eax`), which is just VC6's float copy when the
// value is not wanted on the FP stack.
//
// BUILD DIFFERENCE, PC WINS: the PS2 scales all three components by 1/count and then overwrites Y with the
// tracked maximum; the PC seeds Y with -FLT_MAX and scales only X and Z. Same net result, different order —
// so the PC listing drove this, not the twin.
int cLegoUniqueBlocks::FindSeatPosition(int block, int seat, Vector &out, int applyOffset)
{
    out = Vector(0.0f, 0.0f, 0.0f);

    // TICK 43r: the OG creates `xor edi,edi` at 0x00405d2a -- BEFORE the early return -- and keeps that
    // zero live in a callee-saved register for the whole body, using it BOTH as the compare operand
    // (`cmp eax,edi` @0x00405d50, `cmp edx,edi` @0x00405d83) AND to initialise the loop variables
    // (`mov [esp+38h],edi`, `mov [esp+3ch],edi`). Declaring the zeroed locals ahead of the early return
    // is what gives that constant a live range spanning it.
    // AXIS CLOSED (tick 43t) -- BISECTION: moving ONLY `found` and moving ONLY `i` each give the
    // IDENTICAL 33.8% skeleton / 31.8% reg-norm, the same as moving BOTH (43r). So the effect is NOT
    // about which variable; **hoisting ANY declaration above the early return produces it, and it
    // SATURATES at one.** The reg-norm gain and the skeleton loss are two faces of one block-placement
    // change -- a trade, not a win. The whole declaration-placement axis is spent. Do not retry.
    //
    // MEASURED (tick 43r) -- MECHANISM CONFIRMED, SPELLING REJECTED: hoisting `found`/`i` above the
    // early return moved REG-NORM 21.4% -> 31.8% (+10.4, the largest register movement this row has
    // seen) but dropped skeleton 45.5% -> 33.8% and CONTROL_FLOW 9 -> 20. So the shared zero constant
    // IS what EDI holds, but giving it a live range this way relocates the early-exit block. A
    // spelling is needed that spans the zero WITHOUT moving the branch. Do not re-try this exact form.
    // RAW-FREE 10.12.2026: the +0x284 / +0x1fc+0x8c / +0x2a4 offsets are m_blocks[block].type,
    // .rot[seat].model and .rot[seat].seatOffset (sUniqueBlockData). Measured: the raw byte-offset
    // spelling scored 45.5%, every typed spelling 33.9..40.7% (record reference best); the tick-14s
    // "split base" notes below describe that retired raw form.
    sUniqueBlockData &rec = m_blocks[block];
    if (rec.type != 0)
        return 0;

    int   found   = 0;
    int   i       = 0;
    float maxY;

    // WRITTEN AS THE OG DECOMPOSES IT, NOT AS `+ 0x288`. The OG materialises an intermediate base
    // `lea edx,[blockOff + this + 0x1fc]` and then indexes it `[seatOff + edx + 0x8c]`, so there is a
    // sub-object at +0x1fc with the seat array's field at +0x8c (0x1fc + 0x8c = 0x288). This split form
    // is what fixed our register PUSH ORDER to the OG's staggered one (tick 14s, 36.4% -> 45.2%).
    //
    // MEASURED INERT ON THE FRAME SLOT (tick 14t): hoisting `(char *)this + blockOff + 0x1fc` into a
    // NAMED local `blockBase` -- the 14o lever -- scored 44.5%, slightly WORSE (REGISTER_ALLOC 16 -> 13
    // but LOGIC 69 -> 73), and the frame stayed 0x1c. VC6 re-folds the address to one combined
    // `this + blockOff + seatOff` base either way. Do not retry naming it.
    cModel *model     = rec.rot[seat].model;
    int     listCount = model->m_detailLevels->groupCount;

    // MEASURED DEAD (tick 43s) -- AND IT REFUTES 43r's OWN EXPLANATION: feeding the shared zero from
    // `found` at three sites (`listCount > found`, `byteIdx = found`, `n == found`) WITHOUT moving any
    // declaration was COMPLETELY INERT -- 45.5%/21.4%/CF 97.3%, same diff composition, same object.
    // VC6 constant-propagates `found` back to 0 everywhere, so a source-level variable cannot create
    // the OG's register-held zero. **Therefore 43r's +10.4 reg-norm came from MOVING THE DECLARATIONS
    // (a live-range/placement change), NOT from the shared zero.** Do not retry a zero-variable.
    if (listCount > 0) {
        do {
            cRenderGroup *elem = &model->m_detailLevels->groups[i];
            int   n    = UniqueSeatPosTextureExists(elem);
            if (n == 0) {
                i++;
                continue;
            }
            {
                cVertexBuffer *grp = elem->fc;
                found = 1;
                maxY  = -3.402823466e+38f;
                grp->Open(0, n, 0, 0);
                grp->SetVertex(0);
                int k = n;
                if (k > 0) {
                    do {
                        Vector *p = grp->GetVector();
                        out.x = out.x + p->x;
                        out.y = out.y + p->y;
                        out.z = p->z + out.z;   // COMMUTED — see the header comment
                        if (p->y > maxY)
                            maxY = p->y;
                        grp->SetNextVertex();
                    } while (--k);
                }
                grp->Close(0);
                float inv = g_one52f2d0 / (float)n;
                out.y = maxY;
                out.x = inv * out.x;
                out.z = inv * out.z;
                break;
            }
        } while (i < listCount);
    }

    if (applyOffset != 0 && found != 0) {
        // MEASURED INERT (tick 14s): grouping this as `(seatOff + blockOff)` to mirror the OG's
        // `add eax,ecx; lea eax,[eax+this+0x2a4]` changed NOTHING (45.2% both ways) -- VC6 folds the
        // three-term address either way. The remaining frame slot is not won here.
        // TICK 43q: the OG fills the temp with INTEGER moves -- `mov ecx,[eax]` / `mov [esp+1ch],ecx`
        // / `fld [esp+1ch]` / `fadd [esi]` -- which is a whole-STRUCT copy, not three float
        // assignments. Assigning member-by-member as floats lets VC6 fold the temp away entirely
        // (we emitted a bare `fld [eax+2ACh]`).
        Vector off = rec.rot[seat].seatOffset;
        out.x = off.x + out.x;
        out.y = off.y + out.y;
        out.z = off.z + out.z;
    }
    return found;
}


// ---- MOVED HERE AT t252 from src/uniqueblocks/UniqueBlocks.cpp ----
// LR2.MAP attributes these four to the *Unique Modifier.cpp* compiland, i.e. THIS TU, which already
// owned FindSeatPosition above. Their addresses (0x00404e00, 0x004059a0, 0x00405a00, 0x00405ed0) are
// contiguous with it -- the file they came from looked "interleaved" only because of a 6-byte COMDAT
// accessor elsewhere in its range (see t251).
// They are appended AFTER FindSeatPosition on purpose: it CALLS UniqueSeatPosTextureExists through
// the declaration in include/UniqueBlocks.h, and a definition placed later cannot be inlined into it.
// The preambles below travelled whole -- every symbol they declare is used only by these bodies.
//
// Models.h comes from the source file HEAD, which is shared infrastructure rather than a movable
// block: ShutDownUniqueModelBlocks needs gModelTracker::DeleteModel and sModelDelDtor from it.
// It is included HERE rather than at the top so nothing above this point is affected.
#include "Models.h"   // cModelTracker::DeleteModel (0x4a7a70), sModelDelDtor = ~cModel

// cLegoUniqueBlocks::ShutDownUniqueModelBlocks()  (OG 0x00404e00, 0x64 bytes) — release the loaded models
// for every unique-block record. Walk the records back-to-front (rec = &record[N-1], stride 0x13c); each
// record holds 4 model slots at +0x8c + k*0x28 (k = 3..0). Slot 0 is a shared, ref-counted model -> release
// it through the global model tracker (DeleteModel); slots 1..3 are owned cModel instances -> destruct
// (~cModel) + engine op-delete. Null slots are skipped.
void cLegoUniqueBlocks::ShutDownUniqueModelBlocks()
{
    int i = m_numBlocks - 1;                      // last record index (N - 1)
    if (i >= 0) {
        sUniqueBlockData *rec = &m_blocks[i];
        int n = i + 1;                            // record count (N)
        do {
            for (int k = 3; k >= 0; k--) {
                cModel *p = rec->rot[k].model;
                if (p != 0) {
                    if (k == 0)
                        gModelTracker.DeleteModel(p);
                    else {
                        ((sModelDelDtor *)p)->~sModelDelDtor();
                        ::operator delete(p);
                    }
                }
            }
            rec--;
        } while (--n != 0);
    }
}

#include <string.h>
#pragma intrinsic(strlen)

#include "RenderGroup.h"   // cRenderGroup — the texture-slot table UniquePinTypeTextureExists walks
int __cdecl FindStringInString(const char *haystack, const char *needle);   // 0x004059a0 (defined below)

// Texture-name fragments matched by the two *TextureExists predicates. Pushed by ADDRESS, so these are the
// string bodies themselves, not pointers. The CONTENTS are read straight out of the binary, so the names
// are attested rather than inferred: the pin-type test is "contains PIN but not PINK, or HOLE, or UND"
// — the PINK exclusion is there to stop the colour name matching the stud name.

// The render god-object @0x549dfc. Slot 69 (vtable +0x114) maps a texture id to its record; the name
// starts 8 bytes in on PC (PS2 uses +4, and slot +0x11c — the PS2 = PC + 8 rule). Placeholder-virtual view.
struct cUBRenderer {
    virtual void q00(); virtual void q01(); virtual void q02(); virtual void q03(); virtual void q04();
    virtual void q05(); virtual void q06(); virtual void q07(); virtual void q08(); virtual void q09();
    virtual void q10(); virtual void q11(); virtual void q12(); virtual void q13(); virtual void q14();
    virtual void q15(); virtual void q16(); virtual void q17(); virtual void q18(); virtual void q19();
    virtual void q20(); virtual void q21(); virtual void q22(); virtual void q23(); virtual void q24();
    virtual void q25(); virtual void q26(); virtual void q27(); virtual void q28(); virtual void q29();
    virtual void q30(); virtual void q31(); virtual void q32(); virtual void q33(); virtual void q34();
    virtual void q35(); virtual void q36(); virtual void q37(); virtual void q38(); virtual void q39();
    virtual void q40(); virtual void q41(); virtual void q42(); virtual void q43(); virtual void q44();
    virtual void q45(); virtual void q46(); virtual void q47(); virtual void q48(); virtual void q49();
    virtual void q50(); virtual void q51(); virtual void q52(); virtual void q53(); virtual void q54();
    virtual void q55(); virtual void q56(); virtual void q57(); virtual void q58(); virtual void q59();
    virtual void q60(); virtual void q61(); virtual void q62(); virtual void q63(); virtual void q64();
    virtual void q65(); virtual void q66(); virtual void q67(); virtual void q68();
    virtual char *GetTextureRecord(int id);      // slot 69 -> vtable +0x114
};
// 0x00549dfc is the cRenderer god-object singleton. This TU's view type is kept (it encodes the slots
// this consumer uses) but reaches the ONE canonical global by cast -- a cast-only view adds no symbol.
struct cRenderer;

// The object held at cRenderGroup+0x0c; slot 12 (vtable +0x30) is invoked when the name matches.
// PS2 reaches it through a +4 secondary base (MI) and slot +0x38; PC has no such adjust.
struct cUBRenderGroupOwner {
    virtual void r00(); virtual void r01(); virtual void r02(); virtual void r03(); virtual void r04();
    virtual void r05(); virtual void r06(); virtual void r07(); virtual void r08(); virtual void r09();
    virtual void r10(); virtual void r11();
    virtual int  NotifyUniquePin();              // slot 12 -> vtable +0x30
};

// cLegoUniqueBlocks::UniquePinTypeTextureExists(cRenderGroup*)  (OG 0x00405a00, 0xa5 bytes; PS2 0x002bd260,
// 256B) — dead-this member (`this` is never touched; the OG still emits `ret 4` for the one pushed arg).
// Find the render group's first EMPTY texture slot (records of 8 bytes from +0x1c, count as a SIGNED short
// at +0x18), take that slot's id (@+4) or -1 if there is none, ask the renderer for its record, and test the
// name 8 bytes in against the four fragments. Body-confirmed 1:1 against the twin.
int cLegoUniqueBlocks::UniquePinTypeTextureExists(cRenderGroup *rg)
{
    int id;
    short count = (short)rg->m_textureBlends.m_count;
    short i = 0;
    while (i < count) {
        if (rg->m_textureBlends.m_blends[i].m_mapType == 0) {
            // No `rec` variable: the OG holds nothing across the loop and RECOMPUTES the slot address
            // here, so this stays a separate join-point block the way the twin's goto does.
            cTextureBlend *rec = &rg->m_textureBlends.m_blends[i];
            id = rec != 0 ? rec->m_state.m_texture : -1;
            goto have_id;
        }
        i++;
    }
    id = -1;
have_id:
    char *name = ((cUBRenderer *)gpRenderer)->GetTextureRecord(id) + 8;
    if ((FindStringInString(g_strPIN, name) && !FindStringInString(g_strPINK, name))
        || FindStringInString(g_strHOLE, name)
        || FindStringInString(g_strUND, name))
        return ((cUBRenderGroupOwner *)rg->fc)->NotifyUniquePin();
    return 0;
}

// cLegoUniqueBlocks::UniqueSeatPosTextureExists(cRenderGroup*)  (OG 0x00405ed0, 0x6e bytes; PS2 0x002bda10,
// 188B) — the direct twin of UniquePinTypeTextureExists above: identical empty-slot scan, identical renderer
// lookup, but a single "SEAT_POS" name test instead of the four-fragment pin predicate. Same dead-this
// member shape and the same `goto` join point. NOTE this one is 110 bytes, i.e. BELOW the 129-512 medium
// bucket — taken anyway because it is a clone of a just-matched sibling and closes the TU's predicate pair.
int cLegoUniqueBlocks::UniqueSeatPosTextureExists(cRenderGroup *rg)
{
    int id;
    short count = (short)rg->m_textureBlends.m_count;
    short i = 0;
    while (i < count) {
        if (rg->m_textureBlends.m_blends[i].m_mapType == 0) {
            cTextureBlend *rec = &rg->m_textureBlends.m_blends[i];
            id = rec != 0 ? rec->m_state.m_texture : -1;
            goto have_id;
        }
        i++;
    }
    id = -1;
have_id:
    if (FindStringInString(g_strSEAT_POS, ((cUBRenderer *)gpRenderer)->GetTextureRecord(id) + 8))
        return ((cUBRenderGroupOwner *)rg->fc)->NotifyUniquePin();
    return 0;
}

// cLegoUniqueBlocks::FindStringInString(const char*, const char*)  (OG 0x004059a0, 0x5c bytes; dead-this ->
// __cdecl on PC) — naive substring search: slide the first string across the second; return 1 if the first is
// found fully as a substring of the second, else 0. Both lengths via inline strlen.
int __cdecl FindStringInString(const char *haystack, const char *needle)
{
    int alen = (int)strlen(haystack);
    int blen = (int)strlen(needle);
    int start = 0, m = 0;
    if (blen > 0) {
        do {
            if (haystack[m] == needle[m + start])
                m++;
            else {
                start = m + start + 1;
                m = 0;
            }
            if (m == alen)
                return 1;
        } while (start < blen);
    }
    return 0;
}

// cLegoUniqueBlocks::GetUniqueModel(int block, int rotation)  (OG 0x00404fd0, 0x20 bytes;
// PS2 0x002BC250 GetUniqueModel__17cLegoUniqueBlocksFii -- LR2.MAP:16851; PC 32 / PS2 48 B).
// Leaf accessor, no frame, no call, one epilogue: `ret 0x8` at 0x00404fed (two stack dwords),
// ZERO pad, next body 0x00404ff0 (RotateUniqueModel). Every operand is ESP/ECX-relative.
// OFFSETS, each re-read from retail in the implementation run:
//   record stride 0x13c  -- `add ebx,0x13c` @0x00404d71 (InitialiseUniqueModelBlocks record cursor)
//   slot base this+0x288 -- `lea ebx,[esi+0x288]` @0x00404bb2 (record array base is this+0x1fc, so
//                          the slots run record+0x8c .. record+0x12c, flush against brickScale)
//   slot stride 0x28 and FOUR slots -- `add eax,0x28` @0x00404d41 with `cmp ebx,0x4`/`jl` @0x00404d4b
// ARGUMENT ORDER IS ATTESTED, not inferred: the PS2 twin takes the 0x13c stride from its FIRST int
// argument and the 0x28 stride from its SECOND
// (`*(undefined4 *)(param_3 * 0x28 + param_1 + param_2 * 0x13c + 0x288)`, param_1 = this there).
// CODEGEN: the *4 is folded into the SIB scale, so the block term is the strength-reduced INDEX
// (`lea edx,[eax+eax*4] / shl edx,4 / sub edx,eax` = block*79, read back as `[ecx+edx*4+0x288]`) --
// the same reduction the byte-DONE sibling GetName 0x00404830 emits for the same class at
// src/uniqueblocks/UniqueBlocks.cpp:88 -- and the rotation term folds into the BASE in ECX
// (`lea ecx,[ecx+eax*8]`). Spelling the 0x13c addend before the 0x28 addend is what makes MSVC pick
// that assignment of the two terms.
struct cModel *cLegoUniqueBlocks::GetUniqueModel(int block, int rotation)
{
    return m_blocks[block].rot[rotation].model;
}

#include "FloatToInt.h"

// cLegoUniqueBlocks::RotateUniqueModel(sUniqueBlockData*,int)  (OG 0x00404ff0, 0x335 bytes; PS2 0x002bc280) -- turn
// the model of one rotation by that many quarter turns about y: positions and normals of every group, the texture
// coordinates of the pin groups, and the bounds, which start from the unrotated model's and are sorted again.
void cLegoUniqueBlocks::RotateUniqueModel(sUniqueBlockData *data, int rotation)
{
    cModel *model = data->rot[rotation].model;
    int count = model->m_detailLevels->groupCount;
    int i;
    for (i = 0; i < count; i++) {
        cVertexBuffer *vb = model->m_detailLevels->groups[i].fc;
        vb->Open(0, vb->GetNumVertices(), 0, 0);
        vb->SetVertex(0);
        int n = vb->GetNumVertices();
        for (int j = 0; j < n; j++) {
            Vector *v = vb->GetVector();
            Vector *normal = vb->GetNormal();
            switch (rotation) {
            case 1: {
                float z = v->z;
                v->z = -v->x;
                v->x = z;
                float nz = normal->z;
                normal->z = -normal->x;
                normal->x = nz;
                break;
            }
            case 2:
                v->x = -v->x;
                v->z = -v->z;
                normal->x = -normal->x;
                normal->z = -normal->z;
                break;
            case 3: {
                float z = v->z;
                v->z = v->x;
                v->x = -z;
                float nz = normal->z;
                normal->z = normal->x;
                normal->x = -nz;
                break;
            }
            }
            vb->SetNextVertex();
        }
        vb->Close(1);
    }
    for (i = 0; i < count; i++) {
        cRenderGroup *group = &model->m_detailLevels->groups[i];
        if (UniquePinTypeTextureExists(group)) {
            cTextureBlend *blend = group->m_textureBlends.GetBlend(0);
            cVertexBuffer *vb = group->fc;
            int stage = blend->m_state.m_b6 & 0xf;
            vb->Open(0, vb->GetNumVertices(), 0, 0);
            vb->SetVertex(0);
            int n = vb->GetNumVertices();
            for (int j = 0; j < n; j++) {
                Vector *v = vb->GetVector();   // not used
                cTextureUV *uv = vb->GetTextureCoord(stage);
                switch (rotation) {
                case 1: {
                    float v = uv->v;
                    uv->v = -uv->u;
                    uv->u = v;
                    break;
                }
                case 2:
                    uv->u = -uv->u;
                    uv->v = -uv->v;
                    break;
                case 3: {
                    float v = uv->v;
                    uv->v = uv->u;
                    uv->u = -v;
                    break;
                }
                }
                vb->SetNextVertex();
            }
            vb->Close(1);
        }
    }

    Vector low = data->rot[0].boundsMin;
    Vector high = data->rot[0].boundsMax;
    switch (rotation) {
    case 1: {
        float z = low.z;
        low.z = -low.x;
        low.x = z;
        float highZ = high.z;
        high.z = -high.x;
        high.x = highZ;
        break;
    }
    case 2:
        low.x = -low.x;
        low.z = -low.z;
        high.x = -high.x;
        high.z = -high.z;
        break;
    case 3: {
        float z = low.z;
        low.z = low.x;
        low.x = -z;
        float highZ = high.z;
        high.z = high.x;
        high.x = -highZ;
        break;
    }
    }
    Vector old = high;
    if (low.x > high.x) {
        high.x = low.x;
        low.x = old.x;
    }
    if (low.z > high.z) {
        high.z = low.z;
        low.z = old.z;
    }
    data->rot[rotation].boundsMin = low;
    data->rot[rotation].boundsMax = high;
}

// cLegoUniqueBlocks::GridAlignUniqueModel(sUniqueBlockData*,int)  (OG 0x00405330, 0x4e6 bytes; PS2 0x002bc750) --
// place one rotation of the model on the brick grid. A pin group that lies on the grid gives the offset; without one
// the model is centred, half a cell off for an odd size. The bounds then grow to whole cells around the model, and
// the offset from the model's origin to the grid cell's is stored with them.
void cLegoUniqueBlocks::GridAlignUniqueModel(sUniqueBlockData *data, int rotation)
{
    float cellsPerUnit = 1.0f / m_gridSize;
    cModel *model = data->rot[rotation].model;
    int count = model->m_detailLevels->groupCount;
    Vector offset(0.0f, 0.0f, 0.0f);
    Vector low = data->rot[rotation].boundsMin;
    Vector size = data->rot[rotation].boundsMax;
    float layersPerUnit = 1.0f / m_gridHeight;
    size -= low;

    int onGrid[2];
    int i;
    for (i = 0; i < 2; i++) {
        float extent = i == 0 ? size.x : size.z;
        if (FloatToInt(extent * cellsPerUnit) * m_gridSize != extent)
            onGrid[i] = 0;
    }

    Vector centre = size;
    centre *= 0.5f;
    centre += low;
    centre.y = low.y;

    for (i = 0; i < count; i++) {
        cRenderGroup *group = &model->m_detailLevels->groups[i];
        Vector pin;
        if (UniquePinTypeTextureExists(group) && GetPointOnGridFromRenderGroup(group, pin)) {
            pin -= centre;
            float cellX = pin.x * cellsPerUnit;
            float cellY = pin.y * layersPerUnit;
            float cellZ = pin.z * cellsPerUnit;
            int nearestX = FloatToInt(cellX);
            int nearestY = FloatToInt(cellY);
            int nearestZ = FloatToInt(cellZ);
            float x = cellX - nearestX;
            float y = cellY - nearestY;
            float z = cellZ - nearestZ;
            if (x > 0.0f)
                x -= 1.0f;
            if (y > 0.4f)
                y -= 1.0f;
            if (y < -0.6f)
                y += 1.0f;
            if (z > 0.0f)
                z -= 1.0f;
            offset.x = x * m_gridSize;
            offset.y = y * m_gridHeight;
            offset.z = z * m_gridSize;
            goto aligned;
        }
    }
    if (FloatToInt(size.x * cellsPerUnit) & 1)
        offset.x = -(m_gridSize * 0.5f);
    if (FloatToInt(size.z * cellsPerUnit) & 1)
        offset.z = -(m_gridSize * 0.5f);

aligned:
    Vector seat;
    if (data->type == 0) {
        if (FindSeatPosition(data->index, rotation, seat, 0)) {
            float layers = (seat.y - low.y) * layersPerUnit;
            offset.y = -((FloatToInt(layers + 0.49f) - layers) * m_gridHeight);
        }
    }

    Vector gridLow = centre;
    gridLow.x += offset.x;
    gridLow.z += offset.z;
    while (gridLow.x > data->rot[rotation].boundsMin.x + 0.01f)
        gridLow.x -= m_gridSize;
    while (gridLow.z > data->rot[rotation].boundsMin.z + 0.01f)
        gridLow.z -= m_gridSize;
    data->rot[rotation].boundsMin = gridLow;

    Vector gridHigh = centre;
    gridHigh.x += offset.x;
    gridHigh.z += offset.z;
    while (gridHigh.x < data->rot[rotation].boundsMax.x - 0.01f)
        gridHigh.x += m_gridSize;
    while (gridHigh.y < data->rot[rotation].boundsMax.y)
        gridHigh.y += m_gridHeight;
    while (gridHigh.z < data->rot[rotation].boundsMax.z - 0.01f)
        gridHigh.z += m_gridSize;
    data->rot[rotation].boundsMax = gridHigh;

    int cellsX = FloatToInt((gridHigh.x - gridLow.x) * cellsPerUnit);
    int cellsZ = FloatToInt((gridHigh.z - gridLow.z) * cellsPerUnit);
    data->rot[rotation].seatOffset = gridLow;
    data->rot[rotation].seatOffset.x += (cellsX >> 1) * m_gridSize;
    data->rot[rotation].seatOffset.y += offset.y;
    data->rot[rotation].seatOffset.z += (cellsZ >> 1) * m_gridSize;
    data->rot[rotation].seatOffset *= -1.0f;
}

#include "File.h"          // cFile
#include "MemorySystem.h"

// cLegoUniqueBlocks::SetUniqueBlockMask(const sFileName &, int *, int)  (OG 0x00404e70, 0x116 bytes; PS2
// 0x002bc040) -- a text file names the bricks a place offers: flag them in the caller's table, when there is one,
// and as belonging to the world, when that is 0..4. Returns 0 without a file name.
int cLegoUniqueBlocks::SetUniqueBlockMask(const sFileName &file, int *masks, int world)
{
    if (file.name[0] == 0)
        return 0;

    cFile list(file.name, kFileRead, 0);
    int   size = list.Size();
    char *buf  = (char *)cMemorySystem::GetMemorySys()->GetMemoryHigh(size + 0x40, "temp buffer for Unique Blocks mask");
    list.Read(buf, size, 1);
    list.CloseFile();

    char *p   = buf;
    char *end = buf + size - 1;
    *end = 0;

    sUniqueBlockDataFromUBFile line;
    int done;
    do {
        done = ParseUniqueBricksLine(p, end, &line, 1);
        if (line.name[0] != 0) {
            int id = GetUniqueIDFromName(line.name);
            if (id > -1) {
                if (masks != 0)
                    masks[id] |= 0xf;
                if (world >= 0 && world < 5)
                    m_blocks[id].worldMask |= 1 << world;
            }
        }
    } while (done == 0);

    cMemorySystem::GetMemorySys()->FreeMemory(buf);
    return 1;
}

// cLegoUniqueBlocks::SetWorldMask(int, const sFileName &, const sFileName &, const sFileName &)  (OG 0x00404f90,
// 0x38 bytes; PS2 0x002bc1d0)
void cLegoUniqueBlocks::SetWorldMask(int world, const sFileName &file1, const sFileName &file2, const sFileName &file3)
{
    SetUniqueBlockMask(file1, 0, world);
    SetUniqueBlockMask(file2, 0, world);
    SetUniqueBlockMask(file3, 0, world);
}

// cLegoUniqueBlocks::CentreUniqueModel(sUniqueBlockData*)  (OG 0x00405820, 0x17a; PS2 0x002bcf60) -- the
// bounding box of the record's unrotated model: walk every vertex of every render group of detail level 0.
void cLegoUniqueBlocks::CentreUniqueModel(sUniqueBlockData *data)
{
    Vector mn(9999.9f, 9999.9f, 9999.9f);
    Vector mx(-9999.9f, -9999.9f, -9999.9f);
    cModel *model = data->rot[0].model;
    int count = model->m_detailLevels->groupCount;
    for (int i = 0; i < count; i++) {
        cVertexBuffer *vb = model->m_detailLevels->groups[i].fc;
        vb->Open(0, vb->GetNumVertices(), 0, 0);
        vb->SetVertex(0);
        int n = vb->GetNumVertices();
        for (int j = 0; j < n; j++) {
            Vector *v = vb->GetVector();
            if (v->x < mn.x)
                mn.x = v->x;
            if (v->x > mx.x)
                mx.x = v->x;
            if (v->y < mn.y)
                mn.y = v->y;
            if (v->y > mx.y)
                mx.y = v->y;
            if (v->z < mn.z)
                mn.z = v->z;
            if (v->z > mx.z)
                mx.z = v->z;
            vb->SetNextVertex();
        }
        vb->Close(0);
    }
    data->rot[0].boundsMin = mn;
    data->rot[0].boundsMax = mx;
}

extern "C" double fabs(double);
#pragma intrinsic(fabs)

// cLegoUniqueBlocks::GetPointOnGridFromRenderGroup(cRenderGroup*, Vector&)  (OG 0x00405ab0, 0x240; PS2
// 0x002bd360) -- bound the group's vertices; per horizontal axis the extent must be a near-whole number of
// grid cells (snap to the min corner) or under 0.9 of one (snap to the centre + half a cell).
int cLegoUniqueBlocks::GetPointOnGridFromRenderGroup(cRenderGroup *rg, Vector &out)
{
    cVertexBuffer *vb = rg->fc;
    int n = vb->GetNumVertices();
    if (n != 0) {
        Vector mn(3.4028235e+38f, 3.4028235e+38f, 3.4028235e+38f);
        Vector mx(-3.4028235e+38f, -3.4028235e+38f, -3.4028235e+38f);
        vb->Open(0, n, 0, 0);
        for (int i = 0; i < n; i++) {
            vb->SetVertex(i);
            Vector *v = vb->GetVector();
            if (v->x < mn.x)
                mn.x = v->x;
            if (v->y < mn.y)
                mn.y = v->y;
            if (v->z < mn.z)
                mn.z = v->z;
            if (v->x > mx.x)
                mx.x = v->x;
            if (v->y > mx.y)
                mx.y = v->y;
            if (v->z > mx.z)
                mx.z = v->z;
        }
        vb->Close(0);
        Vector centre = mn;
        centre += mx;
        centre *= 0.5f;
        Vector size = mx;
        size -= mn;
        float cells = size.x * (1.0f / m_gridSize);
        if (!(cells < 0.02f)) {
            if (cells < 0.9f)
                out.x = centre.x + m_gridSize * 0.5f;
            else {
                if (!(fabs(cells - FloatToInt(cells)) < 0.05f))
                    return 0;
                out.x = mn.x;
            }
            out.y = mx.y;
            float cellsZ = size.z * (1.0f / m_gridSize);
            if (!(cellsZ < 0.02f)) {
                if (cellsZ < 0.9f)
                    out.z = centre.z + m_gridSize * 0.5f;
                else {
                    if (!(fabs(cellsZ - FloatToInt(cellsZ)) < 0.05f))
                        return 0;
                    out.z = mn.z;
                }
                return 1;
            }
        }
    }
    return 0;
}