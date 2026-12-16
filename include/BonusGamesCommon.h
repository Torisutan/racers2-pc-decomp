// Bonus Games Common.cpp -- globals of this compiland (cBonusGameManager itself lives in BonusGames.h).

#ifndef LR2_BONUSGAMESCOMMON_H
#define LR2_BONUSGAMESCOMMON_H

// LR2.MAP `TimeGateValues (Bonus Games Common.cpp)`: the descending countdown gates 30/25/20/15/13/11/9/7
// that StateActive (and Sandy's override) index with m_countdownIdx.
extern const float TimeGateValues[];   // 0x0054934c

// The intro-script names Begin picks between, and the "/script" command-line override: the OG's own
// .rdata strings (no oracle symbol; repo-local names).
extern char s_bonusIntro1[];   // 0x00549488 "bonus_intro_1"
extern char s_bonusIntro2[];   // 0x00549498 "bonus_intro_2"
extern char s_scriptOpt[];     // 0x0053eafc "/script" (retail bytes)

#endif // LR2_BONUSGAMESCOMMON_H
