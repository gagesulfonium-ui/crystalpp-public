// crystal++ — core sanity tests (console binary, not part of the app).
#include "core/AsyncJobs.h"
#include "core/Bonding.h"
#include "core/Cell.h"
#include "core/ElementTable.h"
#include "core/Parsers.h"
#include "core/SceneBuilder.h"
#include "core/Symmetry.h"
#include "core/Topology.h"
#include "core/Text.h"
#include "core/SpaceGroupData.h"

#include <array>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

int gFailures = 0;

void Check(bool condition, const char* message) {
    if (!condition) {
        ++gFailures;
        std::printf("FAIL: %s\n", message);
    }
}

bool Nearly(double a, double b, double tolerance = 1e-6) { return std::fabs(a - b) <= tolerance; }

void TestCells() {
    cx::Cell cubic;
    Check(cubic.SetFromParameters(5.0, 5.0, 5.0, 90, 90, 90), "cubic cell");
    Check(Nearly(cubic.volume, 125.0, 1e-6), "cubic volume");
    const cx::DVec3 frac(0.23, 0.41, 0.67);
    const cx::DVec3 roundTrip = cubic.ToFrac(cubic.ToCart(frac));
    Check(Nearly(roundTrip.x, frac.x, 1e-9) && Nearly(roundTrip.y, frac.y, 1e-9) &&
              Nearly(roundTrip.z, frac.z, 1e-9),
          "cell round trip");

    cx::Cell triclinic;
    Check(triclinic.SetFromParameters(6.2, 7.1, 8.3, 78.0, 84.0, 102.0), "triclinic cell");
    const cx::DVec3 a(0.1, 0.2, 0.3);
    const cx::DVec3 b(0.8, 0.1, 0.6);
    cx::IVec3 shift;
    const cx::DVec3 delta = triclinic.MinimumImage(triclinic.ToCart(a), triclinic.ToCart(b), &shift);
    double best = 1e30;
    for (int x = -2; x <= 2; ++x)
        for (int y = -2; y <= 2; ++y)
            for (int z = -2; z <= 2; ++z) {
                const cx::DVec3 candidate =
                    triclinic.ToCart(b) - triclinic.ToCart(a) +
                    triclinic.av * static_cast<double>(x) + triclinic.bv * static_cast<double>(y) +
                    triclinic.cv * static_cast<double>(z);
                best = std::min(best, Length(candidate));
            }
    Check(Nearly(Length(delta), best, 1e-6), "triclinic minimum image");
}

void TestStructure(const wchar_t* path, size_t expectedAtoms, const char* label) {
    cx::Structure structure;
    cx::ParseError error;
    if (!cx::LoadStructureFile(path, structure, error)) {
        ++gFailures;
        std::printf("FAIL: cannot load %s (%s)\n", label, error.message.c_str());
        return;
    }
    Check(structure.atoms.size() == expectedAtoms, label);
    Check(!structure.bonds.empty(), "bonds built");
    std::printf("ok: %-28s atoms=%zu bonds=%zu sg=%s\n", label, structure.atoms.size(), structure.bonds.size(),
                structure.spaceGroupName.c_str());
}

void TestScene(const wchar_t* path) {
    cx::Structure structure;
    cx::ParseError error;
    if (!cx::LoadStructureFile(path, structure, error)) {
        ++gFailures;
        std::printf("FAIL: scene load\n");
        return;
    }
    cx::SceneParams params;
    params.supercell = cx::IVec3(2, 2, 2);
    params.includeBoundary = true;
    params.buildPolyhedra = true;
    cx::SceneModel scene;
    if (!cx::BuildScene(structure, params, scene, nullptr)) {
        ++gFailures;
        std::printf("FAIL: scene build\n");
        return;
    }
    Check(scene.atoms.size() > structure.atoms.size() * 8 - 1, "scene atom count");
    Check(!scene.bonds.empty(), "scene bonds");
    Check(scene.bounds.Valid(), "scene bounds");
    std::printf("ok: scene atoms=%zu boundary=%d bonds=%zu polyhedra=%zu %.1f ms\n", scene.atoms.size(),
                scene.stats.boundaryAtoms, scene.bonds.size(), scene.polyhedra.size(), scene.stats.buildMs);
}

void TestElements() {
    Check(cx::ElementCount() == 118, "element count");
    Check(cx::GetElement(6).z == 6, "carbon lookup");
    Check(cx::AtomicNumberFromText("Si") == 14, "symbol lookup");
    Check(cx::AtomicNumberFromText("14") == 14, "number lookup");
    for (int z = 1; z <= 118; ++z) {
        const cx::ElementInfo& element = cx::GetElement(z);
        if (element.z != z) {
            ++gFailures;
            std::printf("FAIL: element %d has z %d\n", z, element.z);
        }
    }
}

void TestText() {
    double value = 0.0;
    double sigma = 0.0;
    Check(cx::ParseNumberWithSigma("1.234(5)", value, &sigma), "sigma parse");
    Check(Nearly(value, 1.234) && Nearly(sigma, 0.0005), "sigma value");
    const std::wstring wide = L"晶体 crystal++";
    Check(cx::WideToUtf8(wide) == "晶体 crystal++", "utf8 round trip");
}

