// TerrainCollision.cpp — cTerrain2 collision/query methods. PS2 twin: Terrain Collision.cpp (LR2.MAP).
// PC cluster = 0x4c3d70..~0x4c4fff (anchored: FUN_004c3f40 = cTerrain2::GetCornerPoints, reads the
// grid corners via GetHeightMapGrid/GetHeightmapPoint). Order within the class block matches PS2:
// GetCornerPoints (0x310110) -> GetPmin (0x310430) -> GetPmax (0x3104B0).
// Fields shared with cTerrain2 (see TerrainGeneric.cpp): +0x138/13c/140 axis scales,
// +0x15c/160 grid dims, +0x16c min height, +0x170 max height.

#include "Maths.h"   // Vector - spine type (was a local POD copy; the OG Vector has ctors)

#include "Terrain2.h"   // cTerrain2 spine (god-object split; this TU owns GetPmin/GetPmax)
#include "scFileRead.h"  // scTerrain and its embedded scMesh

#include <limits.h>
#include <math.h>
#pragma intrinsic(sqrt)

static int TerrainCollisionHollowedPoints[90]; // 0x0067a51c

// PC 0x004c46e0, PAL 0x00310b00.
int cTerrain2::BuildCollisionVertices(scTerrain &terrain, int minX, int minZ, int maxX, int maxZ,
                                      float minHeight)
{
    static signed char NullMip[4] = {0, 0, 0, 0}; // 0x0067a68c
    float highest = (float)INT_MIN;
    int *hollow = TerrainCollisionHollowedPoints;
    terrain.m_mesh.m_numVertices = (maxZ - minZ + 1) * (maxX - minX + 1);
    scVertex *vertex = terrain.m_mesh.m_vertices;
    float scaleX = m_scale.x;
    float scaleY = m_scale.y;
    float scaleZ = m_scale.z;
    int solidCount = 0;
    sGridInfo *grid = 0;
    sGridInfo *previousGrid = 0;
    sMapGrid *mip = 0;
    sMapGrid *previousMip = 0;
    for (int x = minX; x <= maxX; ++x) {
        float column = (float)x;
        for (int z = minZ; z <= maxZ; ++z) {
            if (grid && (x < grid->originX || x >= grid->originX + m_gridSpanX ||
                         z < grid->originZ || z >= grid->originZ + m_gridSpanZ)) {
                // Both builds use the X span for the last bound of the secondary grid.
                if (previousGrid && x >= previousGrid->originX && x < previousGrid->originX + m_gridSpanX &&
                    z >= previousGrid->originZ && z < previousGrid->originZ + m_gridSpanX) {
                    sGridInfo *savedGrid = previousGrid;
                    previousGrid = grid;
                    grid = savedGrid;
                    sMapGrid *savedMip = previousMip;
                    previousMip = mip;
                    mip = savedMip;
                } else {
                    previousGrid = grid;
                    previousMip = mip;
                    grid = 0;
                }
            }
            if (grid == 0) {
                grid = (sGridInfo *)GetHeightMapGrid(x, z);
                mip = &grid->mip;
                mip->SetMipEdges(NullMip);
            }
            const sHMapPoint &point = ((const sHMapPoint *)mip->points)
                                     [(z - grid->originZ) * mip->width + x - grid->originX];
            *hollow = point.flags & 1;
            if (*hollow == 0)
                ++solidCount;
            Vector &position = vertex->m_a;
            Vector &normal = vertex->m_b;
            position.x = (column - m_centerX) * scaleX;
            position.y = (float)point.height * scaleY;
            position.z = ((float)z - m_centerZ) * scaleZ;
            normal.x = (float)point.normal[0] * (1.0f / 127.0f);
            normal.y = (float)point.normal[1] * (1.0f / 127.0f);
            normal.z = (float)point.normal[2] * (1.0f / 127.0f);
            if (position.y > highest)
                highest = position.y;
            ++vertex;
            ++hollow;
        }
    }
    if (minHeight > highest)
        return 0;
    return solidCount >= 3;
}

