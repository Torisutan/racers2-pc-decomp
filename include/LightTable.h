// LightTable.h -- the sLightTable / sLightHost views shared by the PS2 Lighting.cpp TU and the
// Rendering.cpp TU.  CREATED t1289.
//
// WHY THIS HEADER EXISTS, AND WHY IT IS NOT include/Lighting.h.
// `sLightTable::SetColour4dfec0` (OG 0x004dfec0) is filed in src/lighting/PS2Lighting.cpp and does
// not belong there: t1287 measured it INSIDE the src/render/Rendering.cpp marker wall, immediately
// bracketed by cRenderer::PresentAndInvalidate (0x004dfb20) and cRenderer::BuildTransformSlot
// (0x004e18a0).  t1288 then measured what moving it would COST and refused the move in the obvious
// form: the definition is a METHOD, so it drags the struct views below, and the lighting file cannot
// simply hand them over -- it calls the method itself.  Copying them into a second .cpp would leave
// TWO TU-local views of ONE layout with nothing keeping them in step, which is the
// two-spellings-of-one-thing defect this project has already paid for twice (t1245 casing, t1281
// path separators) -- but on a STRUCT LAYOUT, where a drift compiles different offsets against the
// same addresses.
//
// So the views live here, ONCE.  ⚠ NOT in include/Lighting.h: SEVEN files include that, and these
// are TU-local reconstruction views of an object whose layout is inferred from addressing, not an
// oracle-attested type.  Widening their audience by seven TUs to serve two would be the opposite of
// the point.  Exactly two files include this: src/lighting/PS2Lighting.cpp and (when the body moves)
// src/render/Rendering.cpp.
//
// ⚠ EVERY OFFSET HERE IS POSITIONAL AND UNATTESTED.  The names are ours; LR2.MAP gives no symbol for
// any of them.  The layout comes from how the OG addresses the object, and the pads exist only to
// place the members the code actually touches.

#ifndef LIGHTTABLE_H
#define LIGHTTABLE_H


// The 16-byte float quad SetColour4dfec0 copies WHOLE -- four dwords shuttled through one scratch
// register, the struct-assignment tell (27v/28l/29m).
struct sLightVec4 { float x, y, z, w; };

struct sLightHost;

// NOT a C++ vtable: the OG pushes the object as an explicit LEFTMOST argument while ecx holds the
// TABLE, and no `add esp,N` follows the call -- __stdcall through a function-pointer table (30j).
struct sLightHostTable {
    char pad00[0xb0];
    void (__stdcall *Place)(sLightHost *host, int slot, void *rec); // +0xb0 (31k)
    char padb4[0xb8 - 0xb4];
    void (__stdcall *Enable)(sLightHost *host, int slot, int on);   // +0xb8 (31f)
    char padbc[0xc8 - 0xbc];
    void (__stdcall *SetColour)(sLightHost *host, int id, int packed); // +0xc8 (34j)
};

struct sLightHost { sLightHostTable *table; };

// ⚠ 03.12.2026: this object IS gMDRenderer (include/PS2Renderer.h). The light-pool methods (Lookup,
// Resolve4bf7a0, Apply4bf7c0) moved onto cPS2Renderer as LookupLight / GetD3DLight / CommitLight; only
// SetColour4dfec0 remains here because its definition sits in Rendering.cpp, whose local cRenderer view
// cannot include PS2Renderer.h yet (open item `gmdrenderer-views`).
struct sLightTable {
    void SetColour4dfec0(const float *rgba);   // 0x004dfec0 (declared-only; POSITIONAL name -- unattested)
};

// The `__ftol` lever, as a TU-visible macro rather than a flag.  31l excluded 0x004dfec0 from the
// lighting file because it appeared to need BOTH `/Oy-` and `/QIfist`; 34j showed both were proxies
// for ONE source-level cause -- an `__asm` block.  `__asm` forces the frame pointer and a
// hand-written `fistp` needs no /QIfist, so the body matches under its file's DEFAULT flags.
// ⚠ Only `__asm` DIRECTLY in the body works (the standing __ftol lever), which is why this is a
// macro and not a function.
#define FTOI(I, F)                          \
    __asm { fld   F                }        \
    __asm { fistp I                }

#endif
