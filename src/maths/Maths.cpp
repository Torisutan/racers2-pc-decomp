// maths.cpp — LEGO Racers 2 math helpers (Vector / Matrix / Quaternion).
// PS2 oracle owner "maths.cpp" (SLES_504.43). Audit BY ADDRESS. PC obj TBD.
//
// Layouts (confirmed from PS2 bodies): Vector = 3 floats; Matrix = 3x3 = 9 floats
// (row-major); Quaternion = 4 floats.

#include <math.h>    // sqrt -- VC6 /O2 emits the `fsqrt` intrinsic, matching the OG's bare fsqrt
#include "Maths.h"   // Vector - spine type (was a local POD copy; the OG Vector has ctors)
#include "MathsConstants.h"
#include "FloatToInt.h"

// PC 0x004a4ce0, PAL 0x002e3980.
void Vector::LinearInterpolation(const Vector &from, const Vector &to, float t)
{
    x = from.x * t;
    y = from.y * t;
    z = from.z * t;
    t = 1.0f - t;
    x += to.x * t;
    y += to.y * t;
    z += to.z * t;
}

// PC 0x004a4e50, PAL 0x002e3b30.
Vector &Vector::TransposedMatMul(const Matrix &rotation)
{
    const float *m = rotation.m;
    float nx = m[6] * z + m[3] * y + m[0] * x;
    float ny = m[7] * z + m[4] * y + m[1] * x;
    float nz = m[8] * z + m[5] * y + m[2] * x;
    z = nz;
    y = ny;
    x = nx;
    return *this;
}

// PC 0x004a4ea0, PAL 0x002e3bb0. Multiply the rows of left by the columns of right.
Matrix &Matrix::GetMatMul(const Matrix &left, const Matrix &right)
{
    for (int row = 0; row < 3; ++row) {
        float x = left.m[row * 3];
        float y = left.m[row * 3 + 1];
        float z = left.m[row * 3 + 2];
        for (int col = 0; col < 3; ++col)
            m[row * 3 + col] = z * right.m[col + 6] + y * right.m[col + 3] + x * right.m[col];
    }
    return *this;
}

// PC 0x004a4f00, PAL 0x002e3c30. Columns of left against columns of right.
Matrix &Matrix::GetMatMulTransposedFirst(const Matrix &left, const Matrix &right)
{
    const float *column = left.m;
    float *out = m;
    unsigned row = 0;
    do {
        float x = column[0];
        float y = column[3];
        float z = column[6];
        const float *other = right.m;
        unsigned col = 0;
        float *dest = out;
        do {
            float sum = x * other[0];
            sum += y * other[3];
            sum += z * other[6];
            *dest++ = sum;
            ++other;
        } while (++col < 3);
        ++column;
        out += 3;
    } while (++row < 3);
    return *this;
}

// PC 0x004a52c0, PAL 0x002e40b0. Left-multiply the rotation transpose by a diagonal matrix.
Matrix &Matrix::TransposedDiagMatMul(const MatDiag &diag, const Matrix &rotation)
{
    float *out = m;
    const float *diagonal = diag.m;
    const float *column = rotation.m;
    int rows = 3;
    do {
        float scale = *diagonal++;
        out[0] = scale * column[0];
        out[1] = scale * column[3];
        out[2] = scale * column[6];
        ++column;
        out += 3;
    } while (--rows);
    return *this;
}

// PC 0x004a5500, PAL 0x002e44f0. Postmultiply by the local rotation.
Quaternion &Quaternion::operator*=(const Quaternion &q)
{
    float oldW = w;
    float oldZ = z;
    float rightX = q.x;
    float rightY = q.y;
    float rightZ = q.z;
    float rightW = q.w;
    w = w * q.w - (x * q.x + y * q.y + z * q.z);
    float crossX = y * q.z - z * q.y;
    float crossY = z * q.x - x * q.z;
    z = x * q.y - y * q.x;
    x = crossX + x * rightW + rightX * oldW;
    y = y * rightW + crossY + rightY * oldW;
    z = z + oldZ * rightW + oldW * rightZ;
    return *this;
}

