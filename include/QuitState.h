#ifndef LR2_QUITSTATE_H
#define LR2_QUITSTATE_H

// The global game-mode / quit-request block @0x00554450.
//
// IDENTIFIED 2026-07-30 by the convergence method (iters 31-33): SEVEN per-TU names described this one
// address, and reading them together settles its shape --
//   * as a 3-int STRUCT: RaceControl.h and BonusGames.h both wrote  .a = 2, .b = 0, .c = <value>,
//     so the fields sit at +0x00 / +0x04 / +0x08;
//   * as a bare INT: five more views (in LegoRacer.cpp, BattleManager.h, StoryControl.h,
//     DemoMode.h + Minifigs.h, and Secondaries.cpp) wrote 2 or compared against 3 and 4 -- and every
//     one of them touched ONLY THE FIRST FIELD.
// So the int views were reading `.a` through a narrower type. One struct, one name.
// (The seven original names are deliberately NOT repeated here: a global rename pass over this file
//  would rewrite them and destroy the explanation -- which is exactly what happened once already.)
//
// NAMES ARE REPO-LOCAL: LR2.MAP carries no data symbol for this address and none of the seven names was
// attested. `sQuitState` / `g_quitState` are kept because they were the most descriptive of the set and
// already modelled the full 3-field shape. TODO attest.
struct sQuitState {
    int a;   // +0x00  mode / quit code (2 = quit requested; compared against 3 and 4 as a play mode)
    int b;   // +0x04
    int c;   // +0x08
};

extern sQuitState g_quitState;   // 0x00554450  [names repo-local, shape from convergence]

#endif // LR2_QUITSTATE_H
