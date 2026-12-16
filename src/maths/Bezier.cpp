#include "MathsConstants.h"

// 0x0050d860  Factorial(int)  (Bezier.cpp)
float Factorial(int n)
{
    float product = 1.0f;
    for (int i = 1; i <= n; ++i)
        product *= i;
    return product;
}