// PC 0x004a4d30, PAL 0x002e39f0.
Matrix &Matrix::operator=(const Quaternion &q)
{
    float oneMinusXX = 1.0f - q.x * q.x * 2.0f;
    float yy = q.y * q.y * 2.0f;
    float zz = q.z * q.z * 2.0f;
    float w2 = q.w * 2.0f;
    float xy = q.x * q.y * 2.0f;
    float xz = q.x * q.z * 2.0f;
    float yz = q.y * q.z * 2.0f;
    float wx = w2 * q.x;
    float wy = w2 * q.y;
    float wz = w2 * q.z;
    m[0] = 1.0f - yy - zz;
    m[1] = xy - wz;
    m[2] = xz + wy;
    m[3] = xy + wz;
    m[4] = oneMinusXX - zz;
    m[5] = yz - wx;
    m[6] = xz - wy;
    m[7] = yz + wx;
    m[8] = oneMinusXX - yy;
    return *this;
}

// PC 0x004a55f0, PAL 0x002e45d0.
Quaternion &Quaternion::operator=(const Matrix &matrix)
{
    const float *m = matrix.m;
    float trace = m[8] + m[4];
    trace += m[0];
    if (trace >= 0.0f) {
        float s = (float)sqrt(trace + 1.0f);
        w = s * 0.5f;
        s = 0.5f / s;
        x = (m[7] - m[5]) * s;
        y = (m[2] - m[6]) * s;
        z = (m[3] - m[1]) * s;
        return *this;
    }

    int axis = m[0] < m[4];
    if (m[axis * 4] < m[8])
        axis = 2;
    if (axis == 0) {
        float s = (float)sqrt(m[0] - (m[8] + m[4]) + 1.0f);
        x = s * 0.5f;
        s = 0.5f / s;
        y = (m[3] + m[1]) * s;
        z = (m[6] + m[2]) * s;
        w = (m[7] - m[5]) * s;
    } else if (axis == 1) {
        float s = (float)sqrt(m[4] - (m[0] + m[8]) + 1.0f);
        y = s * 0.5f;
        s = 0.5f / s;
        z = (m[7] + m[5]) * s;
        x = (m[3] + m[1]) * s;
        w = (m[2] - m[6]) * s;
    } else if (axis == 2) {
        float s = (float)sqrt(m[8] - (m[0] + m[4]) + 1.0f);
        z = s * 0.5f;
        s = 0.5f / s;
        x = (m[6] + m[2]) * s;
        y = (m[7] + m[5]) * s;
        w = (m[3] - m[1]) * s;
    }
    return *this;
}

// PC 0x004a5780, PAL 0x002e4810. Blend the representation on the same hemisphere.
void Quaternion::LinearInterpolatation(const Quaternion &from, const Quaternion &to, float t)
{
    Quaternion end = to;
    if (end.w * from.w + end.x * from.x + end.y * from.y + end.z * from.z < 0.0f) {
        end.x *= -1.0f;
        end.y *= -1.0f;
        end.z *= -1.0f;
        end.w *= -1.0f;
    }

    Vector axis;
    axis.LinearInterpolation(Vector(from.x, from.y, from.z), Vector(end.x, end.y, end.z), t);
    x = axis.x;
    y = axis.y;
    z = axis.z;
    w = t * from.w + (1.0f - t) * end.w;
    Normalise();
}

// PC 0x004a5850, PAL 0x002e4930.
void Quaternion::CreateLineOfSightOri(const Vector &look, const Vector &eye, const Vector &up, int axis)
{
    Vector direction = look;
    direction.x -= eye.x;
    direction.y -= eye.y;
    direction.z -= eye.z;
    float length = (float)sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
    if (length != 0.0f) {
        float factor = 1.0f / length;
        direction.x *= factor;
        direction.y *= factor;
        direction.z *= factor;
        Vector vertical = up;
        CreateDirectionOri(direction, vertical, axis);
    }
}

static inline Vector DirectionCross(const Vector &left, const Vector &right)
{
    return Vector(left.y * right.z - left.z * right.y, left.z * right.x - left.x * right.z,
                  left.x * right.y - left.y * right.x);
}

static inline bool NormaliseDirection(Vector &vector)
{
    float length = (float)sqrt(vector.Dot(vector));
    if (length == 0.0f)
        return false;
    float scale = 1.0f / length;
    vector.x *= scale;
    vector.y *= scale;
    vector.z *= scale;
    return true;
}

