// crystal++ — periodic bond inference (implementation of Bonding.h).
//
// The search is organised as:
//   1. one fractional cell list (periodic cells) or Cartesian cell list
//      (non-periodic clusters) whose bucket thickness is derived from the
//      interplanar spacings 1/|b_i|, so a triclinic cell never expands into a
//      huge fractional box;
//   2. for every candidate pair a cheap, *exact* lower bound for the nearest
//      lattice image rejects far pairs before any shift is tested;
//   3. all shifts inside the radius window are tested explicitly (no
//      minimum-image shortcut that would miss long bonds);
//   4. canonical keys de-duplicate a periodic edge (including ±n self bonds);
//   5. valence saturation ranks by normalised length and keeps a symmetric
//      environment (ties at the cap boundary are all kept, so rock-salt like
//      six-fold coordination is never cut in half by an arbitrary tie break);
//      an atom stripped of every bond by the cap gets its shortest candidate
//      back, and cation-cation contacts are suppressed when anions are present
//      (a plain Cordero radius sum would otherwise bond K to K in KF);
//   6. optional N/O/F···H and N/O/F···N/O/F hydrogen bonds are appended with
//      order 0 and never take part in valence saturation.
#include "Bonding.h"

#include "ElementTable.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <unordered_set>
#include <utility>
#include <vector>

