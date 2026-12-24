#ifndef LR2_RACESTARTCONSTANTS_H
#define LR2_RACESTARTCONSTANTS_H

// Race start timing: the gap between the start lights and the power-start window.
// Header and constant names [inferred].

const float StartLightTime = 0.8f;
const float StartLightsTotalTime = StartLightTime * 3.0f - StartLightTime;

// LR2.MAP also lists an unused constant StartLightRenderGroupIndex for exactly the 38 files that include this header. Nothing in the
// PC game or on PS2 reads it, so it has no address and its value is not known.

const float PowerStartTime = 0.25f;
const float PowerStartScale = 1.0f / PowerStartTime;

#endif
