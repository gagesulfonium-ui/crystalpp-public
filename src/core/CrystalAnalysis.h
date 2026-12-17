// crystal++ — professional crystallographic analysis engine:
//   * Powder X-ray Diffraction (PXRD) simulation with Cromer-Mann atomic form
//     factors, Lorentz-polarization correction and Pseudo-Voigt profile synthesis
//   * Radial Distribution Function g(r) and pair-distance histogram
//   * Miller lattice planes (hkl), d-spacing, interplanar angles, supercell
//     polygon clipping and crystallographic directions [uvw]
//   * Crystal system classification, packing fraction and IUPAC dihedral angle
#pragma once

#include "Cell.h"
#include "Math.h"
#include "Structure.h"

#include <cstdint>
#include <string>
#include <vector>

namespace cx {

// ------------------------------------------------------------------ Powder XRD
enum class XrdRadiation : int {
    CuKa = 0,         // 1.540598 A (standard laboratory diffractometer)
    MoKa = 1,         // 0.710730 A (high-Q / single-crystal lab source)
    CoKa = 2,         // 1.788970 A (Fe-rich minerals without fluorescence)
    CrKa = 3,         // 2.289700 A (high-resolution low-angle)
    Synchrotron = 4,  // 0.413280 A (~30 keV synchrotron)
};

double XrdWavelength(XrdRadiation radiation);
const char* XrdRadiationName(XrdRadiation radiation);

// Cromer-Mann atomic scattering factor f0(s) where s = sin(theta) / lambda (A^-1).
double AtomicFormFactor(int z, double s);

struct XrdParams {
    double wavelength = 1.540598;  // Angstroms (Cu K-alpha1)
    double twoThetaMin = 5.0;      // degrees
    double twoThetaMax = 90.0;     // degrees
    double profileStep = 0.10;     // degrees per profile sample
    double fwhm = 0.22;            // peak full-width at half-maximum (degrees)
    double eta = 0.45;             // Pseudo-Voigt Lorentzian mixing fraction [0..1]
    double defaultBiso = 0.50;     // default Debye-Waller B (A^2) when Uiso is absent
    double minRelativeIntensity = 0.15;  // threshold (%) for reported peaks
    int maxReflections = 200000;   // safety cap for giant unit cells
};

struct XrdPeak {
    int h = 0;
    int k = 0;
    int l = 0;
    int multiplicity = 0;
    double twoTheta = 0.0;       // degrees
    double dSpacing = 0.0;       // Angstroms
    double intensity = 0.0;      // relative intensity [0..100]
    double rawIntensity = 0.0;   // unnormalized intensity
    double structureFactor = 0.0;  // |F(hkl)|
};

struct XrdPattern {
    double wavelength = 1.540598;
    double twoThetaMin = 5.0;
    double twoThetaMax = 90.0;
    double profileStep = 0.10;
    std::vector<XrdPeak> peaks;       // sorted by ascending 2*theta
    std::vector<float> profile;       // continuous normalized intensity [0..100]
    int reflectionsTested = 0;
    bool truncated = false;
};

XrdPattern ComputePowderXrd(const Structure& structure, const XrdParams& params = {});
bool ExportXrdCsv(const XrdPattern& pattern, const std::wstring& path, std::string* error = nullptr);

// ------------------------------------------------------------------ RDF g(r)
struct RdfParams {
    double rMin = 0.5;
    double rMax = 8.0;
    int bins = 150;
    double sigma = 0.06;  // Gaussian broadening in Angstroms
};

struct RdfResult {
    double rMin = 0.5;
    double rMax = 8.0;
    std::vector<float> r;     // bin centres (Angstroms)
    std::vector<float> g;     // normalized g(r)
    float maxG = 1.0f;
    float firstPeakR = 0.0f;  // first coordination shell radius (Angstroms)
};

RdfResult ComputeRdf(const Structure& structure, const RdfParams& params = {});

// ------------------------------------------------------------------ Lattice planes & directions
struct LatticePlaneSpec {
    int h = 1;
    int k = 0;
    int l = 0;
    float offset = 0.5f;   // fractional offset d in h*x + k*y + l*z = d
    Color color = Color(0.24f, 0.72f, 0.86f, 0.34f);
    bool visible = true;
};

struct LatticePlaneMesh {
    std::vector<Vec3> polygon;  // CCW convex polygon vertices in centered world space
    Vec3 normal{0, 1, 0};       // unit normal in world space
    double dSpacing = 0.0;      // interplanar spacing d_hkl in Angstroms
    Color color{0.24f, 0.72f, 0.86f, 0.34f};
};

double InterplanarSpacing(const Cell& cell, int h, int k, int l);
double InterplanarAngleDegrees(const Cell& cell, int h1, int k1, int l1, int h2, int k2, int l2);
Vec3 PlaneNormalWorld(const Cell& cell, int h, int k, int l);
Vec3 DirectionWorld(const Cell& cell, int u, int v, int w);

// Clips the crystallographic plane h*x + k*y + l*z = offset against the
// [0, supercell.x] x [0, supercell.y] x [0, supercell.z] supercell block and
// returns the polygon in the renderer's block-centered world frame.
bool BuildLatticePlaneMesh(const Cell& cell, const IVec3& supercell, const LatticePlaneSpec& spec,
                           LatticePlaneMesh& out);

// Returns the world-space plane equation (nx, ny, nz, d) where dot(n, P) = d
// for the plane h*x + k*y + l*z = offset in the block-centered world frame.
Vec4 LatticePlaneWorldEquation(const Cell& cell, const IVec3& supercell, int h, int k, int l,
                               float offset);

// ------------------------------------------------------------------ Crystal metrics & geometry
struct CrystalMetrics {
    const char* systemEn = "Unknown";
    const char* systemZh = "未知";
    double densityGcm3 = 0.0;
    double packingFraction = 0.0;  // sum(vdW sphere volumes) / cell volume [0..1+]
    double voidFraction = 0.0;     // 1 - min(1, packingFraction)
    double molarMass = 0.0;        // cell mass in g/mol
};

CrystalMetrics ComputeCrystalMetrics(const Structure& structure);

// Signed IUPAC dihedral/torsion angle (A-B-C-D) in degrees in [-180, 180].
float ComputeDihedralDegrees(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d);

}  // namespace cx
