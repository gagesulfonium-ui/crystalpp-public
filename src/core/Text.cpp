// crystal++ — text utilities.
//
// The parsers read third-party files that are frequently not valid UTF-8 and
// the UI draws the result with Win32 text APIs, so everything here is written to
// be byte driven and to never trust its input:
//   * decoding validates continuation bytes, overlong forms, surrogates and the
//     Unicode range, and falls back to one replacement step per bad byte;
//   * tokenizing follows the CIF lexical rules (quotes, '#' comments);
//   * number formatting is locale independent (std::to_chars).
#include "Text.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace cx {
namespace {

constexpr char32_t kReplacementChar = 0xFFFD;

// ASCII-only: bytes >= 0x80 are never classified as whitespace or letter case.
bool IsSpaceByte(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

bool IsDigitByte(char c) { return c >= '0' && c <= '9'; }

char LowerByte(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

char UpperByte(char c) {
    return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
}

struct Decoded {
    char32_t cp = 0;
    uint32_t bytes = 0;  // 0 = end of input
    bool valid = false;
};

// Strict UTF-8 decode. Invalid input consumes exactly one byte so that a caller
// walking the string always makes progress.
Decoded DecodeOne(std::string_view text, size_t index) {
    Decoded out;
    if (index >= text.size()) return out;
    const unsigned char b0 = static_cast<unsigned char>(text[index]);
    if (b0 < 0x80u) {
        out.cp = static_cast<char32_t>(b0);
        out.bytes = 1;
        out.valid = true;
        return out;
    }
    uint32_t need = 0;
    char32_t cp = 0;
    char32_t minCp = 0;
    if ((b0 & 0xE0u) == 0xC0u) {
        need = 1;
        cp = b0 & 0x1Fu;
        minCp = 0x80;
    } else if ((b0 & 0xF0u) == 0xE0u) {
        need = 2;
        cp = b0 & 0x0Fu;
        minCp = 0x800;
    } else if ((b0 & 0xF8u) == 0xF0u) {
        need = 3;
        cp = b0 & 0x07u;
        minCp = 0x10000;
    } else {
        out.cp = kReplacementChar;
        out.bytes = 1;
        return out;
    }
    if (index + static_cast<size_t>(need) >= text.size()) {
        out.cp = kReplacementChar;
        out.bytes = 1;
        return out;
    }
    for (uint32_t i = 1; i <= need; ++i) {
        const unsigned char b = static_cast<unsigned char>(text[index + i]);
        if ((b & 0xC0u) != 0x80u) {
            out.cp = kReplacementChar;
            out.bytes = 1;
            return out;
        }
        cp = static_cast<char32_t>((cp << 6) | (b & 0x3Fu));
    }
    if (cp < minCp || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
        out.cp = kReplacementChar;
        out.bytes = 1;
        return out;
    }
    out.cp = cp;
    out.bytes = need + 1;
    out.valid = true;
    return out;
}

// Parses a plain decimal number starting at `pos`. Handles [sign] digits [. digits]
// [(e|E) [sign] digits]. Stops at the first character that cannot continue the
// number. Reports the number of digits written after the decimal point and the
// exponent so CIF standard uncertainties can be scaled correctly.
struct NumberPrefix {
    bool ok = false;
    double value = 0.0;
    int decimals = 0;
    int exponent = 0;
    size_t consumed = 0;
};

bool ParseUnsignedDigits(std::string_view s, size_t& pos, std::string& digits) {
    const size_t start = pos;
    while (pos < s.size() && IsDigitByte(s[pos])) {
        digits.push_back(s[pos]);
        ++pos;
    }
    return pos > start;
}

NumberPrefix ParseNumberPrefix(std::string_view s, size_t pos) {
    NumberPrefix out;
    size_t start = pos;
    bool negative = false;
    if (pos < s.size() && (s[pos] == '+' || s[pos] == '-')) {
        negative = s[pos] == '-';
        ++pos;
    }
    std::string digits;
    const bool intDigits = ParseUnsignedDigits(s, pos, digits);
    bool anyDigit = intDigits;
    int decimals = 0;
    if (pos < s.size() && s[pos] == '.') {
        ++pos;
        std::string frac;
        if (ParseUnsignedDigits(s, pos, frac)) {
            digits += frac;
            decimals = static_cast<int>(frac.size());
            anyDigit = true;
        } else if (!intDigits) {
            // "." alone is not a number.
            return out;
        }
    }
    if (!anyDigit) return out;
    int exponent = 0;
    size_t afterNumber = pos;
    if (pos < s.size() && (s[pos] == 'e' || s[pos] == 'E')) {
        size_t expPos = pos + 1;
        bool expNegative = false;
        if (expPos < s.size() && (s[expPos] == '+' || s[expPos] == '-')) {
            expNegative = s[expPos] == '-';
            ++expPos;
        }
        std::string expDigits;
        if (ParseUnsignedDigits(s, expPos, expDigits)) {
            long value = 0;
            for (char c : expDigits) {
                if (value > 100000) break;
                value = value * 10 + (c - '0');
            }
            exponent = static_cast<int>(expNegative ? -value : value);
            pos = expPos;
        } else {
            pos = afterNumber;
        }
    }
    // Rebuild the mantissa from the collected digits (the decimal point was
    // consumed but not stored) and fold the decimal count into the exponent.
    std::string literal;
    literal.reserve(pos - start + 8);
    if (negative) literal.push_back('-');
    if (digits.empty()) digits = "0";
    literal += digits;
    const int totalExponent = exponent - decimals;
    if (totalExponent != 0) {
        literal.push_back('e');
        literal += std::to_string(totalExponent);
    }
    double value = 0.0;
    const char* first = literal.data();
    const char* last = literal.data() + literal.size();
    const auto result = std::from_chars(first, last, value);
    if (result.ec != std::errc() || result.ptr != last) return out;
    out.ok = true;
    out.value = value;
    out.decimals = decimals;
    out.exponent = exponent;
    out.consumed = pos - start;
    return out;
}

std::string_view StripSurroundingQuotes(std::string_view text) {
    if (text.size() >= 2) {
        const char first = text.front();
        const char last = text.back();
        if ((first == '\'' && last == '\'') || (first == '"' && last == '"')) {
            return text.substr(1, text.size() - 2);
        }
    }
    return text;
}

std::string TrimTrailingZeros(std::string text) {
    const size_t dot = text.find('.');
    if (dot == std::string::npos) return text;
    size_t end = text.size();
    while (end > dot + 1 && text[end - 1] == '0') --end;
    if (end > dot && text[end - 1] == '.') --end;
    text.resize(end);
    if (text == "-0") return "0";
    return text;
}

}  // namespace

// ------------------------------------------------------------------ trimming / case
std::string TrimLeft(std::string_view text) {
    size_t start = 0;
    while (start < text.size() && IsSpaceByte(text[start])) ++start;
    return std::string(text.substr(start));
}

std::string TrimRight(std::string_view text) {
    size_t end = text.size();
    while (end > 0 && IsSpaceByte(text[end - 1])) --end;
    return std::string(text.substr(0, end));
}

std::string Trim(std::string_view text) {
    size_t start = 0;
    size_t end = text.size();
    while (start < end && IsSpaceByte(text[start])) ++start;
    while (end > start && IsSpaceByte(text[end - 1])) --end;
    return std::string(text.substr(start, end - start));
}

std::string ToLower(std::string_view text) {
    std::string out(text);
    for (char& c : out) c = LowerByte(c);
    return out;
}

std::string ToUpper(std::string_view text) {
    std::string out(text);
    for (char& c : out) c = UpperByte(c);
    return out;
}

bool StartsWith(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

bool EndsWith(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() &&
           text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool ContainsInsensitive(std::string_view text, std::string_view needle) {
    if (needle.empty()) return true;
    if (needle.size() > text.size()) return false;
    const size_t last = text.size() - needle.size();
    for (size_t i = 0; i <= last; ++i) {
        size_t j = 0;
        while (j < needle.size() && LowerByte(text[i + j]) == LowerByte(needle[j])) ++j;
        if (j == needle.size()) return true;
    }
    return false;
}

std::vector<std::string> Split(std::string_view text, char separator) {
    std::vector<std::string> out;
    size_t start = 0;
    for (;;) {
        const size_t comma = text.find(separator, start);
        if (comma == std::string_view::npos) {
            out.emplace_back(text.substr(start));
            break;
        }
        out.emplace_back(text.substr(start, comma - start));
        start = comma + 1;
    }
    return out;
}

std::vector<std::string> SplitWhitespace(std::string_view text) {
    std::vector<std::string> out;
    size_t pos = 0;
    while (pos < text.size()) {
        while (pos < text.size() && IsSpaceByte(text[pos])) ++pos;
        if (pos >= text.size()) break;
        const size_t start = pos;
        while (pos < text.size() && !IsSpaceByte(text[pos])) ++pos;
        out.emplace_back(text.substr(start, pos - start));
    }
    return out;
}

// ------------------------------------------------------------------ CIF numbers
bool ParseNumberWithSigma(std::string_view text, double& value, double* sigma) {
    const std::string trimmed = Trim(text);
    if (trimmed.empty()) return false;
    const std::string_view body = StripSurroundingQuotes(trimmed);
    if (body.empty() || body == "." || body == "?") return false;
    const NumberPrefix number = ParseNumberPrefix(body, 0);
    if (!number.ok) return false;
    size_t pos = number.consumed;
    while (pos < body.size() && IsSpaceByte(body[pos])) ++pos;
    double esd = 0.0;
    bool hasEsd = false;
    if (pos < body.size() && body[pos] == '(') {
        ++pos;
        std::string digits;
        while (pos < body.size() && IsDigitByte(body[pos])) {
            digits.push_back(body[pos]);
            ++pos;
        }
        if (pos >= body.size() || body[pos] != ')') return false;
        ++pos;
        while (pos < body.size() && IsSpaceByte(body[pos])) ++pos;
        if (pos != body.size()) return false;
        if (!digits.empty()) {
            long long raw = 0;
            for (char c : digits) {
                if (raw > 1000000000000LL) break;
                raw = raw * 10 + (c - '0');
            }
            // Project convention: the parenthesised value occupies one digit
            // below the last written decimal (so "1.234(5)" -> 0.0005 and
            // "1.2(3)" -> 0.03), scaled by any exponent.
            esd = static_cast<double>(raw) * std::pow(10.0, number.exponent - number.decimals - 1);
            hasEsd = true;
        }
    } else if (pos != body.size()) {
        return false;
    }
    value = number.value;
    if (sigma) *sigma = hasEsd ? esd : 0.0;
    return true;
}

bool ParseDouble(std::string_view text, double& value) {
    const std::string trimmed = Trim(text);
    if (trimmed.empty()) return false;
    const std::string_view body = StripSurroundingQuotes(trimmed);
    if (body.empty() || body == "." || body == "?") return false;
    const NumberPrefix number = ParseNumberPrefix(body, 0);
    if (!number.ok) return false;
    // Allow a CIF standard uncertainty suffix to be present and ignored.
    size_t pos = number.consumed;
    if (pos < body.size() && body[pos] == '(') {
        const size_t close = body.find(')', pos + 1);
        if (close != std::string_view::npos) pos = close + 1;
    }
    while (pos < body.size() && IsSpaceByte(body[pos])) ++pos;
    if (pos != body.size()) return false;
    value = number.value;
    return true;
}

bool ParseInt(std::string_view text, int& value) {
    const std::string trimmed = Trim(text);
    if (trimmed.empty()) return false;
    const std::string_view body = StripSurroundingQuotes(trimmed);
    if (body.empty()) return false;
    size_t pos = 0;
    bool negative = false;
    if (body[pos] == '+' || body[pos] == '-') {
        negative = body[pos] == '-';
        ++pos;
    }
    if (pos >= body.size() || !IsDigitByte(body[pos])) return false;
    unsigned long long result = 0;
    const unsigned long long limit =
        negative ? static_cast<unsigned long long>(std::numeric_limits<int>::max()) + 1ULL
                 : static_cast<unsigned long long>(std::numeric_limits<int>::max());
    while (pos < body.size() && IsDigitByte(body[pos])) {
        const unsigned int digit = static_cast<unsigned int>(body[pos] - '0');
        if (result > (limit - digit) / 10ULL) return false;
        result = result * 10ULL + digit;
        ++pos;
    }
    if (pos != body.size()) return false;
    if (negative) {
        if (result == static_cast<unsigned long long>(std::numeric_limits<int>::max()) + 1ULL) {
            value = std::numeric_limits<int>::min();
        } else {
            value = -static_cast<int>(result);
        }
    } else {
        value = static_cast<int>(result);
    }
    return true;
}

// ------------------------------------------------------------------ CIF lines
std::string StripCifComment(std::string_view line) {
    bool inSingle = false;
    bool inDouble = false;
    for (size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        const bool prevSpace = (i == 0) || IsSpaceByte(line[i - 1]);
        const bool nextSpace = (i + 1 >= line.size()) || IsSpaceByte(line[i + 1]);
        if (inSingle) {
            if (c == '\'' && nextSpace) inSingle = false;
        } else if (inDouble) {
            if (c == '"' && nextSpace) inDouble = false;
        } else if (c == '\'' && prevSpace) {
            inSingle = true;
        } else if (c == '"' && prevSpace) {
            inDouble = true;
        } else if (c == '#' && prevSpace) {
            return TrimRight(line.substr(0, i));
        }
    }
    return TrimRight(line);
}

void TokenizeCifLine(std::string_view line, std::vector<std::string>& out) {
    out.clear();
    size_t pos = 0;
    const size_t size = line.size();
    while (pos < size) {
        while (pos < size && IsSpaceByte(line[pos])) ++pos;
        if (pos >= size) break;
        const char c = line[pos];
        if (c == '#') break;  // comment runs to the end of the line
        if (c == '\'' || c == '"') {
            const size_t start = pos + 1;
            size_t end = start;
            while (end < size) {
                if (line[end] == c) {
                    // A quote only terminates the value when whitespace or the
                    // end of the line follows it (CIF 1.1 lexical rule).
                    if (end + 1 >= size || IsSpaceByte(line[end + 1])) break;
                }
                ++end;
            }
            out.emplace_back(line.substr(start, end - start));
            pos = (end < size) ? end + 1 : size;
        } else {
            const size_t start = pos;
            while (pos < size && !IsSpaceByte(line[pos])) ++pos;
            out.emplace_back(line.substr(start, pos - start));
        }
    }
}

// ------------------------------------------------------------------ UTF-8 / UTF-16
std::wstring Utf8ToWide(std::string_view text) {
    if (text.empty()) return std::wstring();
#if defined(_WIN32)
    int size = static_cast<int>(text.size());
    if (size <= 0) return std::wstring();
    const int wideCount = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, nullptr, 0);
    if (wideCount > 0) {
        std::wstring out(static_cast<size_t>(wideCount), L'\0');
        const int written =
            MultiByteToWideChar(CP_UTF8, 0, text.data(), size, out.data(), wideCount);
        if (written == wideCount) return out;
    }
    // Malformed input: sanitize first so the Win32 boundary always gets valid text.
    const std::string clean = SanitizeUtf8(text);
    const int cleanSize = static_cast<int>(clean.size());
    const int fallbackCount = MultiByteToWideChar(CP_UTF8, 0, clean.data(), cleanSize, nullptr, 0);
    if (fallbackCount <= 0) return std::wstring();
    std::wstring out(static_cast<size_t>(fallbackCount), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, clean.data(), cleanSize, out.data(), fallbackCount);
    return out;
#else
    std::wstring out;
    out.reserve(text.size());
    size_t index = 0;
    while (index < text.size()) {
        const char32_t cp = DecodeUtf8(text, index);
        if (cp <= 0xFFFF) {
            out.push_back(static_cast<wchar_t>(cp));
        } else {
            const char32_t v = cp - 0x10000;
            out.push_back(static_cast<wchar_t>(0xD800 + (v >> 10)));
            out.push_back(static_cast<wchar_t>(0xDC00 + (v & 0x3FF)));
        }
    }
    return out;
#endif
}

std::string WideToUtf8(std::wstring_view text) {
    if (text.empty()) return std::string();
#if defined(_WIN32)
    const int size = static_cast<int>(text.size());
    if (size <= 0) return std::string();
    const int utf8Count = WideCharToMultiByte(CP_UTF8, 0, text.data(), size, nullptr, 0, nullptr, nullptr);
    if (utf8Count <= 0) return std::string();
    std::string out(static_cast<size_t>(utf8Count), '\0');
    const int written =
        WideCharToMultiByte(CP_UTF8, 0, text.data(), size, out.data(), utf8Count, nullptr, nullptr);
    if (written != utf8Count) return std::string();
    return out;
#else
    std::string out;
    out.reserve(text.size());
    for (wchar_t wc : text) {
        AppendUtf8(out, static_cast<char32_t>(wc));
    }
    return out;
#endif
}

std::string SanitizeUtf8(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    size_t index = 0;
    while (index < text.size()) {
        const Decoded decoded = DecodeOne(text, index);
        if (decoded.bytes == 0) break;
        if (!decoded.valid) {
            out.push_back('?');
            index += decoded.bytes;
            continue;
        }
        const char32_t cp = decoded.cp;
        const bool c0Control = cp < 0x20;
        const bool allowedControl = cp == '\t' || cp == '\n' || cp == '\r';
        const bool c1Control = cp >= 0x80 && cp <= 0x9F;
        if ((c0Control && !allowedControl) || cp == 0x7F || c1Control) {
            out.push_back(' ');
        } else {
            out.append(text.substr(index, decoded.bytes));
        }
        index += decoded.bytes;
    }
    return out;
}

bool IsCjkCodePoint(char32_t cp) {
    // CJK unified ideographs and their extensions.
    if (cp >= 0x4E00 && cp <= 0x9FFF) return true;
    if (cp >= 0x3400 && cp <= 0x4DBF) return true;
    if (cp >= 0x20000 && cp <= 0x2A6DF) return true;
    if (cp >= 0x2A700 && cp <= 0x2EBEF) return true;
    if (cp >= 0x2F800 && cp <= 0x2FA1F) return true;
    // Compatibility ideographs.
    if (cp >= 0xF900 && cp <= 0xFAFF) return true;
    if (cp >= 0x2F00 && cp <= 0x2FDF) return true;  // Kangxi radicals
    if (cp >= 0xFE30 && cp <= 0xFE4F) return true;  // CJK compatibility forms
    if (cp >= 0x31C0 && cp <= 0x31EF) return true;  // CJK strokes
    // Japanese kana.
    if (cp >= 0x3040 && cp <= 0x309F) return true;
    if (cp >= 0x30A0 && cp <= 0x30FF) return true;
    if (cp >= 0x31F0 && cp <= 0x31FF) return true;
    if (cp >= 0xFF66 && cp <= 0xFF9F) return true;  // half-width katakana
    // Hangul.
    if (cp >= 0xAC00 && cp <= 0xD7AF) return true;
    if (cp >= 0x1100 && cp <= 0x11FF) return true;
    if (cp >= 0x3130 && cp <= 0x318F) return true;
    // CJK punctuation, symbols and full-width forms.
    if (cp >= 0x3000 && cp <= 0x303F) return true;
    if (cp >= 0x2E80 && cp <= 0x2FDF) return true;
    if (cp >= 0xFF00 && cp <= 0xFFEF) return true;
    if (cp == 0x00B7) return false;  // middle dot is safe in any font
    return false;
}

char32_t DecodeUtf8(std::string_view text, size_t& index) {
    const Decoded decoded = DecodeOne(text, index);
    if (decoded.bytes == 0) return 0;
    index += decoded.bytes;
    return decoded.valid ? decoded.cp : kReplacementChar;
}

void AppendUtf8(std::string& out, char32_t cp) {
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) cp = '?';
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

// ------------------------------------------------------------------ formatting
std::string FormatFixed(double value, int decimals) {
    if (!std::isfinite(value)) return "n/a";
    if (value == 0.0) value = 0.0;  // fold -0
    const int precision = static_cast<int>(std::clamp(decimals, 0, 15));
    char buffer[512];
    const auto result =
        std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::fixed, precision);
    if (result.ec != std::errc()) return "n/a";
    return std::string(buffer, result.ptr);
}

std::string FormatNumber(double value, int decimals) {
    if (!std::isfinite(value)) return "n/a";
    if (value == 0.0) value = 0.0;
    const double magnitude = std::fabs(value);
    if (magnitude != 0.0 && (magnitude < 1e-4 || magnitude >= 1e7)) {
        char buffer[512];
        const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value,
                                         std::chars_format::general, 4);
        if (result.ec != std::errc()) return "n/a";
        return std::string(buffer, result.ptr);
    }
    return TrimTrailingZeros(FormatFixed(value, decimals));
}

std::string FormatInteger(long long value) {
    char buffer[32];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    if (result.ec != std::errc()) return "0";
    return std::string(buffer, result.ptr);
}

std::string FormatBytes(unsigned long long bytes) {
    static const char* const kUnits[] = {"B", "KB", "MB", "GB", "TB", "PB"};
    if (bytes < 1024ULL) return FormatInteger(static_cast<long long>(bytes)) + " B";
    double value = static_cast<double>(bytes);
    int unit = 0;
    while (value >= 1024.0 && unit < 5) {
        value /= 1024.0;
        ++unit;
    }
    return FormatNumber(value, 2) + " " + kUnits[unit];
}

}  // namespace cx
