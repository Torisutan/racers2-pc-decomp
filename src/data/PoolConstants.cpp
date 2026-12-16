// PoolConstants.cpp -- definitions for the OG's read-only FP pool constants.
//
// These are the .rdata scalars that dozens of TUs reference through `extern float ...` and that nothing
// defined, so every one was an unresolved external. The values are NOT inferred: each was read out of
// docs/reference/LR2/'LEGO Racers 2.exe' at the address its declaration records, via
// tools/read_data_consts.py (VA -> PE section -> file offset -> unpack). Four of them independently agree
// with values the declarations already documented in prose (0.75 / 0.05 / 1.0 / 2.0), which is what
// validated the reader before it was trusted on the rest.
//
// There is no LR2.MAP owner TU for a pool constant, so they are defined here rather than scattered.
// Behaviour, not layout: our .rdata will not match the OG's, which byte-matching never depended on.
//
// COLLAPSED 2026-07-30 (link-closure alias work). Three of these addresses were each carrying SEVERAL
// names -- one invented per consuming TU for what is a single anonymous compiler pool scalar -- and so
// got several separate storage slots here. They are now one name and one slot each:
//   0x0052f2d0 (1.0f)  g_one52f2d0   <- was gRepeatNumerator, gTextDefaultScale
//   0x0052f2f0 (0.0f)  g_zero52f2f0  <- was gBuilderZero_52f2f0, gRacerZero_52f2f0, and Pause.cpp's
//                                        `const float g_pauseTimeEpsilon` (const mangles as @@3MB, not
//                                        @@3MA, so it was a third symbol). Defined here for the first
//                                        time -- it was deliberately WITHHELD until the names collapsed,
//                                        so that defining it could not mint 3 objects out of 1.
//   0x0052f408 (0.5f)  g_half52f408  <- was gAnalogThreshHi, gNPCTextLeadIn, gOverlayHalf
// The role names were fictions: 0x0052f2d0 was "gRepeatNumerator" in the builder and a bare threshold in
// CarAI.cpp. Value+address naming states only what is actually known. Our .rdata will not match the OG's
// layout, which byte-matching never depended on.

#include "PoolConstants.h"

