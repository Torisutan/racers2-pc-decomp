#ifndef LR2_SPOTLIGHTLINKER_H
#define LR2_SPOTLIGHTLINKER_H

// SpotLightLinker.cpp — cSpotLightLinker game object + its object-registry factory.
// cObject-derived (grand-base cObject, size 0x58); object size 0x8c.
//
// t1295: SPLIT OUT OF include/ReverbArea.h. t540 proved these classes belong to the
// SpotLightLinker.cpp compiland and corrected every NAME, but left the declarations in
// ReverbArea.h and the definitions in src/reverb/ReverbArea.cpp [renamed-from] — for 755 ticks the
// ledger's `owner` said SpotLightLinker.cpp while its `src` said ReverbArea.cpp [renamed-from]
// (that file is cReverbArea.cpp from t1296).
// A correction that renames without refiling leaves every join pointing at the old answer.
//
// WHY THESE CLASSES ARE cSpotLightLinker AND NOT cReverbArea (t540, preserved verbatim in
// substance because it is the evidence, not commentary):
//
// DECIDED BY THE VTABLE, ON TWO ANCHOR SLOTS. The ctor at 0x00501b40 installs 0x005374a8:
//     +0x10  0x00501ba0  cSpotLightLinker::InitialiseObject()   (rowed, PS2 0x333eb0)
//     +0x18  0x00501c40  cSpotLightLinker::UpdateObject(float)  (rowed, PS2 0x333fb0)
// Both are already-rowed cSpotLightLinker methods carrying attested ps2_addrs, so the table is
// cSpotLightLinker's and the object it constructs is a cSpotLightLinker. The real cReverbArea
// vtable is a DIFFERENT table, 0x00531188, installed by the ctor at 0x0043ce00.
//
// CORROBORATION: the factory at 0x00501d80 allocates 0x8c and calls THIS ctor directly
// (`push 0x8c` / `call 0x004a4190` / `mov ecx,eax` / `call 0x00501b40` / `ret 8`), and 0x8c is
// exactly the extent this ctor fills (its highest store is +0x88). Link order agrees: these two
// bodies bracket the three rowed cSpotLightLinker methods at 0x00501ba0..0x00501c70, while every
// cReverbArea.cpp body lives ~0xc4000 away at 0x0043d260..0x0043dd20. ⭐ THAT ~0xc4000 SEPARATION
// WAS VISIBLE THE WHOLE TIME and is the cheapest tell that these two rows were misfiled.
//
// WHY THE OLD ATTRIBUTION LOOKED SAFE, AND WHY IT WAS NOT: it rested on "the ctor registers the
// object into a global list @0x00553888, behaviour unique to cReverbArea". That premise was never
// checked against the rival — the TRUE cReverbArea ctor (0x0043ce00) registers into a DIFFERENT
// global (0x005544bc, the manager's area array). A behaviour asserted unique without reading the
// other candidate's body is not a discriminator. Object SIZE could not decide it either: both
// classes are 0x8c, which the old comment itself flagged as a collision.
//
// PARAMETER TYPE IS THE ORACLE'S: LR2.MAP carries `__ct__16cSpotLightLinkerFP20sInitSpotLightLinker`
// — a POINTER. This was written as a reference until t540. Reference and pointer emit identical
// code, so the byte gate cannot see the difference, but they are DIFFERENT MANGLED SYMBOLS.

#include "Object.h"       // cObject spine base (0x58, polymorphic; ctor FUN_004a2e20)
#include "String24.h"     // String24 name buffer (ctor-from-const-char* = FUN_004a2130)
#include "ClassRegistration.h"   // cClassRegistration base of cRegisterSpotLightLinker
#include "ScratchName.h"  // DAT_553888 — the shared staging name buffer the ctor copies from

struct sInitSpotLightLinker;

struct cSpotLightLinker : cObject {
    String24 m_name;    // +0x58  (24 bytes; copied from the shared scratch name buffer @0x553888)
    int      _gap70[3]; // +0x70..+0x78 (unset by the ctor)
    int      field7c;   // +0x7c  = init->field4c
    int      field80;   // +0x80  = 0
    int      field84;   // +0x84  = init->field50
    int      field88;   // +0x88  = 0

    cSpotLightLinker(sInitSpotLightLinker *init);   // FUN_00501b40 (PS2 symbol is ADDRESS-LESS: inlined there)
    virtual ~cSpotLightLinker();          // override -> own vtable @0x5374a8 (declared-only here)
};

// sInitSpotLightLinker — spawn descriptor; the ctor reads two dwords out of it.
struct sInitSpotLightLinker {
    char _pad[0x4c];
    int  field4c;   // +0x4c -> object +0x7c
    int  field50;   // +0x50 -> object +0x84
};

struct cRegisterSpotLightLinker : cClassRegistration {   // vtable 0x005374f8
    cRegisterSpotLightLinker();                       // 0x00501d60 registers "cSpotLightLinker"
    void *MakeGameObj(int version, void *initData);   // 0x501d80 (PS2 0x334170) new(0x8c) + the ctor above
};

#endif // LR2_SPOTLIGHTLINKER_H