// ---------------------------------------------------------------- space groups
std::array<int, 12> SymmetryKey(const cx::SymOp& op) {
    std::array<int, 12> key{};
    int index = 0;
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) key[index++] = op.r[row][column];
    }
    for (int axis = 0; axis < 3; ++axis) {
        int quarters = static_cast<int>(std::lround(op.t[axis] * 24.0)) % 24;
        if (quarters < 0) quarters += 24;
        key[index++] = quarters;
    }
    return key;
}

void TestSpaceGroupDatabase() {
    // Decode every Hall setting and verify the basic group invariants.
    const int settingCount = cx::SpaceGroupSettingCount();
    Check(settingCount == 530, "530 Hall settings");
    int totalOps = 0;
    for (int setting = 0; setting < settingCount; ++setting) {
        const std::vector<cx::SymOp> ops = cx::SpaceGroupOperationsForSetting(setting);
        const int number = cx::SpaceGroupSettingITNumber(setting);
        Check(!ops.empty(), "setting operations");
        Check(number >= 1 && number <= 230, "setting IT number");
        bool identity = false;
        for (const cx::SymOp& op : ops) {
            if (op.IsIdentity()) identity = true;
            for (int axis = 0; axis < 3; ++axis) {
                Check(op.t[axis] >= -1e-9 && op.t[axis] <= 1.0 + 1e-9, "translation range");
            }
        }
        Check(identity, "identity operation present");
        totalOps += static_cast<int>(ops.size());
    }
    Check(totalOps == cx::symdb::kOperationCount, "operation table size");

    // Every space group has a default setting that forms a closed group and has
    // the expected general-position multiplicity.
    int groupCount = 0;
    for (int number = 1; number <= 230; ++number) {
        const std::vector<cx::SymOp> ops = cx::BuiltinSpaceGroupOperations(number);
        if (ops.empty()) {
            ++gFailures;
            std::printf("FAIL: space group %d has no default operations\n", number);
            continue;
        }
        ++groupCount;
        std::set<std::array<int, 12>> keys;
        for (const cx::SymOp& op : ops) keys.insert(SymmetryKey(op));
        Check(keys.size() == ops.size(), "distinct operations");
        const cx::DVec3 generic(0.137, 0.283, 0.419);
        std::set<std::array<int, 12>> orbit;
        for (const cx::SymOp& op : ops) {
            cx::SymOp point;
            point.t[0] = op.Apply(generic).x;
            point.t[1] = op.Apply(generic).y;
            point.t[2] = op.Apply(generic).z;
            orbit.insert(SymmetryKey(point));
        }
        Check(orbit.size() == ops.size(), "general position multiplicity");
        int composed = 0;
        for (const cx::SymOp& a : ops) {
            for (const cx::SymOp& b : ops) {
                cx::SymOp c;
                for (int row = 0; row < 3; ++row) {
                    for (int column = 0; column < 3; ++column) {
                        int value = 0;
                        for (int k = 0; k < 3; ++k) value += a.r[row][k] * b.r[k][column];
                        c.r[row][column] = value;
                    }
                    double translation = a.t[row];
                    for (int k = 0; k < 3; ++k) translation += a.r[row][k] * b.t[k];
                    c.t[row] = translation - std::floor(translation);
                }
                if (keys.find(SymmetryKey(c)) == keys.end()) ++composed;
            }
        }
        if (composed != 0) {
            ++gFailures;
            std::printf("FAIL: space group %d not closed (%d products)\n", number, composed);
        }
    }
    Check(groupCount == 230, "230 space groups");

    // Symbol and Hall resolution.
    Check(cx::SpaceGroupNumberFromSymbol("F m -3 m") == 225, "symbol Fm-3m");
    Check(cx::SpaceGroupNumberFromSymbol("Fm-3m") == 225, "short symbol Fm-3m");
    Check(cx::SpaceGroupNumberFromSymbol("P 21/c") == 14, "symbol P21/c");
    Check(cx::SpaceGroupNumberFromSymbol("P 1 21/c 1") == 14, "full symbol P21/c");
    Check(cx::SpaceGroupNumberFromSymbol("R -3 c") == 167, "symbol R-3c");
    Check(cx::SpaceGroupNumberFromSymbol("P n m a") == 62, "symbol Pnma");
    Check(cx::SpaceGroupNumberFromSymbol("I a -3 d") == 230, "symbol Ia-3d");
    Check(cx::SpaceGroupNumberFromSymbol("#227") == 227, "numeric symbol");
    Check(cx::SpaceGroupNumberFromSymbol("Fd-3m :2") == 227, "symbol with origin choice");
    Check(cx::SpaceGroupNumberFromSymbol("not a group") == 0, "unknown symbol");
    const int hall = cx::SpaceGroupSettingFromHall("-F 4 2 3");
    Check(hall >= 0 && cx::SpaceGroupSettingITNumber(hall) == 225, "hall -F 4 2 3");

    // Diamond origin-choice heuristic: (0,0,0) is 8a only in choice 1.
    const std::vector<int> settings227 = cx::SpaceGroupSettingsForNumber(227);
    Check(settings227.size() == 2, "Fd-3m has two origin choices");
    int choice1 = -1;
    int choice2 = -1;
    for (int setting : settings227) {
        if (cx::SpaceGroupSettingChoice(setting) == "1") choice1 = setting;
        if (cx::SpaceGroupSettingChoice(setting) == "2") choice2 = setting;
    }
    Check(choice1 >= 0 && choice2 >= 0, "origin choice settings");
    if (choice1 >= 0 && choice2 >= 0) {
        const cx::DVec3 origin(0.0, 0.0, 0.0);
        auto orbitSize = [&](int setting) {
            std::set<std::array<int, 12>> unique;
            for (const cx::SymOp& op : cx::SpaceGroupOperationsForSetting(setting)) {
                const cx::DVec3 p = op.Apply(origin);
                cx::SymOp point;
                point.t[0] = p.x - std::floor(p.x);
                point.t[1] = p.y - std::floor(p.y);
                point.t[2] = p.z - std::floor(p.z);
                unique.insert(SymmetryKey(point));
            }
            return static_cast<int>(unique.size());
        };
        Check(orbitSize(choice1) == 8, "diamond 8a in origin choice 1");
        Check(orbitSize(choice2) == 16, "origin 0 is general in origin choice 2");
    }
}