// PC 0x004a5910, PAL 0x002e4a30.
void Quaternion::CreateDirectionOri(const Vector &direction, Vector &up, int axis)
{
    Vector right;
    if (axis == 0) {
        right = DirectionCross(up, direction);
        if (!NormaliseDirection(right))
            return;
        up = DirectionCross(direction, right);
        if (!NormaliseDirection(up))
            return;
    } else {
        right = up;
        up = DirectionCross(direction, right);
        if (!NormaliseDirection(up))
            return;
        right = DirectionCross(up, direction);
        if (!NormaliseDirection(right))
            return;
    }

    // Element stores, not an aggregate initialiser: Matrix has a user ctor (Maths.h).
    Matrix rotation;
    rotation.m[0] = right.x; rotation.m[1] = up.x; rotation.m[2] = direction.x;
    rotation.m[3] = right.y; rotation.m[4] = up.y; rotation.m[5] = direction.y;
    rotation.m[6] = right.z; rotation.m[7] = up.z; rotation.m[8] = direction.z;
    *this = rotation;
}


// ---------------------------------------------------------------------------
// Power2(int) — PS2 0x2e4fa0, mangled Power2__Fi. Smallest power-of-two >= n,
// returned as its exponent (bit count). 56B on PS2.
int Power2(int n)
{
    int c = 0;
    do {
        if (n <= (1 << c))
            return 1 << c;
        c++;
    } while (c < 0x20);
    return 0;
}

// Power2Shift(int) — PS2 0x2e4fe0, mangled Power2Shift__Fi. Count trailing zeros. 56B.
//
// THE PARAMETER IS `int`, NOT `unsigned`. Three independent things say so and they agree:
//   * the oracle mangling `Power2Shift__Fi` -- `Fi` is "function taking int" (the comment above has
//     recorded that mangling all along, next to a declaration that contradicted it);
//   * LR2.MAP's demangled string is `Power2Shift(int)`;
//   * the OG body shifts with `d1 f9` = `sar ecx,1`, an ARITHMETIC shift. VC6 emits `sar` for a
//     signed >> and `shr` for an unsigned one, so the bytes fix the signedness directly.
// It was previously declared `unsigned` and the body carried `n = (unsigned)((int)n >> 1)` -- a cast
// round-trip whose only purpose was to force the `sar` that the correct parameter type gives for free.
// With `int` the plain shift is right, and the cast dance is gone.
int Power2Shift(int n)
{
    int c = 0;
    if (n != 0) {
        while ((n & 1) == 0) {
            c++;
            n >>= 1;
        }
    }
    return c;
}

// Vector::Normalise() — PC 0x004a4c80, PS2 0x002e3900. Normalise in place, RETURN the length.
// The zero guard returns 0.0f (0x0052f2f0) and leaves the vector untouched; 1.0f is 0x0052f2d0.
// Note the OG scales with the reciprocal loaded FIRST (`fld inv / fmul [ecx] / fstp [ecx]`), i.e.
// `inv * x`, not `x * inv` -- the operand order is a source-level choice, so spell it that way.
float Vector::Normalise()
{
    float len = (float)sqrt(x * x + y * y + z * z);
    if (len == 0.0f)
        return 0.0f;
    float inv = 1.0f / len;
    x = inv * x;
    y = inv * y;
    z = inv * z;
    return len;
}

// Vector::operator*=(const Matrix&) — PC 0x004a4e00, 0x4f bytes, PS2 0x002e3ab0
// (__amu__6VectorFRC6Matrix). In-place row-major 3x3 transform: each component becomes
// the dot of one matrix ROW with the ORIGINAL vector, so all three dots must be computed
// before any component is written.
//
// The OG keeps all three results live on the x87 stack and pops them z, y, x — that pop
// order is stack discipline (row 0 was pushed deepest), NOT a source-level choice. What IS
// a source-level choice is the term order within each dot: the OG emits
// `fld m[2]; fmul z; fld m[1]; fmul y; faddp; fld m[0]; fmul x; faddp`, i.e. the z term
// FIRST. Written x-term-first this compiles to the same arithmetic in the wrong order.
void Vector::operator*=(const Matrix &mat)
{
    float nx = mat.m[2] * z + mat.m[1] * y + mat.m[0] * x;
    float ny = mat.m[5] * z + mat.m[4] * y + mat.m[3] * x;
    float nz = mat.m[8] * z + mat.m[7] * y + mat.m[6] * x;
    z = nz;
    y = ny;
    x = nx;
}

