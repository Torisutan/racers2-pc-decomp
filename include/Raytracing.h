#ifndef LR2_RAYTRACING_H
#define LR2_RAYTRACING_H

// Raytracing.cpp: walks the cells of a 2D grid along a line. The callback gets a cell's (x, y).
typedef int (*RasteriseCallback)(int x, int y);   // [inferred] name

// The line in cell units: start point, direction, then the grid size.
int Rasterise(float x, float y, float dx, float dy, int cellsX, int cellsY, RasteriseCallback callback);   // 0x004f88f0
// The line in world units over a grid that starts at (originX, originY) and measures sizeX by sizeY.
int Rasterise(float x, float y, float dx, float dy, float originX, float originY, float sizeX, float sizeY,
              int cellsX, int cellsY, RasteriseCallback callback);                                       // 0x004f8da0

#endif // LR2_RAYTRACING_H
