#ifndef LR2_BRICKBUILDER_H
#define LR2_BRICKBUILDER_H

#include "RaceData.h"   // sCarCreationData (the +0x1a8 creation wrapper)
#include "Object.h"   // cObject spine -- the real base teardown (cObject::ShutDownObject 0x004a2fe0)

// Brick Builder.cpp — cBrickManager (the car-builder brick placement + collision grid).
// PS2 oracle: Brick Builder.cpp (LR2.MAP). Anchored via the GetMemory tag
// "Voxel array for brick builder collision" @0x0053e1a4 (ref 0x004020a2 in InitialiseGrid).
// PC cluster ~0x00401f80-0x004022xx.
//
// Layout (partial, from PC disasm): currentBrickIndex @+0x100 (-1 = none), currentBrick @+0x104
// (cBrick*; uniqueID @+0xcc); grid dims (bytes) @+0x544/0x545/0x546; gridSize @+0x548;
// voxel grid @+0x54c.

struct cBrick;   // opaque
#include "UniqueBlocks.h"   // sBCDGridVector (4-byte voxel coord) -- now needs to be COMPLETE, since
                           // cBrickManager carries an ARRAY of them at +0x70. Owner keeps the definition.

#include "MemorySystem.h"   // cMemorySystem::GetMemorySys / FreeMemory (ShutDownObject frees the brick-list buffer @+0x6c)

// ShutDownObject callees (declared-only, reloc-masked). The brickArray[36] slots are shut down (vtable slot 7)
// and scalar-deleted (vtable slot 0) via a placeholder-virtual view; the owned bricks are destroyed by the
// static cLegoBrickUtils::DestroyALegoBrick (__cdecl, brick on the stack); the base is cObject::ShutDownObject.
struct cBrickSub {
    virtual void ScalarDtor(char flags);   // slot 0 (+0x00)
    virtual void v1() {} virtual void v2() {} virtual void v3() {}
    // slot 4 (+0x10) -- vcalled by InitialiseObject on each freshly constructed brick object.
    virtual void InitialiseObject();
    virtual void v5() {} virtual void v6() {}
    virtual void ShutDownObject();         // slot 7 (+0x1c)
};
extern "C" void DestroyALegoBrick(void *brick);   // 0x004042a0 cLegoBrickUtils::DestroyALegoBrick(cLegoBrickObject*) [DONE base]

// A cLegoBrickObject receiver view (the bricks the manager owns). Only the methods reached from this TU are
// declared (masked-reloc thiscalls). Brick state-flags word lives @brick+0x8.
struct Vector;   // Maths.h — MoveThisBrick's delta (full def included in the .cpp)
#include "LegoBricks.h"   // cLegoBrickObject -- the REAL class this TU's brick pointers point at
                         // (the former per-TU `cLegoBrickObject` was a second name for it).

// The EMBEDDED sub-object at cLegoBrickObject+0x58 whose vtable slot 5 (+0x14) returns the brick's
// world position. The OG reads the vtable straight from [brick+0x58], so it is a value member, not a
// pointer (PS2 calls the same thing at slot +0x1c -- the documented PS2 slot = PC + 8).
struct cBrickPosSource {
    virtual void v0() {} virtual void v1() {} virtual void v2() {} virtual void v3() {} virtual void v4() {}
    virtual Vector *GetPos();          // slot 5 = +0x14
};

// cBrickManager::sBrickBounds -- the integer AABB GetBrickBounds fills in. NESTED inside cBrickManager,
// which is not a guess: the twin's mangling is
// GetBrickBounds__13cBrickManagerFiiRC14sBCDGridVectorRQ213cBrickManager12sBrickBounds, and `Q2` is the
// GNU-v2 nesting qualifier. Only the X and Z members are read by FlagCoveredBricks (hence
// "BricksCoincideInXZ"); the Y pair is named by position and is [inferred].
struct cBrickManager : cObject {
    virtual ~cBrickManager();
    struct sBrickBounds {
        int minX;   // +0x00
        int minY;   // +0x04  [inferred -- unread by the callers seen so far]
        int minZ;   // +0x08
        int maxX;   // +0x0c
        int maxY;   // +0x10  [inferred]
        int maxZ;   // +0x14
    };

