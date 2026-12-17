// crystal++ — crystallographic symmetry operations.
//
// The parser is a small recursive-descent evaluator over a linear expression
// (integer rotation coefficients plus a translation). It accepts all the
// spellings found in real CIF files: "x,y,z", "-x+1/2,y,-z", "1/2+x,1/2-y",
// "x-y,x,1/3+z", "+z,-x,-y", unicode minus signs, optional whitespace and
// fractions or decimals for the translation.
//
// Built-in space groups are generated at call time by closing a small generator
// list. That keeps the table readable and lets the closure itself prove the
// multiplicity; a group outside the table returns an empty list so the caller
// falls back to the operations written in the file (or to the identity).
#include "Symmetry.h"
#include "SpaceGroupData.h"
#include "Text.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cx {
namespace {

constexpr double kTranslationEpsilon = 1e-6;

bool IsIdentityRotation(const int r[3][3]) {
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            const int expected = (i == j) ? 1 : 0;
            if (r[i][j] != expected) return false;
        }
    }
    return true;
}

void MultiplyMatrix(const int a[3][3], const int b[3][3], long long out[3][3]) {
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            long long sum = 0;
            for (int k = 0; k < 3; ++k) sum += static_cast<long long>(a[i][k]) * b[k][j];
            out[i][j] = sum;
        }
    }
}

long long DeterminantOf(const int m[3][3]) {
    return static_cast<long long>(m[0][0]) * (static_cast<long long>(m[1][1]) * m[2][2] -
                                              static_cast<long long>(m[2][1]) * m[1][2]) -
           static_cast<long long>(m[1][0]) * (static_cast<long long>(m[0][1]) * m[2][2] -
                                              static_cast<long long>(m[2][1]) * m[0][2]) +
           static_cast<long long>(m[2][0]) * (static_cast<long long>(m[0][1]) * m[1][2] -
                                              static_cast<long long>(m[1][1]) * m[0][2]);
}

double Wrap01(double value) {
    if (!std::isfinite(value)) return 0.0;
    double wrapped = value - std::floor(value);
    if (!(wrapped >= 0.0)) wrapped = 0.0;
    if (wrapped >= 1.0) wrapped -= 1.0;
    return wrapped;
}

// Wraps a translation into [0, 1) and snaps it onto the nearest small fraction
// so that 0.3333333 and 1/3 deduplicate to the same operation.
double NormalizeTranslation(double value) {
    double wrapped = Wrap01(value);
    for (int denominator = 1; denominator <= 24; ++denominator) {
        const double scaled = wrapped * static_cast<double>(denominator);
        const double rounded = std::floor(scaled + 0.5);
        if (std::fabs(scaled - rounded) < 1e-9) {
            wrapped = rounded / static_cast<double>(denominator);
            break;
        }
    }
    wrapped = Wrap01(wrapped);
    if (wrapped < 1e-12 || wrapped >= 1.0 - 1e-12) return 0.0;
    return wrapped;
}

std::string FormatFraction(double value) {
    for (int denominator = 2; denominator <= 24; ++denominator) {
        const double scaled = value * static_cast<double>(denominator);
        const double rounded = std::floor(scaled + 0.5);
        if (std::fabs(scaled - rounded) > 1e-9) continue;
        const long long numerator = static_cast<long long>(rounded);
        const long long den = denominator;
        if (numerator <= 0 || numerator >= den) continue;
        const long long divisor = std::gcd(numerator, den);
        return std::to_string(numerator / divisor) + "/" + std::to_string(den / divisor);
    }
    return FormatNumber(value, 4);
}

// ------------------------------------------------------------------ expression parser
struct Linear {
    double c[3] = {0.0, 0.0, 0.0};
    double k = 0.0;
};

bool IsConstant(const Linear& value) {
    return std::fabs(value.c[0]) + std::fabs(value.c[1]) + std::fabs(value.c[2]) < 1e-12;
}

Linear LinearAdd(const Linear& a, const Linear& b) {
    Linear out;
    for (int i = 0; i < 3; ++i) out.c[i] = a.c[i] + b.c[i];
    out.k = a.k + b.k;
    return out;
}

Linear LinearSub(const Linear& a, const Linear& b) {
    Linear out;
    for (int i = 0; i < 3; ++i) out.c[i] = a.c[i] - b.c[i];
    out.k = a.k - b.k;
    return out;
}

