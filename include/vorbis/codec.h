#ifndef LR2_VORBIS_CODEC_H
#define LR2_VORBIS_CODEC_H

// libvorbis, a public library linked into the retail exe: only the types and functions the commentary stream uses.
// The names are the library's; the sizes are proven by the members of cCommentaryStream (0x004f2740, 0x004f2990).
#include <ogg/ogg.h>

struct vorbis_info {
    int   version;
    int   channels;
    long  rate;
    long  bitrate_upper;
    long  bitrate_nominal;
    long  bitrate_lower;
    long  bitrate_window;
    void *codec_setup;
};

struct vorbis_comment {
    char **user_comments;
    int   *comment_lengths;
    int    comments;
    char  *vendor;
};

struct vorbis_dsp_state {
    int          analysisp;
    vorbis_info *vi;
    float      **pcm;
    float      **pcmret;
    int          pcm_storage;
    int          pcm_current;
    int          pcm_returned;
    int          preextrapolate;
    int          eofflag;
    long         lW;
    long         W;
    long         nW;
    long         centerW;
    ogg_int64_t  granulepos;
    ogg_int64_t  sequence;
    ogg_int64_t  glue_bits;
    ogg_int64_t  time_bits;
    ogg_int64_t  floor_bits;
    ogg_int64_t  res_bits;
    void        *backend_state;
};

struct alloc_chain;

struct vorbis_block {
    float           **pcm;
    oggpack_buffer    opb;
    long              lW;
    long              W;
    long              nW;
    int               pcmend;
    int               mode;
    int               eofflag;
    ogg_int64_t       granulepos;
    ogg_int64_t       sequence;
    vorbis_dsp_state *vd;
    void             *localstore;
    long              localtop;
    long              localalloc;
    long              totaluse;
    alloc_chain      *reap;
    long              glue_bits;
    long              time_bits;
    long              floor_bits;
    long              res_bits;
    void             *internal;
};

extern "C" {
int  vorbis_block_init(vorbis_dsp_state *v, vorbis_block *vb);                            // 0x005033f0
int  vorbis_block_clear(vorbis_block *vb);                                                // 0x00503520
void vorbis_dsp_clear(vorbis_dsp_state *v);                                               // 0x005038c0
int  vorbis_synthesis_init(vorbis_dsp_state *v, vorbis_info *vi);                         // 0x00503b00
void vorbis_comment_init(vorbis_comment *vc);                                             // 0x00503fa0
void vorbis_comment_clear(vorbis_comment *vc);                                            // 0x00503fc0
void vorbis_info_init(vorbis_info *vi);                                                   // 0x00504030
void vorbis_info_clear(vorbis_info *vi);                                                  // 0x00504060
int  vorbis_synthesis_headerin(vorbis_info *vi, vorbis_comment *vc, ogg_packet *op);      // 0x005041c0
}

#endif // LR2_VORBIS_CODEC_H