    // +0x58/+0x5c -- world size of ONE grid step. MoveSelectedBrick (0x00401e00) scales dx and dz by +0x58
    // and dy by +0x5c before MoveThisBrick, so X and Z share a step and Y has its own. Names [inferred].
    float          gridStepXZ;         // +0x58
    float          gridStepY;          // +0x5c
    int            field_60;           // +0x60  (unread by the bodies seen so far)
    // +0x64 -- the brick-LIST count that drives the brickList walk. NAMED 2026-08-01 from
    // FlagCoveredBricks, whose loop bound is `*(int *)(this + 100)`. DISTINCT from numActiveBricks at
    // +0x68 below; split out of the existing padding so nothing moves.
    int            brickListCount;     // +0x64
    int            numActiveBricks;    // +0x68  (# active bricks -> copied into escapeCount)
    cLegoBrickObject **brickList;     // +0x6c  (array of brick ptrs, indexed by currentBrickIndex)
    // +0x70 -- one grid coordinate per brick slot, walked in lockstep with brickList (the loop advances
    // this by 4 and brickList by one pointer per iteration). 36 entries, matching brickArray[36] below.
    sBCDGridVector brickGrid[(0x100 - 0x70) / 4];   // +0x70
    int            currentBrickIndex;  // +0x100
    // +0x104 -- the selected brick. Typed as the REAL brick class (every body reads cLegoBrickObject fields
    // through it: +0xb4 flags, +0xcc unique id, +0xd0 rotation; was the opaque `cBrick *` + casts).
    cLegoBrickObject *currentBrick;    // +0x104
    cLegoBrickObject *brickArray[36]; // +0x108  (the 9x4 grid of active brick ptrs)
    int            fadingBrickIdx;     // +0x198  (index of the brick currently doing the fade effect; -1 = none)
    cLegoBrickObject *field_19c;       // +0x19c  the settled brick (SelectNextBrick stores the selection when its block type is 0); PositionCurrentBrickInBestPos skips the re-fade for it
    // +0x1a0 -- the cLegoUniqueBlocks database this manager builds against. NAMED 2026-08-01 from
    // ChangeBrickToNewUniqueBlock, which reads its block count at +0x27a0c and indexes its per-block
    // records (stride 0x13c) through it. Split out of the existing padding, so nothing moves.
    cLegoUniqueBlocks *uniqueBlocks;   // +0x1a0
    int            field_1a4;          // +0x1a4
    // +0x1a8 -- the creation wrapper StoreOutCarCreationData packs the build into (0x2f4 bytes, ends at +0x49c).
    // cCarBuilderManager::StoreBuildToSavedSlot copies it whole into gpGameData->m_savedCars. Name [inferred].
    sCarCreationData m_creation;       // +0x1a8
    int            escapeReady;        // +0x49c (set to 1 once the escape list is built)
    int            escapeCount;        // +0x4a0
    cLegoBrickObject *escapeList[(0x544 - 0x4a4) / 4];   // +0x4a4  (the built escape list; filled from currentBrick)
    unsigned char  dimX;               // +0x544
    unsigned char  dimY;               // +0x545
    unsigned char  dimZ;               // +0x546
    unsigned char  _pad2;              // +0x547
    unsigned int   gridSize;           // +0x548
    unsigned char *grid;               // +0x54c

