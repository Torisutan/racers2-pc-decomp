// Load World.cpp -- cLayerManager CONSTRUCTOR (PC reconstruction).
// Isolated in its own TU on the NPCTextCtor / RaceControlCtor / WeaponsManagerCtor precedent: this function
// needs the REAL cObject-derived layout with its two member arrays, while LoadWorld.cpp writes cLayerManager
// against a flat view. Keeping the derived layout TU-LOCAL leaves every existing src/loadworld golden alone.
//
// cLayerManager::cLayerManager(sInitLayerManager*)  (OG 0x004e6540, 0xbb bytes)
// Row decoded and banked tick 22f; written tick 22g.
//
// THE OG:
//     004e6540  sub esp,8 ; push ebx ; mov ebx,[esp+0x10] ; push ebp ; push esi ; push edi ; mov esi,ecx
//     004e654d  push 0 ; push ebx ; push ecx ; mov [esp+0x20],esi ; mov ecx,esp ; push 9 ; call 0x00401410
//     004e655e  mov ecx,esi ; call 0x004a2e20        <- cObject::cObject(eObjType,sInitCObject*,cAtomPhysics*)
//     004e6565  lea ebp,[esi+0x58] ; mov ecx,0x50 ; xor eax,eax ; rep stosd    <- zero 0x140 bytes at +0x58
//     004e6573  lea edi,[esi+0x198] ; loop x10 calling 0x004a2170, ecx += 0x18 <- String24 names[10]
//     004e65aa  mov [esi],0x536bf0                    <- the class vptr, MID-FUNCTION
//     004e65c0  loop x10: rep movsd 8 dwords from init+0x2f8 (stride 0x20) into +0x58 (stride 0x20)
//                         rep movsd 6 dwords from init+0x438 (stride 0x18) into +0x198 (stride 0x18)
//     004e65ed  mov eax,[esp+0x14] ; pop edi/esi/ebp/ebx ; add esp,8 ; ret 4
//
// sizeof = 0x288, read off GetObjectSize() 0x004e6600 (`mov eax,0x288`), and the layout closes exactly:
// 0x58 + 0x140 = 0x198, and 0x198 + 10*0x18 = 0x288. `0x004a2170` is String24::String24() (byte-DONE) and
// 0x18 is the attested sizeof(String24).
//
// 22f LEFT ONE OPEN QUESTION: which source construct emits the `rep stosd` BEFORE the vptr store.
// I AM NOT TRYING THE OBVIOUS SHAPE FIRST, AND THE REASON IS A RULE ALREADY SETTLED (20r): a BODY
// statement is emitted AFTER the vptr store, so `memset(...)` as the first body statement would land on the
// wrong side. Only a MEMBER whose construction runs in the init-list region can put it before the vptr.
// So the array is wrapped in a TU-local struct whose inlined default ctor does the memset, declared BEFORE
// the String24 array so declaration order reproduces memset-then-loop. PREDICTION, UNVERIFIED UNTIL THE
// COMPILE: this places all three of memset, String24 ctors and vptr exactly as the OG has them.

#include "Object.h"   // cObject spine + eObjType + sInitCObject (+ String24)
#include "MathsConstants.h"

extern "C" void *memset(void *, int, unsigned int);
#pragma intrinsic(memset)

// One 0x20-byte block, wrapped so it is assignable as a unit (a raw char[0x20] member is not).
struct cLMBlock { char b[0x20]; };

// The whole 0x140-byte block array, wrapped so its default ctor -- inlined by VC6 to one `rep stosd` --
// runs in the MEM-INITIALIZER region, before the vptr store.
struct cLMBlocks {
    cLMBlock a[10];
    cLMBlocks() { memset(a, 0, sizeof(a)); }
};

// TU-local view of the argument: the two source arrays the body copies from.
struct sInitLayerManagerView {
    char     pad000[0x2f8];
    cLMBlock blocks[10];   // +0x2f8
    String24 names[10];    // +0x438
};

// TU-LOCAL view. cObject occupies 0..0x57; own members run 0x58..0x287, giving sizeof 0x288.
struct cLayerManagerCtorView : cObject {
    cLMBlocks blocks;   // +0x058 .. +0x197
    String24  names[10];// +0x198 .. +0x287
    cLayerManagerCtorView(sInitLayerManagerView *init);
};

cLayerManagerCtorView::cLayerManagerCtorView(sInitLayerManagerView *init)
    : cObject(eObjType(9), (sInitCObject *)init, 0)
{
    for (int i = 0; i < 10; i++) {
        blocks.a[i] = init->blocks[i];
        names[i] = init->names[i];
    }
}

// ---------------------------------------------------------------------------------------------------
// MOVED HERE FROM src/loadworld/LoadWorld.cpp AT t1263, and THIS FILE WAS RENAMED FROM
// LayerManagerCtor.cpp IN THE SAME EDIT, so the compiland now has ONE src file instead of two.
//
// LR2.MAP attests THREE symbols to Layers.cpp and our tree had them in two files, neither named for
// it: the ctor (here), GetLayerMask (LoadWorld.cpp), and cRegisterLayerManager::MakeGameObj
// 0x004e6510 -- which is `(func,multidef)`, a placed COMDAT, so it is NOT a filing defect and stays
// where the linker put it. See the kind-column rule.
//
// WHY MERGING THESE TWO IS SAFE, WHICH THE OLD FILE HEADER'S WARNING MADE WORTH CHECKING: that
// warning is about the DERIVED layout leaking into LoadWorld.cpp's flat view of cLayerManager.
// GetLayerMask now reads the real members cLayerManager::m_layerNames / m_layerMasks (LoadWorld.h,
// 2026-12-05; PS2 twin 0x002ca410 shape: strcmp(names[i], name) then an 8-dword struct copy). The ctor
// below still uses the TU-local cLayerManagerCtorView -- unifying it onto cLayerManager is open.
#include "LoadWorld.h"   // cLayerManager (the flat spine view) + cLayerMask + String24
#include <string.h>
#pragma intrinsic(strcmp, memcpy)

// cRegisterLayerManager::cRegisterLayerManager()  (OG 0x004e64f0) -- puts the class in the registry.
inline cRegisterLayerManager::cRegisterLayerManager()
    : cClassRegistration((char *)"cLayerManager")
{
}

static cRegisterLayerManager gRegisterLayerManager;   // 0x0067dd20  [inferred] name

// cLayerManager::GetLayerMask(const String24&, cLayerMask&)  (OG 0x004e6610, 0x7c bytes) — linear-scan the 10
// named layer records (name @+0x198, stride 0x18) for a name match (inline strcmp); on a hit, copy that layer's
// 0x20-byte mask (@+0x58 + i*0x20) into `out` and return 1; else return 0.
int cLayerManager::GetLayerMask(const String24 &name, cLayerMask &out)
{
    for (int i = 0; i < 10; i++) {
        if (strcmp(m_layerNames[i].d, name.d) == 0) {
            out = m_layerMasks[i];
            return 1;
        }
    }
    return 0;
}
