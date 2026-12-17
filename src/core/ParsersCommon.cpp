// crystal++ - file loading/dispatch and structure export.
//
// Everything here is written so that no exception can escape across the API:
// callers get a bool plus a ParseError / error string. Writes use '\n' line
// endings and UTF-8 so exported files are portable.
#include "Parsers.h"

#include "Bonding.h"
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
#include <iterator>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace cx {
namespace {

// ---------------------------------------------------------------- text helpers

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

// ---------------------------------------------------------------- formatting

std::string FormatFixed6(double value) {
    if (!std::isfinite(value)) value = 0.0;
    if (std::fabs(value) < 5e-7) value = 0.0;  // avoid "-0.000000"
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.6f", value);
    return std::string(buffer);
}

// CIF data block names are non-quoted strings: keep them to a safe alphabet.
std::string SanitizeCifName(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (unsigned char c : text) {
        if (std::isalnum(c) || c == '_' || c == '-' || c == '.') {
            out.push_back(static_cast<char>(c));
        } else if (!out.empty() && out.back() != '_') {
            out.push_back('_');
        }
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    if (!out.empty() && std::isdigit(static_cast<unsigned char>(out.front()))) out.insert(out.begin(), 'n');
    return out;
}

// Quotes a CIF text value with whichever quote character does not occur inside.
std::string QuoteCifText(std::string_view text) {
    std::string value = CollapseWhitespace(text);
    if (value.empty()) return "''";
    const bool hasSingle = value.find('\'') != std::string::npos;
    const bool hasDouble = value.find('"') != std::string::npos;
    if (!hasSingle) return "'" + value + "'";
    if (!hasDouble) return "\"" + value + "\"";
    for (char& c : value) {
        if (c == '\'' || c == '"') c = ' ';
    }
    return "'" + value + "'";
}

std::string SanitizeLabel(std::string_view text, std::string_view fallback) {
    std::string out;
    out.reserve(text.size());
    for (unsigned char c : text) {
        if (std::isalnum(c) || c == '_' || c == '-' || c == '.' || c == '+' || c == '(' || c == ')') {
            out.push_back(static_cast<char>(c));
        } else if (!out.empty() && out.back() != '_') {
            out.push_back('_');
        }
    }
    while (!out.empty() && out.front() == '_') out.erase(out.begin());
    while (!out.empty() && out.back() == '_') out.pop_back();
    if (out.empty()) out = std::string(fallback);
    if (out.empty() || out.front() == '_') out = "X" + out;
    return out;
}

std::string SanitizeElementSymbol(std::string_view text, int z) {
    if (z > 0 && z <= ElementCount()) return GetElement(z).symbol;
    std::string out;
    for (unsigned char c : text) {
        if (std::isalpha(c)) out.push_back(static_cast<char>(c));
        if (out.size() == 2) break;
    }
    if (out.empty()) out = "X";
    out[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[0])));
    if (out.size() > 1) out[1] = static_cast<char>(std::tolower(static_cast<unsigned char>(out[1])));
    return out;
}

