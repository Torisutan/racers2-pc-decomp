// Weapons Manager.cpp -- cWeaponsManager CONSTRUCTOR (PC reconstruction).
// Isolated in its own TU on the NPCTextCtor.cpp / RaceControlCtor.cpp precedent: this function needs the
// REAL cObject-derived layout with its two embedded polymorphic sub-objects, while the rest of the class
// is written against flat views elsewhere. Keeping the derived layout TU-LOCAL leaves every existing
// src/weapons golden untouched.
//
// cWeaponsManager::cWeaponsManager(sInitWeaponsManager*)  (OG 0x0048fdd0, 0x86 bytes)
// Row decoded and banked tick 22c; written tick 22d.
//
// THE OG, read off the listing:
//     0048fdd0  mov eax,[esp+4] ; push esi ; push edi ; xor edi,edi ; mov esi,ecx
//     0048fdda  push edi ; push eax ; push ecx ; mov ecx,esp ; push 7 ; call 0x00401410   <- eObjType(7)
//     0048fde6  mov ecx,esi ; call 0x004a2e20        <- cObject::cObject(eObjType,sInitCObject*,cAtomPhysics*)
//     0048fded  or eax,0xffffffff                     <- -1 materialised ONCE
//     0048fdf0  [esi+0x58]=edi ; [esi+0x19c]=edi ; [esi+0x228]=eax ; [esi+0x22c]=eax
//               [esi+0x274]=edi ; [esi+0x290]=eax ; [esi+0x294]=eax ; [esi+0x2dc]=edi
//               [esi+0x220]=0x5341b8 ; [esi+0x2fc]=eax ; [esi+0x300]=eax ; [esi+0x36c]=edi
//               [esi+0x2f8]=0x5341a4 ; [esi+0x394]=edi
//     0048fe49  mov [esi],0x534150                    <- the class vptr, LAST
//     0048fe4f  mov eax,esi ; pop edi ; pop esi ; ret 4
//
// sizeof = 0x498, read off GetObjectSize() 0x0048fe60 (`mov eax,0x498; ret`).
//
// MEASURED THIS TICK (22c left it as a reading): 0x005341b8 and 0x005341a4 both hold .text pointers --
// 0x00490830 and 0x00491220 respectively -- so they ARE vtables, and the two stores are the vptrs of two
// EMBEDDED POLYMORPHIC SUB-OBJECTS at +0x220 and +0x2f8. They are modelled here as member objects with one
// virtual each; MSVC inlines their implicit default ctors to exactly one vptr store apiece, which is what
// the OG shows (there is no call for either).
//
// PREDICTION, RECORDED BEFORE COMPILING: declaration order is forced by the offsets, but the OG displaces
// both sub-object vptr stores later among the register stores. That is 22a's situation, where VC6 produced
// the displacement itself from declaration-order source, so I predict no remedy is needed here either.

#include "Object.h"   // cObject spine + eObjType + sInitCObject

struct sInitWeaponsManager;   // forward-declared: passed straight through to the base as its sInitCObject*.

// 22e EXPERIMENT: the two embedded sub-objects modelled as PLAIN INT vptr slots initialised from a
// declared-only extern table, instead of as member objects with an implicit ctor. This separates two
// explanations of 22d's residual -- "member-object ctors are pinned to declaration order" versus
// "init-list position is offset-pinned for any store". Declared-only, so the address is a masked reloc.
extern int g_wmSubAVtable[];   // 0x005341b8
extern int g_wmSubBVtable[];   // 0x005341a4

// TU-LOCAL view. cObject occupies 0..0x57; own fields run 0x58..0x497, giving sizeof 0x498 = GetObjectSize.
struct cWeaponsManagerCtorView : cObject {
    int     field58;                 // +0x058
    char    pad05c[0x19c - 0x05c];
    int     field19c;                // +0x19c
    char    pad1a0[0x220 - 0x1a0];
    int     sub220;                  // +0x220  embedded sub-object vptr (0x005341b8)
    char    pad224[0x228 - 0x224];
    int     field228;                // +0x228
    int     field22c;                // +0x22c
    char    pad230[0x274 - 0x230];
    int     field274;                // +0x274
    char    pad278[0x290 - 0x278];
    int     field290;                // +0x290
    int     field294;                // +0x294
    char    pad298[0x2dc - 0x298];
    int     field2dc;                // +0x2dc
    char    pad2e0[0x2f8 - 0x2e0];
    int     sub2f8;                  // +0x2f8  embedded sub-object vptr (0x005341a4)
    int     field2fc;                // +0x2fc
    int     field300;                // +0x300
    char    pad304[0x36c - 0x304];
    int     field36c;                // +0x36c
    char    pad370[0x394 - 0x370];
    int     field394;                // +0x394
    char    pad398[0x498 - 0x398];
    cWeaponsManagerCtorView(sInitWeaponsManager *init);
};

cWeaponsManagerCtorView::cWeaponsManagerCtorView(sInitWeaponsManager *init)
    : cObject(eObjType(7), (sInitCObject *)init, 0)
    , field58(0)
    , field19c(0)
    , sub220((int)g_wmSubAVtable)
    , field228(-1)
    , field22c(-1)
    , field274(0)
    , field290(-1)
    , field294(-1)
    , field2dc(0)
    , sub2f8((int)g_wmSubBVtable)
    , field2fc(-1)
    , field300(-1)
    , field36c(0)
    , field394(0)
{
}