// ---------------------------------------------------------------- CIF features
cx::Structure ParseCifTextChecked(const std::string& text, const char* label) {
    cx::Structure structure;
    cx::ParseError error;
    if (!cx::ParseCifText(text, structure, error, cx::ParseOptions{})) {
        ++gFailures;
        std::printf("FAIL: %s (%s line %d)\n", label, error.message.c_str(), error.line);
    }
    return structure;
}

void TestCifFeatures() {
    const std::string header = R"(data_test
_cell_length_a 5.640(2)
_cell_length_b 5.640(2)
_cell_length_c 5.640(2)
_cell_angle_alpha 90
_cell_angle_beta 90
_cell_angle_gamma 90
)";
    const std::string sites = R"(loop_
_atom_site_label
_atom_site_type_symbol
_atom_site_fract_x
_atom_site_fract_y
_atom_site_fract_z
_atom_site_occupancy
Na1 Na 0 0 0 1
Cl1 Cl 0.5 0 0 1
)";

    // Space group from the H-M symbol only.
    {
        const cx::Structure s = ParseCifTextChecked(
            header + "_symmetry_space_group_name_H-M 'F m -3 m'\n" + sites, "symbol-only CIF");
        Check(s.atoms.size() == 8, "Fm-3m symbol expansion");
        Check(s.spaceGroupNumber == 225, "symbol maps to 225");
        Check(s.symmetryOps.size() == 192, "symbol provides 192 operations");
    }
    // Space group from the IT number only.
    {
        const cx::Structure s = ParseCifTextChecked(
            header + "_symmetry_Int_Tables_number 225\n" + sites, "IT-number CIF");
        Check(s.atoms.size() == 8, "Fm-3m number expansion");
    }
    // Space group from the Hall symbol only.
    {
        const cx::Structure s = ParseCifTextChecked(
            header + "_space_group_name_Hall '-F 4 2 3'\n" + sites, "Hall CIF");
        Check(s.atoms.size() == 8, "Fm-3m Hall expansion");
        Check(s.spaceGroupNumber == 225, "Hall maps to 225");
    }
    // Rutile: P42/mnm with only the number, no symmetry loop.
    {
        const std::string rutile = R"(data_rutile
_cell_length_a 4.5941
_cell_length_b 4.5941
_cell_length_c 2.9589
_cell_angle_alpha 90
_cell_angle_beta 90
_cell_angle_gamma 90
_space_group_IT_number 136
loop_
_atom_site_label
_atom_site_type_symbol
_atom_site_fract_x
_atom_site_fract_y
_atom_site_fract_z
Ti1 Ti 0 0 0
O1 O 0.3053(12) 0.3053(12) 0
)";
        const cx::Structure s = ParseCifTextChecked(rutile, "rutile letter");
        Check(s.atoms.size() == 6, "rutile expansion (6 atoms)");
        Check(s.cell.a > 4.59 && s.cell.a < 4.60, "uncertainty number in cell");
    }
    // Diamond with origin choice detection from the site multiplicity.
    {
        const std::string diamondC = header + "_symmetry_Int_Tables_number 227\n" + R"(loop_
_atom_site_label
_atom_site_type_symbol
_atom_site_fract_x
_atom_site_fract_y
_atom_site_fract_z
C1 C 0 0 0
)";
        const cx::Structure s = ParseCifTextChecked(diamondC, "diamond number only");
        Check(s.atoms.size() == 8, "Fd-3m origin choice 1 detected from 8a");
    }
    // Origin choice 2 written explicitly with an 8a site at (1/8,1/8,1/8).
    {
        const std::string cif = header + "_symmetry_space_group_name_H-M 'F d -3 m :2'\n" + R"(loop_
_atom_site_label
_atom_site_type_symbol
_atom_site_fract_x
_atom_site_fract_y
_atom_site_fract_z
C1 C 0.125 0.125 0.125
)";
        const cx::Structure s = ParseCifTextChecked(cif, "diamond origin choice 2");
        Check(s.atoms.size() == 8, "Fd-3m choice 2 explicit");
    }
    // An identity-only symmetry loop must not suppress the space group.
    {
        const std::string cif = header + "_symmetry_Int_Tables_number 225\n" + R"(loop_
_symmetry_equiv_pos_as_xyz
'x,y,z'
)" + sites;
        const cx::Structure s = ParseCifTextChecked(cif, "identity-only symmetry");
        Check(s.atoms.size() == 8, "identity-only operations replaced by database");
    }
    // A malformed/unknown symbol must stay in P1 instead of failing.
    {
        const std::string cif = header + "_symmetry_space_group_name_H-M 'X y z'\n" + sites;
        const cx::Structure s = ParseCifTextChecked(cif, "unknown symbol");
        Check(s.atoms.size() == 2, "unknown symbol keeps supplied sites");
        Check(s.spaceGroupNumber == 0, "unknown symbol has no number");
    }
    // Multi data block: the block with a cell and atom sites wins.
    {
        const std::string cif = R"(data_empty
_cell_length_a 99
data_full
_cell_length_a 5.640
_cell_length_b 5.640
_cell_length_c 5.640
_cell_angle_alpha 90
_cell_angle_beta 90
_cell_angle_gamma 90
_symmetry_Int_Tables_number 225
loop_
_atom_site_label
_atom_site_type_symbol
_atom_site_fract_x
_atom_site_fract_y
_atom_site_fract_z
Na1 Na 0 0 0
Cl1 Cl 0.5 0 0
)";
        const cx::Structure s = ParseCifTextChecked(cif, "multi block");
        Check(s.atoms.size() == 8, "multi-block selection");
    }
}

