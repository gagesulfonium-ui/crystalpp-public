// crystal++ 鈥?periodic bond inference.
//
// The engine differs from a naive "distance < r1 + r2" filter in five ways:
//   1. exact lattice-shift enumeration for any triclinic cell (no orthogonal
//      assumption, no minimum-image shortcut for long bonds);
//   2. per-pair covalent radii with a configurable tolerance band and a hard
//      lower bound that rejects overlapping atoms from bad files;
//   3. chemical valence saturation: candidate bonds are ranked by normalized
//      length and capped by the element's typical maximum coordination, so
//      metals do not grow spurious long contacts while keeping their real ones;
//   4. disorder awareness: mutually exclusive disorder groups never bond;
//   5. optional hydrogen bonds (N/O/F donor-acceptor) recorded as dashed bonds.
#pragma once

#include "Structure.h"

#include <cstdint>
#include <string>
#include <vector>

namespace cx {

struct BondingOptions {
    float tolerance = 1.18f;     // max bond length = tolerance * (r_i + r_j)
    float minFactor = 0.55f;     // min bond length = minFactor * (r_i + r_j)
    float hBondMin = 2.20f;      // 脜, donor鈥揳cceptor window for hydrogen bonds
    float hBondMax = 3.30f;
    bool respectDisorder = true;
    bool includeHydrogenBonds = false;
    bool valenceSaturation = true;
    int extraCoordination = 1;   // allowed bonds above the tabulated maximum
};

struct BondingReport {
    int candidates = 0;
    int accepted = 0;
    int rejectedShort = 0;
    int rejectedLong = 0;
    int rejectedDisorder = 0;
    int cappedByValence = 0;
    int hydrogenBonds = 0;
    int unbondedAtoms = 0;
    double elapsedMs = 0.0;
    std::string summary;  // one-line human readable description
};

// Ribbon-parallel implementation: neighbors are found through a fractional
// spatial hash so large cells do not degrade to O(N虏).
std::vector<Bond> BuildPeriodicBonds(const Structure& structure, const BondingOptions& options,
                                     BondingReport* report = nullptr);

// Typical maximum coordination used by valence saturation. 0 disables the cap.
int MaxCoordinationForElement(int z);

// Convenience wrapper used by the parsers to keep a freshly loaded structure
// consistent (bonds + report note).
void RebuildBondTable(Structure& structure, const BondingOptions& options = {},
                      BondingReport* report = nullptr);

}  // namespace cx

