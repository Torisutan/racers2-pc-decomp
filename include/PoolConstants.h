#ifndef LR2_POOLCONSTANTS_H
#define LR2_POOLCONSTANTS_H

// Declarations for the OG FP pool constants defined in src/data/PoolConstants.cpp.
// The ONE declaration of each (rule 9): consumers #include this header, they never re-declare a constant.

extern float g_pt75_52f498;   // 0x0052f498  (= 0.75f)
extern float g_two52f8a4;   // 0x0052f8a4  (= 2.0f)
extern float g_pt05_52fae0;   // 0x0052fae0  (= 0.05f) -- distinct object from g_pt05_53205c
extern float g_four5303a4;   // 0x005303a4  (= 4.0f)
extern float g_one532084;   // 0x00532084  (= 1.0f)
extern float g_pt8_53221c;   // 0x0053221c  (= 0.8f)
extern float g_tenth532724;   // 0x00532724  (= 0.1f)
extern float cScrollingMenuFadeTextTime;   // 0x005326c8
extern float cScrollingMenuTextScale;   // 0x005326d0
extern float cScrollingMenuTextYPos;   // 0x005326cc
extern float gAnalogScale;   // 0x005303d0
extern float gAnalogThreshLo;   // 0x0052fb14
extern float gBuilderConst_5326a4;   // 0x005326a4
extern float gBuilderConst_5326b0;   // 0x005326b0
extern float gDemoTimerReset;   // 0x0052f4bc
extern float gFadeTime;   // 0x00530c78
extern float gModelBBoxInit;   // 0x0053545c
extern float g_pt02666667_535470;   // 0x00535470 (= 0x3cda740e, ~0.026666667f)
extern const float g_10000_535458;   // 0x00535458 (= 10000.0f; PS2 role cModel::MAX_RADIUS)
extern float g_neg1100_52f4a4;   // 0x0052f4a4 (= -1100.0f)
extern float g_pt5_5343d8;   // 0x005343d8 (= 0.5f)
extern float g_1_534558;   // 0x00534558 (= 1.0f)
extern float g_pt5_53456c;   // 0x0053456c (= 0.5f)
extern float g_10_534570;   // 0x00534570 (= 10.0f)
extern const float g_pt01_534564;   // 0x00534564 (= 0.01f)
extern float g_1_530b98;   // 0x00530b98 (= 1.0f)
extern float g_3pt14159274_530b84;   // 0x00530b84 (= 3.14159274f)
extern float g_250_53474c;   // 0x0053474c (= 250.0f)
extern float g_3_53477c;   // 0x0053477c (= 3.0f)
extern float g_4_53475c;   // 0x0053475c (= 4.0f)
extern float g_7pt5_534758;   // 0x00534758 (= 7.5f)
extern float g_zero_534750;   // 0x00534750 (= 0.0f)
extern const float g_pt5_534754;   // 0x00534754 (= 0.5f)
// 0x005326a8 is cScrollingMenu::ENLARGED_ICON_SIZE (BuilderCommon.h).
extern float g_pt03_5326ac;   // 0x005326ac (= 0.03f)
// 0x005326bc is cScrollingMenu::ICON_Y_POSITION (BuilderCommon.h).
extern float g_4pt166_5326e0;   // 0x005326e0 (= 4.1666665f)
extern float g_pt24_5326e4;   // 0x005326e4 (= 0.24f)
extern float g_pt002_5326e8;   // 0x005326e8 (= 0.002f)
extern float g_f55_5326ec;   // 0x005326ec (= 55.0f)
extern float g_f69_5326f0;   // 0x005326f0 (= 69.0f)
extern float g_1over128_53166c;   // 0x0053166c (= 1/128)
extern float g_three52f440;   // 0x0052f440 (= 3.0f)
extern float g_pt01_52f3bc;   // 0x0052f3bc (= 0.01f)
extern float g_1pt5_52fa70;   // 0x0052fa70 (= 1.5f)
extern float g_20_5324d4;   // 0x005324d4 (= 20.0f)
extern float g_14_5324d8;   // 0x005324d8 (= 14.0f)
extern float g_neg1_52f2d4;   // 0x0052f2d4 (= -1.0f)
extern float g_255_52f89c;   // 0x0052f89c (= 255.0f)
extern float g_24th532d50;   // 0x00532d50 (= 1/24)
extern float g_pt1_531104;   // 0x00531104 (= 0.1f)
extern float g_negpt1_52f2f4;   // 0x0052f2f4 (= -0.1f)
extern float g_pt025_52fb2c;   // 0x0052fb2c (= 0.025f)
extern float g_2pt2374146_530730;   // 0x00530730 (= 2.2374146f)
extern float g_3pt82999992_53075c;   // 0x0053075c (= 3.83f)
extern float g_pt00392157_53590c;   // 0x0053590c (= 1/255)
extern float g_pt68000001_5309bc;   // 0x005309bc (= 0.68f)
extern float g_pt015625_5309c0;   // 0x005309c0 (= 1/64)
extern float g_pt01171875_5309c4;   // 0x005309c4 (= 3/256)
extern float g_minusTen52f8a0;   // 0x0052f8a0 (= -10.0f; bits 0xc1200000 read from the image)
extern float g_negpt40000001_531c8c;   // 0x00531c8c (= -0.4f)
extern float g_pt5_530284;   // 0x00530284 (= 0.5f)
extern float g_1pt00100005_530258;   // 0x00530258 (= 1.001f)
extern float g_pt5_52fa2c;   // 0x0052fa2c (= 0.5f)
extern float g_pt30000001_52fa48;   // 0x0052fa48 (= 0.3f)
extern float g_1pt10000002_52fa4c;   // 0x0052fa4c (= 1.1f)
extern const float g_pt49000001_52f404;   // 0x0052f404 (= 0.49f)
extern const float g_pt00390625_5309ec;   // 0x005309ec (= 1/256)
extern const float g_2_5339e0;   // 0x005339e0 (= 2.0f)
extern const float g_10_5339e4;   // 0x005339e4 (= 10.0f)
extern float g_127_531934;   // 0x00531934 (= 127.0f)
extern float g_pt4_532f30;   // 0x00532f30 (= 0.4f)
extern float g_3pt14159274_532f54;   // 0x00532f54 (= 3.14159274f)
extern float g_256_532f60;   // 0x00532f60 (= 256.0f)
extern float g_pt5_5332d8;   // 0x005332d8 (= 0.5f)
extern float g_pt25_5332dc;   // 0x005332dc (= 0.25f)
extern float g_1pt25_5332e0;   // 0x005332e0 (= 1.25f)
extern float g_3_5332e4;   // 0x005332e4 (= 3.0f)
extern float g_negpt03333334_533338;   // 0x00533338 (= -1/30)
extern const float gPitFixTimer;   // 0x00531598
extern float gRepeatRoundBias;   // 0x005326f8
extern float gRepeatWidthThreshold;   // 0x0052fb5c
extern float gScrollSpeed;   // 0x005326d4
extern const float gTextBoxDefaultCharTime;   // 0x00530a04
// The three SHARED pool scalars: one .rdata object each, formerly carrying a role name per consumer
// (see the note at the top of src/data/PoolConstants.cpp). Value+address naming, as g_half52f408
// already did -- a role name here is a fiction, since the OG object is an anonymous compiler constant.
extern float g_half52f408;   // 0x0052f408  (= 0.5f)
extern float g_one52f2d0;    // 0x0052f2d0  (= 1.0f)
extern float g_zero52f2f0;   // 0x0052f2f0  (= 0.0f)
extern float g_scale301f4;   // 0x005301f4
extern float g_slider301f8;   // 0x005301f8
extern float gMinSndWheelSpeed;   // 0x00530928  (= 12.0f)
extern float g_fifth52f6e4;   // 0x0052f6e4  (= 0.2f)
extern float g_five530930;   // 0x00530930  (= 5.0f)
extern float g_thirtieth5309d0;   // 0x005309d0  (= 1/30)
extern float g_quarter52f49c;   // 0x0052f49c  (= 0.25f)
extern float g_ten52f3e4;   // 0x0052f3e4  (= 10.0f)
extern float g_pt3_52fa18;   // 0x0052fa18  (= 0.3f)
extern float g_4096_5320b0;   // 0x005320b0  (= 4096.0f)
extern float g_seventieth532208;   // 0x00532208  (= 1/70)
extern float g_onehalf532074;   // 0x00532074  (= 1.5f)
extern float g_pt9_532068;   // 0x00532068  (= 0.9f)
extern float g_pt8_52f3f8;   // 0x0052f3f8  (= 0.8f)
extern float g_thousandth530658;   // 0x00530658  (= 0.001f) -- degenerate-length epsilon
// PI. cCircularThing::SetUpIconsForMenu spreads icons over a full turn as (PI + PI) / count -- the OG
// ADDS the constant to itself rather than multiplying by 2, so 2*PI is not a separate pooled object.
extern float g_pi52fa20;   // 0x0052fa20  (= 3.14159265f)
// A SECOND pooled PI, in a different TU's constant pool. Explosion Effects.cpp uses this one and adds
// it to itself for a full turn, exactly as Circular Thing.cpp does with 0x0052fa20 -- neither build
// carries a pooled 2*PI.
extern float g_pi532d3c;   // 0x00532d3c  (= 3.14159265f)
// Detached-brick launch impulse. cCarBrickManager::DetatchBrickFromCar scales three RNG draws by it:
// X and Z are centred (draw - 0.5) so bricks scatter sideways, Y is NOT, so they always fly UP.
extern float g_8000_5314b8;   // 0x005314b8  (= 8000.0f)
// cLegoCar::UpdatePhysics sleep threshold: linear speed SQUARED below this (with zero throttle and
// all four wheels grounded) puts the car to sleep.
extern float g_pt15_52fa14;   // 0x0052fa14  (= 0.15f)
// Flame Trail.cpp shape constants. The two 3.0f live at DIFFERENT pool addresses and are used for
// different things -- one is the default trail WIDTH, the other the maximum segment LENGTH -- so
// they must stay separate objects even though the value is the same.
extern float g_three532f14;   // 0x00532f14  (= 3.0f)  default trail width
extern float g_three532f18;   // 0x00532f18  (= 3.0f)  maximum segment length
extern float g_pt25_532f34;   // 0x00532f34  (= 0.25f) per-point U advance
extern float g_pt05_532f38;   // 0x00532f38  (= 0.05f) per-point V advance
extern float g_pt75_532f24;   // 0x00532f24  (= 0.75f) RenderDirectly trail-height scale per m_mode
extern float g_fifth532f3c;   // 0x00532f3c  (= 0.2f)  RenderDirectly run-out per unit segment length
extern float g_tenth52f3c8;    // 0x0052f3c8  (= 0.1f)
// 65536.0 -- the scale that turns a per-step fraction into a 16.16 fixed-point increment.
extern float g_65536_5325a4;   // 0x005325a4  (= 65536.0f)
extern float g_pt0125_531680;  // 0x00531680  (= 0.0125f = 1/80)
extern float g_30_53156c;      // 0x0053156c  (= 30.0f)
// cCircularThing::CalcIconPos shape constants (roles read off the formula; values not yet attested).
extern float g_ctRadius52fa38;   // 0x0052fa38  overall radius scale
extern float g_ctSquash52fa3c;   // 0x0052fa3c  vertical squash applied to the Y basis
extern float g_ctScaleUp52fa40;  // 0x0052fa40  scale gain for icons in FRONT (cos > 0)
extern float g_ctScaleDn52fa44;  // 0x0052fa44  scale gain for icons BEHIND (cos <= 0)
// cCharacterBuilderManager::Begin layout constants. **THESE ARE REAL GLOBALS, NOT LITERALS**: the PC
// build ADDS pairs of them at RUNTIME -- 0x00532738 + 0x00532728 at 0x0046465e/0x00464664 (fld/fadd),
// and 0x0053272c + 0x00532738 at 0x004646b6/0x004646bc -- and MSVC would have constant-folded that had
// they been literals. The PS2 twin folds all of them, so only the PC build shows it. VALUES ATTESTED
// FROM THE RETAIL DWORDS (0x00532728 = 0x3c1374bc, 0x0053272c = 0x3d6147ae). The old names here said
// 0.029f / 0.07f and the folded sum quoted with them (0.034) was arithmetic on the wrong value: with
// the retail dwords the pair above folds to 0.014 (0.005 + 0.009) and 0.06 (0.055 + 0.005).
extern float g_pt009_532728;   // 0x00532728  (= 0.009f)  part-label row Y
extern float g_pt055_53272c;   // 0x0053272c  (= 0.055f)  count-label row Y
extern float g_pt9_532730;     // 0x00532730  (= 0.9f)    right-hand column X
extern float g_half532734;     // 0x00532734  (= 0.5f)    minimum-X bias
extern float g_pt005_532738;   // 0x00532738  (= 0.005f)  drop-shadow offset
extern float g_pt85_570d80;    // 0x00570d80  (= 0.85f)   maximum X -- note .data, not .rdata
// Character-builder viewport ratios (fractions of screen w/h). Values ATTESTED by the twin of
// cCharacterBuilderManager::SetUpCamera, which folds each into a literal.
extern float g_pt055_53273c;   // 0x0053273c  (= 0.055f)  viewport x = width  * 0.055
extern float g_pt338_532740;   // 0x00532740  (= 0.338f)  viewport y = height * 0.338
extern float g_pt34_532744;    // 0x00532744  (= 0.34f)   viewport w = width  * 0.34
extern float g_pt584_532748;   // 0x00532748  (= 0.584f)  viewport h = height * 0.584
// Values below ATTESTED by the twin of cCarAIObject::DoCarInteraction, which folds each into a plain
// literal where the PC build keeps the pooled load. Declared here so the evidence survives.
extern float g_one532200;   // 0x00532200  (= 1.0f)
extern float g_26_5320a4;   // 0x005320a4  (= 26.0f)
extern float g_20_531894;   // 0x00531894  (= 20.0f)
extern float g_10_5320a8;   // 0x005320a8  (= 10.0f)
extern float g_pt3_532070;  // 0x00532070  (= 0.3f)
extern float g_negpt05_5321f8;   // 0x005321f8  (= -0.05f) -- its OWN pooled object, not a negation
extern float g_pt05_53205c;   // 0x0053205c  (= 0.05f) -- distinct object from g_pt05_52fae0
// 0x0056f7c8 sits in .data rather than .rdata, so it is a TUNABLE rather than a compiler constant.
// Value 36.0f (= 6^2) attested by the twin's folded literal; used as a squared-distance cutoff.
extern float g_aiPerceptRangeSq56f7c8;   // 0x0056f7c8  (= 36.0f)