Linear LinearScale(const Linear& a, double factor) {
    Linear out;
    for (int i = 0; i < 3; ++i) out.c[i] = a.c[i] * factor;
    out.k = a.k * factor;
    return out;
}

class ExprParser {
public:
    ExprParser(std::string_view source, std::string* error) : source_(source), error_(error) {}

    bool Parse(Linear& out) {
        Skip();
        out = ParseExpression();
        Skip();
        if (failed_) return false;
        if (position_ != source_.size()) {
            Fail("unexpected character in symmetry operation");
            return false;
        }
        return true;
    }

private:
    std::string_view source_;
    size_t position_ = 0;
    std::string* error_ = nullptr;
    bool failed_ = false;
    int depth_ = 0;
    static constexpr int kMaxDepth = 64;

    void Fail(const char* message) {
        if (!failed_ && error_) *error_ = message;
        failed_ = true;
    }

    void Skip() {
        while (position_ < source_.size() &&
               std::isspace(static_cast<unsigned char>(source_[position_]))) {
            ++position_;
        }
    }

    bool AtEnd() const { return position_ >= source_.size(); }

    char Peek() const { return AtEnd() ? '\0' : source_[position_]; }

    Linear ParseExpression() {
        Linear value = ParseTerm();
        for (;;) {
            Skip();
            if (AtEnd() || failed_) break;
            const char c = Peek();
            if (c == '+') {
                ++position_;
                value = LinearAdd(value, ParseTerm());
            } else if (c == '-') {
                ++position_;
                value = LinearSub(value, ParseTerm());
            } else {
                break;
            }
        }
        return value;
    }

    Linear ParseTerm() {
        Linear value = ParseFactor();
        for (;;) {
            Skip();
            if (AtEnd() || failed_) break;
            const char c = Peek();
            if (c == '*') {
                ++position_;
                value = Multiply(value, ParseFactor());
            } else if (c == '/') {
                ++position_;
                const Linear divisor = ParseFactor();
                if (failed_) return {};
                if (!IsConstant(divisor) || std::fabs(divisor.k) < 1e-12) {
                    Fail("division by non-constant in symmetry operation");
                    return {};
                }
                value = LinearScale(value, 1.0 / divisor.k);
            } else if (IsImplicitFactorStart(c)) {
                value = Multiply(value, ParseFactor());
            } else {
                break;
            }
        }
        return value;
    }

    static bool IsImplicitFactorStart(char c) {
        return c == 'x' || c == 'y' || c == 'z' || c == 'X' || c == 'Y' || c == 'Z' || c == '(' ||
               (c >= '0' && c <= '9') || c == '.';
    }

    Linear Multiply(const Linear& a, const Linear& b) {
        if (failed_) return {};
        const bool aConstant = IsConstant(a);
        const bool bConstant = IsConstant(b);
        if (aConstant && bConstant) {
            Linear out;
            out.k = a.k * b.k;
            return out;
        }
        if (aConstant) return LinearScale(b, a.k);
        if (bConstant) return LinearScale(a, b.k);
        Fail("non-linear product in symmetry operation");
        return {};
    }

    Linear ParseFactor() {
        if (++depth_ > kMaxDepth) {
            Fail("symmetry operation expression nested too deeply");
            --depth_;
            return {};
        }
        struct DepthGuard {
            int& depth;
            ~DepthGuard() { --depth; }
        } guard{depth_};
        Skip();
        if (AtEnd()) {
            Fail("incomplete symmetry operation expression");
            return {};
        }
        const char c = Peek();
        if (c == '+') {
            ++position_;
            return ParseFactor();
        }
        if (c == '-') {
            ++position_;
            return LinearScale(ParseFactor(), -1.0);
        }
        if (c == '(') {
            ++position_;
            Linear inner = ParseExpression();
            Skip();
            if (AtEnd() || Peek() != ')') {
                Fail("unbalanced parentheses in symmetry operation");
                return {};
            }
            ++position_;
            return inner;
        }
        const char lower = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (lower == 'x' || lower == 'y' || lower == 'z') {
            ++position_;
            Linear out;
            out.c[lower == 'x' ? 0 : (lower == 'y' ? 1 : 2)] = 1.0;
            return out;
        }
        if ((c >= '0' && c <= '9') || c == '.') {
            const size_t start = position_;
            bool dotSeen = false;
            while (!AtEnd()) {
                const char d = Peek();
                if (d >= '0' && d <= '9') {
                    ++position_;
                } else if (d == '.' && !dotSeen) {
                    dotSeen = true;
                    ++position_;
                } else {
                    break;
                }
            }
            const std::string literal(source_.substr(start, position_ - start));
            double value = 0.0;
            if (!ParseDouble(literal, value)) {
                Fail("invalid number in symmetry operation");
                return {};
            }
            Linear out;
            out.k = value;
            return out;
        }
        Fail("unexpected character in symmetry operation");
        return {};
    }
};

}  // namespace

