// PS2Lighting.cpp -- the cLight family. PS2 oracle: PS2 Lighting.cpp.
//
// RENAMED FROM Lighting.cpp AT t1258, AND THE FIRST LINE WAS STALE BY NINE BODIES: it still read
// "EMPTY PENDING RE-LOCATION" from a 2026-08-01 correction, while the file holds cLight::SwitchLight,
// the three *Light::SetLightInfo overloads and five PC-named sLightTable helpers.
//
// `Lighting.cpp` AND `PS2 Lighting.cpp` ARE TWO DIFFERENT ORACLE COMPILANDS (t1235). Every one of
// this file's four oracle-named bodies is attested `found in PS2 Lighting.cpp`, and NOT ONE of the
// eleven rows LR2.MAP attributes to plain `Lighting.cpp` -- the cRegisterLight* family at
// 0x004ff980..0x005001a0 -- has a `src` at all: that compiland is entirely unreconstructed, so
// nothing was displaced by taking this name.
//
// ⚠ include/Lighting.h KEEPS ITS NAME: seven files include it, a header need not match a compiland,
// and it declares types for both halves of the split.
//
// **CORRECTION 2026-08-01 (retained for the record).** This file once held one function,
// `cRegisterLightSpot::MakeGameObj` @0x478b60.
// That address is actually `cRegisterLaser::MakeGameObj` (Laser.cpp), and the ctor it calls (0x00478110)
// is cLaserEffect's -- both moved to src/laser/Laser.cpp. See include/Lighting.h for the three checks that
// settle it. The real cRegisterLightSpot::MakeGameObj is ~484 bytes on PS2 and has not been located on PC.
//
// The golden that lived here moved with the code and was re-blessed under the corrected mangled name.

#include "PS2Renderer.h"  // gMDRenderer (0x0058b140): pDevice @+0x7b0, the sPCLight pool @+0xc6290
#include "Lighting.h"
#include "LightTable.h"   // sLightTable::SetColour4dfec0 view (its body is in the Rendering.cpp TU)

// 03.12.2026 RAW CLEANUP: the old notes below speak of `g_lightTable58b140` / `g_lightHost58b8f0` and of
// sLightRecord / a __stdcall "host table". Those were views of ONE object: 0x0058b140 is gMDRenderer, the
// "host" pointer at 0x0058b8f0 is its member pDevice (+0x7b0), and the host table's +0xb0/+0xb8/+0xc8 slots
// are IDirect3DDevice8::SetLight / LightEnable / SetRenderState (COM methods are __stdcall with `this`
// pushed leftmost -- exactly the shape 30j pinned). The per-light record is sPCLight (flags/slot, range,
// D3DLIGHT8). The byte-shape notes stay valid; only the spellings changed.

// ---------------------------------------------------------------------------------------------------
// The two globals SwitchLight reaches, both named POSITIONALLY -- neither is oracle-attested.
//
//   0x0058b140 is an OBJECT, not a pointer: the OG addresses it with `mov ecx,0x0058b140`, i.e. it IS the
//   receiver (30i/30v/30w). Its method 0x004bf840 maps the light id at cLight+0x38 to a per-light record.
//   0x0058b8f0 is a POINTER to an object whose FIRST member is a dispatch table: the OG does
//   `mov eax,[0x0058b8f0]` then `mov ecx,[eax]` / `call [ecx+0xb8]` (30j).
//
// The dispatch at +0xb8 is NOT a thiscall -- the object is pushed as an explicit LEFTMOST argument while
// ecx holds the TABLE, and there is no `add esp,N` after the call, so the callee cleans up: __stdcall
// through a function-pointer table, not a C++ virtual.

// sLightVec4, sLightHost, sLightHostTable and sLightTable MOVED TO include/LightTable.h AT t1289.
// They are needed by TWO TUs, not one: 0x004dfec0 belongs to the Rendering.cpp TU (t1287) and its
// definition is a METHOD of sLightTable, so the view has to be visible there too. Copying it into a
// second .cpp would leave two TU-local views of one layout with nothing keeping them in step -- the
// t1245/t1281 two-spellings defect, but on a STRUCT LAYOUT. One definition, one header, two includers.
// ⚠ Deliberately NOT in include/Lighting.h, which seven files include: see LightTable.h for why.

