#ifndef LR2_LINKABLE_H
#define LR2_LINKABLE_H

// cLinkable [inferred] — the placeholder-virtual interface for the object-relink broadcast used by
// ForceEngineObjectLinking (Engine Linking.cpp) and ForceGameObjectLinking (Ensure Objects Linked.cpp).
// ForceLinking() is vtable slot 2 (byte 8); v0/v1 only pad the slot index so the vcall lands correctly.
// NOT IN ORACLE: this is a masked-vcall VIEW (the real manager singletons each have their own class);
// no attested class name, so the name is [inferred] and the header is dedicated per the 0-oracle rule.
// Consumers hold cLinkable* globals (identities masked in the byte-match) and call ForceLinking().
struct cLinkable {
    virtual void v0() {}
    virtual void v1() {}
    virtual void ForceLinking();   // slot 2 (byte 8)
};

#endif // LR2_LINKABLE_H
