// scPhysics.cpp, PC 0x004f50e0 and PAL 0x002292e0.
#include "CollisionSystem.h"
#include "MathsConstants.h"

scPhysics::scPhysics()
{
    pos.x = 0.0f;
    pos.y = 0.0f;
    pos.z = 0.0f;
    for (unsigned row = 0, start = 0; start < 9; ++row, start += 3) {
        for (unsigned column = 0; column < 3; ++column)
            if (row == column)
                mat.m[start + column] = 1.0f;
            else
                mat.m[start + column] = 0.0f;
    }
}
