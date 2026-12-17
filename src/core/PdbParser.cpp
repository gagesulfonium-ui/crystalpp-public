// crystal++ — Protein Data Bank (PDB) structure parser and exporter.
//
// Parses HEADER/TITLE, CRYST1 unit-cell records, ATOM/HETATM records (standard
// fixed-width columns 1..80 with occupancy, B-factor -> Uiso, and element
// resolution from columns 77-78 or atom name 13-16), and handles both periodic
// crystals and isolated molecules cleanly.
#include "Parsers.h"

#include "Cell.h"
#include "ElementTable.h"
#include "Structure.h"
#include "Symmetry.h"
#include "Text.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace cx {
namespace {

std::string_view Slice(std::string_view line, size_t start0, size_t len) {
    if (start0 >= line.size()) return {};
    return line.substr(start0, std::min(len, line.size() - start0));
}

bool ParseFieldDouble(std::string_view sv, double& out) {
    const std::string s = Trim(sv);
    if (s.empty()) return false;
    char* end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    if (end == s.c_str() || !std::isfinite(v)) return false;
    out = v;
    return true;
}

int ResolvePdbElement(std::string_view elemCol, std::string_view atomNameCol, std::string& symbol) {
    // Columns 77-78 are the authoritative PDB element symbol when present.
    const std::string eTrim = Trim(elemCol);
    if (!eTrim.empty()) {
        const int z = ResolveElementToken(eTrim, symbol);
        if (z > 0) return z;
    }
    // Fall back to columns 13-16 (atom name): right-justified 2-char element in cols 13-14.
    const std::string raw(atomNameCol);
    if (raw.size() >= 2 && std::isalpha(static_cast<unsigned char>(raw[0])) &&
        std::isalpha(static_cast<unsigned char>(raw[1]))) {
        // Common protein/organic atom names starting with C/N/O/S/H followed by branch letter (CA, CB, CG, CD, OE1, NE2).
        const char c0 = static_cast<char>(std::toupper(static_cast<unsigned char>(raw[0])));
        const char c1 = static_cast<char>(std::toupper(static_cast<unsigned char>(raw[1])));
        // Check 2-letter metals / halogens first when column 13 is occupied (left-aligned in PDB convention).
        if (!(c0 == 'C' && (c1 == 'A' || c1 == 'B' || c1 == 'D' || c1 == 'E' || c1 == 'G' || c1 == 'H' ||
                            c1 == 'Z')) &&
            !(c0 == 'N' && (c1 == 'D' || c1 == 'E' || c1 == 'H' || c1 == 'Z')) &&
            !(c0 == 'O' && (c1 == 'D' || c1 == 'E' || c1 == 'G' || c1 == 'H' || c1 == 'X' || c1 == 'W')) &&
            !(c0 == 'H' && std::isalpha(static_cast<unsigned char>(c1)))) {
            const int z2 = ResolveElementToken(raw.substr(0, 2), symbol);
            if (z2 > 0) return z2;
        }
    }
    // Skip leading digits (e.g. "1HG2") and resolve first alphabetic token.
    std::string trimmed = Trim(atomNameCol);
    size_t i = 0;
    while (i < trimmed.size() && std::isdigit(static_cast<unsigned char>(trimmed[i]))) ++i;
    if (i < trimmed.size()) {
        // Single-letter organic elements (C, N, O, H, S, P) when followed by atom-position letters.
        const char first = static_cast<char>(std::toupper(static_cast<unsigned char>(trimmed[i])));
        if (first == 'H' || first == 'C' || first == 'N' || first == 'O' || first == 'P' || first == 'S') {
            std::string one(1, first);
            const int z1 = ResolveElementToken(one, symbol);
            if (z1 > 0) return z1;
        }
        const int z = ResolveElementToken(trimmed.substr(i), symbol);
        if (z > 0) return z;
    }
    return 0;
}

}  // namespace

