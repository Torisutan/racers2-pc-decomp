// Un-anchored TU placeholder (docs/ai/naming.md scheme): the .cpp containing OG FUN_004653b0 is not
// yet identified (no PS2/LR2.MAP anchor, no PC RTTI). Class tagged by entry: cUnk4653b0. Backend sp5.
//
// NEAR-MATCH FLOOR (87.6% skeleton, control-flow 100%): the OG passes the computed value on the stack
// (push) AND loads a this-field into ecx per call -> the callees are __thiscall methods on member
// sub-objects at unknown per-callee offsets (Ghidra flattened the hidden `this` into a plain arg).
// Reconstructing 5 distinct sub-object callees on an orphan is multi-unknown; __stdcall is the closest.

extern "C" void __stdcall Msg_f690(int);
extern "C" void __stdcall Msg_f650(int);
extern "C" void __stdcall Msg_f570(int);
extern "C" void __stdcall Msg_f5d0(int, int);
extern "C" void __stdcall Msg_f610(int);

struct cUnk4653b0 { void Handle(int *m); };
#define G(o) (*(int *)((char *)this + (o)))

void cUnk4653b0::Handle(int *m)
{
    int v;
    switch (m[0]) {
    case 0:
        v = G(0x2794) + m[2];
        Msg_f690(v);
        Msg_f650(0);
        G(0x279c) = v;
        G(0x27a8) = (m[2] < 5);
        return;
    case 1:
        v = G(0x2790) + m[2];
        Msg_f570(v);
        Msg_f690(G(0x279c));
        Msg_f650(0);
        G(0x2798) = v;
        return;
    case 2:
        v = G(0x2788) + m[2];
        Msg_f5d0(v, 0);
        G(0x27a0) = v;
        return;
    case 3:
        v = G(0x278c) + m[2];
        Msg_f610(v);
        G(0x27a4) = v;
    }
}
