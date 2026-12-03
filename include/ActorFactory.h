#ifndef LR2_ACTORFACTORY_H
#define LR2_ACTORFACTORY_H

// Actor Factory.cpp — cActorFactory: singleton that creates/deletes the special boss/racer actor models
// (NewBossMech/NewSparky/NewAlienQueen/… + DeleteActor). PS2 oracle: Actor Factory.cpp. Declared-only here
// (cross-TU callee); the definitions live in the Actor Factory.cpp TU (not yet reconstructed).
struct sBergInit;
struct sInitLegoMiniFig;   // oracle-ATTESTED type (LR2.MAP:1237 __ct__16sInitLegoMiniFigFP10cLegoRaceriiiiRC8String24,
                                        // LR2.MAP:5074 __ct__12cLegoMiniFigFR16sInitLegoMiniFig). Fields and total size are
                                        // NOT attested -- kept incomplete here, users address it by measured raw offset.
extern sInitLegoMiniFig g_rocketRacerInit;   // 0x00572a60: the Rocket-Racer spawn descriptor, an Actor Factory.cpp static
struct cSkeleton;   // impl-0047c090: NewActor returns the actor model (stored into cScriptActor+0x00,
                    // the same slot SetSkeleton writes). [inferred] return type -- TODO.
extern sBergInit g_bergInit;   // 0x00572850 (the Berg actor's spawn descriptor)
extern sBergInit g_bossMechInit;   // 0x0056e2a0 (the Boss-Mech actor's spawn descriptor)
extern "C" void *operator_new_4a4190(unsigned int n);   // 0x004a4190

// The "Berg" actor model created by NewBerg (a 0x2a4-byte object). Only the slot-4 init vcall and the +0x8
// flags field are touched here; placeholder-virtual view so the slot-4 call emits `call [reg+0x10]`.
struct cBergActor {
    char         pad04[0x08 - 0x04];   // +0x04..+0x07 (vptr occupies +0x00)
    unsigned int flags;   // +0x08  (NewBerg sets bit 0x400000)
    virtual void v0() {} virtual void v1() {} virtual void v2() {} virtual void v3() {}
    virtual void Initialise();          // slot 4 (+0x10)
    cBergActor(sBergInit &init);        // 0x004c1ee0
};

struct cActorFactory {
    char        pad00[0x08];
    cBergActor *m_bossMech;  // +0x08  cached Boss-Mech actor
    int         m_bossRefs;  // +0x0c
    char        pad10[0x18 - 0x10];
    // PAIR 3 -- the Rocket Racer: the pair NewRocketRacer caches into and DeleteActor `case 3` walks
    // (measured: the object store is at this+0x18, the refcount++ at this+0x1c). MEMBER NAMES are ours
    // [inferred] -- the oracle attests the METHODS, never the field spelling; the OFFSETS are measured.
    void       *m_rocketRacer;   // +0x18  cached Rocket-Racer actor  [inferred]
    int         m_rocketRefs;    // +0x1c  its refcount               [inferred]
    cBergActor *m_berg;      // +0x20  cached singleton actor
    int         m_refCount;  // +0x24

    static cActorFactory *Instance();   // 0x0047b590 (PS2 Instance__13cActorFactory 0x344e60) — local-static singleton
    cBergActor *NewBerg();              // 0x0047bdf0 (PS2 NewBerg__13cActorFactoryFv) — lazily create + refcount
    cBergActor *NewBossMech();          // 0x0047b8f0 (PS2 NewBossMech__13cActorFactoryFv @0x345320)
    cSkeleton *NewSparky();             // 0x0047b7d0 (PS2 NewSparky__13cActorFactoryFv @0x345200 --
                                        // LR2.MAP:5705 symbol row + LR2.MAP:18706 .text row, size 0x120,
                                        // owner Actor Factory.cpp) -- caches PAIR 1: the lazy-create test
                                        // is `83 3e 00` cmp [esi],0 @0x0047b7d6 (the actor at this+0x00)
                                        // and the refcount++ is `8b 46 04`/`40`/`89 46 04`
                                        // @0x0047b8d7/.../0x0047b8dd (this+0x04), the same pair
                                        // DeleteActor `case 0` walks
                                        // (src/actorfactory/ActorFactory.cpp:51 DELACTOR(0x00)).
                                        // NULLARY: its single epilogue ends in a BARE ret (`c3`
                                        // @0x0047b8e7), so NO stack args. Like its twin NewRocketRacer
                                        // below it returns the actor's MODEL at actor+0x64
                                        // (`8b 41 64` @0x0047b8e0), NOT the actor; the `cSkeleton *`
                                        // spelling is that same byte+header inference [inferred], TODO.
    cSkeleton *NewRocketRacer();        // 0x0047bae0 (PS2 NewRocketRacer__13cActorFactoryFv @0x3454f0) -- caches pair 3
                                        // (this+0x18/+0x1c). Returns the actor's MODEL at actor+0x64, NOT the actor; the
                                        // `cSkeleton *` spelling is a byte+header inference [inferred], TODO oracle.
    cSkeleton *NewActor(int actorId);   // 0x0047b610 (PS2 NewActor__13cActorFactoryFi @0x344f40) --
                                        // dispatches on (actorId-1) over six creators 0x0047b7d0..
                                        // 0x0047be70, 0 for an out-of-range id; `ret 4`
    void DeleteActor(int actorId);      // 0x0047b670 (PS2 DeleteActor__13cActorFactoryFi) [REIMPL base — jump-table matcher-artifact floor]
};

#endif // LR2_ACTORFACTORY_H
