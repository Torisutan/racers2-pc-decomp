#include "ScMesh.h"

// scMesh::Delete() (PC 0x004fb050, PAL 0x00261100)
void scMesh::Delete()
{
    if (m_vertices)
        delete[] m_vertices;
    if (m_triangles)
        delete[] m_triangles;
    Reset();
}

// scMesh::Reset() (PC 0x004fb040, PAL 0x002610e0)
void scMesh::Reset()
{
    m_triangles = 0;
    m_vertices = 0;
    m_numTriangles = 0;
    m_numVertices = 0;
}

// scMesh::Allocate(int, int) (PC 0x004fb080, PAL 0x00261160)
// The mesh builder fills the two counts as it populates these arrays.
void scMesh::Allocate(int nVerts, int nTris)
{
    Delete();
    m_triangles = new scTriangle[nTris];
    m_vertices = new scVertex[nVerts];
}

// scMesh::Intersect(scOBox&, scColl&) (PC 0x004fb380, PAL 0x00261510)
int scMesh::Intersect(scOBox &box, scColl &coll)
{
    if (m_numTriangles == 0)
        return 0;

    pTrianglesArray = m_triangles;
    scTriangle *triangle = m_triangles;
    scTriangle *end = triangle + m_numTriangles;
    int hit = 0;
    for (; triangle != end; ++triangle) {
        if (triangle->Intersect(box, coll))
            hit = 1;
    }
    return hit;
}

// scMesh::RayIntersect(const Vector&, const Vector&, cCollisionInfo&) (PC 0x004fb460, PAL 0x002616a0)
int scMesh::RayIntersect(const Vector &origin, const Vector &direction, cCollisionInfo &info)
{
    if (m_numTriangles == 0)
        return 0;

    pTrianglesArray = m_triangles;
    scTriangle *triangle = m_triangles;
    scTriangle *end = triangle + m_numTriangles;
    int hit = 0;
    for (; triangle != end; ++triangle) {
        if (triangle->RayIntersect(origin, direction, info))
            hit = 1;
    }
    return hit;
}
