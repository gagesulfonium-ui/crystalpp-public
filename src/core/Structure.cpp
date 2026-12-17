// crystal++ — asymmetric unit expansion, cell contents and display summary.
//
// ExpandStructureSymmetry is the bridge between what a file stores (a handful of
// asymmetric-unit sites plus symmetry operations) and what the renderer draws (a
// flat atom list for one unit cell). Special positions produce several
// operations at the same point, and a file may even spell out a complete orbit
// as separate sites; both collapse to one atom per (element, position) pair, so
// the multiplicity of every site is correct. A fractional grid keyed per element
// keeps the duplicate search linear in the number of operations even for
// 192-operation groups.
#include "Structure.h"

#include "ElementTable.h"
#include "Text.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cx {
namespace {

// Hard safety cap so a pathological file (many sites x 192 operations) cannot
// exhaust memory during expansion. The parser's site limit is the real guard.
constexpr size_t kMaxExpandedAtoms = 400000;

DVec3 WrapToUnit(const DVec3& frac) {
    DVec3 out;
    for (int i = 0; i < 3; ++i) {
        double value = frac[i];
        if (!std::isfinite(value)) value = 0.0;
        value -= std::floor(value);
        if (value >= 1.0) value -= 1.0;
        if (value < 0.0) value = 0.0;
        out[i] = value;
    }
    return out;
}

// Component-wise minimum image of a fractional displacement, in [-0.5, 0.5).
DVec3 WrapDeltaHalf(const DVec3& delta) {
    DVec3 out;
    for (int i = 0; i < 3; ++i) {
        double value = delta[i];
        value -= std::floor(value + 0.5);
        out[i] = value;
    }
    return out;
}

bool SameFractionalPosition(const DVec3& a, const DVec3& b, double tolerance) {
    const DVec3 delta = WrapDeltaHalf(DVec3(a.x - b.x, a.y - b.y, a.z - b.z));
    return std::fabs(delta.x) <= tolerance && std::fabs(delta.y) <= tolerance &&
           std::fabs(delta.z) <= tolerance;
}

// Uniform fractional bucket grid. The bucket edge is >= the merge tolerance, so
// a duplicate is always in the 3x3x3 neighbourhood of its bucket; indices wrap
// modulo the grid size to make the search periodic across the cell boundary.
class FractionalGrid {
public:
    bool Configured() const { return configured_; }

    void Configure(double tolerance) {
        const double clamped = std::clamp(tolerance, 1e-9, 0.5);
        int size = 1;
        if (clamped < 0.5) {
            const double edges = std::floor(1.0 / clamped);
            if (edges >= 1.0 && edges < 1e6) size = static_cast<int>(edges);
        }
        for (int i = 0; i < 3; ++i) size_[i] = std::max(size, 1);
        buckets_.clear();
        configured_ = true;
    }

    void Insert(const DVec3& frac, int index) {
        int bucket[3];
        BucketOf(frac, bucket);
        buckets_[Key(bucket[0], bucket[1], bucket[2])].push_back(index);
    }

    // Returns the index of an existing point within `tolerance`, or -1.
    int FindNear(const DVec3& frac, double tolerance, const std::vector<DVec3>& positions) const {
        int bucket[3];
        BucketOf(frac, bucket);
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const int bx = Wrap(bucket[0] + dx, size_[0]);
                    const int by = Wrap(bucket[1] + dy, size_[1]);
                    const int bz = Wrap(bucket[2] + dz, size_[2]);
                    const auto it = buckets_.find(Key(bx, by, bz));
                    if (it == buckets_.end()) continue;
                    for (int candidate : it->second) {
                        if (candidate < 0 || static_cast<size_t>(candidate) >= positions.size()) continue;
                        if (SameFractionalPosition(frac, positions[static_cast<size_t>(candidate)], tolerance)) {
                            return candidate;
                        }
                    }
                }
            }
        }
        return -1;
    }

