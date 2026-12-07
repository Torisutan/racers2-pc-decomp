// Message Box.cpp -- cMessageBox (front-end modal message/prompt widget). PS2 twin Message Box.cpp /
// cMessageBox. Backend base. See include/MessageBox.h for how the TU was identified and for the
// oracle's eight-function inventory.

#include "MessageBox.h"

// cMessageBox::cMessageBox()  (OG 0x004239f0, 0xc; PS2 __ct__11cMessageBoxFv 0x00336420, 0x10) --
// zero the two leading dwords.
//
// SIX INSTRUCTIONS: mov eax,ecx / mov edx,eax / xor ecx,ecx / mov [edx],ecx / mov [edx+4],ecx / ret,
// then four 0x90 padding bytes before the next function at 0x00423a00. Extent 0xc confirmed.
//
// THE CODEGEN SAYS THIS IS AN ARRAY, NOT TWO FIELDS -- which makes the match a LAYOUT finding, not
// just a byte result. Three registers to clear two dwords is the tell. Written as independent scalar
// assignments (`f0 = 0; f4 = 0;`) VC6 folds the zero into the store immediates, giving
// `mov [eax],0` / `mov [eax+4],0` -- two 6-byte instructions and no `xor` at all, 22% and structurally
// wrong. Written as an unrolled two-iteration loop over an array it materialises the zero ONCE in a
// register and stores it ascending, which is exactly the OG: mov eax,ecx (park `this` for the ctor's
// return value) / mov edx,eax (a second base register, because ecx is about to be clobbered) /
// xor ecx,ecx / mov [edx],ecx / mov [edx+4],ecx / ret.
//
// Six shapes were compared (array+loop, array+hoisted-index loop, array+named-null, two scalars,
// chained scalars, scalars via a named zero); ONLY the loop form matches. The sibling widget in the
// same call tree, cCircularThing, clears its four index arrays the same way -- so this is the TU
// family's idiom, not a coincidence.
cMessageBox::cMessageBox()
{
    for (int i = 0; i < 2; i++)
        m_str[i] = 0;
}

// cMessageBox::ShutDown()  (OG 0x00423a00, 0x24) -- release the two owned text strings, back to front.
//
// MOVED HERE 2026-09-02 (tick 197) FROM src/network/NetworkControl.cpp, WHERE IT WAS ROWED UNDER AN
// INVENTED CLASS NAME. It was `cStringThing::FreeStrings`, byte-DONE and gate-green for weeks -- and
// `cStringThing` appears NOWHERE IN LR2.MAP. A green golden validates codegen, never naming, so nothing
// in the byte gates could ever have caught it; what caught it was a pre-flight assertion in the previous
// tick's bank script firing on prose.
//
// FIVE THINGS PUT IT ON cMessageBox: (1) the object is exactly the two-pointer array at +0x00/+0x04 that
// the byte-matched cMessageBox ctor nulls, and this Free()s both -- ctor and teardown agree on the
// layout; (2) the oracle tree lists ShutDown__11cMessageBoxFv under ShutDownObject__17cSecondaryManagerFv,
// whose PC twin is one of the callers; (3) the cBattleManager::EndBattle row's PS2 1:1 callee correlation
// independently placed cMessageBox::End at this address; (4) the NetworkControl call site reached the
// object through secondaryManager+0x8c, and the BattleManager row records cMessageBox::Begin being called
// on that same +0x8c slot; (5) cSecondaryManager::InitialiseObject is where the ctor is called from, so
// the manager is the owner.
//
// The loop is a DO-WHILE with a descending pointer and a separate counter -- `p--` after the body and
// `--i != 0` as the condition, which is what produces the backward walk with the count in edi.
void cMessageBox::ShutDown()
{
    cTextString **p = &m_str[1];
    int i = 2;
    do {
        if (*p != 0) {
            (*p)->Free();
            *p = 0;
        }
        p--;
    } while (--i != 0);
}

