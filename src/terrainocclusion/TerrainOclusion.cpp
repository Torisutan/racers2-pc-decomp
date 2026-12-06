// TerrainOclusion.cpp — cOcclusionDeterminer teardown. PS2 twin Terrain Oclusion.cpp / cOcclusionDeterminer.
// Backend base.
//
// RENAMED FROM TerrainOcclusion.cpp AT t1251 — ONE `c`, BECAUSE THE ORACLE SPELLS IT THAT WAY.
// `Terrain Oclusion.cpp` occurs 133 times in docs/reference/LR2.MAP and `Terrain Occlusion` occurs
// ZERO times: the misspelling is the compiland's actual name, so the file takes it. All 23 rows here
// attest it, unanimously. Nothing moved between TUs; the one golden (0x004d34d0) keeps its path.
//
// ⚠ THIS FILE'S OWN FIRST LINE HAD SAID `Terrain Oclusion.cpp` ALL ALONG while the filename
// disagreed — the third time in three ticks that the right answer was sitting in prose beside a
// field that contradicted it.
//
// ⚠ THE DIRECTORY KEEPS `terrainocclusion` AND THE HEADER KEEPS `TerrainOcclusion.h`, deliberately:
// only the .cpp basename resolves to a compiland, six files include the header, and the goldens are
// addressed under src/terrainocclusion/goldens/. Renaming either would cost real edits to fix nothing.

#include "TerrainOcclusion.h"

extern void operator delete(void *p);   // 0x004a41b0

// cOcclusionDeterminer::~cOcclusionDeterminer()  (OG 0x004d34d0, 0xbc; PS2 __dt__20cOcclusionDeterminerFv) --
// tear down + free the render group (+0x1a0), return every live grid buffer (+0x68 array, [count-1..0]) plus the
// two unconditional buffers (+0xb8/+0xac) and two conditional buffers (+0x100/+0xf8) to the memory system, then
// clear the singleton pointer.
cOcclusionDeterminer::~cOcclusionDeterminer()
{
    void *rg = rg1a0;
    if (rg != 0) {
        ((cRenderGroup *)rg)->~cRenderGroup();
        operator delete(rg);
        rg1a0 = 0;
    }
    for (int i = count - 1; i >= 0; i--) {
        cMemorySystem *ms = cMemorySystem::GetMemorySys();
        ms->FreeMemory(grids[i]);
    }
    cMemorySystem *m1 = cMemorySystem::GetMemorySys();
    m1->FreeMemory(bufb8);
    cMemorySystem *m2 = cMemorySystem::GetMemorySys();
    m2->FreeMemory(bufac);
    if (buf100 != 0) {
        cMemorySystem *m3 = cMemorySystem::GetMemorySys();
        m3->FreeMemory(buf100);
    }
    if (buff8 != 0) {
        cMemorySystem *m4 = cMemorySystem::GetMemorySys();
        m4->FreeMemory(buff8);
    }
    pOcclusionDeter = 0;
}

#include "Maths.h"   // Vector / Matrix / Quaternion -- Matrix::operator=(Quaternion),
                     // Vector::operator*=(const Matrix&) 0x004a4e00

// cOcclusionGridInfo (PS2 SetupCornersWithIncrement__18cOcclusionGridInfoFP6Vectorf): one grid cell's
// record. cOcclusionDeterminer::grids[0] is an array of them -- both binaries index it `* 0x20` -- and
// SetupCornersWithIncrement seeds `out` with the cell's eight local-space corners. Fields not yet mapped.
struct cOcclusionGridInfo {
    char m_data[0x20];                                         // record contents, unread by modelled code
    void SetupCornersWithIncrement(Vector *out, float inc);   // 0x004d5da0 [declared-only]
};

// cOcclusionDeterminer::GetWorldGridCoordinates(int, int, Vector*)  (OG 0x004d5c30, 0x96; PS2
// GetWorldGridCoordinates__20cOcclusionDeterminerFiiP6Vector 0x30fa50) -- body-confirmed.
// Seed the caller buffer with one grid cell's eight local corners, then rotate each by the
// determiner's orientation quaternion (+0x34) and translate it by the world offset (+0x10..+0x18).
// NOTE the OG rebuilds the rotation matrix from the quaternion INSIDE the loop, once per corner --
// hoisting it out would be the obvious "improvement" and could never byte-match.
int cOcclusionDeterminer::GetWorldGridCoordinates(int gx, int gz, Vector *out)
{
    grids[0][(gx >> m_levelShift) + ((gz >> m_levelShift) << m_rowShift)]
        .SetupCornersWithIncrement(out, m_cellIncrement);
    int     n = 8;
    Vector *p = out;
    do {
        Matrix m;
        m = m_orientation;
        *p *= m;
        n--;
        p->x = p->x + m_position.x;
        p->y = p->y + m_position.y;
        p->z = p->z + m_position.z;
        p++;
    } while (n != 0);
    return 1;
}

