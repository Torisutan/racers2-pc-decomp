// Thruster Mobile.cpp — cThrusterMobile object-registry factory. PS2 twin Thruster Mobile.cpp. Backend base.

#include "ThrusterMobile.h"

// cThrusterMobile::ShutDownObject()  (OG 0x004520d0, 0x40; slot 7) -- run the base teardown, then stop (slot 7)
// and scalar-delete (slot 0) the two thruster effect sub-objects (@+0x188 then @+0x184).
void cThrusterMobile::ShutDownObject()
{
    ((cGeneralMobile *)this)->ShutDownObject();   // cGeneralMobile::ShutDownObject PC 0x004bcef0 / PS2 0x00303760
    ((sThrusterSub *)*(void **)((char *)this + 0x188))->Stop();
    if (*(void **)((char *)this + 0x188) != 0)
        ((sThrusterSub *)*(void **)((char *)this + 0x188))->Dtor(1);
    ((sThrusterSub *)*(void **)((char *)this + 0x184))->Stop();
    if (*(void **)((char *)this + 0x184) != 0)
        ((sThrusterSub *)*(void **)((char *)this + 0x184))->Dtor(1);
}

extern void *operator new(unsigned int size);                  // engine op-new wrapper (OG 0x004a4190)
inline void *operator new(unsigned int, void *p) { return p; } // placement new

// Two vtables for the multiply-inherited cThrusterMobile: primary 0x00531db0 (cGeneralMobile chain @+0)
// and the secondary cGeneralMobileFadable-subobject vtable 0x00531d60 (@+0x58). Same layout the RealDtor
// (below) restores; declared here so both the ctor and dtor share them.
extern int cThrusterMobile_vt;     // 0x00531db0  primary
extern int cThrusterMobile_vt58;   // 0x00531d60  MI secondary @+0x58

// Local view of the cGeneralMobile base constructor at 0x004bce10: it takes the cObject eObjType tag BY
// VALUE (built via FUN_00401410, id = category<<8) plus the init descriptor, and is `ret 8` (the two
// stack args are the {tag, init} pair the caller pushes). Modeled as a plain method like the brick twin.
struct cGeneralMobileBase {
    void Construct(eObjType type, sInitThrusterMobile *init);  // 0x004bce10 cGeneralMobile::cGeneralMobile
};

// cThrusterMobile::cThrusterMobile(sInitThrusterMobile&)  (OG 0x00451cd0, 104B; PS2
// __ct__15cThrusterMobileFP19sInitThrusterMobile) -- base-construct the cGeneralMobile subobject with an
// eObjType(9)=0x900 tag (by value) + the init descriptor, clear +0x180, copy 4 init fields
// (init+0xf0..0xfc -> this+0x18c..0x198), then install both (MI) vtables (primary 0x531db0 @+0,
// secondary 0x531d60 @+0x58).
//
// REIMPLEMENTED floor -- the SAME eObjType-byval ctor floor as cLegoBrickObject (0x00403890): the OG builds
// the eObjType(9) temp DIRECTLY in the outgoing base-ctor arg slot (`push init; push ecx; mov ecx,esp;
// push 9; call 401410; mov ecx,this; call 4bce10`), while modeling the base ctor as a plain method makes
// MSVC materialize the temp in a separate local. Only a real init-list base-ctor triggers the
// construct-in-arg-slot form, which would require re-homing every field onto a polymorphic cGeneralMobile
// base (invasive; risks the sibling goldens in this TU). Behaviorally exact. No golden.
// DECLARED-ONLY as of 2026-08-06: once cThrusterMobile really derives, the `Construct()`-method form stops
// compiling (cGeneralMobile exposes no ctor a mem-initializer could name, and cObject has no default ctor),
// and MSVC would emit its own vtable stores on top of the hand-written pair. It was a goldenless
// eObjType-byval floor either way -- and that floor is NOT fixed by an init-list (disproved on
// cLegoBrickObject 0x00403890: MSVC still spills the by-value temp to a stack local).

// cRegisterThrusterMobile::MakeGameObj(int, void*)  (OG 0x4522f0, 0x25 bytes) — allocate a cThrusterMobile (0x19c) and construct it from
// the init data; null on allocation failure. Correlated to PS2 cRegisterThrusterMobile::MakeGameObj by unique object size 0x19c.
void *cRegisterThrusterMobile::MakeGameObj(int version, void *initData)
{
    cThrusterMobile *obj = (cThrusterMobile *)::operator new(0x19c);
    if (obj != 0)
        return new (obj) cThrusterMobile(*(sInitThrusterMobile *)initData);
    return 0;
}

// cThrusterMobile::~cThrusterMobile()  (OG 0x00451d60, 0x12 bytes) -- install cThrusterMobile's own two
// vtables (primary 0x00531db0 @+0, MI secondary 0x00531d60 @+0x58) then TAIL-CALL the cGeneralMobile base
// dtor. auto_inline(off) keeps it out-of-line, as with every other member of the RealDtor vein.
//
// FOUND BY DISPROVING A WORKLIST ROW: this address was proposed as cThrusterMobile::InitialiseObject with
// size 870. It is 18 bytes. The 870 is the distance from here to the next KNOWN symbol
// (ShutDownObject 0x004520d0) -- the worklist merged this dtor with the undisassembled function at
// 0x00451d80, which is the real InitialiseObject.
// **FULLY COMPILER-GENERATED as of 2026-08-06.** Both vptr stores and the tail-jmp used to be written by
// hand; cThrusterMobile is a real `: cGeneralMobile`, so MSVC emits all of it from the class shape and
// derives ??_G (0x00451d40) and the adjustor{88} thunk (0x00452350) from this one definition.
// auto_inline(off) keeps it out-of-line so ??_G emits a real masked-reloc CALL.
#pragma auto_inline(off)
cThrusterMobile::~cThrusterMobile()
{
}
#pragma auto_inline(on)

// cRegisterThrusterMobile::cRegisterThrusterMobile()  (OG 0x00452330, 0x1a bytes) -- the 0x1a registration
// idiom. DECODED OPERANDS carry the identity (4 of 5 insns are masked relocs, so the score validates
// codegen only): string 0x00543548 reads "cThrusterMobile"; receiver 0x0056f6e0 is also the store
// destination; call 0x004bd200 is the shared base ctor; stored vtable 0x00531e00 is the registry's.
// ATTRIBUTION: sandwiched between rowed src/thruster functions, corroborated by the oracle -- the PS2
// owner of every cThrusterMobile symbol is "Thruster Mobile.cpp", this TU.
extern int cRegisterThrusterMobile_vt;                // 0x00531e00 -- slots NOT read

inline cRegisterThrusterMobile::cRegisterThrusterMobile()
    : cClassRegistration((char *)"cThrusterMobile")
{
}

cRegisterThrusterMobile gRegisterThrusterMobile;      // 0x0056f6e0
