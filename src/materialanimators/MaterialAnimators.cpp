// Material Animators.cpp — the shield-animator link table. PS2 twin Material Animators.cpp (LR2.MAP).
// The two cGameManager shield-animator methods are EMITTED INTO THIS .obj even though the class spine
// lives in GameControl.h -- the same split already recorded for cGameManager::InitialiseInitRaceData
// (owned by Game Data.cpp). Backend base.
//
// The table is a fixed 190-entry array of {render object, rate} pairs held in file-scope globals at
// 0x00570490 with the live count at 0x00570c20. On PS2 the array is the named global `ShieldLinks`.
// NOTE the callers reach these through the gTheGameManager singleton OBJECT at 0x005543f8 (`mov ecx,imm32`),
// so they are __thiscall members even though neither body ever touches `this`.

#include "GameControl.h"
#include "MathsConstants.h"
#include "RaceStartConstants.h"
#include "MaterialAnimators.h"   // sShieldLink + ShieldLinks / NumShieldLinks / NumTankTrackLinks


// The TANK-TRACK link table: a 16-entry array of 16-byte records at 0x00570b18, live count at 0x00570c2c.
// The stride is proven by the OG's `shl eax,4`; the field offsets by its four stores. +0x08 is written zero
// on every append and its meaning is not established here, so it keeps a positional name.
struct sTankTrackLink {
    cRenderObject  *obj;    // +0x00
    cMobilePhysics *phys;   // +0x04
    int             f8;     // +0x08  zeroed on append; purpose unknown
    int             id;     // +0x0c
    sTankTrackLink();       // the array's load-time construction loop, OG 0x0045ec20
};

// The table is CONSTRUCTED at load time, which is why 0x0045ec20 exists at all: a 16-iteration loop
// over a 0x10 stride writing +0x00, +0x04 and +0x0c and leaving +0x08 alone. Reading that back gives
// the ctor exactly -- three assignments in the OG's store order, and f8 deliberately NOT assigned
// (a fourth store would change both the size and the shape).
//
// The array was `extern` here until now; it is DEFINED here because this TU owns its initialiser.
// ATTRIBUTION: sandwiched between rowed src/materialanimators functions, and the consumer signal is
// TU-EXCLUSIVE -- every reference to 0x00570b18 in the whole image is inside this file
// (cGameManager::AddToTankTrackAnimator 0x0045edf0 and ::RemoveFromTankTrackAnimator 0x0045ee30).
inline sTankTrackLink::sTankTrackLink()
{
    obj  = 0;
    phys = 0;
    id   = -1;
}

sShieldLink           ShieldLinks[190];     // 0x00570490
sTankTrackLink        TankTrackLinks[16];   // 0x00570b18  -- DEFINITION (was extern)

// cGameManager::AddToShieldAnimator(cRenderObject*, float)  (OG 0x0045e930, 0x2c bytes; PS2 0x00364ca0)
// Append a render object and its animation rate to the shield-animator table, unless it is already full
// (190 entries). Body-confirmed 1:1 against the twin; PC stores the object first then the rate, where PS2
// stores the rate first -- PC order is the deliverable.
void cGameManager::AddToShieldAnimator(cRenderObject *obj, float rate)
{
    if (NumShieldLinks != 190) {
        sShieldLink *p = &ShieldLinks[NumShieldLinks];
        ++NumShieldLinks;
        p->obj = obj;
        p->rate = rate;
    }
}

// cGameManager::RemoveFromShieldAnimator(cRenderObject*)  (OG 0x0045e960, 0x4a bytes; PS2 0x00364ce0)
// Drop every link for `obj` by SWAP-REMOVE: overwrite the hit with the last live entry and shrink the count,
// WITHOUT advancing the cursor -- the swapped-in entry must be re-tested. The PC steps back with `i--` inside
// the counted loop (OG `dec edx` / `inc edx`); the PS2 decompile shows the same thing folded into an `else`.
void cGameManager::RemoveFromShieldAnimator(cRenderObject *obj)
{
    for (int i = 0; i < NumShieldLinks; i++) {
        if (ShieldLinks[i].obj == obj) {
            NumShieldLinks--;
            ShieldLinks[i] = ShieldLinks[NumShieldLinks];
            i--;
        }
    }
}

// cGameManager::SetShieldAnimator(cRenderObject*, float)  (OG 0x0045e9b0, 0x29 bytes, `ret 8` at
// 0x0045e9d6 then SEVEN `90`; PS2 SetShieldAnimator__12cGameManagerFP13cRenderObjectf @0x00364d50) --
// the third of the shield trio: retune the rate on EVERY link that names `obj`.
//
// **IT DOES NOT STOP AT THE FIRST HIT.** The OG's `add eax,8` / `dec ecx` / `jnz` runs unconditionally
// after the store, so a duplicate object gets every one of its links updated. There is no `break`.
//
// The loop is a plain `for`: the OG's `test ecx,ecx` / `jle` in front of a bottom-tested `dec`/`jnz` loop is
// what /O2 makes of one.
//
// The OG walks a cursor that starts at `&ShieldLinks[0].rate` and reads the object back through
// `[eax-4]`; that is MSVC's own strength reduction of the array index, not a source-level base pointer.
void cGameManager::SetShieldAnimator(cRenderObject *obj, float t)
{
    int n = NumShieldLinks;
    int i;
    for (i = 0; i < n; i++) {
        if (ShieldLinks[i].obj == obj)
            ShieldLinks[i].rate = t;
    }
}

