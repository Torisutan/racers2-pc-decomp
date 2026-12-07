#ifndef LR2_LEGOCONTROLLERMAPPINGS_H
#define LR2_LEGOCONTROLLERMAPPINGS_H

// Header name [inferred]: the type's ctor lives in Game Control.cpp (LR2.MAP); it is embedded by value in
// sGameData (+0xb4, two records -- cGameManager's ctor builds them at this+0x130+0xb4 = +0x1e4), so it
// needs a header of its own that GameData.h can include.

// sLegoControllerMappings -- the per-device button-binding record. **THE LAYOUT IS PINNED BY TWO
// INDEPENDENT FUNCTIONS, NOT INFERRED FROM EITHER ALONE.** SetDefaultControllerMappings (just below, already
// reconstructed) writes exactly the COMPLEMENT of what the constructor clears: it fills the three-int header
// at +0x00/+0x04/+0x08 -- which the ctor pointedly does NOT touch -- and then walks the SAME three arrays at
// the SAME offsets with the SAME counts (9 at +0x1c, 9 at +0x64, 2 at +0x0c), all 8-byte stride. Its highest
// field is p[0x2a] = +0xa8, giving sizeof 0xac, and cGameManager's ctor constructs an array of TWO of these
// at this+0x1e4 with `add ebx,0xac` -- so the size is confirmed from a third function again.
struct sLegoControllerMappings {
    int m_player;        // +0x00  \ the three-int header: written by SetDefaultControllerMappings,
    int m_device;        // +0x04  | deliberately left UNINITIALISED by the constructor
    int m_enabled;       // +0x08  /
    int m_pair[2][2];    // +0x0c  2 entries x 8 bytes
    int m_action[9][2];  // +0x1c  9 entries x 8 bytes
    int m_altAction[9][2];  // +0x64  9 entries x 8 bytes
    sLegoControllerMappings();   // 0x004071f0
};
typedef char _chk_sLegoControllerMappings_size[(sizeof(sLegoControllerMappings) == 0xac) ? 1 : -1];

#endif