// 0x004beef0 is a FREE __cdecl function, not a method: the OG sets no ecx for it and the CALLER cleans up
// (`add esp,8` after the call). Two arguments, leftmost is the resolved record.
extern void LightBind4beef0(D3DLIGHT8 *light, const cLight *src);

extern float g_pt00392157_53590c;   // 0x0053590c (= 0x3b808081, 1.0f/255.0f), read from the image

extern sLightTable  g_lightTable58b140;    // 0x0058b140 (= gMDRenderer; SetColour4dfec0 view only)

// **sLightTable::SetColour4dfec0 (OG 0x004dfec0) [declared-only] IS NOT IN THIS TU -- MOVED TO
// src/render/Rendering.cpp AT t1290.** It was written here at 34j because it COMPILES here at 95.0
// under this file's default flags and because its caller, cAmbientLight::SetLightInfo (0x004bedb0),
// lives here. **A CALLER DOES NOT DETERMINE A TU.** The address says otherwise and says it plainly:
// 0x004dfec0 sits 0x20000 above this file's own span (0x004bed30..0x004bf840), INSIDE the
// Rendering.cpp marker wall (0x004dc580 .. 0x004e63a0, t1287), immediately bracketed by
// cRenderer::PresentAndInvalidate (0x004dfb20) and cRenderer::BuildTransformSlot (0x004e18a0).
//
// ⚠ Its class stays here: the other THREE sLightTable methods (Lookup 0x004bf840, Resolve4bf7a0,
// Apply4bf7c0) are byte-DONE in this file. A class whose methods span two TUs is the documented
// god-object case (CLAUDE.md names cRenderer as exactly that), not a contradiction -- and
// `audit BY ADDRESS, never by name` is what decides it.
//
// The shared view lives in include/LightTable.h (t1289) so BOTH TUs see ONE definition of the
// layout; this file still calls the method below, through that same declaration.
// sLightTable::Apply4bf7c0(int, const float*, const float*, float)  (OG 0x004bf7c0, 0x73) -- write the
// weight, the position vector and the direction vector into the per-light record, then hand the record to
// the host. cDirectionalLight::SetLightInfo (31h) is the caller.
//
// FIRST FUNCTION IN THIS BAND WITH A ROWED NEIGHBOUR ON BOTH SIDES: Resolve4bf7a0 (31j) ends EXACTLY at
// 0x004bf7c0, and this body + 13 `90` pad bytes runs exactly to Lookup (31i) at 0x004bf840.
//
// SHAPES PINNED FROM THE BYTES:
//  (1) THE DISPATCH IS THE SAME __stdcall FUNCTION-POINTER-TABLE SHAPE AS SwitchLight'S (31f), but reached
//      through a MEMBER (this+0x7b0) instead of the global: `mov ecx,[ecx+0x7b0]` / `push ecx` (leftmost
//      argument) / `mov esi,[ecx]` (the TABLE) / `call [esi+0xb0]`, and NO `add esp` -- callee-cleaned.
//      The host is loaded ONCE, so it is a named local.
//  (2) EACH VECTOR IS COPIED VIA A BIASED CURSOR: the first element uses the full displacement
//      (`mov [eax+0xc62cc],ebx`) and a `lea esi,[eax+0xc62cc]` then serves elements 1 and 2 as [esi+4] and
//      [esi+8]. Plain element-wise assignment through a float* produces exactly that.
//  (3) The copies are INTERLEAVED with the argument pushes -- MSVC scheduling, free from source order.
#pragma auto_inline(off)
void cPS2Renderer::CommitLight(int id, const Vector *pos, const Vector *dir, float range)
{
    // Whole-vector copies (one scratch register, biased `lea` cursor): Vector and D3DVECTOR are the same
    // three floats, and the PC code hands the engine Vector straight to the D3D struct.
    lights[id].range = range;
    lights[id].light.Position = *(const D3DVECTOR *)pos;
    lights[id].light.Direction = *(const D3DVECTOR *)dir;
    IDirect3DDevice8 *dev = pDevice;
    dev->SetLight(id, &lights[id].light);
}
#pragma auto_inline(on)

