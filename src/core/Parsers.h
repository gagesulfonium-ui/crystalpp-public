// crystal++ — structure file readers and writers.
#pragma once

#include "Structure.h"

#include <string>
#include <string_view>

namespace cx {

struct ParseError {
    std::string message;
    int line = 0;
};

struct ParseOptions {
    bool expandSymmetry = true;
    double mergeTolerance = 1e-3;
    size_t maxSites = 100000;
    bool keepHydrogen = true;
    bool keepDisorderedCopies = true;  // false = keep only the highest occupancy group
    bool mergeCoincidentDisorder = true;  // merge same-position partial-occupancy sites to the dominant species
};

// All parsers are pure functions over memory so they can run on worker threads.
bool ParseCifText(std::string_view text, Structure& out, ParseError& error, const ParseOptions& options = {});
bool ParseXyzText(std::string_view text, Structure& out, ParseError& error, const ParseOptions& options = {});
bool ParseVestaText(std::string_view text, Structure& out, ParseError& error, const ParseOptions& options = {});
bool ParsePoscarText(std::string_view text, Structure& out, ParseError& error, const ParseOptions& options = {});
bool ParsePdbText(std::string_view text, Structure& out, ParseError& error, const ParseOptions& options = {});

// Dispatches on the file extension, then on content sniffing for unknown
// extensions or extension mismatches.
bool LoadStructureFile(const std::wstring& path, Structure& out, ParseError& error,
                       const ParseOptions& options = {});

// Export helpers. CIF writes the asymmetric unit plus symmetry operations and
// therefore requires a periodic structure; XYZ writes the expanded cell in
// Cartesian coordinates.
bool SaveStructureToCif(const Structure& structure, const std::wstring& path, std::string* error = nullptr);
bool SaveStructureToXyz(const Structure& structure, const std::wstring& path, std::string* error = nullptr);
bool SaveStructureToPoscar(const Structure& structure, const std::wstring& path, std::string* error = nullptr);
bool SaveStructureToPdb(const Structure& structure, const std::wstring& path, std::string* error = nullptr);

// Reads a file as UTF-8 (BOM tolerated) and normalizes line endings.
bool ReadTextFile(const std::wstring& path, std::string& out, std::string* error = nullptr);

// Shared element token resolver used by CIF, VESTA and XYZ parsers. Accepts
// atomic numbers ("26"), chemical symbols with charges/site indices ("Fe3+",
// "Si1", "OW1", "HO1"), full English element names ("Carbon"), and D/T labels.
int ResolveElementToken(std::string_view raw, std::string& symbol);

}  // namespace cx