namespace cx {
namespace {

using Clock = std::chrono::steady_clock;

// Hard safety cap for the unit-cell table. Real crystals stay far below it.
constexpr size_t kMaxBonds = 2000000;
constexpr int kFractionalBucketCap = 64;
constexpr int kCartesianBucketCap = 96;

inline int ClampInt(int value, int lo, int hi) {
    return value < lo ? lo : (value > hi ? hi : value);
}

// |b_i| for a lattice axis (the interplanar spacing of the axis is 1/|b_i|).
inline double SafeReciprocalLength(const Cell& cell, int axis) {
    const double length = Length(cell.ReciprocalVector(axis));
    return length > 1e-12 ? length : 1e-12;
}

inline float ElementRadius(int z) {
    const ElementInfo& info = GetElement(z);
    float radius = info.covalentRadius;
    if (!(radius > 0.05f) || !std::isfinite(radius)) radius = 0.77f;
    return Clamp(radius, 0.20f, 2.60f);
}

// Effective ionic radii (Shannon, six-coordinate unless noted) for the most
// common cations in minerals. Used only as a second acceptance window for
// cation-anion contacts; covalent radii remain the primary model.
inline float CationRadius(int z) {
    switch (z) {
        case 3: return 0.76f;   // Li+
        case 4: return 0.45f;   // Be2+
        case 5: return 0.27f;   // B3+
        case 11: return 1.02f;  // Na+
        case 12: return 0.72f;  // Mg2+
        case 13: return 0.535f; // Al3+
        case 19: return 1.38f;  // K+
        case 20: return 1.00f;  // Ca2+
        case 21: return 0.745f; // Sc3+
        case 22: return 0.605f; // Ti4+
        case 23: return 0.64f;  // V3+
        case 24: return 0.615f; // Cr3+
        case 25: return 0.83f;  // Mn2+
        case 26: return 0.645f; // Fe3+
        case 27: return 0.745f; // Co2+
        case 28: return 0.69f;  // Ni2+
        case 29: return 0.73f;  // Cu2+
        case 30: return 0.74f;  // Zn2+
        case 31: return 0.62f;  // Ga3+
        case 32: return 0.73f;  // Ge4+
        case 37: return 1.52f;  // Rb+
        case 38: return 1.18f;  // Sr2+
        case 39: return 0.90f;  // Y3+
        case 40: return 0.72f;  // Zr4+
        case 41: return 0.64f;  // Nb5+
        case 42: return 0.65f;  // Mo4+
        case 44: return 0.62f;  // Ru
        case 45: return 0.665f; // Rh3+
        case 46: return 0.86f;  // Pd2+
        case 47: return 1.15f;  // Ag+
        case 48: return 0.95f;  // Cd2+
        case 49: return 0.80f;  // In3+
        case 50: return 0.69f;  // Sn4+
        case 51: return 0.76f;  // Sb3+
        case 52: return 0.56f;  // Te4+
        case 55: return 1.67f;  // Cs+
        case 56: return 1.35f;  // Ba2+
        case 57: return 1.032f; // La3+
        case 58: return 1.01f;  // Ce3+
        case 59: return 0.99f;  // Pr3+
        case 60: return 0.983f; // Nd3+
        case 62: return 0.958f; // Sm3+
        case 63: return 0.947f; // Eu3+
        case 64: return 0.938f; // Gd3+
        case 65: return 0.923f; // Tb3+
        case 66: return 0.912f; // Dy3+
        case 67: return 0.901f; // Ho3+
        case 68: return 0.890f; // Er3+
        case 69: return 0.880f; // Tm3+
        case 70: return 0.868f; // Yb3+
        case 71: return 0.861f; // Lu3+
        case 72: return 0.71f;  // Hf4+
        case 73: return 0.64f;  // Ta5+
        case 74: return 0.66f;  // W4+
        case 75: return 0.63f;  // Re
        case 76: return 0.63f;  // Os
        case 77: return 0.625f; // Ir
        case 78: return 0.625f; // Pt
        case 79: return 0.85f;  // Au3+
        case 80: return 1.02f;  // Hg2+
        case 81: return 1.50f;  // Tl+
        case 82: return 1.19f;  // Pb2+
        case 83: return 1.03f;  // Bi3+
        case 90: return 1.05f;  // Th4+
        case 92: return 1.00f;  // U4+
        default: return 0.0f;
    }
}

inline float AnionRadius(int z) {
    switch (z) {
        case 7: return 1.46f;   // N3-
        case 8: return 1.40f;   // O2-
        case 9: return 1.33f;   // F-
        case 15: return 2.12f;  // P3-
        case 16: return 1.84f;  // S2-
        case 17: return 1.81f;  // Cl-
        case 34: return 1.98f;  // Se2-
        case 35: return 1.96f;  // Br-
        case 53: return 2.20f;  // I-
        default: return 0.0f;
    }
}

inline bool IsIonicPair(int zi, int zj, double& radiusSum) {
    const float ri = CationRadius(zi);
    const float rj = CationRadius(zj);
    const float ai = AnionRadius(zi);
    const float aj = AnionRadius(zj);
    if (ri > 0.0f && aj > 0.0f) {
        radiusSum = static_cast<double>(ri) + static_cast<double>(aj);
        return true;
    }
    if (rj > 0.0f && ai > 0.0f) {
        radiusSum = static_cast<double>(rj) + static_cast<double>(ai);
        return true;
    }
    return false;
}

inline bool IsMetalLike(int z) {
    if (z == 1) return false;
    const ElementInfo& info = GetElement(z);
    return info.electronegativity > 0.0f && info.electronegativity < 2.0f;
}

// Oxyanion formers: S/P/C/N/B/Si/As/Se. A centre bonded to two or more oxygen
// atoms does not bond directly to metals in the structures this studio targets.
inline bool IsOxyanionFormer(int z) {
    switch (z) {
        case 5: case 6: case 7: case 14: case 15: case 16: case 33: case 34:
            return true;
        default:
            return false;
    }
}
inline bool IsHydrogenBondAcceptor(int z) { return z == 7 || z == 8 || z == 9; }

// Alkali and alkaline-earth cations are surrounded by anions in the structures
// this studio targets. Their Cordero radii are large, so a plain radius sum
// would turn every cation-cation contact into a bond (KF, periclase, barite).
// The reference engine expressed the same insight with a zero pair cutoff; the
// engine only applies it when an anion is actually present so a genuine alkali
// metal crystal still keeps its metallic contacts.
inline bool IsIonicCation(int z) {
    switch (z) {
        case 3: case 11: case 19: case 37: case 55: case 87:  // alkali
        case 4: case 12: case 20: case 38: case 56: case 88:  // alkaline earth
            return true;
        default:
            return false;
    }
}

inline bool IsAnion(int z) {
    switch (z) {
        case 7: case 8: case 9: case 15: case 16: case 17: case 34: case 35: case 53:
            return true;
        default:
            return false;
    }
}

struct BondKey {
    int a = 0;
    int b = 0;
    int nx = 0;
    int ny = 0;
    int nz = 0;
    bool operator==(const BondKey& o) const {
        return a == o.a && b == o.b && nx == o.nx && ny == o.ny && nz == o.nz;
    }
};

struct BondKeyHash {
    size_t operator()(const BondKey& key) const noexcept {
        uint64_t h = static_cast<uint64_t>(static_cast<uint32_t>(key.a)) * 0x9E3779B97F4A7C15ull;
        h ^= static_cast<uint64_t>(static_cast<uint32_t>(key.b)) * 0xC2B2AE3D27D4EB4Full;
        h ^= static_cast<uint64_t>(static_cast<uint32_t>(key.nx)) * 0x165667B19E3779F9ull;
        h ^= static_cast<uint64_t>(static_cast<uint32_t>(key.ny)) * 0x27D4EB2F165667C5ull;
        h ^= static_cast<uint64_t>(static_cast<uint32_t>(key.nz)) * 0x85EBCA77C2B2AE63ull;
        h ^= h >> 31;
        return static_cast<size_t>(h);
    }
};

// Rounds a coordinate into [0, 1) without ever producing 1.0 for values that
// only round up to an integer.
inline double WrapFrac01(double value) {
    const double wrapped = value - std::floor(value);
    if (wrapped >= 1.0) return 0.0;
    if (wrapped < 0.0) return 0.0;
    return wrapped;
}

}  // namespace

// ---------------------------------------------------------------- element caps
// Typical maximum coordination used by the valence saturation pass. The values
// are deliberately generous: the cap only exists to remove implausible long
// contacts, so a table entry that is too small is far worse than one that is
// too large. 0 disables the cap (noble gases); the caller substitutes 12.
int MaxCoordinationForElement(int z) {
    if (z < 1 || z > 118) return 4;  // unknown element: harmless fallback
    switch (z) {
        case 1: return 1;    // H
        case 5: return 4;    // B
        case 6: return 4;    // C
        case 7: return 4;    // N
        case 8: return 4;    // O
        case 9: return 2;    // F
        case 13: return 6;   // Al
        case 14: return 4;   // Si
        case 15: return 6;   // P
        case 16: return 6;   // S
        case 17: return 6;   // Cl (ionic chlorides are six-coordinate, e.g. NaCl)
        case 31: return 6;   // Ga
        case 32: return 4;   // Ge
        case 33: return 6;   // As
        case 34: return 6;   // Se
        case 35: return 3;   // Br
        case 49: return 6;   // In
        case 50: return 6;   // Sn
        case 51: return 6;   // Sb
        case 52: return 6;   // Te
        case 53: return 3;   // I
        case 81: return 6;   // Tl
        case 82: return 12;  // Pb (anglesite/barite-group is 12-coordinate)
        case 83: return 6;   // Bi
        case 84: return 6;   // Po
        case 85: return 1;   // At
        default: break;
    }
    // Noble gases: no chemistry in this model.
    if (z == 2 || z == 10 || z == 18 || z == 36 || z == 54 || z == 86 || z == 118) return 0;
    // Alkali and alkaline-earth metals.
    if (z == 3 || z == 11 || z == 19 || z == 37 || z == 55 || z == 87) return 8;
    if (z == 4 || z == 12) return 6;                 // Be, Mg
    if (z == 20) return 10;                          // Ca
    if (z == 38) return 12;                          // Sr
    if (z == 56 || z == 88) return 12;               // Ba, Ra
    // Transition metals, lanthanides and actinides (3d/4d/5d + 4f/5f blocks).
    if ((z >= 21 && z <= 30) || (z >= 39 && z <= 48) || (z >= 57 && z <= 80) ||
        (z >= 89 && z <= 112)) {
        return 12;
    }
    return 6;
}

// ---------------------------------------------------------------- inference
std::vector<Bond> BuildPeriodicBonds(const Structure& structure, const BondingOptions& options,
                                     BondingReport* report) {
    const Clock::time_point startTime = Clock::now();
    BondingReport scratch;
    BondingReport& rep = report ? *report : scratch;
    rep = BondingReport{};
    std::vector<Bond> bonds;

    const int atomCount = static_cast<int>(structure.atoms.size());
    if (atomCount <= 0) {
        rep.elapsedMs = 0.0;
        rep.summary = "0 bonds · 0 capped · 0.00 ms";
        return bonds;
    }

    const float tolerance = Clamp(options.tolerance, 0.6f, 3.0f);
    const float minFactor = Clamp(options.minFactor, 0.0f, tolerance * 0.98f);
    const int extraCoordination = Clamp(options.extraCoordination, 0, 8);

    std::vector<int> zs(static_cast<size_t>(atomCount));
    std::vector<float> radius(static_cast<size_t>(atomCount));
    float maxRadius = 0.0f;
    float maxCationRadius = 0.0f;
    float maxAnionRadius = 0.0f;
    for (int i = 0; i < atomCount; ++i) {
        zs[i] = structure.atoms[i].z;
        radius[i] = ElementRadius(zs[i]);
        maxRadius = std::max(maxRadius, radius[i]);
        maxCationRadius = std::max(maxCationRadius, CationRadius(zs[i]));
        maxAnionRadius = std::max(maxAnionRadius, AnionRadius(zs[i]));
    }
    double maxCutoff = 2.0 * static_cast<double>(tolerance) * static_cast<double>(maxRadius);
    if (maxCationRadius > 0.0f && maxAnionRadius > 0.0f) {
        const double ionicMax =
            static_cast<double>(tolerance) * (static_cast<double>(maxCationRadius) + static_cast<double>(maxAnionRadius)) +
            0.28;
        maxCutoff = std::max(maxCutoff, ionicMax);
    }
    if (!(maxCutoff > 0.2)) {
        rep.elapsedMs = 0.0;
        rep.summary = "0 bonds · 0 capped · 0.00 ms";
        return bonds;
    }

    const Cell& cell = structure.cell;
    const bool periodic = cell.valid && cell.volume > 1e-8 &&
                          (structure.periodic || structure.symmetryExpanded ||
                           structure.spaceGroupNumber > 0);

    std::vector<DVec3> frac(static_cast<size_t>(atomCount));
    std::vector<DVec3> cart(static_cast<size_t>(atomCount));
    for (int i = 0; i < atomCount; ++i) {
        const Atom& atom = structure.atoms[i];
        frac[i] = atom.frac;
        cart[i] = periodic ? cell.ToCart(atom.frac) : atom.cart;
    }

    DVec3 av = periodic ? cell.av : DVec3(0.0, 0.0, 0.0);
    DVec3 bv = periodic ? cell.bv : DVec3(0.0, 0.0, 0.0);
    DVec3 cv = periodic ? cell.cv : DVec3(0.0, 0.0, 0.0);
    DVec3 recip[3] = {DVec3(0, 0, 0), DVec3(0, 0, 0), DVec3(0, 0, 0)};
    double recipLen[3] = {1.0, 1.0, 1.0};
    if (periodic) {
        for (int k = 0; k < 3; ++k) {
            recip[k] = cell.ReciprocalVector(k);
            recipLen[k] = SafeReciprocalLength(cell, k);
        }
    }

    // ---------------------------------------------------------- disorder
    bool anyDisorder = false;
    if (options.respectDisorder) {
        for (const AtomSite& site : structure.sites) {
            if (!site.disorderGroup.empty() && site.disorderGroup != "." && site.disorderGroup != "?") {
                anyDisorder = true;
                break;
            }
        }
    }
    const int siteCount = static_cast<int>(structure.sites.size());
    auto disordered = [&](int i, int j) -> bool {
        if (!anyDisorder || i == j) return false;
        const int siteA = structure.atoms[i].site;
        const int siteB = structure.atoms[j].site;
        if (siteA < 0 || siteB < 0 || siteA >= siteCount || siteB >= siteCount) return false;
        return SitesAreDisordered(structure.sites[siteA], structure.sites[siteB]);
    };

    bool hasAnion = false;
    for (int i = 0; i < atomCount; ++i) {
        if (IsAnion(zs[i])) {
            hasAnion = true;
            break;
        }
    }

    // ---------------------------------------------------------- grid state
    bool haveGrid = false;
    int bins[3] = {1, 1, 1};
    size_t totalBins = 1;
    std::vector<int> atomBucket(static_cast<size_t>(atomCount), 0);
    std::vector<int> bucketStart;   // totalBins + 1 entries
    std::vector<int> bucketAtoms;   // atomCount entries
    std::vector<int> pairOffsets[3];
    std::vector<int> queryOffsets[3];
    DVec3 cartLo(0.0, 0.0, 0.0);
    double cartStep[3] = {1.0, 1.0, 1.0};

    if (periodic) {
        int maxAxis = static_cast<int>(std::cbrt(static_cast<double>(atomCount) * 8.0));
        maxAxis = ClampInt(maxAxis, 8, kFractionalBucketCap);
        for (int k = 0; k < 3; ++k) {
            const double spacing = 1.0 / recipLen[k];
            bins[k] = ClampInt(static_cast<int>(std::floor(spacing / maxCutoff)), 1, maxAxis);
        }
        const size_t bx = static_cast<size_t>(bins[0]);
        const size_t by = static_cast<size_t>(bins[1]);
        const size_t bz = static_cast<size_t>(bins[2]);
        totalBins = bx * by * bz;
        bucketStart.assign(totalBins + 1, 0);
        for (int i = 0; i < atomCount; ++i) {
            const int x = ClampInt(static_cast<int>(WrapFrac01(frac[i].x) * bins[0]), 0, bins[0] - 1);
            const int y = ClampInt(static_cast<int>(WrapFrac01(frac[i].y) * bins[1]), 0, bins[1] - 1);
            const int z = ClampInt(static_cast<int>(WrapFrac01(frac[i].z) * bins[2]), 0, bins[2] - 1);
            const int bucket = (z * bins[1] + y) * bins[0] + x;
            atomBucket[i] = bucket;
            ++bucketStart[static_cast<size_t>(bucket) + 1];
        }
        for (size_t b = 0; b < totalBins; ++b) bucketStart[b + 1] += bucketStart[b];
        bucketAtoms.resize(static_cast<size_t>(atomCount));
        std::vector<int> cursor(bucketStart.begin(), bucketStart.begin() + static_cast<std::ptrdiff_t>(totalBins));
        for (int i = 0; i < atomCount; ++i) {
            const int bucket = atomBucket[i];
            bucketAtoms[static_cast<size_t>(cursor[static_cast<size_t>(bucket)]++)] = i;
        }
        haveGrid = true;
    } else {
        DVec3 lo(std::numeric_limits<double>::max(), std::numeric_limits<double>::max(),
                 std::numeric_limits<double>::max());
        DVec3 hi(-std::numeric_limits<double>::max(), -std::numeric_limits<double>::max(),
                 -std::numeric_limits<double>::max());
        for (int i = 0; i < atomCount; ++i) {
            lo.x = std::min(lo.x, cart[i].x);
            lo.y = std::min(lo.y, cart[i].y);
            lo.z = std::min(lo.z, cart[i].z);
            hi.x = std::max(hi.x, cart[i].x);
            hi.y = std::max(hi.y, cart[i].y);
            hi.z = std::max(hi.z, cart[i].z);
        }
        cartLo = lo;
        const double cellSize = std::max(0.5, maxCutoff);
        for (int k = 0; k < 3; ++k) {
            const double extent = std::max(0.0, hi[k] - lo[k]);
            bins[k] = ClampInt(static_cast<int>(std::ceil(extent / cellSize)), 1, kCartesianBucketCap);
            cartStep[k] = extent > 1e-9 ? extent / bins[k] : 1.0;
        }
        const size_t bxs = static_cast<size_t>(bins[0]);
        const size_t bys = static_cast<size_t>(bins[1]);
        const size_t bzs = static_cast<size_t>(bins[2]);
        totalBins = bxs * bys * bzs;
        bucketStart.assign(totalBins + 1, 0);
        for (int i = 0; i < atomCount; ++i) {
            int bucketCoord[3];
            for (int k = 0; k < 3; ++k) {
                bucketCoord[k] = ClampInt(
                    static_cast<int>(std::floor((cart[i][k] - cartLo[k]) / cartStep[k])), 0, bins[k] - 1);
            }
            const int bucket =
                (bucketCoord[2] * bins[1] + bucketCoord[1]) * bins[0] + bucketCoord[0];
            atomBucket[i] = bucket;
            ++bucketStart[static_cast<size_t>(bucket) + 1];
        }
        for (size_t b = 0; b < totalBins; ++b) bucketStart[b + 1] += bucketStart[b];
        bucketAtoms.resize(static_cast<size_t>(atomCount));
        std::vector<int> cursor(bucketStart.begin(), bucketStart.begin() + static_cast<std::ptrdiff_t>(totalBins));
        for (int i = 0; i < atomCount; ++i) {
            const int bucket = atomBucket[i];
            bucketAtoms[static_cast<size_t>(cursor[static_cast<size_t>(bucket)]++)] = i;
        }
        haveGrid = true;
    }

    // Bucket offsets covering every image within `radius` of a bucket centre.
    // Periodic cells may visit every bucket once (wrap-around makes a full
    // sweep safe); a Cartesian cluster must use signed offsets because the
    // target range is clipped instead of wrapped.
    auto fillOffsets = [&](std::vector<int> offsets[3], double radius) {
        for (int k = 0; k < 3; ++k) {
            offsets[k].clear();
            const int axisBins = bins[k];
            if (axisBins <= 1) {
                offsets[k].push_back(0);
                continue;
            }
            if (!periodic) {
                const double span = radius / cartStep[k];
                int expand = static_cast<int>(std::ceil(span));
                if (expand < 1) expand = 1;
                if (expand > axisBins) expand = axisBins;
                offsets[k].reserve(static_cast<size_t>(2 * expand + 1));
                for (int v = -expand; v <= expand; ++v) offsets[k].push_back(v);
                continue;
            }
            // Fractional motion per unit of Cartesian radius is 1/spacing.
            const double span = radius * recipLen[k] * static_cast<double>(axisBins);
            int expand = static_cast<int>(std::ceil(span));
            if (expand < 1) expand = 1;
            if (2 * expand + 1 >= axisBins) {
                offsets[k].reserve(static_cast<size_t>(axisBins));
                for (int v = 0; v < axisBins; ++v) offsets[k].push_back(v);
            } else {
                offsets[k].reserve(static_cast<size_t>(2 * expand + 1));
                for (int v = -expand; v <= expand; ++v) offsets[k].push_back(v);
            }
        }
    };
    if (haveGrid) fillOffsets(pairOffsets, maxCutoff);

    auto wrapIndex = [](int value, int count) {
        const int m = value % count;
        return m < 0 ? m + count : m;
    };

    // ---------------------------------------------------------- add bonds
    std::unordered_set<BondKey, BondKeyHash> seen;
    seen.reserve(static_cast<size_t>(atomCount) * 2 + 16);
    auto acceptBond = [&](int i, int j, int nx, int ny, int nz, double distance) {
        int a = i;
        int b = j;
        IVec3 shift(nx, ny, nz);
        CanonicalBondOrder(a, b, shift);
        const BondKey key{a, b, shift.x, shift.y, shift.z};
        if (!seen.insert(key).second) return;
        if (bonds.size() >= kMaxBonds) return;
        Bond bond;
        bond.a = a;
        bond.b = b;
        bond.shift = shift;
        bond.length = static_cast<float>(distance);
        bond.order = 1;
        bond.flags = (shift.x != 0 || shift.y != 0 || shift.z != 0) ? kBondFlagImage : 0;
        bonds.push_back(bond);
    };

    // ---------------------------------------------------------- pair filter
    auto processPair = [&](int i, int j) {
        const double radiusSum = static_cast<double>(radius[i]) + static_cast<double>(radius[j]);
        double maxCut = static_cast<double>(tolerance) * radiusSum;
        const double minCut = static_cast<double>(minFactor) * radiusSum;
        // Effective ionic radii give a wider, chemically meaningful window for
        // cation-anion contacts (Pb-O, Ba-O, ...) without loosening metal-metal
        // contacts. The +0.28 A allowance covers typical bond-length spread.
        double ionicSum = 0.0;
        if (IsIonicPair(zs[i], zs[j], ionicSum)) {
            maxCut = std::max(maxCut, static_cast<double>(tolerance) * ionicSum + 0.28);
        }
        if (!(maxCut > 0.25)) return;
        if (disordered(i, j)) {
            ++rep.rejectedDisorder;
            return;
        }
        if (hasAnion && IsMetalLike(zs[i]) && IsMetalLike(zs[j])) {
            ++rep.rejectedLong;
            return;
        }
        const DVec3 delta = cart[j] - cart[i];
        if (!periodic) {
            const double d2 = LengthSq(delta);
            ++rep.candidates;
            if (d2 > maxCut * maxCut) {
                ++rep.rejectedLong;
                return;
            }
            if (d2 < minCut * minCut) {
                ++rep.rejectedShort;
                return;
            }
            acceptBond(i, j, 0, 0, 0, std::sqrt(d2));
            return;
        }

        // Exact lower bound for the distance to the nearest lattice image:
        // the projection on reciprocal direction k is (df_k + n_k)/|b_k|, so
        // the length is at least dist(df_k, Z)/|b_k| for every axis.
        const DVec3 df = frac[j] - frac[i];
        double lowerBound = 0.0;
        for (int k = 0; k < 3; ++k) {
            const double nearest = df[k] - std::round(df[k]);
            lowerBound = std::max(lowerBound, std::fabs(nearest) / recipLen[k]);
        }
        if (lowerBound > maxCut) {
            ++rep.candidates;
            ++rep.rejectedLong;
            return;
        }
        ++rep.candidates;

        int lo[3];
        int hi[3];
        for (int k = 0; k < 3; ++k) {
            const double centre = -Dot(recip[k], delta);
            const double halfWidth = (maxCut + 1e-9) * recipLen[k] + 1e-9;
            lo[k] = static_cast<int>(Clamp(std::ceil(centre - halfWidth), -10000.0, 10000.0));
            hi[k] = static_cast<int>(Clamp(std::floor(centre + halfWidth), -10000.0, 10000.0));
        }
        const double maxSq = maxCut * maxCut;
        const double minSq = minCut * minCut;
        for (int nz = lo[2]; nz <= hi[2]; ++nz) {
            const DVec3 baseZ = cv * static_cast<double>(nz);
            for (int ny = lo[1]; ny <= hi[1]; ++ny) {
                const DVec3 baseYZ = baseZ + bv * static_cast<double>(ny);
                for (int nx = lo[0]; nx <= hi[0]; ++nx) {
                    if (i == j && nx == 0 && ny == 0 && nz == 0) continue;
                    const DVec3 shifted = delta + av * static_cast<double>(nx) + baseYZ;
                    const double d2 = LengthSq(shifted);
                    if (d2 > maxSq) {
                        ++rep.rejectedLong;
                        continue;
                    }
                    if (d2 < minSq) {
                        ++rep.rejectedShort;
                        continue;
                    }
                    acceptBond(i, j, nx, ny, nz, std::sqrt(d2));
                }
            }
        }
    };

    // ---------------------------------------------------------- pair search
    if (haveGrid) {
        for (int i = 0; i < atomCount; ++i) {
            const int bucket = atomBucket[i];
            const int bx = bucket % bins[0];
            const int by = (bucket / bins[0]) % bins[1];
            const int bz = bucket / (bins[0] * bins[1]);
            for (int oz : pairOffsets[2]) {
                const int tz = periodic ? wrapIndex(bz + oz, bins[2]) : bz + oz;
                if (tz < 0 || tz >= bins[2]) continue;
                for (int oy : pairOffsets[1]) {
                    const int ty = periodic ? wrapIndex(by + oy, bins[1]) : by + oy;
                    if (ty < 0 || ty >= bins[1]) continue;
                    for (int ox : pairOffsets[0]) {
                        const int tx = periodic ? wrapIndex(bx + ox, bins[0]) : bx + ox;
                        if (tx < 0 || tx >= bins[0]) continue;
                        const int target = (tz * bins[1] + ty) * bins[0] + tx;
                        const int end = bucketStart[static_cast<size_t>(target) + 1];
                        for (int slot = bucketStart[static_cast<size_t>(target)]; slot < end; ++slot) {
                            const int j = bucketAtoms[static_cast<size_t>(slot)];
                            if (j <= i) continue;
                            processPair(i, j);
                        }
                    }
                }
            }
            // Self-image bonds (one periodic edge per ±n pair).
            if (periodic) processPair(i, i);
        }
    }

    // ---------------------------------------------------------- oxyanion cleanup
    // Sulfate/carbonate/phosphate/silicate centres are bonded through oxygen.
    // Candidate bonds between such a centre and a metal are artifacts of the
    // radius model (e.g. S-Sr at 3.4 A) and are removed here.
    if (!bonds.empty()) {
        std::vector<int> oxygenNeighbours(static_cast<size_t>(atomCount), 0);
        for (const Bond& bond : bonds) {
            if (bond.a >= 0 && zs[static_cast<size_t>(bond.a)] == 8) ++oxygenNeighbours[static_cast<size_t>(bond.b)];
            if (bond.b >= 0 && zs[static_cast<size_t>(bond.b)] == 8) ++oxygenNeighbours[static_cast<size_t>(bond.a)];
        }
        std::vector<uint8_t> oxyanionCentre(static_cast<size_t>(atomCount), 0);
        bool anyCentre = false;
        for (int i = 0; i < atomCount; ++i) {
            if (IsOxyanionFormer(zs[i]) && oxygenNeighbours[static_cast<size_t>(i)] >= 2) {
                oxyanionCentre[static_cast<size_t>(i)] = 1;
                anyCentre = true;
            }
        }
        if (anyCentre) {
            std::vector<Bond> kept;
            kept.reserve(bonds.size());
            for (const Bond& bond : bonds) {
                const int otherA = bond.b;
                const int otherB = bond.a;
                const bool centreA = oxyanionCentre[static_cast<size_t>(bond.a)] != 0;
                const bool centreB = oxyanionCentre[static_cast<size_t>(bond.b)] != 0;
                const auto isMetalPartner = [](int z) {
                    return !IsOxyanionFormer(z) && (IsMetalLike(z) || IsIonicCation(z) || CationRadius(z) > 0.0f);
                };
                const bool dropA = centreA && isMetalPartner(zs[static_cast<size_t>(otherA)]);
                const bool dropB = centreB && isMetalPartner(zs[static_cast<size_t>(otherB)]);
                if (dropA || dropB) {
                    ++rep.rejectedLong;
                    continue;
                }
                kept.push_back(bond);
            }
            bonds = std::move(kept);
        }
    }

    // ---------------------------------------------------------- saturation
    // A kept bond is flagged kBondFlagValenceCapped when one of its atoms had
    // longer candidates dropped by the coordination cap (the bond survived
    // saturation pressure); the dropped contacts themselves are not stored.
    if (options.valenceSaturation && !bonds.empty()) {
        const int bondCount = static_cast<int>(bonds.size());
        std::vector<int> degree(static_cast<size_t>(atomCount) + 1, 0);
        for (const Bond& bond : bonds) {
            ++degree[static_cast<size_t>(bond.a)];
            ++degree[static_cast<size_t>(bond.b)];
        }
        std::vector<int> offset(static_cast<size_t>(atomCount) + 1, 0);
        for (int i = 0; i < atomCount; ++i) offset[static_cast<size_t>(i) + 1] = offset[static_cast<size_t>(i)] + degree[static_cast<size_t>(i)];
        std::vector<int> adjacency(static_cast<size_t>(offset[static_cast<size_t>(atomCount)]), 0);
        std::vector<int> cursor(offset.begin(), offset.end() - 1);
        for (int k = 0; k < bondCount; ++k) {
            const Bond& bond = bonds[static_cast<size_t>(k)];
            adjacency[static_cast<size_t>(cursor[static_cast<size_t>(bond.a)]++)] = k;
            adjacency[static_cast<size_t>(cursor[static_cast<size_t>(bond.b)]++)] = k;
        }
        std::vector<uint8_t> capped(static_cast<size_t>(atomCount), 0);
        std::vector<uint8_t> drop(static_cast<size_t>(bondCount), 0);
        std::vector<std::pair<float, int>> ranked;
        for (int i = 0; i < atomCount; ++i) {
            const int begin = offset[static_cast<size_t>(i)];
            const int end = offset[static_cast<size_t>(i) + 1];
            const int count = end - begin;
            const int table = MaxCoordinationForElement(zs[i]);
            const int cap = (table > 0 ? table : 12) + extraCoordination;
            if (count <= cap) continue;
            ranked.clear();
            ranked.reserve(static_cast<size_t>(count));
            for (int slot = begin; slot < end; ++slot) {
                const int index = adjacency[static_cast<size_t>(slot)];
                const Bond& bond = bonds[static_cast<size_t>(index)];
                const double sum = static_cast<double>(radius[bond.a]) + static_cast<double>(radius[bond.b]);
                const float normalised = sum > 1e-4 ? static_cast<float>(bond.length / sum) : 1e9f;
                ranked.emplace_back(normalised, index);
            }
            std::sort(ranked.begin(), ranked.end(),
                      [](const std::pair<float, int>& lhs, const std::pair<float, int>& rhs) {
                          if (lhs.first != rhs.first) return lhs.first < rhs.first;
                          return lhs.second < rhs.second;
                      });
            capped[static_cast<size_t>(i)] = 1;
            // Keep every bond tied with the last bond under the cap so a
            // symmetric coordination shell is never broken artificially.
            const float limit = ranked[static_cast<size_t>(cap - 1)].first + 1e-4f;
            for (int k = cap; k < count; ++k) {
                if (ranked[static_cast<size_t>(k)].first <= limit) continue;
                drop[static_cast<size_t>(ranked[static_cast<size_t>(k)].second)] = 1;
            }
        }
        // Capping must never leave an atom without a bond: an isolated sphere
        // inside an ionic crystal is always a display bug, so the shortest
        // candidate is restored for every atom the cap would have stripped.
        {
            std::vector<int> kept(static_cast<size_t>(atomCount), 0);
            for (int k = 0; k < bondCount; ++k) {
                if (drop[static_cast<size_t>(k)]) continue;
                ++kept[static_cast<size_t>(bonds[static_cast<size_t>(k)].a)];
                if (bonds[static_cast<size_t>(k)].b != bonds[static_cast<size_t>(k)].a) {
                    ++kept[static_cast<size_t>(bonds[static_cast<size_t>(k)].b)];
                }
            }
            auto normalised = [&](int index) {
                const Bond& bond = bonds[static_cast<size_t>(index)];
                const double sum = static_cast<double>(radius[static_cast<size_t>(bond.a)]) +
                                   static_cast<double>(radius[static_cast<size_t>(bond.b)]);
                return sum > 1e-4 ? static_cast<float>(static_cast<double>(bond.length) / sum) : 1e9f;
            };
            for (int i = 0; i < atomCount; ++i) {
                if (kept[static_cast<size_t>(i)] > 0) continue;
                const int begin = offset[static_cast<size_t>(i)];
                const int end = offset[static_cast<size_t>(i) + 1];
                int best = -1;
                float bestKey = 1e9f;
                for (int slot = begin; slot < end; ++slot) {
                    const int index = adjacency[static_cast<size_t>(slot)];
                    const float key = normalised(index);
                    if (key < bestKey) {
                        bestKey = key;
                        best = index;
                    }
                }
                if (best < 0 || !drop[static_cast<size_t>(best)]) continue;
                drop[static_cast<size_t>(best)] = 0;
                ++kept[static_cast<size_t>(bonds[static_cast<size_t>(best)].a)];
                if (bonds[static_cast<size_t>(best)].b != bonds[static_cast<size_t>(best)].a) {
                    ++kept[static_cast<size_t>(bonds[static_cast<size_t>(best)].b)];
                }
            }
        }
        int write = 0;
        for (int k = 0; k < bondCount; ++k) {
            if (drop[static_cast<size_t>(k)]) {
                ++rep.cappedByValence;
                continue;
            }
            bonds[static_cast<size_t>(write++)] = bonds[static_cast<size_t>(k)];
        }
        bonds.resize(static_cast<size_t>(write));
        if (rep.cappedByValence > 0) {
            for (Bond& bond : bonds) {
                if (capped[static_cast<size_t>(bond.a)] || capped[static_cast<size_t>(bond.b)]) {
                    bond.flags |= kBondFlagValenceCapped;
                }
            }
        }
    }

    // ---------------------------------------------------------- hydrogen bonds
    if (options.includeHydrogenBonds) {
        const double hMin = static_cast<double>(std::max(0.0f, std::min(options.hBondMin, options.hBondMax)));
        const double hMax = static_cast<double>(std::max(options.hBondMin, options.hBondMax));
        if (hMax > hMin + 1e-3) {
            std::unordered_set<BondKey, BondKeyHash> covalentKeys;
            covalentKeys.reserve(bonds.size() * 2 + 16);
            for (const Bond& bond : bonds) {
                covalentKeys.insert(BondKey{bond.a, bond.b, bond.shift.x, bond.shift.y, bond.shift.z});
            }
            std::unordered_set<BondKey, BondKeyHash> hydrogenKeys;
            hydrogenKeys.reserve(64);
            auto addHydrogenBond = [&](int i, int j, int nx, int ny, int nz, double distance) {
                int a = i;
                int b = j;
                IVec3 shift(nx, ny, nz);
                CanonicalBondOrder(a, b, shift);
                const BondKey key{a, b, shift.x, shift.y, shift.z};
                if (covalentKeys.find(key) != covalentKeys.end()) return;
                if (!hydrogenKeys.insert(key).second) return;
                if (bonds.size() >= kMaxBonds) return;
                Bond bond;
                bond.a = a;
                bond.b = b;
                bond.shift = shift;
                bond.length = static_cast<float>(distance);
                bond.order = 0;
                bond.flags = kBondFlagHydrogen |
                             ((shift.x != 0 || shift.y != 0 || shift.z != 0) ? kBondFlagImage : 0);
                bonds.push_back(bond);
                ++rep.hydrogenBonds;
            };
            auto enumerateWindowRange = [&](int i, int j, double minDist, double maxDist, auto&& emit) {
                if (disordered(i, j)) return;
                if (!periodic) {
                    const double d2 = LengthSq(cart[j] - cart[i]);
                    if (d2 < minDist * minDist || d2 > maxDist * maxDist) return;
                    emit(i, j, 0, 0, 0, std::sqrt(d2));
                    return;
                }
                const DVec3 delta = cart[j] - cart[i];
                const DVec3 df = frac[j] - frac[i];
                double lowerBound = 0.0;
                for (int k = 0; k < 3; ++k) {
                    const double nearest = df[k] - std::round(df[k]);
                    lowerBound = std::max(lowerBound, std::fabs(nearest) / recipLen[k]);
                }
                if (lowerBound > maxDist) return;
                int lo[3];
                int hi[3];
                for (int k = 0; k < 3; ++k) {
                    const double centre = -Dot(recip[k], delta);
                    const double halfWidth = (maxDist + 1e-9) * recipLen[k] + 1e-9;
                    lo[k] = static_cast<int>(Clamp(std::ceil(centre - halfWidth), -10000.0, 10000.0));
                    hi[k] = static_cast<int>(Clamp(std::floor(centre + halfWidth), -10000.0, 10000.0));
                }
                for (int nz = lo[2]; nz <= hi[2]; ++nz) {
                    const DVec3 baseZ = cv * static_cast<double>(nz);
                    for (int ny = lo[1]; ny <= hi[1]; ++ny) {
                        const DVec3 baseYZ = baseZ + bv * static_cast<double>(ny);
                        for (int nx = lo[0]; nx <= hi[0]; ++nx) {
                            if (i == j && nx == 0 && ny == 0 && nz == 0) continue;
                            const DVec3 shifted = delta + av * static_cast<double>(nx) + baseYZ;
                            const double d2 = LengthSq(shifted);
                            if (d2 < minDist * minDist || d2 > maxDist * maxDist) continue;
                            emit(i, j, nx, ny, nz, std::sqrt(d2));
                        }
                    }
                }
            };

            if (haveGrid) fillOffsets(queryOffsets, hMax);
            auto visitNeighbors = [&](int centreIndex, auto&& visit) {
                if (!haveGrid) {
                    for (int j = 0; j < atomCount; ++j) visit(j);
                    return;
                }
                const int bucket = atomBucket[static_cast<size_t>(centreIndex)];
                const int bx = bucket % bins[0];
                const int by = (bucket / bins[0]) % bins[1];
                const int bz = bucket / (bins[0] * bins[1]);
                for (int oz : queryOffsets[2]) {
                    const int tz = periodic ? wrapIndex(bz + oz, bins[2]) : bz + oz;
                    if (tz < 0 || tz >= bins[2]) continue;
                    for (int oy : queryOffsets[1]) {
                        const int ty = periodic ? wrapIndex(by + oy, bins[1]) : by + oy;
                        if (ty < 0 || ty >= bins[1]) continue;
                        for (int ox : queryOffsets[0]) {
                            const int tx = periodic ? wrapIndex(bx + ox, bins[0]) : bx + ox;
                            if (tx < 0 || tx >= bins[0]) continue;
                            const int target = (tz * bins[1] + ty) * bins[0] + tx;
                            const int end = bucketStart[static_cast<size_t>(target) + 1];
                            for (int slot = bucketStart[static_cast<size_t>(target)]; slot < end; ++slot) {
                                visit(bucketAtoms[static_cast<size_t>(slot)]);
                            }
                        }
                    }
                }
            };

            bool anyHydrogen = false;
            for (int i = 0; i < atomCount; ++i) {
                if (zs[i] == 1) {
                    anyHydrogen = true;
                    break;
                }
            }
            if (anyHydrogen) {
                // D–H···A: the covalent partner of H is the donor; H···A is
                // typically 1.2–2.5 A while D···A sits in [hMin, hMax].
                const double haMin = std::max(1.15, hMin - 1.05);
                const double haMax = std::max(haMin + 0.2, hMax - 0.75);
                std::vector<int> donorOf(static_cast<size_t>(atomCount), -1);
                for (const Bond& bond : bonds) {
                    if (zs[bond.a] == 1 && IsHydrogenBondAcceptor(zs[bond.b])) donorOf[bond.a] = bond.b;
                    if (zs[bond.b] == 1 && IsHydrogenBondAcceptor(zs[bond.a])) donorOf[bond.b] = bond.a;
                }
                for (int i = 0; i < atomCount; ++i) {
                    if (zs[i] != 1) continue;
                    const int donor = donorOf[static_cast<size_t>(i)];
                    if (donor < 0) continue;
                    visitNeighbors(i, [&](int j) {
                        if (!IsHydrogenBondAcceptor(zs[j])) return;
                        enumerateWindowRange(i, j, haMin, haMax, addHydrogenBond);
                    });
                }
            } else {
                // No hydrogen in the model: fall back to direct N/O/F···N/O/F
                // donor–acceptor contacts in the hydrogen-bond window.
                for (int i = 0; i < atomCount; ++i) {
                    if (!IsHydrogenBondAcceptor(zs[i])) continue;
                    visitNeighbors(i, [&](int j) {
                        if (j < i || !IsHydrogenBondAcceptor(zs[j])) return;
                        enumerateWindowRange(i, j, hMin, hMax, addHydrogenBond);
                    });
                }
            }
        }
    }

    // ---------------------------------------------------------- report
    rep.accepted = static_cast<int>(bonds.size());
    std::vector<uint8_t> bonded(static_cast<size_t>(atomCount), 0);
    for (const Bond& bond : bonds) {
        if (bond.order == 0) continue;
        if (bond.a >= 0 && bond.a < atomCount) bonded[static_cast<size_t>(bond.a)] = 1;
        if (bond.b >= 0 && bond.b < atomCount) bonded[static_cast<size_t>(bond.b)] = 1;
    }
    int unbonded = 0;
    for (int i = 0; i < atomCount; ++i) {
        if (!bonded[static_cast<size_t>(i)]) ++unbonded;
    }
    rep.unbondedAtoms = unbonded;
    rep.elapsedMs = std::chrono::duration<double, std::milli>(Clock::now() - startTime).count();

    char line[224];
    if (rep.hydrogenBonds > 0) {
        std::snprintf(line, sizeof(line), "%d bonds (%d H) · %d capped · %.2f ms",
                      static_cast<int>(bonds.size()), rep.hydrogenBonds, rep.cappedByValence, rep.elapsedMs);
    } else {
        std::snprintf(line, sizeof(line), "%d bonds · %d capped · %.2f ms",
                      static_cast<int>(bonds.size()), rep.cappedByValence, rep.elapsedMs);
    }
    rep.summary = line;
    return bonds;
}

// ---------------------------------------------------------------- convenience
void RebuildBondTable(Structure& structure, const BondingOptions& options, BondingReport* report) {
    BondingReport scratch;
    BondingReport& rep = report ? *report : scratch;
    structure.bonds = BuildPeriodicBonds(structure, options, &rep);

    if (!rep.summary.empty()) {
        // Avoid appending duplicate bonding summaries on repeated rebuilds.
        const size_t prev = structure.note.find(" bonds");
        if (prev != std::string::npos) {
            size_t start = prev;
            while (start > 0 && (std::isdigit(static_cast<unsigned char>(structure.note[start - 1])) ||
                                 structure.note[start - 1] == ' ')) {
                --start;
            }
            if (start == 0 || structure.note[start - 1] == '.' || structure.note[start - 1] == ' ') {
                structure.note.resize(start);
                while (!structure.note.empty() && structure.note.back() == ' ') structure.note.pop_back();
            }
        }
        if (!structure.note.empty()) structure.note += "  ";
        structure.note += rep.summary;
    }
}

}  // namespace cx