namespace {

std::string NormalizeHallText(std::string_view text) {
    std::string trimmed = Trim(text);
    if (trimmed.size() >= 2 &&
        ((trimmed.front() == '\'' && trimmed.back() == '\'') ||
         (trimmed.front() == '"' && trimmed.back() == '"'))) {
        trimmed = Trim(trimmed.substr(1, trimmed.size() - 2));
    }
    std::string out;
    out.reserve(trimmed.size());
    bool pendingSpace = false;
    for (size_t i = 0; i < trimmed.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(trimmed[i]);
        if (c == 0xE2 && i + 2 < trimmed.size() && static_cast<unsigned char>(trimmed[i + 1]) == 0x88 &&
            static_cast<unsigned char>(trimmed[i + 2]) == 0x92) {
            if (pendingSpace && !out.empty()) out.push_back(' ');
            pendingSpace = false;
            out.push_back('-');
            i += 2;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            pendingSpace = true;
            continue;
        }
        if (pendingSpace && !out.empty()) out.push_back(' ');
        pendingSpace = false;
        out.push_back(static_cast<char>(c));
    }
    return out;
}

std::string NormalizeSymbolText(std::string_view text) {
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

std::string SettingTokenFromSymbol(std::string_view symbol) {
    std::string text(symbol);
    const size_t colon = text.find_last_of(':');
    if (colon != std::string::npos) return NormalizeSymbolText(text.substr(colon + 1));
    const size_t open = text.find_last_of('(');
    if (open != std::string::npos) {
        const size_t close = text.find(')', open);
        if (close != std::string::npos) return NormalizeSymbolText(text.substr(open + 1, close - open - 1));
    }
    return {};
}

std::string SymbolWithoutSetting(std::string_view symbol) {
    std::string text(symbol);
    const size_t colon = text.find_last_of(':');
    if (colon != std::string::npos) text.resize(colon);
    const size_t open = text.find_last_of('(');
    if (open != std::string::npos) text.resize(open);
    return NormalizeSymbolText(text);
}

bool ChoiceMatches(const std::string& choice, const std::string& token) {
    if (token.empty()) return true;
    const std::string normalizedChoice = NormalizeSymbolText(choice);
    if (normalizedChoice == token) return true;
    if (token == "h" && normalizedChoice == "hexagonal") return true;
    if (token == "r" && normalizedChoice == "rhombohedral") return true;
    return false;
}

}  // namespace
// ------------------------------------------------------------------ SymOp
DVec3 SymOp::Apply(const DVec3& frac) const {
    return DVec3(r[0][0] * frac.x + r[0][1] * frac.y + r[0][2] * frac.z + t[0],
                 r[1][0] * frac.x + r[1][1] * frac.y + r[1][2] * frac.z + t[1],
                 r[2][0] * frac.x + r[2][1] * frac.y + r[2][2] * frac.z + t[2]);
}

bool SymOp::IsIdentity() const {
    if (!IsIdentityRotation(r)) return false;
    for (int i = 0; i < 3; ++i) {
        if (!std::isfinite(t[i])) return false;
        const double value = t[i] - std::floor(t[i]);
        const double distance = std::fabs(value - std::floor(value + 0.5));
        if (!std::isfinite(distance) || distance > kTranslationEpsilon) return false;
    }
    return true;
}

bool SymOp::IsCentering() const {
    if (!IsIdentityRotation(r)) return false;
    return !IsIdentity();
}

int SymOp::Order() const {
    long long current[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (int power = 1; power <= 6; ++power) {
        long long next[3][3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
        for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 3; ++j) {
                long long sum = 0;
                for (int k = 0; k < 3; ++k) sum += current[i][k] * r[k][j];
                next[i][j] = sum;
            }
        }
        bool identity = true;
        for (int i = 0; i < 3 && identity; ++i) {
            for (int j = 0; j < 3; ++j) {
                const long long expected = (i == j) ? 1 : 0;
                if (next[i][j] != expected) {
                    identity = false;
                    break;
                }
            }
        }
        if (identity) return power;
        for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 3; ++j) current[i][j] = next[i][j];
        }
    }
    return 0;
}

