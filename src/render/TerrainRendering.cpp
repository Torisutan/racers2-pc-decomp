// Terrain drawing of the PC renderer (file name [inferred]). Its .obj is 0x004ea530..0x004ec3c1: opened by its start-up
// code after AVIVideoFile.cpp, closed by the start-up code of DInputMouse.cpp at 0x004ec3d0. In between lie the terrain
// functions of the renderer; 0x004ea690 RenderTerrain, 0x004eb530 and 0x004eb9d0 GetTerrainGeometry are not written yet.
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