// cGameManager::AddToTankTrackAnimator(cRenderObject*, cMobilePhysics*, int)
// (OG 0x0045edf0, 0x3a bytes; PS2 0x00365280)
// The direct counterpart of AddToShieldAnimator above: append unless the table is full, with the count
// bumped BEFORE the stores (the OG writes the count back before it touches the record). Store order is the
// OG's -- +0x00, +0x04, +0x0c, then the zero at +0x08.
void cGameManager::AddToTankTrackAnimator(cRenderObject *obj, cMobilePhysics *phys, int id)
{
    if (NumTankTrackLinks != 16) {
        sTankTrackLink *p = &TankTrackLinks[NumTankTrackLinks];
        ++NumTankTrackLinks;
        p->obj = obj;
        p->phys = phys;
        p->id = id;
        p->f8 = 0;
    }
}

// cGameManager::RemoveFromTankTrackAnimator(cRenderObject*)  (OG 0x0045ee30, 0x5d bytes; PS2 0x003652c0)
// The same swap-remove as RemoveFromShieldAnimator above, over the 16-byte tank-track record: on a hit,
// copy the last live entry over the hit as a WHOLE-STRUCT assignment and shrink, without advancing the
// cursor. ebx/ebp/edi are pushed only inside the `n > 0` arm, so the early exit pops esi alone and skips
// the count writeback entirely.
void cGameManager::RemoveFromTankTrackAnimator(cRenderObject *obj)
{
    for (int i = 0; i < NumTankTrackLinks; i++) {
        if (TankTrackLinks[i].obj == obj) {
            NumTankTrackLinks--;
            TankTrackLinks[i] = TankTrackLinks[NumTankTrackLinks];
            i--;
        }
    }
}