bool SymOp::HasInversion() const {
    // Improper linear part: the operation acts as (inversion or roto-inversion)
    // times a proper rotation, so it maps a right-handed frame to a left-handed
    // one. Detects inversion, mirrors, -3, -4, -6, ... .
    return DeterminantOf(r) < 0;
}

std::string SymOp::ToString() const {
    std::string out;
    for (int row = 0; row < 3; ++row) {
        if (row != 0) out.push_back(',');
        bool first = true;
        for (int column = 0; column < 3; ++column) {
            const int coefficient = r[row][column];
            if (coefficient == 0) continue;
            if (first) {
                if (coefficient < 0) out.push_back('-');
            } else {
                out.push_back(coefficient < 0 ? '-' : '+');
            }
            const int magnitude = coefficient < 0 ? -coefficient : coefficient;
            if (magnitude != 1) out += std::to_string(magnitude);
            out.push_back("xyz"[column]);
            first = false;
        }
        const double translation = NormalizeTranslation(t[row]);
        if (translation > 0.0) {
            if (!first) out.push_back('+');
            out += FormatFraction(translation);
            first = false;
        }
        if (first) out.push_back('0');
    }
    return out;
}

bool SameOperation(const SymOp& a, const SymOp& b, double tolerance) {
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            if (a.r[i][j] != b.r[i][j]) return false;
        }
    }
    const double tol = std::fabs(tolerance);
    for (int i = 0; i < 3; ++i) {
        if (!std::isfinite(a.t[i]) || !std::isfinite(b.t[i])) return false;
        double delta = a.t[i] - b.t[i];
        delta -= std::floor(delta + 0.5);  // smallest signed distance on the circle
        if (!std::isfinite(delta) || std::fabs(delta) > tol) return false;
    }
    return true;
}

// ------------------------------------------------------------------ parsing
namespace {

// Maps unicode punctuation used by some CIF writers onto ASCII so the evaluator
// only ever sees one spelling of each operator.
std::string NormalizeOperationText(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    size_t index = 0;
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF) {
        index = 3;  // UTF-8 BOM
    }
    while (index < text.size()) {
        const size_t start = index;
        const char32_t cp = DecodeUtf8(text, index);
        switch (cp) {
        case 0x2212:  // minus sign
        case 0x2013:  // en dash
        case 0x2014:  // em dash
        case 0xFF0D:  // full-width hyphen-minus
            out.push_back('-');
            break;
        case 0xFF0B:
            out.push_back('+');
            break;
        case 0xFF0C:
        case 0x3001:  // ideographic comma
            out.push_back(',');
            break;
        case 0x00A0:
            out.push_back(' ');
            break;
        case 0x2044:
            out.push_back('/');
            break;
        case 0x00D7:
            out.push_back('*');
            break;
        case 0xFFFD:
            break;  // drop undecodable bytes
        default:
            if (cp < 0x80) {
                out.push_back(static_cast<char>(cp));
            } else if (cp == 0x2018 || cp == 0x2019) {
                out.push_back('\'');
            } else if (cp == 0x201C || cp == 0x201D) {
                out.push_back('"');
            } else {
                out.append(text.substr(start, index - start));
            }
            break;
        }
    }
    return out;
}

void StripSurroundingQuotes(std::string& text) {
    for (;;) {
        if (text.size() < 2) return;
        const char first = text.front();
        const char last = text.back();
        const bool quoted = (first == '\'' && last == '\'') || (first == '"' && last == '"');
        if (!quoted) return;
        text = Trim(std::string_view(text).substr(1, text.size() - 2));
    }
}

