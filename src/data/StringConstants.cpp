// StringConstants.cpp -- definitions for the OG's .rdata string constants.
//
// Same defect as the FP pool constants in PoolConstants.cpp: declared across many TUs as
// `extern char NAME[];` and defined nowhere, so each was an unresolved external. Each string below was READ
// OUT OF docs/reference/LR2/'LEGO Racers 2.exe' at the address its declaration records, using
// tools/read_data_consts.py's section mapping -- not inferred from the name.
//
// Self-check: several declarations already documented their own text ("PIN", "HOLE", "SEAT_POS"), and the
// bytes agree; the five world names read out as sandy/arctic/dino/mars/carcraze, which matches the game.
//
// Behaviour, not layout -- our .rdata will not match the OG's, which byte-matching never depended on.

#include "StringConstants.h"

char gJibberFmt[] = "%s%d";   // 0x541b50
char gRegenCollisionFmt[] = "Regenerate Collision for Model %s.";   // 0x00549bdc
char gVoiceFmtHi[] = "Game Data\\Sounds\\Voices\\%s%d.vag";   // 0x543694
char gVoiceFmtLo[] = "Game Data\\Sounds\\Voices\\%s0%d.vag";   // 0x5436b8
// The Arctic bonus game HUD indicator pair (cArcticBonusGame::LoadTextures,
// src/bonusgame/ArcticBonusGame.cpp). BYTES READ OUT OF docs/reference/LR2/'LEGO Racers 2.exe' at the
// recorded addresses: 0x005492c8 holds "Game Data\HUD\Bonus Games\PC\balloon_grey.tga" (45 chars +
// NUL + 2 pad = 48 bytes) and 0x005492f8 holds "Game Data\HUD\Bonus Games\PC\balloon.tga" (40 chars +
// NUL + 3 pad) -- exactly the 0x30 gap, i.e. adjacent entries of one pool region, and the only two
// occurrences of "balloon" in the whole image. LR2.MAP carries no symbol for this range (anonymous
// pooled literals), so these names are repo-local and derived from the image text like the rest here.
char g_balloon5492f8[] = "Game Data\\HUD\\Bonus Games\\PC\\balloon.tga";   // 0x005492f8
char g_balloonGrey5492c8[] = "Game Data\\HUD\\Bonus Games\\PC\\balloon_grey.tga";   // 0x005492c8

char g_strHOLE[] = "HOLE";   // 0x0053e36c
char g_strPIN[] = "PIN";   // 0x0053e37c
char g_strPINK[] = "PINK";   // 0x0053e374
char g_strSEAT_POS[] = "SEAT_POS";   // 0x0053e380
char g_strUND[] = "UND";   // 0x0053e368
char s_Battle[] = "Battle";   // 0x0053e830
char s_Bonus[] = "Bonus";   // 0x0053e828
char s_ModData_hmd[] = "ModData.hmd";   // 0x0054a9e0
char s_PreOffsetTerrainHeightData[] = "Pre Offset Terrain Height Data";   // 0x0054b920
char s_Static[] = "Static";   // 0x0053e844
char s_TrackFmt[] = "Track %d";   // 0x0053e838
char s_levelname[] = "/levelname";   // 0x0053e78c
char s_world0[] = "sandy";   // 0x0053e760
char s_world1[] = "arctic";   // 0x0053e784
char s_world2[] = "dino";   // 0x0053e77c
char s_world3[] = "mars";   // 0x0053e774
char s_world4[] = "carcraze";   // 0x0053e768
char s_worldFmt[] = "Game Data\\Saved Worlds\\%s.wrl";   // 0x0053e740

// Effect and bonus-game texture paths handed to cRenderer::LoadTexture / cRenderObject::SetShadowable.
// Same defect as the balloon pair above: the text sat inline in the caller, so MSVC minted a TU-private
// .rdata copy and the pushed operand could never be the shared pool VA. BYTES READ OUT OF
// docs/reference/LR2/'LEGO Racers 2.exe' at the address in each trailing comment
// (tools/read_data_consts.py); every text below occurs EXACTLY ONCE in the whole image, at that address,
// and the text the caller passed before occurs ZERO times, so the OG never opened what we opened.
// Measured OG call sites, every one a `push imm32`: 0x004955a6 barrel / 0x0047a9f1 star /
// 0x00470783 smoke001 / 0x0047713c + 0x0047711a + 0x004770f8 the three flares / 0x0043e180 mini_shadow /
// 0x004ce517 + 0x004d02f9 + 0x00470121 smoke1 (ONE pool entry, three callers) / 0x004ce535 droplet.
// LR2.MAP carries no symbol for a pooled literal, so these names are repo-local, derived from the text.
char g_barrel549250[] = "Game Data\\HUD\\Bonus Games\\PC\\barrel.tga";   // 0x00549250
char g_star547a74[] = "game data\\common\\effects\\common\\textures\\star.tga";   // 0x00547a74
char g_smoke1_5473a8[] = "game data\\common\\effects\\common\\textures\\smoke1.tga";   // 0x005473a8
char g_smoke001_5473dc[] = "game data\\common\\textures\\Smoke\\smoke001.tga";   // 0x005473dc
char g_bhFlare547734[] = "game data\\common\\textures\\bh_flare.tga";   // 0x00547734
char g_lightFlare54775c[] = "Game Data\\Common\\Effects\\Common\\Textures\\flares\\light_flare.tga";   // 0x0054775c
char g_floatyFlare54779c[] = "Game Data\\Common\\Effects\\Common\\Textures\\flares\\floaty_flare.tga";   // 0x0054779c
char g_waterDroplet54aaa8[] = "game data\\common\\effects\\common\\textures\\waterfall_effects\\water_droplet.tga";   // 0x0054aaa8
char g_miniShadow542348[] = "game data\\common\\effects\\shadow\\mini_shadow.tga";   // 0x00542348