// STATE (2026-10-19, lock agent Ohm VII): IMPLEMENTED, NOT BYTE-MATCHED, NO GOLDEN. Row 0x0045ee90 is
// REIMPLEMENTED with src filled in; it is NOT blessed and must not be relabelled DONE or BLOCKED.
// Measured with backend base + this TU's pinned flags (/O2 /Gd /Gy- /GF- /Zl): skeleton 64.7 /
// register-normalized 57.9 / CONTROL-FLOW 100.0, OG 461 insns vs ours 454. Progression for this file:
// Montgolfier VI 53.7/46.9/93.1 at 444 -> Montgolfier VII 58.1/51.4/93.1 at 458 -> Ohm VII
// 64.7/57.9/100.0 at 454. THE FRAME NOW MATCHES: "sub esp,0x50" (it was 0x44, then 0x5C).
// WHAT THIS RUN CHANGED (each one measured; together they are what moved 58.1 -> 64.7):
//  (1) VTABLE PLACEHOLDER. sPortalRenderObject was one slot SHORT ahead of curVertex, so curVertex
//      emitted +0x54 and reposition +0x8C where the OG emits +0x58 and +0x90. One placeholder slot at
//      +0x54 (the OG emits NO call there) fixed 4 curVertex sites and 1 reposition site at once.
//  (2) COMPARE OPERAND ORDER in the min/max walk: "if (P.x > v[0])" / "if (Q.x < v[0])", not the
//      mirrored "v[0] < P.x". Same semantics, and it is what took control-flow 93.1 -> 100.0.
//  (3) pos IS EIGHT BYTES, NOT TWELVE: float pos[2], cast at the call. The OG writes [0] and [1] at
//      F+14/F+18 and the next local starts at F+1C, so a 3-float Vector does not fit the frame.
//      [inferred] -- falsified the moment the OG is seen writing a third dword in that block.
//  (4) OUTER LOOP as cursor + countdown ("entry = list->entries; for (i = outer; i > 0; i--,
//      entry++)"), which is what produced the matching 0x50 frame.
// STILL TRUE FROM THE PREVIOUS RUN (do not undo without re-measuring): P/Q must be DEFAULT-CONSTRUCTED
// and then ASSIGNED FROM TEMPORARIES -- "P = sPortalVec(...)" on a class WITH a user-declared dtor is
// the only spelling found that materialises the temp and copies it dword-by-dword like the OG's insns
// 138-157; copy-init constructs in place and costs the frame 12 bytes. And the two LAYOUT pads
// (record::obj at +0x0C, entry::count/records at +0x08/+0x10) are load-bearing: without them the
// walks emit add 38h/10h instead of the OG's add 3Ch and its [ebp+8], [ebp+10h] loads.
// RULED OUT BY MEASUREMENT, not by argument: dropping the cached gpRenderer local, restoring it,
// naming vs inlining dx/dy, every position pos can be declared in, backend sp5 (identical) and pack
// (worse), and "char name[7] = PORTAL" versus "char name[8]" + memcpy(7) -- that last pair produced
// BYTE-IDENTICAL codegen, so the copy is not spelled wrong, it is SCHEDULED wrong.
// FIRST DIVERGENCE IS NOW INSN #67 AND EVERYTHING AFTER IT IS CASCADE. The OG copies the 7-byte name
// literal dword-word-byte into F+08/F+0C/F+0E and INTERLEAVES that copy with the gpRenderer and
// portalLink loads (its esi is live from insn 4); ours groups 3 loads then 3 stores at F+0C/F+10/F+12
// and picks edx for the renderer. That is MSVC6 register allocation, not a source spelling.
// AFTER THAT, TWO CLASSES. (a) The OG keeps the outer byte-offset cursor and the outer countdown in
// the DEAD ARG SLOTS F+54/F+58 (insn 84 "mov [esp+100],0", insn 85 "mov [esp+104],eax") and biases
// the inner record cursor with "lea ebp,[ecx+6]" so flags reads [ebp+0] and matId [ebp-2]; ours keeps
// them in ebx/ebp and reads [edi+6]/[edi+4]. Same memory, different cursor. (b) The OG keeps dx on the
// FPU stack across the dy computation -- fld Q.x / fsub P.x, fld Q.y / fsub P.y, fstp dy, fld 1.0f,
// fdiv st,st(1), fstp invX, fstp st(0), fld 1.0f, fdiv dy, fstp invY -- where ours folds BOTH
// reciprocals into "fdivr dword ptr [1.0f]". That is 3-4 of the 7-insn deficit. The constant at
// 0x0052f2d0 IS 1.0f (verified), so this is scheduling, not a value bug.
// ESCALATED, NOT PATCHED: include/Renderer.h declares GetPlatformSpecificGeometry at vtable slot 89
// (+0x164); this body calls [reg+0x168] (slot 90). The header is shared by many TUs, so the conflict
// is recorded and left for the spine owner. It costs 2 instructions here.
// NO spine edit is needed and none was made: mode 2 writes through the TU-local sPortalPropBlock
// views, so include/Textures.h stays UNTOUCHED -- the queue item's stated spine "prerequisite" is moot.
// ============================================================================================
// PortalMaterialAnimator(cMaterial *,int)  --  OG 0x0045ee90, 0x715 bytes; PS2 0x00365340 (0x7cc)
// Evidence: docs/evidence/materialanimators/evidence-0045ee90-portalmaterialanimator-2026-10-19.md
//
// ABI straight off the bytes: entry `mov al,[guard] / sub esp,0x50`, no register pickup, and all
// three exits are `mov eax,1 / add esp,0x50 / ret` with NO ret n -> __cdecl returning int, exactly
// the spine typedef at include/Renderer.h:26 (cMaterialAnimator). The function is only ever invoked
// through the renderer's animator slot: 2 push-sites, both in
// cGameManager::Register/UnregisterMaterialAnimators, and 0 direct `call rel32` sites (packet S9).
//
// THE SIX STATIC-INIT GUARD BLOCKS PROVE THE OG TYPES CARRY AN INLINE EMPTY DESTRUCTOR.
// Each block is `test bit / jnz / push <dtor stub> / or bit / mov guard,dl / call 0x00519f5e`
// against ONE guard byte (0x00570a80, bits 0x01..0x20). MSVC 6 emits that shape (per-function guard
// byte + atexit registration) only for a FUNCTION-LOCAL STATIC whose class has a destructor: a toolchain
// probe with these exact six declarations reproduces all six blocks, in declaration order, with bits
// 1,2,4,8,0x10,0x20, and the same declarations WITHOUT a destructor emit NO block at all. LR2.MAP names
// no ~Vector/~Matrix symbol -- an inline empty dtor is never emitted out-of-line -- so the destructor
// is [inferred] and is carried ONLY by the TU-local views below: Maths.h Vector/Matrix is shared by
// 137 TUs (tools/header_closure.py Maths.h -> CLOSURE: 137 TUs), and declaring a destructor there would
// bolt a guard+atexit onto every static of those types program-wide.
//
// Declaration ORDER is load-bearing: the guard bits follow declaration order and the OG puts the two
// ZEROING ctors (Translation, Rotation) at bits 0x04/0x08 -- third and fourth. Translation/Rotation
// are built with the 3-float ctor (that is the three `mov [x],0` stores inside their blocks);
// Up/Right are default-constructed (their blocks store nothing -- Vector(){} is empty, see Maths.h).
// ============================================================================================

// [inferred] TU-local view of the OG Vector / Matrix statics. Layout from the OG stores, destructor
// from the atexit registration, deliberately NOT the spine types (see the note above).
struct sPortalVec {
    float x, y, z;
    sPortalVec() {}
    sPortalVec(float X, float Y, float Z) : x(X), y(Y), z(Z) {}
    ~sPortalVec() {}
};
struct sPortalMat {
    float m[9];
    ~sPortalMat() {}
};