// Some files hand over a whole loop row ("1 x,y,z") or number their operations
// ("2 -x,-y,-z"). Drop a leading integer when a triplet follows it.
std::string StripLeadingOperationNumber(const std::string& text) {
    size_t index = 0;
    const size_t size = text.size();
    while (index < size && std::isspace(static_cast<unsigned char>(text[index]))) ++index;
    size_t digitsEnd = index;
    while (digitsEnd < size && text[digitsEnd] >= '0' && text[digitsEnd] <= '9') ++digitsEnd;
    if (digitsEnd == index || digitsEnd >= size) return text;
    if (!std::isspace(static_cast<unsigned char>(text[digitsEnd]))) return text;
    size_t rest = digitsEnd;
    while (rest < size && std::isspace(static_cast<unsigned char>(text[rest]))) ++rest;
    if (rest >= size) return text;
    const char first = text[rest];
    const bool plausible = first == 'x' || first == 'y' || first == 'z' || first == 'X' ||
                           first == 'Y' || first == 'Z' || first == '-' || first == '+' ||
                           first == '(' || first == '\'' || first == '"' ||
                           (first >= '0' && first <= '9');
    if (!plausible) return text;
    return text.substr(rest);
}

}  // namespace

bool ParseSymmetryOperation(std::string_view text, SymOp& out, std::string* error) {
    auto fail = [&](const char* message) {
        if (error) *error = message;
        return false;
    };
    std::string body = Trim(NormalizeOperationText(text));
    StripSurroundingQuotes(body);
    body = StripLeadingOperationNumber(body);
    StripSurroundingQuotes(body);
    if (body.empty()) return fail("empty symmetry operation");

    std::vector<std::string> components;
    std::string current;
    int depth = 0;
    for (char c : body) {
        if (c == '(') {
            ++depth;
        } else if (c == ')') {
            if (depth == 0) return fail("unbalanced parentheses in symmetry operation");
            --depth;
        }
        if (c == ',' && depth == 0) {
            components.push_back(current);
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    components.push_back(current);
    if (components.size() != 3) return fail("symmetry operation must have exactly three components");

    SymOp op;
    for (int row = 0; row < 3; ++row) {
        ExprParser parser(components[static_cast<size_t>(row)], error);
        Linear linear;
        if (!parser.Parse(linear)) return false;
        for (int column = 0; column < 3; ++column) {
            const double coefficient = linear.c[column];
            if (!std::isfinite(coefficient)) return fail("non-finite coefficient in symmetry operation");
            const double rounded = std::floor(coefficient + 0.5);
            if (std::fabs(coefficient - rounded) > 1e-6) {
                return fail("the rotation part of a symmetry operation must be integral");
            }
            if (std::fabs(rounded) > 8.0) return fail("unreasonably large rotation coefficient");
            op.r[row][column] = static_cast<int>(rounded);
        }
        if (!std::isfinite(linear.k)) return fail("non-finite translation in symmetry operation");
        op.t[row] = NormalizeTranslation(linear.k);
    }
    const long long det = DeterminantOf(op.r);
    if (det != 1 && det != -1) {
        return fail("the rotation part of a symmetry operation must be unimodular (det +/-1)");
    }
    op.text = op.ToString();
    out = op;
    return true;
}

// ------------------------------------------------------------------ centering
namespace {

double TranslationDistanceModuloOne(const DVec3& a, const DVec3& b) {
    double worst = 0.0;
    for (int i = 0; i < 3; ++i) {
        double delta = a[i] - b[i];
        delta -= std::floor(delta + 0.5);
        worst = std::max(worst, std::fabs(delta));
    }
    return worst;
}

bool IsTranslationNear(const DVec3& value, double x, double y, double z, double tolerance) {
    return TranslationDistanceModuloOne(value, DVec3(x, y, z)) <= tolerance;
}

}  // namespace

char CenteringType(const std::vector<SymOp>& ops) {
    constexpr double tolerance = 1e-4;
    std::vector<DVec3> translations;
    for (const SymOp& op : ops) {
        if (!IsIdentityRotation(op.r)) continue;
        const DVec3 shift(Wrap01(op.t[0]), Wrap01(op.t[1]), Wrap01(op.t[2]));
        const bool isZero = TranslationDistanceModuloOne(shift, DVec3(0.0, 0.0, 0.0)) <= tolerance;
        if (isZero) continue;
        bool duplicate = false;
        for (const DVec3& existing : translations) {
            if (TranslationDistanceModuloOne(existing, shift) <= tolerance) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) translations.push_back(shift);
    }
    if (translations.empty()) return 'P';
    if (translations.size() == 1) {
        const DVec3& t = translations[0];
        if (IsTranslationNear(t, 0.5, 0.5, 0.0, tolerance)) return 'C';
        if (IsTranslationNear(t, 0.0, 0.5, 0.5, tolerance)) return 'A';
        if (IsTranslationNear(t, 0.5, 0.0, 0.5, tolerance)) return 'B';
        if (IsTranslationNear(t, 0.5, 0.5, 0.5, tolerance)) return 'I';
        return 'P';
    }
    if (translations.size() == 2) {
        const bool first = IsTranslationNear(translations[0], 2.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0, tolerance) ||
                           IsTranslationNear(translations[0], 1.0 / 3.0, 2.0 / 3.0, 2.0 / 3.0, tolerance);
        const bool second = IsTranslationNear(translations[1], 2.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0, tolerance) ||
                            IsTranslationNear(translations[1], 1.0 / 3.0, 2.0 / 3.0, 2.0 / 3.0, tolerance);
        if (first && second) return 'R';
        return 'P';
    }
    if (translations.size() == 3) {
        bool hasA = false;
        bool hasB = false;
        bool hasC = false;
        for (const DVec3& t : translations) {
            if (IsTranslationNear(t, 0.0, 0.5, 0.5, tolerance)) hasA = true;
            if (IsTranslationNear(t, 0.5, 0.0, 0.5, tolerance)) hasB = true;
            if (IsTranslationNear(t, 0.5, 0.5, 0.0, tolerance)) hasC = true;
        }
        if (hasA && hasB && hasC) return 'F';
    }
    return 'P';
}

std::vector<DVec3> CenteringTranslations(char centering) {
    switch (centering) {
    case 'A':
    case 'a':
        return {DVec3(0, 0, 0), DVec3(0.0, 0.5, 0.5)};
    case 'B':
    case 'b':
        return {DVec3(0, 0, 0), DVec3(0.5, 0.0, 0.5)};
    case 'C':
    case 'c':
        return {DVec3(0, 0, 0), DVec3(0.5, 0.5, 0.0)};
    case 'I':
    case 'i':
        return {DVec3(0, 0, 0), DVec3(0.5, 0.5, 0.5)};
    case 'F':
    case 'f':
        return {DVec3(0, 0, 0), DVec3(0.0, 0.5, 0.5), DVec3(0.5, 0.0, 0.5), DVec3(0.5, 0.5, 0.0)};
    case 'R':
    case 'r':
        return {DVec3(0, 0, 0), DVec3(2.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0),
                DVec3(1.0 / 3.0, 2.0 / 3.0, 2.0 / 3.0)};
    default:
        return {DVec3(0, 0, 0)};
    }
}

// ------------------------------------------------------------------ built-in groups
int SpaceGroupSettingCount() { return symdb::kSettingCount; }

int SpaceGroupSettingITNumber(int settingIndex) {
    if (settingIndex < 0 || settingIndex >= symdb::kSettingCount) return 0;
    return static_cast<int>(symdb::kSettings[settingIndex].itNumber);
}

std::string SpaceGroupSettingHall(int settingIndex) {
    if (settingIndex < 0 || settingIndex >= symdb::kSettingCount) return {};
    return symdb::kHallSymbols[settingIndex];
}

std::string SpaceGroupSettingShortName(int settingIndex) {
    if (settingIndex < 0 || settingIndex >= symdb::kSettingCount) return {};
    return symdb::kShortNames[settingIndex];
}

std::string SpaceGroupSettingChoice(int settingIndex) {
    if (settingIndex < 0 || settingIndex >= symdb::kSettingCount) return {};
    return symdb::kChoices[settingIndex];
}

std::string SpaceGroupSettingLabel(int settingIndex) {
    if (settingIndex < 0 || settingIndex >= symdb::kSettingCount) return {};
    std::string label = SpaceGroupSettingShortName(settingIndex);
    if (label.empty()) label = "#" + std::to_string(SpaceGroupSettingITNumber(settingIndex));
    const std::string choice = SpaceGroupSettingChoice(settingIndex);
    if (!choice.empty()) label += " (choice " + choice + ")";
    return label;
}

std::vector<int> SpaceGroupSettingsForNumber(int itNumber) {
    std::vector<int> result;
    if (itNumber < 1 || itNumber > 230) return result;
    for (int i = 0; i < symdb::kSettingCount; ++i) {
        if (static_cast<int>(symdb::kSettings[i].itNumber) == itNumber) result.push_back(i);
    }
    return result;
}

int SpaceGroupDefaultSetting(int itNumber) {
    if (itNumber < 1 || itNumber > 230) return -1;
    const int setting = static_cast<int>(symdb::kDefaultSetting[itNumber]);
    if (setting < 0 || setting >= symdb::kSettingCount) return -1;
    if (static_cast<int>(symdb::kSettings[setting].itNumber) != itNumber) return -1;
    return setting;
}

std::vector<SymOp> SpaceGroupOperationsForSetting(int settingIndex) {
    if (settingIndex < 0 || settingIndex >= symdb::kSettingCount) return {};
    const symdb::SettingRecord& record = symdb::kSettings[settingIndex];
    if (record.operationOffset + record.operationCount > static_cast<unsigned int>(symdb::kOperationCount)) {
        return {};
    }
    std::vector<SymOp> ops;
    ops.reserve(record.operationCount);
    for (int i = 0; i < static_cast<int>(record.operationCount); ++i) {
        const std::uint32_t bits = symdb::kOperations[record.operationOffset + i];
        SymOp op;
        int index = 0;
        for (int row = 0; row < 3; ++row) {
            for (int column = 0; column < 3; ++column) {
                const int code = (bits >> (index * 2)) & 0x3;
                if (code == 3) return {};
                op.r[row][column] = code == 0 ? 0 : (code == 1 ? -1 : 1);
                ++index;
            }
        }
        for (int axis = 0; axis < 3; ++axis) {
            op.t[axis] = static_cast<double>((bits >> (18 + axis * 4)) & 0xF) / 12.0;
        }
        op.text = op.ToString();
        ops.push_back(std::move(op));
    }
    return ops;
}

std::vector<SymOp> BuiltinSpaceGroupOperations(int itNumber) {
    const int setting = SpaceGroupDefaultSetting(itNumber);
    if (setting < 0) return {};
    return SpaceGroupOperationsForSetting(setting);
}

int SpaceGroupSettingFromHall(std::string_view hall) {
    const std::string normalized = NormalizeHallText(hall);
    if (normalized.empty()) return -1;
    for (int i = 0; i < symdb::kSettingCount; ++i) {
        if (NormalizeHallText(symdb::kHallSymbols[i]) == normalized) return i;
    }
    return -1;
}

int SpaceGroupNumberFromSymbol(std::string_view symbol) {
    const std::string raw = Trim(std::string(symbol));
    if (raw.empty()) return 0;
    if (raw[0] == '#' || (raw[0] >= '0' && raw[0] <= '9')) {
        int number = 0;
        const std::string digits = raw[0] == '#' ? raw.substr(1) : raw;
        if (ParseInt(digits, number) && number >= 1 && number <= 230) return number;
    }
    const std::string token = SettingTokenFromSymbol(raw);
    const std::string base = SymbolWithoutSetting(raw);
    if (!base.empty()) {
        for (int i = 0; i < symdb::kSettingCount; ++i) {
            if (!ChoiceMatches(symdb::kChoices[i], token)) continue;
            if (NormalizeSymbolText(symdb::kShortNames[i]) == base ||
                NormalizeSymbolText(symdb::kFullNames[i]) == base) {
                return static_cast<int>(symdb::kSettings[i].itNumber);
            }
        }
        const int hallSetting = SpaceGroupSettingFromHall(raw);
        if (hallSetting >= 0) {
            return static_cast<int>(symdb::kSettings[hallSetting].itNumber);
        }
    }
    const std::string normalized = NormalizeSymbolText(raw);
    for (int i = 0; i < symdb::kSettingCount; ++i) {
        if (NormalizeSymbolText(symdb::kShortNames[i]) == normalized) {
            return static_cast<int>(symdb::kSettings[i].itNumber);
        }
    }
    return 0;
}


}  // namespace cx
