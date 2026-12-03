#ifndef LR2_WAVEFORMS_H
#define LR2_WAVEFORMS_H

// Waveforms.cpp — cWaveForm and its six shape subclasses, plus the factory that picks between them.
// PS2 oracle: Waveforms.cpp / cWaveForm (LR2.MAP). Every class name and the type->class mapping below is
// ATTESTED: the twin of cWaveForm::Factory names each vtable it installs
// (__vt__17cWaveFormTriangle, __vt__15cWaveFormSquare, __vt__12cWaveFormSaw, __vt__15cWaveFormInvSaw,
// __vt__14cWaveFormNoise, __vt__12cWaveFormSin), so the arm-to-class map is read off the oracle rather
// than inferred from the PC's bare vtable addresses.

// sInitWaveForm — the factory's input. Only the type selector is interpreted; the other four dwords are
// copied verbatim into the constructed waveform at +0x04..+0x10. Field NAMES beyond `type` are left
// neutral: this is the only call site seen so far, so naming them would be inventing meaning.
struct sInitWaveForm {
    int type;   // +0x00  1=Triangle, 2=Square, 3=Saw, 4=InvSaw, 5=Noise, anything else=Sin
    int f04;    // +0x04
    int f08;    // +0x08
    int f0c;    // +0x0c
    int f10;    // +0x10
};

// The six shape vtables (PC addresses, 3 slots each at stride 0xc). Declared as externs in the tree's
// standard idiom rather than modelled as real C++ vtables, since nothing here constructs a waveform
// through a language-level `new`.
extern int cWaveFormTriangle_vt;   // 0x00533168  type 1
extern int cWaveFormSquare_vt;     // 0x0053315c  type 2
extern int cWaveFormSaw_vt;        // 0x00533150  type 3
extern int cWaveFormInvSaw_vt;     // 0x00533144  type 4
extern int cWaveFormNoise_vt;      // 0x00533138  type 5
extern int cWaveFormSin_vt;        // 0x0053312c  default

struct cWaveForm {
    // VIRTUAL LAYOUT (03.12.2026): every waveform vtable is 3 slots (PS2 __vt 0x14 = 8-byte header + 3):
    // slot 0 the (scalar deleting) destructor, slot 1 Evaluate(float), slot 2 PhaseEvaluate(float) -- names
    // from the PS2 overrides (cWaveFormSin::Evaluate / ::PhaseEvaluate, cWaveForm::~cWaveForm). Declared-only:
    // nothing in the tree constructs a waveform through a language-level `new` yet (open item vptr-cWaveForm).
    virtual ~cWaveForm();                    // slot 0  (??_G 0x0047aed0)
    virtual float Evaluate(float t);         // slot 1
    virtual float PhaseEvaluate(float t);    // slot 2

    // 0x0047ad80 (PS2 Factory__9cWaveFormFRC13sInitWaveForm). STATIC -- the PC function takes no `this`
    // and is __cdecl, which is what MSVC emits for a static member.
    static cWaveForm *Factory(const sInitWaveForm &init);
};

#endif // LR2_WAVEFORMS_H
