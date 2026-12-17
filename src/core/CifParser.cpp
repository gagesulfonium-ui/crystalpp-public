// crystal++ — CIF (Crystallographic Information File) reader.
//
// The reader is intentionally liberal. The bundled reference library mixes
// CIF1 and CIF2 habits: repeated tags, values on the following line, standard
// uncertainties (".09050(2)"), symmetry operations quoted, unquoted, split
// over several tokens or prefixed with a row index, semicolon text fields
// spanning many lines, several data blocks and the occasional stray loop.
// Everything below is driven by quirks observed in real COD/AMCSD files.
#include "Parsers.h"

#include "Cell.h"
#include "ElementTable.h"
#include "Structure.h"
#include "Symmetry.h"
#include "Text.h"

#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace cx {
namespace {

// ---------------------------------------------------------------- simple text

std::string LowerAscii(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (unsigned char c : text) out.push_back(static_cast<char>(std::tolower(c)));
    return out;
}

bool StartsWithLower(std::string_view lower, std::string_view prefix) {
    return lower.size() >= prefix.size() && lower.substr(0, prefix.size()) == prefix;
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

bool IsMissingValue(std::string_view text) {
    const std::string t = Trim(text);
    return t.empty() || t == "." || t == "?";
}

// Canonical lookup key: lower case, '.' and ':' folded to '_' so that
// "_atom_site.U_iso_or_equiv" and "_space_group_name_H-M:alt" still match.
std::string NormKey(std::string_view text) {
    std::string out = LowerAscii(text);
    for (char& c : out) {
        if (c == '.' || c == ':') c = '_';
    }
    return out;
}

// Appends a sentence to a note field, keeping the result on one line.
void AddNote(std::string& target, std::string_view text) {
    if (text.empty()) return;
    if (!target.empty()) target.push_back(' ');
    target.append(text);
}

// Appends a warning to a "; " separated single-line list.
void AddWarning(std::string& target, std::string_view text) {
    if (text.empty()) return;
    if (!target.empty()) target += "; ";
    target.append(text);
}

// ---------------------------------------------------------------- numbers

// CIF numeric: plain, with a standard uncertainty ("1.234(5)"), a fraction
// ("1/2") or a sign-less leading dot (".09050(2)"); "." and "?" are missing.
bool ParseCifNumber(std::string_view raw, double& value) {
    const std::string s = CollapseWhitespace(raw);
    if (s.empty() || s == "." || s == "?") return false;
    if (ParseNumberWithSigma(s, value)) return std::isfinite(value);

    const size_t slash = s.find('/');
    if (slash != std::string::npos) {
        const std::string numerator = Trim(s.substr(0, slash));
        const std::string denominator = Trim(s.substr(slash + 1));
        if (denominator.find('/') == std::string::npos) {
            double n = 0.0;
            double d = 0.0;
            if (ParseNumberWithSigma(numerator, n) && ParseNumberWithSigma(denominator, d) &&
                std::fabs(d) > 0.0) {
                value = n / d;
                return std::isfinite(value);
            }
        }
    }

    const size_t open = s.find('(');
    if (open != std::string::npos && open > 1) {
        const size_t close = s.find(')', open + 1);
        if (close != std::string::npos) {
            std::string stripped = s.substr(0, open) + s.substr(close + 1);
            char* end = nullptr;
            const double v = std::strtod(stripped.c_str(), &end);
            if (end != stripped.c_str() && *end == '\0' && std::isfinite(v)) {
                value = v;
                return true;
            }
        }
    }

    if (ParseDouble(s, value)) return std::isfinite(value);

    char* end = nullptr;
    const double v = std::strtod(s.c_str(), &end);
    if (end != s.c_str() && *end == '\0' && std::isfinite(v)) {
        value = v;
        return true;
    }
    return false;
}

// ---------------------------------------------------------------- elements

// Type symbol wins when it resolves ("Si4+" -> Si); otherwise the label is
// mined ("Si1" -> Si, "C12A" -> C, "OW1" -> O).
void ResolveSiteElement(std::string_view typeText, std::string_view labelText, std::string& symbol, int& z) {
    symbol.clear();
    z = ResolveElementToken(typeText, symbol);
    if (z <= 0) z = ResolveElementToken(labelText, symbol);
    if (z <= 0) {
        symbol = "X";
        z = 0;
    }
}

// ---------------------------------------------------------------- tokenizer

struct Token {
    std::string text;
    int line = 0;
    bool quoted = false;
};

// True for the reserved CIF words that terminate a loop body or a value.
bool IsControlWord(std::string_view lower) {
    return lower == "loop_" || lower == "stop_" || lower == "global_" || StartsWithLower(lower, "data_") ||
           StartsWithLower(lower, "save_");
}

bool IsSpaceChar(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

// True when the line starting at `pos` begins a new CIF construct. Used to stop
// an unterminated quoted value from swallowing the rest of the document.
bool LineStartsControl(std::string_view text, size_t pos) {
    if (pos >= text.size()) return true;
    const char c = text[pos];
    if (c == '_' || c == ';' || c == '#') return true;
    auto starts = [&](std::string_view word) {
        if (pos + word.size() > text.size()) return false;
        for (size_t k = 0; k < word.size(); ++k) {
            const char a = static_cast<char>(std::tolower(static_cast<unsigned char>(text[pos + k])));
            if (a != word[k]) return false;
        }
        return true;
    };
    return starts("loop_") || starts("data_") || starts("save_") || starts("stop_") || starts("global_");
}

// Splits the whole document into CIF tokens. Never fails: malformed quoting or
// an unterminated text field degrades to a best-effort token so that one bad
// byte cannot hide an otherwise readable structure.
void TokenizeCif(std::string_view text, std::vector<Token>& tokens) {
    tokens.clear();
    const size_t n = text.size();
    size_t i = 0;
    if (n >= 3 && static_cast<unsigned char>(text[0]) == 0xEF && static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF) {
        i = 3;
    }
    const size_t documentStart = i;
    int line = 1;
    while (i < n) {
        const char c = text[i];
        if (c == '\r' || c == '\n') {
            ++i;
            if (c == '\r' && i < n && text[i] == '\n') ++i;
            ++line;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\v' || c == '\f') {
            ++i;
            continue;
        }
        if (c == '#') {
            while (i < n && text[i] != '\n' && text[i] != '\r') ++i;
            continue;
        }
        // Semicolon text field: the ';' must sit in column one.
        if (c == ';' && (i == documentStart || text[i - 1] == '\n' || text[i - 1] == '\r')) {
            const int startLine = line;
            ++i;
            size_t fieldStart = i;
            if (i < n && text[i] == '\r') ++i;
            if (i < n && text[i] == '\n') {
                ++i;
                ++line;
                fieldStart = i;
            }
            size_t fieldEnd = n;
            bool terminated = false;
            if (fieldStart < n && text[fieldStart] == ';') {
                fieldEnd = fieldStart;
                terminated = true;
            } else {
                size_t p = fieldStart;
                while (p + 1 < n) {
                    if (text[p] == '\n' && text[p + 1] == ';') {
                        fieldEnd = p + 1;
                        terminated = true;
                        break;
                    }
                    ++p;
                }
            }
            if (fieldEnd > n) fieldEnd = n;
            for (size_t p = fieldStart; p < fieldEnd; ++p) {
                if (text[p] == '\n') ++line;
            }
            std::string value(text.substr(fieldStart, fieldEnd - fieldStart));
            while (!value.empty() && (value.back() == '\r' || value.back() == '\n')) value.pop_back();
            i = terminated ? fieldEnd + 1 : n;
            while (i < n && text[i] != '\n' && text[i] != '\r') ++i;
            if (i < n) {
                const char eol = text[i];
                ++i;
                if (eol == '\r' && i < n && text[i] == '\n') ++i;
                ++line;
            }
            Token token;
            token.text = std::move(value);
            token.line = startLine;
            token.quoted = true;
            tokens.push_back(std::move(token));
            continue;
        }
        if (c == '\'' || c == '"') {
            const char quote = c;
            const int startLine = line;
            ++i;
            const size_t start = i;
            size_t end = n;
            while (i < n) {
                const char d = text[i];
                if (d == quote) {
                    // A quote glued to a letter is treated as an apostrophe
                    // ("O'Brien"); otherwise it closes the field.
                    bool embedded = false;
                    if (i + 1 < n) {
                        const char next = text[i + 1];
                        embedded = !IsSpaceChar(next) && next != '\n' && next != '\r';
                    }
                    if (!embedded) {
                        end = i;
                        ++i;
                        break;
                    }
                }
                if (d == '\n' || d == '\r') {
                    const size_t breakPos = i;
                    ++i;
                    if (d == '\r' && i < n && text[i] == '\n') ++i;
                    ++line;
                    // Quoted values may span lines, but a control line means
                    // the closing quote is simply missing.
                    if (LineStartsControl(text, i)) {
                        end = breakPos;
                        break;
                    }
                    continue;
                }
                ++i;
            }
            Token token;
            token.text = std::string(text.substr(start, end - start));
            token.line = startLine;
            token.quoted = true;
            tokens.push_back(std::move(token));
            continue;
        }
        const int startLine = line;
        const size_t start = i;
        while (i < n) {
            const char d = text[i];
            if (IsSpaceChar(d) || d == '#') break;
            ++i;
        }
        if (i == start) {
            ++i;
            continue;
        }
        Token token;
        token.text = std::string(text.substr(start, i - start));
        token.line = startLine;
        token.quoted = false;
        tokens.push_back(std::move(token));
    }
}

// ---------------------------------------------------------------- symmetry text

bool IsSymmetryOperationKey(std::string_view normalizedKey) {
    if (normalizedKey.find("equiv_pos_as_xyz") != std::string_view::npos) return true;
    if (normalizedKey.find("symop") != std::string_view::npos &&
        normalizedKey.find("xyz") != std::string_view::npos) {
        return true;
    }
    return normalizedKey.find("operation_xyz") != std::string_view::npos;
}

bool IsSymmetryExpressionChars(std::string_view text) {
    for (char c : text) {
        if (c == 'x' || c == 'X' || c == 'y' || c == 'Y' || c == 'z' || c == 'Z') continue;
        if (std::isdigit(static_cast<unsigned char>(c))) continue;
        if (c == '+' || c == '-' || c == '*' || c == '/' || c == '.' || c == ',' || c == '(' || c == ')') continue;
        return false;
    }
    return true;
}

bool LooksLikeSymmetryExpression(std::string_view text) {
    int commas = 0;
    bool hasVariable = false;
    for (char c : text) {
        if (c == ',') {
            ++commas;
        } else if (c == 'x' || c == 'X' || c == 'y' || c == 'Y' || c == 'z' || c == 'Z') {
            hasVariable = true;
        } else if (IsSymmetryExpressionChars(std::string_view(&c, 1))) {
            continue;
        } else {
            return false;
        }
    }
    return commas >= 2 && hasVariable;
}

// Symmetry operation codes such as "1_555" (operation 1 with lattice shift
// 5,5,5) are sometimes written in front of the triplet. A bare row index
// ("1 x,y,z") is covered by the same test.
bool IsSymmetryCodeToken(std::string_view text) {
    bool digits = false;
    bool underscore = false;
    for (char c : text) {
        if (c == '_') {
            if (underscore) return false;
            underscore = true;
            continue;
        }
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
        digits = true;
    }
    return digits;
}

// A triplet is complete once all three components are present and no trailing
// operator is left dangling ("x,-y,z" is complete, "x,-y," and "x,-y,z+" are not).
bool SymmetryExpressionComplete(std::string_view text) {
    int commas = 0;
    size_t lastComma = std::string_view::npos;
    for (size_t k = 0; k < text.size(); ++k) {
        if (text[k] == ',') {
            ++commas;
            lastComma = k;
        }
    }
    if (commas != 2 || lastComma + 1 >= text.size()) return false;
    if (Trim(text.substr(lastComma + 1)).empty()) return false;
    const char back = text.back();
    return back != '+' && back != '-' && back != '*' && back != '/' && back != ',';
}

// Reads one symmetry triplet. Handles operations that are quoted, unquoted and
// complete, split over several whitespace separated tokens on one line, or
// preceded by a row index ("1 x,y,z" inside a single-column loop).
std::string ReadSymmetryToken(const std::vector<Token>& tokens, size_t& i) {
    const Token start = tokens[i];
    if (!start.quoted && IsSymmetryCodeToken(start.text) && i + 1 < tokens.size() &&
        tokens[i + 1].line == start.line && !tokens[i + 1].quoted &&
        LooksLikeSymmetryExpression(tokens[i + 1].text)) {
        ++i;  // drop the index / code column value
        return ReadSymmetryToken(tokens, i);
    }
    std::string op = start.text;
    ++i;
    if (start.quoted) return op;
    int joined = 0;
    while (!SymmetryExpressionComplete(op) && joined < 12 && i < tokens.size() &&
           tokens[i].line == start.line && !tokens[i].quoted) {
        const std::string& part = tokens[i].text;
        if (part.empty() || !IsSymmetryExpressionChars(part)) break;
        op += part;
        ++i;
        ++joined;
    }
    return op;
}

// ---------------------------------------------------------------- CIF model

struct CifItem {
    std::string value;
    int line = 0;
};

struct CifLoop {
    std::vector<std::string> headers;
    std::vector<std::string> values;
    std::vector<int> rowLines;
    int line = 0;

    size_t Columns() const { return headers.size(); }
    size_t RowCount() const {
        if (headers.empty()) return 0;
        return values.size() / headers.size();
    }
    std::string Get(size_t row, size_t column) const {
        const size_t index = row * headers.size() + column;
        return index < values.size() ? values[index] : std::string{};
    }
};

struct CifBlock {
    std::string name;
    std::unordered_map<std::string, CifItem> items;
    std::vector<CifLoop> loops;
    std::vector<std::string> symmetryItems;
    std::vector<int> symmetryItemLines;
};

bool HasItem(const CifBlock& block, const char* key) {
    return block.items.find(NormKey(key)) != block.items.end();
}

const CifItem* FindItem(const CifBlock& block, std::initializer_list<const char*> keys) {
    for (const char* key : keys) {
        const auto it = block.items.find(NormKey(key));
        if (it != block.items.end()) return &it->second;
    }
    return nullptr;
}

bool GetNumberItem(const CifBlock& block, std::initializer_list<const char*> keys, double& out) {
    const CifItem* item = FindItem(block, keys);
    return item != nullptr && ParseCifNumber(item->value, out);
}

std::string GetTextItem(const CifBlock& block, std::initializer_list<const char*> keys) {
    const CifItem* item = FindItem(block, keys);
    if (!item) return {};
    if (IsMissingValue(item->value)) return {};
    return CollapseWhitespace(item->value);
}

bool HasAnyItem(const CifBlock& block, std::initializer_list<const char*> keys) {
    const CifItem* item = FindItem(block, keys);
    return item != nullptr && !IsMissingValue(item->value);
}

int FindColumn(const CifLoop& loop, std::initializer_list<const char*> keys) {
    for (const char* key : keys) {
        const std::string wanted = NormKey(key);
        for (size_t c = 0; c < loop.headers.size(); ++c) {
            if (NormKey(loop.headers[c]) == wanted) return static_cast<int>(c);
        }
    }
    return -1;
}

const CifLoop* FindAtomLoop(const CifBlock& block) {
    const CifLoop* best = nullptr;
    size_t bestRows = 0;
    for (const CifLoop& loop : block.loops) {
        if (loop.headers.empty()) continue;
        const bool hasFrac = FindColumn(loop, {"_atom_site_fract_x"}) >= 0 &&
                             FindColumn(loop, {"_atom_site_fract_y"}) >= 0 &&
                             FindColumn(loop, {"_atom_site_fract_z"}) >= 0;
        const bool hasCart = FindColumn(loop, {"_atom_site_cartn_x"}) >= 0 &&
                             FindColumn(loop, {"_atom_site_cartn_y"}) >= 0 &&
                             FindColumn(loop, {"_atom_site_cartn_z"}) >= 0;
        if (!hasFrac && !hasCart) continue;
        const bool hasName = FindColumn(loop, {"_atom_site_label", "_atom_site_label_atom_id",
                                              "_atom_site_type_symbol", "_atom_site_id"}) >= 0;
        if (!hasName) continue;
        const size_t rows = loop.RowCount();
        if (rows == 0) continue;
        if (!best || rows > bestRows) {
            best = &loop;
            bestRows = rows;
        }
    }
    return best;
}

// Some writers emit a single atom as plain items (_atom_site_fract_x ...).
// Turn those into a one-row loop so the main reader needs no special case.
void AppendItemAtomLoop(CifBlock& block) {
    if (FindAtomLoop(block) != nullptr) return;
    static const char* kKeys[] = {
        "_atom_site_label",       "_atom_site_type_symbol",  "_atom_site_fract_x",
        "_atom_site_fract_y",     "_atom_site_fract_z",      "_atom_site_cartn_x",
        "_atom_site_cartn_y",     "_atom_site_cartn_z",      "_atom_site_occupancy",
        "_atom_site_U_iso_or_equiv", "_atom_site_disorder_group", "_atom_site_disorder_assembly"};
    CifLoop pseudo;
    for (const char* key : kKeys) {
        const auto it = block.items.find(NormKey(key));
        if (it == block.items.end()) continue;
        pseudo.headers.push_back(key);
        pseudo.values.push_back(it->second.value);
        if (pseudo.line == 0 || it->second.line < pseudo.line) pseudo.line = it->second.line;
    }
    if (pseudo.headers.empty()) return;
    pseudo.rowLines.push_back(pseudo.line);
    block.loops.push_back(std::move(pseudo));
}

std::vector<SymOp> ReadSymmetryFromLoop(const CifLoop& loop, int column, std::string& warnings) {
    std::vector<SymOp> out;
    if (column < 0) return out;
    const size_t rows = loop.RowCount();
    int skipped = 0;
    for (size_t row = 0; row < rows; ++row) {
        const std::string text = Trim(loop.Get(row, static_cast<size_t>(column)));
        if (IsMissingValue(text)) continue;
        SymOp op;
        std::string opError;
        if (!ParseSymmetryOperation(text, op, &opError)) {
            ++skipped;
            continue;
        }
        bool duplicate = false;
        for (const SymOp& existing : out) {
            if (SameOperation(existing, op, 1e-4)) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) out.push_back(std::move(op));
    }
    if (skipped > 0) {
        AddWarning(warnings, std::to_string(skipped) + " symmetry operation(s) could not be parsed");
    }
    return out;
}

}  // namespace

namespace {

std::string NormalizeSpaceGroupText(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c == 0xE2 && i + 2 < text.size() && static_cast<unsigned char>(text[i + 1]) == 0x88 &&
            static_cast<unsigned char>(text[i + 2]) == 0x92) {
            out.push_back('-');
            i += 2;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '_' || c == '"' || c == '\'' ||
            c == '*') {
            continue;
        }
        out.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c));
    }
    return out;
}

