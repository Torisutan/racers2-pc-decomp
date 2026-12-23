#ifndef LR2_LAYOUTCHECK_H
#define LR2_LAYOUTCHECK_H

// Compile-time size and offset checks of this reconstruction (not in the original source). All of them redeclare ONE array:
// VC6 orders some equal-cost loads by a running symbol number, and a typedef per check moved that number away from retail's.
#define LR2_CHECK(cond) extern char lr2_check[(cond) ? 1 : -1]

#endif // LR2_LAYOUTCHECK_H