private:
    static int Wrap(int value, int modulo) {
        if (modulo <= 1) return 0;
        int wrapped = value % modulo;
        if (wrapped < 0) wrapped += modulo;
        return wrapped;
    }

    void BucketOf(const DVec3& frac, int out[3]) const {
        for (int i = 0; i < 3; ++i) {
            const double scaled = std::floor(frac[i] * static_cast<double>(size_[i]));
            int index = static_cast<int>(scaled);
            out[i] = Wrap(index, size_[i]);
        }
    }

    int64_t Key(int x, int y, int z) const {
        return (static_cast<int64_t>(x) * size_[1] + y) * size_[2] + z;
    }

    std::unordered_map<int64_t, std::vector<int>> buckets_;
    int size_[3] = {1, 1, 1};
    bool configured_ = false;
};

std::string ElementSymbol(int z) {
    const ElementInfo& element = GetElement(z);
    return element.symbol != nullptr ? std::string(element.symbol) : std::string("X");
}

void AppendSubscript(std::string& out, int count) {
    if (count <= 1) return;
    const std::string digits = std::to_string(count);
    for (char digit : digits) {
        if (digit < '0' || digit > '9') continue;
        AppendUtf8(out, static_cast<char32_t>(0x2080 + (digit - '0')));
    }
}

// Hill-like ranking: carbon first, then hydrogen, then alphabetical by symbol.
int HillRank(int z) {
    if (z == 6) return 0;
    if (z == 1) return 1;
    return 2;
}

}  // namespace

// ------------------------------------------------------------------ format names
const char* SourceFormatName(SourceFormat format) {
    switch (format) {
    case SourceFormat::Cif: return "CIF";
    case SourceFormat::Xyz: return "XYZ";
    case SourceFormat::Vesta: return "VESTA";
    case SourceFormat::Poscar: return "POSCAR";
    case SourceFormat::Pdb: return "PDB";
    default: return "Unknown";
    }
}

const wchar_t* SourceFormatDisplayName(SourceFormat format) {
    switch (format) {
    case SourceFormat::Cif: return L"CIF";
    case SourceFormat::Xyz: return L"XYZ";
    case SourceFormat::Vesta: return L"VESTA";
    case SourceFormat::Poscar: return L"POSCAR";
    case SourceFormat::Pdb: return L"PDB";
    default: return L"Unknown";
    }
}