// LightBind4beef0(int*, void*)  (OG 0x004beef0, 0x61) -- clear the 0x68-byte record, then lift the 3x3
// rotation out of the source transform (rows at +0x00 / +0x10 / +0x20) into the record's rows at +0x24 /
// +0x04 / +0x14. A FREE __cdecl function (`ret` with no operand, no ecx set at the call site, 31h).
//
// SHAPES PINNED FROM THE BYTES:
//  (1) The clear is MSVC's INLINE memset expansion for a constant size: `mov edx,0x68` / `mov eax,0` /
//      `shr ecx,2` / `jecxz` / `rep stosd` / `and ecx,3` / `jz` / `rep stosb`. That whole shape comes from
//      writing `memset(record, 0, 0x68)` -- the tail `rep stosb` is dead for a multiple of 4 but is still
//      emitted, which is why Ghidra reported an unreachable block at 0x004bef11.
//  (2) The nine copies are THREE 12-byte struct assignments, each shuttling through edx (31k's tell), NOT
//      nine element assignments.
//  (3) The destination rows are NOT in source order -- +0x24 takes row 0, +0x04 takes row 1, +0x14 takes
//      row 2 -- so they are written out individually.
// **SOLVED 2026-08-20 (34i). 31m's diagnosis was exactly right and its conclusion was exactly wrong.** It
// recorded the unsolved part as "the OG's inline memset expansion, which keeps the size in edx and
// re-derives ecx twice" -- correct -- and then parked it as a codegen floor. It is not a compiler
// expansion at all: **it is INLINE ASSEMBLY**, the same finding that cracked src/viz (34g/34h).
//
// **THE PROLOGUE IS THE PROOF, AND IT WAS VISIBLE THE WHOLE TIME.** `push ebp` / `mov ebp,esp` in a VC6
// /O2 function means a frame pointer was FORCED, and `__asm` is what forces it. Two corroborations here:
//   - `mov eax, 0` is assembled as the 5-byte `b8 00000000`. Any compiler emits `xor eax,eax`; MASM
//     emits literally what was written.
//   - the size sits in edx as an immediate and `shr ecx,2` / `and ecx,3` are still computed at RUNTIME.
//     A compiler that knew 0x68 was constant would have folded them to `mov ecx,0x1a`.
//
// **THIS IS A DIFFERENT MACRO FROM src/viz's `FMEMSET`, NOT THE SAME ONE.** There is no `and ecx,0ffh`
// byte-splat chain and no fill parameter round-tripped through a frame slot: the fill is written straight
// into eax as a literal and the destination is read straight from the function's own parameter slot. So
// the original had (at least) two fill helpers -- a general one and a zero-only one. Kept TU-local; a
// shared header would re-gate every dependent directory for no benefit.
#define FZERO(P, N)                         \
    __asm { mov  edx, N            }        \
    __asm { mov  eax, 0            }        \
    __asm { mov  ecx, edx          }        \
    __asm { mov  edi, P            }        \
    __asm { shr  ecx, 2            }        \
    __asm { jecxz fz_tail          }        \
    __asm { rep  stosd             }        \
    __asm { fz_tail:               }        \
    __asm { mov  ecx, edx          }        \
    __asm { and  ecx, 3            }        \
    __asm { jz   fz_done           }        \
    __asm { rep  stosb             }        \
    __asm { fz_done:               }

void LightBind4beef0(D3DLIGHT8 *light, const cLight *src)
{
    FZERO(light, 68h)
    // **NINE ELEMENT ASSIGNMENTS, NOT THREE STRUCT ASSIGNMENTS -- 31m's note (2) had this backwards.**
    // The OG folds every offset into the addressing mode (`mov edx,[eax+K]` / `mov [ecx+J],edx`) off ONE
    // base pointer per side. Written as three 12-byte struct assignments through casts of computed
    // addresses, VC6 materialises a fresh base with `lea`/`add` for each one and needs esi as a third
    // scratch -- which is what the first measurement showed. Two named base pointers plus constant
    // indices give the OG's shape and claim no layout.
    light->Ambient.r  = src->m_ambient.r;     // +0x24 <- +0x00
    light->Ambient.g  = src->m_ambient.g;
    light->Ambient.b  = src->m_ambient.b;
    light->Diffuse.r  = src->m_diffuse.r;     // +0x04 <- +0x10
    light->Diffuse.g  = src->m_diffuse.g;
    light->Diffuse.b  = src->m_diffuse.b;
    light->Specular.r = src->m_specular.r;    // +0x14 <- +0x20
    light->Specular.g = src->m_specular.g;
    light->Specular.b = src->m_specular.b;
}

