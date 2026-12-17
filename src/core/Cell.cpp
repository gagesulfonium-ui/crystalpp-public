// crystal++ — unit cell geometry.
//
// Axis convention (right-handed, Y up), see Cell.h:
//     a -> +X
//     b -> in the XZ plane (b = (b cos gamma, 0, -b sin gamma))
//     c -> mostly +Y
// With alpha = beta = gamma = 90 this gives exactly a=(a,0,0), b=(0,0,-b),
// c=(0,c,0) and det = +a*b*c.
#include "Cell.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace cx {
namespace {

constexpr double kMinVolume = 1e-9;
constexpr double kSingularityEpsilon = 1e-10;
// Upper bound on the work of one minimum-image / shift-enumeration search. It is
// only reachable for nearly degenerate cells; the search stays exact for every
// cell a real file can contain (which is the case the code is written for).
constexpr int64_t kMaxShiftBoxCells = 4000000;

// cos(90 deg) evaluates to ~6.1e-17, which would leak into the lattice vectors
// and make the orthogonal case look slightly triclinic. Snap values that are
// numerically zero so cubic/orthorhombic cells are exactly axis aligned.
double SnapZero(double value) { return std::fabs(value) < 1e-15 ? 0.0 : value; }

bool AllFinite(const DVec3& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

double ClampUnit(double v) { return v < -1.0 ? -1.0 : (v > 1.0 ? 1.0 : v); }

// |n| bounds for "|delta + n.L| <= radiusSq". Component i of delta+n.L along the
// reciprocal direction is exactly fd[i] + n[i], and its magnitude is bounded by
// radius * |b_i|, so the feasible n[i] range is a closed interval. This is exact
// for any triclinic cell.
int64_t ClampShiftInt64(double value) {
    if (!std::isfinite(value)) return 0;
    constexpr double kMaxShift = 1.0e9;
    return static_cast<int64_t>(std::llround(Clamp(value, -kMaxShift, kMaxShift)));
}

void ShiftBounds(const Cell& cell, const DVec3& fd, double radius, int64_t lo[3], int64_t hi[3]) {
    constexpr double kMaxShift = 1.0e9;
    for (int i = 0; i < 3; ++i) {
        const double reciprocalLength = Length(cell.ReciprocalVector(i));
        const double bound = (radius + 1e-9) * reciprocalLength + 1e-9;
        const double center = -fd[i];
        if (!std::isfinite(center) || !std::isfinite(bound)) {
            lo[i] = hi[i] = 0;
            continue;
        }
        const double loVal = Clamp(std::ceil(center - bound), -kMaxShift, kMaxShift);
        const double hiVal = Clamp(std::floor(center + bound), -kMaxShift, kMaxShift);
        lo[i] = static_cast<int64_t>(loVal);
        hi[i] = static_cast<int64_t>(hiVal);
        if (hi[i] < lo[i]) {
            // Numerical failure: at least test the rounded shift.
            lo[i] = ClampShiftInt64(center);
            hi[i] = lo[i];
        }
    }
}

// Shrinks an oversized search box so a degenerate cell cannot stall the UI.
void LimitBox(int64_t lo[3], int64_t hi[3]) {
    for (;;) {
        const double nx = static_cast<double>(hi[0] - lo[0]) + 1.0;
        const double ny = static_cast<double>(hi[1] - lo[1]) + 1.0;
        const double nz = static_cast<double>(hi[2] - lo[2]) + 1.0;
        if (nx * ny * nz <= static_cast<double>(kMaxShiftBoxCells)) return;
        bool shrunk = false;
        for (int i = 0; i < 3; ++i) {
            const int64_t width = hi[i] - lo[i] + 1;
            if (width <= 1) continue;
            const int64_t keep = std::max<int64_t>(1, width / 2);
            const int64_t trim = (width - keep) / 2;
            lo[i] += trim;
            hi[i] -= (width - keep - trim);
            shrunk = true;
        }
        if (!shrunk) return;
    }
}

}  // namespace

// ------------------------------------------------------------------ construction
bool Cell::SetFromParameters(double a_, double b_, double c_, double alpha_, double beta_,
                             double gamma_, std::string* error) {
    auto fail = [&](const char* message) {
        if (error) *error = message;
        return false;
    };
    if (!std::isfinite(a_) || !std::isfinite(b_) || !std::isfinite(c_) || !std::isfinite(alpha_) ||
        !std::isfinite(beta_) || !std::isfinite(gamma_)) {
        return fail("unit-cell parameters must be finite numbers");
    }
    if (!(a_ > 0.0) || !(b_ > 0.0) || !(c_ > 0.0)) {
        return fail("unit-cell edge lengths must be positive");
    }
    if (!(alpha_ > 0.0 && alpha_ < 180.0) || !(beta_ > 0.0 && beta_ < 180.0) ||
        !(gamma_ > 0.0 && gamma_ < 180.0)) {
        return fail("unit-cell angles must lie strictly between 0 and 180 degrees");
    }
    const double ca = SnapZero(std::cos(alpha_ * kDegToRad));
    const double cb = SnapZero(std::cos(beta_ * kDegToRad));
    const double cg = SnapZero(std::cos(gamma_ * kDegToRad));
    const double sg = SnapZero(std::sin(gamma_ * kDegToRad));
    if (std::fabs(sg) < kSingularityEpsilon) {
        return fail("unit-cell angle gamma is degenerate");
    }
    // c = (c cos beta, height, -h) keeps the lattice right handed with c roughly
    // vertical:  c.a = a c cos beta and c.b = b c cos alpha.
    const double cx = c_ * cb;
    const double h = c_ * (ca - cb * cg) / sg;
    const double heightSq = c_ * c_ - cx * cx - h * h;
    const double cy = std::sqrt(std::max(0.0, heightSq));
    const DVec3 aVec(a_, 0.0, 0.0);
    const DVec3 bVec(b_ * cg, 0.0, -b_ * sg);
    const DVec3 cVec(cx, cy, -h);
    DMat3 cart = DMat3::FromColumns(aVec, bVec, cVec);
    const double volumeCandidate = std::fabs(cart.Determinant());
    if (!std::isfinite(volumeCandidate) || !(volumeCandidate > kMinVolume)) {
        return fail("the unit-cell parameters do not span a valid cell (zero volume)");
    }
    DMat3 inverse;
    if (!cart.Inverse(inverse)) {
        return fail("the unit-cell lattice matrix is singular");
    }
    a = a_;
    b = b_;
    c = c_;
    alpha = alpha_;
    beta = beta_;
    gamma = gamma_;
    av = aVec;
    bv = bVec;
    cv = cVec;
    toCart = cart;
    toFrac = inverse;
    volume = volumeCandidate;
    valid = true;
    return true;
}

bool Cell::SetFromVectors(const DVec3& aVec, const DVec3& bVec, const DVec3& cVec,
                          std::string* error) {
    auto fail = [&](const char* message) {
        if (error) *error = message;
        return false;
    };
    if (!AllFinite(aVec) || !AllFinite(bVec) || !AllFinite(cVec)) {
        return fail("lattice vectors must be finite numbers");
    }
    const double det = Dot(aVec, Cross(bVec, cVec));
    if (!std::isfinite(det) || !(det > kMinVolume)) {
        return fail("lattice vectors must form a right-handed frame (positive determinant)");
    }
    const double aLength = Length(aVec);
    const double bLength = Length(bVec);
    const double cLength = Length(cVec);
    if (!(aLength > kMinVolume) || !(bLength > kMinVolume) || !(cLength > kMinVolume)) {
        return fail("lattice vectors must have non-zero length");
    }
    DMat3 cart = DMat3::FromColumns(aVec, bVec, cVec);
    DMat3 inverse;
    if (!cart.Inverse(inverse)) {
        return fail("the unit-cell lattice matrix is singular");
    }
    av = aVec;
    bv = bVec;
    cv = cVec;
    toCart = cart;
    toFrac = inverse;
    volume = det;
    a = aLength;
    b = bLength;
    c = cLength;
    alpha = Degrees(std::acos(ClampUnit(Dot(bVec, cVec) / (bLength * cLength))));
    beta = Degrees(std::acos(ClampUnit(Dot(aVec, cVec) / (aLength * cLength))));
    gamma = Degrees(std::acos(ClampUnit(Dot(aVec, bVec) / (aLength * bLength))));
    valid = true;
    return true;
}

void Cell::SetOrthogonal(double a_, double b_, double c_) {
    if (!SetFromParameters(a_, b_, c_, 90.0, 90.0, 90.0, nullptr)) {
        // Fall back to a plain frame so display-only boxes still have a size.
        *this = Cell{};
        a = (std::isfinite(a_) && a_ > 1e-6) ? a_ : 1e-6;
        b = (std::isfinite(b_) && b_ > 1e-6) ? b_ : 1e-6;
        c = (std::isfinite(c_) && c_ > 1e-6) ? c_ : 1e-6;
        av = DVec3(a, 0.0, 0.0);
        bv = DVec3(0.0, 0.0, -b);
        cv = DVec3(0.0, c, 0.0);
        toCart = DMat3::FromColumns(av, bv, cv);
        toFrac = DMat3{};
        toFrac.m[0][0] = 1.0 / a;
        toFrac.m[1][1] = 0.0;
        toFrac.m[2][2] = 0.0;
        toFrac.m[2][1] = -1.0 / b;
        toFrac.m[1][2] = 1.0 / c;
        volume = a * b * c;
        alpha = beta = gamma = 90.0;
        valid = volume > kMinVolume;
    }
}

bool Cell::IsOrthogonal(double tolerance) const {
    if (!valid) return false;
    const double tol = std::fabs(tolerance);
    const double ab = Dot(Normalize(av), Normalize(bv));
    const double ac = Dot(Normalize(av), Normalize(cv));
    const double bc = Dot(Normalize(bv), Normalize(cv));
    return std::fabs(ab) <= tol && std::fabs(ac) <= tol && std::fabs(bc) <= tol;
}

bool Cell::IsHexagonal(double tolerance) const {
    if (!valid) return false;
    const double tol = std::fabs(tolerance);
    const double ab = Dot(Normalize(av), Normalize(bv));
    const double ac = Dot(Normalize(av), Normalize(cv));
    const double bc = Dot(Normalize(bv), Normalize(cv));
    // gamma = 120 deg -> cos = -1/2, alpha = beta = 90 deg.
    return std::fabs(ab + 0.5) <= tol && std::fabs(ac) <= tol && std::fabs(bc) <= tol;
}

DMat3 Cell::Reciprocal() const {
    DMat3 out = DMat3::Identity();
    const double det = Dot(av, Cross(bv, cv));
    if (!std::isfinite(det) || std::fabs(det) < 1e-14) return out;
    const double scale = 1.0 / det;
    return DMat3::FromColumns(Cross(bv, cv) * scale, Cross(cv, av) * scale, Cross(av, bv) * scale);
}

DVec3 Cell::ReciprocalVector(int axis) const {
    const double det = Dot(av, Cross(bv, cv));
    if (!std::isfinite(det) || std::fabs(det) < 1e-14) return DVec3(0.0, 0.0, 0.0);
    const double scale = 1.0 / det;
    switch (axis) {
    case 0: return Cross(bv, cv) * scale;
    case 1: return Cross(cv, av) * scale;
    case 2: return Cross(av, bv) * scale;
    default: return DVec3(0.0, 0.0, 0.0);
    }
}

// ------------------------------------------------------------------ wrapping
DVec3 Cell::WrapFractional(const DVec3& frac, IVec3* removedShift) const {
    DVec3 out;
    int shift[3] = {0, 0, 0};
    for (int i = 0; i < 3; ++i) {
        double value = frac[i];
        if (!std::isfinite(value)) value = 0.0;
        double base = std::floor(value);
        double wrapped = value - base;
        // Rounding can push an almost-integer coordinate onto 1.0.
        if (wrapped >= 1.0) {
            wrapped -= 1.0;
            base += 1.0;
        } else if (wrapped < 0.0) {
            wrapped += 1.0;
            base -= 1.0;
        }
        if (wrapped >= 1.0 - 1e-15) {
            wrapped = 0.0;
            base += 1.0;
        }
        out[i] = wrapped;
        shift[i] = static_cast<int>(Clamp(base, -1.0e9, 1.0e9));
    }
    if (removedShift) *removedShift = IVec3(shift[0], shift[1], shift[2]);
    return out;
}

// ------------------------------------------------------------------ periodic search
// Note: the Cartesian endpoint is called `toPoint` in the definitions (the
// header calls it `toCart`) so it cannot shadow the `toCart` lattice matrix.
DVec3 Cell::MinimumImage(const DVec3& fromCart, const DVec3& toPoint, IVec3* shift) const {
    const DVec3 delta = toPoint - fromCart;
    if (shift) *shift = IVec3(0, 0, 0);
    if (!valid) return delta;
    const DVec3 fd = toFrac * delta;
    if (!std::isfinite(fd.x) || !std::isfinite(fd.y) || !std::isfinite(fd.z)) return delta;

    int64_t base[3];
    for (int i = 0; i < 3; ++i) {
        base[i] = ClampShiftInt64(-fd[i]);
    }
    DVec3 best = delta + av * static_cast<double>(base[0]) +
                 bv * static_cast<double>(base[1]) + cv * static_cast<double>(base[2]);
    double bestSq = LengthSq(best);
    // Compare candidate lengths against the rounded shift first: the winning
    // shift is never farther than it, which bounds the search exactly.
    int64_t lo[3];
    int64_t hi[3];
    ShiftBounds(*this, fd, std::sqrt(bestSq), lo, hi);
    LimitBox(lo, hi);

    int64_t bestShift[3] = {base[0], base[1], base[2]};
    for (int64_t nz = lo[2]; nz <= hi[2]; ++nz) {
        const DVec3 baseZ = cv * static_cast<double>(nz);
        for (int64_t ny = lo[1]; ny <= hi[1]; ++ny) {
            const DVec3 baseYZ = baseZ + bv * static_cast<double>(ny);
            for (int64_t nx = lo[0]; nx <= hi[0]; ++nx) {
                const DVec3 candidate = delta + av * static_cast<double>(nx) + baseYZ;
                const double lengthSq = LengthSq(candidate);
                if (lengthSq < bestSq) {
                    bestSq = lengthSq;
                    best = candidate;
                    bestShift[0] = nx;
                    bestShift[1] = ny;
                    bestShift[2] = nz;
                }
            }
        }
    }
    if (shift) *shift = IVec3(static_cast<int>(bestShift[0]), static_cast<int>(bestShift[1]),
                              static_cast<int>(bestShift[2]));
    return best;
}

void Cell::EnumerateShifts(const DVec3& fromCart, const DVec3& toPoint, double cutoff,
                           std::vector<IVec3>& outShifts) const {
    outShifts.clear();
    if (!(cutoff >= 0.0) || !std::isfinite(cutoff)) return;
    const DVec3 delta = toPoint - fromCart;
    if (!valid) {
        if (Length(delta) <= cutoff) outShifts.push_back(IVec3(0, 0, 0));
        return;
    }
    const DVec3 fd = toFrac * delta;
    if (!AllFinite(fd)) return;
    int64_t lo[3];
    int64_t hi[3];
    ShiftBounds(*this, fd, cutoff, lo, hi);
    LimitBox(lo, hi);
    const double nx = static_cast<double>(hi[0] - lo[0]) + 1.0;
    const double ny = static_cast<double>(hi[1] - lo[1]) + 1.0;
    const double nz = static_cast<double>(hi[2] - lo[2]) + 1.0;
    const int64_t capacity = static_cast<int64_t>(std::min(nx * ny * nz, 8192.0));
    outShifts.reserve(static_cast<size_t>(std::max<int64_t>(capacity, 1)));

    const double limitSq = (cutoff + 1e-9) * (cutoff + 1e-9);
    std::vector<std::pair<double, IVec3>> found;
    for (int64_t iz = lo[2]; iz <= hi[2]; ++iz) {
        const DVec3 baseZ = cv * static_cast<double>(iz);
        for (int64_t iy = lo[1]; iy <= hi[1]; ++iy) {
            const DVec3 baseYZ = baseZ + bv * static_cast<double>(iy);
            for (int64_t ix = lo[0]; ix <= hi[0]; ++ix) {
                const DVec3 candidate = delta + av * static_cast<double>(ix) + baseYZ;
                const double lengthSq = LengthSq(candidate);
                if (lengthSq <= limitSq) {
                    found.emplace_back(lengthSq, IVec3(static_cast<int>(ix), static_cast<int>(iy),
                                                       static_cast<int>(iz)));
                }
            }
        }
    }
    std::sort(found.begin(), found.end(),
              [](const std::pair<double, IVec3>& lhs, const std::pair<double, IVec3>& rhs) {
                  if (lhs.first != rhs.first) return lhs.first < rhs.first;
                  return lhs.second < rhs.second;
              });
    outShifts.reserve(found.size());
    for (const auto& entry : found) outShifts.push_back(entry.second);
}

std::array<DVec3, 8> Cell::Corners() const {
    std::array<DVec3, 8> out{};
    size_t index = 0;
    for (int z = 0; z <= 1; ++z) {
        for (int y = 0; y <= 1; ++y) {
            for (int x = 0; x <= 1; ++x) {
                out[index++] = toCart * DVec3(static_cast<double>(x), static_cast<double>(y),
                                               static_cast<double>(z));
            }
        }
    }
    return out;
}

// ------------------------------------------------------------------ bond helpers
void CanonicalBondOrder(int& a, int& b, IVec3& shift) {
    if (a > b) {
        std::swap(a, b);
        shift = IVec3(-shift.x, -shift.y, -shift.z);
        return;
    }
    if (a != b) return;
    // Self bond: a translation and its negation describe the same periodic bond.
    if (shift.x != 0) {
        if (shift.x < 0) shift = IVec3(-shift.x, -shift.y, -shift.z);
        return;
    }
    if (shift.y != 0) {
        if (shift.y < 0) shift = IVec3(-shift.x, -shift.y, -shift.z);
        return;
    }
    if (shift.z < 0) shift = IVec3(-shift.x, -shift.y, -shift.z);
}

double PeriodicDistance(const Cell& cell, const DVec3& fracA, const DVec3& fracB) {
    const DVec3 cartA = cell.ToCart(fracA);
    const DVec3 cartB = cell.ToCart(fracB);
    if (!cell.valid) return Length(cartB - cartA);
    return Length(cell.MinimumImage(cartA, cartB));
}

}  // namespace cx
