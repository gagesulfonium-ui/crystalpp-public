// crystal++ — VASP POSCAR / CONTCAR structure parser and exporter.
//
// Supports both VASP 5 (explicit species line) and VASP 4 (species inferred
// from the comment line or element fallback), positive linear scaling and
// negative target-volume scaling, optional Selective dynamics, and both Direct
// (fractional) and Cartesian coordinate blocks.
#include "Parsers.h"

#include "Cell.h"
#include "ElementTable.h"
#include "Structure.h"
#include "Text.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace cx {
namespace {

// SplitWhitespace comes from Text.h (cx::SplitWhitespace). A local helper with the
// same signature would make every unqualified call inside namespace cx ambiguous.

bool ParseDoubleStrict(const std::string& token, double& out) {
    if (token.empty()) return false;
    char* end = nullptr;
    const double v = std::strtod(token.c_str(), &end);
    if (end == token.c_str() || *end != '\0' || !std::isfinite(v)) return false;
    out = v;
    return true;
}

bool ParsePositiveInt(const std::string& token, int& out) {
    if (token.empty()) return false;
    char* end = nullptr;
    const long v = std::strtol(token.c_str(), &end, 10);
    if (end == token.c_str() || *end != '\0' || v < 0 || v > 1000000) return false;
    out = static_cast<int>(v);
    return true;
}

std::string FormatPoscarFloat(double v) {
    if (!std::isfinite(v) || std::fabs(v) < 1e-12) v = 0.0;
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%16.10f", v);
    return std::string(buf);
}

}  // namespace