    // 0x00402680 (PS2 GetBrickBounds__13cBrickManagerFiiRC14sBCDGridVectorRQ2...12sBrickBounds)
    void GetBrickBounds(int a, int b, const sBCDGridVector &g, sBrickBounds &out);
    // 0x00402470 (PS2 BricksCoincideInXZ__13cBrickManagerFiiRC14sBCDGridVectoriiRC14sBCDGridVector)
    int  BricksCoincideInXZ(int a, int b, const sBCDGridVector &g,
                            int c, int d, const sBCDGridVector &h);
    // NOTE: FlagCoveredBricks itself is ALREADY declared further down as [declared-only]; it is now DEFINED
    // in src/brick/BrickBuilder.cpp. Do not add a second declaration here.
    virtual void ShutDownObject();           // ShutDownObject, 0x00401420 (slot 7) base + grid + shut down/delete 36 bricks + destroy + free
    virtual int GetObjectSize();              // 0x00467da0
    int  GetCurrentBrickUniqueID();    // 0x00402050
    virtual void InitialiseObject();           // InitialiseObject, 0x004011b0 (vtable slot 4; PS2 0x2bdad0)
    void InitialiseGrid();             // 0x00402070
    void ClearGrid();                  // 0x004020c0
    void ShutDownGrid();               // 0x004020f0
    void CreateEscapeList();           // 0x004033c0 (PS2 0x002c0d90)
    int  DeactivateCurrentBrick();             // 0x00401bd0 (PS2 0x002beae0)
    void CycleThruActiveBricks(int dir);       // 0x00401cb0 (declared-only here)
    void RemoveCurrentBrick();                 // 0x004021d0 (PS2 0x2bf390) — remove the selected brick from the grid
    void RemoveBrickFromGrid(int id, int rot, const sBCDGridVector& gv);        // 0x00402a10 [declared-only]
    void FlagCoveredBricks(int id, int rot, const sBCDGridVector& gv, int flag);// 0x00402350 [declared-only]
    int  CheckBrickCollision(int col, int flags, const sBCDGridVector& pos);  // 0x00402b70 [declared-only]
    unsigned FindBestGridPos(int col, int flags, sBCDGridVector& pos, int store); // 0x00402d70 (PS2 0x2c04e0)
    int  PlaceCurrentBrick();                                                   // 0x00402110 (PS2 0x2bf230)
    // 0x00402770 -- inverse of the above: convert a world position into the collision-grid
    // coordinate. Declared-only; its callers are 0x00401db0 (ApplyBrickPosition) and 0x00402220
    // (PositionCurrentBrickInBestPos). Named from LR2.MAP / PS2 GetGridPosFromWorldPos.
    void GetGridPosFromWorldPos(const Vector &pos, sBCDGridVector &out);   // 0x00402770 [declared-only]
    void GetWorldPosFromGridPos(Vector &out, const sBCDGridVector &gv);         // 0x00402820 [declared-only]
    void PositionCurrentBrickInBestPos(const Vector &pos, int snap);            // 0x00402220 [declared-only]
    void AddBrickToGrid(int col, int flags, const sBCDGridVector &gv);          // 0x004028b0 [declared-only]
    void ClearBrickManager();                        // 0x00401ee0 (PS2 0x2beef0)
    void DeselectCurrentBrick();                     // 0x00401b80 (PS2 0x2bea90)
    // 0x00403060 (PS2 StoreOutCarCreationData__13cBrickManagerFi) -- pack the active bricks into the
    // creation wrapper at +0x1a8; when `save` is non-zero also write it to
    // "Game Data\\Car Builder\\saved.ccd" (0x0053e1cc) as 0x2f4 bytes. That write SIZES the record:
    // sBrickCreationWrapper is 0x2f4 bytes, cross-confirmed by the PS2 bank stride of 0xbd ints.
    void StoreOutCarCreationData(int save);
    // 0x004031e0 -- fill the creation wrapper's bounding box from the records it already holds.
    // Declared-only; StoreOutCarCreationData is its only known caller and passes &wrapper (this+0x1a8).
    void CalcCarBounds(void *wrapper);
    // Seat position of the currently-selected chassis, optionally offset by the record's own
    // seat delta. PS2 GetCurrentChassisSeatPos__13cBrickManagerFR6Vectori.
    int  GetCurrentChassisSeatPos(Vector &out, int addOffset);   // 0x00401f80
    // 0x00401490 (PS2 Update__13cBrickManagerFfR16sEdgeControlData) -- vtable slot 6.
    void Update(float dt, struct sEdgeControlData &edge);
    // 0x00401db0 -- NAME IS OURS: LR2.MAP has no row in this slot (the PS2 inlined it into
    // PositionCurrentBrickInBestPos) and no address-less symbol names it either. Non-virtual, and
    // cBrickManager has no base, so nothing can be hidden.
    void ApplyBrickPosition(void *pos, int alsoMove);  // 0x00401db0 [name OURS]
    void MoveSelectedBrick(int dx, int dy, int dz);  // 0x00401e00 (PS2 0x2beda0)
    void RotateSelectedBrick(int delta);             // 0x00401e90 (PS2 0x2bee90)
    // RETURN TYPE CORRECTED 2026-08-01 from void to int: the OG sets eax on every path (0 on the
    // three early rejects, 1 on success). Its one caller discards the result, which is why the
    // declared-only version could get away with void -- but the definition cannot.
    int  ChangeBrickToNewUniqueBlock(int id, int rotation);  // 0x004016c0 (PS2 0x2be300)
};

#endif // LR2_BRICKBUILDER_H