std::string SpaceGroupToken(std::string_view symbol) {
    std::string text(symbol);
    const size_t colon = text.find_last_of(':');
    if (colon != std::string::npos) return NormalizeSpaceGroupText(text.substr(colon + 1));
    const size_t open = text.find_last_of('(');
    if (open != std::string::npos) {
        const size_t close = text.find(')', open);
        if (close != std::string::npos) {
            return NormalizeSpaceGroupText(text.substr(open + 1, close - open - 1));
        }
    }
    return {};
}

int OrbitMultiplicity(const std::vector<SymOp>& ops, const DVec3& frac) {
    std::set<std::array<int, 3>> unique;
    for (const SymOp& op : ops) {
        DVec3 p = op.Apply(frac);
        const auto key = std::array<int, 3>{
            static_cast<int>(std::lround((p.x - std::floor(p.x)) * 2000.0)) % 2000,
            static_cast<int>(std::lround((p.y - std::floor(p.y)) * 2000.0)) % 2000,
            static_cast<int>(std::lround((p.z - std::floor(p.z)) * 2000.0)) % 2000};
        unique.insert(key);
        if (unique.size() > 256) break;
    }
    return static_cast<int>(unique.size());
}

int SelectSpaceGroupSetting(int itNumber, std::string_view name, std::string_view hall,
                            const std::vector<AtomSite>& sites, const std::vector<int>& multiplicities) {
    if (itNumber < 1 || itNumber > 230) return -1;
    if (!hall.empty()) {
        const int hallSetting = SpaceGroupSettingFromHall(hall);
        if (hallSetting >= 0 && SpaceGroupSettingITNumber(hallSetting) == itNumber) return hallSetting;
    }
    std::vector<int> candidates = SpaceGroupSettingsForNumber(itNumber);
    if (candidates.empty()) return -1;
    const std::string token = SpaceGroupToken(name);
    if (!token.empty()) {
        std::vector<int> filtered;
        for (int candidate : candidates) {
            const std::string choice = NormalizeSpaceGroupText(SpaceGroupSettingChoice(candidate));
            if (choice == token) filtered.push_back(candidate);
        }
        if (filtered.empty() && (token == "h" || token == "r")) {
            for (int candidate : candidates) {
                const std::string choice = NormalizeSpaceGroupText(SpaceGroupSettingChoice(candidate));
                if ((token == "h" && choice == "hexagonal") || (token == "r" && choice == "rhombohedral")) {
                    filtered.push_back(candidate);
                }
            }
        }
        if (!filtered.empty()) candidates = std::move(filtered);
    }
    if (candidates.size() == 1) return candidates.front();
    const int defaultSetting = SpaceGroupDefaultSetting(itNumber);
    // Score settings against the supplied sites. A correct setting keeps special
    // positions special (fewer unique images); when the CIF provides site
    // multiplicities those are an even stronger discriminator.
    int best = candidates.front();
    long bestScore = -1;
    const size_t siteLimit = std::min<size_t>(sites.size(), 8);
    for (int candidate : candidates) {
        const std::vector<SymOp> ops = SpaceGroupOperationsForSetting(candidate);
        if (ops.empty()) continue;
        long score = 0;
        for (size_t i = 0; i < siteLimit; ++i) {
            const int multiplicity = OrbitMultiplicity(ops, sites[i].frac);
            if (i < multiplicities.size() && multiplicities[i] > 0) {
                score += std::labs(static_cast<long>(multiplicity - multiplicities[i])) * 1000L;
            }
            score += multiplicity;
        }
        if (candidate == defaultSetting) score -= 1;  // deterministic tie-break
        if (bestScore < 0 || score < bestScore) {
            bestScore = score;
            best = candidate;
        }
    }
    return best;
}

}  // namespace
bool ParseCifText(std::string_view text, Structure& out, ParseError& error, const ParseOptions& options) {
    error = {};
    std::string warnings;

    std::vector<Token> tokens;
    TokenizeCif(text, tokens);
    if (tokens.empty()) {
        error.message = "the CIF file is empty";
        return false;
    }

    // -------------------------------------------------------------- blocks
    std::vector<CifBlock> blocks;
    CifBlock* current = nullptr;
    bool inSaveFrame = false;
    size_t i = 0;
    int malformedLoops = 0;
    while (i < tokens.size()) {
        const Token& token = tokens[i];
        if (!token.quoted) {
            const std::string lower = LowerAscii(token.text);
            if (StartsWithLower(lower, "data_")) {
                CifBlock block;
                block.name = token.text.substr(5);
                blocks.push_back(std::move(block));
                current = &blocks.back();
                inSaveFrame = false;
                ++i;
                continue;
            }
            if (StartsWithLower(lower, "save_")) {
                inSaveFrame = lower.size() > 5;  // "save_<name>" opens, bare "save_" closes
                ++i;
                continue;
            }
            if (lower == "stop_" || lower == "global_") {
                ++i;
                continue;
            }
        }
        if (inSaveFrame) {  // save frames carry no structure in practice
            ++i;
            continue;
        }
        if (!current) {
            blocks.push_back(CifBlock{});
            current = &blocks.back();
            current->name = "CIF";
        }

        if (!token.quoted && LowerAscii(token.text) == "loop_") {
            CifLoop loop;
            loop.line = token.line;
            ++i;
            while (i < tokens.size() && !tokens[i].quoted && tokens[i].text.size() > 1 &&
                   tokens[i].text.front() == '_') {
                loop.headers.push_back(tokens[i].text);
                ++i;
            }
            if (loop.headers.empty()) continue;
            const size_t columns = loop.headers.size();
            std::vector<bool> symmetryColumn(columns, false);
            for (size_t c = 0; c < columns; ++c) {
                symmetryColumn[c] = IsSymmetryOperationKey(NormKey(loop.headers[c]));
            }
            while (i < tokens.size()) {
                const Token& value = tokens[i];
                if (!value.quoted) {
                    const std::string valueLower = LowerAscii(value.text);
                    if (IsControlWord(valueLower)) break;
                    if (!value.text.empty() && value.text.front() == '_') break;
                }
                const size_t column = loop.values.size() % columns;
                if (column == 0) loop.rowLines.push_back(value.line);
                if (symmetryColumn[column] && !value.quoted) {
                    loop.values.push_back(ReadSymmetryToken(tokens, i));
                } else {
                    loop.values.push_back(value.text);
                    ++i;
                }
            }
            if (!loop.values.empty() && loop.values.size() % columns != 0) {
                loop.values.resize(loop.values.size() - loop.values.size() % columns);
                ++malformedLoops;
            }
            current->loops.push_back(std::move(loop));
            continue;
        }

        if (!token.quoted && token.text.size() > 1 && token.text.front() == '_') {
            const std::string key = NormKey(token.text);
            ++i;
            std::string value;
            int valueLine = token.line;
            if (i < tokens.size()) {
                const Token& next = tokens[i];
                bool control = false;
                if (!next.quoted) {
                    const std::string nextLower = LowerAscii(next.text);
                    control = IsControlWord(nextLower) || (!next.text.empty() && next.text.front() == '_');
                }
                if (!control) {
                    value = next.text;
                    valueLine = next.line;
                    ++i;
                }
            }
            if (IsSymmetryOperationKey(key)) {
                current->symmetryItems.push_back(std::move(value));
                current->symmetryItemLines.push_back(valueLine);
            } else if (current->items.find(key) == current->items.end()) {
                CifItem item;
                item.value = std::move(value);
                item.line = valueLine;
                current->items.emplace(key, std::move(item));
            }
            continue;
        }
        ++i;
    }

    if (malformedLoops > 0) {
        AddWarning(warnings, std::to_string(malformedLoops) + " loop(s) had an incomplete final row");
    }
    if (blocks.empty()) {
        error.message = "the CIF file contains no data block";
        return false;
    }
    for (CifBlock& block : blocks) AppendItemAtomLoop(block);

    // -------------------------------------------------------------- best block
    const CifLoop* atomLoop = nullptr;
    const CifBlock* block = nullptr;
    int blocksWithAtoms = 0;
    long bestScore = -1;
    for (const CifBlock& candidate : blocks) {
        const CifLoop* loop = FindAtomLoop(candidate);
        if (!loop) continue;
        ++blocksWithAtoms;
        double ca = 0.0;
        double cb = 0.0;
        double cc = 0.0;
        const bool hasCell = GetNumberItem(candidate, {"_cell_length_a"}, ca) &&
                             GetNumberItem(candidate, {"_cell_length_b"}, cb) &&
                             GetNumberItem(candidate, {"_cell_length_c"}, cc) && ca > 0.0 && cb > 0.0 &&
                             cc > 0.0;
        const long score = (hasCell ? 1000000L : 0L) +
                           static_cast<long>(std::min<size_t>(loop->RowCount(), 10000)) * 10L +
                           (candidate.items.empty() ? 0L : 1L);
        if (score > bestScore) {
            bestScore = score;
            atomLoop = loop;
            block = &candidate;
        }
    }
    if (!block || !atomLoop) {
        error.message = "the CIF file contains no _atom_site loop with coordinates";
        return false;
    }

    const int labelCol = FindColumn(*atomLoop, {"_atom_site_label", "_atom_site_label_atom_id", "_atom_site_id"});
    const int typeCol = FindColumn(*atomLoop, {"_atom_site_type_symbol"});
    const int fxCol = FindColumn(*atomLoop, {"_atom_site_fract_x"});
    const int fyCol = FindColumn(*atomLoop, {"_atom_site_fract_y"});
    const int fzCol = FindColumn(*atomLoop, {"_atom_site_fract_z"});
    const int cxCol = FindColumn(*atomLoop, {"_atom_site_cartn_x"});
    const int cyCol = FindColumn(*atomLoop, {"_atom_site_cartn_y"});
    const int czCol = FindColumn(*atomLoop, {"_atom_site_cartn_z"});
    const int occCol = FindColumn(*atomLoop, {"_atom_site_occupancy"});
    const int uisoCol = FindColumn(*atomLoop, {"_atom_site_u_iso_or_equiv"});
    const int bisoCol = FindColumn(*atomLoop, {"_atom_site_b_iso_or_equiv"});
    const int groupCol = FindColumn(*atomLoop, {"_atom_site_disorder_group"});
    const int assemblyCol = FindColumn(*atomLoop, {"_atom_site_disorder_assembly"});
    const int modelCol = FindColumn(*atomLoop, {"_atom_site_pdbx_pdb_model_num"});
    const int multCol = FindColumn(*atomLoop, {"_atom_site_symmetry_multiplicity"});
    const bool useFrac = fxCol >= 0 && fyCol >= 0 && fzCol >= 0;
    const bool useCart = cxCol >= 0 && cyCol >= 0 && czCol >= 0;
    if (!useFrac && !useCart) {
        error.message = "the _atom_site loop has no complete fractional or Cartesian coordinate columns";
        error.line = atomLoop->line;
        return false;
    }

    // -------------------------------------------------------------- header
    out = Structure{};
    out.format = SourceFormat::Cif;
    out.blockName = block->name;
    if (blocksWithAtoms > 1) {
        AddNote(out.note, "the file contains " + std::to_string(blocksWithAtoms) +
                              " data blocks with atom sites; loaded \"" + block->name + "\".");
    }
    out.title = GetTextItem(*block, {"_chemical_name_common", "_chemical_name_mineral",
                                     "_chemical_name_systematic", "_publ_section_title",
                                     "_chemical_formula_sum"});
    if (out.title.empty()) out.title = block->name.empty() ? "CIF structure" : block->name;
    out.formula = GetTextItem(*block, {"_chemical_formula_sum", "_chemical_formula_structural",
                                       "_chemical_formula_moiety"});
    out.hallName = GetTextItem(*block, {"_symmetry_space_group_name_hall", "_space_group_name_hall"});
    out.spaceGroupName = GetTextItem(*block, {"_symmetry_space_group_name_h-m", "_space_group_name_h-m_alt",
                                              "_space_group_name_h-m", "_space_group_name_h-m_ref"});

    int itNumber = 0;
    if (const CifItem* item = FindItem(*block, {"_symmetry_int_tables_number", "_space_group_it_number"})) {
        const std::string value = CollapseWhitespace(item->value);
        int parsed = 0;
        if (!ParseInt(value, parsed)) {
            double asNumber = 0.0;
            parsed = ParseCifNumber(value, asNumber) ? static_cast<int>(std::lround(asNumber)) : 0;
        }
        if (parsed >= 1 && parsed <= 230) itNumber = parsed;
    }
    out.spaceGroupNumber = itNumber;
    if (out.spaceGroupName.empty() && itNumber > 0) out.spaceGroupName = "#" + std::to_string(itNumber);

    // -------------------------------------------------------------- unit cell
    double a = 0.0, b = 0.0, c = 0.0;
    double alpha = 90.0, beta = 90.0, gamma = 90.0;
    const bool hasA = GetNumberItem(*block, {"_cell_length_a"}, a);
    const bool hasB = GetNumberItem(*block, {"_cell_length_b"}, b);
    const bool hasC = GetNumberItem(*block, {"_cell_length_c"}, c);
    double angle = 0.0;
    if (GetNumberItem(*block, {"_cell_angle_alpha"}, angle) && angle > 0.0 && angle < 180.0) alpha = angle;
    if (GetNumberItem(*block, {"_cell_angle_beta"}, angle) && angle > 0.0 && angle < 180.0) beta = angle;
    if (GetNumberItem(*block, {"_cell_angle_gamma"}, angle) && angle > 0.0 && angle < 180.0) gamma = angle;
    const bool anyCellTag = HasAnyItem(*block, {"_cell_length_a"}) || HasAnyItem(*block, {"_cell_length_b"}) ||
                            HasAnyItem(*block, {"_cell_length_c"}) ||
                            HasAnyItem(*block, {"_cell_angle_alpha"}) ||
                            HasAnyItem(*block, {"_cell_angle_beta"}) ||
                            HasAnyItem(*block, {"_cell_angle_gamma"});

    bool realCell = false;
    bool cellReady = false;
    if (hasA && hasB && hasC && a > 0.0 && b > 0.0 && c > 0.0) {
        std::string cellError;
        if (out.cell.SetFromParameters(a, b, c, alpha, beta, gamma, &cellError)) {
            realCell = true;
            cellReady = true;
        } else {
            AddWarning(warnings, "invalid unit cell parameters (" + cellError + ")");
        }
    }
    if (!realCell && anyCellTag) {
        if (!(hasA && hasB && hasC)) {
            AddWarning(warnings, "the unit cell parameters are incomplete");
        }
    }
    if (!cellReady && useFrac) {
        // Fractional coordinates are meaningless without a lattice; use a 1 Å
        // reference box so the sites still land somewhere sensible on screen.
        out.cell.SetOrthogonal(1.0, 1.0, 1.0);
        cellReady = true;
        AddNote(out.note, "no complete unit cell was found; fractional coordinates are shown in a 1 Å box.");
    }
    out.periodic = realCell;

    // -------------------------------------------------------------- symmetry (explicit)
    std::vector<SymOp> explicitOps;
    for (const CifLoop& loop : block->loops) {
        for (size_t columnIndex = 0; columnIndex < loop.headers.size(); ++columnIndex) {
            if (!IsSymmetryOperationKey(NormKey(loop.headers[columnIndex]))) continue;
            std::vector<SymOp> found = ReadSymmetryFromLoop(loop, static_cast<int>(columnIndex), warnings);
            for (SymOp& op : found) {
                bool duplicate = false;
                for (const SymOp& existing : explicitOps) {
                    if (SameOperation(existing, op, 1e-4)) {
                        duplicate = true;
                        break;
                    }
                }
                if (!duplicate) explicitOps.push_back(std::move(op));
            }
        }
    }
    if (explicitOps.empty() && !block->symmetryItems.empty()) {
        int skipped = 0;
        for (const std::string& value : block->symmetryItems) {
            if (IsMissingValue(value)) continue;
            SymOp op;
            std::string opError;
            if (!ParseSymmetryOperation(value, op, &opError)) {
                ++skipped;
                continue;
            }
            bool duplicate = false;
            for (const SymOp& existing : explicitOps) {
                if (SameOperation(existing, op, 1e-4)) {
                    duplicate = true;
                    break;
                }
            }
            if (!duplicate) explicitOps.push_back(std::move(op));
        }
        if (skipped > 0) {
            AddWarning(warnings, std::to_string(skipped) + " symmetry operation(s) could not be parsed");
        }
    }
    // -------------------------------------------------------------- atoms
    const size_t rows = atomLoop->RowCount();
    std::string model;
    if (modelCol >= 0) model = Trim(atomLoop->Get(0, static_cast<size_t>(modelCol)));
    bool skippedRows = false;
    int skippedRowCount = 0;
    out.sites.reserve(rows);
    std::vector<int> siteMultiplicities;
    siteMultiplicities.reserve(rows);

    for (size_t row = 0; row < rows; ++row) {
        if (out.sites.size() >= options.maxSites) {
            out.truncated = true;
            AddWarning(warnings, "the atom count exceeds the configured limit of " +
                                     std::to_string(static_cast<unsigned long long>(options.maxSites)));
            break;
        }
        if (modelCol >= 0 && !model.empty()) {
            const std::string rowModel = Trim(atomLoop->Get(row, static_cast<size_t>(modelCol)));
            if (!rowModel.empty() && rowModel != model) continue;  // multi-model file: first model only
        }
        AtomSite site;
        if (labelCol >= 0) site.label = CollapseWhitespace(atomLoop->Get(row, static_cast<size_t>(labelCol)));
        const std::string typeText =
            typeCol >= 0 ? CollapseWhitespace(atomLoop->Get(row, static_cast<size_t>(typeCol))) : std::string();
        ResolveSiteElement(typeText, site.label, site.element, site.z);
        if (site.label.empty() || site.label == "." || site.label == "?") {
            site.label = site.element + std::to_string(row + 1);
        }

        bool haveCoordinates = false;
        if (useFrac) {
            DVec3 frac;
            if (ParseCifNumber(atomLoop->Get(row, static_cast<size_t>(fxCol)), frac.x) &&
                ParseCifNumber(atomLoop->Get(row, static_cast<size_t>(fyCol)), frac.y) &&
                ParseCifNumber(atomLoop->Get(row, static_cast<size_t>(fzCol)), frac.z)) {
                site.frac = frac;
                site.cart = cellReady ? out.cell.ToCart(frac) : frac;
                haveCoordinates = true;
            }
        }
        if (!haveCoordinates && useCart) {
            DVec3 cart;
            if (ParseCifNumber(atomLoop->Get(row, static_cast<size_t>(cxCol)), cart.x) &&
                ParseCifNumber(atomLoop->Get(row, static_cast<size_t>(cyCol)), cart.y) &&
                ParseCifNumber(atomLoop->Get(row, static_cast<size_t>(czCol)), cart.z)) {
                site.cart = cart;
                site.hasCartesian = true;
                if (realCell) site.frac = out.cell.ToFrac(cart);
                haveCoordinates = true;
            }
        }
        if (!haveCoordinates) {
            ++skippedRowCount;
            skippedRows = true;
            continue;
        }
        if (occCol >= 0) {
            double occupancy = 1.0;
            if (ParseCifNumber(atomLoop->Get(row, static_cast<size_t>(occCol)), occupancy)) {
                site.occupancy = occupancy;
            }
        }
        if (uisoCol >= 0) {
            double uiso = 0.0;
            if (ParseCifNumber(atomLoop->Get(row, static_cast<size_t>(uisoCol)), uiso)) {
                site.uiso = uiso;
                site.hasUiso = true;
            }
        } else if (bisoCol >= 0) {
            double biso = 0.0;
            if (ParseCifNumber(atomLoop->Get(row, static_cast<size_t>(bisoCol)), biso)) {
                site.uiso = biso / (8.0 * kPi * kPi);
                site.hasUiso = true;
            }
        }
        if (groupCol >= 0) {
            std::string g = Trim(atomLoop->Get(row, static_cast<size_t>(groupCol)));
            if (!IsMissingValue(g) && g != "0") site.disorderGroup = std::move(g);
        }
        if (assemblyCol >= 0) {
            std::string a = Trim(atomLoop->Get(row, static_cast<size_t>(assemblyCol)));
            if (!IsMissingValue(a)) site.disorderAssembly = std::move(a);
        }
        if (!options.keepHydrogen && site.z == 1) continue;
        if (multCol >= 0) {
            int multiplicity = 0;
            const std::string text = Trim(atomLoop->Get(row, static_cast<size_t>(multCol)));
            siteMultiplicities.push_back(ParseInt(text, multiplicity) ? multiplicity : 0);
        } else {
            siteMultiplicities.push_back(0);
        }
        out.sites.push_back(std::move(site));
    }

    if (skippedRows) {
        AddWarning(warnings, std::to_string(skippedRowCount) +
                                 " atom site(s) were skipped because they have no usable coordinates");
    }
    if (out.sites.empty()) {
        error.message = "the CIF atom table contains no usable atom site";
        error.line = atomLoop->line;
        return false;
    }

    // Same-position partial occupancies (solid solutions such as spinel's
    // Mg/Al disorder) are consolidated to the dominant species. Keeping both
    // copies doubles every bond and makes coordination numbers meaningless.
    if (options.mergeCoincidentDisorder && (useFrac || realCell)) {
        std::map<std::array<long long, 3>, std::vector<size_t>> positions;
        for (size_t i = 0; i < out.sites.size(); ++i) {
            if (!out.sites[i].disorderGroup.empty()) continue;
            const DVec3 f = out.sites[i].frac;
            const std::array<long long, 3> key{
                static_cast<long long>(std::llround((f.x - std::floor(f.x)) * 2000.0)) % 2000,
                static_cast<long long>(std::llround((f.y - std::floor(f.y)) * 2000.0)) % 2000,
                static_cast<long long>(std::llround((f.z - std::floor(f.z)) * 2000.0)) % 2000};
            positions[key].push_back(i);
        }
        std::vector<bool> removed(out.sites.size(), false);
        int merged = 0;
        for (const auto& [key, indices] : positions) {
            if (indices.size() < 2) continue;
            bool partial = false;
            for (size_t index : indices) {
                if (out.sites[index].occupancy < 0.995) partial = true;
            }
            if (!partial) continue;
            size_t best = indices.front();
            for (size_t index : indices) {
                if (out.sites[index].occupancy > out.sites[best].occupancy) best = index;
            }
            for (size_t index : indices) {
                if (index != best && !removed[index]) {
                    removed[index] = true;
                    ++merged;
                }
            }
            (void)key;
        }
        if (merged > 0) {
            std::vector<AtomSite> kept;
            std::vector<int> keptMult;
            kept.reserve(out.sites.size() - static_cast<size_t>(merged));
            keptMult.reserve(siteMultiplicities.size());
            for (size_t i = 0; i < out.sites.size(); ++i) {
                if (!removed[i]) {
                    kept.push_back(std::move(out.sites[i]));
                    if (i < siteMultiplicities.size()) keptMult.push_back(siteMultiplicities[i]);
                }
            }
            out.sites = std::move(kept);
            siteMultiplicities = std::move(keptMult);
            AddNote(out.note, "coincident partial-occupancy sites were merged (" + std::to_string(merged) +
                                  " alternative site(s) hidden; dominant species shown).");
        }
    }
    // Optional disorder collapse: keep only the dominant group of each assembly.
    if (!options.keepDisorderedCopies) {
        std::unordered_map<std::string, std::unordered_map<std::string, double>> totals;
        for (const AtomSite& site : out.sites) {
            if (site.disorderGroup.empty()) continue;
            const std::string assembly = site.disorderAssembly.empty() ? std::string() : site.disorderAssembly;
            totals[assembly][site.disorderGroup] += site.occupancy;
        }
        if (!totals.empty()) {
            std::unordered_map<std::string, std::string> best;
            for (const auto& [assembly, groups] : totals) {
                std::string bestGroup;
                double bestTotal = -1.0;
                for (const auto& [group, total] : groups) {
                    if (total > bestTotal) {
                        bestTotal = total;
                        bestGroup = group;
                    }
                }
                best[assembly] = bestGroup;
            }
            std::vector<AtomSite> kept;
            std::vector<int> keptMult;
            kept.reserve(out.sites.size());
            keptMult.reserve(siteMultiplicities.size());
            for (size_t i = 0; i < out.sites.size(); ++i) {
                AtomSite& site = out.sites[i];
                if (site.disorderGroup.empty()) {
                    kept.push_back(std::move(site));
                    if (i < siteMultiplicities.size()) keptMult.push_back(siteMultiplicities[i]);
                    continue;
                }
                const std::string assembly = site.disorderAssembly.empty() ? std::string() : site.disorderAssembly;
                const auto it = best.find(assembly);
                if (it != best.end() && it->second == site.disorderGroup) {
                    kept.push_back(std::move(site));
                    if (i < siteMultiplicities.size()) keptMult.push_back(siteMultiplicities[i]);
                }
            }
            if (kept.size() != out.sites.size()) {
                AddNote(out.note, "alternative disorder positions were removed (" +
                                      std::to_string(out.sites.size() - kept.size()) + " site(s)).");
                out.sites = std::move(kept);
                siteMultiplicities = std::move(keptMult);
            }
        }
    }

    // -------------------------------------------------------------- expansion
    // -------------------------------------------------------------- symmetry (resolved)
    // Explicit operations always win. Otherwise resolve the space-group symbol or
    // number through the full setting database, choosing the setting that best
    // matches the supplied sites/multiplicities.
    int effectiveNumber = itNumber;
    if (effectiveNumber == 0 && !out.spaceGroupName.empty()) {
        effectiveNumber = SpaceGroupNumberFromSymbol(out.spaceGroupName);
    }
    if (effectiveNumber == 0 && !out.hallName.empty()) {
        const int hallSetting = SpaceGroupSettingFromHall(out.hallName);
        if (hallSetting >= 0) effectiveNumber = SpaceGroupSettingITNumber(hallSetting);
    }
    if (effectiveNumber > 0) out.spaceGroupNumber = effectiveNumber;
    std::vector<SymOp> ops = std::move(explicitOps);
    const bool identityOnly = ops.size() == 1 && ops.front().IsIdentity();
    if ((ops.empty() || (identityOnly && effectiveNumber > 1)) && effectiveNumber > 0) {
        const int setting = SelectSpaceGroupSetting(effectiveNumber, out.spaceGroupName, out.hallName,
                                                    out.sites, siteMultiplicities);
        std::vector<SymOp> generated =
            setting >= 0 ? SpaceGroupOperationsForSetting(setting)
                         : BuiltinSpaceGroupOperations(effectiveNumber);
        if (!generated.empty()) {
            if (identityOnly && generated.size() > 1) {
                AddWarning(warnings, "the CIF lists only the identity operation; symmetry generated from the "
                                     "space group");
            }
            if (setting >= 0) {
                AddNote(out.note, "symmetry generated for " + SpaceGroupSettingLabel(setting));
                if (out.spaceGroupName.empty()) out.spaceGroupName = SpaceGroupSettingShortName(setting);
            }
            ops = std::move(generated);
        }
    } else if (ops.empty() && effectiveNumber == 0 && realCell) {
        AddNote(out.note, "the CIF file lists no symmetry operations; using supplied sites.");
    }
    out.symmetryOps = std::move(ops);
    out.symmetryOpCount = static_cast<int>(out.symmetryOps.size());
    const size_t opCount = std::max<size_t>(out.symmetryOps.size(), 1);
    const bool tooLarge = out.sites.size() > (4u * 1000u * 1000u) / opCount;
    if (options.expandSymmetry && !tooLarge && (cellReady || out.symmetryOps.size() > 1)) {
        ExpandStructureSymmetry(out, options.mergeTolerance);
    } else {
        if (options.expandSymmetry && tooLarge) {
            AddNote(out.note, "symmetry expansion was skipped because the structure is too large.");
        }
        out.atoms.clear();
        out.atoms.reserve(out.sites.size());
        for (size_t k = 0; k < out.sites.size(); ++k) {
            const AtomSite& site = out.sites[k];
            if (!(site.occupancy > 0.0)) continue;
            Atom atom;
            atom.frac = site.frac;
            atom.cart = cellReady ? out.cell.ToCart(site.frac) : site.cart;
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
    if (!realCell) {
        AddNote(out.note, "the structure is displayed without a periodic cell.");
    }
    out.warnings = warnings;
    return true;
}

}  // namespace cx