bool ParsePoscarText(std::string_view text, Structure& out, ParseError& error, const ParseOptions& options) {
    out = Structure{};
    error = {};

    std::vector<std::string_view> lines;
    {
        size_t pos = 0;
        while (pos < text.size()) {
            size_t end = text.find('\n', pos);
            if (end == std::string_view::npos) end = text.size();
            std::string_view line = text.substr(pos, end - pos);
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            lines.push_back(line);
            pos = end + 1;
        }
    }

    if (lines.size() < 8) {
        error.message = "POSCAR has fewer than 8 lines";
        return false;
    }

    // Line 0: comment / title.
    const std::string comment = Trim(lines[0]);

    // Line 1: universal scaling factor (positive linear scale or negative total volume).
    double scaleFactor = 1.0;
    {
        const auto toks = SplitWhitespace(lines[1]);
        if (toks.size() != 1 || !ParseDoubleStrict(toks[0], scaleFactor) || std::fabs(scaleFactor) < 1e-12) {
            error.message = "POSCAR line 2 must be a single non-zero scaling factor";
            error.line = 2;
            return false;
        }
    }

    // Lines 2..4: three 3D lattice vectors.
    DVec3 rawVec[3];
    for (int row = 0; row < 3; ++row) {
        const auto toks = SplitWhitespace(lines[static_cast<size_t>(2 + row)]);
        if (toks.size() < 3 || !ParseDoubleStrict(toks[0], rawVec[row].x) ||
            !ParseDoubleStrict(toks[1], rawVec[row].y) || !ParseDoubleStrict(toks[2], rawVec[row].z)) {
            error.message = "POSCAR lattice vector row is invalid";
            error.line = 3 + row;
            return false;
        }
    }

    const double rawDet = Dot(rawVec[0], Cross(rawVec[1], rawVec[2]));
    if (!std::isfinite(rawDet) || std::fabs(rawDet) < 1e-10) {
        error.message = "POSCAR lattice vectors are degenerate";
        error.line = 5;
        return false;
    }
    double linearScale = scaleFactor;
    if (scaleFactor < 0.0) {
        linearScale = std::cbrt((-scaleFactor) / std::fabs(rawDet));
    }
    DVec3 aVec = rawVec[0] * linearScale;
    DVec3 bVec = rawVec[1] * linearScale;
    DVec3 cVec = rawVec[2] * linearScale;

    // Extract scalar cell parameters so the crystal aligns with crystal++'s Y-up c-axis frame.
    const double aLen = Length(aVec);
    const double bLen = Length(bVec);
    const double cLen = Length(cVec);
    if (!(aLen > 1e-6) || !(bLen > 1e-6) || !(cLen > 1e-6)) {
        error.message = "POSCAR lattice lengths must be positive";
        error.line = 5;
        return false;
    }
    const auto clamp1 = [](double v) { return v < -1.0 ? -1.0 : (v > 1.0 ? 1.0 : v); };
    const double alpha = Degrees(std::acos(clamp1(Dot(bVec, cVec) / (bLen * cLen))));
    const double beta = Degrees(std::acos(clamp1(Dot(aVec, cVec) / (aLen * cLen))));
    const double gamma = Degrees(std::acos(clamp1(Dot(aVec, bVec) / (aLen * bLen))));

    // Raw lattice matrix for converting Cartesian coordinates into fractional coordinates.
    DMat3 rawToCart = DMat3::FromColumns(aVec, bVec, cVec);
    DMat3 rawToFrac;
    if (!rawToCart.Inverse(rawToFrac)) {
        error.message = "POSCAR lattice matrix is singular";
        error.line = 5;
        return false;
    }

    // Line 5: either VASP 5 element symbols or VASP 4 integer counts.
    size_t lineIdx = 5;
    std::vector<std::string> speciesTokens;
    std::vector<int> counts;
    {
        const auto toks = SplitWhitespace(lines[lineIdx]);
        if (toks.empty()) {
            error.message = "POSCAR species/counts line is empty";
            error.line = 6;
            return false;
        }
        int dummy = 0;
        bool allInts = true;
        for (const std::string& t : toks) {
            if (!ParsePositiveInt(t, dummy)) {
                allInts = false;
                break;
            }
        }
        if (allInts) {
            // VASP 4: counts on line 6, try reading element symbols from comment line.
            for (const std::string& t : toks) {
                int c = 0;
                ParsePositiveInt(t, c);
                counts.push_back(c);
            }
            const auto commentToks = SplitWhitespace(comment);
            for (const std::string& ct : commentToks) {
                std::string sym;
                if (ResolveElementToken(ct, sym) > 0) speciesTokens.push_back(sym);
            }
            ++lineIdx;
        } else {
            // VASP 5: element names on line 6, counts on line 7.
            speciesTokens = toks;
            ++lineIdx;
            if (lineIdx >= lines.size()) {
                error.message = "POSCAR is missing atom counts line";
                error.line = static_cast<int>(lineIdx + 1);
                return false;
            }
            const auto countToks = SplitWhitespace(lines[lineIdx]);
            if (countToks.size() != speciesTokens.size()) {
                error.message = "POSCAR atom count list does not match species list";
                error.line = static_cast<int>(lineIdx + 1);
                return false;
            }
            for (const std::string& t : countToks) {
                int c = 0;
                if (!ParsePositiveInt(t, c)) {
                    error.message = "POSCAR atom count is not a valid integer";
                    error.line = static_cast<int>(lineIdx + 1);
                    return false;
                }
                counts.push_back(c);
            }
            ++lineIdx;
        }
    }

    size_t totalAtoms = 0;
    for (int c : counts) totalAtoms += static_cast<size_t>(std::max(0, c));
    if (totalAtoms == 0) {
        error.message = "POSCAR contains zero atoms";
        error.line = static_cast<int>(lineIdx);
        return false;
    }

    // Optional "Selective dynamics" line.
    if (lineIdx >= lines.size()) {
        error.message = "POSCAR ended before coordinate mode line";
        return false;
    }
    {
        const std::string mode = Trim(lines[lineIdx]);
        if (!mode.empty() && (mode[0] == 'S' || mode[0] == 's')) {
            ++lineIdx;
            if (lineIdx >= lines.size()) {
                error.message = "POSCAR ended after Selective dynamics";
                return false;
            }
        }
    }

    // Coordinate mode: Direct or Cartesian.
    bool isDirect = true;
    {
        const std::string mode = Trim(lines[lineIdx]);
        if (mode.empty()) {
            error.message = "POSCAR coordinate mode line is empty";
            error.line = static_cast<int>(lineIdx + 1);
            return false;
        }
        const char ch = static_cast<char>(std::tolower(static_cast<unsigned char>(mode[0])));
        if (ch == 'd') {
            isDirect = true;
        } else if (ch == 'c' || ch == 'k') {
            isDirect = false;
        } else {
            error.message = "POSCAR expected 'Direct' or 'Cartesian' coordinate mode";
            error.line = static_cast<int>(lineIdx + 1);
            return false;
        }
        ++lineIdx;
    }

    std::string cellErr;
    if (!out.cell.SetFromParameters(aLen, bLen, cLen, alpha, beta, gamma, &cellErr)) {
        error.message = cellErr.empty() ? "invalid POSCAR unit cell" : cellErr;
        return false;
    }

    out.format = SourceFormat::Poscar;
    out.title = comment.empty() ? "POSCAR" : comment;
    out.periodic = true;
    out.spaceGroupName = "P 1";
    out.spaceGroupNumber = 1;
    out.symmetryOps = {SymOp{}};

    // Resolve species atomic numbers.
    std::vector<int> speciesZ(counts.size(), 6);
    std::vector<std::string> speciesSym(counts.size(), "C");
    for (size_t s = 0; s < counts.size(); ++s) {
        if (s < speciesTokens.size()) {
            std::string sym;
            const int z = ResolveElementToken(speciesTokens[s], sym);
            if (z > 0) {
                speciesZ[s] = z;
                speciesSym[s] = sym;
                continue;
            }
        }
        speciesZ[s] = 14;  // fallback Si if VASP 4 omitted element names
        speciesSym[s] = "Si";
    }

    out.sites.reserve(std::min(totalAtoms, options.maxSites));
    size_t atomCounter = 0;
    for (size_t s = 0; s < counts.size(); ++s) {
        const int count = counts[s];
        for (int idx = 0; idx < count; ++idx) {
            if (lineIdx >= lines.size()) {
                error.message = "POSCAR ended before all atom coordinates were read";
                error.line = static_cast<int>(lineIdx + 1);
                return false;
            }
            const auto toks = SplitWhitespace(lines[lineIdx]);
            double x = 0.0, y = 0.0, zc = 0.0;
            if (toks.size() < 3 || !ParseDoubleStrict(toks[0], x) || !ParseDoubleStrict(toks[1], y) ||
                !ParseDoubleStrict(toks[2], zc)) {
                error.message = "POSCAR atom coordinate line is invalid";
                error.line = static_cast<int>(lineIdx + 1);
                return false;
            }
            ++lineIdx;
            if (!options.keepHydrogen && speciesZ[s] == 1) continue;
            if (out.sites.size() >= options.maxSites) {
                out.truncated = true;
                break;
            }
            DVec3 frac(x, y, zc);
            if (!isDirect) {
                // VASP Cartesian coordinates are scaled by linearScale.
                const DVec3 rawCart(x * linearScale, y * linearScale, zc * linearScale);
                frac = rawToFrac * rawCart;
            }
            AtomSite site;
            site.label = speciesSym[s] + std::to_string(idx + 1);
            site.element = speciesSym[s];
            site.z = speciesZ[s];
            site.frac = frac;
            site.cart = out.cell.ToCart(frac);
            site.occupancy = 1.0;
            site.hasCartesian = true;
            out.sites.push_back(std::move(site));
            ++atomCounter;
        }
        if (out.truncated) break;
    }

    if (out.sites.empty()) {
        error.message = "POSCAR produced no valid atom sites";
        return false;
    }

    ExpandStructureSymmetry(out, options.mergeTolerance);
    RefreshStructure(out);
    (void)atomCounter;
    return !out.atoms.empty();
}