// sLightTable::Resolve4bf7a0(int, int**)  (OG 0x004bf7a0, 0x20) -- hand back a pointer 8 bytes into the
// same per-light record Lookup returns. cDirectionalLight::SetLightInfo (31h) calls it and then writes 3 through the result.
//
// 0xc6298 IS NOT AN ARBITRARY CONSTANT: it is 0x1c4f * 0x70 + 8, i.e. exactly Lookup's array base bias
// plus 8. Written as the literal the `lea` encodes rather than as the factored expression -- the factored
// form would assert a source-level relationship the bytes do not show (the OG does NOT call Lookup here;
// there is no call at all, just arithmetic).
//
// SHAPES PINNED FROM THE BYTES:
//  (1) The `* 0x70` is strength-reduced by MSVC exactly as in Lookup (`lea [eax*8]` / `sub` / `shl 4`).
//  (2) ONE `lea eax,[edx+ecx+0xc6298]` folds `this`, the scaled index and the bias together.
//  (3) `handle` is read FIRST, but `out` is read LATE -- `mov ecx,[esp+8]` lands AFTER the whole address
//      is computed, immediately before the store (the 30f read-late-at-first-use shape).
#pragma auto_inline(off)
void cPS2Renderer::GetD3DLight(int id, D3DLIGHT8 **out)
{
    *out = &lights[id].light;
}
#pragma auto_inline(on)

// sLightTable::Lookup(int)  (OG 0x004bf840, 0x1b) -- map a light id to its record: a plain indexer into an
// array embedded in the manager, stride 0x70, biased by 0x1c4f elements. SwitchLight (31f) calls it.
//
// SHAPES PINNED FROM THE BYTES:
//  (1) THE MULTIPLY IS STRENGTH-REDUCED BY MSVC ITSELF: `lea eax,[edx*8]` / `sub eax,edx` / `shl eax,4`
//      is (8k - k) << 4 = 112k = 0x70*k. Writing the plain `* 0x70` produces it -- no hand-reduction.
//  (2) `this` IS ADDED LAST (`add eax,ecx` immediately before `ret 4`), and the id is read from [esp+4]
//      as the very first instruction, before anything else touches a register.
//
// auto_inline(off) because this TU's own SwitchLight calls it and the OG emits a real masked-reloc CALL;
// letting VC6 inline it here would silently break that banked match. Same guard RenderObject.cpp uses.
#pragma auto_inline(off)
sPCLight *cPS2Renderer::LookupLight(int id)
{
    return &lights[id];
}
#pragma auto_inline(on)

// cDirectionalLight::SetLightInfo()  (OG 0x004bef60, 0x7e) -- push the light's placement to the renderer:
// resolve the per-light record from the renderer handle at +0x90, bind it to the light's sub-object at
// +0x58, tag it 3, then hand the renderer a ZERO position vector, the direction at +0x94, and a 2^31 weight.
//
// NAME ORACLE-ATTESTED (t672). It was declared cLight::ApplyDirection [inferred] until then; the tag 3
// it writes is D3DLIGHT_DIRECTIONAL, and LR2.MAP has cDirectionalLight::SetLightInfo() 0x2231D0 nullary.
// The old name was refuted by its own body: this sets a TYPE, a position, a direction AND a range.
//
// SHAPES PINNED FROM THE BYTES:
//  (1) BOTH manager calls carry `mov ecx,0x0058b140` -- the SAME object SwitchLight's Lookup and
//      cAmbientLight::SetLightInfo's SetColour hang off. Ghidra printed neither receiver.
//  (2) 0x004beef0 IS A FREE __cdecl FUNCTION, not a method: no ecx is set and the CALLER cleans up with
//      `add esp,8`. Its two manager siblings are callee-cleaned. Three calls, two calling conventions.
//  (3) `test esi,esi / jz / lea eax,[esi+0x58] / jmp / xor eax,eax` IS AN UPCAST OF `this`, not
//      hand-written logic -- it is exactly what MSVC emits when a pointer is adjusted to a sub-object at a
//      non-zero offset and must stay null if the pointer was null. Written as the ternary rather than by
//      inventing an inheritance edge the tree has no evidence for.
//  (4) `push 0x4f000000` is a FLOAT LITERAL (2^31), not an integer constant.
//  (5) The three zero stores are emitted AFTER the four argument pushes, but `lea edx,[esp+8]` (the
//      vector's base) is computed BEFORE them and held across -- MSVC scheduling, free from plain source.
void cDirectionalLight::SetLightInfo()
{
    D3DLIGHT8 *rec;
    Vector zero;
    gMDRenderer.GetD3DLight(m_lightIndex, &rec);
    LightBind4beef0(rec, this);        // the null-guarded cLight upcast (3)
    rec->Type = D3DLIGHT_DIRECTIONAL;
    zero.x = 0.0f;
    zero.y = 0.0f;
    zero.z = 0.0f;
    gMDRenderer.CommitLight(m_lightIndex, &zero, &m_direction, 2147483648.0f);
}

