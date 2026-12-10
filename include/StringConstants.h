#ifndef LR2_STRINGCONSTANTS_H
#define LR2_STRINGCONSTANTS_H

// Declarations for the OG .rdata strings defined in src/data/StringConstants.cpp.

extern char gJibberFmt[];   // 0x541b50  '%s%d'
extern char gRegenCollisionFmt[];   // 0x00549bdc  'Regenerate Collision for Model %s.'
extern char gVoiceFmtHi[];   // 0x543694  'Game Data\\Sounds\\Voices\\%s%d.vag'
extern char gVoiceFmtLo[];   // 0x5436b8  'Game Data\\Sounds\\Voices\\%s0%d.vag'
extern char g_balloon5492f8[];   // 0x005492f8  'Game Data\\HUD\\Bonus Games\\PC\\balloon.tga'
extern char g_balloonGrey5492c8[];   // 0x005492c8  'Game Data\\HUD\\Bonus Games\\PC\\balloon_grey.tga'
extern char g_strHOLE[];   // 0x0053e36c  'HOLE'
extern char g_strPIN[];   // 0x0053e37c  'PIN'
extern char g_strPINK[];   // 0x0053e374  'PINK'
extern char g_strSEAT_POS[];   // 0x0053e380  'SEAT_POS'
extern char g_strUND[];   // 0x0053e368  'UND'
extern char s_Battle[];   // 0x0053e830  'Battle'
extern char s_Bonus[];   // 0x0053e828  'Bonus'
extern char s_ModData_hmd[];   // 0x0054a9e0  'ModData.hmd'
extern char s_PreOffsetTerrainHeightData[];   // 0x0054b920  'Pre Offset Terrain Height Data'
extern char s_Empty[];   // 0x0053ea54  'Empty'
extern char s_Static[];   // 0x0053e844  'Static'
extern char s_TrackFmt[];   // 0x0053e838  'Track %d'
extern char s_levelname[];   // 0x0053e78c  '/levelname'
extern char s_world0[];   // 0x0053e760  'sandy'
extern char s_world1[];   // 0x0053e784  'arctic'
extern char s_world2[];   // 0x0053e77c  'dino'
extern char s_world3[];   // 0x0053e774  'mars'
extern char s_world4[];   // 0x0053e768  'carcraze'
extern char s_worldFmt[];   // 0x0053e740  'Game Data\\Saved Worlds\\%s.wrl'


extern char s_diEnumDevices[];   // 0x00549e84  'IDirectInput_EnumDevices'
extern char s_diEnumObjects[];   // 0x00549ea0  'IDirectInputDevice8_EnumObjects'
extern char s_diSetDeviceObject[];   // 0x00549ec0  'SetDeviceObject'
extern char s_diSetDataFormat[];   // 0x00549ed0  'IDirectInputDevice8_SetDataFormat'
extern char s_diSetCoopLevel[];   // 0x00549ef4  'IDirectInputDevice8_SetCooperativeLevel'
extern char s_diCreateDevice[];   // 0x00549f1c  'CreateDevice'
extern char s_diGetCapabilities[];   // 0x00549f2c  'IDirectInputDevice8_GetCapabilities'

// Effect / bonus-game texture paths. Provenance and OG call sites in src/data/StringConstants.cpp:
// each text is the image's own bytes at the address below and occurs exactly once in the whole image.
extern char g_barrel549250[];   // 0x00549250  'Game Data\\HUD\\Bonus Games\\PC\\barrel.tga'
extern char g_star547a74[];   // 0x00547a74  'game data\\common\\effects\\common\\textures\\star.tga'
extern char g_smoke1_5473a8[];   // 0x005473a8  'game data\\common\\effects\\common\\textures\\smoke1.tga'
extern char g_smoke001_5473dc[];   // 0x005473dc  'game data\\common\\textures\\Smoke\\smoke001.tga'
extern char g_bhFlare547734[];   // 0x00547734  'game data\\common\\textures\\bh_flare.tga'
extern char g_lightFlare54775c[];   // 0x0054775c  'Game Data\\Common\\Effects\\Common\\Textures\\flares\\light_flare.tga'
extern char g_floatyFlare54779c[];   // 0x0054779c  'Game Data\\Common\\Effects\\Common\\Textures\\flares\\floaty_flare.tga'
extern char g_waterDroplet54aaa8[];   // 0x0054aaa8  'game data\\common\\effects\\common\\textures\\waterfall_effects\\water_droplet.tga'
extern char g_miniShadow542348[];   // 0x00542348  'game data\\common\\effects\\shadow\\mini_shadow.tga'


// Assert/fatal/log texts. Provenance and OG call sites in src/data/StringConstants.cpp: each text is the
// image's own bytes at the address below and occurs exactly once in the whole image.
extern char g_fatalFmt54740c[];   // 0x0054740c  'Line : %d\nFile : "%s"\nERROR : "%s"\n\n'
extern char g_dustPuffsPath547434[];   // 0x00547434  'C:\\Dev\\Lego Racers 2\\Game Code\\Effects\\Dust Puffs.cpp'
extern char g_alreadyInitialised54746c[];   // 0x0054746c  'Object Already Initialised'
extern char g_geyserParticals54788c[];   // 0x0054788c  'Not enough Particals to generate the Geyser effect\r\n'
extern char g_badBrickIndex542ad0[];   // 0x00542ad0  'Bad Brick Index.'
extern char g_oomMallocFmt549af8[];   // 0x00549af8  'Out of memory mallocing:%d bytes'
extern char g_lapsCountFmt5491d0[];   // 0x005491d0  'Server thinks there are %d laps'
extern char g_parentMissing549a04[];   // 0x00549a04  'failed to find the parent object in the list!'
extern char g_newScList32_54c0f0[];   // 0x0054c0f0  'New scList32.'
extern char g_terrNoCollShell54a858[];   // 0x0054a858  'Terrain should have a collision shell.'
extern char g_barrel0_549224[];   // 0x00549224  'Game Data\\HUD\\Bonus Games\\PC\\barrel0.tga'

extern char g_backslash53f9d0[];   // 0x0053f9d0  one backslash byte + NUL

#endif // LR2_STRINGCONSTANTS_H