void TestStructureExport(const std::wstring& libraryDirectory) {
    namespace fs = std::filesystem;
    cx::Structure source;
    cx::ParseError error;
    if (!cx::LoadStructureFile(libraryDirectory + L"/halite.cif", source, error, cx::ParseOptions{})) {
        ++gFailures;
        std::printf("FAIL: export source (%s)\n", error.message.c_str());
        return;
    }
    const fs::path directory = fs::temp_directory_path();
    const fs::path cifPath = directory / L"crystalpp_roundtrip.cif";
    const fs::path xyzPath = directory / L"crystalpp_roundtrip.xyz";
    std::string saveError;
    Check(cx::SaveStructureToCif(source, cifPath.wstring(), &saveError), "save CIF");
    Check(cx::SaveStructureToXyz(source, xyzPath.wstring(), &saveError), "save XYZ");

    cx::Structure cifBack;
    Check(cx::LoadStructureFile(cifPath.wstring(), cifBack, error, cx::ParseOptions{}), "reload saved CIF");
    Check(cifBack.atoms.size() == source.atoms.size(), "saved CIF atom count");
    Check(cifBack.spaceGroupNumber == 225, "saved CIF space group");

    cx::Structure xyzBack;
    Check(cx::LoadStructureFile(xyzPath.wstring(), xyzBack, error, cx::ParseOptions{}), "reload saved XYZ");
    Check(xyzBack.atoms.size() == source.atoms.size(), "saved XYZ atom count");
    std::error_code ec;
    const auto cifSize = fs::file_size(cifPath, ec);
    Check(cifSize > 128, "saved CIF has contents");
    fs::remove(cifPath, ec);
    fs::remove(xyzPath, ec);
    std::printf("ok: export roundtrip cif=%zu xyz=%zu atoms\n", cifBack.atoms.size(), xyzBack.atoms.size());
}
// ---------------------------------------------------------------- topology
void TestTopology(const std::wstring& examplesDirectory) {
    auto load = [&](const wchar_t* name) {
        cx::Structure structure;
        cx::ParseError error;
        if (!cx::LoadStructureFile(examplesDirectory + L"/topology/" + name, structure, error,
                                   cx::ParseOptions{})) {
            ++gFailures;
            std::printf("FAIL: topology load %ls (%s)\n", name, error.message.c_str());
        }
        return structure;
    };
    // Diamond: one 4-connected net and a six-membered ring.
    {
        const cx::Structure s = load(L"diamond.cif");
        const cx::PeriodicTopology topo = cx::AnalyzeTopology(s, s.bonds);
        Check(topo.families.size() == 1, "diamond one family");
        Check(topo.fullNets == 1, "diamond one 3D net");
        Check(topo.neighbors[0].size() == 4, "diamond degree 4");
        const cx::LocalTopology local = cx::AnalyzeSite(topo, 0);
        Check(local.ring == 6, "diamond six-membered ring");
        Check(local.shells[0] == 4, "diamond first coordination shell");
        // .clnet round trip
        std::ostringstream out;
        cx::WriteNetEdges(out, s, s.bonds);
        std::istringstream in(out.str());
        const std::vector<cx::Bond> edges = cx::ReadNetEdges(in, s);
        const cx::PeriodicTopology copy = cx::AnalyzeTopology(s, edges);
        Check(copy.fullNets == topo.fullNets, "clnet round-trip net count");
        Check(edges.size() == s.bonds.size(), "clnet round-trip edge count");
        std::printf("ok: topology diamond nets=%lld ring=%d shells=%d,%d,%d\n",
                    static_cast<long long>(topo.fullNets), local.ring, local.shells[0], local.shells[1],
                    local.shells[2]);
    }
    // cg-N: three-connected framework with a ten-membered ring.
    {
        const cx::Structure s = load(L"cg-N.cif");
        const cx::PeriodicTopology topo = cx::AnalyzeTopology(s, s.bonds);
        Check(topo.neighbors[0].size() == 3, "cg-N degree 3");
        const cx::LocalTopology local = cx::AnalyzeSite(topo, 0);
        Check(local.ring == 10, "cg-N ten-membered ring");
        std::printf("ok: topology cg-N nets=%lld ring=%d\n", static_cast<long long>(topo.fullNets), local.ring);
    }
    // Seven-fold and five-fold interpenetration using companion tables.
    {
        auto loadTable = [&](const wchar_t* cifName, const wchar_t* tableName, int64_t expectedNets,
                             const char* label) {
            cx::Structure s = load(cifName);
            std::ifstream table(examplesDirectory + L"/topology/" + tableName);
            Check(static_cast<bool>(table), label);
            if (!table) return;
            const std::vector<cx::Bond> edges = cx::ReadNetEdges(table, s);
            const cx::PeriodicTopology topo = cx::AnalyzeTopology(s, edges);
            Check(topo.fullNets == expectedNets, label);
            const cx::LocalTopology local = cx::AnalyzeSite(topo, 0);
            Check(local.ring == 6, label);
            std::printf("ok: topology %ls nets=%lld ring=%d\n", cifName,
                        static_cast<long long>(topo.fullNets), local.ring);
        };
        loadTable(L"dia-c7-axial.cif", L"dia-c7-axial.clnet", 7, "seven interpenetrating nets");
        loadTable(L"atc-dia-c5-centers.cif", L"atc-dia-c5-centers.clnet", 5, "five interpenetrating nets");
    }
    Check(cx::NetColor(0) != cx::NetColor(1), "net colour palette");
    Check(cx::NetColor(42) == cx::NetColor(42), "net colour deterministic");
}
void TestLibraryCorpus(const std::wstring& libraryDirectory) {
    namespace fs = std::filesystem;
    std::error_code ec;
    int parsed = 0;
    int failures = 0;
    int missingBonds = 0;
    for (const fs::directory_entry& entry : fs::directory_iterator(libraryDirectory, ec)) {
        if (ec) break;
        if (!entry.is_regular_file()) continue;
        if (entry.path().extension() != L".cif") continue;
        cx::Structure structure;
        cx::ParseError error;
        if (!cx::LoadStructureFile(entry.path().wstring(), structure, error, cx::ParseOptions{})) {
            ++failures;
            if (failures <= 5) {
                std::printf("FAIL: library %s (%s)\n", entry.path().filename().string().c_str(),
                            error.message.c_str());
            }
            continue;
        }
        ++parsed;
        if (structure.atoms.empty()) ++missingBonds;
    }
    Check(parsed >= 240, "library corpus parsed");
    Check(failures == 0, "library corpus has no parse failures");
    std::printf("ok: library corpus parsed=%d failures=%d empty=%d\n", parsed, failures, missingBonds);
}
// ---------------------------------------------------------------- bonding chemistry
int CoordinationOf(const cx::Structure& structure, int atomIndex) {
    int count = 0;
    for (const cx::Bond& bond : structure.bonds) {
        if (bond.a == atomIndex || bond.b == atomIndex) ++count;
    }
    return count;
}

