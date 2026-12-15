// CDFMiniFigs.cpp -- cRegisterMiniFig, the object-registry factory object for "cMiniFig".
//
// **OWNER IS ORACLE-ATTESTED, NOT INFERRED.** LR2.MAP carries all three symbols in `CDF MiniFigs.cpp`:
//   pRegisterMiniFig                    (object,global)
//   __vt__16cRegisterMiniFig            (object,global)   PS2 .vtables 0x0039F400, size 0x18
//   MakeGameObj__16cRegisterMiniFigFiPv (func,global)     PS2 .text 0x00321220, size 0x188
// That is a DIFFERENT translation unit from Minifigs.cpp (which owns cLegoMiniFig itself), so this is a
// separate file rather than an addition to src/minifigs/Minifigs.cpp -- one OG .obj, one src file.
//
// **PS2/PC DIFFERENCE, STATED BECAUSE IT LOOKS LIKE A CONTRADICTION:** the oracle lists
// `pRegisterMiniFig` in .sdata at 4 bytes -- a POINTER. On PC the registry object itself lives at
// 0x0056ccb0 and is constructed in place by the dynamic initializer below. Only the PC form is
// reconstructed here; the PS2 indirection is not modelled.

#include "ClassRegistration.h"   // cClassRegistration base + its ctor 0x004bd200 (declared-only)
#include "Minifigs.h"
#include "MathsConstants.h"
#include "MiniFigConstants.h"

// The default minifig descriptor: no racer, no chosen parts.
static sInitLegoMiniFig fig_init(0, 6, 0, 0, 0, NoName);   // 0x0056cc30

// cRegisterMiniFig's own vtable, 0x00531028. **IT IS EXACTLY FOUR SLOTS, AND THAT IS MEASURED, NOT
// ASSUMED:** the next dword (0x00531038) is 0x40490fdb = PI, a float constant, not a code pointer -- the
// cheap vtable-termination test. Slots read from .rdata:
//   +0x00  0x0040ec90
//   +0x04  0x0043c470   <- cRegisterMiniFig::MakeGameObj(int, void*), the oracle-named factory
//   +0x08  0x00403910   <- a known ICF fold hub
//   +0x0c  0x0040eca0
// PS2 gives this vtable size 0x18 against the PC's 0x10; the PC table is genuinely four entries.
extern int cRegisterMiniFig_vt;      // 0x00531028

struct cRegisterMiniFig : cClassRegistration {
    cRegisterMiniFig();
    // 0x0043c470 -- NOT YET WRITTEN. Per include/Minifigs.h the body is new(0x198) + cLegoMiniFig ctor
    // 0x0044f450. Declared here so the class shape is honest about what the vtable slot points at.
    void *MakeGameObj(int version, void *initData);
};

// The dynamic initializer for the file-scope registry object  (OG 0x0043c590, 0x1a bytes; `ret` at
// 0x0043c5a9, then SIX `90` to the incremental-link trampoline at 0x0043c5b0).
//
// **EXACTLY the shape already byte-matched for cRegisterWeaponPickup (src/weapons/WeaponPickups.cpp
// 0x004899b0, ALSO 0x1a bytes) and cRegisterSplineSkeleton**: run the cClassRegistration base ctor
// 0x004bd200 with the registry name, then overwrite the base vtable with this class's own.
//
// The literal the OG pushes lives at 0x00542200 and reads "cMiniFig" -- READ FROM THE BYTES, not taken
// from the header. ("cFlare" sits immediately after it at 0x00542214, which is the very next initializer
// at 0x0043c5e0 -- a run of these registration objects share the pool.)
//
// `push <name>` comes BEFORE `mov ecx,<global>`: the argument is pushed first, the receiver loaded
// second. `mov ecx,0x0056ccb0` is a BARE IMMEDIATE INTO ecx, so the global is the OBJECT, not a pointer
// to it.
inline cRegisterMiniFig::cRegisterMiniFig()
    : cClassRegistration((char *)"cMiniFig")
{
}

cRegisterMiniFig RegisterMiniFig;   // 0x0056ccb0