// ------------------------------------------------------------------ expansion
void ExpandStructureSymmetry(Structure& structure, double mergeTolerance) {
    structure.symmetryOpCount = static_cast<int>(structure.symmetryOps.size());
    structure.symmetryExpanded = false;
    for (const SymOp& op : structure.symmetryOps) {
        if (!op.IsIdentity()) {
            structure.symmetryExpanded = true;
            break;
        }
    }
    if (structure.sites.empty()) {
        // A parser may have filled the display atoms directly (e.g. a molecule
        // without a cell); never destroy that work.
        return;
    }

    structure.atoms.clear();
    const double tolerance = std::max(mergeTolerance, 1e-9);

    if (!structure.cell.valid) {
        // No cell: one display atom per site, using the Cartesian coordinates the
        // file provided when it had them.
        structure.symmetryExpanded = false;
        structure.atoms.reserve(structure.sites.size());
        for (size_t siteIndex = 0; siteIndex < structure.sites.size(); ++siteIndex) {
            const AtomSite& site = structure.sites[siteIndex];
            if (!(site.occupancy > 0.0)) continue;
            Atom atom;
            atom.frac = site.frac;
            atom.cart = site.hasCartesian ? site.cart : structure.cell.ToCart(site.frac);
            atom.z = site.z;
            atom.site = static_cast<int>(siteIndex);
            atom.symOp = 0;
            atom.occupancy = static_cast<float>(site.occupancy);
            atom.generated = false;
            structure.atoms.push_back(atom);
        }
        return;
    }

    std::vector<SymOp> identityOnly;
    const std::vector<SymOp>* operations = &structure.symmetryOps;
    if (operations->empty()) {
        identityOnly.push_back(SymOp{});
        operations = &identityOnly;
        structure.symmetryExpanded = false;
    }

    // One display atom per (element, fractional position) pair for the whole
    // cell, not just per site: a file that writes a complete orbit as sites (or
    // two operations of one site landing on a special position) collapses to a
    // single atom, which is what the renderer must draw.
    struct Copy {
        DVec3 frac;
        int site = 0;
        int opIndex = 0;
        int z = 0;
        double occupancy = 1.0;
    };

    std::unordered_map<int, FractionalGrid> grids;  // one spatial hash per element
    std::vector<Copy> copies;
    std::vector<DVec3> positions;
    copies.reserve(std::min<size_t>(kMaxExpandedAtoms, structure.sites.size() * operations->size()));

    const size_t opCount = operations->size();
    std::vector<uint8_t> opIsIdentity(opCount, 0);
    for (size_t i = 0; i < opCount; ++i) {
        opIsIdentity[i] = (*operations)[i].IsIdentity() ? 1 : 0;
    }
    for (size_t siteIndex = 0; siteIndex < structure.sites.size() && !structure.truncated;
         ++siteIndex) {
        const AtomSite& site = structure.sites[siteIndex];
        if (!(site.occupancy > 0.0)) continue;
        FractionalGrid& grid = grids[site.z];
        if (!grid.Configured()) grid.Configure(tolerance);
        for (size_t opIndex = 0; opIndex < opCount; ++opIndex) {
            const DVec3 frac = WrapToUnit((*operations)[opIndex].Apply(site.frac));
            const int existing = grid.FindNear(frac, tolerance, positions);
            if (existing >= 0) {
                Copy& copy = copies[static_cast<size_t>(existing)];
                copy.occupancy = std::max(copy.occupancy, site.occupancy);
                // Prefer the identity image of a site as the representative: it is
                // the coordinate exactly as written in the file, which keeps
                // Atom::site / Atom::generated meaningful for files that list
                // several points of one orbit as separate sites.
                if (opIsIdentity[opIndex] && !opIsIdentity[static_cast<size_t>(copy.opIndex)]) {
                    copy.site = static_cast<int>(siteIndex);
                    copy.opIndex = static_cast<int>(opIndex);
                }
                continue;
            }
            if (copies.size() >= kMaxExpandedAtoms) {
                structure.truncated = true;
                break;
            }
            grid.Insert(frac, static_cast<int>(copies.size()));
            Copy copy;
            copy.frac = frac;
            copy.site = static_cast<int>(siteIndex);
            copy.opIndex = static_cast<int>(opIndex);
            copy.z = site.z;
            copy.occupancy = site.occupancy;
            copies.push_back(copy);
            positions.push_back(frac);
        }
    }

    structure.atoms.reserve(copies.size());
    for (const Copy& copy : copies) {
        Atom atom;
        atom.frac = copy.frac;
        atom.cart = structure.cell.ToCart(copy.frac);
        atom.z = copy.z;
        atom.site = copy.site;
        atom.symOp = copy.opIndex;
        atom.occupancy = static_cast<float>(copy.occupancy);
        atom.generated = !opIsIdentity[static_cast<size_t>(copy.opIndex)];
        structure.atoms.push_back(atom);
    }
}

