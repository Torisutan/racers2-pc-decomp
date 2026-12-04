#include "ScMesh.h"

scTriangle *pTrianglesArray;   // 0x006ff018, PAL 0x003a292c (scTriangle.cpp)

// scColl::FindEdgeWithPoint(const scVertex*) const (PC 0x0050bbd0, PAL 0x0022b260)
int scColl::FindEdgeWithPoint(const scVertex *vertex) const
{
    const scCollEdgeSlot *edge = edges;
    for (int remaining = edgeCount; remaining > 0; --remaining, ++edge) {
        if (edge->v0 == vertex || edge->v1 == vertex)
            return edgeCount - remaining;
    }
    return -1;
}

// scColl::FindPoint(const scVertex*) const (PC 0x0050bc00, PAL 0x0022b2b0)
int scColl::FindPoint(const scVertex *vertex) const
{
    scVertex *const *point = points;
    for (int remaining = pointCount; remaining > 0; --remaining, ++point) {
        if (*point == vertex)
            return pointCount - remaining;
    }
    return -1;
}
