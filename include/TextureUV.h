#ifndef LR2_TEXTUREUV_H
#define LR2_TEXTUREUV_H

// cTextureUV: eight-byte value shared by overlays and vertex buffers.
// PAL cPolygonVertex ctor 0x362f10 and PC 0x46ae60 prove the empty constructor;
// PC vertex setters 0x4ab7f0/0x4ab820 copy both words. Component types retained
// from the existing overlay definition pending arithmetic-use evidence.
struct cTextureUV {
    int u, v;
    cTextureUV() {}
};

#endif
