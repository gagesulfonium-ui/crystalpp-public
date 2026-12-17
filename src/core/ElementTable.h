// crystal++ 鈥?periodic table and per-element optical identity.
//
// Each element carries two independent descriptions:
//   * crystallographic radii (Cordero covalent, Bondi/Alvarez vdW) used by the
//     bonding engine and the display sizes;
//   * a "gem" material used by the physically based atom shader. Values are
//     artistic-physical hybrids tuned for the studio look: ior, dispersion,
//     roughness, transmission, absorption and sparkle.
#pragma once

#include "Math.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cx {

struct ElementInfo {
    int z = 0;
    const char* symbol = "X";
    const char* nameEn = "Unknown";
    const char* nameZh = "未知";
    float atomicMass = 0.0f;
    float covalentRadius = 0.77f;  // 脜, Cordero et al. 2008 single-bond radius
    float vdwRadius = 1.70f;       // 脜
    float electronegativity = 0.0f;  // Pauling
    uint32_t cpkColor = 0x808080FFu;  // 0xRRGGBBAA, sRGB, CPK/Jmol palette

    // --- gemstone shading parameters -------------------------------------
    float ior = 1.52f;         // index of refraction (green channel)
    float dispersion = 0.016f; // spread of IOR over the visible spectrum
    float roughness = 0.05f;   // 0 = mirror polish, 1 = rough
    float metallic = 0.0f;     // 0 = dielectric gem, 1 = polished metal
    float transmission = 0.85f; // fraction of light that refracts through
    float absorption = 0.20f;  // Beer-Lambert tint strength inside the stone
    float emissive = 0.0f;     // self glow (0..1)
    float sparkle = 0.55f;     // micro-facet glints (0..1)
};

// z in 1..118 returns the table entry; anything else returns element 0 ("X").
const ElementInfo& GetElement(int z);
const ElementInfo& UnknownElement();

// Case-insensitive element lookup ("si", "SI", "Si" all resolve to 14).
// Returns nullptr when no element has that symbol.
const ElementInfo* FindElementBySymbol(std::string_view symbol);

// Accepts a symbol or an atomic number ("14"). Returns 0 on failure.
int AtomicNumberFromText(std::string_view text);

// Number of known elements (118).
int ElementCount();

// A short, human readable isotope-free mass, e.g. "28.085".
std::string ElementMassText(int z);

// Gem material defaults by chemical family. Used for elements whose row in the
// table leaves aspects of the look implied rather than stated.
struct GemFamilyParams {
    float ior = 1.52f;
    float dispersion = 0.016f;
    float roughness = 0.05f;
    float transmission = 0.85f;
    float absorption = 0.20f;
};
GemFamilyParams GemDefaultsFor(int z);

}  // namespace cx