float g_pt75_52f498 = 0.75f;   // 0x0052f498  (bits 0x3f400000)
float g_two52f8a4 = 2.0f;   // 0x0052f8a4  (bits 0x40000000)
float g_pt05_52fae0 = 0.05000000074505806f;   // 0x0052fae0  (bits 0x3d4ccccd)
float g_four5303a4 = 4.0f;   // 0x005303a4  (bits 0x40800000)
float g_one532084 = 1.0f;   // 0x00532084  (bits 0x3f800000)
float g_pt8_53221c = 0.800000011920929f;   // 0x0053221c  (bits 0x3f4ccccd)
float g_tenth532724 = 0.10000000149011612f;   // 0x00532724  (bits 0x3dcccccd)
// cCharacterBuilderManager::Begin row-Y pair. Defined 2026-10-16 under value-bearing names; the
// previous declarations asserted 0.029f and 0.07f at these addresses and neither slot had a
// definition at all. Bits measured in the retail image at the recorded VAs, not inferred
// (queue def-pool-lies-532728).
float g_pt009_532728 = 0.008999999612569809f;   // 0x00532728  (bits 0x3c1374bc)
float g_pt055_53272c = 0.054999999701976776f;   // 0x0053272c  (bits 0x3d6147ae)
float cScrollingMenuFadeTextTime = 0.20000000298023224f;   // 0x005326c8  (bits 0x3e4ccccd)
float cScrollingMenuTextScale = 0.4000000059604645f;   // 0x005326d0  (bits 0x3ecccccd)
float cScrollingMenuTextYPos = 0.25200000405311584f;   // 0x005326cc  (bits 0x3e810625)
float gAnalogScale = 0.007874015718698502f;   // 0x005303d0  (bits 0x3c010204)
float gAnalogThreshLo = -0.5f;   // 0x0052fb14  (bits 0xbf000000)
float gBuilderConst_5326a4 = 0.07999999821186066f;   // 0x005326a4  (bits 0x3da3d70a)
float gBuilderConst_5326b0 = 0.07000000029802322f;   // 0x005326b0  (bits 0x3d8f5c29)
float gBuilderEps_530658 = 0.0010000000474974513f;   // 0x00530658  (bits 0x3a83126f)
float gDemoTimerReset = 45.0f;   // 0x0052f4bc  (bits 0x42340000)
float gFadeTime = 0.699999988079071f;   // 0x00530c78  (bits 0x3f333333)
float gModelBBoxInit = 2147483648.0f;   // 0x0053545c  (bits 0x4f000000)
const float gPitFixTimer = 0.30000001192092896f;   // 0x00531598  (bits 0x3e99999a)
float gRepeatRoundBias = 0.49998998641967773f;   // 0x005326f8  (bits 0x3efffeb0)
float gRepeatWidthThreshold = 9.999999747378752e-05f;   // 0x0052fb5c  (bits 0x38d1b717)
float gScrollSpeed = -0.125f;   // 0x005326d4  (bits 0xbe000000)
const float gTextBoxDefaultCharTime = 0.10000000149011612f;   // 0x00530a04  (bits 0x3dcccccd)
float g_corkBuildTime = 4.5f;   // 0x0053365c  (bits 0x40900000; PS2 m_CorkBuildTime = 4.5)
float g_corkFireTime = 0.0f;   // 0x00533660  (bits 0x00000000; PS2 m_CorkFireTime = 0.0)
// The three shared scalars -- one object each (see the collapse note at the top of this file).
float g_half52f408 = 0.5f;   // 0x0052f408  (bits 0x3f000000)
float g_one52f2d0 = 1.0f;    // 0x0052f2d0  (bits 0x3f800000)
float g_zero52f2f0 = 0.0f;   // 0x0052f2f0  (bits 0x00000000)
float g_scale301f4 = 0.3499999940395355f;   // 0x005301f4  (bits 0x3eb33333)
float gMinSndWheelSpeed = 12.0f;   // 0x00530928  (bits 0x41400000)
float g_fifth52f6e4 = 0.20000000298023224f;   // 0x0052f6e4  (bits 0x3e4ccccd)
float g_five530930 = 5.0f;   // 0x00530930  (bits 0x40a00000)
float g_thirtieth5309d0 = 0.0333333351f;   // 0x005309d0  (bits 0x3d088889, = 1/30)
float g_slider301f8 = 0.0f;   // 0x005301f8  (bits 0x00000000)
float m_FadeDownTime = 3.0f;   // 0x533d58  (bits 0x40400000; PS2 m_FadeDownTime = 3.0)
float m_FadeTime = 3.0f;   // 0x53383c  (bits 0x40400000)
float m_FadeUpTime = 0.5f;   // 0x533d60  (bits 0x3f000000)
float m_GrowTime = 6.0f;   // 0x533838  (bits 0x40c00000)
float m_LaunchTime = 1.2000000476837158f;   // 0x53356c  (bits 0x3f99999a)
float m_ReleaseTime = 2.0f;   // 0x533834  (bits 0x40000000)
float m_ShockBuildTime = 3.0f;   // 0x00533aac  (bits 0x40400000; PS2 m_ShockBuildTime = 3.0)
float m_ShockFireTime = 4.0f;   // 0x00533ab0  (bits 0x40800000; PS2 m_ShockFireTime = 4.0)
float m_StealthTime = 5.0f;   // 0x533d5c  (bits 0x40a00000; PS2 m_StealthTime = 5.0)
float m_ThunderBuildTime = 4.5f;   // 0x00533e64  (bits 0x40900000; PS2 m_ThunderBuildTime = 4.5)
float m_ThunderFireTime = 0.0f;   // 0x00533e68  (bits 0x00000000; PS2 m_ThunderFireTime = 0.0)
// Flame Trail.cpp UpdateFlamePoint (0x00476dd0) shape constants. Values read out of the retail image at
// the address in the comment (0x0052f3bc = 0a d7 23 3c, 0x00532f30 = cd cc cc 3e).
float g_pt01_52f3bc = 0.009999999776482582f;   // 0x0052f3bc  (bits 0x3c23d70a = 0.01f; retail bytes 0a d7 23 3c)
float g_pt4_532f30 = 0.4f;     // 0x00532f30  (bits 0x3ecccccd)
float g_neg1_52f2d4 = -1.0f;   // 0x0052f2d4  (bits 0xbf800000)
float g_negpt1_52f2f4 = -0.10000000149011612f;   // 0x0052f2f4  (bits 0xbdcccccd)
float g_pt89999998_52f3f4 = 0.8999999761581421f;   // 0x0052f3f4  (bits 0x3f666666)
extern const float g_pt49000001_52f404;   // external const (consumer declares extern const float -> ?g_pt49000001_52f404@@3MB)
const float g_pt49000001_52f404 = 0.49000000953674316f;   // 0x0052f404  (bits 0x3efae148)
float g_pt02_52f418 = 0.019999999552965164f;   // 0x0052f418  (bits 0x3ca3d70a)
float g_100_52f4a0 = 100.0f;   // 0x0052f4a0  (bits 0x42c80000)
// The four .rdata pool constants cCarAIObject::UpdateObject (0x004560f0) loads by address. Values and
// bit patterns read straight out of the retail image at the address in each comment. No oracle name
// exists for any of them (TODO), so the name is value+address.
float g_four53207c = 4.0f;     // 0x0053207c  (bits 0x40800000; retail bytes 00 00 80 40)
float g_pt6_532080 = 0.6000000238418579f;    // 0x00532080  (bits 0x3f19999a; retail bytes 9a 99 19 3f)
float g_ten532088 = 10.0f;    // 0x00532088  (bits 0x41200000; retail bytes 00 00 20 41)
float g_pt95_5321f0 = 0.949999988079071f;    // 0x005321f0  (bits 0x3f733333; the dword right after the
                                              //  cCarAIObject vtable 0x00532180+0x70)