// Matrix::Transpose(const Matrix&) — PS2 0x2e3dc0, PC FUN_004a5040 (0x4a5040, 0x32B).
// Pure copy 3x3 transpose: dst[i][j] = src[j][i]. Returns dst (this).
// REIMPL FLOOR: behaviorally exact & 100% control-flow, but a register-alloc tiebreak
// swaps the dst-walker/src-inner regs (OG dst=edx/src=esi; ours dst=esi/src=edx) — a
// 6-byte residual invariant across all 5 backends, decl-order, and *d++ forms.
Matrix* Matrix::Transpose(const Matrix& src)
{
    float* d = m;                  // dst walker (continuous)
    const float* scol = src.m;     // src column base
    int i = 3;
    do {
        const float* s = scol;
        int j = 3;
        do {
            *d++ = *s;
            s += 3;
        } while (--j);
        scol++;
    } while (--i);
    return this;
}


// ---------------------------------------------------------------------------
// Quaternion::Normalise()  (OG 0x004a5310, 0x66; PS2 Normalise__10QuaternionFv 0x002E4100, 0x8c)
// -- scale to unit length in place and RETURN THE OLD LENGTH.
//
// FOUND VIA tick 200: cSpinner::CalculateRotationQuat calls this on its freshly built quaternion, and
// include/Maths.h ALREADY declared the address with a float return -- the row simply never existed.
// 14 call sites reach it, so it is a genuinely shared helper rather than a one-caller leaf.
//
// THE NAME IS THE ORACLE'S AND THE BODY AGREES INDEPENDENTLY: LR2.MAP carries
// Normalise__10QuaternionFv in maths.cpp, unassigned, and this body loads FOUR floats from `this`,
// sums their squares, takes fsqrt and scales all four. (A stray prose note elsewhere in the ledger
// calls 0x004a5310 Matrix::Transpose -- that is wrong twice over: the real Transpose row is
// 0x004a5040, and a transpose has no square root.)
//
// Both pooled constants decode and settle the guard: 0x0052f2f0 is 0.0f and 0x0052f2d0 is 1.0f. The
// test is `fcom` + `test ah,0x40`, i.e. the C3 EQUAL bit -- so the degenerate check is an exact
// `len == 0.0f`, not a tolerance, and it returns 0.0f rather than leaving the value untouched.
//
// REIMPLEMENTED, NOT BLESSED: 85.4 percent skeleton, CONTROL FLOW 100 percent, OG 41 insns vs ours 41,
// first pass. THE RESIDUAL IS SIX INSTRUCTIONS OF x87 STACK SCHEDULING and nothing else -- both sides
// compute the same four squares and the same sum, but the OG forms each square by duplicating a DEEPER
// stack slot (fld st(1) / fmul st,st(2)) while ours duplicates the top (fld st(0) / fmul st,st(1)).
// The loads, the fsqrt, the guard, the reciprocal, all four scalings and both returns line up exactly.
//
// TEN SOURCE SHAPES WERE COMPARED and the ceiling is 85.4: four orderings of the sum, an explicit
// pairing, a temp for the sum, per-square temps, local copies of the members, explicit this-> access,
// and an accumulate form. VC6 normalises the ORDER of the four squares away entirely -- six spellings
// returned an identical 85.4 -- but the pairing scored 80.5 and local copies 82.9, so THE AXIS IS LIVE.
// This is UNSOLVED, not floored; the shape exists and has not been hit yet.
float Quaternion::Normalise()
{
    float len = (float)sqrt(x * x + y * y + z * z + w * w);
    if (len == 0.0f)
        return 0.0f;

    float inv = 1.0f / len;
    x = x * inv;
    y = y * inv;
    z = z * inv;
    w = w * inv;
    return len;
}


