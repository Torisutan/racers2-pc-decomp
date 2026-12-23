// Raytracing.cpp -- grid walks along a line. Backend base.

#include "Raytracing.h"
#include "FloatToInt.h"
#include "MathsConstants.h"

static const float MinDirection = 0.001f;   // [inferred] name: a smaller step counts as parallel to the axis

inline float Absolute(float value)
{
    int bits = *(int *)&value & 0x7fffffff;
    return *(float *)&bits;
}

// Exchange two floats through their bits. Name [inferred]; retail has the three xors in 0x004f8470 and in 0x0050ad60.
// One expression: at this size VC6 expands it even where the inline budget is spent, as retail does.
inline void SwapFloats(float &a, float &b)
{
    *(int *)&a ^= *(int *)&b ^= *(int *)&a ^= *(int *)&b;
}

// PC 0x004f8470, PS2 0x002fee30 -- ray (pos, t * dir) against triangle (a, b, c). The plane's distance has to lie between
// those of the ray's two ends, then the start of the ray between two corners for each edge, seen along the ray.
// NOT matched yet (92.0 %): same calls and inline expansions as retail; the factor order in the first cross product and the
// x87 order of some dot products differ. Which dot product text the first three calls use rests on the inline cost only.
int RayTriangleIntersect(const Vector &pos, const Vector &dir, const Vector &a, const Vector &b, const Vector &c,
                         float &t, Vector &normal, Vector &hit)
{
    Vector ab = b;
    ab.x -= a.x;
    ab.y -= a.y;
    ab.z -= a.z;
    Vector bc = c;
    bc.x -= b.x;
    bc.y -= b.y;
    bc.z -= b.z;
    normal.CrossProduct(ab, bc);
    float low = pos.DotProduct(normal);
    float high = dir.DotProduct(normal) * t + low;
    float plane = a.DotProduct(normal);
    if (low > high)
        SwapFloats(low, high);
    if (plane >= low && plane <= high) {
        Vector cross;
        cross.CrossProduct(dir, ab);
        float value = pos.Dot(cross);
        low = a.Dot(cross);
        high = c.Dot(cross);
        if (low > high)
            SwapFloats(low, high);
        if (value >= low && value <= high) {
            cross.CrossProduct(dir, bc);
            value = pos.Dot(cross);
            low = b.Dot(cross);
            high = a.Dot(cross);
            if (low > high)
                SwapFloats(low, high);
            if (value >= low && value <= high) {
                Vector ca = a;
                ca.x -= c.x;
                ca.y -= c.y;
                ca.z -= c.z;
                cross.CrossProduct(dir, ca);
                value = pos.Dot(cross);
                low = c.Dot(cross);
                high = b.Dot(cross);
                if (low > high)
                    SwapFloats(low, high);
                if (value >= low && value <= high) {
                    float distance = plane - pos.Dot(normal);
                    float slope = dir.Dot(normal);
                    if (Absolute(slope) >= 1.0e-5f) {
                        float time = distance / slope;
                        hit = pos;
                        hit.AddScaled(time, dir);
                        t = time / t;
                        return 1;
                    }
                }
            }
        }
    }
    return 0;
}

// PC 0x004f88f0, PS2 0x002ff6c0 -- walk the cells along the line until the callback returns 0.
int Rasterise(float x, float y, float dx, float dy, int cellsX, int cellsY, RasteriseCallback callback)
{
    if (Clip(x, y, dx, dy, (float)cellsX, (float)cellsY))
    {
        float centreX = FloatToInt(x - 0.5f) + 0.5f;
        float centreY = FloatToInt(y - 0.5f) + 0.5f;

        while (1)
        {
            int cellX = FloatToInt(centreX - 0.5f);
            int cellY = FloatToInt(centreY - 0.5f);
            if (!callback(cellX, cellY))
                break;

            float timeX = 1000.0f;
            float timeY = 1000.0f;
            float stepX = 0.0f;
            float stepY = 0.0f;

            if (dx < -MinDirection)
            {
                stepX = -0.5f;
                timeX = (centreX + stepX - x) / dx;
            }
            else if (dx > MinDirection)
            {
                stepX = 0.5f;
                timeX = (centreX + stepX - x) / dx;
            }

            if (dy < -MinDirection)
            {
                stepY = -0.5f;
                timeY = (centreY + stepY - y) / dy;
            }
            else if (dy > MinDirection)
            {
                stepY = 0.5f;
                timeY = (centreY + stepY - y) / dy;
            }

            if (timeY < timeX)
            {
                if (timeY > 1.0f)
                    break;
                centreY += 2.0f * stepY;
            }
            else
            {
                if (timeX > 1.0f)
                    break;
                centreX += 2.0f * stepX;
            }
        }
    }
    return 1;
}

// PC 0x004f8ab0, PS2 0x002ff4e0 -- cut the line to the grid; 0 when it misses.
int Clip(float &x, float &y, float &dx, float &dy, float sizeX, float sizeY)
{
    if (Absolute(dx) <= 0.0001f && Absolute(dy) <= 0.0001f)
    {
        if (x >= 0.0f && x <= sizeX && y >= 0.0f && y <= sizeY)
            return 1;
    }
    else
    {
        float startX, endX, startY, endY;
        if (ClipAxis(x, dx, sizeX, startX, endX) && ClipAxis(y, dy, sizeY, startY, endY) && startX <= endY &&
            endX >= startY)
        {
            float start = startX > startY ? startX : startY;
            float end = endX < endY ? endX : endY;
            x += dx * start;
            y += dy * start;
            dx *= end - start;
            dy *= end - start;
            return 1;
        }
    }
    return 0;
}

// PC 0x004f8c40, PS2 0x002ff370 -- the part of one axis, as fractions of the direction, inside the grid.
int ClipAxis(float position, float direction, float size, float &start, float &end)
{
    float limit = size - 0.5f;

    if (direction > MinDirection)
    {
        if (position > size)
            return 0;
        start = position >= 0.5f ? 0.0f : (0.5f - position) / direction;
        end = (limit - position) / direction;
        if (end > 1.0f)
            end = 1.0f;
    }
    else if (direction < -MinDirection)
    {
        if (position < 0.0f)
            return 0;
        end = (0.5f - position) / direction;
        if (end > 1.0f)
            end = 1.0f;
        start = position <= limit ? 0.0f : (limit - position) / direction;
    }
    else
    {
        if (position < 0.0f || position > size)
            return 0;
        start = 0.0f;
        end = 1.0f;
    }
    return 1;
}


// PC 0x004f8da0, PS2 0x002ffab0 -- convert a world-space line to cell units and walk it.
int Rasterise(float x, float y, float dx, float dy, float originX, float originY, float sizeX, float sizeY,
              int cellsX, int cellsY, RasteriseCallback callback)
{
    float scaleX = cellsX / sizeX;
    float scaleY = cellsY / sizeY;
    return Rasterise((x - originX) * scaleX, (y - originY) * scaleY, dx * scaleX, dy * scaleY, cellsX, cellsY,
                     callback);
}