bool ParsePdbText(std::string_view text, Structure& out, ParseError& error, const ParseOptions& options) {
    out = Structure{};
    error = {};

    bool hasCryst1 = false;
    double ca = 1.0, cb = 1.0, cc = 1.0, calpha = 90.0, cbeta = 90.0, cgamma = 90.0;
    std::string sgName;
    std::string title;

    struct RawPdbAtom {
        std::string label;
        std::string symbol;
        int z = 0;
        DVec3 cart{0, 0, 0};
        double occ = 1.0;
        double uiso = 0.0;
        bool hasUiso = false;
        char altLoc = ' ';
    };
    std::vector<RawPdbAtom> rawAtoms;

    size_t pos = 0;
    int lineNo = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string_view::npos) end = text.size();
        std::string_view line = text.substr(pos, end - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        pos = end + 1;
        ++lineNo;

        if (line.size() < 4) continue;
        const std::string_view rec = Slice(line, 0, 6);

        if (rec == "ENDMDL" && !rawAtoms.empty()) {
            // Only load the first NMR/trajectory model so ensembles don't stack on top of each other.
            break;
        }
        if (rec == "TITLE " || rec == "HEADER") {
            const std::string piece = Trim(Slice(line, 10, 60));
            if (!piece.empty() && title.empty()) title = piece;
        } else if (rec == "CRYST1") {
            double a = 0, b = 0, c = 0, al = 90, be = 90, ga = 90;
            if (ParseFieldDouble(Slice(line, 6, 9), a) && ParseFieldDouble(Slice(line, 15, 9), b) &&
                ParseFieldDouble(Slice(line, 24, 9), c) && ParseFieldDouble(Slice(line, 33, 7), al) &&
                ParseFieldDouble(Slice(line, 40, 7), be) && ParseFieldDouble(Slice(line, 47, 7), ga)) {
                // Ignore PDB dummy unit cell 1x1x1 90/90/90 used for NMR/isolated molecules.
                if (a > 1.05 || b > 1.05 || c > 1.05) {
                    hasCryst1 = true;
                    ca = a; cb = b; cc = c;
                    calpha = al; cbeta = be; cgamma = ga;
                    sgName = Trim(Slice(line, 55, 11));
                }
            }
        } else if (rec == "ATOM  " || rec == "HETATM") {
            if (line.size() < 54) continue;
            const char altLoc = line.size() > 16 ? line[16] : ' ';
            if (!options.keepDisorderedCopies && altLoc != ' ' && altLoc != 'A' && altLoc != '1') continue;

            double x = 0, y = 0, zc = 0;
            if (!ParseFieldDouble(Slice(line, 30, 8), x) || !ParseFieldDouble(Slice(line, 38, 8), y) ||
                !ParseFieldDouble(Slice(line, 46, 8), zc)) {
                continue;
            }
            std::string sym;
            const int z = ResolvePdbElement(Slice(line, 76, 2), Slice(line, 12, 4), sym);
            if (z <= 0) continue;
            if (!options.keepHydrogen && z == 1) continue;

            double occ = 1.0;
            if (line.size() >= 60) {
                double o = 1.0;
                if (ParseFieldDouble(Slice(line, 54, 6), o) && o > 0.0) occ = o;
            }
            double bFactor = 0.0;
            bool hasB = false;
            if (line.size() >= 66 && ParseFieldDouble(Slice(line, 60, 6), bFactor) && bFactor > 0.0) {
                hasB = true;
            }
            RawPdbAtom atom;
            atom.label = Trim(Slice(line, 12, 4));
            if (atom.label.empty()) atom.label = sym + std::to_string(rawAtoms.size() + 1);
            atom.symbol = sym;
            atom.z = z;
            atom.cart = DVec3(x, y, zc);
            atom.occ = occ;
            atom.uiso = hasB ? bFactor / (8.0 * kPi * kPi) : 0.0;
            atom.hasUiso = hasB;
            atom.altLoc = altLoc;
            rawAtoms.push_back(std::move(atom));
            if (rawAtoms.size() >= options.maxSites) {
                out.truncated = true;
                break;
            }
        }
    }

    if (rawAtoms.empty()) {
        error.message = "PDB file contains no ATOM or HETATM records";
        error.line = lineNo;
        return false;
    }

    out.format = SourceFormat::Pdb;
    out.title = title.empty() ? "PDB structure" : title;

    bool periodic = false;
    DMat3 pdbToFrac = DMat3::Identity();
    if (hasCryst1 && out.cell.SetFromParameters(ca, cb, cc, calpha, cbeta, cgamma, nullptr)) {
        // PDB orthogonal frame: a along +X, b in XY plane, c completing right-handed frame.
        const double cosA = std::cos(calpha * kDegToRad);
        const double cosB = std::cos(cbeta * kDegToRad);
        const double cosG = std::cos(cgamma * kDegToRad);
        const double sinG = std::max(1e-9, std::sin(cgamma * kDegToRad));
        const DVec3 pa(ca, 0.0, 0.0);
        const DVec3 pb(cb * cosG, cb * sinG, 0.0);
        const double pcx = cc * cosB;
        const double pcy = cc * (cosA - cosB * cosG) / sinG;
        const double pcz = std::sqrt(std::max(0.0, cc * cc - pcx * pcx - pcy * pcy));
        const DVec3 pc(pcx, pcy, pcz);
        DMat3 pdbToCart = DMat3::FromColumns(pa, pb, pc);
        if (pdbToCart.Inverse(pdbToFrac)) {
            periodic = true;
        }
    }

    out.periodic = periodic;
    if (periodic) {
        out.spaceGroupName = sgName.empty() ? "P 1" : sgName;
        // PDB files typically contain the full biological unit or explicit P1 coordinates
        // unless symmetry ops are explicitly expanded; keep P1 expansion to avoid duplicating
        // already-expanded macromolecular assemblies unless small asymmetric unit is given.
        out.spaceGroupNumber = 1;
        out.symmetryOps = {SymOp{}};
        if (!sgName.empty() && sgName != "P 1" && sgName != "P1" && rawAtoms.size() <= 64) {
            // Resolve through the space-group database in Symmetry.h. Only entries with a
            // small asymmetric unit are expanded, so already-expanded biological
            // assemblies are not duplicated.
            const int number = SpaceGroupNumberFromSymbol(sgName);
            const int setting = number > 0 ? SpaceGroupDefaultSetting(number) : -1;
            if (setting >= 0) {
                out.spaceGroupNumber = number;
                const std::string shortName = SpaceGroupSettingShortName(setting);
                out.spaceGroupName = shortName.empty() ? sgName : shortName;
                out.hallName = SpaceGroupSettingHall(setting);
                if (options.expandSymmetry) {
                    out.symmetryOps = SpaceGroupOperationsForSetting(setting);
                }
            }
        }
    } else {
        out.cell = Cell{};
    }

    out.sites.reserve(rawAtoms.size());
    for (const RawPdbAtom& ra : rawAtoms) {
        AtomSite site;
        site.label = ra.label;
        site.element = ra.symbol;
        site.z = ra.z;
        site.occupancy = ra.occ;
        site.uiso = ra.uiso;
        site.hasUiso = ra.hasUiso;
        if (periodic) {
            site.frac = pdbToFrac * ra.cart;
            site.cart = out.cell.ToCart(site.frac);
            site.hasCartesian = true;
        } else {
            site.cart = ra.cart;
            site.frac = ra.cart;
            site.hasCartesian = true;
        }
        out.sites.push_back(std::move(site));
    }

    ExpandStructureSymmetry(out, options.mergeTolerance);
    RefreshStructure(out);
    return !out.atoms.empty();
}

