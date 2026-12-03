
// File-scope constant initialiser (OG 0x004c5ba0, 0xf bytes) -- fld [0x00536658] / fadd st(0),st(0) /
// fstp [0x0067b638] / ret. 0x00536658 was READ from the image and holds 0x40490fdb == 3.14159274f, so
// this precomputes a full turn into 0x0067b638. `fadd st(0),st(0)` is x + x, never x * 2.0f; VC6 cannot
// fold it because pi is an extern const. Twelfth instance of the shape.
//
// NEITHER GLOBAL IS ORACLE-NAMED -- both names below are our address-anchored placeholders.
//
// TU ATTRIBUTION: this sits ON a TU boundary (the row before is src/anim/AnimMaster.cpp), so containment
// settles nothing. Placed here by the AFTER-SIDE rule under its 0x10-proximity guard, checked BOTH ways:
// the next rowed function is 0x004c5bb0, exactly 0x10 later (this 0xf body plus its single 0x90 pad runs
// straight into it), AND no other unrowed member of the family resolves to that same next-row. One 2*PI
// global per TU, and none is yet claimed for this src -- note src/render also contains Rendering.cpp,
// a DIFFERENT object file, which owns its own at 0x004dc580. An inference from consistent cases, not an
// attested fact.
//
// Written as a NAMED function, not a file-scope global: the global form emits a `$E<n>` thunk whose
// number shifts when the TU gains another global. A named function has a stable mangled label.
extern float g_pi536658;
extern float g_twopi67b638;

void InitConst67b638() { g_twopi67b638 = g_pi536658 + g_pi536658; }
