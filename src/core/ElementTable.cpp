// crystal++ — periodic table implementation.
//
// One row per element, z = 1..118. Each row carries
//   * crystallographic radii: Cordero et al. 2008 single-bond covalent radii and
//     Bondi 1964 / Alvarez 2013 van der Waals radii (transactinides are the
//     published extrapolations; the last few are estimates and are marked so);
//   * Pauling electronegativity (0 where chemistry gives no defined value);
//   * a Jmol/CPK colour (0xRRGGBBAA, alpha always 0xFF);
//   * a gemstone material for the PBR atom shader, tuned by chemical family
//     (metals -> polished metal, metalloids -> dark refracting crystal,
//     nonmetals/gems -> transparent dielectric, noble gases -> faint glow).
//
// The table is a single constant array literal: constant-initialised, no dynamic
// allocation, and lookup is a plain indexed read.

// NOTE: ElementTable.h declares `std::string ElementMassText(int)` but only
// includes <string_view>/<vector>, so <string> must be included first for the
// header to be self-consistent when it is the first include of a translation
// unit. Keep this block above the project header.
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>

#include "core/ElementTable.h"

namespace cx {
namespace {

// Row layout (17 fields, exactly the ElementInfo member order):
//   z, symbol, nameEn, nameZh, atomicMass, covalentRadius, vdwRadius,
//   electronegativity, cpkColor,
//   ior, dispersion, roughness, metallic, transmission, absorption, emissive,
//   sparkle
static const ElementInfo kElements[] = {
    {1, "H", "Hydrogen", "氢", 1.008f, 0.31f, 1.20f, 2.20f, 0xFFFFFFFFu, 1.33f, 0.010f, 0.04f, 0.00f, 0.90f, 0.04f, 0.00f, 0.40f},
    {2, "He", "Helium", "氦", 4.0026f, 0.28f, 1.40f, 0.00f, 0xD9FFFFFFu, 1.15f, 0.005f, 0.02f, 0.00f, 0.90f, 0.50f, 0.05f, 0.30f},
    {3, "Li", "Lithium", "锂", 6.94f, 1.28f, 1.82f, 0.98f, 0xCC80FFFFu, 2.15f, 0.010f, 0.20f, 0.92f, 0.06f, 0.14f, 0.00f, 0.32f},
    {4, "Be", "Beryllium", "铍", 9.0122f, 0.96f, 1.53f, 1.57f, 0xC2FF00FFu, 2.40f, 0.012f, 0.16f, 0.95f, 0.05f, 0.12f, 0.00f, 0.30f},
    {5, "B", "Boron", "硼", 10.81f, 0.84f, 1.92f, 2.04f, 0xFFB5B5FFu, 2.70f, 0.030f, 0.12f, 0.35f, 0.42f, 0.10f, 0.00f, 0.60f},
    {6, "C", "Carbon", "碳", 12.011f, 0.76f, 1.70f, 2.55f, 0x909090FFu, 2.42f, 0.045f, 0.03f, 0.00f, 0.95f, 0.10f, 0.00f, 0.85f},
    {7, "N", "Nitrogen", "氮", 14.007f, 0.71f, 1.55f, 3.04f, 0x3050F8FFu, 1.35f, 0.020f, 0.05f, 0.00f, 0.90f, 0.06f, 0.00f, 0.55f},
    {8, "O", "Oxygen", "氧", 15.999f, 0.66f, 1.52f, 3.44f, 0xFF0D0DFFu, 1.40f, 0.018f, 0.06f, 0.00f, 0.55f, 0.28f, 0.00f, 0.50f},
    {9, "F", "Fluorine", "氟", 18.998f, 0.57f, 1.47f, 3.98f, 0x90E050FFu, 1.35f, 0.022f, 0.05f, 0.00f, 0.75f, 0.10f, 0.00f, 0.58f},
    {10, "Ne", "Neon", "氖", 20.180f, 0.58f, 1.54f, 0.00f, 0xB3E3F5FFu, 1.19f, 0.004f, 0.02f, 0.00f, 0.90f, 0.50f, 0.05f, 0.30f},
    {11, "Na", "Sodium", "钠", 22.990f, 1.66f, 2.27f, 0.93f, 0xAB5CF2FFu, 2.10f, 0.010f, 0.22f, 0.90f, 0.08f, 0.16f, 0.00f, 0.30f},
    {12, "Mg", "Magnesium", "镁", 24.305f, 1.41f, 1.73f, 1.31f, 0x8AFF00FFu, 2.20f, 0.010f, 0.20f, 0.93f, 0.06f, 0.14f, 0.00f, 0.32f},
    {13, "Al", "Aluminium", "铝", 26.982f, 1.21f, 1.84f, 1.61f, 0xBFA6A6FFu, 2.35f, 0.012f, 0.16f, 0.96f, 0.04f, 0.10f, 0.00f, 0.36f},
    {14, "Si", "Silicon", "硅", 28.085f, 1.11f, 2.10f, 1.90f, 0xF0C8A0FFu, 3.40f, 0.035f, 0.10f, 0.30f, 0.45f, 0.12f, 0.00f, 0.60f},
    {15, "P", "Phosphorus", "磷", 30.974f, 1.07f, 1.80f, 2.19f, 0xFF8000FFu, 2.00f, 0.030f, 0.07f, 0.10f, 0.60f, 0.14f, 0.00f, 0.60f},
    {16, "S", "Sulfur", "硫", 32.060f, 1.05f, 1.80f, 2.58f, 0xFFFF30FFu, 1.96f, 0.060f, 0.06f, 0.00f, 0.70f, 0.16f, 0.00f, 0.65f},
    {17, "Cl", "Chlorine", "氯", 35.450f, 1.02f, 1.75f, 3.16f, 0x1FF01FFFu, 1.50f, 0.030f, 0.05f, 0.00f, 0.72f, 0.12f, 0.00f, 0.60f},
    {18, "Ar", "Argon", "氩", 39.948f, 1.06f, 1.88f, 0.00f, 0x80D1E3FFu, 1.23f, 0.005f, 0.02f, 0.00f, 0.90f, 0.50f, 0.05f, 0.30f},
    {19, "K", "Potassium", "钾", 39.098f, 2.03f, 2.75f, 0.82f, 0x8F40D4FFu, 2.05f, 0.009f, 0.24f, 0.88f, 0.09f, 0.18f, 0.00f, 0.28f},
    {20, "Ca", "Calcium", "钙", 40.078f, 1.76f, 2.31f, 1.00f, 0x3DFF00FFu, 2.10f, 0.010f, 0.22f, 0.90f, 0.07f, 0.16f, 0.00f, 0.30f},
    {21, "Sc", "Scandium", "钪", 44.956f, 1.70f, 2.15f, 1.36f, 0xE6E6E6FFu, 2.25f, 0.012f, 0.19f, 0.93f, 0.06f, 0.13f, 0.00f, 0.32f},
    {22, "Ti", "Titanium", "钛", 47.867f, 1.60f, 2.11f, 1.54f, 0xBFC2C7FFu, 2.40f, 0.014f, 0.17f, 0.95f, 0.05f, 0.12f, 0.00f, 0.34f},
    {23, "V", "Vanadium", "钒", 50.942f, 1.53f, 2.07f, 1.63f, 0xA6A6ABFFu, 2.45f, 0.014f, 0.17f, 0.95f, 0.05f, 0.12f, 0.00f, 0.34f},
    {24, "Cr", "Chromium", "铬", 51.996f, 1.39f, 2.06f, 1.66f, 0x8A99C7FFu, 2.50f, 0.015f, 0.15f, 0.96f, 0.04f, 0.11f, 0.00f, 0.36f},
    {25, "Mn", "Manganese", "锰", 54.938f, 1.39f, 2.05f, 1.55f, 0x9C7AC7FFu, 2.40f, 0.014f, 0.18f, 0.94f, 0.05f, 0.13f, 0.00f, 0.33f},
    {26, "Fe", "Iron", "铁", 55.845f, 1.32f, 2.04f, 1.83f, 0xE06633FFu, 2.50f, 0.015f, 0.16f, 0.96f, 0.04f, 0.11f, 0.00f, 0.36f},
    {27, "Co", "Cobalt", "钴", 58.933f, 1.26f, 2.00f, 1.88f, 0xF090A0FFu, 2.45f, 0.014f, 0.15f, 0.96f, 0.04f, 0.10f, 0.00f, 0.36f},
    {28, "Ni", "Nickel", "镍", 58.693f, 1.24f, 1.97f, 1.91f, 0x50D050FFu, 2.42f, 0.014f, 0.14f, 0.97f, 0.04f, 0.10f, 0.00f, 0.38f},
    {29, "Cu", "Copper", "铜", 63.546f, 1.32f, 1.96f, 1.90f, 0xC88033FFu, 2.35f, 0.013f, 0.15f, 0.96f, 0.05f, 0.10f, 0.00f, 0.36f},
    {30, "Zn", "Zinc", "锌", 65.380f, 1.22f, 2.01f, 1.65f, 0x7D80B0FFu, 2.30f, 0.012f, 0.19f, 0.93f, 0.06f, 0.13f, 0.00f, 0.32f},
    {31, "Ga", "Gallium", "镓", 69.723f, 1.22f, 1.87f, 1.81f, 0xC28F8FFFu, 2.25f, 0.012f, 0.20f, 0.92f, 0.07f, 0.14f, 0.00f, 0.31f},
    {32, "Ge", "Germanium", "锗", 72.630f, 1.20f, 2.11f, 2.01f, 0x668F8FFFu, 3.60f, 0.040f, 0.09f, 0.32f, 0.46f, 0.12f, 0.00f, 0.60f},
    {33, "As", "Arsenic", "砷", 74.922f, 1.19f, 1.85f, 2.18f, 0xBD80E3FFu, 3.20f, 0.035f, 0.10f, 0.38f, 0.38f, 0.14f, 0.00f, 0.60f},
    {34, "Se", "Selenium", "硒", 78.971f, 1.20f, 1.90f, 2.55f, 0xFFA100FFu, 2.20f, 0.045f, 0.08f, 0.10f, 0.55f, 0.18f, 0.00f, 0.62f},
    {35, "Br", "Bromine", "溴", 79.904f, 1.20f, 1.85f, 2.96f, 0xA62929FFu, 1.60f, 0.035f, 0.06f, 0.00f, 0.66f, 0.16f, 0.00f, 0.58f},
    {36, "Kr", "Krypton", "氪", 83.798f, 1.16f, 2.02f, 3.00f, 0x5CB8D1FFu, 1.24f, 0.006f, 0.02f, 0.00f, 0.90f, 0.50f, 0.05f, 0.30f},
    {37, "Rb", "Rubidium", "铷", 85.468f, 2.20f, 3.03f, 0.82f, 0x702EB0FFu, 2.00f, 0.009f, 0.25f, 0.86f, 0.10f, 0.19f, 0.00f, 0.27f},
    {38, "Sr", "Strontium", "锶", 87.620f, 1.95f, 2.49f, 0.95f, 0x00FF00FFu, 2.05f, 0.010f, 0.23f, 0.89f, 0.08f, 0.17f, 0.00f, 0.29f},
    {39, "Y", "Yttrium", "钇", 88.906f, 1.90f, 2.32f, 1.22f, 0x94FFFFFFu, 2.20f, 0.012f, 0.20f, 0.92f, 0.06f, 0.14f, 0.00f, 0.31f},
    {40, "Zr", "Zirconium", "锆", 91.224f, 1.75f, 2.23f, 1.33f, 0x94E0E0FFu, 2.35f, 0.013f, 0.18f, 0.95f, 0.05f, 0.12f, 0.00f, 0.33f},
    {41, "Nb", "Niobium", "铌", 92.906f, 1.64f, 2.18f, 1.60f, 0x73C2C9FFu, 2.42f, 0.014f, 0.17f, 0.95f, 0.05f, 0.12f, 0.00f, 0.34f},
    {42, "Mo", "Molybdenum", "钼", 95.950f, 1.54f, 2.17f, 2.16f, 0x54B5B5FFu, 2.50f, 0.015f, 0.16f, 0.96f, 0.04f, 0.11f, 0.00f, 0.36f},
    {43, "Tc", "Technetium", "锝", 98.000f, 1.47f, 2.16f, 1.90f, 0x3B9E9EFFu, 2.45f, 0.014f, 0.17f, 0.95f, 0.04f, 0.12f, 0.00f, 0.35f},
    {44, "Ru", "Ruthenium", "钌", 101.070f, 1.46f, 2.13f, 2.20f, 0x248F8FFFu, 2.48f, 0.015f, 0.15f, 0.97f, 0.04f, 0.10f, 0.00f, 0.37f},
    {45, "Rh", "Rhodium", "铑", 102.910f, 1.42f, 2.10f, 2.28f, 0x0A7D8CFFu, 2.50f, 0.015f, 0.14f, 0.97f, 0.04f, 0.10f, 0.00f, 0.38f},
    {46, "Pd", "Palladium", "钯", 106.420f, 1.39f, 2.05f, 2.20f, 0x006985FFu, 2.45f, 0.014f, 0.15f, 0.96f, 0.04f, 0.10f, 0.00f, 0.37f},
    {47, "Ag", "Silver", "银", 107.870f, 1.45f, 2.03f, 1.93f, 0xC0C0C0FFu, 2.30f, 0.013f, 0.14f, 0.97f, 0.04f, 0.09f, 0.00f, 0.39f},
    {48, "Cd", "Cadmium", "镉", 112.410f, 1.44f, 2.18f, 1.69f, 0xFFD98FFFu, 2.25f, 0.012f, 0.19f, 0.93f, 0.06f, 0.13f, 0.00f, 0.32f},
    {49, "In", "Indium", "铟", 114.820f, 1.42f, 1.93f, 1.78f, 0xA67573FFu, 2.20f, 0.012f, 0.21f, 0.91f, 0.07f, 0.15f, 0.00f, 0.30f},
    {50, "Sn", "Tin", "锡", 118.710f, 1.39f, 2.17f, 1.96f, 0x668080FFu, 2.18f, 0.012f, 0.19f, 0.90f, 0.08f, 0.14f, 0.00f, 0.31f},
    {51, "Sb", "Antimony", "锑", 121.760f, 1.39f, 2.06f, 2.05f, 0x9E63B5FFu, 3.00f, 0.033f, 0.11f, 0.40f, 0.34f, 0.15f, 0.00f, 0.60f},
    {52, "Te", "Tellurium", "碲", 127.600f, 1.38f, 2.06f, 2.10f, 0xD47A00FFu, 2.90f, 0.032f, 0.12f, 0.35f, 0.36f, 0.16f, 0.00f, 0.60f},
    {53, "I", "Iodine", "碘", 126.900f, 1.39f, 1.98f, 2.66f, 0x940094FFu, 1.75f, 0.040f, 0.06f, 0.00f, 0.62f, 0.20f, 0.00f, 0.58f},
    {54, "Xe", "Xenon", "氙", 131.290f, 1.40f, 2.16f, 2.60f, 0x429EB0FFu, 1.25f, 0.007f, 0.02f, 0.00f, 0.90f, 0.50f, 0.05f, 0.30f},
    {55, "Cs", "Caesium", "铯", 132.910f, 2.44f, 3.43f, 0.79f, 0x57178FFFu, 2.00f, 0.009f, 0.26f, 0.85f, 0.11f, 0.20f, 0.00f, 0.26f},
    {56, "Ba", "Barium", "钡", 137.330f, 2.15f, 2.68f, 0.89f, 0x00C900FFu, 2.02f, 0.010f, 0.24f, 0.88f, 0.08f, 0.18f, 0.00f, 0.28f},
    {57, "La", "Lanthanum", "镧", 138.910f, 2.07f, 2.43f, 1.10f, 0x70D4FFFFu, 2.15f, 0.012f, 0.21f, 0.92f, 0.07f, 0.15f, 0.00f, 0.30f},
    {58, "Ce", "Cerium", "铈", 140.120f, 2.04f, 2.42f, 1.12f, 0xFFFFC7FFu, 2.16f, 0.012f, 0.21f, 0.92f, 0.07f, 0.15f, 0.00f, 0.30f},
    {59, "Pr", "Praseodymium", "镨", 140.910f, 2.03f, 2.40f, 1.13f, 0xD9FFC7FFu, 2.17f, 0.012f, 0.21f, 0.92f, 0.07f, 0.15f, 0.00f, 0.30f},
    {60, "Nd", "Neodymium", "钕", 144.240f, 2.01f, 2.39f, 1.14f, 0xC7FFC7FFu, 2.18f, 0.012f, 0.20f, 0.92f, 0.06f, 0.15f, 0.00f, 0.31f},
    {61, "Pm", "Promethium", "钷", 145.000f, 1.99f, 2.38f, 1.13f, 0xA3FFC7FFu, 2.18f, 0.012f, 0.20f, 0.92f, 0.06f, 0.15f, 0.00f, 0.31f},
    {62, "Sm", "Samarium", "钐", 150.360f, 1.98f, 2.36f, 1.17f, 0x8FFFC7FFu, 2.19f, 0.013f, 0.20f, 0.93f, 0.06f, 0.14f, 0.00f, 0.31f},
    {63, "Eu", "Europium", "铕", 151.960f, 1.98f, 2.35f, 1.20f, 0x61FFC7FFu, 2.20f, 0.013f, 0.20f, 0.93f, 0.06f, 0.14f, 0.00f, 0.31f},
    {64, "Gd", "Gadolinium", "钆", 157.250f, 1.96f, 2.34f, 1.20f, 0x45FFC7FFu, 2.21f, 0.013f, 0.19f, 0.93f, 0.06f, 0.14f, 0.00f, 0.32f},
    {65, "Tb", "Terbium", "铽", 158.930f, 1.94f, 2.33f, 1.10f, 0x30FFC7FFu, 2.22f, 0.013f, 0.19f, 0.93f, 0.06f, 0.14f, 0.00f, 0.32f},
    {66, "Dy", "Dysprosium", "镝", 162.500f, 1.92f, 2.31f, 1.22f, 0x1FFFC7FFu, 2.22f, 0.013f, 0.19f, 0.94f, 0.06f, 0.13f, 0.00f, 0.32f},
    {67, "Ho", "Holmium", "钬", 164.930f, 1.92f, 2.30f, 1.23f, 0x00FF9CFFu, 2.23f, 0.013f, 0.19f, 0.94f, 0.06f, 0.13f, 0.00f, 0.32f},
    {68, "Er", "Erbium", "铒", 167.260f, 1.89f, 2.29f, 1.24f, 0x00E675FFu, 2.24f, 0.013f, 0.18f, 0.94f, 0.05f, 0.13f, 0.00f, 0.33f},
    {69, "Tm", "Thulium", "铥", 168.930f, 1.90f, 2.27f, 1.25f, 0x00D452FFu, 2.24f, 0.013f, 0.18f, 0.94f, 0.05f, 0.13f, 0.00f, 0.33f},
    {70, "Yb", "Ytterbium", "镱", 173.050f, 1.87f, 2.26f, 1.10f, 0x00BF38FFu, 2.25f, 0.013f, 0.18f, 0.94f, 0.05f, 0.13f, 0.00f, 0.33f},
    {71, "Lu", "Lutetium", "镥", 174.970f, 1.87f, 2.24f, 1.27f, 0x00AB24FFu, 2.26f, 0.013f, 0.18f, 0.94f, 0.05f, 0.12f, 0.00f, 0.33f},
    {72, "Hf", "Hafnium", "铪", 178.490f, 1.75f, 2.23f, 1.30f, 0x4DC2FFFFu, 2.35f, 0.014f, 0.17f, 0.95f, 0.05f, 0.12f, 0.00f, 0.34f},
    {73, "Ta", "Tantalum", "钽", 180.950f, 1.70f, 2.22f, 1.50f, 0x4DA6FFFFu, 2.40f, 0.014f, 0.16f, 0.96f, 0.04f, 0.11f, 0.00f, 0.35f},
    {74, "W", "Tungsten", "钨", 183.840f, 1.62f, 2.21f, 2.36f, 0x2194D6FFu, 2.45f, 0.015f, 0.15f, 0.96f, 0.04f, 0.11f, 0.00f, 0.36f},
    {75, "Re", "Rhenium", "铼", 186.210f, 1.51f, 2.20f, 1.90f, 0x267DABFFu, 2.45f, 0.015f, 0.16f, 0.96f, 0.04f, 0.11f, 0.00f, 0.36f},
    {76, "Os", "Osmium", "锇", 190.230f, 1.44f, 2.19f, 2.20f, 0x266696FFu, 2.48f, 0.015f, 0.15f, 0.97f, 0.04f, 0.10f, 0.00f, 0.37f},
    {77, "Ir", "Iridium", "铱", 192.220f, 1.41f, 2.17f, 2.20f, 0x175487FFu, 2.50f, 0.015f, 0.14f, 0.97f, 0.04f, 0.10f, 0.00f, 0.38f},
    {78, "Pt", "Platinum", "铂", 195.080f, 1.36f, 2.13f, 2.28f, 0xD0D0E0FFu, 2.48f, 0.015f, 0.14f, 0.97f, 0.04f, 0.10f, 0.00f, 0.38f},
    {79, "Au", "Gold", "金", 196.970f, 1.36f, 2.14f, 2.54f, 0xFFD123FFu, 2.42f, 0.014f, 0.14f, 0.98f, 0.03f, 0.09f, 0.00f, 0.40f},
    {80, "Hg", "Mercury", "汞", 200.590f, 1.32f, 2.23f, 2.00f, 0xB8B8D0FFu, 2.20f, 0.013f, 0.22f, 0.90f, 0.07f, 0.16f, 0.00f, 0.30f},
    {81, "Tl", "Thallium", "铊", 204.380f, 1.45f, 1.96f, 1.62f, 0xA6544DFFu, 2.15f, 0.012f, 0.23f, 0.89f, 0.08f, 0.17f, 0.00f, 0.29f},
    {82, "Pb", "Lead", "铅", 207.200f, 1.46f, 2.02f, 2.33f, 0x575961FFu, 2.12f, 0.012f, 0.24f, 0.88f, 0.08f, 0.17f, 0.00f, 0.29f},
    {83, "Bi", "Bismuth", "铋", 208.980f, 1.48f, 2.07f, 2.02f, 0x9E4FB5FFu, 2.18f, 0.013f, 0.22f, 0.90f, 0.07f, 0.16f, 0.00f, 0.30f},
    {84, "Po", "Polonium", "钋", 209.000f, 1.40f, 1.97f, 2.00f, 0xAB5C00FFu, 2.20f, 0.013f, 0.21f, 0.91f, 0.07f, 0.15f, 0.00f, 0.31f},
    {85, "At", "Astatine", "砹", 210.000f, 1.50f, 2.02f, 2.20f, 0x754F45FFu, 1.85f, 0.040f, 0.07f, 0.00f, 0.60f, 0.22f, 0.00f, 0.56f},
    {86, "Rn", "Radon", "氡", 222.000f, 1.50f, 2.20f, 2.20f, 0x428296FFu, 1.26f, 0.008f, 0.02f, 0.00f, 0.90f, 0.50f, 0.05f, 0.30f},
    {87, "Fr", "Francium", "钫", 223.000f, 2.60f, 3.48f, 0.70f, 0x420066FFu, 2.00f, 0.009f, 0.26f, 0.85f, 0.12f, 0.20f, 0.00f, 0.25f},
    {88, "Ra", "Radium", "镭", 226.000f, 2.21f, 2.83f, 0.90f, 0x007D00FFu, 2.00f, 0.010f, 0.25f, 0.87f, 0.09f, 0.18f, 0.00f, 0.28f},
    {89, "Ac", "Actinium", "锕", 227.000f, 2.15f, 2.60f, 1.10f, 0x70ABFAFFu, 2.10f, 0.011f, 0.23f, 0.90f, 0.08f, 0.17f, 0.00f, 0.29f},
    {90, "Th", "Thorium", "钍", 232.040f, 2.06f, 2.37f, 1.30f, 0x00BAFFFFu, 2.15f, 0.012f, 0.22f, 0.91f, 0.07f, 0.16f, 0.00f, 0.30f},
    {91, "Pa", "Protactinium", "镤", 231.040f, 2.00f, 2.43f, 1.50f, 0x00A1FFFFu, 2.18f, 0.012f, 0.22f, 0.91f, 0.07f, 0.15f, 0.00f, 0.30f},
    {92, "U", "Uranium", "铀", 238.029f, 1.96f, 2.40f, 1.38f, 0x008FFFFFu, 2.20f, 0.013f, 0.21f, 0.92f, 0.07f, 0.15f, 0.00f, 0.31f},
    {93, "Np", "Neptunium", "镎", 237.000f, 1.90f, 2.39f, 1.36f, 0x0080FFFFu, 2.22f, 0.013f, 0.21f, 0.92f, 0.06f, 0.15f, 0.00f, 0.31f},
    {94, "Pu", "Plutonium", "钚", 244.000f, 1.87f, 2.43f, 1.28f, 0x006BFFFFu, 2.24f, 0.013f, 0.20f, 0.92f, 0.06f, 0.14f, 0.00f, 0.31f},
    {95, "Am", "Americium", "镅", 243.000f, 1.80f, 2.44f, 1.13f, 0x545CF2FFu, 2.25f, 0.013f, 0.20f, 0.93f, 0.06f, 0.14f, 0.00f, 0.31f},
    {96, "Cm", "Curium", "锔", 247.000f, 1.69f, 2.45f, 1.28f, 0x785CE3FFu, 2.26f, 0.013f, 0.20f, 0.93f, 0.06f, 0.14f, 0.00f, 0.31f},
    {97, "Bk", "Berkelium", "锫", 247.000f, 1.68f, 2.44f, 1.30f, 0x8A4FE3FFu, 2.27f, 0.013f, 0.19f, 0.93f, 0.06f, 0.14f, 0.00f, 0.32f},
    {98, "Cf", "Californium", "锎", 251.000f, 1.68f, 2.45f, 1.30f, 0xA136D4FFu, 2.28f, 0.013f, 0.19f, 0.93f, 0.06f, 0.13f, 0.00f, 0.32f},
    {99, "Es", "Einsteinium", "锿", 252.000f, 1.65f, 2.45f, 1.30f, 0xB31FD4FFu, 2.28f, 0.013f, 0.19f, 0.94f, 0.05f, 0.13f, 0.00f, 0.32f},
    {100, "Fm", "Fermium", "镄", 257.000f, 1.67f, 2.45f, 1.30f, 0xB31FBAFFu, 2.29f, 0.013f, 0.19f, 0.94f, 0.05f, 0.13f, 0.00f, 0.32f},
    {101, "Md", "Mendelevium", "钔", 258.000f, 1.73f, 2.46f, 1.30f, 0xB30DA6FFu, 2.29f, 0.013f, 0.19f, 0.94f, 0.05f, 0.13f, 0.00f, 0.32f},
    {102, "No", "Nobelium", "锘", 259.000f, 1.76f, 2.46f, 1.30f, 0xBD0D87FFu, 2.30f, 0.013f, 0.18f, 0.94f, 0.05f, 0.13f, 0.00f, 0.33f},
    {103, "Lr", "Lawrencium", "铹", 266.000f, 1.61f, 2.46f, 1.30f, 0xC70066FFu, 2.30f, 0.013f, 0.18f, 0.94f, 0.05f, 0.13f, 0.00f, 0.33f},
    {104, "Rf", "Rutherfordium", "𬬻", 267.000f, 1.57f, 2.40f, 1.30f, 0xCC0059FFu, 2.35f, 0.014f, 0.18f, 0.95f, 0.05f, 0.12f, 0.00f, 0.34f},
    {105, "Db", "Dubnium", "𬭊", 268.000f, 1.49f, 2.38f, 1.30f, 0xD1004FFFu, 2.38f, 0.014f, 0.17f, 0.95f, 0.05f, 0.12f, 0.00f, 0.34f},
    {106, "Sg", "Seaborgium", "𬭳", 269.000f, 1.43f, 2.36f, 1.30f, 0xD90045FFu, 2.40f, 0.014f, 0.17f, 0.95f, 0.05f, 0.12f, 0.00f, 0.34f},
    {107, "Bh", "Bohrium", "𬭛", 270.000f, 1.41f, 2.35f, 1.30f, 0xE00038FFu, 2.42f, 0.014f, 0.17f, 0.96f, 0.04f, 0.12f, 0.00f, 0.35f},
    {108, "Hs", "Hassium", "𬭶", 269.000f, 1.34f, 2.34f, 1.30f, 0xE6002EFFu, 2.44f, 0.015f, 0.16f, 0.96f, 0.04f, 0.11f, 0.00f, 0.35f},
    {109, "Mt", "Meitnerium", "鿏", 278.000f, 1.29f, 2.32f, 1.30f, 0xEB0026FFu, 2.46f, 0.015f, 0.16f, 0.96f, 0.04f, 0.11f, 0.00f, 0.36f},
    {110, "Ds", "Darmstadtium", "𫟼", 281.000f, 1.28f, 2.31f, 1.30f, 0xFF0026FFu, 2.46f, 0.015f, 0.16f, 0.96f, 0.04f, 0.11f, 0.00f, 0.36f},
    {111, "Rg", "Roentgenium", "𬬭", 282.000f, 1.21f, 2.30f, 1.30f, 0xFF0033FFu, 2.44f, 0.014f, 0.16f, 0.96f, 0.04f, 0.11f, 0.00f, 0.36f},
    {112, "Cn", "Copernicium", "鿔", 285.000f, 1.22f, 2.29f, 1.30f, 0xFF0040FFu, 2.30f, 0.013f, 0.20f, 0.92f, 0.06f, 0.14f, 0.00f, 0.32f},
    {113, "Nh", "Nihonium", "鿭", 286.000f, 1.36f, 2.28f, 1.30f, 0xFF004DFFu, 2.28f, 0.013f, 0.21f, 0.91f, 0.06f, 0.15f, 0.00f, 0.31f},
    {114, "Fl", "Flerovium", "𫓧", 289.000f, 1.43f, 2.27f, 1.30f, 0xFF005AFFu, 2.26f, 0.013f, 0.21f, 0.90f, 0.07f, 0.15f, 0.00f, 0.31f},
    {115, "Mc", "Moscovium", "镆", 290.000f, 1.62f, 2.26f, 1.30f, 0xFF0068FFu, 2.26f, 0.013f, 0.21f, 0.90f, 0.07f, 0.15f, 0.00f, 0.31f},
    {116, "Lv", "Livermorium", "𫟷", 293.000f, 1.75f, 2.25f, 1.30f, 0xFF0075FFu, 2.26f, 0.014f, 0.20f, 0.90f, 0.07f, 0.15f, 0.00f, 0.31f},
    {117, "Ts", "Tennessine", "鿬", 294.000f, 1.65f, 2.24f, 1.30f, 0xFF0082FFu, 1.90f, 0.040f, 0.08f, 0.10f, 0.55f, 0.20f, 0.00f, 0.55f},
    {118, "Og", "Oganesson", "鿫", 294.000f, 1.57f, 2.23f, 1.30f, 0xFF0090FFu, 1.30f, 0.008f, 0.03f, 0.00f, 0.90f, 0.50f, 0.05f, 0.30f},
};

static_assert(sizeof(kElements) / sizeof(kElements[0]) == 118,
              "the periodic table must contain exactly 118 elements, z = 1..118");

constexpr int kElementCount = static_cast<int>(sizeof(kElements) / sizeof(kElements[0]));

// ---------------------------------------------------------------- text helpers

inline char LowerAscii(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }
inline char UpperAscii(char c) { return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c; }
inline bool IsAsciiAlpha(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
inline bool IsAsciiSpace(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

std::string_view TrimAscii(std::string_view s) {
    std::size_t begin = 0;
    std::size_t end = s.size();
    while (begin < end && IsAsciiSpace(s[begin])) ++begin;
    while (end > begin && IsAsciiSpace(s[end - 1])) --end;
    return s.substr(begin, end - begin);
}

// Reduces user text to the canonical 1..2 letter symbol form: the leading run of
// ASCII letters, first letter upper case and second lower case. Everything after
// the letters (isotope counts, "+"/"-" charges, whitespace) is ignored, so
// "Fe3+", " fe " and "SI" become "Fe", "Fe" and "Si". Returns false when the
// text does not start with a letter (numbers, empty strings, CJK names).
bool CanonicalSymbol(std::string_view text, char out[3]) {
    const std::string_view t = TrimAscii(text);
    std::size_t letters = 0;
    while (letters < t.size() && IsAsciiAlpha(t[letters])) ++letters;
    if (letters == 0 || letters > 2) return false;
    out[0] = UpperAscii(t[0]);
    out[1] = (letters == 2) ? LowerAscii(t[1]) : '\0';
    out[2] = '\0';
    return true;
}

bool EqualsIgnoreCaseAscii(std::string_view a, const char* b) {
    std::size_t i = 0;
    for (; b[i] != '\0'; ++i) {
        if (i >= a.size() || LowerAscii(a[i]) != LowerAscii(b[i])) return false;
    }
    return i == a.size();
}

}  // namespace

// ---------------------------------------------------------------- public API

const ElementInfo& UnknownElement() {
    // z 0 / "X": neutral dielectric so unknown atoms still shade plausibly.
    static const ElementInfo kUnknown{0,  "X",   "Unknown", "未知", 0.0f,  0.77f,
                                      1.70f, 0.0f, 0x808080FFu, 1.52f, 0.016f, 0.05f,
                                      0.0f,  0.85f, 0.20f,     0.0f,  0.55f};
    return kUnknown;
}

const ElementInfo& GetElement(int z) {
    if (z < 1 || z > kElementCount) return UnknownElement();
    return kElements[z - 1];
}

const ElementInfo* FindElementBySymbol(std::string_view symbol) {
    char canonical[3];
    if (CanonicalSymbol(symbol, canonical)) {
        for (const ElementInfo& element : kElements) {
            if (std::strcmp(element.symbol, canonical) == 0) return &element;
        }
        return nullptr;
    }
    const std::string_view t = TrimAscii(symbol);
    if (t.size() >= 3) {
        for (const ElementInfo& element : kElements) {
            if (EqualsIgnoreCaseAscii(t, element.nameEn)) return &element;
        }
    }
    return nullptr;
}

int AtomicNumberFromText(std::string_view text) {
    if (const ElementInfo* element = FindElementBySymbol(text)) return element->z;

    const std::string_view t = TrimAscii(text);
    if (t.empty()) return 0;
    int value = 0;
    for (const char c : t) {
        if (c < '0' || c > '9') return 0;
        value = value * 10 + (c - '0');
        if (value > kElementCount) return 0;
    }
    return value;  // "0" stays 0, which is the documented failure value
}

int ElementCount() { return kElementCount; }

std::string ElementMassText(int z) {
    if (z < 1 || z > kElementCount) return {};
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.3f", static_cast<double>(kElements[z - 1].atomicMass));
    return std::string(buffer);
}

GemFamilyParams GemDefaultsFor(int z) {
    // The table rows already carry the per-family gem tuning (metals polish,
    // metalloids refract, nonmetal gems transmit, noble gases glow), so the
    // fallback returns exactly those values instead of duplicating a second,
    // drift-prone table. Unknown z keeps the neutral dielectric defaults.
    GemFamilyParams params;
    if (z < 1 || z > kElementCount) return params;
    const ElementInfo& element = kElements[z - 1];
    params.ior = element.ior;
    params.dispersion = element.dispersion;
    params.roughness = element.roughness;
    params.transmission = element.transmission;
    params.absorption = element.absorption;
    return params;
}

}  // namespace cx
