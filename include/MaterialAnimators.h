#ifndef LR2_MATERIALANIMATORS_H
#define LR2_MATERIALANIMATORS_H

// Material Animators.cpp: the per-material update callbacks cGameManager registers with the renderer.
#include "Renderer.h"   // cMaterial, cMaterialAnimator

int CrystalMaterialAnimator(cMaterial *material, int mode);      // 0x0045e090 (PS2 0x003643d0)
int CrystalMaterialAnimator1(cMaterial *material, int mode);     // 0x0045e2b0 (PS2 0x003645d0)
int CrystalMaterialAnimator2(cMaterial *material, int mode);     // 0x0045e2d0 (PS2 0x003645e0)
int ShieldMaterialAnimator(cMaterial *material, int mode);       // 0x0045e520 (PS2 0x003647f0)
int MechShieldMaterialAnimator(cMaterial *material, int mode);   // 0x0045e7a0 (PS2 0x00364b20)
int ShaftsMaterialAnimator(cMaterial *material, int mode);       // 0x0045e9e0 (PS2 0x00364da0)
int TankTrackMaterialAnimator(cMaterial *material, int mode);    // 0x0045ec40 (PS2 0x00364fe0)
int PortalMaterialAnimator(cMaterial *material, int mode);       // 0x0045ee90 (PS2 0x00365340)

#endif // LR2_MATERIALANIMATORS_H