// PC 0x004c4970, PAL 0x00310e80.
void cTerrain2::BuildCollisionTriangles(scTerrain &terrain, int width, int depth, float)
{
    int rowStride = depth + 2;
    const int *hollow = TerrainCollisionHollowedPoints + rowStride;
    scTriangle *triangle = terrain.m_mesh.m_triangles;
    scVertex *a = terrain.m_mesh.m_vertices;
    terrain.m_mesh.m_numTriangles = width * depth * 2;
    scVertex *b = a + 1;
    scVertex *c = b + rowStride - 1;
    scVertex *d = c - 1;
    for (; width > 0; --width) {
        for (int z = depth; z > 0; --z) {
            if (*hollow != 0) {
                terrain.m_mesh.m_numTriangles -= 2;
            } else {
                float originX = a->m_a.x;
                float originY = a->m_a.y;
                float originZ = a->m_a.z;
                float dx = d->m_a.x - originX;
                float dy = d->m_a.y - originY;
                float dz = d->m_a.z - originZ;
                float bx = b->m_a.x - originX;
                float by = b->m_a.y - originY;
                float bz = b->m_a.z - originZ;
                float cx = c->m_a.x - originX;
                float cy = c->m_a.y - originY;
                float cz = c->m_a.z - originZ;
                triangle->v0 = a;
                triangle->v1 = b;
                triangle->v2 = c;

                float nx = by * cz - bz * cy;
                float ny = bz * cx - bx * cz;
                float nz = bx * cy - by * cx;
                float inverseLength = 1.0f / (float)sqrt(nz * nz + ny * ny + nx * nx);
                nx *= inverseLength;
                ny *= inverseLength;
                nz *= inverseLength;
                triangle->normal.y = ny;
                triangle->normal.z = nz;
                triangle->planeK = nz * originZ + ny * originY + nx * originX;
                triangle->normal.x = nx;
                ++triangle;
                triangle->v0 = a;
                triangle->v1 = c;
                triangle->v2 = d;

                nx = cy * dz - cz * dy;
                ny = cz * dx - cx * dz;
                nz = cx * dy - cy * dx;
                inverseLength = 1.0f / (float)sqrt(nz * nz + ny * ny + nx * nx);
                nx *= inverseLength;
                ny *= inverseLength;
                nz *= inverseLength;
                triangle->normal.y = ny;
                triangle->normal.z = nz;
                triangle->planeK = nz * originZ + ny * originY + nx * originX;
                triangle->normal.x = nx;
                ++triangle;
            }
            ++a;
            ++b;
            ++c;
            ++d;
            ++hollow;
        }
        ++a;
        ++b;
        ++c;
        ++d;
        ++hollow;
    }
}

// PC 0x004c4bf0, PAL 0x00311070.
void cTerrain2::BuildCollisionMesh(scTerrain &terrain, int minX, int minZ, int maxX, int maxZ,
                                    float minHeight)
{
    terrain.m_mesh.m_numTriangles = 0;
    terrain.m_mesh.m_numVertices = 0;

    int width = maxX - minX;
    int depth = maxZ - minZ;
    if (width * depth > 72) {
        if (width > 9) {
            width = 9;
            minX = (maxX + minX - 9) / 2;
            maxX = minX + 9;
        }
        if (depth > 8) {
            depth = 8;
            minZ = (minZ + maxZ - 8) / 2;
            maxZ = minZ + 8;
        }
    }

    if (!BuildCollisionVertices(terrain, minX, minZ, maxX, maxZ, minHeight)) {
        terrain.m_mesh.m_numVertices = 0;
        terrain.m_mesh.m_numTriangles = 0;
    } else {
        BuildCollisionTriangles(terrain, width, depth, minHeight);
    }
}

