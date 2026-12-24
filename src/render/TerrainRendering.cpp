// Terrain drawing of the PC renderer (file name [inferred]). Its .obj is 0x004ea530..0x004ec3c1: opened by its start-up
// code after AVIVideoFile.cpp, closed by the start-up code of DInputMouse.cpp at 0x004ec3d0. In between lie the terrain
// functions of the renderer; 0x004ea690 RenderTerrain is not written yet.
#include "Textures.h"
#include "PS2Renderer.h"
#include "FloatToInt.h"
#include "MathsConstants.h"
#include "Terrain2.h"

// OG 0x004ea550 [name inferred]: sews every drawn grid to its neighbours. A neighbour at a coarser mip level makes the
// grid use the coarse edge on that side.
void SetGridMipEdges(cTerrain2 *terrain)
{
    int cols = terrain->m_gridCols;
    sGridInfo *grid = terrain->m_grids;
    for (int x = 0; x < terrain->m_gridRows; x++) {
        for (int z = 0; z < terrain->m_gridCols; z++, grid++) {
            int level = grid->mipLevel;
            if (level != -1 && level < terrain->m_maxMipLevels - 1) {
                signed char edges[4];
                *(int *)edges = 0;
                if (x > 0) {
                    int neighbour = grid[-cols].mipLevel;
                    if (neighbour != -1 && neighbour > level)
                        edges[0] = 1;
                }
                if (x < terrain->m_gridRows - 1) {
                    int neighbour = grid[cols].mipLevel;
                    if (neighbour != -1 && neighbour > level)
                        edges[2] = 1;
                }
                if (z > 0) {
                    int neighbour = grid[-1].mipLevel;
                    if (neighbour != -1 && neighbour > level)
                        edges[1] = 1;
                }
                if (z < terrain->m_gridCols - 1) {
                    int neighbour = grid[1].mipLevel;
                    if (neighbour != -1 && neighbour > level)
                        edges[3] = 1;
                }
                grid->mip[level].SetMipEdges(edges);
            }
        }
    }
}

// [inferred] What the terrain vertices are made with, set by RenderTerrain.
struct sTerrainFactors { float x, y, z, w; };
static sTerrainFactors s_terrainScale;     // 0x006e4518
static sTerrainFactors s_terrainUvScale;   // 0x006e4528
static sTerrainFactors s_normalScale;      // 0x006e4538
static float s_originX;                    // 0x006e4548
static float s_originZ;                    // 0x006e454c
// 0x0054b0bc. The first layer weight as a grey.
static DWord s_layerGreys[16] = {
    0xff000000, 0xff101010, 0xff202020, 0xff303030, 0xff404040, 0xff505050, 0xff606060, 0xff707070,
    0xff808080, 0xff909090, 0xffa0a0a0, 0xffb0b0b0, 0xffc0c0c0, 0xffd0d0d0, 0xffe0e0e0, 0xfff0f0f0
};

