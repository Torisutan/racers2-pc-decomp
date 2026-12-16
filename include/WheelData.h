#ifndef LR2_WHEELDATA_H
#define LR2_WHEELDATA_H

// The wheel fitting of each car chassis. LR2.MAP names the table WheelData (0x668 bytes, Car Builder.cpp) and
// SetRaceData steps through it in 0x28-byte records. Record, member and header names are [inferred].
#include "Maths.h"   // Vector

struct sWheelData {
    int    m_kind;          // +0x00  vehicle kind; cLegoCar::InitialiseObject tests for 2..8
    Vector m_offset;        // +0x04  middle of the wheels; x and z are the base of the four wheel positions
    Vector m_spread;        // +0x10  distance of each wheel from the middle, along x and z
    Vector m_seat;          // +0x1c  copied to cLegoCar::rec_208

    sWheelData();           // 0x004673e0
    // 0x00467380 is the copy for the half of the table VC6 no longer expands in place
    sWheelData(int kind, const Vector &offset, const Vector &spread, const Vector &seat)
        : m_kind(kind), m_offset(offset), m_spread(spread), m_seat(seat) {}
};
typedef char _chk_sWheelData_size[(sizeof(sWheelData) == 0x28) ? 1 : -1];

extern sWheelData WheelData[41];   // 0x00570e08

#endif // LR2_WHEELDATA_H