void TestBondingChemistry(const std::wstring& libraryDirectory) {
    auto load = [&](const wchar_t* name) {
        cx::Structure structure;
        cx::ParseError error;
        if (!cx::LoadStructureFile(libraryDirectory + L"/" + name, structure, error, cx::ParseOptions{})) {
            ++gFailures;
            std::printf("FAIL: cannot load %ls (%s)\n", name, error.message.c_str());
        }
        return structure;
    };
    // Anglesite: Pb-O must exist (the old covalent-only window left Pb isolated)
    // and the sulfate centre must not bond to Pb.
    {
        const cx::Structure s = load(L"anglesite.cif");
        int pbMax = 0;
        int sMax = 0;
        int pbS = 0;
        for (size_t i = 0; i < s.atoms.size(); ++i) {
            const int c = CoordinationOf(s, static_cast<int>(i));
            if (s.atoms[i].z == 82) pbMax = std::max(pbMax, c);
            if (s.atoms[i].z == 16) sMax = std::max(sMax, c);
        }
        for (const cx::Bond& bond : s.bonds) {
            const int za = s.atoms[bond.a].z;
            const int zb = s.atoms[bond.b].z;
            if ((za == 82 && zb == 16) || (za == 16 && zb == 82)) ++pbS;
        }
        Check(pbMax >= 6 && pbMax <= 12, "anglesite Pb coordination");
        Check(sMax == 4, "anglesite sulfate coordination");
        Check(pbS == 0, "anglesite has no Pb-S bonds");
        std::printf("ok: anglesite Pb=%d S=%d PbS=%d\n", pbMax, sMax, pbS);
    }
    // Rutile: Ti 6, O 3, no Ti-Ti.
    {
        const cx::Structure s = load(L"rutile.cif");
        int tiMax = 0;
        int oMax = 0;
        for (size_t i = 0; i < s.atoms.size(); ++i) {
            const int c = CoordinationOf(s, static_cast<int>(i));
            if (s.atoms[i].z == 22) tiMax = std::max(tiMax, c);
            if (s.atoms[i].z == 8) oMax = std::max(oMax, c);
        }
        Check(tiMax == 6, "rutile Ti coordination");
        Check(oMax == 3, "rutile O coordination");
        Check(s.bonds.size() == 12, "rutile 12 bonds");
        std::printf("ok: rutile Ti=%d O=%d bonds=%zu\n", tiMax, oMax, s.bonds.size());
    }
    // Corundum: Al 6, 72 bonds in the hexagonal cell.
    {
        const cx::Structure s = load(L"corundum.cif");
        int alMax = 0;
        for (size_t i = 0; i < s.atoms.size(); ++i) {
            if (s.atoms[i].z == 13) alMax = std::max(alMax, CoordinationOf(s, static_cast<int>(i)));
        }
        Check(alMax == 6, "corundum Al coordination");
        Check(s.bonds.size() == 72, "corundum 72 bonds");
        std::printf("ok: corundum Al=%d bonds=%zu\n", alMax, s.bonds.size());
    }
    // Barite / celestine: Ba/Sr coordination, sulfate stays four-coordinate.
    {
        const cx::Structure ba = load(L"barite.cif");
        int baMax = 0;
        int sMax = 0;
        for (size_t i = 0; i < ba.atoms.size(); ++i) {
            const int c = CoordinationOf(ba, static_cast<int>(i));
            if (ba.atoms[i].z == 56) baMax = std::max(baMax, c);
            if (ba.atoms[i].z == 16) sMax = std::max(sMax, c);
        }
        Check(baMax >= 8 && baMax <= 12, "barite Ba coordination");
        Check(sMax == 4, "barite sulfate coordination");
        std::printf("ok: barite Ba=%d S=%d\n", baMax, sMax);

        const cx::Structure sr = load(L"celestine.cif");
        int srMax = 0;
        int sMaxSr = 0;
        for (size_t i = 0; i < sr.atoms.size(); ++i) {
            const int c = CoordinationOf(sr, static_cast<int>(i));
            if (sr.atoms[i].z == 38) srMax = std::max(srMax, c);
            if (sr.atoms[i].z == 16) sMaxSr = std::max(sMaxSr, c);
        }
        Check(srMax >= 8 && srMax <= 12, "celestine Sr coordination");
        Check(sMaxSr == 4, "celestine sulfate coordination");
        std::printf("ok: celestine Sr=%d S=%d\n", srMax, sMaxSr);
    }
    // Spinel: partial Mg/Al disorder consolidated to 56 atoms, Mg 4, Al 6.
    {
        const cx::Structure s = load(L"spinel.cif");
        Check(s.atoms.size() == 56, "spinel disorder consolidated");
        Check(s.bonds.size() == 128, "spinel 128 bonds");
        int mgMax = 0;
        int alMax = 0;
        for (size_t i = 0; i < s.atoms.size(); ++i) {
            const int c = CoordinationOf(s, static_cast<int>(i));
            if (s.atoms[i].z == 12) mgMax = std::max(mgMax, c);
            if (s.atoms[i].z == 13) alMax = std::max(alMax, c);
        }
        Check(mgMax == 4, "spinel Mg coordination");
        Check(alMax == 6, "spinel Al coordination");
        std::printf("ok: spinel atoms=%zu bonds=%zu Mg=%d Al=%d\n", s.atoms.size(), s.bonds.size(), mgMax,
                    alMax);
    }
    // Synthetic partial-occupancy solid solution: dominant species survives.
    {
        const std::string cif = R"(data_disorder
_cell_length_a 5
_cell_length_b 5
_cell_length_c 5
_cell_angle_alpha 90
_cell_angle_beta 90
_cell_angle_gamma 90
loop_
_atom_site_label
_atom_site_type_symbol
_atom_site_fract_x
_atom_site_fract_y
_atom_site_fract_z
_atom_site_occupancy
Mg1 Mg 0 0 0 0.68
Al1 Al 0 0 0 0.32
O1 O 0.5 0.5 0.5 1
)";
        const cx::Structure s = ParseCifTextChecked(cif, "partial occupancy consolidation");
        Check(s.atoms.size() == 2, "dominant disorder species kept");
        Check(!s.atoms.empty() && s.atoms[0].z == 12, "dominant species is Mg");
    }
    // Organic oxyanion salt (sodium acetate motif): C-C covalent bond to the
    // carboxylate carbon must survive oxyanion cleanup while Na-C is rejected.
    {
        const std::string cif = R"(data_acetate
_cell_length_a 12
_cell_length_b 12
_cell_length_c 12
_cell_angle_alpha 90
_cell_angle_beta 90
_cell_angle_gamma 90
loop_
_atom_site_label
_atom_site_type_symbol
_atom_site_Cartn_x
_atom_site_Cartn_y
_atom_site_Cartn_z
C1 C  3.48 5.00 5.00
C2 C  5.00 5.00 5.00
O1 O  5.62 6.09 5.00
O2 O  5.62 3.91 5.00
Na1 Na 7.55 5.00 5.00
)";
        cx::Structure s = ParseCifTextChecked(cif, "sodium acetate motif");
        cx::RebuildBondTable(s);
        bool hasCC = false;
        bool hasNaC = false;
        bool hasNaO = false;
        for (const cx::Bond& b : s.bonds) {
            const int za = s.atoms[static_cast<size_t>(b.a)].z;
            const int zb = s.atoms[static_cast<size_t>(b.b)].z;
            if (za == 6 && zb == 6) hasCC = true;
            if ((za == 11 && zb == 6) || (za == 6 && zb == 11)) hasNaC = true;
            if ((za == 11 && zb == 8) || (za == 8 && zb == 11)) hasNaO = true;
        }
        Check(hasCC, "carboxylate C-C covalent bond preserved");
        Check(hasNaO, "carboxylate Na-O ionic bond detected");
        Check(!hasNaC, "carboxylate Na-C non-bond dropped");
    }
}

