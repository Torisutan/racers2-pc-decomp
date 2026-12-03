// SingletonPointers.cpp -- definitions for the OG's null-at-load singleton pointer globals.
//
// Fourth bucket-C slice (after floats, strings, ints). Each of these is a global POINTER that the image
// stores as zero -- either an explicit 0 in .data or a VA past the section's raw data, which the loader
// zero-fills. Either way the OG starts these null and its init code fills them in, so defining them as 0
// reproduces the load-time state exactly rather than guessing.
//
// What was EXCLUDED, and why it matters more than what was kept:
//   * 11 pointer globals are PRE-INITIALISED in the image (their stored value points back into the image).
//     Those are not null-at-load and must not be defined as 0 -- they need a real target.
//   * 26 hold a value that is neither 0 nor an image address; unexplained, so left alone.
//   * 0x006e4e9c is a reserved alias address (two names, one slot).

// forward declarations: only the pointer's storage is defined here, so an incomplete type suffices
struct cCSMCollisionSys;
struct cCamera;
struct cLocalisationStringsManager;
struct cOcclusionDeterminer;
struct cSoundInterface;
struct cTriggerManager;
struct header;
#include "LegoSpecialChars.h"   // cLegoSpecialCharManager (was a local `struct sGDNameSink;` fwd decl)
struct sScreenSize;

cCamera *gCurrentCamera = 0;   // 0x00679ef0   (declared src\camera\Camera.cpp:70)
cLocalisationStringsManager *gStringTable = 0;   // 0x00679b70   (declared include\StringTable.h:13)
// 0x00679e34 is NOT defined here any more: src/collision/ScInterface.cpp already defines that object
// as `ciCollisionSystem *pCollisionSystem`, so defining it a second time as `g_csmCollisionSys` gave the
// standalone build TWO pointers for one OG global (removed 2026-07-30). Both linked, so the unresolved
// count never flagged it. Before adding a definition here, check the address is not already defined
// elsewhere -- `python tools/link_gaps.py --aliases` now reports duplicate definitions.
cLegoSpecialCharManager *g_legoSpecialCharMgr = 0;   // 0x00679b74  (declared include/SpecialChars.h)
sScreenSize *g_screenSize = 0;   // 0x0065307c   (declared include\Camera.h:28)
cSoundInterface *g_soundSystem = 0;   // 0x0065312c   (declared src\sound\SoundEngine.cpp:19)
cTriggerManager *g_triggerManager = 0;   // 0x00572d08   (declared include\ScriptTriggerManager.h:50)
header *gpCurr = 0;   // 0x00578c98   (declared include\MemorySystem.h:30)
header *gpHeaders = 0;   // 0x00578c5c   (declared include\MemorySystem.h:29)
header *gpHighHeaders = 0;   // 0x00578c58   (declared include\MemorySystem.h:28)
cOcclusionDeterminer *pOcclusionDeter = 0;   // 0x0067bafc   (declared include\TerrainOcclusion.h:35)