// ---------------------------------------------------------------------------
// Matrix::RotAnglesToMatrix(const Vector&)  OG 0x004a4f60 size 0xd3; PS2 0x002E3CB0 size 0x108.
// Build a rotation matrix from Euler angles and return this. Oracle name
// RotAnglesToMatrix__6MatrixFRC6Vector, maths.cpp. 14 call sites. Self contained: no calls.
// Off the header-declared-but-unrowed worklist (tick 202); Maths.h had carried the address.
//
// THE ELEMENT FORMULAS WERE RESOLVED BY SIMULATION, NOT BY EYE. Hand tracing an x87 stack across
// 69 instructions got the first element wrong because one mis-parsed operand byte shifts every
// later stack reference. A symbolic FPU stack simulator over the decoded stream prints the nine
// expressions directly. The hand traced attempt scored 37.3 percent; these are the simulated ones.
//
// The OG takes sin and cos of each component once, keeps sinX and sinY live on the FPU stack,
// spills cosX, cosY, cosZ and the two shared products sy.sx and sy.cx to the 20 byte frame, and
// puts sinZ in the INCOMING ARGUMENT slot: angles is dead after the six sin and cos calls, so VC6
// reuses that slot instead of growing the frame.
Matrix *Matrix::RotAnglesToMatrix(const Vector &angles)
{
    float sx = (float)sin(angles.x), cx = (float)cos(angles.x);
    float sy = (float)sin(angles.y), cy = (float)cos(angles.y);
    float sz = (float)sin(angles.z), cz = (float)cos(angles.z);
    float sysx = sy * sx;
    float sycx = sy * cx;
    m[0] = cz * cy;
    m[1] = -(sz * cy);
    m[2] = sy;
    m[3] = sysx * cz + sz * cx;
    m[4] = -(sysx * sz) + cz * cx;
    m[5] = -(cy * sx);
    m[6] = -(sycx * cz) + sz * sx;
    m[7] = sycx * sz + cz * sx;
    m[8] = cy * cx;
    return this;
}

// Matrix::operator+=(const Matrix&)  (OG 0x004a5110, 0x3f; PS2 0x002e3e80) -- element-wise add, row by row,
// returning *this.
Matrix &Matrix::operator+=(const Matrix &o)
{
    for (int r = 0; r < 3; r++) {
        m[r * 3 + 0] += o.m[r * 3 + 0];
        m[r * 3 + 1] += o.m[r * 3 + 1];
        m[r * 3 + 2] += o.m[r * 3 + 2];
    }
    return *this;
}

// Quaternion::CreateReorientationQuat(const Vector&, const Vector&)  (OG 0x004a5b90, 0x18e; PS2
// CreateReorientationQuat__10QuaternionFRC6VectorRC6Vector 0x002e4cb0) -- the rotation taking unit `from`
// onto unit `to`: half-angle from the dot product, axis = from x to; for (near-)opposite vectors the axis is
// from x (0,1,0), or from x (1,0,0) when that degenerates. Constants and statement order from the PS2 twin.
void Quaternion::CreateReorientationQuat(const Vector &from, const Vector &to)
{
    float d = from.z * to.z + from.x * to.x + from.y * to.y;   // PS2 term order
    float c = (d + 1.0f) * 0.5f;
    float cosHalf = (float)sqrt(c);
    float sinHalf = (float)sqrt(1.0f - c);
    Vector axis;
    if (d < -0.999f) {
        Vector up(0.0f, 1.0f, 0.0f);
        axis.x = from.y * up.z - from.z * up.y;
        axis.y = from.z * up.x - from.x * up.z;
        axis.z = from.x * up.y - from.y * up.x;
        if (axis.x * axis.x + axis.y * axis.y + axis.z * axis.z < 0.001f) {
            Vector side(1.0f, 0.0f, 0.0f);
            axis.x = from.y * side.z - from.z * side.y;
            axis.y = from.z * side.x - from.x * side.z;
            axis.z = from.x * side.y - from.y * side.x;
        }
    } else {
        axis.x = from.y * to.z - from.z * to.y;
        axis.y = from.z * to.x - from.x * to.z;
        axis.z = from.x * to.y - from.y * to.x;
    }
    if (sinHalf < 1.0e-5f)
        axis = Vector(0.0f, 0.0f, 0.0f);
    else
        axis.Normalise();
    w = cosHalf;
    x = axis.x * sinHalf;
    y = axis.y * sinHalf;
    z = axis.z * sinHalf;
}

// Matrix::Invert(Matrix&)  (OG 0x004a5150, 0xfe; PS2 Invert__6MatrixFR6Matrix 0x002e3ee0) -- this = adjugate(src) / det,
// det == 0 giving the zero matrix. The cyclic index table {0,1,2,0,1} is a local array (PS2 copies it from the
// static initialiser `_502`); the cofactor is stored, then scaled, exactly as PS2 does.
Matrix &Matrix::Invert(Matrix &src)
{
    float det = src.Determinant();
    float invDet = 0.0f;
    if (det != 0.0f)
        invDet = 1.0f / det;
    int next[5] = { 0, 1, 2, 0, 1 };
    for (unsigned int i = 0; i < 3; i++) {
        int a = next[i + 1] * 3;
        int b = next[i + 2] * 3;
        for (unsigned int j = 0; j < 3; j++) {
            m[j * 3 + i] = src.m[a + next[j + 1]] * src.m[b + next[j + 2]]
                         - src.m[a + next[j + 2]] * src.m[b + next[j + 1]];
            m[j * 3 + i] *= invDet;
        }
    }
    return *this;
}

