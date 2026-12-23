#ifndef LR2_OGG_OGG_H
#define LR2_OGG_OGG_H

// libogg, a public library linked into the retail exe: only the types and functions the commentary stream uses. The
// names are the library's; the sizes are proven by the members of cCommentaryStream (0x004f2740, 0x004f2990).
typedef __int64 ogg_int64_t;
typedef short ogg_int16_t;

struct ogg_page {
    unsigned char *header;
    long           header_len;
    unsigned char *body;
    long           body_len;
};

struct ogg_packet {
    unsigned char *packet;
    long           bytes;
    long           b_o_s;
    long           e_o_s;
    ogg_int64_t    granulepos;
    ogg_int64_t    packetno;
};

struct oggpack_buffer {
    long           endbyte;
    int            endbit;
    unsigned char *buffer;
    unsigned char *ptr;
    long           storage;
};

struct ogg_stream_state {
    unsigned char *body_data;
    long           body_storage;
    long           body_fill;
    long           body_returned;
    int           *lacing_vals;
    ogg_int64_t   *granule_vals;
    long           lacing_storage;
    long           lacing_fill;
    long           lacing_packet;
    long           lacing_returned;
    unsigned char  header[282];
    int            header_fill;
    int            e_o_s;
    int            b_o_s;
    long           serialno;
    long           pageno;
    ogg_int64_t    packetno;
    ogg_int64_t    granulepos;
};

struct ogg_sync_state {
    unsigned char *data;
    int            storage;
    int            fill;
    int            returned;
    int            unsynced;
    int            headerbytes;
    int            bodybytes;
};

extern "C" {
int   ogg_page_serialno(ogg_page *og);                             // 0x00504770
int   ogg_stream_init(ogg_stream_state *os, int serialno);         // 0x005047a0
int   ogg_stream_clear(ogg_stream_state *os);                      // 0x00504850
int   ogg_sync_init(ogg_sync_state *oy);                           // 0x00504930
int   ogg_sync_clear(ogg_sync_state *oy);                          // 0x00504990
char *ogg_sync_buffer(ogg_sync_state *oy, long size);              // 0x00504a00
int   ogg_sync_wrote(ogg_sync_state *oy, long bytes);              // 0x00504a80
int   ogg_sync_pageout(ogg_sync_state *oy, ogg_page *og);          // 0x00504be0
int   ogg_stream_pagein(ogg_stream_state *os, ogg_page *og);       // 0x00504c20
int   ogg_stream_packetout(ogg_stream_state *os, ogg_packet *op);  // 0x00504ff0
}

#endif // LR2_OGG_OGG_H