// cPointLight::SetLightInfo()  (OG 0x004bee30, 0xbb bytes, ends 0x004beeea then FIVE `90`) -- push the
// point light's state to the renderer.
//
// NAME ORACLE-ATTESTED (t672). It was declared cLight::ApplyPosition [inferred] until then; the tag 1 it
// writes is D3DLIGHT_POINT, and LR2.MAP has cPointLight::SetLightInfo() 0x2230F0 nullary. It is the only
// one of the four that reads an attenuation at +0xa8.
//
// **IT IS cDirectionalLight::SetLightInfo's TWIN, AND THE DIFFERENCES ARE THE WHOLE POINT.** Same handle at +0x90, same
// null-guarded `this+0x58` upcast (the 31h shape MSVC emits for a sub-object adjustment that must stay
// null), same LightBind4beef0 call with the same argument order. Then it diverges:
//  (1) it tags the record with **1** where the directional body writes 3;
//  (2) it copies +0xa0 and +0xa8 into the record at +0x4c and +0x58, zeroes +0x54 and +0x5c, and writes
//      1.0f at +0x50 -- a block the directional body has no counterpart for;
//  (3) **the Apply4bf7c0 arguments are the OPPOSITE PAIRING**: the light's vector at +0x94 goes in as `v`
//      and the ZERO vector as `dir`, where the directional body passes zero as `v` and +0x94 as `dir`. That
//      swap is what makes this the position/point-light path.
// The weight argument is `[this+0xa0]` reinterpreted as a float, not a literal.
//
// NULLARY __thiscall: bare `ret`, ecx = this, nothing pushed. `add esp,8` after the LightBind4beef0 call
// confirms that callee is __cdecl and caller-cleaned, exactly as 34i banked it.
void cPointLight::SetLightInfo()
{
    D3DLIGHT8 *rec;
    Vector zero;
    gMDRenderer.GetD3DLight(m_lightIndex, &rec);
    LightBind4beef0(rec, this);
    // THE ZERO VECTOR IS SPLIT AROUND THE RECORD TAG, and that split is source, not scheduling: putting
    // all three stores AFTER `*rec = 1` costs the first two (95.9), and putting all three BEFORE costs
    // six (87.8). The OG writes two, tags, then writes the third.
    zero.x = 0.0f;
    zero.y = 0.0f;
    rec->Type = D3DLIGHT_POINT;
    zero.z = 0.0f;
    rec->Range = m_range.range;
    rec->Attenuation0 = 0.0f;
    rec->Attenuation1 = m_range.attenuation;
    rec->Attenuation2 = 0.0f;
    rec->Falloff = 1.0f;
    gMDRenderer.CommitLight(m_lightIndex, &m_position, &zero, m_range.range);
}