float g_neg1100_52f4a4 = -1100.0f;   // 0x0052f4a4  (bits 0xc4898000)
float g_pt69999999_52f6e0 = 0.699999988079071f;   // 0x0052f6e0  (bits 0x3f333333)
float g_pt03_52f734 = 0.029999999329447746f;   // 0x0052f734  (bits 0x3cf5c28f)
float g_99999997952_52f79c = 99999997952.0f;   // 0x0052f79c  (bits 0x51ba43b7)
float g_1pt10000002_52f7a0 = 1.100000023841858f;   // 0x0052f7a0  (bits 0x3f8ccccd)
float g_negpt25_52f7a4 = -0.25f;   // 0x0052f7a4  (bits 0xbe800000)
float g_99999pt8984375_52f7a8 = 99999.8984375f;   // 0x0052f7a8  (bits 0x47c34ff3)
float g_255_52f89c = 255.0f;   // 0x0052f89c  (bits 0x437f0000)
float g_pt15000001_52fa14 = 0.15000000596046448f;   // 0x0052fa14  (bits 0x3e19999a)
float g_pt5_52fa2c = 0.5f;   // 0x0052fa2c  (bits 0x3f000000)
float g_pt30000001_52fa48 = 0.30000001192092896f;   // 0x0052fa48  (bits 0x3e99999a)
float g_1pt10000002_52fa4c = 1.100000023841858f;   // 0x0052fa4c  (bits 0x3f8ccccd)
float g_1pt5_52fa70 = 1.5f;   // 0x0052fa70  (bits 0x3fc00000)
float g_pt025_52fb2c = 0.02500000037252903f;   // 0x0052fb2c  (bits 0x3ccccccd)
float g_1pt00100005_530258 = 1.0010000467300415f;   // 0x00530258  (bits 0x3f8020c5)
float g_pt5_530284 = 0.5f;   // 0x00530284  (bits 0x3f000000)
float g_pt04_530388 = 0.03999999910593033f;   // 0x00530388  (bits 0x3d23d70a)
float g_2pt2374146_530730 = 2.237414598464966f;   // 0x00530730  (bits 0x400f31cd)
float g_3pt82999992_53075c = 3.8299999237060547f;   // 0x0053075c  (bits 0x40751eb8)
float g_pt68000001_5309bc = 0.6800000071525574f;   // 0x005309bc  (bits 0x3f2e147b)
float g_pt015625_5309c0 = 0.015625f;   // 0x005309c0  (bits 0x3c800000, = 1/64)
float g_pt01171875_5309c4 = 0.01171875f;   // 0x005309c4  (bits 0x3c400000, = 3/256)
extern const float g_pt00390625_5309ec;   // external const (consumer declares extern const float -> ?g_pt00390625_5309ec@@3MB)
const float g_pt00390625_5309ec = 0.00390625f;   // 0x005309ec  (bits 0x3b800000)
float g_3pt14159274_530b84 = 3.1415927410125732f;   // 0x00530b84  (bits 0x40490fdb)
float g_1_530b98 = 1.0f;   // 0x00530b98  (bits 0x3f800000)
float g_pt1_531104 = 0.10000000149011612f;   // 0x00531104  (bits 0x3dcccccd)
float g_30_53156c = 30.0f;   // 0x0053156c  (bits 0x41f00000)
float g_pt0125_531680 = 0.012500000186264515f;   // 0x00531680  (bits 0x3c4ccccd)
float g_pt25_53169c = 0.25f;   // 0x0053169c  (bits 0x3e800000)
float g_pt80000001_5316a0 = 0.800000011920929f;   // 0x005316a0  (bits 0x3f4ccccd)
float g_pt25_5316a4 = 0.25f;   // 0x005316a4  (bits 0x3e800000)
float g_1pt20000005_5316b4 = 1.2000000476837158f;   // 0x005316b4  (bits 0x3f99999a)
float g_20_531894 = 20.0f;   // 0x00531894  (bits 0x41a00000)
float g_negpt40000001_531c8c = -0.4000000059604645f;   // 0x00531c8c  (bits 0xbecccccd)
float g_negpt05_5321f8 = -0.05000000074505806f;   // 0x005321f8  (bits 0xbd4ccccd)
float g_1pt5_532234 = 1.5f;   // 0x00532234  (bits 0x3fc00000)
float g_12000_5322e8 = 12000.0f;   // 0x005322e8  (bits 0x463b8000)
float g_40_5322ec = 40.0f;   // 0x005322ec  (bits 0x42200000)
float g_20_5324d4 = 20.0f;   // 0x005324d4  (bits 0x41a00000)
float g_14_5324d8 = 14.0f;   // 0x005324d8  (bits 0x41600000)
float g_pt115_5326a8 = 0.11500000208616257f;   // 0x005326a8  (bits 0x3deb851f)
float g_pt03_5326ac = 0.029999999329447746f;   // 0x005326ac  (bits 0x3cf5c28f)
// The Explosion Effects.cpp pool PI. Declared in PoolConstants.h since the class-recon pass but never
// DEFINED, so every consumer was an unresolved external. Its eight disp32 consumers are all in the
// explosion TU family; cExplosionBlastRing::Render (0x00471c30) is the first one reconstructed, and it
// reads the value with `fld [0x00532d3c]` + `fadd st(0),st` -- this TU ADDS PI to itself for a full turn
// exactly as Circular Thing.cpp does with 0x0052fa20, so there is no pooled 2*PI to define. 0x00532d58
// is a different pool's PI and is NOT this one.
float g_pi532d3c = 3.1415927410125732f;   // 0x00532d3c  (bits 0x40490fdb)
// 1/24 -- the ring ANGLE STEP denominator. Exactly ONE disp32 consumer in the whole of .text (0x00471c54,
// inside cExplosionBlastRing::Render), so it is that body's private pool scalar and the declaration is
// per-TU, like g_255_52f89c in CircularThing.cpp. Neighbours read in the image and deliberately NOT
// reused: 0x00532d4c = 0.0005f, 0x00532d54 = 1/60f, 0x00532d58 = another PI.
float g_24th532d50 = 0.0416666679f;   // 0x00532d50  (bits 0x3d2aaaab)
float g_3pt14159274_532f54 = 3.1415927410125732f;   // 0x00532f54  (bits 0x40490fdb)
float g_256_532f60 = 256.0f;   // 0x00532f60  (bits 0x43800000)
float g_pt75_533014 = 0.75f;   // 0x00533014  (bits 0x3f400000)
float g_3pt14159274_5330f4 = 3.1415927410125732f;   // 0x005330f4  (bits 0x40490fdb)
float g_pt40000001_5331b8 = 0.4000000059604645f;   // 0x005331b8  (bits 0x3ecccccd)
float g_3pt14159274_5331e4 = 3.1415927410125732f;   // 0x005331e4  (bits 0x40490fdb)
float g_pt5_5332d8 = 0.5f;   // 0x005332d8  (bits 0x3f000000)
float g_pt25_5332dc = 0.25f;   // 0x005332dc  (bits 0x3e800000)
float g_1pt25_5332e0 = 1.25f;   // 0x005332e0  (bits 0x3fa00000)
float g_3_5332e4 = 3.0f;   // 0x005332e4  (bits 0x40400000)
float g_negpt03333334_533338 = -0.03333333507180214f;   // 0x00533338  (bits 0xbd088889)
float g_pt25_533348 = 0.25f;   // 0x00533348  (bits 0x3e800000)
extern const float g_2_5339e0;   // external const (consumer declares extern const float -> ?g_2_5339e0@@3MB)
const float g_2_5339e0 = 2.0f;   // 0x005339e0  (bits 0x40000000)
extern const float g_10_5339e4;   // external const (consumer declares extern const float -> ?g_10_5339e4@@3MB)
const float g_10_5339e4 = 10.0f;   // 0x005339e4  (bits 0x41200000)
float g_10_533bd0 = 10.0f;   // 0x00533bd0  (bits 0x41200000)
float g_pt5_5343d8 = 0.5f;   // 0x005343d8  (bits 0x3f000000)
float g_1_534558 = 1.0f;   // 0x00534558  (bits 0x3f800000)
extern const float g_pt01_534564;   // external const (consumer declares extern const float -> ?g_pt01_534564@@3MB)
const float g_pt01_534564 = 0.009999999776482582f;   // 0x00534564  (bits 0x3c23d70a)
float g_pt5_53456c = 0.5f;   // 0x0053456c  (bits 0x3f000000)
float g_10_534570 = 10.0f;   // 0x00534570  (bits 0x41200000)
float g_250_53474c = 250.0f;   // 0x0053474c  (bits 0x437a0000)
float g_zero_534750 = 0.0f;   // 0x00534750  (bits 0x00000000)
extern const float g_pt5_534754;   // external const (consumer declares extern const float -> ?g_pt5_534754@@3MB)
const float g_pt5_534754 = 0.5f;   // 0x00534754  (bits 0x3f000000)
float g_7pt5_534758 = 7.5f;   // 0x00534758  (bits 0x40f00000)
float g_4_53475c = 4.0f;   // 0x0053475c  (bits 0x40800000)
float g_3_53477c = 3.0f;   // 0x0053477c  (bits 0x40400000)
float g_3pt14159274_535230 = 3.1415927410125732f;   // 0x00535230  (bits 0x40490fdb)
// cModel radius ceiling. value+address naming is the convention in this file; the PS2 twin of
// cAIQuad::MakeModel stores MAX_RADIUS__6cModel into cModel+0x08 from this same slot, which is
// what attests the ROLE (the spelling of the extern in src/ai/AISystem.cpp is ours).
const float g_10000_535458 = 10000.0f;   // 0x00535458  (bits 0x461c4000)
float g_pt02666667_535470 = 0.02666666731238365f;   // 0x00535470  (bits 0x3cda740e)
float g_pt00392157_53590c = 0.003921568859368563f;   // 0x0053590c  (bits 0x3b808081)
float g_3pt14159274_5372a4 = 3.1415927410125732f;   // 0x005372a4  (bits 0x40490fdb)
float g_127_531934 = 127.0f;   // 0x00531934  (bits 0x42fe0000)  -- declared extern by
                                 // src/control/ControlGeneric.cpp (PollInputDevice axis scale)