// 0x004eb530 [inferred name, no PS2 twin]. Writes the vertices of one grid at one mip level and joins its triangles to
// the strip drawn so far. Squares with a hole are left out. The vertex sums and the strip without holes are inline assembler.
void cPS2Renderer::AddTerrainGrid(sTerrainVertex *&vertex, sMapGrid *map, int level, int &numIndices, int &numVertices, int kind)
{
    int width = map->width;
    int height = map->height;
    int count = height * width;
    int lastRow = height - 1;
    unsigned short near0 = numVertices;
    unsigned short far0 = near0 + width;
    unsigned short *index = field_c7ee8->indexBase + numIndices;
    const sHMapPoint *point = (const sHMapPoint *)map->points;
    int step = 1 << level;
    int rows = height << level;
    int columns = width << level;
    sTerrainVertex start;
    int x, z;

    if (UsingHardwareTransformation() == 1) {
        for (z = 0; z < rows; z += step) {
            sTerrainVertex *line = &start;
            int row = z;
            // Assembler: two x87 sums interleaved with fxch, a chain no compiled row has; start's address goes through a slot.
            __asm {
                fild  row
                mov   edx, line
                fld   st(0)
                fadd  s_originZ
                fxch  st(1)
                fmul  s_terrainUvScale.y
                fxch  st(1)
                fmul  s_terrainScale.z
                fxch  st(1)
                fstp  dword ptr [edx+20h]
                fstp  dword ptr [edx+8]
            }
            for (x = 0; x < columns; x += step, vertex++, point++) {
                int normalX, normalY, normalZ;
                int column = x;
                sTerrainVertex *target = vertex;
                // Assembler: fild of a 16-bit height from memory (VC6 widens it first), sums interleaved with fxch, stores in pairs.
                __asm {
                    mov   ecx, point
                    fild  word ptr [ecx]
                    movsx eax, byte ptr [ecx+2]
                    fmul  s_terrainScale.y
                    mov   normalX, eax
                    fild  column
                    movsx eax, byte ptr [ecx+3]
                    mov   edx, target
                    mov   normalY, eax
                    fld   st(0)
                    fadd  s_originX
                    fxch  st(1)
                    fmul  s_terrainUvScale.x
                    fxch  st(1)
                    fmul  s_terrainScale.z
                    fxch  st(1)
                    fstp  dword ptr [edx+1ch]
                    movsx eax, byte ptr [ecx+4]
                    fstp  dword ptr [edx]
                    mov   normalZ, eax
                    fstp  dword ptr [edx+4]
                    mov   ax, word ptr [ecx+6]
                    fild  normalX
                    fmul  s_normalScale.x
                    fild  normalY
                    fmul  s_normalScale.y
                    fild  normalZ
                    fmul  s_normalScale.z
                    fxch  st(1)
                    fstp  dword ptr [edx+10h]
                    and   eax, 0fh
                    fstp  dword ptr [edx+14h]
                    mov   eax, dword ptr s_layerGreys[eax*4]
                    fstp  dword ptr [edx+0ch]
                    mov   dword ptr [edx+18h], eax
                }
                vertex->z = start.z;
                vertex->v = start.v;
            }
        }
    } else {
        for (z = 0; z < rows; z += step) {
            sTerrainVertex *line = &start;
            int row = z;
            // Assembler: as in the branch above.
            __asm {
                fild  row
                mov   edx, line
                fld   st(0)
                fadd  s_originZ
                fxch  st(1)
                fmul  s_terrainUvScale.y
                fxch  st(1)
                fmul  s_terrainScale.z
                fxch  st(1)
                fstp  dword ptr [edx+20h]
                fstp  dword ptr [edx+8]
            }
            for (x = 0; x < columns; x += step, vertex++, point++) {
                int normalX, normalY, normalZ;
                int column = x;
                sTerrainVertex *target = vertex;
                // Assembler: as in the branch above, only the colour differs.
                __asm {
                    mov   ecx, point
                    fild  word ptr [ecx]
                    movsx eax, byte ptr [ecx+2]
                    fmul  s_terrainScale.y
                    mov   normalX, eax
                    fild  column
                    movsx eax, byte ptr [ecx+3]
                    mov   edx, target
                    mov   normalY, eax
                    fld   st(0)
                    fadd  s_originX
                    fxch  st(1)
                    fmul  s_terrainUvScale.x
                    fxch  st(1)
                    fmul  s_terrainScale.z
                    fxch  st(1)
                    fstp  dword ptr [edx+1ch]
                    movsx eax, byte ptr [ecx+4]
                    fstp  dword ptr [edx]
                    mov   normalZ, eax
                    fstp  dword ptr [edx+4]
                    mov   ax, word ptr [ecx+6]
                    fild  normalX
                    fmul  s_normalScale.x
                    fild  normalY
                    fmul  s_normalScale.y
                    fild  normalZ
                    fmul  s_normalScale.z
                    fxch  st(1)
                    fstp  dword ptr [edx+10h]
                    shl   eax, 1ch
                    fstp  dword ptr [edx+14h]
                    or    eax, 0ffffffh
                    fstp  dword ptr [edx+0ch]
                    mov   dword ptr [edx+18h], eax
                }
                vertex->z = start.z;
                vertex->v = start.v;
            }
        }
    }

    int joined;
    if (numIndices != 0) {
        *index = index[-1];
        index++;
        *index++ = near0;
        joined = 2;
    } else {
        joined = 0;
    }

    if (kind != 7) {
        unsigned short *stripStart;
        if (joined == 0)
            stripStart = index;
        else
            stripStart = index - 1;
        unsigned short *firstIndex = index;
        const sHMapPoint *corner = (const sHMapPoint *)map->points + width + 1;
        int hole = corner->topFlag;
        for (z = 0; z < lastRow; z++) {
            for (x = 0; x < width - 1; x++) {
                if (hole != corner->topFlag) {
                    hole = corner->topFlag;
                    if (hole == 0) {
                        if (index > stripStart) {
                            *index = index[-1];
                            index++;
                            *index++ = near0;
                            *index++ = near0;
                            *index++ = near0;
                        }
                    } else {
                        *index++ = near0;
                        *index++ = far0;
                    }
                }
                if (hole == 0) {
                    *index++ = near0;
                    *index++ = far0;
                }
                corner++;
                near0++;
                far0++;
            }
            if (hole == 0) {
                *index++ = near0;
                *index++ = far0;
            }
            hole = 1;
            corner++;
            near0++;
            far0++;
        }
        int added = index - firstIndex;
        if (added > 0) {
            *index = index[-1];
            index++;
            *index = index[-1];
            index++;
            joined += added + 2;
        } else {
            joined = 0;
        }
    } else {
        joined += (width * 2 + 1) * lastRow;
        // Assembler: dword stores that overlap in the 16-bit strip, movzx from the slots of near0 and far0 (VC6: mov + and),
        // index loaded again although its register still holds it.
        __asm {
            movzx eax, near0
            movzx ebx, far0
            mov   edi, index
            mov   edx, lastRow
            shr   edx, 1
            mov   ecx, width
        there:
            mov   dword ptr [edi], eax
            mov   dword ptr [edi+2], ebx
            add   edi, 4
            inc   eax
            inc   ebx
            dec   ecx
            jnz   there
            dec   ebx
            mov   ecx, width
            mov   dword ptr [edi], ebx
            add   edi, 2
            mov   eax, ebx
            add   ebx, ecx
        back:
            mov   dword ptr [edi], eax
            mov   dword ptr [edi+2], ebx
            add   edi, 4
            dec   eax
            dec   ebx
            dec   ecx
            jnz   back
            inc   ebx
            mov   ecx, width
            mov   dword ptr [edi], ebx
            add   edi, 2
            mov   eax, ebx
            add   ebx, ecx
            dec   edx
            jnz   there
        }
    }
    numIndices += joined;
    numVertices += count;
}

