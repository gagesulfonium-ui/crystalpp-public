// crystal++ — small text utilities shared by parsers and UI.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace cx {

std::string Trim(std::string_view text);
std::string TrimLeft(std::string_view text);
std::string TrimRight(std::string_view text);
std::string ToLower(std::string_view text);
std::string ToUpper(std::string_view text);
bool StartsWith(std::string_view text, std::string_view prefix);
bool EndsWith(std::string_view text, std::string_view suffix);
bool ContainsInsensitive(std::string_view text, std::string_view needle);
std::vector<std::string> Split(std::string_view text, char separator);
std::vector<std::string> SplitWhitespace(std::string_view text);

// CIF-style numeric with optional standard uncertainty: "1.234(5)", "1.2345(12)",
// "0.98(3)", "1.2e-3(4)". Returns false for empty input.
bool ParseNumberWithSigma(std::string_view text, double& value, double* sigma = nullptr);

// Lenient number parse that strips surrounding quotes and trailing '(' data.
bool ParseDouble(std::string_view text, double& value);
bool ParseInt(std::string_view text, int& value);

// Removes an inline CIF comment ('#' outside quotes) and trailing whitespace.
std::string StripCifComment(std::string_view line);

// Splits a CIF data line into values honoring single/double quotes and the
// semicolon text field convention. Returns the number of values written.
void TokenizeCifLine(std::string_view line, std::vector<std::string>& out);

// UTF-8 <-> UTF-16 helpers used by the Win32 boundary.
std::wstring Utf8ToWide(std::string_view text);
std::string WideToUtf8(std::wstring_view text);

// Number formatting used in readouts: fixed decimals, no trailing noise.
std::string FormatNumber(double value, int decimals = 3);
std::string FormatFixed(double value, int decimals);
std::string FormatInteger(long long value);
std::string FormatBytes(unsigned long long bytes);

// Replaces invalid UTF-8 sequences so the UI cannot draw replacement boxes from
// malformed third-party CIF files. ASCII control characters become spaces.
std::string SanitizeUtf8(std::string_view text);

// True when the code point lies in the CJK/full-width ranges that need the
// Chinese UI font.
bool IsCjkCodePoint(char32_t cp);

// Decodes one UTF-8 code point starting at index; advances index past it.
char32_t DecodeUtf8(std::string_view text, size_t& index);
void AppendUtf8(std::string& out, char32_t cp);

}  // namespace cx
