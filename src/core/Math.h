// crystal++ — math foundation.
// Conventions:
//   * World is Y-up, right-handed. Unit-cell axis c is roughly vertical.
//   * Mat4 is column-major: m[column * 4 + row].
//   * Crystallographic geometry uses double precision (DVec3 / DMat3).
//   * Rendering uses float (Vec2 / Vec3 / Vec4 / Mat4).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace cx {

constexpr double kPi = 3.14159265358979323846;
constexpr float kPiF = 3.14159265358979323846f;
constexpr double kDegToRad = kPi / 180.0;
constexpr double kRadToDeg = 180.0 / kPi;

inline float Radians(float deg) { return deg * kPiF / 180.0f; }
inline double Radians(double deg) { return deg * kPi / 180.0; }
inline float Degrees(float rad) { return rad * 180.0f / kPiF; }
inline double Degrees(double rad) { return rad * kRadToDeg; }

template <typename T>
inline T Clamp(T v, T lo, T hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}
template <typename T>
inline T Lerp(T a, T b, float t) {
    return static_cast<T>(a + (b - a) * t);
}
template <typename T>
inline T Saturate(T v) {
    return Clamp(v, T(0), T(1));
}
inline float SmoothStep(float edge0, float edge1, float x) {
    const float denom = edge1 - edge0;
    if (std::fabs(denom) < 1e-12f) return x < edge0 ? 0.0f : 1.0f;
    const float t = Saturate((x - edge0) / denom);
    return t * t * (3.0f - 2.0f * t);
}
inline double SmoothStep(double edge0, double edge1, double x) {
    const double denom = edge1 - edge0;
    if (std::fabs(denom) < 1e-15) return x < edge0 ? 0.0 : 1.0;
    const double t = Saturate((x - edge0) / denom);
    return t * t * (3.0 - 2.0 * t);
}
inline bool NearlyEqual(double a, double b, double eps = 1e-9) { return std::fabs(a - b) <= eps; }

