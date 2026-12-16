// Raytracing.cpp -- grid walks along a line. Backend base.

#include "Raytracing.h"

// PC 0x004f8da0, PS2 0x002ffab0 -- convert a world-space line to cell units and walk it.
int Rasterise(float x, float y, float dx, float dy, float originX, float originY, float sizeX, float sizeY,
              int cellsX, int cellsY, RasteriseCallback callback)
{
    float scaleX = cellsX / sizeX;
    float scaleY = cellsY / sizeY;
    return Rasterise((x - originX) * scaleX, (y - originY) * scaleY, dx * scaleX, dy * scaleY, cellsX, cellsY,
                     callback);
}
