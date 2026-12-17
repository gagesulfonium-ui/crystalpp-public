// crystal++ — XYZ reader.
//
// Accepts plain XYZ ("N", "comment", "El x y z") and the extended XYZ variant
// that stores the lattice in the comment line:
//   Lattice="ax ay az bx by bz cx cy cz" Properties=species:S:1:pos:R:3
// Extra columns (charges, bond orders) are ignored; only the first useful four
// columns are read, so species/pos ordering is not required.
#include "Parsers.h"

#include "Cell.h"
#include "ElementTable.h"
#include "Structure.h"
#include "Text.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace cx {
namespace {

std::string LowerAscii(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (unsigned char c : text) out.push_back(static_cast<char>(std::tolower(c)));
    return out;
}

std::string CollapseWhitespace(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    bool pendingSpace = false;
    for (unsigned char c : text) {
        if (std::isspace(c)) {
            pendingSpace = !out.empty();
            continue;
        }
        if (pendingSpace) out.push_back(' ');
        pendingSpace = false;
        out.push_back(static_cast<char>(c));
    }
    return out;
}

std::string StripQuotes(std::string_view text) {
    std::string t = Trim(text);
    if (t.size() >= 2) {
        const char first = t.front();
        const char last = t.back();
        if ((first == '\'' && last == '\'') || (first == '"' && last == '"')) return t.substr(1, t.size() - 2);
    }
    return t;
}

void AddNote(std::string& target, std::string_view text) {
    if (text.empty()) return;
    if (!target.empty()) target.push_back(' ');
    target.append(text);
}

void AddWarning(std::string& target, std::string_view text) {
    if (text.empty()) return;
    if (!target.empty()) target += "; ";
    target.append(text);
}

std::vector<std::string> SplitLines(std::string_view text) {
    std::vector<std::string> lines;
    size_t i = 0;
    const size_t n = text.size();
    if (n >= 3 && static_cast<unsigned char>(text[0]) == 0xEF && static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF) {
        i = 3;
    }
    std::string current;
    for (; i < n; ++i) {
        const char c = text[i];
        if (c == '\r') continue;
        if (c == '\n') {
            lines.push_back(current);
            current.clear();
            continue;
        }
        current.push_back(c);
    }
    if (!current.empty()) lines.push_back(current);
    return lines;
}

bool IsBlank(std::string_view line) {
    for (unsigned char c : line) {
        if (!std::isspace(c)) return false;
    }
    return true;
}

std::string StripHashComment(std::string_view line) {
    const size_t hash = line.find('#');
    return std::string(hash == std::string_view::npos ? line : line.substr(0, hash));
}

// Strict token parse: rejects "C1" style labels but accepts ".5", "1e-3".
bool ParseStrictDouble(std::string_view token, double& value) {
    const std::string s = Trim(token);
    if (s.empty()) return false;
    char* end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    if (end == s.c_str() || !std::isfinite(v)) return false;
    while (*end != '\0' && std::isspace(static_cast<unsigned char>(*end))) ++end;
    if (*end != '\0') return false;
    value = v;
    return true;
}

// The comment line doubles as the title and as the extended-XYZ metadata
// carrier; the metadata part is cut away from the title shown in the UI.
std::string ExtendedXyzTitle(std::string_view comment) {
    std::string title = Trim(comment);
    const std::string lower = LowerAscii(title);
    size_t cut = std::string::npos;
    for (const char* key : {"lattice=", "properties=", "pbc=", "origin="}) {
        const size_t at = lower.find(key);
        if (at != std::string::npos && (cut == std::string::npos || at < cut)) cut = at;
    }
    if (cut != std::string::npos) title = Trim(title.substr(0, cut));
    return title;
}

// Reads Lattice="..." from an extended-XYZ comment line. Requires exactly nine
// numbers; anything else means the comment is not trustworthy.
bool ParseLatticeComment(std::string_view comment, Cell& cell) {    const std::string lower = LowerAscii(comment);
    const size_t at = lower.find("lattice");
    if (at == std::string::npos) return false;
    const size_t equals = lower.find('=', at + 7);
    if (equals == std::string::npos) return false;
    size_t p = equals + 1;
    char quote = '\0';
    while (p < comment.size() && (comment[p] == ' ' || comment[p] == '\t')) ++p;
    if (p < comment.size() && (comment[p] == '"' || comment[p] == '\'')) {
        quote = comment[p];
        ++p;
    }
    double values[9] = {};
    int count = 0;
    while (p < comment.size() && count < 9) {
        if (quote != '\0' && comment[p] == quote) break;
        while (p < comment.size() && (comment[p] == ' ' || comment[p] == '\t' || comment[p] == ',')) ++p;
        if (p >= comment.size()) break;
        if (quote != '\0' && comment[p] == quote) break;
        const size_t start = p;
        while (p < comment.size() && comment[p] != ' ' && comment[p] != '\t' && comment[p] != ',' &&
               (quote == '\0' || comment[p] != quote)) {
            ++p;
        }
        const std::string token(comment.substr(start, p - start));
        double value = 0.0;
        if (!ParseStrictDouble(token, value)) break;
        values[count++] = value;
    }
    if (count != 9) return false;
    const DVec3 av(values[0], values[1], values[2]);
    const DVec3 bv(values[3], values[4], values[5]);
    const DVec3 cv(values[6], values[7], values[8]);
    std::string cellError;
    if (!cell.SetFromVectors(av, bv, cv, &cellError)) return false;
    return true;
}

}  // namespace