// ---------------------------------------------------------------- Vec2 (UI, float)
struct Vec2 {
    float x = 0.0f, y = 0.0f;
    Vec2() = default;
    Vec2(float x_, float y_) : x(x_), y(y_) {}
    explicit Vec2(float v) : x(v), y(v) {}
    Vec2 operator+(const Vec2& o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(const Vec2& o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(float s) const { return {x * s, y * s}; }
    Vec2 operator/(float s) const { return {x / s, y / s}; }
    Vec2& operator+=(const Vec2& o) { x += o.x; y += o.y; return *this; }
    Vec2& operator-=(const Vec2& o) { x -= o.x; y -= o.y; return *this; }
    Vec2& operator*=(float s) { x *= s; y *= s; return *this; }
};
inline float Dot(const Vec2& a, const Vec2& b) { return a.x * b.x + a.y * b.y; }
inline float Cross(const Vec2& a, const Vec2& b) { return a.x * b.y - a.y * b.x; }
inline float Length(const Vec2& v) { return std::sqrt(v.x * v.x + v.y * v.y); }
inline float LengthSq(const Vec2& v) { return v.x * v.x + v.y * v.y; }
inline Vec2 Normalize(const Vec2& v) {
    const float len = Length(v);
    return len > 1e-8f ? v / len : Vec2(0, 0);
}

struct Rect {
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    Rect() = default;
    Rect(float x_, float y_, float w_, float h_) : x(x_), y(y_), w(w_), h(h_) {}
    float Left() const { return x; }
    float Top() const { return y; }
    float Right() const { return x + w; }
    float Bottom() const { return y + h; }
    Vec2 Min() const { return {x, y}; }
    Vec2 Max() const { return {x + w, y + h}; }
    Vec2 Center() const { return {x + w * 0.5f, y + h * 0.5f}; }
    float Area() const { return w * h; }
    bool Empty() const { return w <= 0.0f || h <= 0.0f; }
    bool Contains(const Vec2& p) const { return p.x >= x && p.x < x + w && p.y >= y && p.y < y + h; }
    bool Contains(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
    bool Intersects(const Rect& o) const {
        return x < o.x + o.w && o.x < x + w && y < o.y + o.h && o.y < y + h;
    }
    Rect Inset(float dx, float dy) const { return {x + dx, y + dy, w - 2 * dx, h - 2 * dy}; }
    Rect Inset(float amount) const { return Inset(amount, amount); }
    Rect Offset(float dx, float dy) const { return {x + dx, y + dy, w, h}; }
    Rect Expanded(float amount) const { return {x - amount, y - amount, w + 2 * amount, h + 2 * amount}; }
    Rect CutTop(float h_) const { return {x, y, w, h_}; }
    Rect CutBottom(float h_) const { return {x, y + h - h_, w, h_}; }
    Rect CutLeft(float w_) const { return {x, y, w_, h}; }
    Rect CutRight(float w_) const { return {x + w - w_, y, w_, h}; }
    Rect CutLeftPx(float amount, Rect* rest) const {
        *rest = {x + amount, y, w - amount, h};
        return {x, y, amount, h};
    }
    Rect CutTopPx(float amount, Rect* rest) const {
        *rest = {x, y + amount, w, h - amount};
        return {x, y, w, amount};
    }
};
inline Rect Intersect(const Rect& a, const Rect& b) {
    const float x0 = std::max(a.x, b.x), y0 = std::max(a.y, b.y);
    const float x1 = std::min(a.Right(), b.Right()), y1 = std::min(a.Bottom(), b.Bottom());
    return {x0, y0, std::max(0.0f, x1 - x0), std::max(0.0f, y1 - y0)};
}

// ---------------------------------------------------------------- Vec3 (graphics, float)
struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    Vec3() = default;
    Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    explicit Vec3(float v) : x(v), y(v), z(v) {}
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3 operator*(const Vec3& o) const { return {x * o.x, y * o.y, z * o.z}; }
    Vec3 operator/(float s) const { return {x / s, y / s, z / s}; }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    Vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }
    float& operator[](int i) { return i == 0 ? x : (i == 1 ? y : z); }
    float operator[](int i) const { return i == 0 ? x : (i == 1 ? y : z); }
};
inline float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float Length(const Vec3& v) { return std::sqrt(Dot(v, v)); }
inline float LengthSq(const Vec3& v) { return Dot(v, v); }
inline Vec3 Normalize(const Vec3& v) {
    const float len = Length(v);
    return len > 1e-8f ? v / len : Vec3(0, 0, 0);
}
inline Vec3 Lerp(const Vec3& a, const Vec3& b, float t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}
inline Vec3 Min(const Vec3& a, const Vec3& b) { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
inline Vec3 Max(const Vec3& a, const Vec3& b) { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }
inline Vec3 Abs(const Vec3& v) { return {std::fabs(v.x), std::fabs(v.y), std::fabs(v.z)}; }
inline Vec3 Reflect(const Vec3& incident, const Vec3& normal) {
    return incident - normal * (2.0f * Dot(incident, normal));
}
inline Vec3 Refract(const Vec3& incident, const Vec3& normal, float eta) {
    const float cosi = Clamp(-Dot(incident, normal), -1.0f, 1.0f);
    const float k = 1.0f - eta * eta * (1.0f - cosi * cosi);
    if (k < 0.0f) return Vec3(0, 0, 0);
    return Normalize(incident * eta + normal * (eta * cosi - std::sqrt(k)));
}

struct Vec4 {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
    Vec4() = default;
    Vec4(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}
    Vec4(const Vec3& v, float w_) : x(v.x), y(v.y), z(v.z), w(w_) {}
    Vec3 xyz() const { return {x, y, z}; }
    Vec4 operator+(const Vec4& o) const { return {x + o.x, y + o.y, z + o.z, w + o.w}; }
    Vec4 operator*(float s) const { return {x * s, y * s, z * s, w * s}; }
};

// ---------------------------------------------------------------- DVec3 (crystallography, double)
struct DVec3 {
    double x = 0.0, y = 0.0, z = 0.0;
    DVec3() = default;
    DVec3(double x_, double y_, double z_) : x(x_), y(y_), z(z_) {}
    explicit DVec3(double v) : x(v), y(v), z(v) {}
    DVec3 operator+(const DVec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    DVec3 operator-(const DVec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    DVec3 operator-() const { return {-x, -y, -z}; }
    DVec3 operator*(double s) const { return {x * s, y * s, z * s}; }
    DVec3 operator/(double s) const { return {x / s, y / s, z / s}; }
    DVec3& operator+=(const DVec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    DVec3& operator-=(const DVec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    DVec3& operator*=(double s) { x *= s; y *= s; z *= s; return *this; }
    double& operator[](int i) { return i == 0 ? x : (i == 1 ? y : z); }
    double operator[](int i) const { return i == 0 ? x : (i == 1 ? y : z); }
    Vec3 F() const { return {static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)}; }
};
inline double Dot(const DVec3& a, const DVec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline DVec3 Cross(const DVec3& a, const DVec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline double Length(const DVec3& v) { return std::sqrt(Dot(v, v)); }
inline double LengthSq(const DVec3& v) { return Dot(v, v); }
inline DVec3 Normalize(const DVec3& v) {
    const double len = Length(v);
    return len > 1e-12 ? v / len : DVec3(0, 0, 0);
}
inline DVec3 Lerp(const DVec3& a, const DVec3& b, double t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

struct IVec3 {
    int x = 0, y = 0, z = 0;
    IVec3() = default;
    IVec3(int x_, int y_, int z_) : x(x_), y(y_), z(z_) {}
    bool operator==(const IVec3& o) const { return x == o.x && y == o.y && z == o.z; }
    bool operator!=(const IVec3& o) const { return !(*this == o); }
    bool operator<(const IVec3& o) const {
        if (x != o.x) return x < o.x;
        if (y != o.y) return y < o.y;
        return z < o.z;
    }
    IVec3 operator+(const IVec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    IVec3 operator-(const IVec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    int64_t Linear() const { return (int64_t(x) * 73856093) ^ (int64_t(y) * 19349663) ^ (int64_t(z) * 83492791); }
};

// ---------------------------------------------------------------- DMat3 (double 3x3)
struct DMat3 {
    double m[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    static DMat3 Identity() { return {}; }
    static DMat3 FromColumns(const DVec3& c0, const DVec3& c1, const DVec3& c2) {
        DMat3 r;
        r.m[0][0] = c0.x; r.m[1][0] = c1.x; r.m[2][0] = c2.x;
        r.m[0][1] = c0.y; r.m[1][1] = c1.y; r.m[2][1] = c2.y;
        r.m[0][2] = c0.z; r.m[1][2] = c1.z; r.m[2][2] = c2.z;
        return r;
    }
    DVec3 Column(int i) const { return {m[i][0], m[i][1], m[i][2]}; }
    DVec3 operator*(const DVec3& v) const {
        return {m[0][0] * v.x + m[1][0] * v.y + m[2][0] * v.z,
                m[0][1] * v.x + m[1][1] * v.y + m[2][1] * v.z,
                m[0][2] * v.x + m[1][2] * v.y + m[2][2] * v.z};
    }
    DMat3 operator*(const DMat3& o) const {
        DMat3 r;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) {
                double sum = 0;
                for (int k = 0; k < 3; ++k) sum += m[k][j] * o.m[i][k];
                r.m[i][j] = sum;
            }
        return r;
    }
    double Determinant() const {
        return m[0][0] * (m[1][1] * m[2][2] - m[2][1] * m[1][2]) -
               m[1][0] * (m[0][1] * m[2][2] - m[2][1] * m[0][2]) +
               m[2][0] * (m[0][1] * m[1][2] - m[1][1] * m[0][2]);
    }
    DMat3 Transposed() const {
        DMat3 r;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) r.m[i][j] = m[j][i];
        return r;
    }
    bool Inverse(DMat3& out) const {
        const double det = Determinant();
        if (!std::isfinite(det) || std::fabs(det) < 1e-14) return false;
        const double inv = 1.0 / det;
        DMat3 r;
        r.m[0][0] = (m[1][1] * m[2][2] - m[2][1] * m[1][2]) * inv;
        r.m[0][1] = (m[0][2] * m[2][1] - m[0][1] * m[2][2]) * inv;
        r.m[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) * inv;
        r.m[1][0] = (m[1][2] * m[2][0] - m[1][0] * m[2][2]) * inv;
        r.m[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) * inv;
        r.m[1][2] = (m[1][0] * m[0][2] - m[0][0] * m[1][2]) * inv;
        r.m[2][0] = (m[1][0] * m[2][1] - m[1][1] * m[2][0]) * inv;
        r.m[2][1] = (m[0][1] * m[2][0] - m[0][0] * m[2][1]) * inv;
        r.m[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) * inv;
        out = r;
        return true;
    }
};

// ---------------------------------------------------------------- Mat4 (float, column-major)
struct Mat4 {
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    static Mat4 Identity() { return {}; }
    static Mat4 Zero() {
        Mat4 r;
        std::fill(std::begin(r.m), std::end(r.m), 0.0f);
        return r;
    }
    float& At(int row, int col) { return m[col * 4 + row]; }
    float At(int row, int col) const { return m[col * 4 + row]; }

    static Mat4 Translation(const Vec3& t) {
        Mat4 r;
        r.At(0, 3) = t.x; r.At(1, 3) = t.y; r.At(2, 3) = t.z;
        return r;
    }
    static Mat4 Scale(const Vec3& s) {
        Mat4 r;
        r.At(0, 0) = s.x; r.At(1, 1) = s.y; r.At(2, 2) = s.z;
        return r;
    }
    static Mat4 RotationX(float radians) {
        Mat4 r;
        const float c = std::cos(radians), s = std::sin(radians);
        r.At(1, 1) = c; r.At(1, 2) = -s; r.At(2, 1) = s; r.At(2, 2) = c;
        return r;
    }
    static Mat4 RotationY(float radians) {
        Mat4 r;
        const float c = std::cos(radians), s = std::sin(radians);
        r.At(0, 0) = c; r.At(0, 2) = s; r.At(2, 0) = -s; r.At(2, 2) = c;
        return r;
    }
    static Mat4 RotationZ(float radians) {
        Mat4 r;
        const float c = std::cos(radians), s = std::sin(radians);
        r.At(0, 0) = c; r.At(0, 1) = -s; r.At(1, 0) = s; r.At(1, 1) = c;
        return r;
    }
    static Mat4 LookAt(const Vec3& eye, const Vec3& center, const Vec3& up) {
        Vec3 f = Normalize(center - eye);
        if (LengthSq(f) < 1e-12f) f = Vec3(0, 0, -1);
        Vec3 s = Normalize(Cross(f, up));
        if (LengthSq(s) < 1e-12f) s = Normalize(Cross(f, std::fabs(f.y) > 0.99f ? Vec3(1, 0, 0) : Vec3(0, 1, 0)));
        const Vec3 u = Cross(s, f);
        Mat4 r;
        r.At(0, 0) = s.x; r.At(0, 1) = s.y; r.At(0, 2) = s.z; r.At(0, 3) = -Dot(s, eye);
        r.At(1, 0) = u.x; r.At(1, 1) = u.y; r.At(1, 2) = u.z; r.At(1, 3) = -Dot(u, eye);
        r.At(2, 0) = -f.x; r.At(2, 1) = -f.y; r.At(2, 2) = -f.z; r.At(2, 3) = Dot(f, eye);
        r.At(3, 3) = 1.0f;
        return r;
    }
    static Mat4 Perspective(float fovYRadians, float aspect, float zNear, float zFar) {
        const float f = 1.0f / std::tan(fovYRadians * 0.5f);
        Mat4 r = Zero();
        r.At(0, 0) = f / aspect;
        r.At(1, 1) = f;
        r.At(2, 2) = (zFar + zNear) / (zNear - zFar);
        r.At(2, 3) = (2.0f * zFar * zNear) / (zNear - zFar);
        r.At(3, 2) = -1.0f;
        return r;
    }
    static Mat4 Orthographic(float left, float right, float bottom, float top, float zNear, float zFar) {
        Mat4 r;
        r.At(0, 0) = 2.0f / (right - left);
        r.At(1, 1) = 2.0f / (top - bottom);
        r.At(2, 2) = -2.0f / (zFar - zNear);
        r.At(0, 3) = -(right + left) / (right - left);
        r.At(1, 3) = -(top + bottom) / (top - bottom);
        r.At(2, 3) = -(zFar + zNear) / (zFar - zNear);
        return r;
    }
    Mat4 operator*(const Mat4& o) const {
        Mat4 r = Zero();
        for (int col = 0; col < 4; ++col)
            for (int row = 0; row < 4; ++row) {
                float sum = 0.0f;
                for (int k = 0; k < 4; ++k) sum += At(row, k) * o.At(k, col);
                r.At(row, col) = sum;
            }
        return r;
    }
    Vec4 operator*(const Vec4& v) const {
        return {At(0, 0) * v.x + At(0, 1) * v.y + At(0, 2) * v.z + At(0, 3) * v.w,
                At(1, 0) * v.x + At(1, 1) * v.y + At(1, 2) * v.z + At(1, 3) * v.w,
                At(2, 0) * v.x + At(2, 1) * v.y + At(2, 2) * v.z + At(2, 3) * v.w,
                At(3, 0) * v.x + At(3, 1) * v.y + At(3, 2) * v.z + At(3, 3) * v.w};
    }
    Vec3 TransformPoint(const Vec3& p) const {
        const Vec4 r = (*this) * Vec4(p, 1.0f);
        return r.w != 0.0f ? Vec3(r.x / r.w, r.y / r.w, r.z / r.w) : Vec3(r.x, r.y, r.z);
    }
    Vec3 TransformDirection(const Vec3& d) const { return ((*this) * Vec4(d, 0.0f)).xyz(); }
    Mat4 Transposed() const {
        Mat4 r;
        for (int row = 0; row < 4; ++row)
            for (int col = 0; col < 4; ++col) r.At(row, col) = At(col, row);
        return r;
    }
    bool Inverse(Mat4& out) const {
        const float* a = m;
        float inv[16];
        inv[0] = a[5] * a[10] * a[15] - a[5] * a[11] * a[14] - a[9] * a[6] * a[15] + a[9] * a[7] * a[14] +
                 a[13] * a[6] * a[11] - a[13] * a[7] * a[10];
        inv[4] = -a[4] * a[10] * a[15] + a[4] * a[11] * a[14] + a[8] * a[6] * a[15] - a[8] * a[7] * a[14] -
                 a[12] * a[6] * a[11] + a[12] * a[7] * a[10];
        inv[8] = a[4] * a[9] * a[15] - a[4] * a[11] * a[13] - a[8] * a[5] * a[15] + a[8] * a[7] * a[13] +
                 a[12] * a[5] * a[11] - a[12] * a[7] * a[9];
        inv[12] = -a[4] * a[9] * a[14] + a[4] * a[10] * a[13] + a[8] * a[5] * a[14] - a[8] * a[6] * a[13] -
                  a[12] * a[5] * a[10] + a[12] * a[6] * a[9];
        inv[1] = -a[1] * a[10] * a[15] + a[1] * a[11] * a[14] + a[9] * a[2] * a[15] - a[9] * a[3] * a[14] -
                 a[13] * a[2] * a[11] + a[13] * a[3] * a[10];
        inv[5] = a[0] * a[10] * a[15] - a[0] * a[11] * a[14] - a[8] * a[2] * a[15] + a[8] * a[3] * a[14] +
                 a[12] * a[2] * a[11] - a[12] * a[3] * a[10];
        inv[9] = -a[0] * a[9] * a[15] + a[0] * a[11] * a[13] + a[8] * a[1] * a[15] - a[8] * a[3] * a[13] -
                 a[12] * a[1] * a[11] + a[12] * a[3] * a[9];
        inv[13] = a[0] * a[9] * a[14] - a[0] * a[10] * a[13] - a[8] * a[1] * a[14] + a[8] * a[2] * a[13] +
                  a[12] * a[1] * a[10] - a[12] * a[2] * a[9];
        inv[2] = a[1] * a[6] * a[15] - a[1] * a[7] * a[14] - a[5] * a[2] * a[15] + a[5] * a[3] * a[14] +
                 a[13] * a[2] * a[7] - a[13] * a[3] * a[6];
        inv[6] = -a[0] * a[6] * a[15] + a[0] * a[7] * a[14] + a[4] * a[2] * a[15] - a[4] * a[3] * a[14] -
                 a[12] * a[2] * a[7] + a[12] * a[3] * a[6];
        inv[10] = a[0] * a[5] * a[15] - a[0] * a[7] * a[13] - a[4] * a[1] * a[15] + a[4] * a[3] * a[13] +
                  a[12] * a[1] * a[7] - a[12] * a[3] * a[5];
        inv[14] = -a[0] * a[5] * a[14] + a[0] * a[6] * a[13] + a[4] * a[1] * a[14] - a[4] * a[2] * a[13] -
                  a[12] * a[1] * a[6] + a[12] * a[2] * a[5];
        inv[3] = -a[1] * a[6] * a[11] + a[1] * a[7] * a[10] + a[5] * a[2] * a[11] - a[5] * a[3] * a[10] -
                 a[9] * a[2] * a[7] + a[9] * a[3] * a[6];
        inv[7] = a[0] * a[6] * a[11] - a[0] * a[7] * a[10] - a[4] * a[2] * a[11] + a[4] * a[3] * a[10] +
                 a[8] * a[2] * a[7] - a[8] * a[3] * a[6];
        inv[11] = -a[0] * a[5] * a[11] + a[0] * a[7] * a[9] + a[4] * a[1] * a[11] - a[4] * a[3] * a[9] -
                  a[8] * a[1] * a[7] + a[8] * a[3] * a[5];
        inv[15] = a[0] * a[5] * a[10] - a[0] * a[6] * a[9] - a[4] * a[1] * a[10] + a[4] * a[2] * a[9] +
                  a[8] * a[1] * a[6] - a[8] * a[2] * a[5];
        float det = a[0] * inv[0] + a[1] * inv[4] + a[2] * inv[8] + a[3] * inv[12];
        if (!std::isfinite(det) || std::fabs(det) < 1e-12f) return false;
        det = 1.0f / det;
        for (int i = 0; i < 16; ++i) out.m[i] = inv[i] * det;
        return true;
    }
};

// ---------------------------------------------------------------- Ray / AABB / Frustum
struct Ray {
    Vec3 origin{0, 0, 0};
    Vec3 dir{0, 0, -1};
};

struct Aabb {
    Vec3 min{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
             std::numeric_limits<float>::max()};
    Vec3 max{-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(),
             -std::numeric_limits<float>::max()};
    bool Valid() const { return min.x <= max.x && min.y <= max.y && min.z <= max.z; }
    void Reset() {
        min = Vec3(std::numeric_limits<float>::max());
        max = Vec3(-std::numeric_limits<float>::max());
    }
    void Expand(const Vec3& p) {
        min = Min(min, p);
        max = Max(max, p);
    }
    void Expand(const Aabb& b) {
        if (!b.Valid()) return;
        min = Min(min, b.min);
        max = Max(max, b.max);
    }
    void Expand(const Vec3& p, float radius) {
        Expand(p - Vec3(radius));
        Expand(p + Vec3(radius));
    }
    Vec3 Center() const { return Valid() ? (min + max) * 0.5f : Vec3(0); }
    Vec3 Extent() const { return Valid() ? (max - min) * 0.5f : Vec3(0); }
    float Radius() const { return Valid() ? Length(Extent()) : 1.0f; }
    bool Contains(const Vec3& p) const {
        return p.x >= min.x && p.x <= max.x && p.y >= min.y && p.y <= max.y && p.z >= min.z && p.z <= max.z;
    }
    bool IntersectsSphere(const Vec3& center, float radius) const {
        if (!Valid()) return false;
        float d2 = 0.0f;
        for (int i = 0; i < 3; ++i) {
            const float p = center[i];
            const float lo = min[i];
            const float hi = max[i];
            if (p < lo) d2 += (lo - p) * (lo - p);
            else if (p > hi) d2 += (p - hi) * (p - hi);
        }
        return d2 <= radius * radius;
    }
    bool RayIntersect(const Ray& ray, float* tNear = nullptr, float* tFar = nullptr) const {
        if (!Valid()) return false;
        float t0 = 0.0f, t1 = 1e30f;
        for (int i = 0; i < 3; ++i) {
            const float d = ray.dir[i];
            const float o = ray.origin[i];
            if (std::fabs(d) < 1e-12f) {
                if (o < min[i] || o > max[i]) return false;
                continue;
            }
            const float inv = 1.0f / d;
            float tn = (min[i] - o) * inv;
            float tf = (max[i] - o) * inv;
            if (tn > tf) std::swap(tn, tf);
            t0 = std::max(t0, tn);
            t1 = std::min(t1, tf);
            if (t0 > t1) return false;
        }
        if (tNear) *tNear = t0;
        if (tFar) *tFar = t1;
        return true;
    }
};

struct Plane {
    Vec3 normal{0, 1, 0};
    float distance = 0.0f;  // dot(normal, x) + distance = 0
};
struct Frustum {
    Plane planes[6];
    static Frustum FromMatrix(const Mat4& vp) {
        Frustum f;
        auto make = [&](float a, float b, float c, float d) {
            const float len = std::sqrt(a * a + b * b + c * c);
            if (len < 1e-12f) return Plane{{0, 1, 0}, 0.0f};
            Plane p{{a / len, b / len, c / len}, d / len};
            return p;
        };
        const float* m = vp.m;
        // Left, right, bottom, top, near, far planes for a column-major matrix.
        f.planes[0] = make(m[0] + m[3], m[4] + m[7], m[8] + m[11], m[12] + m[15]);
        f.planes[1] = make(m[3] - m[0], m[7] - m[4], m[11] - m[8], m[15] - m[12]);
        f.planes[2] = make(m[1] + m[3], m[5] + m[7], m[9] + m[11], m[13] + m[15]);
        f.planes[3] = make(m[3] - m[1], m[7] - m[5], m[11] - m[9], m[15] - m[13]);
        f.planes[4] = make(m[2] + m[3], m[6] + m[7], m[10] + m[11], m[14] + m[15]);
        f.planes[5] = make(m[3] - m[2], m[7] - m[6], m[11] - m[10], m[15] - m[14]);
        return f;
    }
    bool IntersectsSphere(const Vec3& center, float radius) const {
        for (const auto& p : planes) {
            if (Dot(p.normal, center) + p.distance < -radius) return false;
        }
        return true;
    }
};

// ---------------------------------------------------------------- Quaternion
struct Quat {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;
    static Quat Identity() { return {}; }
    static Quat FromAxisAngle(const Vec3& axis, float radians) {
        const Vec3 a = Normalize(axis);
        if (LengthSq(a) < 1e-12f) return Identity();
        const float half = radians * 0.5f;
        const float s = std::sin(half);
        return {a.x * s, a.y * s, a.z * s, std::cos(half)};
    }
    Quat operator*(const Quat& o) const {
        return {w * o.x + x * o.w + y * o.z - z * o.y, w * o.y - x * o.z + y * o.w + z * o.x,
                w * o.z + x * o.y - y * o.x + z * o.w, w * o.w - x * o.x - y * o.y - z * o.z};
    }
    Vec3 Rotate(const Vec3& v) const {
        const Vec3 u{x, y, z};
        return u * (2.0f * Dot(u, v)) + v * (w * w - Dot(u, u)) + Cross(u, v) * (2.0f * w);
    }
    Quat Normalized() const {
        const float len = std::sqrt(x * x + y * y + z * z + w * w);
        if (len < 1e-8f) return {};
        return {x / len, y / len, z / len, w / len};
    }
    Mat4 ToMatrix() const {
        const float xx = x * x, yy = y * y, zz = z * z;
        const float xy = x * y, xz = x * z, yz = y * z;
        const float wx = w * x, wy = w * y, wz = w * z;
        Mat4 r;
        r.At(0, 0) = 1 - 2 * (yy + zz); r.At(0, 1) = 2 * (xy - wz);     r.At(0, 2) = 2 * (xz + wy);
        r.At(1, 0) = 2 * (xy + wz);     r.At(1, 1) = 1 - 2 * (xx + zz); r.At(1, 2) = 2 * (yz - wx);
        r.At(2, 0) = 2 * (xz - wy);     r.At(2, 1) = 2 * (yz + wx);     r.At(2, 2) = 1 - 2 * (xx + yy);
        return r;
    }
};

// ---------------------------------------------------------------- color helpers
struct Color {
    float r = 1.0f, g = 1.0f, b = 1.0f, a = 1.0f;
    Color() = default;
    Color(float r_, float g_, float b_, float a_ = 1.0f) : r(r_), g(g_), b(b_), a(a_) {}
    static Color Hex(uint32_t rgb, float alpha = 1.0f) {
        return {((rgb >> 16) & 0xFF) / 255.0f, ((rgb >> 8) & 0xFF) / 255.0f, (rgb & 0xFF) / 255.0f, alpha};
    }
    static Color FromU32(uint32_t argb) {
        return {((argb >> 16) & 0xFF) / 255.0f, ((argb >> 8) & 0xFF) / 255.0f, (argb & 0xFF) / 255.0f,
                ((argb >> 24) & 0xFF) / 255.0f};
    }
    // ElementTable stores colours as 0xRRGGBBAA.
    static Color FromRgbaPacked(uint32_t rgba) {
        return {((rgba >> 24) & 0xFF) / 255.0f, ((rgba >> 16) & 0xFF) / 255.0f, ((rgba >> 8) & 0xFF) / 255.0f,
                (rgba & 0xFF) / 255.0f};
    }
    uint32_t ToU32() const {
        auto b8 = [](float v) { return static_cast<uint32_t>(Clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
        return (b8(a) << 24) | (b8(r) << 16) | (b8(g) << 8) | b8(b);
    }
    Color WithAlpha(float alpha) const { return {r, g, b, alpha}; }
};
inline Color Lerp(const Color& a, const Color& b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}
inline Color SrgbToLinear(const Color& c) {
    auto f = [](float v) {
        return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
    };
    return {f(c.r), f(c.g), f(c.b), c.a};
}
inline Color LinearToSrgb(const Color& c) {
    auto f = [](float v) {
        v = Saturate(v);
        return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
    };
    return {f(c.r), f(c.g), f(c.b), c.a};
}
inline float Luminance(const Color& c) { return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b; }

// Exponential smoothing that is stable under variable frame times.
inline float Damp(float current, float target, float smoothing, float deltaSeconds) {
    const float dt = std::max(0.0f, deltaSeconds);
    return Lerp(current, target, 1.0f - std::exp(-dt / std::max(smoothing, 1e-5f)));
}
inline Color Damp(const Color& current, const Color& target, float smoothing, float deltaSeconds) {
    const float dt = std::max(0.0f, deltaSeconds);
    const float t = 1.0f - std::exp(-dt / std::max(smoothing, 1e-5f));
    return Lerp(current, target, t);
}
inline Vec2 Damp(const Vec2& current, const Vec2& target, float smoothing, float deltaSeconds) {
    const float dt = std::max(0.0f, deltaSeconds);
    const float t = 1.0f - std::exp(-dt / std::max(smoothing, 1e-5f));
    return {current.x + (target.x - current.x) * t, current.y + (target.y - current.y) * t};
}

}  // namespace cx