// cMessageBox::SetClipWindow(const sPoint&, const sPoint&)  (OG 0x00423d00, 0x2d; PS2 0x00336950, 0x6c)
// -- hand the clip rectangle to both owned text strings.
//
// EXTENT IS 0x2d, NOT THE 0x30 A GAP MAP REPORTS: the body ends `ret 8` at 0x00423d2a and three 0x90
// bytes pad up to the next function at 0x00423d30. Padding is not code.
//
// THE LOOP RUNS FORWARD HERE AND BACKWARD IN ShutDown, and that is the OG s doing, not a choice: this
// one walks `add esi,4` from slot 0, while the teardown walks `sub esi,4` from slot 1. Same object,
// same two slots, opposite directions -- so the source has to spell each one the way the OG did rather
// than picking one idiom for both.
//
// Only the two-argument call needs care. On entry arg1 is at [esp+4] and arg2 at [esp+8]; after the
// first `push ebx` the OG reads [esp+0xc], which is arg2, and after `push ebp` it reads [esp+0xc]
// again, which is now arg1. So ebx holds mx and ebp holds mn, and the pushes then go `push ebx` then
// `push ebp` -- right-to-left, i.e. SetClipWindow(mn, mx) in source order. Passing them straight
// through in declaration order reproduces it.
void cMessageBox::SetClipWindow(const sPoint &mn, const sPoint &mx)
{
    cTextString **p = &m_str[0];
    int i = 2;
    do {
        if (*p != 0)
            (*p)->SetClipWindow(mn, mx);
        p++;
    } while (--i != 0);
}

// cMessageBox::GetBounds(sPoint&, sPoint&)  (OG 0x00423d30, 0xe0; PS2 0x003369C0, 0x11c) -- expand the
// caller's rectangle to cover both owned text strings.
//
// EXTENT 0xe0, NOT the 0xf0 to the next start: the body ends ret 8 at 0x00423e0d, and the 16 bytes at
// 0x00423e10 are a SEPARATE five-byte jmp thunk plus padding (the same e9 0b 00 00 00 shape that
// precedes each of this cluster's constant initialisers).
//
// IT ACCUMULATES INTO THE OUT-PARAMS RATHER THAN SEEDING THEM. On the normal path mn/mx are only ever
// read-compared-and-narrowed, so the caller supplies the starting rectangle; only the degenerate path
// (first string null) writes them outright, with the inverted-empty pair mn={1,1} / mx={0,0}.
//
// The comparison senses come straight from the FPU status-word tests: `test ah,1` after fcomp is the
// C0 (less-than) bit, so those two are `<`; `test ah,0x41` with a JNZ skips on C0|C3 (less or equal),
// so those two are `>`.
//
// REIMPLEMENTED, NOT BLESSED: 89.3 percent skeleton, control flow 100 percent, OG 75 insns vs ours 75.
// THE ENTIRE RESIDUAL IS EIGHT INSTRUCTIONS AND ONE STACK SLOT. The frame is 16 bytes -- exactly two
// sPoints -- and the loop's pair lands correctly at +0 and +8. The degenerate branch's temp lands at
// +0 where the OG puts it at +8, so its four store/reload pairs read `[esp]`/`[esp+4]` instead of
// `[esp+8]`/`[esp+12]`. Nothing else differs anywhere in the function.
//
// VC6 GIVES SLOT +0 TO THE FIRST LOCAL IT SEES USED, and this branch is emitted first, so its temp
// always wins +0. For the OG's layout the loop's `a` must be allocated first while this branch's temp
// takes +8 -- which no arrangement of declaration order or scope reproduces. FIVE variants were
// compared (temp inner vs function scope, both declaration orders, and reusing the loop's own `b`) and
// ALL FIVE scored an IDENTICAL 89.3 percent. Per the false-floor rule, five identical scores mean the
// source-shape hypothesis is wrong, not that it needs more permutations -- so this is recorded, not
// guessed at further. A 2-element array WAS tried and is worse (63.6 percent: it forces an ebp frame).
void cMessageBox::GetBounds(sPoint &mn, sPoint &mx)
{
    if (m_str[0] == 0) {
        sPoint t;
        t.x = 1.0f;
        t.y = 1.0f;
        mn = t;
        t.x = 0.0f;
        t.y = 0.0f;
        mx = t;
        return;
    }

    cTextString **p = &m_str[0];
    int i = 2;
    do {
        cTextString *s = *p;
        if (s != 0 && s->text[0] != 0) {
            sPoint a, b;
            s->GetStringBounds(a, b);
            if (a.x < mn.x) mn.x = a.x;
            if (a.y < mn.y) mn.y = a.y;
            if (b.x > mx.x) mx.x = b.x;
            if (b.y > mx.y) mx.y = b.y;
        }
        p++;
    } while (--i != 0);
}