// Extended Hermann-Mauguin triplet built from the rotation matrix. Used when
// the operation text is missing or not transportable.
std::string SymmetryTextFromMatrix(const int r[3][3], const double t[3]) {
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

bool IsTransportableSymmetryText(std::string_view text) {
    if (text.empty()) return false;
    int commas = 0;
    for (char c : text) {
        if (c == ',') {
            ++commas;
            continue;
        }
        if (c == 'x' || c == 'X' || c == 'y' || c == 'Y' || c == 'z' || c == 'Z') continue;
        if (std::isdigit(static_cast<unsigned char>(c))) continue;
        if (c == '+' || c == '-' || c == '/' || c == '.' || c == ' ') continue;
        return false;
    }
    return commas == 2;
}

std::string SymmetryTextForExport(const SymOp& op) {
    if (IsTransportableSymmetryText(op.text)) return CollapseWhitespace(op.text);
    return SymmetryTextFromMatrix(op.r, op.t);
}

// ---------------------------------------------------------------- formats

SourceFormat FormatFromPath(std::string_view fileNameLower, std::string_view extensionLower) {
    if (extensionLower == ".cif") return SourceFormat::Cif;
    if (extensionLower == ".xyz") return SourceFormat::Xyz;
    if (extensionLower == ".vesta" || extensionLower == ".vta") return SourceFormat::Vesta;
    if (extensionLower == ".vasp" || extensionLower == ".poscar" || extensionLower == ".contcar") {
        return SourceFormat::Poscar;
    }
    if (extensionLower == ".pdb" || extensionLower == ".ent") return SourceFormat::Pdb;
    if (fileNameLower == "poscar" || fileNameLower == "contcar" ||
        fileNameLower.rfind("poscar", 0) == 0 || fileNameLower.rfind("contcar", 0) == 0) {
        return SourceFormat::Poscar;
    }
    return SourceFormat::Unknown;
}

bool LineEquals(std::string_view text, size_t begin, size_t end, std::string_view wanted) {
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    if (end - begin != wanted.size()) return false;
    for (size_t k = 0; k < wanted.size(); ++k) {
        if (static_cast<char>(std::tolower(static_cast<unsigned char>(text[begin + k]))) != wanted[k]) return false;
    }
    return true;
}

SourceFormat SniffFormat(std::string_view text) {
    const size_t limit = std::min<size_t>(text.size(), 65536);
    const std::string sample = LowerAscii(text.substr(0, limit));
    const auto contains = [&sample](std::string_view needle) {
        return sample.find(needle) != std::string::npos;
    };

    // VESTA: "#VESTA_FORMAT_VERSION ..." or a CELLP section header.
    if (contains("vesta_format")) return SourceFormat::Vesta;
    {
        size_t begin = 0;
        while (begin < sample.size()) {
            size_t end = sample.find('\n', begin);
            if (end == std::string::npos) end = sample.size();
            if (LineEquals(sample, begin, end, "cellp")) return SourceFormat::Vesta;
            begin = end + 1;
        }
    }

    // XYZ: the first non-blank line is a bare atom count.
    {
        size_t begin = 0;
        while (begin < sample.size() && std::isspace(static_cast<unsigned char>(sample[begin]))) ++begin;
        size_t end = begin;
        while (end < sample.size() && std::isdigit(static_cast<unsigned char>(sample[end]))) ++end;
        if (end > begin) {
            size_t tail = end;
            while (tail < sample.size() && sample[tail] != '\n') ++tail;
            bool onlySpace = true;
            for (size_t k = end; k < tail; ++k) {
                if (!std::isspace(static_cast<unsigned char>(sample[k]))) {
                    onlySpace = false;
                    break;
                }
            }
            if (onlySpace) return SourceFormat::Xyz;
        }
    }

    if (contains("data_") || contains("_cell_length") || contains("_atom_site") ||
        contains("_symmetry_equiv") || contains("_space_group") || contains("_chemical_formula") ||
        contains("loop_")) {
        return SourceFormat::Cif;
    }

    // PDB: ATOM/HETATM/CRYST1 record headers at line start.
    {
        size_t begin = 0;
        while (begin < sample.size()) {
            size_t end = sample.find('\n', begin);
            if (end == std::string::npos) end = sample.size();
            const std::string_view line(sample.data() + begin, end - begin);
            if (line.rfind("atom  ", 0) == 0 || line.rfind("hetatm", 0) == 0 || line.rfind("cryst1", 0) == 0) {
                return SourceFormat::Pdb;
            }
            begin = end + 1;
        }
    }

    // POSCAR / CONTCAR: line 7 or 8 is Direct / Cartesian / Selective dynamics.
    {
        size_t begin = 0;
        int lineNum = 0;
        while (begin < sample.size() && lineNum < 10) {
            size_t end = sample.find('\n', begin);
            if (end == std::string::npos) end = sample.size();
            if (lineNum >= 6 && lineNum <= 8) {
                if (LineEquals(sample, begin, end, "direct") || LineEquals(sample, begin, end, "cartesian") ||
                    LineEquals(sample, begin, end, "selective dynamics")) {
                    return SourceFormat::Poscar;
                }
            }
            begin = end + 1;
            ++lineNum;
        }
    }
    return SourceFormat::Unknown;
}

const char* FormatLabel(SourceFormat format) {
    switch (format) {
        case SourceFormat::Cif:
            return "CIF";
        case SourceFormat::Xyz:
            return "XYZ";
        case SourceFormat::Vesta:
            return "VESTA";
        case SourceFormat::Poscar:
            return "POSCAR";
        case SourceFormat::Pdb:
            return "PDB";
        default:
            break;
    }
    return "structure";
}

bool ParseWithFormat(SourceFormat format, std::string_view text, Structure& out, ParseError& error,
                     const ParseOptions& options) {
    switch (format) {
        case SourceFormat::Cif:
            return ParseCifText(text, out, error, options);
        case SourceFormat::Xyz:
            return ParseXyzText(text, out, error, options);
        case SourceFormat::Vesta:
            return ParseVestaText(text, out, error, options);
        case SourceFormat::Poscar:
            return ParsePoscarText(text, out, error, options);
        case SourceFormat::Pdb:
            return ParsePdbText(text, out, error, options);
        default:
            break;
    }
    error.message = "unsupported structure format";
    return false;
}

bool WriteBinaryFile(const std::wstring& path, std::string_view text, std::string* error) {
    try {
        std::ofstream file(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
        if (!file) {
            if (error) *error = "could not open the file for writing";
            return false;
        }
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        file.flush();
        if (!file) {
            if (error) *error = "the file could not be written completely";
            return false;
        }
        return true;
    } catch (const std::exception& e) {
        if (error) *error = std::string("writing failed: ") + e.what();
        return false;
    }
}

}  // namespace

// ---------------------------------------------------------------- elements

int ResolveElementToken(std::string_view raw, std::string& symbol) {
    std::string s = Trim(raw);
    if (s.size() >= 2) {
        const char first = s.front();
        const char last = s.back();
        if ((first == '\'' && last == '\'') || (first == '"' && last == '"')) {
            s = Trim(std::string_view(s).substr(1, s.size() - 2));
        }
    }
    if (s.empty() || s == "." || s == "?") return 0;
    if (std::isdigit(static_cast<unsigned char>(s[0]))) {
        const int z = AtomicNumberFromText(s);
        if (z > 0) {
            symbol = GetElement(z).symbol;
            return z;
        }
        return 0;
    }
    size_t letters = 0;
    while (letters < s.size() && std::isalpha(static_cast<unsigned char>(s[letters]))) ++letters;
    if (letters == 0) return 0;

    const std::string_view alphaRun = std::string_view(s).substr(0, letters);
    const std::string lowerRun = LowerAscii(alphaRun);
    if (lowerRun == "x" || lowerRun == "xx" || lowerRun == "unk" || lowerRun == "unknown" ||
        lowerRun == "dum" || lowerRun == "dummy") {
        return 0;
    }
    if (letters >= 3) {
        if (lowerRun == "deuterium" || lowerRun == "tritium") {
            symbol = "H";
            return 1;
        }
        if (const ElementInfo* named = FindElementBySymbol(alphaRun); named && named->z > 0) {
            symbol = named->symbol;
            return named->z;
        }
    }
    for (size_t len = std::min<size_t>(letters, 2); len > 0; --len) {
        const ElementInfo* info = FindElementBySymbol(std::string_view(s).substr(0, len));
        if (info && info->z > 0) {
            symbol = info->symbol;
            return info->z;
        }
    }
    if (letters == 1) {
        const char first = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
        if (first == 'D' || first == 'T') {  // deuterium / tritium labels (D, D1, T, T2)
            symbol = "H";
            return 1;
        }
    }
    return 0;
}

// ---------------------------------------------------------------- read

bool ReadTextFile(const std::wstring& path, std::string& out, std::string* error) {
    out.clear();
    if (error) error->clear();
    if (path.empty()) {
        if (error) *error = "the file path is empty";
        return false;
    }
    std::string raw;
    try {
        const std::filesystem::path fsPath(path);
        std::ifstream file(fsPath, std::ios::binary | std::ios::ate);
        if (!file) {
            if (error) *error = "could not open the file";
            return false;
        }
        const std::streampos endPos = file.tellg();
        if (endPos >= 0) {
            const uint64_t byteSize = static_cast<uint64_t>(endPos);
            constexpr uint64_t kMaxTextFileBytes = 512ULL * 1024ULL * 1024ULL;
            if (byteSize > kMaxTextFileBytes) {
                if (error) *error = "the file exceeds the maximum supported size (512 MB)";
                return false;
            }
            raw.resize(static_cast<size_t>(byteSize));
            file.seekg(0, std::ios::beg);
            if (!raw.empty()) {
                file.read(raw.data(), static_cast<std::streamsize>(raw.size()));
            }
            if (!file && !file.eof()) {
                if (error) *error = "the file could not be read completely";
                return false;
            }
            raw.resize(static_cast<size_t>(file.gcount()));
        } else {
            file.clear();
            file.seekg(0, std::ios::beg);
            raw.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
            if (file.bad()) {
                if (error) *error = "the file could not be read completely";
                return false;
            }
        }
    } catch (const std::exception& e) {
        if (error) *error = std::string("reading failed: ") + e.what();
        return false;
    }

    // UTF-16 with a byte order mark: re-encode as UTF-8. Some Windows tools
    // still produce these and they are otherwise unreadable.
    if (raw.size() >= 2) {
        const unsigned char b0 = static_cast<unsigned char>(raw[0]);
        const unsigned char b1 = static_cast<unsigned char>(raw[1]);
        const bool littleEndian = (b0 == 0xFF && b1 == 0xFE);
        const bool bigEndian = (b0 == 0xFE && b1 == 0xFF);
        if (littleEndian || bigEndian) {
            std::string converted;
            converted.reserve(raw.size());
            const size_t units = (raw.size() - 2) / 2;
            char32_t pendingHigh = 0;
            for (size_t k = 0; k < units; ++k) {
                const unsigned char lo = static_cast<unsigned char>(raw[2 + k * 2 + (littleEndian ? 0 : 1)]);
                const unsigned char hi = static_cast<unsigned char>(raw[2 + k * 2 + (littleEndian ? 1 : 0)]);
                const char32_t unit = (static_cast<char32_t>(hi) << 8) | static_cast<char32_t>(lo);
                if (unit == 0) continue;
                if (pendingHigh != 0) {
                    if (unit >= 0xDC00 && unit <= 0xDFFF) {
                        const char32_t cp = 0x10000 + ((pendingHigh - 0xD800) << 10) + (unit - 0xDC00);
                        AppendUtf8(converted, cp);
                        pendingHigh = 0;
                        continue;
                    }
                    AppendUtf8(converted, 0xFFFD);
                    pendingHigh = 0;
                }
                if (unit >= 0xD800 && unit <= 0xDBFF) {
                    pendingHigh = unit;
                    continue;
                }
                if (unit >= 0xDC00 && unit <= 0xDFFF) {
                    AppendUtf8(converted, 0xFFFD);
                    continue;
                }
                AppendUtf8(converted, unit);
            }
            if (pendingHigh != 0) AppendUtf8(converted, 0xFFFD);
            raw.swap(converted);
        }
    }

    size_t start = 0;
    if (raw.size() >= 3 && static_cast<unsigned char>(raw[0]) == 0xEF &&
        static_cast<unsigned char>(raw[1]) == 0xBB && static_cast<unsigned char>(raw[2]) == 0xBF) {
        start = 3;
    }

    if (start == 0 && raw.find('\r') == std::string::npos) {
        out = std::move(raw);
        return true;
    }

    out.clear();
    out.reserve(raw.size() - start);
    for (size_t i = start; i < raw.size(); ++i) {
        const char c = raw[i];
        if (c == '\r') {
            out.push_back('\n');
            if (i + 1 < raw.size() && raw[i + 1] == '\n') ++i;
            continue;
        }
        out.push_back(c);
    }
    return true;
}

// ---------------------------------------------------------------- load

bool LoadStructureFile(const std::wstring& path, Structure& out, ParseError& error, const ParseOptions& options) {
    error = {};
    try {
        std::string text;
        std::string readError;
        if (!ReadTextFile(path, text, &readError)) {
            error.message = readError.empty() ? "could not read the file" : readError;
            return false;
        }
        if (text.empty()) {
            error.message = "the file is empty";
            return false;
        }

        std::string fileNameLower;
        std::string extensionLower;
        try {
            const std::filesystem::path fsPath(path);
            fileNameLower = LowerAscii(WideToUtf8(fsPath.filename().wstring()));
            extensionLower = LowerAscii(WideToUtf8(fsPath.extension().wstring()));
        } catch (const std::exception&) {
            fileNameLower.clear();
            extensionLower.clear();
        }

        std::vector<SourceFormat> order;
        const auto pushUnique = [&order](SourceFormat format) {
            if (format == SourceFormat::Unknown) return;
            if (std::find(order.begin(), order.end(), format) == order.end()) order.push_back(format);
        };
        pushUnique(FormatFromPath(fileNameLower, extensionLower));
        pushUnique(SniffFormat(text));
        pushUnique(SourceFormat::Cif);
        pushUnique(SourceFormat::Vesta);
        pushUnique(SourceFormat::Poscar);
        pushUnique(SourceFormat::Pdb);
        pushUnique(SourceFormat::Xyz);

        Structure parsed;
        SourceFormat matchedFormat = SourceFormat::Unknown;
        bool success = false;
        ParseError firstError;
        for (SourceFormat format : order) {
            Structure candidate;
            ParseError attemptError;
            if (ParseWithFormat(format, text, candidate, attemptError, options)) {
                parsed = std::move(candidate);
                matchedFormat = format;
                success = true;
                break;
            }
            if (firstError.message.empty()) firstError = attemptError;
        }
        if (!success) {
            error = firstError;
            if (error.message.empty()) error.message = "the file is not a recognised structure file";
            return false;
        }
        if (parsed.format == SourceFormat::Unknown) parsed.format = matchedFormat;

        out = std::move(parsed);
        out.sourcePathUtf8 = WideToUtf8(path);
        if (out.title.empty()) {
            try {
                out.title = WideToUtf8(std::filesystem::path(path).stem().wstring());
            } catch (const std::exception&) {
                out.title = FormatLabel(out.format);
            }
        }
        AddNote(out.note, "loaded as " + std::string(FormatLabel(out.format)) + ".");

        try {
            // RebuildBondTable appends its own summary to structure.note.
            BondingReport report;
            RebuildBondTable(out, BondingOptions{}, &report);
            RefreshStructure(out);
        } catch (const std::exception& e) {
            AddWarning(out.warnings, std::string("the bond table could not be rebuilt: ") + e.what());
            try {
                RefreshStructure(out);
            } catch (const std::exception&) {
                // Analysis helpers must never break loading.
            }
        }
        if (out.truncated) AddWarning(out.warnings, "the structure was truncated while loading");
        return true;
    } catch (const std::exception& e) {
        error.message = std::string("unexpected error while loading the structure: ") + e.what();
        error.line = 0;
        return false;
    } catch (...) {
        error.message = "unexpected error while loading the structure";
        error.line = 0;
        return false;
    }
}

// ---------------------------------------------------------------- CIF export

bool SaveStructureToCif(const Structure& structure, const std::wstring& path, std::string* error) {
    if (error) error->clear();
    if (path.empty()) {
        if (error) *error = "the file path is empty";
        return false;
    }
    const bool hasSites = !structure.sites.empty();
    const bool hasAtoms = !structure.atoms.empty();
    if (!hasSites && !hasAtoms) {
        if (error) *error = "the structure contains no atoms";
        return false;
    }

    const bool realCell = structure.cell.valid;
    std::string text;
    std::string name = SanitizeCifName(structure.blockName);
    if (name.empty()) name = SanitizeCifName(structure.title);
    if (name.empty()) name = "crystalpp";
    text += "data_" + name + "\n";
    text += "# written by crystal++\n";
    text += "_chemical_name_common " +
            QuoteCifText(structure.title.empty() ? std::string("crystal++ structure") : structure.title) + "\n";
    std::string formula = structure.formula;
    if (formula.empty()) formula = structure.cellContents;
    if (!formula.empty()) text += "_chemical_formula_sum " + QuoteCifText(formula) + "\n";
    if (realCell) {
        if (hasSites) {
            if (!structure.spaceGroupName.empty()) {
                text += "_symmetry_space_group_name_H-M " + QuoteCifText(structure.spaceGroupName) + "\n";
            }
            if (structure.spaceGroupNumber > 0) {
                text += "_symmetry_Int_Tables_number " + std::to_string(structure.spaceGroupNumber) + "\n";
            }
            if (!structure.hallName.empty()) {
                text += "_symmetry_space_group_name_Hall " + QuoteCifText(structure.hallName) + "\n";
            }
        } else {
            text += "_symmetry_space_group_name_H-M 'P 1'\n";
            text += "_symmetry_Int_Tables_number 1\n";
        }
        text += "_cell_length_a " + FormatFixed6(structure.cell.a) + "\n";
        text += "_cell_length_b " + FormatFixed6(structure.cell.b) + "\n";
        text += "_cell_length_c " + FormatFixed6(structure.cell.c) + "\n";
        text += "_cell_angle_alpha " + FormatFixed6(structure.cell.alpha) + "\n";
        text += "_cell_angle_beta " + FormatFixed6(structure.cell.beta) + "\n";
        text += "_cell_angle_gamma " + FormatFixed6(structure.cell.gamma) + "\n";
        text += "_cell_volume " + FormatFixed6(structure.cell.volume > 0.0 ? structure.cell.volume : 1.0) + "\n";

        // Symmetry operations: the asymmetric unit is only meaningful together with
        // them, so identity is written when the structure carries none.
        std::vector<std::string> operations;
        if (hasSites) {
            for (const SymOp& op : structure.symmetryOps) {
                std::string opText = SymmetryTextForExport(op);
                if (!opText.empty()) operations.push_back(std::move(opText));
            }
        }
        if (operations.empty()) operations.push_back("x,y,z");
        text += "loop_\n_symmetry_equiv_pos_as_xyz\n";
        for (const std::string& op : operations) text += QuoteCifText(op) + "\n";
    }

    text += "loop_\n";
    text += "_atom_site_label\n";
    text += "_atom_site_type_symbol\n";
    if (realCell) {
        text += "_atom_site_fract_x\n";
        text += "_atom_site_fract_y\n";
        text += "_atom_site_fract_z\n";
    } else {
        text += "_atom_site_Cartn_x\n";
        text += "_atom_site_Cartn_y\n";
        text += "_atom_site_Cartn_z\n";
    }
    text += "_atom_site_occupancy\n";
    text += "_atom_site_U_iso_or_equiv\n";

    std::unordered_set<std::string> usedLabels;
    usedLabels.reserve(hasSites ? structure.sites.size() : structure.atoms.size());
    const auto uniqueLabel = [&usedLabels](std::string label, const std::string& fallback) {
        label = SanitizeLabel(label, fallback);
        std::string candidate = label;
        int suffix = 2;
        while (!usedLabels.insert(candidate).second) {
            candidate = label + "_" + std::to_string(suffix);
            ++suffix;
        }
        return candidate;
    };

    if (hasSites) {
        int index = 0;
        for (const AtomSite& site : structure.sites) {
            ++index;
            const std::string symbol = SanitizeElementSymbol(site.element, site.z);
            DVec3 frac = site.frac;
            if (!realCell) {
                // No lattice: transport the Cartesian position through the
                // 1 Å reference box the reader uses for such files.
                frac = site.hasCartesian ? site.cart : site.frac;
            }
            const std::string label =
                uniqueLabel(site.label, symbol + std::to_string(index));
            text += label + " " + symbol + " " + FormatFixed6(frac.x) + " " + FormatFixed6(frac.y) + " " +
                    FormatFixed6(frac.z) + " " + FormatFixed6(site.occupancy) + " " +
                    FormatFixed6(site.hasUiso ? site.uiso : 0.0) + "\n";
        }
    } else {
        int index = 0;
        for (const Atom& atom : structure.atoms) {
            ++index;
            const std::string symbol = SanitizeElementSymbol(std::string(), atom.z);
            DVec3 frac = atom.frac;
            if (realCell && LengthSq(frac) < 1e-18 && LengthSq(atom.cart) > 1e-18) {
                frac = structure.cell.ToFrac(atom.cart);
            } else if (!realCell) {
                frac = atom.cart;
            }
            const std::string label = uniqueLabel(symbol + std::to_string(index), symbol);
            text += label + " " + symbol + " " + FormatFixed6(frac.x) + " " + FormatFixed6(frac.y) + " " +
                    FormatFixed6(frac.z) + " " + FormatFixed6(static_cast<double>(atom.occupancy)) + " " +
                    FormatFixed6(0.0) + "\n";
        }
    }

    return WriteBinaryFile(path, text, error);
}

// ---------------------------------------------------------------- XYZ export

bool SaveStructureToXyz(const Structure& structure, const std::wstring& path, std::string* error) {
    if (error) error->clear();
    if (path.empty()) {
        if (error) *error = "the file path is empty";
        return false;
    }
    const bool useAtoms = !structure.atoms.empty();
    const size_t count = useAtoms ? structure.atoms.size() : structure.sites.size();
    if (count == 0) {
        if (error) *error = "the structure contains no atoms";
        return false;
    }

    std::string text;
    text += std::to_string(static_cast<unsigned long long>(count)) + "\n";
    text += structure.title.empty() ? std::string("crystal++ structure") : CollapseWhitespace(structure.title);
    text += "\n";

    if (useAtoms) {
        for (const Atom& atom : structure.atoms) {
            const std::string symbol = SanitizeElementSymbol(std::string(), atom.z);
            DVec3 cart = atom.cart;
            if (LengthSq(cart) < 1e-18 && LengthSq(atom.frac) > 1e-18) {
                cart = structure.cell.valid ? structure.cell.ToCart(atom.frac) : atom.frac;
            }
            text += symbol + " " + FormatFixed6(cart.x) + " " + FormatFixed6(cart.y) + " " +
                    FormatFixed6(cart.z) + "\n";
        }
    } else {
        for (const AtomSite& site : structure.sites) {
            const std::string symbol = SanitizeElementSymbol(site.element, site.z);
            DVec3 cart = site.cart;
            if (LengthSq(cart) < 1e-18 && structure.cell.valid && LengthSq(site.frac) > 1e-18) {
                cart = structure.cell.ToCart(site.frac);
            }
            text += symbol + " " + FormatFixed6(cart.x) + " " + FormatFixed6(cart.y) + " " +
                    FormatFixed6(cart.z) + "\n";
        }
    }
    return WriteBinaryFile(path, text, error);
}

}  // namespace cx