// The prop block as this animator WRITES it: four 16-byte groups assigned as whole structs (the OG
// materialises a stack temp and copies four dwords per group -- mode 2 below), then the +0x44 float
// and the +0x48 int. The float-typed ctor is what makes `= sPortalQuad(0.7f)` a fill-temp-then-copy
// instead of four scalar stores; the SPINE block stays POD on purpose (src/hud/Hud.cpp stack-builds
// one and must not gain ctor stores).
struct sPortalQuad {
    float v[4];
    sPortalQuad(float f) { v[0] = v[1] = v[2] = v[3] = f; }
};
struct sPortalPropBlock {           // +0x00, 0x4c == cMatPropBlock
    sPortalQuad g0;                 // +0x00..+0x0c
    sPortalQuad g1;                 // +0x10..+0x1c
    sPortalQuad g2;                 // +0x20..+0x2c
    sPortalQuad g3;                 // +0x30..+0x3c   PC writes 0.7f, PS2 writes 3.5f -> PC WINS
    float       f40;                // +0x40  [meaning TODO -- every writer here stores 0]
    float       f44;                // +0x44
    int         i48;                // +0x48
};
struct sPortalMaterial {            // +0x00, 0x5c == cMaterial
    sPortalPropBlock props;         // +0x00
    char             name[8];       // +0x4c
    int              animator;      // +0x54
};

// [inferred] The renderer render-list. No oracle name exists for the holder, the 0x14 entry or the
// 0x3c record (packet T1); offsets only, each cited from the OG load/store that proves it.
struct sPortalRenderRecord {        // inner stride 0x3c (OG `add ebp,0x3c`)
    int                           id0;     // +0x00  [meaning TODO]
    short                         matId;   // +0x04  read with movsx -> SIGNED material index
    unsigned char                 flags;   // +0x06  bit 0x20 set here [meaning TODO -- packet T6]
    unsigned char                 pad7;
    unsigned char                 pad8[4]; // +0x08  PAD: the OG reads the object at [record+0x0c]
    struct cPortalRenderObject   *obj;     // +0x0c
    unsigned char                 rest[0x3c - 0x10];
};
struct sPortalRenderEntry {         // outer stride 0x14 (OG `add ecx,0x14`)
    int                    id0;     // +0x00  [meaning TODO]
    int                    pad4;    // +0x04  PAD: the OG reads the count at [entry+0x08]
    int                    count;   // +0x08  inner count (guard `test/jle`)
    int                    idc;     // +0x0c  [meaning TODO]
    sPortalRenderRecord   *records; // +0x10
};
struct sPortalRenderList {
    unsigned char         padc[0x0c];
    sPortalRenderEntry   *entries;  // +0x0c  outer base
    unsigned char         pad20[0x20 - 0x10];
    int                   count;    // +0x20  outer count (guard `test/jle`)
};
struct sPortalListLink {            // *(gpRenderer+0x4cc); only +0x08 is read (packet T2 still open)
    unsigned char            pad8[0x08];
    sPortalRenderList       *list;  // +0x08
};
struct sRendererPortalView {        // TU-local OFFSET view of cRenderer -- only +0x4cc is touched here
    unsigned char        pad4cc[0x4cc];
    sPortalListLink     *portalLink;// +0x4cc
};

// The render object the record owns. LR2.MAP has NO addressed __vt for cRenderObject, so this claims
// NO slot count: the seven slots below are a retail observation whose index alignment with PS2 was
// verified pair-by-pair by the packet (0xc/0x10/0x38/0x54/0x58/0x5c/0x94). Placeholder virtuals, used
// only to emit the vcall at the measured slot.
struct cPortalRenderObject {
    virtual void v0() {}
    virtual int  slot1(int, int, int);                  // +0x04  body continues only when it == 1
    virtual void slot2(int);                            // +0x08  push 1 after a successful update [inferred]
    virtual void v3() {}  virtual void v4() {}  virtual void v5() {}  virtual void v6() {}
    virtual void v7() {}  virtual void v8() {}  virtual void v9() {}  virtual void v10() {}
    virtual void v11() {}
    virtual int  vertexCount();                         // +0x30  int, guard `test/jle`
    virtual void v13() {} virtual void v14() {} virtual void v15() {}
    virtual void v16() {} virtual void v17() {} virtual void v18() {}
    virtual void beginVertices(int);                    // +0x4c  called twice, arg 0
    virtual void nextVertex();                          // +0x50  OG `call [edx+80]`
    virtual void v19() {}                               // +0x54  placeholder: the OG emits no call here
    virtual float *curVertex();                         // +0x58  OG `call [edx+88]` -> float[3]
    virtual void v23() {} virtual void v24() {} virtual void v25() {}
    virtual void v26() {} virtual void v27() {} virtual void v28() {}
    virtual void v29() {} virtual void v30() {} virtual void v31() {}
    virtual void v32() {} virtual void v33() {} virtual void v34() {}
    virtual void v35() {}
    virtual void reposition(int, sPortalVec *);         // +0x90  only [0] and [1] are stored (packet T3)
};

