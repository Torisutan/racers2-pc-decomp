// Weapon scalar-deleting destructors (??_G) — the compiler-generated `scalar deleting destructor` thunk that
// MSVC emits for every polymorphic class with a virtual destructor. Its body is boilerplate and BYTE-IDENTICAL
// across classes (push esi; mov esi,ecx; call ~dtor; if(flag&1) ::operator delete(this); return this; ret 4) —
// the ~dtor it calls is a masked reloc, so the class's real (MI) destructor content does not affect the ??_G
// match. Each weapon subclass's ??_G is a DISTINCT physical fn (calls its own dtor -> no ICF fold), attributed
// to that class but modelled here with one generic polymorphic shape. See [[legoweapons-subsystem]].

struct cWeaponDtorBase { virtual ~cWeaponDtorBase(); };
struct cWeaponScalarDtor : cWeaponDtorBase {
    virtual ~cWeaponScalarDtor();
};
// Out-of-line dtor forces the vtable (and the ??_GcWeaponScalarDtor@@UAEPAXI@Z thunk) to be emitted.
cWeaponScalarDtor::~cWeaponScalarDtor() {}