// ------------------------------------------------------------------ refresh
void RefreshStructure(Structure& structure) {
    if (structure.cell.valid) {
        for (Atom& atom : structure.atoms) atom.cart = structure.cell.ToCart(atom.frac);
    }

    structure.elementCounts.clear();
    structure.elementOrder.clear();
    for (const Atom& atom : structure.atoms) {
        const auto inserted = structure.elementCounts.emplace(atom.z, 0);
        inserted.first->second += 1;
        if (inserted.second) structure.elementOrder.push_back(atom.z);
    }
    structure.cellContents = FormulaFromCounts(structure.elementCounts, structure.elementOrder);
    if (structure.formula.empty()) structure.formula = structure.cellContents;

    if (structure.atoms.empty()) {
        structure.center = structure.cell.valid ? structure.cell.Center() : DVec3(0.0, 0.0, 0.0);
        structure.boundRadius =
            structure.cell.valid ? std::max(1.0, structure.cell.Diagonal() * 0.5 + 1.0) : 8.0;
        return;
    }

    DVec3 sum(0.0, 0.0, 0.0);
    for (const Atom& atom : structure.atoms) sum += atom.cart;
    structure.center = sum / static_cast<double>(structure.atoms.size());

    double maxDistanceSq = 0.0;
    for (const Atom& atom : structure.atoms) {
        maxDistanceSq = std::max(maxDistanceSq, LengthSq(atom.cart - structure.center));
    }
    structure.boundRadius = std::max(1.0, std::sqrt(maxDistanceSq) + 1.0);
}

// ------------------------------------------------------------------ disorder / summary
bool SitesAreDisordered(const AtomSite& a, const AtomSite& b) {
    auto isActiveGroup = [](const std::string& g) {
        return !g.empty() && g != "." && g != "?" && g != "0";
    };
    if (!isActiveGroup(a.disorderGroup) || !isActiveGroup(b.disorderGroup)) return false;
    auto normAssembly = [](const std::string& s) -> std::string_view {
        return (s == "." || s == "?") ? std::string_view() : std::string_view(s);
    };
    return normAssembly(a.disorderAssembly) == normAssembly(b.disorderAssembly) &&
           a.disorderGroup != b.disorderGroup;
}

std::string StructureSummaryLine(const Structure& structure) {
    std::vector<std::string> parts;
    const std::string& formula =
        !structure.cellContents.empty() ? structure.cellContents : structure.formula;
    if (!formula.empty()) parts.push_back(formula);
    if (!structure.spaceGroupName.empty()) {
        parts.push_back(structure.spaceGroupName);
    } else if (structure.spaceGroupNumber > 0) {
        parts.push_back("SG #" + FormatInteger(structure.spaceGroupNumber));
    }
    const int atomCount = structure.AtomCount();
    if (atomCount > 0) {
        parts.push_back(FormatInteger(atomCount) + (atomCount == 1 ? " atom" : " atoms"));
    }
    if (parts.empty()) return "Empty structure";
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i != 0) out += " \u00B7 ";  // UTF-8 middle dot
        out += parts[i];
    }
    return out;
}

// ------------------------------------------------------------------ formula
std::string FormulaFromCounts(const std::map<int, int>& counts, const std::vector<int>& order) {
    std::vector<int> sequence;
    sequence.reserve(counts.size());

    std::vector<int> ordered;
    ordered.reserve(order.size());
    for (int z : order) {
        if (counts.find(z) == counts.end()) continue;
        if (std::find(ordered.begin(), ordered.end(), z) != ordered.end()) continue;
        ordered.push_back(z);
    }

    std::vector<int> remaining;
    remaining.reserve(counts.size());
    for (const auto& entry : counts) {
        if (std::find(ordered.begin(), ordered.end(), entry.first) == ordered.end()) {
            remaining.push_back(entry.first);
        }
    }
    std::sort(remaining.begin(), remaining.end(), [](int a, int b) {
        const int rankA = HillRank(a);
        const int rankB = HillRank(b);
        if (rankA != rankB) return rankA < rankB;
        return ElementSymbol(a) < ElementSymbol(b);
    });

    // Respect the caller's appearance order first, then Hill-order the rest.
    sequence.insert(sequence.end(), ordered.begin(), ordered.end());
    sequence.insert(sequence.end(), remaining.begin(), remaining.end());

    std::string out;
    for (int z : sequence) {
        const auto it = counts.find(z);
        if (it == counts.end() || it->second <= 0) continue;
        out += ElementSymbol(z);
        AppendSubscript(out, it->second);
    }
    return out;
}

}  // namespace cx