void TestReviewRegressions() {
    // 1. Hall symbols preserving ', ", * and case without cross-IT collisions.
    {
        const int s162 = cx::SpaceGroupSettingFromHall("-P 3 2");
        const int s164 = cx::SpaceGroupSettingFromHall("-P 3 2\"");
        const int s149 = cx::SpaceGroupSettingFromHall("P 3 2");
        const int s150 = cx::SpaceGroupSettingFromHall("P 3 2\"");
        const int s166r = cx::SpaceGroupSettingFromHall("-P 3* 2");
        const int s166h = cx::SpaceGroupSettingFromHall("-R 3 2\"");
        Check(s162 >= 0 && cx::SpaceGroupSettingITNumber(s162) == 162, "Hall -P 3 2 -> IT 162");
        Check(s164 >= 0 && cx::SpaceGroupSettingITNumber(s164) == 164, "Hall -P 3 2\" -> IT 164");
        Check(s149 >= 0 && cx::SpaceGroupSettingITNumber(s149) == 149, "Hall P 3 2 -> IT 149");
        Check(s150 >= 0 && cx::SpaceGroupSettingITNumber(s150) == 150, "Hall P 3 2\" -> IT 150");
        Check(s166r >= 0 && cx::SpaceGroupSettingITNumber(s166r) == 166, "Hall -P 3* 2 -> IT 166 (:R)");
        Check(s166h >= 0 && cx::SpaceGroupSettingITNumber(s166h) == 166 && s166h != s166r,
              "Hall -R 3 2\" -> IT 166 (:H)");
    }

    // 2. Shared ResolveElementToken & FindElementBySymbol edge cases.
    {
        std::string sym;
        Check(cx::ResolveElementToken("Carbon", sym) == 6 && sym == "C", "Carbon -> C (not Ca)");
        Check(cx::ResolveElementToken("Iron", sym) == 26 && sym == "Fe", "Iron -> Fe (not Ir)");
        Check(cx::ResolveElementToken("Nitrogen", sym) == 7 && sym == "N", "Nitrogen -> N (not Ni)");
        Check(cx::ResolveElementToken("Deuterium", sym) == 1 && sym == "H", "Deuterium -> H");
        Check(cx::ResolveElementToken("D1", sym) == 1 && sym == "H", "D1 -> H");
        Check(cx::ResolveElementToken("Fe3+", sym) == 26 && sym == "Fe", "Fe3+ -> Fe");
        Check(cx::ResolveElementToken("OW1", sym) == 8 && sym == "O", "OW1 -> O");
        Check(cx::ResolveElementToken("Dummy", sym) == 0, "Dummy -> unknown");
        Check(cx::ResolveElementToken("UNK", sym) == 0, "UNK -> unknown (not U)");
        Check(cx::ResolveElementToken("Du", sym) == 0, "Du -> unknown (not H)");
    }

    // 3. Strict text / CIF comment / number parsing.
    {
        int iv = 0;
        Check(!cx::ParseInt("2/m", iv), "ParseInt rejects 2/m");
        Check(!cx::ParseInt("12abc", iv), "ParseInt rejects trailing letters");
        Check(!cx::ParseInt("999999999999", iv), "ParseInt rejects 32-bit overflow");
        Check(cx::ParseInt("-42", iv) && iv == -42, "ParseInt accepts -42");

        double dv = 0.0;
        Check(!cx::ParseNumberWithSigma("1.234(5", dv), "unclosed sigma rejected");
        Check(cx::ParseNumberWithSigma("1.234(5)", dv) && Nearly(dv, 1.234, 1e-9), "valid sigma accepted");

        const std::string stripped = cx::StripCifComment("C1' 0.1 0.2 0.3 # trailing comment");
        Check(stripped.find('#') == std::string::npos && stripped.find("C1'") != std::string::npos,
              "primed atom label C1' does not swallow CIF comment");
    }

    // 4. Cell MinimumImage sign & WrapFractional upper-bound exclusivity.
    {
        cx::Cell cell;
        Check(cell.SetFromParameters(5.0, 5.0, 5.0, 90, 90, 90), "reg cubic");
        const cx::DVec3 d = cell.MinimumImage(cell.ToCart(cx::DVec3(0.1, 0.2, 0.3)),
                                              cell.ToCart(cx::DVec3(0.9, 0.2, 0.3)));
        Check(Nearly(d.x, -1.0, 1e-9) && Nearly(d.y, 0.0, 1e-9) && Nearly(d.z, 0.0, 1e-9),
              "MinimumImage sign points from a to nearest image of b");
        const cx::DVec3 w = cell.WrapFractional(cx::DVec3(1.0 - 1e-15, -1e-16, 0.5));
        Check(w.x >= 0.0 && w.x < 1.0 && w.y >= 0.0 && w.y < 1.0, "WrapFractional stays in [0, 1)");
    }

    // 5. VESTA uppercase STRUC line and non-unimodular SYMOP rejection.
    {
        const std::string vesta = R"(#VESTA_FORMAT_VERSION 3.5.4
TITLE
DIAMOND CARBON
CELLP
3.567 3.567 3.567 90 90 90
0 0 0 0 0 0
STRUC
C 0.0 0.0 0.0
0 0 0 0 0 0 0
)";
        cx::Structure vs;
        cx::ParseError err;
        Check(cx::ParseVestaText(vesta, vs, err) && vs.sites.size() == 1 && vs.sites[0].z == 6,
              "VESTA uppercase TITLE and C 0 0 0 STRUC row");
    }

    // 6. Non-periodic CIF export/import round-trip without fake periodic cell.
    {
        cx::Structure mol;
        mol.title = "water_molecule";
        mol.periodic = false;
        cx::AtomSite o;
        o.label = "O1"; o.element = "O"; o.z = 8; o.cart = cx::DVec3(0.0, 0.0, 0.0); o.hasCartesian = true;
        cx::AtomSite h1;
        h1.label = "H1"; h1.element = "H"; h1.z = 1; h1.cart = cx::DVec3(0.9572, 0.0, 0.0); h1.hasCartesian = true;
        cx::AtomSite h2;
        h2.label = "H2"; h2.element = "H"; h2.z = 1; h2.cart = cx::DVec3(-0.24, 0.927, 0.0); h2.hasCartesian = true;
        mol.sites = {o, h1, h2};
        cx::ExpandStructureSymmetry(mol);
        cx::RefreshStructure(mol);
        const std::filesystem::path tmp =
            std::filesystem::temp_directory_path() / L"crystalpp_nonperiodic_roundtrip.cif";
        std::string saveErr;
        Check(cx::SaveStructureToCif(mol, tmp.wstring(), &saveErr), "save non-periodic CIF");
        cx::Structure loaded;
        cx::ParseError loadErr;
        Check(cx::LoadStructureFile(tmp.wstring(), loaded, loadErr), "reload non-periodic CIF");
        Check(!loaded.periodic && !loaded.cell.valid && loaded.atoms.size() == 3,
              "reloaded non-periodic CIF keeps non-periodic state and 3 atoms");
        std::error_code ec;
        std::filesystem::remove(tmp, ec);
    }

    // 7. TaskPool & ScenePipeline concurrency / cancellation safety.
    {
        cx::TaskPool pool;
        pool.Start(4);
        std::atomic<int> sum{0};
        for (int i = 0; i < 200; ++i) {
            pool.Submit([&sum]() { sum.fetch_add(1, std::memory_order_relaxed); });
        }
        pool.WaitIdle();
        Check(sum.load() == 200, "TaskPool WaitIdle completes all 200 tasks");
        pool.Stop();

        auto st = std::make_shared<cx::Structure>();
        st->cell.SetFromParameters(5.64, 5.64, 5.64, 90, 90, 90);
        st->periodic = true;
        cx::Atom a;
        a.z = 11; a.frac = cx::DVec3(0, 0, 0); a.cart = st->cell.ToCart(a.frac);
        cx::Atom b;
        b.z = 17; b.frac = cx::DVec3(0.5, 0.5, 0.5); b.cart = st->cell.ToCart(b.frac);
        st->atoms = {a, b};
        cx::RebuildBondTable(*st);

        cx::ScenePipeline pipe;
        pipe.Initialize(2);
        cx::SceneParams params;
        params.supercell = cx::IVec3(2, 2, 2);
        for (int i = 0; i < 8; ++i) {
            pipe.Request(st, params);
        }
        pipe.Cancel();
        Check(!pipe.Busy() && !pipe.Ready(), "ScenePipeline Cancel clears Busy and Ready");
        const uint64_t gen = pipe.Request(st, params);
        while (pipe.Busy()) {}
        cx::SceneModel built;
        Check(pipe.Ready() && pipe.Generation() == gen && pipe.Take(built) && !built.atoms.empty(),
              "ScenePipeline Request after Cancel produces scene");
        Check(!pipe.Take(built), "ScenePipeline Take is single-consume");
        pipe.Shutdown();
    }
    std::printf("ok: review regressions\n");
}
}  // namespace

