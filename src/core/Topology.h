// crystal++ — periodic net topology, ring analysis and .clnet exchange.
//
// The analysis groups the periodic bond graph into translation families, counts
// independent 3D nets via the index of the closed-walk translation subgroup,
// and finds the shortest ring through a selected site. It is a direct port of
// the topology engine used by the original CrystalLens studio.
#pragma once

#include "Structure.h"

#include <array>
#include <cstdint>
#include <istream>
#include <map>
#include <ostream>
#include <vector>

namespace cx {

using Translation = std::array<int64_t, 3>;

struct NetVertex {
    int atom = -1;
    Translation cell{};
    bool operator==(const NetVertex& other) const { return atom == other.atom && cell == other.cell; }
    bool operator<(const NetVertex& other) const {
        return atom != other.atom ? atom < other.atom : cell < other.cell;
    }
};

struct NetFamily {
    std::vector<Translation> basis;
    int representative = 0;
    int sites = 0;
    int64_t firstNet = 0;
    int64_t multiplicity = 0;
    std::map<int, int> degrees;
};

struct PeriodicTopology {
    std::vector<NetFamily> families;
    std::vector<int> family;
    std::vector<Translation> lift;
    std::vector<Bond> edges;
    std::vector<std::vector<NetVertex>> neighbors;  // offsets relative to the starting site
    int64_t fullNets = 0;
    bool supplied = false;
    int64_t GroupCount() const;
    int64_t NetId(int atom, const Translation& cell) const;
};

struct LocalTopology {
    std::vector<int> shells;        // coordination sequence, first five shells
    std::vector<NetVertex> ringPath;  // starts at the selected site; no repeated closing vertex
    int ring = 0;
    bool limited = false;
};

PeriodicTopology AnalyzeTopology(const Structure& structure, const std::vector<Bond>& edges);
LocalTopology AnalyzeSite(const PeriodicTopology& graph, int atom);

void WriteNetEdges(std::ostream& out, const Structure& structure, const std::vector<Bond>& edges);
std::vector<Bond> ReadNetEdges(std::istream& in, const Structure& structure);

// Stable palette lookup for a net id (0-based). Returns an sRGB 0xRRGGBB value.
uint32_t NetColor(int64_t netId);

}  // namespace cx