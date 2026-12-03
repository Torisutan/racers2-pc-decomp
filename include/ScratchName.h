#ifndef LR2_SCRATCHNAME_H
#define LR2_SCRATCHNAME_H

// The shared zero-initialised name buffer @0x00553888 (hundreds of xrefs across the image).
//
// Four per-TU views used to describe it, each narrow and one of them const-qualified, which made them two
// SYMBOLS rather than two spellings (C++ data mangling encodes the type, so `const char[]` and `char[]`
// never link to each other):
//   * AISystem.h        const char g_aiObjectTypeName[]  -- `String24 typeName(g_aiObjectTypeName)`
//   * SplineSkeleton.cpp const char g_str553888[]        -- `String24 t(g_str553888)`
//   * Textures.h        char DAT_553888[]                -- `LoadTexture(DAT_553888, ...)`
//   * ReverbArea.h      (comment only) "default reverb-area name, filled at runtime"
//
// They agree once read together: it is a STAGING buffer, not a constant. Callers write a name into it and
// then consume the CURRENT contents -- cMultiFrameTexture::Initialise loads "the (currently-staged) texture
// named by the shared scratch buffer", and the String24 sites construct from whatever is staged. So it is
// NOT const, and the three role-specific names were each true only at their own call site.
//
// The name below is the honest unattested marker: LR2.MAP attests nothing here, and a role-specific name
// would re-create exactly the narrowing this collapse undid. TODO attest.
//
// RESOLVED t1295 — AND THE "COSTS NO SYMBOL" CLAIM HAD EXPIRED. This header used to read: *"ReverbArea.cpp's
// ctor comment claims this address is 'a global list' the object registers itself into, which contradicts
// every other view (a char buffer). No ReverbArea CODE references it -- comment only -- so it costs no
// symbol."* Both halves were out of date:
//   * The "global list" reading was the MISATTRIBUTION t540 overturned. That ctor is cSpotLightLinker's, and
//     the "registers into a global list @0x00553888" premise was the discriminator t540 disproved (the true
//     cReverbArea ctor registers into 0x005544bc). The char-buffer reading is simply right.
//   * "No ReverbArea CODE references it" stopped being true: a FIFTH view, `extern String24
//     g_reverbDefaultName;`, was declared in ReverbArea.h and USED by that ctor (`g_reverbDefaultName.d`) --
//     a real symbol, of a DIFFERENT TYPE, DEFINED NOWHERE IN THE TREE. Exactly the narrowing this header was
//     written to collapse, re-created inside the file it named. The ctor now uses DAT_553888.
// ⛔ A COMMENT ASSERTING A GLOBAL ABSENCE ("nothing references this") IS A MEASUREMENT, AND IT DECAYS. It was
// true when written and false 755 ticks later, and nothing re-checked it because nothing joined on it.
// The check is now a tool: `python tools/audit_address_views.py --control`.
extern char DAT_553888[];   // 0x00553888

#endif // LR2_SCRATCHNAME_H