bool SaveStructureToPdb(const Structure& structure, const std::wstring& path, std::string* error) {
    if (error) error->clear();
    if (path.empty()) {
        if (error) *error = "the file path is empty";
        return false;
    }
    if (structure.atoms.empty()) {
        if (error) *error = "the structure contains no atoms";
        return false;
    }

    std::string text;
    text += "TITLE     " + (structure.title.empty() ? std::string("crystal++ structure") : structure.title) + "\n";

    const bool periodic = structure.cell.valid && structure.periodic;
    DMat3 pdbToCart = DMat3::Identity();
    if (periodic) {
        const Cell& c = structure.cell;
        char buf[128];
        std::string sg = structure.spaceGroupName.empty() ? "P 1" : structure.spaceGroupName;
        if (sg.size() > 11) sg.resize(11);
        std::snprintf(buf, sizeof(buf), "CRYST1%9.3f%9.3f%9.3f%7.2f%7.2f%7.2f %-11s%4d\n", c.a, c.b, c.c,
                      c.alpha, c.beta, c.gamma, sg.c_str(), 1);
        text += buf;
        const double cosA = std::cos(c.alpha * kDegToRad);
        const double cosB = std::cos(c.beta * kDegToRad);
        const double cosG = std::cos(c.gamma * kDegToRad);
        const double sinG = std::max(1e-9, std::sin(c.gamma * kDegToRad));
        const DVec3 pa(c.a, 0.0, 0.0);
        const DVec3 pb(c.b * cosG, c.b * sinG, 0.0);
        const double pcx = c.c * cosB;
        const double pcy = c.c * (cosA - cosB * cosG) / sinG;
        const double pcz = std::sqrt(std::max(0.0, c.c * c.c - pcx * pcx - pcy * pcy));
        pdbToCart = DMat3::FromColumns(pa, pb, DVec3(pcx, pcy, pcz));
    }

    char line[128];
    int serial = 1;
    for (const Atom& atom : structure.atoms) {
        const std::string sym = GetElement(atom.z).symbol;
        const DVec3 pos = periodic ? (pdbToCart * atom.frac) : atom.cart;
        std::string name = sym;
        if (name.size() == 1) name = " " + name;
        std::snprintf(line, sizeof(line),
                      "HETATM%5d %-4.4s CRY A   1    %8.3f%8.3f%8.3f%6.2f%6.2f          %2.2s  \n",
                      serial % 100000, name.c_str(), pos.x, pos.y, pos.z,
                      static_cast<double>(atom.occupancy), 0.0, sym.c_str());
        text += line;
        ++serial;
    }
    text += "END\n";

    try {
        std::ofstream file(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
        if (!file) {
            if (error) *error = "could not open PDB file for writing";
            return false;
        }
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        file.flush();
        if (!file) {
            if (error) *error = "could not write PDB file completely";
            return false;
        }
        return true;
    } catch (const std::exception& e) {
        if (error) *error = e.what();
        return false;
    }
}

}  // namespace cx