#include "Textures.h"      // cMaterial / cMatPropBlock (the 0x4c prop block mode 2 initialises)
#include "Maths.h"         // Vector / Matrix -- only as the argument types of Matrix::RotAnglesToMatrix
#include "Random.h"        // cRandomWrapper::GetNonCriticalRandFloat (ShaftsMaterialAnimator)
#include <string.h>        // memcpy / strcmp

#include <math.h>          // sin / sqrt (the real CRT header, not a hand declaration)
#include "FloatToInt.h"    // FloatToInt (TankTrackMaterialAnimator)
#include "MobilePhysics.h" // cMobilePhysics::m_vel / GetRotationMat (TankTrackMaterialAnimator)
#pragma intrinsic(sin)          // the OG has NO call at any of the three sine sites -- bare `fsin`
#pragma intrinsic(strcmp)       // and the name compare is the inline 2-bytes-at-a-time walk

int __cdecl PortalMaterialAnimator(cMaterial *m, int mode)
{
    static sPortalMat RotationMatrix;                       // 0x00570360 (0x24)
    static sPortalMat RotationMatrix2;                      // 0x00570468 (0x24)
    static sPortalVec Translation(0.0f, 0.0f, 0.0f);        // 0x00570ab0
    static sPortalVec Rotation(0.0f, 0.0f, 0.0f);           // 0x00570af8
    static sPortalVec Up;                                   // 0x00570408
    static sPortalVec Right;                                // 0x00570b08
    static float      Intensity;                            // 0x00570c34
    static float      Scale = 1.0f;                         // 0x00543640 -- .data, so NO guard block
    static float      XAngle;                               // 0x00570c38
    static float      YAngle;                               // 0x00570c3c
    static float      XOffset;                              // 0x00570c40
    static float      YOffset;                              // 0x00570c44

    if (mode == 0) {
        char name[8];
        memcpy(name, "PORTAL", 7);      // dword+word+byte, exactly as the OG copies the 7-byte literal
        float pos[2];     // the reposition() argument. THE OG ALLOCATES IT 8 BYTES, NOT 12: it sits at
                          // F+14/F+18 and F+1C -- the slot a 12-byte Vector would put its .z in -- is the
                          // max-accumulator/invX slot. [inferred] two-float local; falsified if the OG is
                          // ever seen writing a third dword here.

        cRenderer *renderer = gpRenderer;
        sPortalRenderList *list = ((sRendererPortalView *)renderer)->portalLink->list;
        int outer = list->count;
        if (outer > 0) {
            sPortalRenderEntry *entry = list->entries;
            for (int i = outer; i > 0; i--, entry++) {
                int inner = entry->count;
                if (inner > 0) {
                    for (int j = 0; j < inner; j++) {
                        sPortalRenderRecord *rec = &entry->records[j];
                        cMaterial *mat = gpRenderer->GetMaterial(rec->matId);
                        if (mat == 0 || strcmp(mat->name, name) != 0)
                            continue;
                        cPortalRenderObject *obj = rec->obj;
                        rec->flags |= 0x20;
                        if (obj->slot1(0, 0, 0) != 1)
                            continue;
                        obj->beginVertices(0);

                        // THE OG ASSIGNS FROM A TEMPORARY, IT DOES NOT COPY-INITIALISE. The three
                        // immediates go to stack temps that are reloaded and copied dword by dword
                        // into P/Q (measured: copy-init constructs in place and the frame comes out
                        // 12 bytes short, sub esp,44h vs the OG's sub esp,50h; default-construct plus
                        // assignment-from-temporary reproduces the temp+copy and the 0x50 frame).
                        sPortalVec P;
                        sPortalVec Q;
                        P = sPortalVec(2147483648.0f, 2147483648.0f, 2147483648.0f);
                        Q = sPortalVec(-2147483648.0f, -2147483648.0f, -2147483648.0f);

                        int n = obj->vertexCount();
                        for (int k = n; k > 0; k--) {
                            float *v = obj->curVertex();
                            if (P.x > v[0]) P.x = v[0];
                            if (P.y > v[1]) P.y = v[1];
                            if (P.z > v[2]) P.z = v[2];
                            v = obj->curVertex();
                            if (Q.x < v[0]) Q.x = v[0];
                            if (Q.y < v[1]) Q.y = v[1];
                            if (Q.z < v[2]) Q.z = v[2];
                            obj->nextVertex();
                        }

                        float dx = Q.x - P.x;
                        float dy = Q.y - P.y;
                        float invX = 1.0f / dx;
                        float invY = 1.0f / dy;
                        obj->beginVertices(0);
                        n = obj->vertexCount();
                        for (int k2 = n; k2 > 0; k2--) {   // distinct name: MSVC6 leaks the for-init into fn scope
                            float *v = obj->curVertex();
                            float fx = ((v[0] - P.x) * invX - 0.5f + XOffset) * Scale;
                            v = obj->curVertex();
                            float fy = ((v[1] - P.y) * invY - 0.5f + YOffset) * Scale;
                            pos[0] = fy * Right.y + Right.x * fx + 0.5f;
                            pos[1] = fy * Up.y + Up.x * fx + 0.5f;
                            obj->reposition(0, (sPortalVec *)pos);
                            obj->nextVertex();
                        }
                        obj->slot2(1);
                    }
                }
            }
        }
        // vtable slot 89 (+0x168). The spine's attested NAME for that slot index; the arg TYPES are
        // TODO there and are [inferred] here from the pushed operands: (int mode, Matrix *, Vector *).
        gpRenderer->GetPlatformSpecificGeometry(1, (int)&RotationMatrix, (int)&Translation);
        gpRenderer->GetPlatformSpecificGeometry(9, (int)&RotationMatrix, (int)&Translation);
        return 1;
    }

    if (mode == 1) {
        Rotation.z = Rotation.z + 0.004f;
        ((Matrix *)&RotationMatrix)->RotAnglesToMatrix(*(const Vector *)&Rotation);
        sPortalVec spin(0.0f, 0.0f, -Rotation.z * 3.0f);
        ((Matrix *)&RotationMatrix2)->RotAnglesToMatrix(*(const Vector *)&spin);

        Right.x = RotationMatrix2.m[0];
        Right.y = RotationMatrix2.m[3];
        Right.z = RotationMatrix2.m[6];
        Up.x = RotationMatrix2.m[1];
        Up.y = RotationMatrix2.m[4];
        Up.z = RotationMatrix2.m[7];

        float twoPi = 3.1415927f + 3.1415927f;   // `fadd st0,st0` on the PI literal, held on the stack
        Intensity = Intensity + twoPi / (float)(cAtomPhysics::PhysicsFPS * 8);
        XAngle    = XAngle    + twoPi / (float)(cAtomPhysics::PhysicsFPS * 10);
        YAngle    = YAngle    + twoPi / (float)(cAtomPhysics::PhysicsFPS * 14);

        Scale   = ((float)sin(Intensity * 0.5) * 0.5f + 0.5f) * 0.8f + 0.1f;
        float invScale = 1.0f - Scale;           // computed once, reused by both offsets (fmul st1)
        XOffset = invScale * ((float)sin(XAngle) * 0.5f);
        YOffset = invScale * ((float)sin(YAngle) * 0.5f);
        ((sPortalMaterial *)m)->props.f44 = (float)sin(Intensity) * 0.2f + 0.4f;
        return 1;
    }

    if (mode == 2) {
        sPortalMaterial *pm = (sPortalMaterial *)m;
        pm->props.g0 = sPortalQuad(0.0f);
        pm->props.g1 = sPortalQuad(0.0f);
        pm->props.g2 = sPortalQuad(0.0f);
        pm->props.g3 = sPortalQuad(0.7f);        // PC 0.7f / PS2 3.5f -- PC WINS for the PC deliverable
        pm->props.f44 = 0.4f;
        pm->props.i48 = 1;                       // integer immediate, no FPU (retail `c7 40 48 01`)
    }
    return 1;
}

