#ifndef LR2_TEXTURE_H
#define LR2_TEXTURE_H

// cBaseTexture / cTexture / cPS2Texture -- the texture class tree on its own, split out of Textures.h
// (04.12.2026). Textures.h pulls in Renderer.h, which src/render/Rendering.cpp cannot include (it keeps
// its own TU-local cRenderer view, open item `gmdrenderer-views`), yet Rendering.cpp's renderer ctor
// builds the 800-entry texture array. This header has NO dependency on the renderer.

struct IDirect3DTexture8;

// cBaseTexture — texture base class. vtable @+0x00; slot1 = delayed-load flush hook, slot4 =
// OnRegister (a nonzero result means the texture must be tracked for device release/reset). Packed
// flags @+0x06 (bit0 in-use, bits 6..13 = name hash), name @+0x08, type @+0x8c (i16), sky-box flag
// @+0x90. `byte6` bit1 = a pending delayed load. ComputeHash is a static (no `this`). Placeholder
// virtuals put slot1/OnRegister at the right vtable slots (vtable-view lever).
struct cBaseTexture {
    virtual void slot0() {}
    virtual void slot1() {}                              // slot 1 (vtbl+0x04) — delayed-load flush
    virtual void slot2() {}
    virtual void slot3() {}
    virtual int  OnRegister();                         // slot 4 (vtbl+0x10)
    short         field4;                              // +0x04  the renderer texture handle
    // +0x06 packed flags: bit0 in-use, bit1 pending delayed load, bits 6..13 name hash. Read as a byte
    // (GetTextureBind's `test byte`) and as a word (IsTextureTheSame / Initialise's hash pack).
    // The bitfield arm is the PS2 layout: __ct__11cPS2TextureFv (PS2 0x00260130) inlines the base ctor
    // as FOUR separate field clears of the flag halfword -- &0xfffe, &0xfffd, &0xffc3, &0xc03f -- i.e.
    // fields of width 1, 1, 4 and 8 at bits 0, 1, 2 and 6. Names of bit0/bit1/bits 6..13 from their
    // PC readers (above); bits 2..5 have no reader yet [name inferred].
    union {
        unsigned char  byte6;
        unsigned short flags6;
        struct {
            unsigned short m_inUse       : 1;   // bit 0
            unsigned short m_delayedLoad : 1;   // bit 1
            unsigned short m_bits2       : 4;   // bits 2..5   [role unknown]
            unsigned short m_hash        : 8;   // bits 6..13  ComputeHash(name)
        };
    };

    cBaseTexture() { m_inUse = 0; m_delayedLoad = 0; m_bits2 = 0; m_hash = 0; }

    static int ComputeHash(const char *name);          // 0x004bffb0  sum of name bytes & 0xff
    int UsesDefaultSkyBox();                            // 0x004abe80  bit1 of the flag byte @+0x90
};

// cTexture — a single loaded texture. Packed flags @+0x06 (bit0 = in-use, bits 6..13 = name hash),
// name string @+0x08, map type @+0x8c (i16), sky-box flag @+0x90 (byte). Accessed by explicit offset.
// 02.12.2026 (Textures.cpp raw cleanup): real cBaseTexture subclasses (the PS2 class tree; both share the
// handle @+4 and flags @+6). Members past +8 are per-class: the PC cMultiFrameTexture frame tables start at
// +0x88, inside where cTexture keeps its type/flags. Names [inferred] unless noted.
struct cTexture : cBaseTexture {
    char           m_name[0x80];                       // +0x08  texture file name (inline strcpy)
    int            m_i88;                              // +0x88  [not read by any modelled body]
    short          m_type;                             // +0x8c  map type (eMapType)
    short          m_i8e;                              // +0x8e  cleared by Initialise
    union {                                            // +0x90  bit0 = in-use guard, bit1 = default sky box
        unsigned short m_texFlags;                     //        (word view: Initialise)
        unsigned char  m_texFlagsLo;                   //        (byte view: IsTextureTheSame / UsesDefaultSkyBox)
    };
    // True when `name`/`hash`/`type` all match this in-use texture. __thiscall.
    int IsTextureTheSame(const char *name, unsigned int hash, int type);   // 0x004bffd0
    int IsAnimated();                                  // 0x00403910  base: return 0 (vtable slot 4)
    // Populate this texture record: set in-use bit0 @+0x90 from `flag`, copy `name` @+8, clear the
    // pending-load bit1, store map `type` @+0x8c, then pack the name hash into flags @+6 (bits 6..13).
    void Initialise(char *name, short type, unsigned char flag);           // 0x004bfce0
    void Remove();                                                         // 0x004c0050
};

// cPS2Texture — the CONCRETE platform texture: PC vtable 0x005358e4 (sibling #4144 of PS2
// cPS2Texture::__vt 0x0039b610; the PC table overrides Lock 0x004da490 / Unlock 0x004da500 /
// UploadBitmap 0x004da540, which the PS2 cTexture table leaves as stubs). The PC class keeps the PS2
// name, as cPS2Renderer does (include/PS2Renderer.h). sizeof 0xa0 = the stride of the renderer's
// 800-entry texture array (ctor 0x004ab9e0 loop `add edi,0a0h`).
// Members past cTexture are PC/D3D8-only; roles from the PC bodies, names [inferred]:
//   +0x94  the IDirect3DTexture8 -- Lock/Unlock call its slot 15 (GetSurfaceLevel, vtbl+0x3c)
//   +0x98  cleared with it by the ctor [role unknown]
//   +0x9c  flag word; the ctor clears bits 1..3 only
struct cPS2Texture : cTexture {
    IDirect3DTexture8 *m_d3dTexture;                   // +0x94
    int                m_i98;                          // +0x98
    unsigned int       m_bit0 : 1;                     // +0x9c bit 0  (not touched by the ctor)
    unsigned int       m_bit1 : 1;                     //        bit 1
    unsigned int       m_bit2 : 1;                     //        bit 2
    unsigned int       m_bit3 : 1;                     //        bit 3

    // 0x004abe50 -- OUT OF LINE, as PS2 __ct__11cPS2TextureFv is (a real PS2 function, PS2 Textures.cpp).
    // Defined in src/render/Rendering.cpp, whose renderer ctor calls it once per array element.
    cPS2Texture();
};
typedef char _chk_cPS2Texture_size[(sizeof(cPS2Texture) == 0xa0) ? 1 : -1];

#endif // LR2_TEXTURE_H
