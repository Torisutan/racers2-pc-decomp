// Legacy float-conversion macro for unresolved asm floors. Renderer views now live
// in PS2Renderer.h. Do not use this macro in new reconstructed functions.
#ifndef LIGHTTABLE_H
#define LIGHTTABLE_H

#define FTOI(I, F)                          \
    __asm { fld   F                }        \
    __asm { fistp I                }


#endif
