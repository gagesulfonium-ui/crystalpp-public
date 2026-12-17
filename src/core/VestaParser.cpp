// crystal++ — VESTA (.vesta/.vta) reader.
//
// VESTA files are section based:
//   CELLP   six cell parameters (the second line is the error matrix)
//   GROUP   <IT number> <setting> <Hermann-Mauguin symbol>
//   SYMOP   <tx ty tz> <r11 r12 r13 r21 r22 r23 r31 r32 r33> <flag>
//   STRUC   <index> <symbol> <label> <occupancy> <x y z> <site> <multiplicity>
//           optionally followed by an indented displacement-parameter line
// Explicit SYMOP operations always win; GROUP is only used as a fallback when
// the built-in generator knows the space-group number.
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

// Comma decimal separators appear in files produced from locales using ','.
std::string NormalizeDecimalComma(std::string_view token) {
    std::string s(token);
    const size_t comma = s.find(',');
    if (comma == std::string::npos) return s;
    if (s.find('.') == std::string::npos && s.find(',', comma + 1) == std::string::npos) s[comma] = '.';
    return s;
}

bool ParseNumberToken(std::string_view token, double& value) {
    const std::string s = NormalizeDecimalComma(Trim(token));
    if (s.empty()) return false;
    char* end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    if (end == s.c_str() || !std::isfinite(v)) return false;
    while (*end != '\0' && std::isspace(static_cast<unsigned char>(*end))) ++end;
    if (*end != '\0') return false;
    value = v;
    return true;
}

bool ParseIntToken(std::string_view token, int& value) {
    const std::string s = Trim(token);
    if (s.empty()) return false;
    char* end = nullptr;
    const long v = std::strtol(s.c_str(), &end, 10);
    if (end == s.c_str()) return false;
    while (*end != '\0' && std::isspace(static_cast<unsigned char>(*end))) ++end;
    if (*end != '\0') return false;
    value = static_cast<int>(v);
    return true;
}

// A section header is a single all-uppercase identifier token (CELLP, STRUC, ...).
bool LooksLikeSection(std::string_view line) {
    const std::string trimmed = Trim(line);
    if (trimmed.size() < 2) return false;
    if (!std::isupper(static_cast<unsigned char>(trimmed[0]))) return false;
    for (char c : trimmed) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (!(std::isupper(u) || std::isdigit(u) || c == '_')) return false;
    }
    return true;
}

bool AllZeroNumbers(const std::vector<std::string>& tokens) {
    if (tokens.size() < 6) return false;
    for (const std::string& token : tokens) {
        double v = 0.0;
        if (!ParseNumberToken(token, v) || std::fabs(v) > 1e-12) return false;
    }
    return true;
}

// Formats a rotation/translation pair as an extended Hermann-Mauguin triplet so
// downstream code never has to rebuild the text from the matrix.
std::string FormatSymmetryText(const int r[3][3], const double t[3]) {
    auto fractionText = [](double value) {
        value -= std::floor(value);
        if (value < 1e-9 || value > 1.0 - 1e-9) return std::string();
        for (int denominator = 2; denominator <= 24; ++denominator) {
            const double scaled = value * denominator;
            const double rounded = std::round(scaled);
            if (std::fabs(scaled - rounded) < 1e-6 && rounded >= 1.0) {
                char buffer[32];
                std::snprintf(buffer, sizeof(buffer), "%d/%d", static_cast<int>(rounded), denominator);
                return std::string(buffer);
            }
        }
        char buffer[32];
        std::snprintf(buffer, sizeof(buffer), "%.6f", value);
        return std::string(buffer);
    };

    std::string out;
    for (int row = 0; row < 3; ++row) {
        if (row > 0) out.push_back(',');
        bool wroteTerm = false;
        for (int column = 0; column < 3; ++column) {
            const int coefficient = r[row][column];
            if (coefficient == 0) continue;
            if (!wroteTerm) {
                if (coefficient < 0) out.push_back('-');
            } else {
                out.push_back(coefficient < 0 ? '-' : '+');
            }
            const int magnitude = std::abs(coefficient);
            if (magnitude != 1) out += std::to_string(magnitude);
            out += "xyz"[column];
            wroteTerm = true;
        }
        const std::string fraction = fractionText(t[row]);
        if (!fraction.empty()) {
            if (wroteTerm) out.push_back('+');
            out += fraction;
        } else if (!wroteTerm) {
            out.push_back('0');
        }
    }
    return out;
}

}  // namespace