// CarAI tuning floats (defined in src/data/PoolConstants.cpp; no oracle names, values read from retail).
extern float g_four53207c;    // 0x0053207c  (= 4.0f)
extern float g_pt6_532080;    // 0x00532080  (= 0.6f)
extern float g_ten532088;     // 0x00532088  (= 10.0f)
extern float g_pt95_5321f0;   // 0x005321f0  (= 0.95f)
extern float g_100_52f4a0;    // 0x0052f4a0  (= 100.0f)

extern float g_99999997952_52f79c;    // 0x0052f79c (= 1e+11f) "no minimum seen yet" sentinel
extern float g_pt03_52f734;    // 0x0052f734 (= 0.03f)  difficulty step
extern float g_pt89999998_52f3f4;   // 0x0052f3f4 (= 0.9f)

extern float g_1over130_53193c;         // 0x0053193c (= 1/130)
extern float g_24_53194c;               // 0x0053194c (= 24.0f)
extern float g_2pt2374146_53189c;       // 0x0053189c (= 2.2374146f; second slot, cf. g_2pt2374146_530730)
extern float g_32_531948;               // 0x00531948 (= 32.0f; the COMPARE form)
extern float g_90_531938;               // 0x00531938 (= 90.0f; the COMPARE form, the store is an immediate)
extern float g_fifty530fa0;             // 0x00530fa0 (= 50.0f)
extern float g_mpt01_531940;            // 0x00531940 (= -0.01f)
extern float g_pt04_530388;             // 0x00530388 (= 0.04f)
extern float g_pt4_52f400;              // 0x0052f400 (= 0.4f; a SECOND 0.4 slot, distinct object)
extern float g_pt66666_531944;          // 0x00531944 (= 0.66666f)
extern float g_pt69999999_52f6e0;       // 0x0052f6e0 (= 0.7f)
extern float g_pt89999998_52f3f4;       // 0x0052f3f4 (= 0.9f)