int main() {
    std::printf("crystal++ core tests\n");
    TestElements();
    TestText();
    TestCells();
    const std::wstring examples = CRYSTALPP_EXAMPLES_DIR;
    const std::wstring library = CRYSTALPP_LIBRARY_DIR;
    TestStructure((library + L"/halite.cif").c_str(), 8, "halite (Na4Cl4)");
    TestStructure((library + L"/quartz.cif").c_str(), 9, "quartz (Si3O6)");
    TestStructure((examples + L"/diamond.cif").c_str(), 8, "diamond (8 sites + IT 227)");
    TestStructure((examples + L"/water.xyz").c_str(), 3, "water xyz");
    TestScene((library + L"/halite.cif").c_str());
    TestSpaceGroupDatabase();
    TestCifFeatures();
    TestBondingChemistry(CRYSTALPP_LIBRARY_DIR);
    TestStructureExport(CRYSTALPP_LIBRARY_DIR);
    TestTopology(CRYSTALPP_EXAMPLES_DIR);
    TestReviewRegressions();
    TestLibraryCorpus(CRYSTALPP_LIBRARY_DIR);
    std::printf(gFailures == 0 ? "ALL TESTS PASSED\n" : "%d FAILURES\n", gFailures);
    return gFailures == 0 ? 0 : 1;
}