// PC 0x004c4cb0, PAL 0x00311170.
void cTerrain2::BuildCollisionTerrain(scTerrain &terrain, const Vector &centre, float radius)
{
    int minX, minZ, maxX, maxZ;
    GetTerrainCoverage(centre, radius, minX, minZ, maxX, maxZ);
    if (maxX > minX && maxZ > minZ) {
        BuildCollisionMesh(terrain, minX, minZ, maxX, maxZ, centre.y - radius);
    } else {
        terrain.m_mesh.m_numVertices = 0;
        terrain.m_mesh.m_numTriangles = 0;
    }
}

// PC's FISTP rounds to nearest, with ties going to the even integer.
static inline int RoundTerrainSample(float value)
{
    if (!(value >= (float)INT_MIN && value < 2147483648.0))
        return INT_MIN;
    int lo = (int)floor(value);
    float fraction = value - lo;
    if (fraction > 0.5f || (fraction == 0.5f && lo % 2 != 0))
        ++lo;
    return lo;
}

int cTerrain2::GetTerrainCoverage(const Vector &pos, float radius, int &minX, int &minZ,
                                   int &maxX, int &maxZ)
{
    float x = pos.x * m_invScale.x + m_centerX;
    float z = pos.z * m_invScale.z + m_centerZ;
    float rx = radius * m_invScale.x;
    float rz = radius * m_invScale.z;
    minX = RoundTerrainSample(x - rx - 0.5f);
    maxX = RoundTerrainSample(rx + x + 0.5f);
    minZ = RoundTerrainSample(z - rz - 0.5f);
    maxZ = RoundTerrainSample(rz + z + 0.5f);
    bool outside = maxX < 1 || maxZ < 1;
    if (minX < 0)
        minX = 0;
    if (minZ < 0)
        minZ = 0;
    if (maxX >= m_dimX)
        maxX = m_dimX - 1;
    if (maxZ >= m_dimZ)
        maxZ = m_dimZ - 1;
    return minX < m_dimX - 1 && minZ < m_dimZ - 1 && !outside;
}

// PC 0x004c4200, PAL 0x00310530.
int cTerrain2::GetSupportPoint(const Vector &pos, Vector &support, Vector &normal)
{
    Vector local = pos;
    const Vector &origin = *m_physics->GetPosition();
    local.x -= origin.x;
    local.y -= origin.y;
    local.z -= origin.z;
    local.TransposedMatMul(*m_physics->GetRotationMat());
    int x, z, maxX, maxZ;
    if (!GetTerrainCoverage(local, 0.0f, x, z, maxX, maxZ)) {
        support = local;
        normal = Vector(0.0f, 1.0f, 0.0f);
        support *= *m_physics->GetRotationMat();
        support += *m_physics->GetPosition();
        normal *= *m_physics->GetRotationMat();
        return 0;
    }

    Vector corner[2][2];
    const sHMapPoint *points[2][2];
    for (int i = 0; i < 2; ++i) {
        for (int j = 0; j < 2; ++j) {
            points[i][j] = (const sHMapPoint *)GetHeightmapPoint(x + i, z + j);
            corner[i][j].x = ((float)(x + i) - m_centerX) * m_scale.x;
            corner[i][j].y = (float)points[i][j]->height * m_scale.y;
            corner[i][j].z = ((float)(z + j) - m_centerZ) * m_scale.z;
        }
    }
    if (!(points[1][1]->flags & 1)) {
        const Vector &base = corner[0][0];
        Vector a = corner[0][1];
        Vector b = corner[1][1];
        if (local.x - base.x <= 0.0001f ||
            (local.z - base.z) / (local.x - base.x) <= (b.z - base.z) / (b.x - base.x)) {
            a = b;
            b = corner[1][0];
        }
        b.x -= a.x;
        b.y -= a.y;
        b.z -= a.z;
        a.x -= base.x;
        a.y -= base.y;
        a.z -= base.z;
        Vector plane(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z,
                     a.x * b.y - a.y * b.x);
        if (fabs(plane.y) < 0.00001f)
            return 0;
        float distance = ((plane.x * base.x + plane.z * base.z + plane.y * base.y)
                        - (plane.x * local.x + plane.z * local.z + plane.y * local.y)) / plane.y;
        support = local;
        support.y += distance;
        plane.Normalise();
        normal = plane;
        support *= *m_physics->GetRotationMat();
        support += *m_physics->GetPosition();
        normal *= *m_physics->GetRotationMat();
        return 1;
    }
    support = local;
    normal = Vector(0.0f, 1.0f, 0.0f);
    support *= *m_physics->GetRotationMat();
    support += *m_physics->GetPosition();
    normal *= *m_physics->GetRotationMat();
    return 0;
}