extern float g_pt75_533014;   // 0x00533014

extern float g_pt04_530388;           // 0x00530388  (= 0.04f)  per-line y step
extern float g_pt69999999_52f6e0;            // 0x0052f6e0  (= 0.7f)   first line's y offset

extern float g_3pt14159274_5331e4;   // 0x005331e4 = 3.1415927f

extern float g_pt02_52f418;   // 0x0052f418 (= 0.02f)

extern float g_10_533bd0;   // 0x00533bd0 (= 10.0f); not in PoolConstants.h, and the OG pushes its VALUE

// Added 16.12.2026 (lead pass over header-blocked rows; values read from the exe):
extern float g_pt16_531c38;      // 0x00531c38 (= 0.16f)          cLegoMiniFig::ModeCarBuilder 0x004504a0
extern float g_1over180_530c58;  // 0x00530c58 (= 1/180)          cWalkerSkeleton::SteerWalkerSkeletonByAngle 0x00452a80
extern float g_8_530478;         // 0x00530478 (= 8.0f)           cTerrain2::SetupDynamicMipDists 0x004cb530
extern float g_68_5367fc;        // 0x005367fc (= 68.0f)          cTerrain2::SetupDynamicMipDists 0x004cb530
extern float g_2_5342b8;         // 0x005342b8 (= 2.0f; PS2 literal) cNetworkControl::CheckDataIsPresent 0x004949a0
extern float g_1em5_52f2f8;      // 0x0052f2f8 (= 1e-5f)          cTerrain2::RayOccluded 0x004d6160

#endif // LR2_POOLCONSTANTS_H
