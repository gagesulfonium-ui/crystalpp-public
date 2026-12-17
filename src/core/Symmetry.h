// crystal++ — crystallographic symmetry operations and the full space-group
// setting database (530 settings, 230 groups).
#pragma once

#include "Cell.h"

#include <string>
#include <string_view>
#include <vector>

namespace cx {

struct SymOp {
    int r[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    double t[3] = {0.0, 0.0, 0.0};
    std::string text;

    DVec3 Apply(const DVec3& frac) const;
    bool IsIdentity() const;
    bool IsCentering() const;
    int Order() const;
    bool HasInversion() const;
    std::string ToString() const;
};

bool ParseSymmetryOperation(std::string_view text, SymOp& out, std::string* error = nullptr);
bool SameOperation(const SymOp& a, const SymOp& b, double tolerance = 1e-4);
char CenteringType(const std::vector<SymOp>& ops);
std::vector<DVec3> CenteringTranslations(char centering);

// ---------------------------------------------------------------- database
// Number of settings (Hall settings) and the range of valid setting indices.
int SpaceGroupSettingCount();
int SpaceGroupSettingITNumber(int settingIndex);
std::string SpaceGroupSettingHall(int settingIndex);
std::string SpaceGroupSettingShortName(int settingIndex);
std::string SpaceGroupSettingChoice(int settingIndex);
std::string SpaceGroupSettingLabel(int settingIndex);

// Settings that belong to one ITA space-group number, in database order.
std::vector<int> SpaceGroupSettingsForNumber(int itNumber);
int SpaceGroupDefaultSetting(int itNumber);
std::vector<SymOp> SpaceGroupOperationsForSetting(int settingIndex);

// Resolves a Hermann-Mauguin (short or full) or Hall symbol. Returns 0 when the
// symbol is unknown. Suffixes such as ":1", ":2", ":H" and "(R)" are honoured.
int SpaceGroupNumberFromSymbol(std::string_view symbol);
int SpaceGroupSettingFromHall(std::string_view hall);

// Compact generator for a space-group number, using the conventional setting.
std::vector<SymOp> BuiltinSpaceGroupOperations(int itNumber);

}  // namespace cx