// DirectInput API-name strings passed to CheckHR as its third argument (src/dinput). Each was a
// RAW VA -- an address unmapped in the standalone build, so the error path read bad memory. All 7
// are raw-backed, so the text below is the image's own; the NAMES are derived from that text.
char s_diEnumDevices[] = "IDirectInput_EnumDevices";   // 0x00549e84
char s_diEnumObjects[] = "IDirectInputDevice8_EnumObjects";   // 0x00549ea0
char s_diSetDeviceObject[] = "SetDeviceObject";   // 0x00549ec0
char s_diSetDataFormat[] = "IDirectInputDevice8_SetDataFormat";   // 0x00549ed0
char s_diSetCoopLevel[] = "IDirectInputDevice8_SetCooperativeLevel";   // 0x00549ef4
char s_diCreateDevice[] = "CreateDevice";   // 0x00549f1c
char s_diGetCapabilities[] = "IDirectInputDevice8_GetCapabilities";   // 0x00549f2c


// Assert / fatal / log format and message texts. Same defect class as the texture paths above, but here
// the TEXT itself was usually wrong too, which is a real runtime divergence that BOTH byte gates are
// blind to: the operand is a relocation, so only its LENGTH is verified. Each text below is the image's
// own bytes READ OUT OF docs/reference/LR2/'LEGO Racers 2.exe' at the trailing address, and each occurs
// EXACTLY ONCE in the whole image at that address (whole-image NUL-terminated count), while the text the
// caller passed before occurs ZERO times. Repo-local names: LR2.MAP carries no symbol for a pooled literal.
//
// MSVC 6.0 escape rule (coordinator-proven with an isolated cl.exe probe): an UNRECOGNIZED escape
// silently DROPS the backslash (warning C4129), so every backslash that has to survive to runtime is
// DOUBLED here. See src/effects/DustPuffs.cpp, whose old literal emitted "C:DevLego Racers 2Game Code..."
// (0 occurrences image-wide) against the image's "C:\Dev\Lego Racers 2\Game Code\..." (1, at 0x00547434).
//
// Measured OG call sites (all `push imm32` of the address below unless noted):
//   0x00470767 fmt / 0x00470760 file / 0x0047075b msg  cEffectDustPuffs::Initialise 0x00470740
//   0x00477ed0                                        FUN_00477e70 (cEffectGeyser particle starvation)
//   0x00445463 + 0x004454c8                            ONE entry, TWO callers: DetachBrick 0x00445450
//                                                      and AttachBrick 0x004454b0
//   0x004a40b2 + 0x004a4132                            ONE entry, TWO callers: FUN_004a406b/0x004a40d0
//   0x00494c07                                        cNetworkControl::GetMyDataFromGameManager 0x00494b20
//   0x004a3441                                        cObjectList::EnsureHeirarchyOrder 0x004a33d0
//   0x005078d2                                        scTestList::scTestList 0x005078c0
//   0x004c9032                                        FUN_004c8fe0 (cTerrain2 shutdown)
//   0x004955c4                                        cAdventurersBonusGame::LoadTextures 0x00495590
char g_fatalFmt54740c[] = "Line : %d\nFile : \"%s\"\nERROR : \"%s\"\n\n";   // 0x0054740c
char g_dustPuffsPath547434[] = "C:\\Dev\\Lego Racers 2\\Game Code\\Effects\\Dust Puffs.cpp";   // 0x00547434
char g_alreadyInitialised54746c[] = "Object Already Initialised";   // 0x0054746c
char g_geyserParticals54788c[] = "Not enough Particals to generate the Geyser effect\r\n";   // 0x0054788c
char g_badBrickIndex542ad0[] = "Bad Brick Index.";   // 0x00542ad0
char g_oomMallocFmt549af8[] = "Out of memory mallocing:%d bytes";   // 0x00549af8
char g_lapsCountFmt5491d0[] = "Server thinks there are %d laps";   // 0x005491d0
char g_parentMissing549a04[] = "failed to find the parent object in the list!";   // 0x00549a04
char g_newScList32_54c0f0[] = "New scList32.";   // 0x0054c0f0
char g_terrNoCollShell54a858[] = "Terrain should have a collision shell.";   // 0x0054a858
char g_barrel0_549224[] = "Game Data\\HUD\\Bonus Games\\PC\\barrel0.tga";   // 0x00549224
char g_backslash53f9d0[] = "\\";   // 0x0053f9d0