// CrystalMaterialAnimator(cMaterial*,int)  (OG 0x0045e090, 0x1e5; PS2 0x003643d0)
// PS2 shape: three guarded function-local statics (matrix, translation, rotation; PS2 also guards the
// Intensity float, VC6 folds its zero into .bss), mode 0 hands the matrix/translation pair to the renderer
// for map types 1 and 9, mode 1 spins the rotation, rebuilds the matrix and pulses the first two colour
// groups from one sine.
int CrystalMaterialAnimator(cMaterial *material, int mode)
{
    static Matrix RotationMatrix;                       // 0x00570418
    static Vector Translation(0.0f, 0.0f, 0.0f);        // 0x005703c0
    static Vector Rotation(0.0f, 0.0f, 0.0f);           // 0x00570a88
    static float  Intensity = 0.0f;                     // 0x00570c18

    if (mode == 0) {
        gpRenderer->SetMapTypeTransform((eMapType)1, RotationMatrix, Translation);
        gpRenderer->SetMapTypeTransform((eMapType)9, RotationMatrix, Translation);
        return 1;
    }
    if (mode == 1) {
        Rotation.x += 0.0013f;
        Rotation.y += 0.0025f;
        Rotation.z += 0.004f;
        RotationMatrix.RotAnglesToMatrix(Rotation);
        Intensity += (PI + PI) / (float)(cAtomPhysics::PhysicsFPS * 8);
        float s = (float)sin(Intensity);
        float a = s * 0.15f + 0.45f;
        material->props.m_colour0 = sColour(a, a, a, a);
        s *= 0.5f;
        s += 0.5f;
        material->props.m_colour10 = sColour(s, s, s, s);
    }
    return 1;
}

// PC 0x0045e2b0, PS2 0x003645d0 -- the first crystal shares the plain crystal's animation.
int CrystalMaterialAnimator1(cMaterial *material, int mode)
{
    return CrystalMaterialAnimator(material, mode);
}

