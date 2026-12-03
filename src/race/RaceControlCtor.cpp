// Race Control.cpp -- cRaceManager CONSTRUCTOR (PC reconstruction).
// Isolated from the flat-struct TU (RaceControl.cpp) for the same reason NPCTextCtor.cpp is isolated from
// NPCText.cpp: this function needs the REAL polymorphic cObject-derived layout (it inlines nothing, but it
// runs the cObject base ctor and stamps the vtable), while every other cRaceManager body in this tree is
// written against the flat `struct cRaceManager` view in include/RaceControl.h and reaches its fields by
// raw offset. Keeping the derived layout TU-LOCAL leaves RaceControl.cpp's seven goldens untouched.
//
// cRaceManager::cRaceManager(sInitRaceManager*)  (OG 0x0040b9c0, 0x3d bytes; PS2 0x2ab310, 144 bytes)
// Row banked tick 21z. The identification rests on the vtable at 0x0052f740 (slot 0 = 0x0040ba10 our
// byte-DONE scalar deleting dtor, slot 4 = 0x0040ba40 InitialiseObject, slot 6 = 0x0040bb20
// UpdateObject, slot 7 = 0x0040baf0 ShutDownObject), on the base-ctor call, and on the +0x58 state write.
//
// THE OG, read off the listing:
//     0040b9c0  mov eax,[esp+4] ; push esi ; push edi ; xor edi,edi ; mov esi,ecx
//     0040b9ca  push edi ; push eax ; push ecx ; mov ecx,esp ; push 9 ; call 0x00401410
//     0040b9d6  mov ecx,esi ; call 0x004a2e20      <- cObject::cObject(eObjType,sInitCObject*,cAtomPhysics*)
//     0040b9dd  mov [esi+0x5c],edi ; [esi+0x60],edi ; [esi+0x64],edi ; [esi+0x6c],edi
//     0040b9e9  mov [esi+0x58],0xa
//     0040b9f0  mov [esi],0x52f740
//     0040b9f6  mov eax,esi ; pop edi ; pop esi ; ret 4
//
// PREDICTIONS MADE BEFORE COMPILING, so the measurement can falsify them:
//   * `push ecx; mov ecx,esp; push 9; call <eObjType ctor>` is the by-value eObjType built IN PLACE in
//     cObject's outgoing first-argument slot -- the declared-only copy ctor on eObjType (Object.h) is the
//     precondition, and it is already declared.
//   * ALL five member stores precede the vptr store, so all five belong in the MEM-INITIALIZER LIST (20r).
//   * ONE RESIDUAL IS EXPECTED AND IS NOT A DEFECT OF THE SOURCE SHAPE: init-list order follows
//     DECLARATION order, and declaration order is forced by the offsets (0x58 before 0x5c). The OG emits
//     the four `edi` zero stores first and the `0xa` immediate store LAST -- VC6 displacing an immediate
//     store relative to neighbouring register stores, the 20v/20x/20y pattern whose remedy is unreliable.
//     Predicted: one displaced instruction, control flow 100%.

#include "Object.h"   // cObject spine + eObjType + sInitCObject

struct sInitRaceManager;   // forward-declared: the argument is only ever passed straight through to the
                           // base as its sInitCObject*, which is all the OG observes (21z).

// TU-LOCAL polymorphic view. Named as a view, not as `cRaceManager`, so it cannot collide with the flat
// struct of that name in include/RaceControl.h. Layout: cObject occupies 0..0x57; own fields run
// 0x58..0x7b, giving sizeof 0x7c -- which is exactly what cRaceManager::GetObjectSize() returns.
struct cRaceManagerCtorView : cObject {
    int state;      // +0x58  the state word UpdateObject's 13-way jump table dispatches on; init 10
    int raceTimer;  // +0x5c
    int field60;    // +0x60
    int field64;    // +0x64
    int field68;    // +0x68  not written by the ctor
    int field6c;    // +0x6c  the cStartOfRace built by InitialiseObject
    int field70;    // +0x70  not written by the ctor
    int field74;    // +0x74
    int field78;    // +0x78
    cRaceManagerCtorView(sInitRaceManager *init);
};

cRaceManagerCtorView::cRaceManagerCtorView(sInitRaceManager *init)
    : cObject(eObjType(9), (sInitCObject *)init, 0)
    , state(10)
    , raceTimer(0)
    , field60(0)
    , field64(0)
    , field6c(0)
{
}