// 0x004eb9d0 (slot 63; PS2 0x0025f0d0). The part of the terrain below a set of points, as one group of triangles in the
// terrain's own space, and in `result` the terrain vertex nearest to their middle. With fullDetail the finest mip level
// is used for every grid, otherwise the level each grid is drawn at.
// OPEN: 45.3 %; the vertices of one row and the single result vertex are assembler in retail, written in C++ here.
void cPS2Renderer::GetTerrainGeometry(cTerrain2 &terrain, Vector *result, const Vector *corners, int numCorners, cRenderGroup &group, int fullDetail)
{
    int numVertices = 0;
    int halfX = terrain.GetDimX() >> 1;
    int halfZ = terrain.GetDimZ() >> 1;
    float worldZ, offsetX, offsetZ, lift;
    const sHMapPoint *point;
    Vector low(2147483648.0f, 2147483648.0f, 2147483648.0f);
    Vector high(-2147483648.0f, -2147483648.0f, -2147483648.0f);
    Vector scale = terrain.m_scale;
    Vector corner;
    int lowX, lowZ, lastX, lastZ;

    cVertexBuffer *vertices = group.GetVertexBuffer();
    cPrimitiveBuffer *primitives = group.GetPrimitiveBuffer();
    int maxVertices = vertices->GetNumVertices();
    int vertexSize = vertices->GetVertexSize();
    group.SetNumPrimitives(0);
    group.SetNumVertices(0);
    unsigned short *firstIndex = primitives->indexBase;
    unsigned short *index = firstIndex;

    sGridInfo *grid = terrain.GetGridInfo(0, 0);
    float invSizeX = 1.0f / (grid->corners[2].x - grid->corners[0].x);
    float invSizeZ = 1.0f / (grid->corners[4].z - grid->corners[0].z);

    for (int i = 0; i < numCorners; i++) {
        corner = corners[i];
        if (terrain.m_rotated == 1) {
            corner -= *terrain.m_physics->GetPosition();
            corner *= terrain.m_invRotation;
        }
        corner -= terrain.m_origin;
        low.Min(corner);
        high.Max(corner);
    }

    // The grids below the points, and whether either end of the range lies on the terrain.
    int lowInside = 1;
    int lowGridX = FloatToInt(low.x * terrain.m_invGridSizeX - 0.5f);
    int lowGridZ = FloatToInt(low.z * terrain.m_invGridSizeZ - 0.5f);
    if (lowGridX < 0) {
        lowGridX = 0;
        lowInside = 0;
    } else if (lowGridX >= terrain.GetGridRows()) {
        lowGridX = terrain.GetGridRows() - 1;
        lowInside = 0;
    }
    if (lowGridZ < 0) {
        lowGridZ = 0;
        lowInside = 0;
    } else if (lowGridZ >= terrain.GetGridCols()) {
        lowGridZ = terrain.GetGridCols() - 1;
        lowInside = 0;
    }
    int highInside = 1;
    int highGridX = FloatToInt(high.x * terrain.m_invGridSizeX - 0.5f);
    int highGridZ = FloatToInt(high.z * terrain.m_invGridSizeZ - 0.5f);
    if (highGridX < 0) {
        highGridX = 0;
        highInside = 0;
    } else if (highGridX >= terrain.GetGridRows()) {
        highGridX = terrain.GetGridRows() - 1;
        highInside = 0;
    }
    if (highGridZ < 0) {
        highGridZ = 0;
        highInside = 0;
    } else if (highGridZ >= terrain.GetGridCols()) {
        highGridZ = terrain.GetGridCols() - 1;
        highInside = 0;
    }

    if (lowInside | highInside) {
        Vector middle = low;
        middle.x += high.x;
        middle.z += high.z;
        middle.x *= 0.5f;
        middle.z *= 0.5f;
        low.x -= terrain.m_halfSize.x;
        low.z -= terrain.m_halfSize.z;
        high.x -= terrain.m_halfSize.x;
        high.z -= terrain.m_halfSize.z;

        for (int gridZ = lowGridZ; gridZ <= highGridZ; gridZ++) {
            for (int gridX = lowGridX; gridX <= highGridX; gridX++) {
                grid = terrain.GetGridInfo(gridX, gridZ);
                int level;
                if (fullDetail == 1)
                    level = 0;
                else
                    level = grid->mipLevel;
                if (level > -1) {
                    sMapGrid *map = &grid->mip[level];
                    lastX = map->width - 1;
                    lastZ = map->height - 1;
                    lowX = FloatToInt(lastX * (invSizeX * (low.x - grid->corners[0].x)) - 0.5f);
                    lowZ = FloatToInt(lastZ * (invSizeZ * (low.z - grid->corners[0].z)) - 0.5f);
                    int highX = FloatToInt(lastX * (invSizeX * (high.x - grid->corners[0].x)) + 0.5f);
                    int highZ = FloatToInt(lastZ * (invSizeZ * (high.z - grid->corners[0].z)) + 0.5f);
                    lift = 0.01f;
                    offsetX = (float)(grid->originX - halfX);
                    offsetZ = (float)(grid->originZ - halfZ);
                    if (lowX < 0)
                        lowX = 0;
                    if (lowZ < 0)
                        lowZ = 0;
                    if (highX > lastX)
                        highX = lastX;
                    if (highZ > lastZ)
                        highZ = lastZ;

                    int columns = highX - lowX + 1;
                    int numGridVertices = columns * (highZ - lowZ + 1);
                    if (numVertices + numGridVertices <= maxVertices) {
                        Vector *vertex = vertices->GetVector(numVertices);
                        int step = 1 << level;
                        int firstMapX = lowX << level;
                        int lastMapX = highX << level;
                        vertices->SetVertex(numVertices);
                        int z;
                        for (z = lowZ; z <= highZ; z++) {
                            point = (const sHMapPoint *)map->points + z * map->width + lowX;
                            worldZ = ((z << level) + offsetZ) * scale.z;
                            int mapX = firstMapX;
                            do {
                                // Read with its sign, as retail does, although the member is unsigned.
                                vertex->y = (short)point->height * scale.y + lift;
                                vertex->x = (mapX + offsetX) * scale.x;
                                vertex->z = worldZ;
                                mapX += step;
                                vertex = (Vector *)((char *)vertex + vertexSize);
                                point++;
                            } while (mapX <= lastMapX);
                        }

                        if (grid->kind != 7) {
                            for (z = lowZ; z < highZ; z++) {
                                unsigned short near0 = numVertices + (z - lowZ) * columns;
                                unsigned short far0 = near0 + columns;
                                point = (const sHMapPoint *)map->points + (z + 1) * map->width + lowX + 1;
                                for (int x = lowX; x < highX; x++) {
                                    if (!point->topFlag) {
                                        *index++ = near0;
                                        *index++ = far0;
                                        *index++ = near0 + 1;
                                        *index++ = far0;
                                        *index++ = far0 + 1;
                                        *index++ = near0 + 1;
                                    }
                                    near0++;
                                    far0++;
                                    point++;
                                }
                            }
                        } else {
                            for (z = lowZ; z < highZ; z++) {
                                unsigned short near0 = numVertices + (z - lowZ) * columns;
                                unsigned short far0 = near0 + columns;
                                int x;
                                if (z & 1) {
                                    for (x = lowX; x < highX; x++) {
                                        *index++ = near0;
                                        *index++ = far0++;
                                        *index++ = far0;
                                        *index++ = near0++;
                                        *index++ = far0;
                                        *index++ = near0;
                                    }
                                } else {
                                    for (x = lowX; x < highX; x++) {
                                        *index++ = near0++;
                                        *index++ = far0;
                                        *index++ = near0;
                                        *index++ = far0++;
                                        *index++ = far0;
                                        *index++ = near0;
                                    }
                                }
                            }
                        }
                        numVertices += numGridVertices;
                    }
                }
            }
        }
        group.SetNumPrimitives((index - firstIndex) / 3);
        group.SetNumVertices(numVertices);

        int middleGridX = FloatToInt(middle.x * terrain.m_invGridSizeX - 0.5f);
        int middleGridZ = FloatToInt(middle.z * terrain.m_invGridSizeZ - 0.5f);
        if (middleGridX < 0)
            middleGridX = 0;
        else if (middleGridX >= terrain.GetGridRows())
            middleGridX = terrain.GetGridRows() - 1;
        if (middleGridZ < 0)
            middleGridZ = 0;
        else if (middleGridZ >= terrain.GetGridCols())
            middleGridZ = terrain.GetGridCols() - 1;
        grid = terrain.GetGridInfo(middleGridX, middleGridZ);
        middle.x -= terrain.m_halfSize.x;
        middle.z -= terrain.m_halfSize.z;
        sMapGrid *map = &grid->mip[0];
        lastX = map->width - 1;
        lastZ = map->height - 1;
        lowX = FloatToInt(lastX * (invSizeX * (middle.x - grid->corners[0].x)));
        lowZ = FloatToInt(lastZ * (invSizeZ * (middle.z - grid->corners[0].z)));
        offsetX = (float)(grid->originX - halfX);
        offsetZ = (float)(grid->originZ - halfZ);
        if (lowX < 0)
            lowX = 0;
        if (lowZ < 0)
            lowZ = 0;
        if (lowX > lastX)
            lowX = lastX;
        if (lowZ > lastZ)
            lowZ = lastZ;
        point = (const sHMapPoint *)map->points + lowZ * map->width + lowX;
        worldZ = (lowZ + offsetZ) * scale.z;
        result->y = (short)point->height * scale.y + lift;
        result->x = (lowX + offsetX) * scale.x;
        result->z = worldZ;
    }
}

// OG 0x004ec2c0: the black terrain material and the shared list of terrain indices, made (1) or freed (0).
void cPS2Renderer::FUN_004ec2c0(int mode)
{
    if (mode == 1) {
        cMaterialProps props;
        cShadeProps shade;
        shade.f04.r = shade.f04.g = shade.f04.b = shade.f04.a = FloatToInt(0.0f);
        shade.f08 = cRGBA(0xffffffff);
        shade.f10 = 0.0f;
        shade.f14 = 0.0f;
        shade.f0c.r = shade.f0c.g = shade.f0c.b = shade.f0c.a = FloatToInt(0.0f);
        shade.f18 = 0.0f;
        shade.f00 = UsingHardwareTransformation() == 1 ? 4 : 3;
        props.Convert(shade);
        field_c7ed8 = LoadMaterial(&props, 0);
        field_c7edc = 0x2420;
        field_c7ee8 = CreatePrimitiveBuffer(PRIMITIVE_TYPE_1, 19040);
        field_c7ee8->SetDirectAccess(1);
    } else {
        field_c7ee8->SetDirectAccess(0);
        field_c7ee8->Delete();
    }
}