// CrystalMaterialAnimator2(cMaterial*,int)  (OG 0x0045e2d0, 0x1e1; PS2 0x003645e0)
// The plain crystal with a slower pulse (PhysicsFPS * 16) and a 0.3/0.7 second colour group: the PS2
// twin is the same body statement for statement, so it keeps CrystalMaterialAnimator's compound form.
int CrystalMaterialAnimator2(cMaterial *material, int mode)
{
    static Matrix RotationMatrix;                       // 0x00570388
    static Vector Translation(0.0f, 0.0f, 0.0f);        // 0x00570350
    static Vector Rotation(0.0f, 0.0f, 0.0f);           // 0x00570ac0
    static float  Intensity = 0.0f;                     // 0x00570c1c

    if (mode == 0) {
        gpRenderer->SetMapTypeTransform((eMapType)1, RotationMatrix, Translation);
        gpRenderer->SetMapTypeTransform((eMapType)9, RotationMatrix, Translation);
        return 1;
    }
    if (mode == 1) {
        Rotation.x += 0.0013f;
        Rotation.y += 0.0025f;
        Rotation.z += 0.004f;
        RotationMatrix.RotAnglesToMatrix(Rotation);
        Intensity += (PI + PI) / (float)(cAtomPhysics::PhysicsFPS * 16);
        float s = (float)sin(Intensity);
        float a = s * 0.15f + 0.45f;
        material->props.m_colour0 = sColour(a, a, a, a);
        s *= 0.3f;
        s += 0.7f;
        material->props.m_colour10 = sColour(s, s, s, s);
    }
    return 1;
}

// ShieldMaterialAnimator(cMaterial*,int)  (OG 0x0045e520, 0x24e; PS2 0x003647f0) -- like MechShieldMaterialAnimator,
// and mode 1 also runs the colour of the shield once round the hue circle in five seconds.
int ShieldMaterialAnimator(cMaterial *material, int mode)
{
    static Matrix RotationMatrix;                       // 0x00570ad0
    static Vector Translation(0.0f, 0.0f, 0.0f);        // 0x005703b0
    static Vector Rotation(0.0f, 0.0f, 0.0f);           // 0x005703d0
    static unsigned int Hue = 0;                        // 0x00570c24  16.16 degrees
    static int HueStep = (360 << 16) / (cAtomPhysics::PhysicsFPS * 5);   // 0x005703ac

    if (mode == 0) {
        cRenderObject *obj = gpRenderer->currentObject;
        gpRenderer->SetMapTypeTransform((eMapType)1, RotationMatrix, Translation);
        int n = NumShieldLinks;
        sShieldLink *link = ShieldLinks;
        for (int i = 0; i < n; i++, link++) {
            if (link->obj == obj) {
                float rate = link->rate;
                material->props.m_unknown44 = rate;
                return 1;
            }
        }
    } else if (mode == 1) {
        Rotation.x += 0.03f;
        Rotation.y += 0.05f;
        Rotation.z += 0.02f;
        RotationMatrix.RotAnglesToMatrix(Rotation);
        Hue += HueStep;
        cRGBA colour = gpRenderer->ConvertHSVToBGR((int)(Hue >> 16) % 360, 1023, 1023);
        sColour &light = material->props.m_lightColour;
        light.r = (float)colour.r * (1.0f / 255.0f);
        light.g = (float)colour.g * (1.0f / 255.0f);
        light.b = (float)colour.b * (1.0f / 255.0f);
        light.a = (float)colour.a * (1.0f / 255.0f);
    }
    return 1;
}

// MechShieldMaterialAnimator(cMaterial*,int)  (OG 0x0045e7a0, 0x152; PS2 0x00364b20)
// PS2 shape: mode 0 takes the renderer's current object, hands over the map transform, then gives the
// material the rate of the first shield link naming that object; mode 1 spins the rotation.
int MechShieldMaterialAnimator(cMaterial *material, int mode)
{
    static Matrix RotationMatrix;                       // 0x00570440
    static Vector Translation(0.0f, 0.0f, 0.0f);        // 0x005703e0
    static Vector Rotation(0.0f, 0.0f, 0.0f);           // 0x005703f8

    if (mode == 0) {
        cRenderObject *obj = gpRenderer->currentObject;
        gpRenderer->SetMapTypeTransform((eMapType)1, RotationMatrix, Translation);
        sShieldLink *link = ShieldLinks;
        for (int i = 0; i < NumShieldLinks; i++, link++) {
            if (link->obj == obj) {
                float rate = link->rate;
                material->props.m_unknown44 = rate;
                return 1;
            }
        }
    } else if (mode == 1) {
        Rotation.x += 0.03f;
        Rotation.y += 0.05f;
        Rotation.z += 0.02f;
        RotationMatrix.RotAnglesToMatrix(Rotation);
    }
    return 1;
}