// cAmbientLight::SetLightInfo()  (OG 0x004bedb0, 0x7e) -- unpack the light's colour and upload it.
//
// NAME ORACLE-ATTESTED (t672). It was declared cLight::ApplyColour [inferred] until then. That name was
// descriptively fair -- the body really does only colour -- but its CLASS was wrong: a shared cLight
// helper would be called by its siblings, and NO light body calls this one. They all call 0x004beef0
// instead, which is the real shared colour bind. An AMBIENT light writes no D3D light record at all,
// only a colour, which is exactly this body; LR2.MAP has cAmbientLight::SetLightInfo() 0x223080 nullary
// and it is the smallest of the four at 0x6c. The colour is
// stored PACKED as four bytes at +0x8c..+0x8f; each is widened and scaled by 1/255 into four contiguous
// stack floats, and a pointer to the first is handed to the light manager.
//
// SHAPES PINNED FROM THE BYTES:
//  (1) THE CALL IS A THISCALL ON THE SAME MANAGER OBJECT AS SwitchLight'S LOOKUP: `mov ecx,0x0058b140`
//      sits at offset 53, well before the call. Ghidra rendered it `FUN_004dfec0(&local_10)` with no
//      receiver at all -- the sixth consecutive tick in which it dropped one.
//  (2) EACH BYTE IS ZERO-EXTENDED VIA `xor reg,reg` + `mov reg8,[..]`, spilled to a scratch int slot and
//      `fild`ed -- i.e. an `unsigned char` widened to int then converted, not a float load.
//  (3) The four results land at [esp+4/8/0xc/0x10] (post-`push` displacements +0xc/+0x10/+0x14), one
//      contiguous block whose base is what `lea eax,[esp+4]` passes. The scratch int slot sits BELOW it.
//  (4) Stack accounting: `sub esp,0x14`, `push` the pointer, callee pops the argument, `add esp,0x14`.
void cAmbientLight::SetLightInfo()
{
    float c[4];
    c[0] = m_colour[0] * g_pt00392157_53590c;
    c[1] = m_colour[1] * g_pt00392157_53590c;
    c[2] = m_colour[2] * g_pt00392157_53590c;
    c[3] = m_colour[3] * g_pt00392157_53590c;
    g_lightTable58b140.SetColour4dfec0(c);
}

// cLight::SwitchLight(unsigned int)  (OG 0x004bed30, 0x7f; PS2-attested cLight::SwitchLight(unsigned int))
// -- turn the light on or off. Both arms look up the same per-light record, register/deregister it with
// the host the first time, flip the on-bit, and cache the requested state at +0x30.
//
// SHAPES PINNED FROM THE BYTES:
//  (1) THE FLAGS FIELD IS AN `unsigned short`, AND THAT IS WHY THE TWO ARMS USE DIFFERENT WIDTHS. The
//      set arm emits `or byte [esi],8` / `or byte [esi],2` (the constants fit the low byte), while the
//      clear arm needs `and word [esi],0xfff7` / `and word [esi],0xfffd` (~8 is 16-bit wide). One field,
//      one type -- the width split is MSVC's, not the source's. The decompiler typed it `byte*` in one
//      arm and `ushort*` in the other, which is what gave the game away.
//  (2) `mov [edi+0x30],ebx` STORES THE PARAMETER, in BOTH arms -- not the literal 1. The decompiler
//      constant-folded it to `= 1` in the on-arm because `on == 1` is known there.
//  (3) The lookup's receiver and argument (`mov ecx,0x0058b140`, `mov eax,[edi+0x38]`, `push eax`) sit
//      ABOVE the `jne`, shared by both arms -- MSVC hoisting the common setup out of a call that the
//      source writes once per arm. Two `call` sites, one push.
//  (4) TWO EXITS, each with its own `pop`/`ret 4`.
void cLight::SwitchLight(unsigned int on)
{
    if (on == 1) {
        sPCLight *r = gMDRenderer.LookupLight(m_lightIndex);
        if ((r->flags & 8) == 0) {
            gMDRenderer.pDevice->LightEnable(r->slot, 1);
            r->flags |= 8;
        }
        r->flags |= 2;
    } else {
        sPCLight *r = gMDRenderer.LookupLight(m_lightIndex);
        if ((r->flags & 8) != 0) {
            gMDRenderer.pDevice->LightEnable(r->slot, 0);
            r->flags &= ~8;
        }
        r->flags &= ~2;
    }
    m_on = on;
}
