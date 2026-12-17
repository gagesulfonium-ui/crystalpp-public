// crystal++ — crystallographic analysis engine implementation.
//
// Atomic form factors use the 9-parameter Cromer-Mann Gaussian expansion
// (International Tables for Crystallography, Vol. C, Table 6.1.1.4):
//     f0(s) = c + sum_{i=1..4} a_i * exp(-b_i * s^2),  s = sin(theta)/lambda.
#include "CrystalAnalysis.h"

#include "ElementTable.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <numeric>

namespace cx {
namespace {

struct CromerMann {
    double a[4];
    double b[4];
    double c;
};

// Standard neutral-atom Cromer-Mann coefficients for Z = 1..98
// (Waasmaier & Kirfel / ITC Vol. C Table 6.1.1.4).
constexpr CromerMann kCromerMann[99] = {
    {{0, 0, 0, 0}, {0, 0, 0, 0}, 0},  // 0: placeholder
    {{0.493002, 0.322912, 0.140191, 0.040810}, {10.5109, 26.1257, 3.14236, 57.7997}, 0.003038},     // 1 H
    {{0.8734, 0.6309, 0.3112, 0.1780}, {9.1037, 3.3568, 22.9276, 0.9821}, 0.0064},                   // 2 He
    {{1.1282, 0.7508, 0.6175, 0.4653}, {3.9546, 1.0524, 85.3905, 168.261}, 0.0377},                  // 3 Li
    {{1.5919, 1.1278, 0.5391, 0.7029}, {43.6427, 1.8623, 103.483, 0.5420}, 0.0385},                  // 4 Be
    {{2.0545, 1.3326, 1.0979, 0.7068}, {23.2185, 1.0210, 60.3498, 0.1403}, -0.1932},                 // 5 B
    {{2.3100, 1.0200, 1.5886, 0.8650}, {20.8439, 10.2075, 0.5687, 51.6512}, 0.2156},                 // 6 C
    {{12.2126, 3.1322, 2.0125, 1.1663}, {0.00570, 9.8933, 28.9975, 0.5826}, -11.529},                // 7 N
    {{3.0485, 2.2868, 1.5463, 0.8670}, {13.2771, 5.7011, 0.3239, 32.9089}, 0.2508},                  // 8 O
    {{3.5392, 2.6412, 1.5170, 1.0243}, {10.2825, 4.2944, 0.2615, 26.1476}, 0.2776},                  // 9 F
    {{3.9553, 3.1125, 1.4546, 1.1251}, {8.4042, 3.4262, 0.2306, 21.7184}, 0.3515},                   // 10 Ne
    {{4.7626, 3.1736, 1.2674, 1.1128}, {3.2850, 8.8422, 0.3136, 129.424}, 0.6760},                   // 11 Na
    {{5.4204, 2.1735, 1.2269, 2.3073}, {2.8275, 79.2611, 0.3808, 7.1937}, 0.8584},                   // 12 Mg
    {{6.4202, 1.9002, 1.5936, 1.9646}, {3.0387, 0.7426, 31.5472, 85.0886}, 1.1151},                  // 13 Al
    {{6.2915, 3.0353, 1.9891, 1.5410}, {2.4386, 32.3337, 0.6785, 81.6937}, 1.1407},                  // 14 Si
    {{6.4345, 4.1791, 1.7800, 1.4908}, {1.9067, 27.1570, 0.5260, 68.1645}, 1.1149},                  // 15 P
    {{6.9053, 5.2034, 1.4379, 1.5863}, {1.4679, 22.2151, 0.2536, 56.1720}, 0.8669},                  // 16 S
    {{11.4604, 7.1964, 6.2556, 1.6455}, {0.0104, 1.1662, 18.5194, 47.7784}, -9.5574},                // 17 Cl
    {{7.4845, 6.7723, 0.6539, 1.6442}, {0.9072, 14.8407, 43.8983, 33.3929}, 1.4445},                 // 18 Ar
    {{8.2186, 7.4398, 1.0519, 0.8659}, {12.7949, 0.7748, 213.187, 41.6841}, 1.4228},                 // 19 K
    {{8.6266, 7.3873, 1.5899, 1.0211}, {10.4421, 0.6599, 85.7484, 178.437}, 1.3751},                 // 20 Ca
    {{9.1890, 7.3679, 1.6409, 1.4680}, {9.0213, 0.5729, 136.108, 51.3531}, 1.3329},                  // 21 Sc
    {{9.7595, 7.3558, 1.6991, 1.9021}, {7.8508, 0.5000, 35.6338, 116.105}, 1.2807},                  // 22 Ti
    {{10.2971, 7.3511, 2.0703, 2.0571}, {6.8657, 0.4385, 26.8938, 102.478}, 1.2199},                 // 23 V
    {{10.6406, 7.3537, 3.3240, 1.4922}, {6.1038, 0.3920, 20.2626, 98.7399}, 1.1832},                 // 24 Cr
    {{11.2819, 7.3573, 3.0193, 2.2441}, {5.3409, 0.3432, 17.8674, 83.7543}, 1.0896},                 // 25 Mn
    {{11.7695, 7.3573, 3.5222, 2.3045}, {4.7611, 0.3072, 15.3535, 76.8805}, 1.0369},                 // 26 Fe
    {{12.2841, 7.3409, 4.0034, 2.3488}, {4.2791, 0.2784, 13.5359, 71.1692}, 1.0118},                 // 27 Co
    {{12.8376, 7.2920, 4.4438, 2.3800}, {3.8785, 0.2565, 12.1763, 66.3421}, 1.0341},                 // 28 Ni
    {{13.3380, 7.1676, 5.6158, 1.6735}, {3.5828, 0.2470, 11.3966, 64.8126}, 1.1910},                 // 29 Cu
    {{14.0743, 7.0318, 5.1652, 2.4100}, {3.2655, 0.2333, 10.3163, 58.7097}, 1.3041},                 // 30 Zn
    {{15.2354, 6.7006, 4.3591, 2.9623}, {3.0669, 0.2412, 10.7805, 61.4135}, 1.7189},                 // 31 Ga
    {{16.0816, 6.3747, 3.7068, 3.6830}, {2.8509, 0.2516, 11.4468, 54.7625}, 2.1313},                 // 32 Ge
    {{16.6723, 6.0701, 3.4313, 4.2779}, {2.6345, 0.2647, 12.9479, 47.7972}, 2.5310},                 // 33 As
    {{17.0006, 5.8196, 3.9731, 4.3543}, {2.4098, 0.2726, 15.2372, 43.8163}, 2.8409},                 // 34 Se
    {{17.1789, 5.2358, 5.6377, 3.9851}, {2.1723, 16.5796, 0.2609, 41.4328}, 2.9557},                 // 35 Br
    {{17.3555, 6.2728, 5.3894, 4.1770}, {1.9384, 16.5623, 0.2261, 39.3972}, 2.8042},                 // 36 Kr
    {{17.1784, 9.6435, 5.1399, 1.5292}, {1.7888, 17.3151, 0.2748, 164.934}, 3.4873},                 // 37 Rb
    {{17.5663, 9.8184, 5.4220, 2.6694}, {1.5564, 14.0988, 0.1664, 132.376}, 2.5064},                 // 38 Sr
    {{17.7760, 10.2946, 5.7262, 3.2658}, {1.4029, 12.8006, 0.1256, 104.354}, 1.9121},                // 39 Y
    {{17.8765, 10.9480, 5.4173, 3.6572}, {1.2762, 11.9160, 0.1176, 87.6627}, 2.0693},                // 40 Zr
    {{17.6142, 12.0144, 4.0418, 3.5334}, {1.1887, 11.7660, 0.2048, 69.7957}, 3.7559},                // 41 Nb
    {{3.7025, 17.2356, 12.8876, 3.7429}, {0.2772, 1.0958, 11.0040, 61.6584}, 4.3875},                // 42 Mo
    {{19.1301, 11.0948, 4.6481, 2.7126}, {0.8643, 8.1949, 25.0390, 113.541}, 5.4042},                // 43 Tc
    {{19.2674, 12.9182, 4.8634, 1.5676}, {0.8085, 8.4347, 24.7997, 94.2928}, 5.3787},                // 44 Ru
    {{19.2957, 14.3501, 4.7343, 1.2892}, {0.7515, 8.2176, 25.8749, 98.6063}, 5.3280},                // 45 Rh
    {{19.3319, 15.5017, 5.2954, 0.6058}, {0.6987, 7.9893, 25.2052, 76.8986}, 5.2659},                // 46 Pd
    {{19.2808, 16.6885, 4.8045, 1.0463}, {0.6446, 7.4726, 24.6605, 99.8156}, 5.1790},                // 47 Ag
    {{19.2214, 17.6444, 4.4610, 1.6029}, {0.5946, 6.9089, 24.7008, 87.4825}, 5.0694},                // 48 Cd
    {{19.1624, 18.5596, 4.2948, 2.0396}, {0.5476, 6.3776, 25.8499, 92.8029}, 4.9391},                // 49 In
    {{19.1889, 19.1005, 4.4585, 2.4663}, {5.8303, 0.5031, 26.8909, 83.9571}, 4.7821},                // 50 Sn
    {{19.6418, 19.0455, 5.0371, 2.6827}, {5.3034, 0.4607, 27.9074, 75.2825}, 4.5909},                // 51 Sb
    {{19.9644, 19.0138, 6.1449, 2.5239}, {4.8174, 0.4209, 28.5284, 70.8404}, 4.3520},                // 52 Te
    {{20.1472, 18.9949, 7.5138, 2.2735}, {4.3470, 0.3814, 27.7660, 66.8776}, 4.0712},                // 53 I
    {{20.2933, 19.0298, 8.9767, 1.9900}, {3.9282, 0.3440, 26.4659, 64.2658}, 3.7118},                // 54 Xe
    {{20.3892, 19.1062, 10.6620, 1.4953}, {3.5690, 0.3107, 24.3879, 213.904}, 3.3352},               // 55 Cs
    {{20.3361, 19.2970, 10.8880, 2.6959}, {3.2160, 0.2756, 20.2073, 167.202}, 2.7731},               // 56 Ba
    {{20.5780, 19.5990, 11.3727, 3.2872}, {2.8494, 0.2485, 18.9722, 134.509}, 2.1467},               // 57 La
    {{21.1671, 19.7695, 11.8513, 3.3305}, {2.8122, 0.2268, 17.6083, 127.113}, 1.8626},               // 58 Ce
    {{22.0440, 19.6697, 12.3856, 2.8243}, {2.7739, 0.2221, 16.7669, 143.644}, 2.0583},               // 59 Pr
    {{22.6845, 19.6847, 12.7740, 2.8513}, {2.6627, 0.2112, 15.8850, 137.903}, 1.9885},               // 60 Nd
    {{23.3405, 19.6870, 13.1234, 2.8850}, {2.5627, 0.2010, 15.1003, 133.297}, 1.9469},               // 61 Pm
    {{24.0042, 19.4258, 13.4396, 2.8962}, {2.4316, 0.2016, 14.5313, 129.936}, 2.2163},               // 62 Sm
    {{24.6274, 19.0886, 13.7603, 2.9204}, {2.3029, 0.2054, 13.9722, 126.156}, 2.5858},               // 63 Eu
    {{25.0709, 19.0798, 13.8518, 3.5454}, {2.1723, 0.1977, 13.4285, 101.976}, 2.4352},               // 64 Gd
    {{25.7929, 18.6227, 14.4800, 2.9612}, {2.0757, 0.2028, 12.7707, 118.436}, 3.1257},               // 65 Tb
    {{26.5070, 18.2995, 14.7733, 2.9765}, {1.9725, 0.2022, 12.2389, 115.656}, 3.4263},               // 66 Dy
    {{26.9073, 18.1806, 14.9502, 3.0155}, {1.8832, 0.1981, 11.7975, 112.163}, 3.9288},               // 67 Ho
    {{27.5150, 17.8788, 15.2720, 3.0389}, {1.7873, 0.1973, 11.3292, 108.926}, 4.2775},               // 68 Er
    {{28.1173, 17.5293, 15.5819, 3.0631}, {1.6967, 0.1980, 10.8920, 106.038}, 4.6904},               // 69 Tm
    {{28.6641, 17.2535, 15.8062, 3.0810}, {1.6138, 0.1966, 10.4832, 103.578}, 5.1765},               // 70 Yb
    {{28.9720, 17.3025, 15.9482, 3.6334}, {1.5396, 0.1920, 10.0970, 86.1030}, 5.1250},               // 71 Lu
    {{29.1440, 15.1726, 14.7586, 4.3001}, {1.8326, 12.2661, 0.2894, 70.2545}, 8.6132},               // 72 Hf
    {{29.2024, 15.2293, 14.5135, 4.7649}, {1.7358, 10.7285, 0.2643, 62.9277}, 9.2773},               // 73 Ta
    {{29.0818, 15.4300, 14.4327, 5.1198}, {1.7203, 9.2259, 0.3217, 57.0560}, 9.8875},                // 74 W
    {{28.7621, 15.7189, 14.5564, 5.4417}, {1.7255, 8.0949, 0.3712, 52.0861}, 10.4720},               // 75 Re
    {{28.1894, 16.1550, 14.9305, 5.6759}, {1.7510, 7.1825, 0.4210, 48.2914}, 10.9949},               // 76 Os
    {{27.3049, 16.7296, 15.6115, 5.8338}, {1.7975, 6.4258, 0.4648, 45.2809}, 11.4660},               // 77 Ir
    {{27.0059, 17.7639, 15.7131, 5.7837}, {1.5129, 8.8117, 0.4246, 38.6103}, 11.6883},               // 78 Pt
    {{16.8819, 18.5913, 25.5582, 5.8600}, {0.4611, 8.6216, 1.4826, 36.3956}, 12.0658},               // 79 Au
    {{20.6809, 19.0417, 21.6575, 5.9676}, {0.5450, 8.4484, 1.5729, 38.3246}, 12.6089},               // 80 Hg
    {{29.9369, 19.6552, 13.7845, 5.0169}, {1.2698, 7.8291, 0.2528, 56.4041}, 12.5673},               // 81 Tl
    {{31.0617, 13.0637, 18.4420, 5.9696}, {0.6902, 2.3576, 8.6180, 47.2579}, 13.4118},               // 82 Pb
    {{33.3689, 12.9510, 16.5877, 6.4692}, {0.7040, 2.9238, 8.7937, 48.0093}, 13.5782},               // 83 Bi
    {{34.6789, 15.5540, 13.3806, 6.7224}, {0.7419, 8.2102, 2.9364, 46.8497}, 13.6197},               // 84 Po
    {{35.3163, 15.8679, 13.4622, 6.6502}, {0.7616, 7.8980, 2.9901, 45.6540}, 13.6612},               // 85 At
    {{35.8037, 16.4106, 13.3775, 6.7016}, {0.7851, 7.6746, 2.9951, 44.3248}, 13.6626},               // 86 Rn
    {{36.0402, 17.9056, 13.0056, 6.1972}, {0.7888, 7.4543, 3.0462, 57.1726}, 13.8065},               // 87 Fr
    {{36.1103, 19.3360, 12.6900, 6.0886}, {0.7950, 7.2116, 3.0650, 68.4295}, 13.7330},               // 88 Ra
    {{36.2248, 20.5250, 12.4418, 6.1354}, {0.7990, 6.9533, 3.0641, 62.6620}, 13.6317},               // 89 Ac
    {{36.4790, 21.5223, 12.2636, 6.2266}, {0.8075, 6.7007, 3.0771, 57.5425}, 13.4673},               // 90 Th
    {{36.7168, 22.8467, 11.7975, 6.2389}, {0.8180, 6.5356, 3.0933, 55.1463}, 13.3600},               // 91 Pa
    {{36.0228, 23.4128, 14.9491, 4.1880}, {0.5293, 3.3253, 16.0927, 100.613}, 13.3966},              // 92 U
    {{36.5023, 24.3919, 14.6660, 4.1610}, {0.5179, 3.2498, 15.6500, 99.6400}, 13.2485},              // 93 Np
    {{37.2430, 25.0051, 14.4167, 4.0856}, {0.5067, 3.1720, 15.2030, 98.5400}, 13.2200},              // 94 Pu
    {{37.9052, 25.6728, 14.1220, 4.0211}, {0.4958, 3.0952, 14.7780, 97.4200}, 13.2500},              // 95 Am
    {{38.4900, 26.2500, 13.9500, 4.0500}, {0.4850, 3.0200, 14.3500, 94.2000}, 13.2300},              // 96 Cm
    {{39.1000, 26.8200, 13.7800, 3.9800}, {0.4750, 2.9500, 13.9500, 93.0000}, 13.2900},              // 97 Bk
    {{39.7200, 27.3800, 13.6000, 3.9500}, {0.4650, 2.8800, 13.5600, 91.8000}, 13.3200},              // 98 Cf
};

double SafeSinThetaOverLambda(double invD) { return 0.5 * invD; }

}  // namespace

double XrdWavelength(XrdRadiation radiation) {
    switch (radiation) {
        case XrdRadiation::CuKa: return 1.540598;
        case XrdRadiation::MoKa: return 0.710730;
        case XrdRadiation::CoKa: return 1.788970;
        case XrdRadiation::CrKa: return 2.289700;
        case XrdRadiation::Synchrotron: return 0.413280;
    }
    return 1.540598;
}

const char* XrdRadiationName(XrdRadiation radiation) {
    switch (radiation) {
        case XrdRadiation::CuKa: return "Cu K\xCE\xB1 (1.5406 \xC3\x85)";
        case XrdRadiation::MoKa: return "Mo K\xCE\xB1 (0.7107 \xC3\x85)";
        case XrdRadiation::CoKa: return "Co K\xCE\xB1 (1.7890 \xC3\x85)";
        case XrdRadiation::CrKa: return "Cr K\xCE\xB1 (2.2897 \xC3\x85)";
        case XrdRadiation::Synchrotron: return "Synch (0.4133 \xC3\x85)";
    }
    return "Cu K\xCE\xB1";
}

double AtomicFormFactor(int z, double s) {
    if (z <= 0) return 0.0;
    const double s2 = s * s;
    if (z <= 98) {
        const CromerMann& cm = kCromerMann[z];
        double f = cm.c;
        for (int i = 0; i < 4; ++i) {
            f += cm.a[i] * std::exp(-cm.b[i] * s2);
        }
        return std::max(0.0, f);
    }
    // Transuranics (Z > 98): scale Cf curve smoothly by Z/98.
    const CromerMann& cm = kCromerMann[98];
    double f = cm.c;
    for (int i = 0; i < 4; ++i) f += cm.a[i] * std::exp(-cm.b[i] * s2);
    return std::max(0.0, f * (static_cast<double>(z) / 98.0));
}

// ------------------------------------------------------------------ Powder XRD
XrdPattern ComputePowderXrd(const Structure& structure, const XrdParams& params) {
    XrdPattern out;
    const double lambda = std::clamp(params.wavelength, 0.05, 10.0);
    const double tMin = std::clamp(params.twoThetaMin, 1.0, 170.0);
    const double tMax = std::clamp(params.twoThetaMax, tMin + 1.0, 175.0);
    const double step = std::clamp(params.profileStep, 0.02, 1.0);
    out.wavelength = lambda;
    out.twoThetaMin = tMin;
    out.twoThetaMax = tMax;
    out.profileStep = step;

    const int nProfile = static_cast<int>(std::floor((tMax - tMin) / step)) + 1;
    out.profile.assign(static_cast<size_t>(std::max(1, nProfile)), 0.0f);

    if (!structure.cell.valid || structure.atoms.empty() || !structure.periodic) return out;

    const Cell& cell = structure.cell;
    const DVec3 aStar = cell.ReciprocalVector(0);
    const DVec3 bStar = cell.ReciprocalVector(1);
    const DVec3 cStar = cell.ReciprocalVector(2);

    const double sinMax = std::sin(0.5 * tMax * kDegToRad);
    const double sinMin = std::sin(0.5 * tMin * kDegToRad);
    const double invDMax = (2.0 * sinMax) / lambda;
    const double invDMin = (2.0 * sinMin) / lambda;
    const double invDMaxSq = invDMax * invDMax;
    const double invDMinSq = invDMin * invDMin;

    // Exact Miller index bounds: |h| <= a * |G|_max because h = a . G.
    const int hMax = std::min(64, static_cast<int>(std::floor(cell.a * invDMax)) + 1);
    const int kMax = std::min(64, static_cast<int>(std::floor(cell.b * invDMax)) + 1);
    const int lMax = std::min(64, static_cast<int>(std::floor(cell.c * invDMax)) + 1);

    // Group unit-cell atoms by element so form factors f0(s) are evaluated once per species per reflection.
    struct AtomEntry {
        double x = 0.0, y = 0.0, z = 0.0;
        double occ = 1.0;
        double biso = 0.5;
    };
    struct SpeciesGroup {
        int z = 0;
        std::vector<AtomEntry> atoms;
    };
    std::vector<SpeciesGroup> groups;
    for (const Atom& atom : structure.atoms) {
        if (atom.z <= 0 || !(atom.occupancy > 0.0f)) continue;
        double biso = params.defaultBiso;
        if (atom.site >= 0 && static_cast<size_t>(atom.site) < structure.sites.size()) {
            const AtomSite& site = structure.sites[static_cast<size_t>(atom.site)];
            if (site.hasUiso && site.uiso > 0.0 && site.uiso < 2.0) {
                biso = 8.0 * kPi * kPi * site.uiso;
            }
        }
        auto it = std::find_if(groups.begin(), groups.end(),
                               [&](const SpeciesGroup& g) { return g.z == atom.z; });
        if (it == groups.end()) {
            groups.push_back(SpeciesGroup{atom.z, {}});
            it = groups.end() - 1;
        }
        it->atoms.push_back(AtomEntry{atom.frac.x, atom.frac.y, atom.frac.z,
                                      static_cast<double>(atom.occupancy), biso});
    }
    if (groups.empty()) return out;

    struct RawReflection {
        int h, k, l;
        double twoTheta;
        double dSpacing;
        double rawIntensity;
        double absF;
        int mult;
    };
    std::vector<RawReflection> raw;
    raw.reserve(1024);

    constexpr double kTwoPi = 2.0 * kPi;
    int tested = 0;

    // Enumerate half of reciprocal space and double multiplicity by Friedel's law:
    // F(-h,-k,-l) = conj(F(h,k,l)) => |F|^2 is identical.
    for (int h = 0; h <= hMax && !out.truncated; ++h) {
        const DVec3 gh = aStar * static_cast<double>(h);
        const int kStart = (h == 0) ? 0 : -kMax;
        for (int k = kStart; k <= kMax && !out.truncated; ++k) {
            const DVec3 ghk = gh + bStar * static_cast<double>(k);
            const int lStart = (h == 0 && k == 0) ? 1 : -lMax;
            for (int l = lStart; l <= lMax; ++l) {
                ++tested;
                if (tested > params.maxReflections) {
                    out.truncated = true;
                    break;
                }
                const DVec3 g = ghk + cStar * static_cast<double>(l);
                const double g2 = LengthSq(g);
                if (g2 < invDMinSq || g2 > invDMaxSq || g2 < 1e-12) continue;

                const double invD = std::sqrt(g2);
                const double s = SafeSinThetaOverLambda(invD);
                const double sinTheta = s * lambda;
                if (sinTheta >= 1.0 - 1e-9 || sinTheta <= 1e-9) continue;

                double re = 0.0;
                double im = 0.0;
                const double s2 = s * s;
                for (const SpeciesGroup& group : groups) {
                    const double f0 = AtomicFormFactor(group.z, s);
                    if (f0 <= 1e-9) continue;
                    double gre = 0.0;
                    double gim = 0.0;
                    for (const AtomEntry& a : group.atoms) {
                        const double weight = a.occ * std::exp(-a.biso * s2);
                        const double phase = kTwoPi * (h * a.x + k * a.y + l * a.z);
                        gre += weight * std::cos(phase);
                        gim += weight * std::sin(phase);
                    }
                    re += f0 * gre;
                    im += f0 * gim;
                }

                const double f2 = re * re + im * im;
                if (f2 < 1e-7) continue;  // systematic absence

                const double theta = std::asin(sinTheta);
                const double twoThetaRad = 2.0 * theta;
                const double cos2t = std::cos(twoThetaRad);
                const double cosT = std::cos(theta);
                const double lp = (1.0 + cos2t * cos2t) / std::max(1e-9, sinTheta * sinTheta * cosT);
                // Multiplicity 2 for the Friedel pair (h,k,l) and (-h,-k,-l).
                const double intensity = 2.0 * f2 * lp;

                raw.push_back(RawReflection{h, k, l, twoThetaRad * kRadToDeg, 1.0 / invD, intensity,
                                            std::sqrt(f2), 2});
            }
        }
    }
    out.reflectionsTested = tested;
    if (raw.empty()) return out;

    // Sort by 2*theta and merge equivalent reflections within 0.02 degrees.
    std::sort(raw.begin(), raw.end(), [](const RawReflection& a, const RawReflection& b) {
        if (std::fabs(a.twoTheta - b.twoTheta) > 1e-6) return a.twoTheta < b.twoTheta;
        if (a.h != b.h) return a.h > b.h;
        if (a.k != b.k) return a.k > b.k;
        return a.l > b.l;
    });

    auto preferRepresentative = [](int h1, int k1, int l1, int h2, int k2, int l2) {
        // Prefer all-non-negative Miller indices, then larger h, k, l (textbook convention).
        const int neg1 = (h1 < 0) + (k1 < 0) + (l1 < 0);
        const int neg2 = (h2 < 0) + (k2 < 0) + (l2 < 0);
        if (neg1 != neg2) return neg1 < neg2;
        if (h1 != h2) return h1 > h2;
        if (k1 != k2) return k1 > k2;
        return l1 > l2;
    };

    std::vector<XrdPeak> merged;
    merged.reserve(raw.size() / 4 + 16);
    for (const RawReflection& r : raw) {
        if (!merged.empty() && std::fabs(r.twoTheta - merged.back().twoTheta) < 0.020) {
            XrdPeak& dst = merged.back();
            const double w0 = dst.rawIntensity;
            const double w1 = r.rawIntensity;
            const double wSum = w0 + w1;
            if (wSum > 0.0) dst.twoTheta = (dst.twoTheta * w0 + r.twoTheta * w1) / wSum;
            dst.rawIntensity = wSum;
            dst.multiplicity += r.mult;
            dst.structureFactor = std::max(dst.structureFactor, r.absF);
            if (preferRepresentative(r.h, r.k, r.l, dst.h, dst.k, dst.l)) {
                dst.h = r.h;
                dst.k = r.k;
                dst.l = r.l;
            }
            dst.dSpacing = lambda / (2.0 * std::sin(0.5 * dst.twoTheta * kDegToRad));
        } else {
            XrdPeak peak;
            peak.h = r.h;
            peak.k = r.k;
            peak.l = r.l;
            peak.multiplicity = r.mult;
            peak.twoTheta = r.twoTheta;
            peak.dSpacing = r.dSpacing;
            peak.rawIntensity = r.rawIntensity;
            peak.structureFactor = r.absF;
            merged.push_back(peak);
        }
    }

    double maxI = 0.0;
    for (const XrdPeak& p : merged) maxI = std::max(maxI, p.rawIntensity);
    if (maxI <= 1e-12) return out;

    const double scale = 100.0 / maxI;
    out.peaks.reserve(merged.size());
    for (XrdPeak& p : merged) {
        p.intensity = p.rawIntensity * scale;
        if (p.intensity >= params.minRelativeIntensity) out.peaks.push_back(p);
    }

    // Synthesize continuous Pseudo-Voigt diffraction profile.
    const double eta = std::clamp(params.eta, 0.0, 1.0);
    const double fwhmBase = std::clamp(params.fwhm, 0.04, 3.0);
    const double ln2 = std::log(2.0);
    std::vector<double> accum(out.profile.size(), 0.0);
    for (const XrdPeak& peak : out.peaks) {
        // Caglioti-like mild broadening with angle so high-angle peaks look realistic.
        const double tanT = std::tan(0.5 * peak.twoTheta * kDegToRad);
        const double gamma = fwhmBase * std::sqrt(1.0 + 0.08 * tanT * tanT);
        const double halfW = 0.5 * gamma;
        const double invHalfW2 = 1.0 / std::max(1e-9, halfW * halfW);
        const double window = gamma * 6.5;
        const int i0 = std::max(0, static_cast<int>(std::floor((peak.twoTheta - window - tMin) / step)));
        const int i1 = std::min(static_cast<int>(accum.size()) - 1,
                                static_cast<int>(std::ceil((peak.twoTheta + window - tMin) / step)));
        for (int i = i0; i <= i1; ++i) {
            const double x = tMin + static_cast<double>(i) * step;
            const double dx = x - peak.twoTheta;
            const double dx2 = dx * dx;
            const double gauss = std::exp(-ln2 * dx2 * invHalfW2);
            const double lorentz = 1.0 / (1.0 + dx2 * invHalfW2);
            accum[static_cast<size_t>(i)] += peak.intensity * ((1.0 - eta) * gauss + eta * lorentz);
        }
    }
    double maxProf = 0.0;
    for (double v : accum) maxProf = std::max(maxProf, v);
    if (maxProf > 1e-12) {
        const double profScale = 100.0 / maxProf;
        for (size_t i = 0; i < accum.size(); ++i) {
            out.profile[i] = static_cast<float>(accum[i] * profScale);
        }
    }
    return out;
}

bool ExportXrdCsv(const XrdPattern& pattern, const std::wstring& path, std::string* error) {
    if (error) error->clear();
    if (path.empty()) {
        if (error) *error = "empty path";
        return false;
    }
    try {
        std::ofstream file(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
        if (!file) {
            if (error) *error = "could not open output file";
            return false;
        }
        file << "# crystal++ Powder XRD Pattern\n";
        file << "# Wavelength_A," << pattern.wavelength << "\n";
        file << "# 2Theta_Range_deg," << pattern.twoThetaMin << "," << pattern.twoThetaMax << "\n";
        file << "# --- Peak Table ---\n";
        file << "2Theta_deg,d_A,h,k,l,Multiplicity,Intensity_rel,AbsF\n";
        char line[256];
        for (const XrdPeak& p : pattern.peaks) {
            std::snprintf(line, sizeof(line), "%.4f,%.5f,%d,%d,%d,%d,%.3f,%.3f\n", p.twoTheta, p.dSpacing, p.h,
                          p.k, p.l, p.multiplicity, p.intensity, p.structureFactor);
            file << line;
        }
        file << "\n# --- Continuous Profile ---\n";
        file << "2Theta_deg,Intensity_rel\n";
        for (size_t i = 0; i < pattern.profile.size(); ++i) {
            const double tt = pattern.twoThetaMin + static_cast<double>(i) * pattern.profileStep;
            std::snprintf(line, sizeof(line), "%.3f,%.4f\n", tt, static_cast<double>(pattern.profile[i]));
            file << line;
        }
        file.flush();
        if (!file) {
            if (error) *error = "write failed";
            return false;
        }
        return true;
    } catch (const std::exception& e) {
        if (error) *error = e.what();
        return false;
    }
}

// ------------------------------------------------------------------ RDF g(r)
RdfResult ComputeRdf(const Structure& structure, const RdfParams& params) {
    RdfResult out;
    const double rMin = std::clamp(params.rMin, 0.1, 4.0);
    const double rMax = std::clamp(params.rMax, rMin + 1.0, 15.0);
    const int bins = std::clamp(params.bins, 24, 512);
    const double dr = (rMax - rMin) / static_cast<double>(bins);
    out.rMin = rMin;
    out.rMax = rMax;
    out.r.resize(static_cast<size_t>(bins));
    out.g.assign(static_cast<size_t>(bins), 0.0f);
    for (int i = 0; i < bins; ++i) {
        out.r[static_cast<size_t>(i)] = static_cast<float>(rMin + (static_cast<double>(i) + 0.5) * dr);
    }

    const int n = static_cast<int>(structure.atoms.size());
    if (n <= 0) return out;
    const bool periodic = structure.cell.valid && structure.periodic && structure.cell.volume > 1e-6;
    const Cell& cell = structure.cell;

    // Limit heavy O(N^2) work for huge cells by sampling atoms uniformly.
    const int stride = std::max(1, n / 256);
    int sampledAtoms = 0;
    std::vector<double> hist(static_cast<size_t>(bins), 0.0);
    std::vector<IVec3> shifts;
    double firstPeakMin = 1e9;

    const double cutoff = rMax + 3.0 * params.sigma;
    for (int i = 0; i < n; i += stride) {
        ++sampledAtoms;
        const DVec3 pi = periodic ? cell.ToCart(structure.atoms[static_cast<size_t>(i)].frac)
                                  : structure.atoms[static_cast<size_t>(i)].cart;
        for (int j = 0; j < n; ++j) {
            const DVec3 pj = periodic ? cell.ToCart(structure.atoms[static_cast<size_t>(j)].frac)
                                      : structure.atoms[static_cast<size_t>(j)].cart;
            if (!periodic) {
                if (i == j) continue;
                const double dist = Length(pj - pi);
                if (dist < rMin || dist >= rMax) continue;
                firstPeakMin = std::min(firstPeakMin, dist);
                const int b = static_cast<int>((dist - rMin) / dr);
                if (b >= 0 && b < bins) hist[static_cast<size_t>(b)] += 1.0;
                continue;
            }
            cell.EnumerateShifts(pi, pj, cutoff, shifts);
            for (const IVec3& s : shifts) {
                if (i == j && s.x == 0 && s.y == 0 && s.z == 0) continue;
                const DVec3 d = (pj - pi) + cell.av * static_cast<double>(s.x) +
                                cell.bv * static_cast<double>(s.y) + cell.cv * static_cast<double>(s.z);
                const double dist = Length(d);
                if (dist < rMin || dist >= rMax) continue;
                firstPeakMin = std::min(firstPeakMin, dist);
                const int b = static_cast<int>((dist - rMin) / dr);
                if (b >= 0 && b < bins) hist[static_cast<size_t>(b)] += 1.0;
            }
        }
    }
    if (sampledAtoms <= 0) return out;

    const double density = periodic ? (static_cast<double>(n) / cell.volume)
                                    : (static_cast<double>(n) /
                                       std::max(1.0, (4.0 / 3.0) * kPi * structure.boundRadius *
                                                         structure.boundRadius * structure.boundRadius));
    std::vector<double> rawG(static_cast<size_t>(bins), 0.0);
    for (int i = 0; i < bins; ++i) {
        const double ri = static_cast<double>(out.r[static_cast<size_t>(i)]);
        const double shellVol = 4.0 * kPi * ri * ri * dr;
        const double expected = static_cast<double>(sampledAtoms) * shellVol * std::max(1e-6, density);
        rawG[static_cast<size_t>(i)] = hist[static_cast<size_t>(i)] / expected;
    }

    // Smooth with a narrow Gaussian kernel so sharp crystal shells read cleanly.
    const double sigmaBins = std::max(0.4, params.sigma / dr);
    const int kRad = std::max(1, static_cast<int>(std::ceil(sigmaBins * 3.0)));
    double maxG = 0.0;
    for (int i = 0; i < bins; ++i) {
        double sum = 0.0;
        double wSum = 0.0;
        for (int k = -kRad; k <= kRad; ++k) {
            const int idx = i + k;
            if (idx < 0 || idx >= bins) continue;
            const double w = std::exp(-0.5 * (static_cast<double>(k) / sigmaBins) *
                                      (static_cast<double>(k) / sigmaBins));
            sum += rawG[static_cast<size_t>(idx)] * w;
            wSum += w;
        }
        const double val = wSum > 0.0 ? sum / wSum : rawG[static_cast<size_t>(i)];
        out.g[static_cast<size_t>(i)] = static_cast<float>(val);
        maxG = std::max(maxG, val);
    }
    out.maxG = static_cast<float>(std::max(1.0, maxG));
    out.firstPeakR = firstPeakMin < 1e8 ? static_cast<float>(firstPeakMin) : 0.0f;
    return out;
}

// ------------------------------------------------------------------ Lattice planes & directions
double InterplanarSpacing(const Cell& cell, int h, int k, int l) {
    if (!cell.valid || (h == 0 && k == 0 && l == 0)) return 0.0;
    const DVec3 g = cell.ReciprocalVector(0) * static_cast<double>(h) +
                    cell.ReciprocalVector(1) * static_cast<double>(k) +
                    cell.ReciprocalVector(2) * static_cast<double>(l);
    const double len = Length(g);
    return len > 1e-12 ? 1.0 / len : 0.0;
}

double InterplanarAngleDegrees(const Cell& cell, int h1, int k1, int l1, int h2, int k2, int l2) {
    if (!cell.valid) return 0.0;
    const DVec3 g1 = cell.ReciprocalVector(0) * static_cast<double>(h1) +
                     cell.ReciprocalVector(1) * static_cast<double>(k1) +
                     cell.ReciprocalVector(2) * static_cast<double>(l1);
    const DVec3 g2 = cell.ReciprocalVector(0) * static_cast<double>(h2) +
                     cell.ReciprocalVector(1) * static_cast<double>(k2) +
                     cell.ReciprocalVector(2) * static_cast<double>(l2);
    const double l1v = Length(g1);
    const double l2v = Length(g2);
    if (l1v < 1e-12 || l2v < 1e-12) return 0.0;
    const double cosA = Clamp(Dot(g1, g2) / (l1v * l2v), -1.0, 1.0);
    return std::acos(cosA) * kRadToDeg;
}

Vec3 PlaneNormalWorld(const Cell& cell, int h, int k, int l) {
    if (!cell.valid || (h == 0 && k == 0 && l == 0)) return Vec3(0.0f, 1.0f, 0.0f);
    const DVec3 g = cell.ReciprocalVector(0) * static_cast<double>(h) +
                    cell.ReciprocalVector(1) * static_cast<double>(k) +
                    cell.ReciprocalVector(2) * static_cast<double>(l);
    const double len = Length(g);
    if (len < 1e-12) return Vec3(0.0f, 1.0f, 0.0f);
    return Vec3(static_cast<float>(g.x / len), static_cast<float>(g.y / len),
                static_cast<float>(g.z / len));
}

Vec3 DirectionWorld(const Cell& cell, int u, int v, int w) {
    if (!cell.valid || (u == 0 && v == 0 && w == 0)) return Vec3(1.0f, 0.0f, 0.0f);
    const DVec3 d = cell.av * static_cast<double>(u) + cell.bv * static_cast<double>(v) +
                    cell.cv * static_cast<double>(w);
    const double len = Length(d);
    if (len < 1e-12) return Vec3(1.0f, 0.0f, 0.0f);
    return Vec3(static_cast<float>(d.x / len), static_cast<float>(d.y / len),
                static_cast<float>(d.z / len));
}

Vec4 LatticePlaneWorldEquation(const Cell& cell, const IVec3& supercell, int h, int k, int l,
                               float offset) {
    if (!cell.valid || (h == 0 && k == 0 && l == 0)) return Vec4(0.0f, 1.0f, 0.0f, 0.0f);
    const DVec3 g = cell.ReciprocalVector(0) * static_cast<double>(h) +
                    cell.ReciprocalVector(1) * static_cast<double>(k) +
                    cell.ReciprocalVector(2) * static_cast<double>(l);
    const double gLen = Length(g);
    if (gLen < 1e-12) return Vec4(0.0f, 1.0f, 0.0f, 0.0f);
    const DVec3 n = g / gLen;
    // In fractional space: h*fx + k*fy + l*fz = offset.
    // Let blockCenter_frac = (nx/2, ny/2, nz/2). For world P = toCart*(f - blockCenter_frac):
    // dot(g, P) = dot(hkl, f - blockCenter_frac) = offset - dot(hkl, blockCenter_frac).
    // Dividing by |g| gives dot(n, P) = (offset - dot(hkl, blockCenter_frac)) / |g|.
    const double centerDot = 0.5 * (static_cast<double>(h) * std::max(1, supercell.x) +
                                    static_cast<double>(k) * std::max(1, supercell.y) +
                                    static_cast<double>(l) * std::max(1, supercell.z));
    const double dWorld = (static_cast<double>(offset) - centerDot) / gLen;
    return Vec4(static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z),
                static_cast<float>(dWorld));
}

bool BuildLatticePlaneMesh(const Cell& cell, const IVec3& supercell, const LatticePlaneSpec& spec,
                           LatticePlaneMesh& out) {
    out = LatticePlaneMesh{};
    if (!cell.valid || (spec.h == 0 && spec.k == 0 && spec.l == 0)) return false;

    const double nx = static_cast<double>(std::max(1, supercell.x));
    const double ny = static_cast<double>(std::max(1, supercell.y));
    const double nz = static_cast<double>(std::max(1, supercell.z));
    const double H = static_cast<double>(spec.h);
    const double K = static_cast<double>(spec.k);
    const double L = static_cast<double>(spec.l);
    const double rhs = static_cast<double>(spec.offset);

    const std::array<DVec3, 8> boxCorners = {
        DVec3(0, 0, 0),  DVec3(nx, 0, 0),  DVec3(0, ny, 0),  DVec3(nx, ny, 0),
        DVec3(0, 0, nz), DVec3(nx, 0, nz), DVec3(0, ny, nz), DVec3(nx, ny, nz),
    };
    constexpr int kEdges[12][2] = {
        {0, 1}, {2, 3}, {4, 5}, {6, 7},
        {0, 2}, {1, 3}, {4, 6}, {5, 7},
        {0, 4}, {1, 5}, {2, 6}, {3, 7},
    };

    const auto eval = [&](const DVec3& f) { return H * f.x + K * f.y + L * f.z - rhs; };
    std::vector<DVec3> fracPts;
    fracPts.reserve(12);
    constexpr double kEps = 1e-7;
    auto pushUnique = [&](const DVec3& p) {
        for (const DVec3& q : fracPts) {
            if (LengthSq(p - q) < 1e-10) return;
        }
        fracPts.push_back(p);
    };
    for (const auto& edge : kEdges) {
        const DVec3& a = boxCorners[static_cast<size_t>(edge[0])];
        const DVec3& b = boxCorners[static_cast<size_t>(edge[1])];
        const double va = eval(a);
        const double vb = eval(b);
        if (std::fabs(va) <= kEps && std::fabs(vb) <= kEps) {
            pushUnique(a);
            pushUnique(b);
        } else if (std::fabs(va) <= kEps) {
            pushUnique(a);
        } else if (std::fabs(vb) <= kEps) {
            pushUnique(b);
        } else if ((va < 0.0 && vb > 0.0) || (va > 0.0 && vb < 0.0)) {
            const double t = va / (va - vb);
            pushUnique(a + (b - a) * t);
        }
    }
    if (fracPts.size() < 3) return false;

    const DVec3 blockCenter = cell.ToCart(DVec3(nx * 0.5, ny * 0.5, nz * 0.5));
    std::vector<Vec3> worldPts;
    worldPts.reserve(fracPts.size());
    Vec3 centroid(0.0f, 0.0f, 0.0f);
    for (const DVec3& f : fracPts) {
        const DVec3 w = cell.ToCart(f) - blockCenter;
        const Vec3 wf(static_cast<float>(w.x), static_cast<float>(w.y), static_cast<float>(w.z));
        worldPts.push_back(wf);
        centroid += wf;
    }
    centroid = centroid / static_cast<float>(worldPts.size());

    const Vec3 normal = PlaneNormalWorld(cell, spec.h, spec.k, spec.l);
    const Vec3 ref = std::fabs(normal.x) < 0.8f ? Vec3(1.0f, 0.0f, 0.0f) : Vec3(0.0f, 1.0f, 0.0f);
    const Vec3 u = Normalize(Cross(normal, ref));
    const Vec3 v = Cross(normal, u);

    std::sort(worldPts.begin(), worldPts.end(), [&](const Vec3& a, const Vec3& b) {
        const Vec3 da = a - centroid;
        const Vec3 db = b - centroid;
        return std::atan2(Dot(da, v), Dot(da, u)) < std::atan2(Dot(db, v), Dot(db, u));
    });

    out.polygon = std::move(worldPts);
    out.normal = normal;
    out.dSpacing = InterplanarSpacing(cell, spec.h, spec.k, spec.l);
    out.color = spec.color;
    return true;
}

// ------------------------------------------------------------------ Crystal metrics & geometry
CrystalMetrics ComputeCrystalMetrics(const Structure& structure) {
    CrystalMetrics m;
    if (structure.spaceGroupNumber > 0) {
        const int sg = structure.spaceGroupNumber;
        if (sg <= 2) { m.systemEn = "Triclinic"; m.systemZh = "三斜晶系"; }
        else if (sg <= 15) { m.systemEn = "Monoclinic"; m.systemZh = "单斜晶系"; }
        else if (sg <= 74) { m.systemEn = "Orthorhombic"; m.systemZh = "正交晶系"; }
        else if (sg <= 142) { m.systemEn = "Tetragonal"; m.systemZh = "四方晶系"; }
        else if (sg <= 167) { m.systemEn = "Trigonal"; m.systemZh = "三方晶系"; }
        else if (sg <= 194) { m.systemEn = "Hexagonal"; m.systemZh = "六方晶系"; }
        else { m.systemEn = "Cubic"; m.systemZh = "立方晶系"; }
    } else if (structure.cell.valid) {
        const Cell& c = structure.cell;
        const auto near = [](double x, double y, double tol) { return std::fabs(x - y) <= tol; };
        const bool ab = near(c.a, c.b, 1e-2 * std::max(c.a, c.b));
        const bool bc = near(c.b, c.c, 1e-2 * std::max(c.b, c.c));
        const bool a90 = near(c.alpha, 90.0, 0.25);
        const bool b90 = near(c.beta, 90.0, 0.25);
        const bool g90 = near(c.gamma, 90.0, 0.25);
        const bool g120 = near(c.gamma, 120.0, 0.25);
        if (a90 && b90 && g90) {
            if (ab && bc) { m.systemEn = "Cubic"; m.systemZh = "立方晶系"; }
            else if (ab || bc || near(c.a, c.c, 1e-2 * std::max(c.a, c.c))) {
                m.systemEn = "Tetragonal"; m.systemZh = "四方晶系";
            } else { m.systemEn = "Orthorhombic"; m.systemZh = "正交晶系"; }
        } else if (a90 && b90 && g120 && ab) {
            m.systemEn = "Hexagonal"; m.systemZh = "六方晶系";
        } else if ((a90 && g90) || (a90 && b90) || (b90 && g90)) {
            m.systemEn = "Monoclinic"; m.systemZh = "单斜晶系";
        } else {
            m.systemEn = "Triclinic"; m.systemZh = "三斜晶系";
        }
    }

    double mass = 0.0;
    double atomVol = 0.0;
    constexpr double kFourThirdsPi = (4.0 / 3.0) * kPi;
    for (const Atom& atom : structure.atoms) {
        if (atom.z <= 0) continue;
        const ElementInfo& info = GetElement(atom.z);
        const double occ = std::clamp(static_cast<double>(atom.occupancy), 0.0, 1.0);
        mass += static_cast<double>(info.atomicMass) * occ;
        // Use covalent radius for packing estimate so metallic/covalent crystals stay in realistic [0.25..0.75].
        const double r = static_cast<double>(info.covalentRadius > 0.1f ? info.covalentRadius : 0.77f);
        atomVol += kFourThirdsPi * r * r * r * occ;
    }
    m.molarMass = mass;
    if (structure.cell.valid && structure.cell.volume > 1e-6) {
        m.densityGcm3 = mass * 1.66053907 / structure.cell.volume;
        m.packingFraction = std::clamp(atomVol / structure.cell.volume, 0.0, 1.0);
        m.voidFraction = std::clamp(1.0 - m.packingFraction, 0.0, 1.0);
    }
    return m;
}

float ComputeDihedralDegrees(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d) {
    const Vec3 b0 = a - b;
    const Vec3 b1 = c - b;
    const Vec3 b2 = d - c;
    const float b1Len = Length(b1);
    if (b1Len < 1e-6f) return 0.0f;
    const Vec3 b1n = b1 / b1Len;
    // Project b0 and b2 onto the plane perpendicular to b1 (IUPAC Praxeolitic formula).
    const Vec3 v = b0 - b1n * Dot(b0, b1n);
    const Vec3 w = b2 - b1n * Dot(b2, b1n);
    const float x = Dot(v, w);
    const float y = Dot(Cross(b1n, v), w);
    return Degrees(std::atan2(y, x));
}

}  // namespace cx
