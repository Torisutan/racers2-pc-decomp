// scPhysics.cpp, PC 0x004f50e0 and PAL 0x002292e0.
#include "CollisionSystem.h"
#include "MathsConstants.h"

// [inferred] A diagonal matrix with the same value in all three places, as in MaterialPoint.cpp.
inline void SetDiagonal(Matrix &matrix, float value)
{
    for (unsigned int row = 0; row < 3; row++)
        for (unsigned int column = 0; column < 3; column++)
            if (row == column)
                matrix.m[row * 3 + column] = value;
            else
                matrix.m[row * 3 + column] = 0.0f;
}

scPhysics::scPhysics()
{
    pos.x = 0.0f;
    pos.y = 0.0f;
    pos.z = 0.0f;
    SetDiagonal(mat, 1.0f);
}