bool ParseVestaText(std::string_view text, Structure& out, ParseError& error, const ParseOptions& options) {
    error = {};
    std::string warnings;
    const std::vector<std::string> lines = SplitLines(text);
    if (lines.empty()) {
        error.message = "the VESTA file is empty";
        return false;
    }

    out = Structure{};
    out.format = SourceFormat::Vesta;

    double a = 0.0, b = 0.0, c = 0.0;
    double alpha = 90.0, beta = 90.0, gamma = 90.0;
    bool haveCell = false;
    int crystalCount = 0;
    std::string groupLine;
    int spaceGroupNumber = 0;
    std::string spaceGroupName;
    bool haveSymop = false;
    int skippedOps = 0;

    size_t i = 0;
    while (i < lines.size()) {
        const std::string line = Trim(lines[i]);
        if (line.empty()) {
            ++i;
            continue;
        }
        const std::string lower = LowerAscii(line);
        if (lower.rfind("#vesta_format_version", 0) == 0 || lower.rfind("vesta_format_version", 0) == 0) {
            ++i;
            continue;
        }
        if (line == "CRYSTAL") {
            ++crystalCount;
            ++i;
            // Only the first crystal is loaded; later blocks are ignored once a
            // cell and atoms were collected.
            if (crystalCount > 1 && (haveCell || !out.sites.empty())) break;
            continue;
        }
        if (line == "TITLE") {
            for (size_t j = i + 1; j < lines.size(); ++j) {
                const std::string candidate = Trim(lines[j]);
                if (candidate.empty()) continue;
                if (LooksLikeSection(candidate)) break;
                out.title = CollapseWhitespace(candidate);
                i = j;
                break;
            }
            ++i;
            continue;
        }
        if (line == "CELLP") {
            // Six numbers may be split over one or two lines; the following
            // line holds the standard-uncertainty matrix and is ignored.
            double values[6] = {};
            int found = 0;
            for (size_t j = i + 1; j < lines.size() && found < 6; ++j) {
                const std::string candidate = Trim(lines[j]);
                if (candidate.empty()) continue;
                if (LooksLikeSection(candidate)) break;
                const std::vector<std::string> tokens = SplitWhitespace(candidate);
                for (const std::string& token : tokens) {
                    double v = 0.0;
                    if (!ParseNumberToken(token, v)) continue;
                    if (found < 6) values[found++] = v;
                }
                i = j;
            }
            if (found == 6) {
                a = values[0];
                b = values[1];
                c = values[2];
                alpha = values[3];
                beta = values[4];
                gamma = values[5];
                haveCell = true;
            }
            ++i;
            continue;
        }
        if (line == "GROUP") {
            for (size_t j = i + 1; j < lines.size(); ++j) {
                const std::string candidate = Trim(lines[j]);
                if (candidate.empty()) continue;
                if (LooksLikeSection(candidate)) break;
                groupLine = candidate;
                i = j;
                break;
            }
            ++i;
            continue;
        }
        if (line == "SYMOP") {
            for (size_t j = i + 1; j < lines.size(); ++j) {
                const std::string candidate = Trim(lines[j]);
                if (candidate.empty()) continue;
                if (LooksLikeSection(candidate)) break;
                const std::vector<std::string> tokens = SplitWhitespace(candidate);
                if (tokens.size() < 12) break;  // malformed row ends the section
                double values[12] = {};
                bool ok = true;
                for (size_t k = 0; k < 12; ++k) {
                    if (!ParseNumberToken(tokens[k], values[k])) {
                        ok = false;
                        break;
                    }
                }
                if (!ok) break;
                SymOp op;
                op.t[0] = values[0];
                op.t[1] = values[1];
                op.t[2] = values[2];
                bool validMatrix = true;
                for (int row = 0; row < 3; ++row) {
                    for (int column = 0; column < 3; ++column) {
                        const double v = values[3 + row * 3 + column];
                        const double rounded = std::round(v);
                        if (!std::isfinite(v) || std::fabs(v - rounded) > 1e-3 || std::fabs(rounded) > 4.0) {
                            validMatrix = false;
                        }
                        op.r[row][column] = static_cast<int>(rounded);
                    }
                }
                const int det =
                    op.r[0][0] * (op.r[1][1] * op.r[2][2] - op.r[1][2] * op.r[2][1]) -
                    op.r[0][1] * (op.r[1][0] * op.r[2][2] - op.r[1][2] * op.r[2][0]) +
                    op.r[0][2] * (op.r[1][0] * op.r[2][1] - op.r[1][1] * op.r[2][0]);
                i = j;
                if (!validMatrix || (det != 1 && det != -1)) {
                    ++skippedOps;
                    continue;
                }
                bool duplicate = false;
                for (const SymOp& existing : out.symmetryOps) {
                    if (SameOperation(existing, op, 1e-4)) {
                        duplicate = true;
                        break;
                    }
                }
                if (duplicate) continue;
                op.text = FormatSymmetryText(op.r, op.t);
                out.symmetryOps.push_back(std::move(op));
                haveSymop = true;
            }
            ++i;
            continue;
        }
        if (line == "STRUC") {
            // Occupancy zero or negative is a VESTA convention for "fully
            // occupied"; labels may be omitted.
            const auto addSite = [&](const std::string& symbolText, const std::string& labelText, double occupancy,
                                     const DVec3& frac, int index) {
                AtomSite site;
                site.label = labelText;
                site.element.clear();
                site.z = ResolveElementToken(symbolText, site.element);
                if (site.z <= 0) site.z = ResolveElementToken(labelText, site.element);
                if (site.z <= 0) {
                    site.element = "X";
                    site.z = 0;
                }
                if (site.label.empty() || site.label == "." || site.label == "?") {
                    site.label = site.element + std::to_string(index > 0 ? index
                                                                        : static_cast<int>(out.sites.size()) + 1);
                }
                site.occupancy = (occupancy > 0.0) ? occupancy : 1.0;
                site.frac = frac;
                out.sites.push_back(std::move(site));
            };
            for (size_t j = i + 1; j < lines.size(); ++j) {
                const std::string candidate = Trim(lines[j]);
                if (candidate.empty()) continue;
                if (LooksLikeSection(candidate)) break;
                const std::vector<std::string> tokens = SplitWhitespace(candidate);
                if (AllZeroNumbers(tokens)) break;  // "0 0 0 0 0 0 0" terminator
                if (tokens.size() < 4) continue;    // displacement-parameter line
                bool added = false;
                if (tokens.size() >= 7) {
                    // Standard layout: <index> <symbol> <label> <occupancy> <x> <y> <z> ...
                    int index = 0;
                    double occupancy = 1.0;
                    double x = 0.0, y = 0.0, z = 0.0;
                    if (ParseIntToken(tokens[0], index) && !tokens[1].empty() &&
                        std::isalpha(static_cast<unsigned char>(tokens[1][0])) &&
                        ParseNumberToken(tokens[3], occupancy) && ParseNumberToken(tokens[4], x) &&
                        ParseNumberToken(tokens[5], y) && ParseNumberToken(tokens[6], z)) {
                        addSite(tokens[1], tokens[2], occupancy, DVec3(x, y, z), index);
                        added = true;
                    }
                }
                if (!added) {
                    // Tolerated variant: <label> <x> <y> <z> [<occupancy>].
                    double x = 0.0, y = 0.0, z = 0.0;
                    double occupancy = 1.0;
                    if (!tokens[0].empty() && std::isalpha(static_cast<unsigned char>(tokens[0][0])) &&
                        ParseNumberToken(tokens[1], x) && ParseNumberToken(tokens[2], y) &&
                        ParseNumberToken(tokens[3], z)) {
                        if (tokens.size() >= 5) ParseNumberToken(tokens[4], occupancy);
                        addSite(tokens[0], tokens[0], occupancy, DVec3(x, y, z), 0);
                        added = true;
                    }
                }
                if (!added) continue;
                i = j;
                if (out.sites.size() >= options.maxSites) {
                    out.truncated = true;
                    AddWarning(warnings, "the atom count exceeds the configured limit of " +
                                             std::to_string(static_cast<unsigned long long>(options.maxSites)));
                    break;
                }
            }
            ++i;
            continue;
        }
        ++i;
    }

    if (!haveCell) {
        error.message = "the VESTA file contains no CELLP unit cell";
        return false;
    }
    std::string cellError;
    if (!out.cell.SetFromParameters(a, b, c, alpha, beta, gamma, &cellError)) {
        error.message = "invalid VESTA unit cell parameters: " + cellError;
        return false;
    }
    out.periodic = true;

    if (out.sites.empty()) {
        error.message = "the VESTA file contains no STRUC atoms";
        return false;
    }
    for (size_t k = 0; k < out.sites.size(); ++k) {
        out.sites[k].cart = out.cell.ToCart(out.sites[k].frac);
    }

    // GROUP: "<IT number> <setting> <Hermann-Mauguin symbol>"
    if (!groupLine.empty()) {
        const std::vector<std::string> tokens = SplitWhitespace(groupLine);
        if (!tokens.empty()) {
            int number = 0;
            if (ParseIntToken(tokens[0], number) && number >= 1 && number <= 230) {
                spaceGroupNumber = number;
                spaceGroupName.clear();
                for (size_t k = 2; k < tokens.size(); ++k) {
                    if (!spaceGroupName.empty()) spaceGroupName.push_back(' ');
                    spaceGroupName += tokens[k];
                }
                if (spaceGroupName.empty()) spaceGroupName = "#" + std::to_string(number);
            } else {
                spaceGroupName = CollapseWhitespace(groupLine);
            }
        }
    }
    out.spaceGroupNumber = spaceGroupNumber;
    out.spaceGroupName = spaceGroupName;

    // Without SYMOP rows, fall back to the built-in generator when the GROUP
    // number is one it knows; otherwise the asymmetric unit is shown as written.
    if (!haveSymop) {
        if (spaceGroupNumber > 0) {
            out.symmetryOps = BuiltinSpaceGroupOperations(spaceGroupNumber);
        }
        if (out.symmetryOps.empty()) {
            AddNote(out.note, "symmetry operations missing; using supplied sites (no SYMOP section).");
        }
    }
    if (skippedOps > 0) {
        AddWarning(warnings, std::to_string(skippedOps) + " degenerate SYMOP row(s) were ignored");
    }
    out.symmetryOpCount = static_cast<int>(out.symmetryOps.size());
    if (out.title.empty()) out.title = "VESTA structure";

    // -------------------------------------------------------------- expansion
    const size_t opCount = std::max<size_t>(out.symmetryOps.size(), 1);
    const bool tooLarge = out.sites.size() > (4u * 1000u * 1000u) / opCount;
    if (!options.keepHydrogen) {
        const size_t before = out.sites.size();
        std::vector<AtomSite> kept;
        kept.reserve(before);
        for (AtomSite& site : out.sites) {
            if (site.z == 1) continue;
            kept.push_back(std::move(site));
        }
        if (kept.size() != before) {
            AddNote(out.note, std::to_string(before - kept.size()) + " hydrogen atom(s) were hidden.");
            out.sites = std::move(kept);
        }
    }
    if (out.sites.empty()) {
        error.message = "the VESTA file contains no atoms after filtering";
        return false;
    }
    if (options.expandSymmetry && !tooLarge) {
        ExpandStructureSymmetry(out, options.mergeTolerance);
    } else {
        if (options.expandSymmetry && tooLarge) {
            AddNote(out.note, "symmetry expansion was skipped because the structure is too large.");
        }
        out.atoms.clear();
        out.atoms.reserve(out.sites.size());
        for (size_t k = 0; k < out.sites.size(); ++k) {
            const AtomSite& site = out.sites[k];
            Atom atom;
            atom.frac = site.frac;
            atom.cart = out.cell.ToCart(site.frac);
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
        AddWarning(warnings, "the expanded structure was truncated to " +
                                 std::to_string(static_cast<unsigned long long>(options.maxSites)) + " atoms");
    }
    out.warnings = warnings;
    return true;
}

}  // namespace cx
