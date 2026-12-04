#ifndef LR2_INITGENERALSTATIC_H
#define LR2_INITGENERALSTATIC_H

#include "FileName.h"
#include "InitCObject.h"
#include "Maths.h"

// PC 0x004a3cd0 and PAL 0x00302f10. Descriptive field names are inferred.
struct sInitGeneralStatic : sInitCObject {
    Vector position;                    // +0x34
    Quaternion orientation;             // +0x40
    unsigned int physicsParameters[3];  // +0x50  copied to the last three cAtomPhysics words
    sFileName modelFile;                // +0x5c  passed to CreateRenderObject
};
typedef char _chk_sInitGeneralStatic_size[(sizeof(sInitGeneralStatic) == 0xdc) ? 1 : -1];

#endif