bool SaveStructureToPoscar(const Structure& structure, const std::wstring& path, std::string* error) {
    if (error) error->clear();
    if (path.empty()) {
        if (error) *error = "the file path is empty";
        return false;
    }
    if (structure.atoms.empty()) {
        if (error) *error = "the structure contains no atoms";
        return false;
    }
    Cell cell = structure.cell;
    if (!cell.valid) {
        const double box = std::max(10.0, structure.boundRadius * 2.5);
        cell.SetOrthogonal(box, box, box);
    }

    // Export in standard right-handed VASP Cartesian frame:
    // a along +X, b in XY plane, c completing right-handed frame with +Z.
    const double ca = std::cos(cell.alpha * kDegToRad);
    const double cb = std::cos(cell.beta * kDegToRad);
    const double cg = std::cos(cell.gamma * kDegToRad);
    const double sg = std::max(1e-9, std::sin(cell.gamma * kDegToRad));
    const DVec3 va(cell.a, 0.0, 0.0);
    const DVec3 vb(cell.b * cg, cell.b * sg, 0.0);
    const double cx = cell.c * cb;
    const double cy = cell.c * (ca - cb * cg) / sg;
    const double cz = std::sqrt(std::max(0.0, cell.c * cell.c - cx * cx - cy * cy));
    const DVec3 vc(cx, cy, cz);

    // Group atoms by element in appearance order.
    std::vector<int> speciesOrder;
    for (int z : structure.elementOrder) {
        if (z > 0) speciesOrder.push_back(z);
    }
    if (speciesOrder.empty()) {
        for (const Atom& a : structure.atoms) {
            if (a.z > 0 && std::find(speciesOrder.begin(), speciesOrder.end(), a.z) == speciesOrder.end()) {
                speciesOrder.push_back(a.z);
            }
        }
    }

    std::vector<std::string> symbols;
    std::vector<std::vector<DVec3>> groupedFracs;
    for (int z : speciesOrder) {
        std::vector<DVec3> fracs;
        for (const Atom& a : structure.atoms) {
            if (a.z != z) continue;
            DVec3 f = structure.cell.valid ? a.frac : cell.ToFrac(a.cart + cell.Center());
            f.x -= std::floor(f.x);
            f.y -= std::floor(f.y);
            f.z -= std::floor(f.z);
            fracs.push_back(f);
        }
        if (!fracs.empty()) {
            symbols.emplace_back(GetElement(z).symbol);
            groupedFracs.push_back(std::move(fracs));
        }
    }
    if (symbols.empty()) {
        if (error) *error = "no valid elements to export";
        return false;
    }

    std::string text;
    text += (structure.title.empty() ? std::string("crystal++ POSCAR") : structure.title) + "\n";
    text += "   1.0000000000\n";
    text += FormatPoscarFloat(va.x) + FormatPoscarFloat(va.y) + FormatPoscarFloat(va.z) + "\n";
    text += FormatPoscarFloat(vb.x) + FormatPoscarFloat(vb.y) + FormatPoscarFloat(vb.z) + "\n";
    text += FormatPoscarFloat(vc.x) + FormatPoscarFloat(vc.y) + FormatPoscarFloat(vc.z) + "\n";
    for (size_t i = 0; i < symbols.size(); ++i) {
        if (i) text += "  ";
        else text += "  ";
        text += symbols[i];
    }
    text += "\n";
    for (size_t i = 0; i < groupedFracs.size(); ++i) {
        text += "  " + std::to_string(groupedFracs[i].size());
    }
    text += "\nDirect\n";
    for (const auto& group : groupedFracs) {
        for (const DVec3& f : group) {
            text += FormatPoscarFloat(f.x) + FormatPoscarFloat(f.y) + FormatPoscarFloat(f.z) + "\n";
        }
    }

    try {
        std::ofstream file(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
        if (!file) {
            if (error) *error = "could not open POSCAR file for writing";
            return false;
        }
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        file.flush();
        if (!file) {
            if (error) *error = "could not write POSCAR file completely";
            return false;
        }
        return true;
    } catch (const std::exception& e) {
        if (error) *error = e.what();
        return false;
    }
}

}  // namespace cx
