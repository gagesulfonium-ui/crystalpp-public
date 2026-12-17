// crystal++ 鈥?unit cell geometry and periodic connection primitives.
//
// Axis convention (right-handed, Y up):
//   a -> +X
//   b -> in the XZ plane (b.x = b cos(gamma), b.z = -b sin(gamma))
//   c -> mostly +Y (c.y is the cell "height"), general triclinic otherwise
// This keeps the conventional c axis vertical on screen while remaining a
// right-handed Cartesian frame, so the whole app can use one world frame.
#pragma once

#include "Math.h"

#include <array>
#include <string>

namespace cx {

struct Cell {
    bool valid = false;
    double a = 1.0, b = 1.0, c = 1.0;
    double alpha = 90.0, beta = 90.0, gamma = 90.0;  // degrees
    DVec3 av{1, 0, 0}, bv{0, 0, -1}, cv{0, 1, 0};
    DMat3 toCart = DMat3::Identity();
    DMat3 toFrac = DMat3::Identity();
    double volume = 1.0;

    // Builds the lattice from the six parameters. Returns false and sets error
    // when the angles cannot span a valid (non-degenerate) cell.
    bool SetFromParameters(double a, double b, double c, double alpha, double beta, double gamma,
                           std::string* error = nullptr);

    // Builds the lattice from three vectors; the vectors must be right-handed
    // (positive determinant). Used by VESTA/XYZ round trips and display-only
    // rectangular boxes.
    bool SetFromVectors(const DVec3& aVec, const DVec3& bVec, const DVec3& cVec, std::string* error = nullptr);

    // Builds an orthogonal box with the given edge lengths.
    void SetOrthogonal(double a, double b, double c);

    bool IsOrthogonal(double tolerance = 1e-6) const;
    bool IsHexagonal(double tolerance = 1e-6) const;

    DVec3 ToCart(const DVec3& frac) const { return toCart * frac; }
    DVec3 ToFrac(const DVec3& cart) const { return toFrac * cart; }

    // Reciprocal lattice (columns are a*, b*, c* in the same frame).
    DMat3 Reciprocal() const;
    DVec3 ReciprocalVector(int axis) const;

    // Wraps a fractional coordinate into [0, 1) and reports the integer shift
    // that was removed.
    DVec3 WrapFractional(const DVec3& frac, IVec3* removedShift = nullptr) const;

    // Minimum-image displacement (to - from) in Cartesian space. Returns the
    // displacement and optionally the integer lattice shift applied to `to`.
    DVec3 MinimumImage(const DVec3& fromCart, const DVec3& toCart, IVec3* shift = nullptr) const;

    // All lattice shifts n with |toCart + n - fromCart| <= cutoff. The search is
    // exact for any (possibly triclinic) cell and bounded using reciprocal
    // vectors, so it is safe for very oblique cells.
    void EnumerateShifts(const DVec3& fromCart, const DVec3& toCart, double cutoff,
                         std::vector<IVec3>& outShifts) const;

    DVec3 Center() const { return toCart * DVec3(0.5, 0.5, 0.5); }
    std::array<DVec3, 8> Corners() const;
    std::array<DVec3, 3> EdgeVectors() const { return {av, bv, cv}; }

    // Length of the cell body diagonal, a useful scale for camera framing.
    double Diagonal() const { return Length(toCart * DVec3(1, 1, 1)); }
};


// Orders a pair of atom indices and normalizes the lattice shift so that the
// same periodic bond is never recorded twice. `a`/`b` are swapped if needed and
// the shift is negated accordingly.
void CanonicalBondOrder(int& a, int& b, IVec3& shift);

// Fractional distance between two fractional coordinates under the minimum
// image convention, returned in Cartesian 脜.
double PeriodicDistance(const Cell& cell, const DVec3& fracA, const DVec3& fracB);

}  // namespace cx

