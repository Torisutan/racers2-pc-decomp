#ifndef LR2_CONTROLDATA_H
#define LR2_CONTROLDATA_H

// cControlData -- one raw controller frame, 4 bytes. LAYOUT FROM THE PS2 ORACLE: cControlData::ClearData
// (PS2 0x21ccb0) zeroes bytes [2],[3] in a 2-step loop, then [0] and [1]; SetAxis (0x00448750) stores the
// scaled axis at [axis + 2]. cLegoRacer's ctor 0x004484b0 clears exactly 4 bytes (+0xb0/+0xb1 + the two
// SetAxis(i,0) calls) before the next field.
// Member names [inferred].
struct cControlData {
    union {
        unsigned char m_buttons[2];   // +0x00  digital button bytes
        // CarAI sets individual bits of byte 1. LegoCar::UpdateObject reads the drive and brake bits.
        struct {
            unsigned char otherButtons;
            unsigned char accelerate : 1;
            unsigned char brake : 1;
            unsigned char reverse : 1;
            unsigned char useWeapon : 1;
            unsigned char flag4 : 1;
            unsigned char otherDrivingButtons : 3;
        } m_driving;
    };
    signed char   m_axis[2];      // +0x02  analog axes, [-127, 127]
    void ClearData();                  // 0x00427470, PAL 0x0021ccb0
    void SetAxis(int axis, float v);   // 0x00448750
};
typedef char _chk_cControlData_size[(sizeof(cControlData) == 4) ? 1 : -1];

#endif
