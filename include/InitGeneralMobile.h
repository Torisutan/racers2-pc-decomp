// sInitGeneralMobile -- the cGeneralMobile spawn descriptor. NAME PS2-attested:
// __ct__14cGeneralMobileF8eObjTypeP18sInitGeneralMobile (GenMobile.cpp, PS2 0x3035b0 / PC 0x004bce10).

#ifndef LR2_INITGENERALMOBILE_H
#define LR2_INITGENERALMOBILE_H

#include "FileName.h"
#include "InitCObject.h"
#include "MobilePhysics.h"   // sInitMobilePhysics (+0x34)

// Layout read off both cGeneralMobile ctors (PC 0x004bce10, PS2 0x3035b0): the whole record goes to
// cObject (sInitCObject at +0x00), init+0x34 to cMobilePhysics(cObject*, const sInitMobilePhysics*),
// init+0x6c to CreateRenderObject as the model file and `init+0xec & 1` as its last argument.
// Same shape as sInitGeneralStatic (InitGeneralStatic.h). Descriptive field names are inferred.
struct sInitGeneralMobile : sInitCObject {
    sInitMobilePhysics mobilePhysics;   // +0x34 [inferred name]
    sFileName          modelFile;       // +0x6c [inferred name]
    unsigned int       renderFlag : 1;  // +0xec [inferred name] CreateRenderObject's last argument
};
typedef char _chk_sInitGeneralMobile_size[(sizeof(sInitGeneralMobile) == 0xf0) ? 1 : -1];

#endif