// ShaftsMaterialAnimator(cMaterial*,int)  (OG 0x0045e9e0, 0x214; PS2 0x00364da0)
// PS2 shape: four guarded statics (Angle, AngleDelta, Scale, Emissive -- VC6 folds the two constant ones
// into .bss/.data), mode 0 clears the first two colour groups and lights the fourth with Emissive, mode 1
// advances the angle and, once per turn, re-rolls the flicker scale from the non-critical random stream.
int ShaftsMaterialAnimator(cMaterial *material, int mode)
{
    static float   Angle = 0.0f;                                                 // 0x00570c28
    static float   AngleDelta = (PI * 0.5f) / ((float)cAtomPhysics::PhysicsFPS * 2.0f);   // 0x00570348
    static float   Scale = 0.25f;                                                // 0x0054363c
    static sColour Emissive;                                                     // 0x00570a98

    if (mode == 0) {
        material->props.m_colour0 = sColour(0.0f, 0.0f, 0.0f, 0.0f);
        material->props.m_colour10 = sColour(0.0f, 0.0f, 0.0f, 0.0f);
        material->props.m_lightColour = Emissive;
    } else if (mode == 1) {
        Angle += AngleDelta;
        if (Angle > PI + PI) {
            Angle -= PI + PI;
            if (0.8f < cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat())
                Scale = 0.4f;
            else
                Scale = 0.25f * cRandomWrapper::GetRandomWrapper()->GetNonCriticalRandFloat();
        }
        float e = (float)sin(Angle) * Scale + 0.5f;
        Emissive = sColour(e, e, 0.0f, 0.0f);
    }
    return 1;
}

// TankTrackMaterialAnimator(cMaterial*,int)  (OG 0x0045ec40, 0x1a8; PS2 0x00364fe0)
// PS2 shape: mode 1 only flags an update; the next mode 0 first advances every link's 16.16 track offset
// (f8) by the vehicle's forward speed -- the velocity's component along the body's third matrix column,
// clamped to +-0.6 -- then, for the link of the object being rendered, sets its texture's animation frame.
int TankTrackMaterialAnimator(cMaterial *material, int mode)
{
    static int Update = 0;                              // 0x00570c30

    if (mode == 0) {
        cRenderObject *obj = gpRenderer->currentObject;
        if (Update == 1) {
            for (int i = 0; i < NumTankTrackLinks; i++) {
                cMobilePhysics *phys = TankTrackLinks[i].phys;
                Vector vel = phys->m_vel;
                float lenSq = vel.GetLengthSquared();
                float speed;
                if (lenSq > 0.001f) {
                    Matrix *m = phys->GetRotationMat();
                    Vector fwd(m->m[2], m->m[5], m->m[8]);
                    float len = (float)sqrt(lenSq);
                    vel *= 1.0f / len;
                    speed = len * vel.Dot(fwd) * 0.02f;
                    if (speed > 0.6f)
                        speed = 0.6f;
                    else if (speed < -0.6f)
                        speed = -0.6f;
                } else {
                    speed = 0.0f;
                }
                TankTrackLinks[i].f8 += FloatToInt(speed * 65536.0f);
            }
            Update = 0;
        }
        sTankTrackLink *link = TankTrackLinks;
        for (int i = 0; i < NumTankTrackLinks; i++, link++) {
            if (link->obj == obj) {
                sTextureBind *bind = gpRenderer->GetTextureBind(link->id, 1);
                if (bind)
                    bind->tex->SetAnimationFrame(link->f8);
                return 1;
            }
        }
    } else if (mode == 1) {
        Update = 1;
    }
    return 1;
}

// PC 0x0045f610, PS2 0x00365b10.
void cGameManager::RegisterMaterialAnimators()
{
    gpRenderer->RegisterMaterialAnimator((unsigned char *)"CRYSTL", CrystalMaterialAnimator);
    gpRenderer->RegisterMaterialAnimator((unsigned char *)"CRYSTL1", CrystalMaterialAnimator1);
    gpRenderer->RegisterMaterialAnimator((unsigned char *)"CRYSTL2", CrystalMaterialAnimator2);
    gpRenderer->RegisterMaterialAnimator((unsigned char *)"SHIELD", ShieldMaterialAnimator);
    gpRenderer->RegisterMaterialAnimator((unsigned char *)"MSHIELD", MechShieldMaterialAnimator);
    gpRenderer->RegisterMaterialAnimator((unsigned char *)"SHAFTS", ShaftsMaterialAnimator);
    gpRenderer->RegisterMaterialAnimator((unsigned char *)"TRACKS", TankTrackMaterialAnimator);
    gpRenderer->RegisterMaterialAnimator((unsigned char *)"PORTAL", PortalMaterialAnimator);
}

// PC 0x0045f6c0, PS2 0x00365bd0.
void cGameManager::UnregisterMaterialAnimators()
{
    gpRenderer->UnregisterMaterialAnimator(PortalMaterialAnimator);
    gpRenderer->UnregisterMaterialAnimator(TankTrackMaterialAnimator);
    gpRenderer->UnregisterMaterialAnimator(ShaftsMaterialAnimator);
    gpRenderer->UnregisterMaterialAnimator(MechShieldMaterialAnimator);
    gpRenderer->UnregisterMaterialAnimator(ShieldMaterialAnimator);
    gpRenderer->UnregisterMaterialAnimator(CrystalMaterialAnimator2);
    gpRenderer->UnregisterMaterialAnimator(CrystalMaterialAnimator1);
    gpRenderer->UnregisterMaterialAnimator(CrystalMaterialAnimator);
}