// [inferred] free helper — OG FUN_004c4f30 (60B, __stdcall). Compare a 0-terminated short key
// against a candidate; on full match write the match length and return 1. No PS2 map symbol
// (inlined on PS2). Used by the surface-property table search (FUN_004c4f70).
// NEAR-MATCH FLOOR 68%/CF-100: whole-fn register-COLORING (OG key->ecx/count->esi/temp->di vs
// ours key->esi/count->edi/temp->cx) — the documented search-loop coloring floor, invariant. No golden.
extern "C" int __stdcall TerrainMatchKey(short *key, short *cand, int *outLen)
{
    int n = 0;
    while (true) {
        short k = *key;
        if (k == 0) { *outLen = n; return 1; }
        short c = *cand;
        ++cand; ++key;
        if (k != c) break;
        ++n;
    }
    return 0;
}

// cTerrain2::GetPmin() const — OG FUN_004c4140 (85B). Min corner of the terrain AABB.
Vector cTerrain2::GetPmin() const
{
    return Vector((float)(-((m_dimX + 1) / 2)) * m_scale.x,
                  (float)m_minHeight * m_scale.y,
                  (float)(-((m_dimZ + 1) / 2)) * m_scale.z);
}

// cTerrain2::GetPmax() const — OG FUN_004c41a0 (81B). Max corner of the terrain AABB.
Vector cTerrain2::GetPmax() const
{
    return Vector((float)((m_dimX + 1) / 2) * m_scale.x,
                  (float)m_maxHeight * m_scale.y,
                  (float)((m_dimZ + 1) / 2) * m_scale.z);
}

#include "Maths.h"   // Vector

// sMapGrid (the +0x90 mip sub-block) now comes from include/Terrain2.h.
extern signed char DAT_0067a688[];   // the shared mip-edge scratch array