// Matrix::Determinant()  (OG 0x004a5250, 0x37; PS2 0x002e4010) -- cofactor expansion along the first row.
// FLOOR 28.6: VC6 emits the m[1] term first whatever the source order (all 6 term orders and a named-cofactor
// form compile identically); the OG starts with the m[0] term. Same instructions, different schedule.
float Matrix::Determinant()
{
    return (m[4] * m[8] - m[5] * m[7]) * m[0]
         + (m[5] * m[6] - m[3] * m[8]) * m[1]
         + (m[3] * m[7] - m[4] * m[6]) * m[2];
}

// Matrix::CreateReorientationMatrix(const Vector&, const Vector&)  (OG 0x004a5290, 0x2c; PS2 0x002e4070) --
// build the rotation taking `from` onto `to` as a quaternion, then convert it into this matrix.
void Matrix::CreateReorientationMatrix(const Vector &from, const Vector &to)
{
    Quaternion q;
    q.CreateReorientationQuat(from, to);
    *this = q;
}

// InitSineTable(float*, int)  (OG 0x004a5e10, 0x48; PS2 InitSineTable__FPfi 0x002e5020) -- fill `count`
// entries with one full sine period: table[i] = sin(2 * pi * i / count).
void InitSineTable(float *table, int count)
{
    float step = 1.0f / count;
    for (int i = 0; i < count; i++) {
        float a = step * (i * 3.14159265f);   // OG: fild i; fmul pi; fmul step -- this association order
        table[i] = (float)sin(a + a);
    }
}

// Matrix::CreateSkewSymTransSquared(const Vector&)  (OG 0x004a5080, 0x89; PS2 0x002e3e10)
Matrix &Matrix::CreateSkewSymTransSquared(const Vector &v)
{
    float xx = v.x * v.x;
    float yy = v.y * v.y;
    float zz = v.z * v.z;
    float xy = -(v.y * v.x);
    float xz = -(v.z * v.x);
    float yz = -(v.z * v.y);
    m[0] = zz + yy;
    m[4] = zz + xx;
    m[8] = yy + xx;
    m[1] = m[3] = xy;
    m[2] = m[6] = xz;
    m[7] = m[5] = yz;
    return *this;
}

// cCompressedQuat::operator=(const Quaternion&)  (OG 0x004a5380, 0xb1; PS2 0x002e4190)
cCompressedQuat &cCompressedQuat::operator=(const Quaternion &q)
{
    x = FloatToInt(q.x * 511.0f);
    y = FloatToInt(q.y * 511.0f);
    z = FloatToInt(q.z * 511.0f);
    w = q.w < 0.0f ? 1 : 0;
    return *this;
}

// Quaternion::operator=(const cCompressedQuat&)  (OG 0x004a5440, 0xb7; PS2 0x002e4370) -- w follows from the unit
// length.
Quaternion &Quaternion::operator=(const cCompressedQuat &q)
{
    x = q.x * (1.0f / 511.0f);
    y = q.y * (1.0f / 511.0f);
    z = q.z * (1.0f / 511.0f);
    float ww = 1.0f - (x * x + y * y + z * z);
    if (ww <= 0.0f) {
        ww = 0.0f;
    } else {
        ww = (float)sqrt(ww);
        if (q.w)
            ww = -ww;
    }
    w = ww;
    Normalise();
    return *this;
}

// RotVectorAroundAnAxis(Vector&, const Vector&, float, unsigned int)  (OG 0x004a5d20, 0x9a; PS2 0x002e4e40)
void RotVectorAroundAnAxis(Vector &v, const Vector &axis, float angle, unsigned int normalise)
{
    Vector unit = axis;
    if (normalise)
        unit.Normalise();
    float half = angle * 0.5f;
    float s = (float)sin(half);
    unit.x *= s;
    unit.y *= s;
    unit.z *= s;
    Quaternion q(unit, (float)cos(half));
    Matrix rotation;
    rotation = q;
    v *= rotation;
}
