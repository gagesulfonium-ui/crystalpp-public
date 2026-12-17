// crystal++ — asymmetric unit, expanded unit cell and periodic bond table.
#pragma once

#include "Cell.h"
#include "Symmetry.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace cx {

enum class SourceFormat { Unknown, Cif, Xyz, Vesta, Poscar, Pdb };

const char* SourceFormatName(SourceFormat format);
const wchar_t* SourceFormatDisplayName(SourceFormat format);

// One atom site as written in the file (the asymmetric unit).
struct AtomSite {
    std::string label;
    std::string element = "X";
    int z = 0;
    DVec3 frac{0, 0, 0};
    DVec3 cart{0, 0, 0};
    double occupancy = 1.0;
    double uiso = 0.0;  // isotropic displacement, Å²
    bool hasUiso = false;
    std::string disorderGroup;     // _atom_site_disorder_group
    std::string disorderAssembly;  // _atom_site_disorder_assembly
    bool hasCartesian = false;
};

// One atom in the expanded unit cell.
struct Atom {
    DVec3 frac{0, 0, 0};
    DVec3 cart{0, 0, 0};
    int z = 0;
    int site = 0;
    int symOp = 0;
    float occupancy = 1.0f;
    bool generated = false;  // produced by a non-identity symmetry operation
};

// A periodic bond inside the unit cell: atom `b` participates through the
// lattice translation `shift` (i.e. b's Cartesian position plus shift · cell).
struct Bond {
    int a = -1;
    int b = -1;
    IVec3 shift{};
    float length = 0.0f;
    uint8_t order = 1;  // 1 single, 2 double, 3 triple, 4 aromatic, 0 hydrogen bond
    uint8_t flags = 0;
};

enum BondFlags : uint8_t {
    kBondFlagHydrogen = 1u << 0,
    kBondFlagImage = 1u << 1,       // one endpoint lies outside the primary cell
    kBondFlagValenceCapped = 1u << 2,
};

struct Structure {
    SourceFormat format = SourceFormat::Unknown;
    std::string title;
    std::string blockName;
    std::string spaceGroupName;
    std::string hallName;
    std::string formula;       // raw formula text from the file when available
    std::string cellContents;  // computed formula, e.g. "Na4 Cl4"
    std::string sourcePathUtf8;
    std::string note;          // parser/analysis notes shown in the UI
    std::string warnings;      // non-fatal parse warnings

    Cell cell;
    bool periodic = false;
    bool symmetryExpanded = false;
    bool truncated = false;  // parsing hit the site limit
    int spaceGroupNumber = 0;
    int symmetryOpCount = 0;

    std::vector<AtomSite> sites;
    std::vector<SymOp> symmetryOps;
    std::vector<Atom> atoms;
    std::vector<Bond> bonds;                 // periodic unit-cell bond table
    std::map<int, int> elementCounts;        // atomic number -> count in one cell
    std::vector<int> elementOrder;           // atomic numbers in appearance order

    DVec3 center{0, 0, 0};
    double boundRadius = 8.0;

    bool Empty() const { return atoms.empty() && sites.empty(); }
    int AtomCount() const { return static_cast<int>(atoms.size()); }
};

// Expands the asymmetric unit with the structure's symmetry operations (or an
// identity operation when none are present), de-duplicating special-position
// copies. Fills structure.atoms and marks symmetryExpanded.
void ExpandStructureSymmetry(Structure& structure, double mergeTolerance = 1e-3);

// Recomputes element counts/contents, centre and bounding radius, and the
// display formula. Call after every change to atoms.
void RefreshStructure(Structure& structure);

// True when two sites belong to mutually exclusive disorder groups inside the
// same assembly and therefore must not be bonded to each other.
bool SitesAreDisordered(const AtomSite& a, const AtomSite& b);

// A short one-line summary for tooltips and the window title.
std::string StructureSummaryLine(const Structure& structure);

// Formula from the current cell contents, e.g. "Na4Cl4" -> "Na₄Cl₄" in UTF-8.
std::string FormulaFromCounts(const std::map<int, int>& counts, const std::vector<int>& order);

}  // namespace cx