// cTerrain2::GetCornerPoints(int, int, Vector*)  (OG 0x004c3f40, 0x1fa; PS2
// GetCornerPoints__9cTerrain2FiiP6Vector 0x310110) -- body-confirmed.
// Fill `out` with the four world-space corners of grid cell (gx, gz). Rejects negative or
// out-of-range cells. The height samples come either from the generic heightmap accessor, or -- when
// the cell lies inside the currently-resident mip grid returned by GetHeightMapGrid and within its
// +0x1c8/+0x1cc extents -- directly out of that grid's sample block at +0x90 (row stride +0x94
// entries of 8 bytes), after re-stitching its mip edges. X and Z come from the cell index scaled by
// the tile size (+0x138 / +0x140) about the origin (+0x164 / +0x168); Y is the raw sample scaled by
// +0x13c. Returns 0 when the far corner carries the hole flag (bit 0 of its byte 5).
int cTerrain2::GetCornerPoints(int gx, int gz, Vector *out)
{
    char *t = (char *)this;
    if (gx < 0)
        return 0;
    if (gz < 0)
        return 0;
    if (*(int *)(t + 0x15c) - 1 <= gx)
        return 0;
    if (*(int *)(t + 0x160) - 1 <= gz)
        return 0;
    int grid = GetHeightMapGrid(gx, gz);
    if (*(int *)(t + 0x1c8) <= (gx - *(short *)(grid + 0xc)) + 1
     || *(int *)(t + 0x1cc) <= (gz - *(short *)(grid + 0xe)) + 1)
        grid = 0;
    float x0 = ((float)gx - *(float *)(t + 0x164)) * *(float *)(t + 0x138);
    float x1 = x0 + *(float *)(t + 0x138);
    float z0 = ((float)gz - *(float *)(t + 0x168)) * *(float *)(t + 0x140);
    float z1 = z0 + *(float *)(t + 0x140);
    unsigned short *h00, *h01, *h10, *h11;
    if (grid == 0) {
        h00 = GetHeightmapPoint(gx, gz);
        h01 = GetHeightmapPoint(gx, gz + 1);
        h10 = GetHeightmapPoint(gx + 1, gz);
        h11 = GetHeightmapPoint(gx + 1, gz + 1);
    } else {
        gx = gx - *(short *)(grid + 0xc);
        gz = gz - *(short *)(grid + 0xe);
        ((sMapGrid *)(grid + 0x90))->SetMipEdges(DAT_0067a688);
        int row0 = *(short *)(grid + 0x94) * gz + gx;
        int base = *(int *)(grid + 0x90);
        int row1 = (gz + 1) * (int)*(short *)(grid + 0x94) + gx;
        h00 = (unsigned short *)(base + row0 * 8);
        h10 = (unsigned short *)(base + 8 + row0 * 8);
        h01 = (unsigned short *)(base + row1 * 8);
        h11 = (unsigned short *)(base + 8 + row1 * 8);
    }
    float *o = (float *)out;
    o[2]  = z0;
    o[0]  = x0;
    o[1]  = (float)*h00 * *(float *)(t + 0x13c);
    o[3]  = x0;
    o[5]  = z1;
    o[4]  = (float)*h01 * *(float *)(t + 0x13c);
    o[6]  = x1;
    o[8]  = z0;
    o[7]  = (float)*h10 * *(float *)(t + 0x13c);
    o[9]  = x1;
    o[11] = z1;
    o[10] = (float)*h11 * *(float *)(t + 0x13c);
    return ~*((unsigned char *)h11 + 5) & 1;
}

// File-scope constant initialiser (OG 0x004c3f30, 0xf bytes) -- fld [0x005365e0] / fadd st(0),st(0) /
// fstp [0x0067a684] / ret. 0x005365e0 was READ from the image and holds 0x40490fdb == 3.14159274f, so
// this precomputes a full turn into 0x0067a684. `fadd st(0),st(0)` is x + x, never x * 2.0f; VC6 cannot
// fold it because pi is an extern const. Tenth instance of the shape (Particles.cpp, Rendering.cpp,
// BaseForceObjects.cpp, LapTimer.cpp, Skeleton.cpp and four file-scope-global forms all byte-matched).
//
// NEITHER GLOBAL IS ORACLE-NAMED -- both names below are our address-anchored placeholders.
//
// TU ATTRIBUTION: this sits ON a TU boundary (the row before is src/fonts/Fonts.cpp), so containment
// settles nothing. Placed here by the AFTER-SIDE rule under its 0x10-proximity guard: the next rowed
// function is 0x004c3f40, exactly 0x10 later -- this 0xf body plus its single 0x90 pad runs straight
// into it -- so this initialiser is the head of TerrainCollision.cpp's text. An inference from
// consistent cases, not an attested fact.
//
// NOTE this TU is a DIFFERENT object file from TerrainGeneric.cpp, which owns its own 2*PI at
// 0x004c8170; one such global per TU, so the two do not conflict.
//
// Written as a NAMED function, not a file-scope global: the global form emits a `$E<n>` thunk whose
// number shifts when the TU gains another global. A named function has a stable mangled label.
extern float g_pi5365e0;
extern float g_twopi67a684;

void InitConst67a684() { g_twopi67a684 = g_pi5365e0 + g_pi5365e0; }
