// crystal++ - compact space-group setting database (generated).
//
// Data derived from the spglib symmetry database (BSD-3-Clause),
// which implements the International Tables for Crystallography
// general positions. Regenerate with tools/gen_spacegroups.py.
#pragma once

#include <cstdint>

namespace cx::symdb {

inline constexpr int kSettingCount = 530;
inline constexpr int kSpaceGroupCount = 230;
inline constexpr int kOperationCount = 7388;

struct SettingRecord {
    std::uint16_t itNumber;
    std::uint16_t hallNumber;
    std::uint32_t operationOffset;
    std::uint16_t operationCount;
    std::uint16_t reserved;
};

extern const SettingRecord kSettings[kSettingCount];
extern const std::uint32_t kOperations[kOperationCount];
extern const int16_t kDefaultSetting[kSpaceGroupCount + 1];
extern const char* const kHallSymbols[kSettingCount];
extern const char* const kShortNames[kSettingCount];
extern const char* const kFullNames[kSettingCount];
extern const char* const kChoices[kSettingCount];

}  // namespace cx::symdb