// Added 2026-10-21 for the cScrollingMenu band 0x00461410..0x004635c0 (src/builder/BuilderCommon.cpp).
// Every bit pattern below was read out of the retail image at the recorded VA (the same read that
// re-validated 0x0052f2d0 / 0x005326a4 / 0x005326a8 / 0x005326b0 in this file), and the decimal literal
// is the shortest round-trip for those bits. g_three52f440 finally gets the definition its five existing
// externs (Splines, LegoMechRacer, Overlay, WeaponBloodhound, BuilderCommon) never had.
// MAP-name TODO: 0x005326c0 / 0x005326c4 are the LEFT_RIGHT_TIME / UP_DOWN_TIME candidates by LR2.MAP
// tree adjacency only -- adjacency is not an attestation, so the slots keep value+address names.
float g_pt3_5326c0 = 0.30000001192092896f;   // 0x005326c0  (bits 0x3e99999a)
float g_pt4_5326c4 = 0.4000000059604645f;   // 0x005326c4  (bits 0x3ecccccd)
float g_pt24_5326e4 = 0.23999999463558197f;   // 0x005326e4  (bits 0x3e75c28f)
float g_4pt166_5326e0 = 4.1666669845581055f;   // 0x005326e0  (bits 0x40855556)
float g_f55_5326ec = 55.0f;   // 0x005326ec  (bits 0x425c0000)
float g_f69_5326f0 = 69.0f;   // 0x005326f0  (bits 0x428a0000)
float g_1over128_53166c = 0.0078125f;   // 0x0053166c  (bits 0x3c000000)
float g_pt19_5326bc = 0.1899999976158142f;   // 0x005326bc  (bits 0x3e428f5c)
float g_pt002_5326e8 = 0.0020000000949949026f;   // 0x005326e8  (bits 0x3b03126f)
float g_three52f440 = 3.0f;   // 0x0052f440  (bits 0x40400000)
// Added 2026-10-21 for cLegoRacer::ProcessNormalRacerCamera 0x00449750 (src/racer/LegoRacer.cpp).
// Every bit pattern below was read out of the retail image at the recorded VA, and the decimal literal is
// the shortest round-trip for those bits. 0x0052f400 / 0x0053189c are SECOND slots holding the same value
// as g_pt4_532f30 / g_2pt2374146_530730 -- byte identity needs the ADDRESS, not the value.
float g_pt4_52f400 = 0.4000000059604645f;   // 0x0052f400  (bits 0x3ecccccd)
float g_fifty530fa0 = 50.0f;   // 0x00530fa0  (bits 0x42480000)
float g_2pt2374146_53189c = 2.237414598464966f;   // 0x0053189c  (bits 0x400f31cd)
float g_90_531938 = 90.0f;   // 0x00531938  (bits 0x42b40000)
float g_1over130_53193c = 0.007692307699471712f;   // 0x0053193c  (bits 0x3bfc0fc1)
float g_mpt01_531940 = -0.009999999776482582f;   // 0x00531940  (bits 0xbc23d70a)
float g_pt66666_531944 = 0.6666600108146667f;   // 0x00531944  (bits 0x3f2aaa3b)
float g_32_531948 = 32.0f;   // 0x00531948  (bits 0x42000000)
float g_24_53194c = 24.0f;   // 0x0053194c  (bits 0x41c00000)
