"""Generate the compact space-group setting database from spglib.

Run at development time only; the app has no runtime dependency on spglib.
    python tools/gen_spacegroups.py
"""
import spglib

settings = []
ops_all = []

for hall in range(1, 531):
    info = spglib.get_spacegroup_type(hall)
    sym = spglib.get_symmetry_from_database(hall)
    rotations = sym["rotations"]
    translations = sym["translations"]
    items = []
    for rot, trans in zip(rotations, translations):
        r = [[int(value) for value in row] for row in rot]
        t = [int(round(float(value) * 12.0)) % 12 for value in trans]
        for axis in range(3):
            assert abs(float(trans[axis]) - t[axis] / 12.0) < 1e-6, (hall, trans)
        items.append((r, t))

    def sort_key(item):
        r, t = item
        identity = 1 if (r == [[1, 0, 0], [0, 1, 0], [0, 0, 1]] and t == [0, 0, 0]) else 0
        return (-identity, tuple(sum(r, [])), tuple(t))

    items.sort(key=sort_key)
    offset = len(ops_all)
    for r, t in items:
        code = 0
        index = 0
        for i in range(3):
            for j in range(3):
                value = r[i][j]
                code |= {0: 0, -1: 1, 1: 2}[value] << (index * 2)
                index += 1
        for k in range(3):
            code |= (t[k] & 0xF) << (18 + 4 * k)
        ops_all.append(code)
    settings.append({
        "it": int(info.number),
        "hall": hall,
        "offset": offset,
        "count": len(items),
        "choice": info.choice or "",
        "short": info.international_short or "",
        "full": info.international_full or "",
        "hall_symbol": info.hall_symbol or "",
    })

by_number = {}
for index, setting in enumerate(settings):
    by_number.setdefault(setting["it"], []).append(index)

def pick_default(indices):
    for preferred in ("b1", "b", "abc", "H", "h", "2", "1", ""):
        for index in indices:
            if settings[index]["choice"] == preferred:
                return index
    return indices[0]

defaults = [-1] * 231
for number, indices in by_number.items():
    defaults[number] = pick_default(indices)

assert len(by_number) == 230, len(by_number)
max_ops = max(s["count"] for s in settings)
print("settings", len(settings), "ops", len(ops_all), "max ops", max_ops)

header = []
header.append("// crystal++ - compact space-group setting database (generated).")
header.append("//")
header.append("// Data derived from the spglib symmetry database (BSD-3-Clause),")
header.append("// which implements the International Tables for Crystallography")
header.append("// general positions. Regenerate with tools/gen_spacegroups.py.")
header.append("#pragma once")
header.append("")
header.append("#include <cstdint>")
header.append("")
header.append("namespace cx::symdb {")
header.append("")
header.append("inline constexpr int kSettingCount = %d;" % len(settings))
header.append("inline constexpr int kSpaceGroupCount = 230;")
header.append("inline constexpr int kOperationCount = %d;" % len(ops_all))
header.append("")
header.append("struct SettingRecord {")
header.append("    std::uint16_t itNumber;")
header.append("    std::uint16_t hallNumber;")
header.append("    std::uint32_t operationOffset;")
header.append("    std::uint16_t operationCount;")
header.append("    std::uint16_t reserved;")
header.append("};")
header.append("")
header.append("extern const SettingRecord kSettings[kSettingCount];")
header.append("extern const std::uint32_t kOperations[kOperationCount];")
header.append("extern const int16_t kDefaultSetting[kSpaceGroupCount + 1];")
header.append("extern const char* const kHallSymbols[kSettingCount];")
header.append("extern const char* const kShortNames[kSettingCount];")
header.append("extern const char* const kFullNames[kSettingCount];")
header.append("extern const char* const kChoices[kSettingCount];")
header.append("")
header.append("}  // namespace cx::symdb")
header.append("")

source = []
source.append("// crystal++ - compact space-group setting database (generated).")
source.append("// Derived from the spglib symmetry database (BSD-3-Clause).")
source.append("#include \"core/SpaceGroupData.h\"")
source.append("")
source.append("namespace cx::symdb {")
source.append("")
source.append("const SettingRecord kSettings[kSettingCount] = {")
for s in settings:
    source.append("    {%d, %d, %d, %d, 0}," % (s["it"], s["hall"], s["offset"], s["count"]))
source.append("};")
source.append("")
source.append("const std::uint32_t kOperations[kOperationCount] = {")
for start in range(0, len(ops_all), 8):
    chunk = ", ".join("0x%08Xu" % value for value in ops_all[start:start + 8])
    source.append("    " + chunk + ",")
source.append("};")
source.append("")
source.append("const int16_t kDefaultSetting[kSpaceGroupCount + 1] = {")
for start in range(0, len(defaults), 16):
    chunk = ", ".join(str(value) for value in defaults[start:start + 16])
    source.append("    " + chunk + ",")
source.append("};")
source.append("")
for array_name, key in (("kHallSymbols", "hall_symbol"), ("kShortNames", "short"), ("kFullNames", "full"),
                        ("kChoices", "choice")):
    source.append("const char* const %s[kSettingCount] = {" % array_name)
    for s in settings:
        text = s[key].replace("\\", "\\\\").replace("\"", "\\\"")
        source.append("    \"%s\"," % text)
    source.append("};")
    source.append("")
source.append("}  // namespace cx::symdb")
source.append("")

open("src/core/SpaceGroupData.h", "w", encoding="utf-8", newline="\n").write("\n".join(header))
open("src/core/SpaceGroupData.cpp", "w", encoding="utf-8", newline="\n").write("\n".join(source))
print("wrote src/core/SpaceGroupData.h and .cpp")