bool ParseXyzText(std::string_view text, Structure& out, ParseError& error, const ParseOptions& options) {
    error = {};
    std::string warnings;
    const std::vector<std::string> lines = SplitLines(text);

    size_t cursor = 0;
    while (cursor < lines.size() && IsBlank(lines[cursor])) ++cursor;
    if (cursor >= lines.size()) {
        error.message = "the XYZ file is empty";
        return false;
    }

    const std::string countLine = Trim(StripHashComment(lines[cursor]));
    int declaredCount = 0;
    {
        char* end = nullptr;
        const long value = std::strtol(countLine.c_str(), &end, 10);
        if (end == countLine.c_str() || value < 0 || value > 10000000) {
            error.line = static_cast<int>(cursor + 1);
            error.message = "the first XYZ line must be the number of atoms";
            return false;
        }
        // Trailing words on the count line ("12 atoms") are tolerated; the
        // number is what matters.
        declaredCount = static_cast<int>(value);
    }
    ++cursor;

    std::string comment;
    if (cursor < lines.size()) {
        comment = Trim(lines[cursor]);
        ++cursor;
    }

    out = Structure{};
    out.format = SourceFormat::Xyz;
    out.title = comment.empty() ? "XYZ molecule" : CollapseWhitespace(ExtendedXyzTitle(comment));
    if (out.title.empty()) out.title = "XYZ molecule";

    Cell lattice;
    const bool haveLattice = ParseLatticeComment(comment, lattice);
    if (haveLattice) {
        out.cell = lattice;
        out.periodic = true;
    } else if (LowerAscii(comment).find("lattice") != std::string::npos) {
        AddNote(out.note, "the Lattice= comment field was ignored because it does not contain nine numbers.");
    }

    const size_t remainingLines = cursor < lines.size() ? lines.size() - cursor : 0;
    const size_t reserveCount = std::min<size_t>(
        {static_cast<size_t>(declaredCount > 0 ? declaredCount : 0), options.maxSites, remainingLines});
    out.sites.reserve(reserveCount);
    int parsed = 0;
    int skippedHydrogen = 0;
    for (; cursor < lines.size() && parsed < declaredCount; ++cursor) {
        if (out.sites.size() >= options.maxSites) {
            out.truncated = true;
            AddWarning(warnings, "the atom count exceeds the configured limit of " +
                                     std::to_string(static_cast<unsigned long long>(options.maxSites)));
            break;
        }
        const std::string line = StripHashComment(lines[cursor]);
        if (IsBlank(line)) continue;
        const std::vector<std::string> tokens = SplitWhitespace(line);
        if (tokens.size() < 4) {
            error.line = static_cast<int>(cursor + 1);
            error.message = "an XYZ atom line needs an element symbol and three coordinates";
            return false;
        }
        double x = 0.0, y = 0.0, z = 0.0;
        if (!ParseStrictDouble(tokens[1], x) || !ParseStrictDouble(tokens[2], y) ||
            !ParseStrictDouble(tokens[3], z)) {
            error.line = static_cast<int>(cursor + 1);
            error.message = "an XYZ coordinate is not a valid number";
            return false;
        }
        AtomSite site;
        site.label = tokens[0];
        site.element.clear();
        site.z = ResolveElementToken(tokens[0], site.element);
        if (site.z <= 0) {
            site.element = "X";
            site.z = 0;
        }
        site.cart = DVec3(x, y, z);
        site.hasCartesian = true;
        if (out.periodic) site.frac = out.cell.ToFrac(site.cart);
        ++parsed;
        if (!options.keepHydrogen && site.z == 1) {
            ++skippedHydrogen;
            continue;
        }
        out.sites.push_back(std::move(site));
    }

    if (skippedHydrogen > 0) {
        AddNote(out.note, std::to_string(skippedHydrogen) + " hydrogen atom(s) were hidden.");
    }
    if (!out.truncated && parsed < declaredCount) {
        error.line = static_cast<int>(cursor + 1);
        error.message = "the XYZ file ends after " + std::to_string(parsed) + " of " +
                        std::to_string(declaredCount) + " declared atoms";
        return false;
    }
    if (out.sites.empty()) {
        error.message = "the XYZ file contains no readable atoms";
        if (parsed == 0) error.line = static_cast<int>(cursor + 1);
        return false;
    }
    out.symmetryOpCount = 0;
    if (options.expandSymmetry && out.periodic) {
        ExpandStructureSymmetry(out, options.mergeTolerance);
    } else {
        out.atoms.clear();
        out.atoms.reserve(out.sites.size());
        for (size_t k = 0; k < out.sites.size(); ++k) {
            const AtomSite& site = out.sites[k];
            Atom atom;
            atom.frac = site.frac;
            atom.cart = site.cart;
            atom.z = site.z;
            atom.site = static_cast<int>(k);
            atom.symOp = 0;
            atom.occupancy = static_cast<float>(site.occupancy);
            atom.generated = false;
            out.atoms.push_back(atom);
        }
        out.symmetryExpanded = false;
    }
    if (options.expandSymmetry && out.atoms.size() > options.maxSites) {
        out.atoms.resize(options.maxSites);
        out.truncated = true;
        AddWarning(warnings, "the structure was truncated to " +
                                 std::to_string(static_cast<unsigned long long>(options.maxSites)) + " atoms");
    }
    out.warnings = warnings;
    return true;
}

}  // namespace cx
