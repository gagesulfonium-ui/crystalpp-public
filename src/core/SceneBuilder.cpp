// crystal++ — display-scene construction (implementation of SceneBuilder.h).
//
// The builder materialises exactly the conventions the renderer relies on:
//   * world positions are centred on the supercell block so the camera orbits
//     the middle of the crystal;
//   * every periodic bond is emitted once per a-cell, so a grid-crossing bond
//     sticks out of the block instead of being clipped;
//   * boundary images are created on demand while bonds are materialised, so
//     every drawn bond ends on a visible atom whenever the budget allows;
//   * coordination polyhedra are built from the materialised bond list (both
//     bond endpoints are inspected so a shell is complete even when the centre
//     is the b-endpoint of every stored bond); a centre whose materialised
//     shell is too sparse falls back to the periodic bond table so a 1x1x1
//     diamond still gets all eight tetrahedra;
//   * bonds that end on a boundary image carry kBondFlagImage, which the
//     renderer fades exactly like the image atom itself;
//   * ambient occlusion is baked with a hashed cell list, parallelised with
//     std::thread for large supercells.
#include "SceneBuilder.h"

#include "ElementTable.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace cx {
namespace {

using Clock = std::chrono::steady_clock;

constexpr size_t kBondLimit = 1500000;
constexpr float kLigandDedupSq = 1e-6f;  // 1e-3 A apart still counts as one ligand
constexpr int kTrackStride = 4096;

inline int ClampInt(int value, int lo, int hi) {
    return value < lo ? lo : (value > hi ? hi : value);
}

inline double ElapsedMs(const Clock::time_point& start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

// Packed key for boundary images: (unit-cell atom index, supercell cell).
int64_t BoundaryKey(int site, int cx, int cy, int cz) {
    const uint64_t ax = static_cast<uint64_t>(ClampInt(cx, -4096, 4095) + 4096);
    const uint64_t ay = static_cast<uint64_t>(ClampInt(cy, -4096, 4095) + 4096);
    const uint64_t az = static_cast<uint64_t>(ClampInt(cz, -4096, 4095) + 4096);
    return static_cast<int64_t>((static_cast<uint64_t>(static_cast<uint32_t>(site)) << 39) |
                                (ax << 26) | (ay << 13) | az);
}

// ---------------------------------------------------------------- hull helpers
struct HullPoint2D {
    float x = 0.0f;
    float y = 0.0f;
    uint32_t index = 0;
};

// Convex polygon (counter-clockwise in the (x, y) plane) of a face's points.
std::vector<uint32_t> ConvexHull2D(std::vector<HullPoint2D> points) {
    std::sort(points.begin(), points.end(), [](const HullPoint2D& a, const HullPoint2D& b) {
        return a.x != b.x ? a.x < b.x : a.y < b.y;
    });
    std::vector<HullPoint2D> unique;
    unique.reserve(points.size());
    for (const HullPoint2D& p : points) {
        if (!unique.empty()) {
            const HullPoint2D& last = unique.back();
            if (std::fabs(p.x - last.x) <= 1e-7f && std::fabs(p.y - last.y) <= 1e-7f) continue;
        }
        unique.push_back(p);
    }
    const size_t n = unique.size();
    std::vector<uint32_t> out;
    if (n < 3) {
        out.reserve(n);
        for (const HullPoint2D& p : unique) out.push_back(p.index);
        return out;
    }
    auto cross = [&](const HullPoint2D& o, const HullPoint2D& a, const HullPoint2D& b) {
        return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
    };
    std::vector<uint32_t> stack(2 * n, 0);
    size_t k = 0;
    for (size_t i = 0; i < n; ++i) {
        while (k >= 2 && cross(unique[stack[k - 2]], unique[stack[k - 1]], unique[i]) <= 0.0f) --k;
        stack[k++] = static_cast<uint32_t>(i);
    }
    const size_t lower = k + 1;
    for (size_t i = n - 1; i-- > 0;) {
        while (k >= lower && cross(unique[stack[k - 2]], unique[stack[k - 1]], unique[i]) <= 0.0f) --k;
        stack[k++] = static_cast<uint32_t>(i);
    }
    if (k < 2) return out;
    out.reserve(k - 1);
    for (size_t i = 0; i + 1 < k; ++i) out.push_back(unique[stack[i]].index);
    return out;
}

// ---------------------------------------------------------------- AO helper
// Bakes out.atoms[i].ao in place. Returns the number of worker threads used, or
// -1 when the build was cancelled.
int BakeAmbientOcclusion(std::vector<SceneAtom>& atoms, float radius, BuildProgress* progress) {
    const int count = static_cast<int>(atoms.size());
    if (count <= 0) return 1;
    const float safeRadius = std::max(0.25f, radius);
    const float invRadius = 1.0f / safeRadius;
    const float radiusSq = safeRadius * safeRadius;

    size_t tableSize = 1024;
    while (tableSize < static_cast<size_t>(count) * 2) tableSize <<= 1;
    std::vector<IVec3> cellOf(static_cast<size_t>(count));
    std::vector<int32_t> head(tableSize, -1);
    std::vector<int32_t> next(static_cast<size_t>(count), -1);
    auto hashCell = [tableSize](int x, int y, int z) -> size_t {
        uint64_t h = static_cast<uint64_t>(static_cast<uint32_t>(x)) * 0x9E3779B97F4A7C15ull;
        h ^= static_cast<uint64_t>(static_cast<uint32_t>(y)) * 0xC2B2AE3D27D4EB4Full;
        h ^= static_cast<uint64_t>(static_cast<uint32_t>(z)) * 0x165667B19E3779F9ull;
        h ^= h >> 29;
        return static_cast<size_t>(h & static_cast<uint64_t>(tableSize - 1));
    };
    for (int i = 0; i < count; ++i) {
        const Vec3& p = atoms[static_cast<size_t>(i)].pos;
        const int cx = static_cast<int>(std::floor(p.x * invRadius));
        const int cy = static_cast<int>(std::floor(p.y * invRadius));
        const int cz = static_cast<int>(std::floor(p.z * invRadius));
        cellOf[static_cast<size_t>(i)] = IVec3(cx, cy, cz);
        const size_t slot = hashCell(cx, cy, cz);
        next[static_cast<size_t>(i)] = head[slot];
        head[slot] = i;
    }

    std::atomic<bool> abort{false};
    auto work = [&](int begin, int end) {
        for (int i = begin; i < end; ++i) {
            if ((i & 1023) == 0) {
                if (progress && progress->cancelled.load(std::memory_order_relaxed)) {
                    abort.store(true, std::memory_order_relaxed);
                    return;
                }
                if (abort.load(std::memory_order_relaxed)) return;
            }
            const Vec3 p = atoms[static_cast<size_t>(i)].pos;
            const IVec3 c = cellOf[static_cast<size_t>(i)];
            double occlusion = 0.0;
            for (int dz = -1; dz <= 1; ++dz) {
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        const IVec3 neighborCell(c.x + dx, c.y + dy, c.z + dz);
                        const size_t slot = hashCell(neighborCell.x, neighborCell.y, neighborCell.z);
                        for (int32_t j = head[slot]; j >= 0; j = next[static_cast<size_t>(j)]) {
                            if (j == i) continue;
                            if (cellOf[static_cast<size_t>(j)] != neighborCell) continue;
                            const float d2 = LengthSq(atoms[static_cast<size_t>(j)].pos - p);
                            if (d2 >= radiusSq) continue;
                            const double t = 1.0 - static_cast<double>(std::sqrt(d2)) * static_cast<double>(invRadius);
                            occlusion += t * t;
                        }
                    }
                }
            }
            const double ao = 1.0 / (1.0 + occlusion * 0.32);
            // The documented range is (0.25, 1]; the floor sits just above
            // 0.25 so it stays exclusive even for very dense supercells.
            atoms[static_cast<size_t>(i)].ao = static_cast<float>(Clamp(ao, 0.2501, 1.0));
        }
    };

    int threads = 1;
    const unsigned hardware = std::thread::hardware_concurrency();
    if (count > 20000) threads = static_cast<int>(hardware == 0 ? 2u : hardware);
    threads = ClampInt(threads, 1, 32);
    if (threads > count / 4096) threads = std::max(1, count / 4096);

    int used = 1;
    if (threads > 1) {
        std::vector<std::thread> pool;
        pool.reserve(static_cast<size_t>(threads));
        bool spawned = true;
        try {
            for (int t = 0; t < threads; ++t) {
                const int begin = static_cast<int>(static_cast<int64_t>(count) * t / threads);
                const int end = static_cast<int>(static_cast<int64_t>(count) * (t + 1) / threads);
                pool.emplace_back(work, begin, end);
            }
            used = threads;
        } catch (...) {
            spawned = false;
        }
        for (std::thread& worker : pool) {
            if (worker.joinable()) worker.join();
        }
        if (!spawned) {
            // Thread creation failed: finish the remaining work on the caller.
            work(0, count);
            used = 1;
        }
    } else {
        work(0, count);
    }
    if (abort.load(std::memory_order_relaxed)) return -1;
    if (progress && progress->cancelled.load(std::memory_order_relaxed)) return -1;
    return used;
}

// Default polyhedron centre for a given bond table.
int PickDefaultCenterZ(const Structure& structure, const std::vector<Bond>& bonds) {
    const int atomCount = static_cast<int>(structure.atoms.size());
    if (atomCount <= 0) return 0;
    std::vector<int> coordination(static_cast<size_t>(atomCount), 0);
    for (const Bond& bond : bonds) {
        if (bond.order == 0) continue;
        if (bond.a >= 0 && bond.a < atomCount) ++coordination[static_cast<size_t>(bond.a)];
        if (bond.b >= 0 && bond.b < atomCount && bond.b != bond.a) ++coordination[static_cast<size_t>(bond.b)];
    }
    int bestZ = 0;
    double bestElectronegativity = std::numeric_limits<double>::max();
    int bestCount = 0;
    for (int i = 0; i < atomCount; ++i) {
        const int z = structure.atoms[static_cast<size_t>(i)].z;
        if (z <= 1) continue;  // hydrogen is never a polyhedron centre
        const int value = coordination[static_cast<size_t>(i)];
        if (value < 3 || value > 8) continue;
        double electronegativity = static_cast<double>(GetElement(z).electronegativity);
        if (!(electronegativity > 0.0)) electronegativity = 4.0;
        int elementCount = 0;
        const auto it = structure.elementCounts.find(z);
        if (it != structure.elementCounts.end()) elementCount = it->second;
        const bool better = bestZ == 0 || electronegativity < bestElectronegativity - 1e-6 ||
                            (std::fabs(electronegativity - bestElectronegativity) <= 1e-6 && elementCount > bestCount);
        if (better) {
            bestZ = z;
            bestElectronegativity = electronegativity;
            bestCount = elementCount;
        }
    }
    if (bestZ != 0) return bestZ;
    // Fall back to the most abundant non-hydrogen element.
    int fallbackZ = 0;
    int fallbackCount = 0;
    if (!structure.elementCounts.empty()) {
        for (const auto& entry : structure.elementCounts) {
            if (entry.first <= 1) continue;
            if (entry.second > fallbackCount) {
                fallbackCount = entry.second;
                fallbackZ = entry.first;
            }
        }
    } else {
        std::vector<int> counts(static_cast<size_t>(119), 0);
        for (const Atom& atom : structure.atoms) {
            if (atom.z > 0 && atom.z < 119) ++counts[static_cast<size_t>(atom.z)];
        }
        for (int z = 1; z < 119; ++z) {
            if (z == 1) continue;
            if (counts[static_cast<size_t>(z)] > fallbackCount) {
                fallbackCount = counts[static_cast<size_t>(z)];
                fallbackZ = z;
            }
        }
    }
    return fallbackZ;
}

}  // namespace

// ---------------------------------------------------------------- convex hull
void BuildConvexHull(const std::vector<Vec3>& points, std::vector<uint32_t>& triangles,
                     std::vector<uint32_t>& edges) {
    triangles.clear();
    edges.clear();
    if (points.size() < 4) return;

    // Work in a local, normalised frame: a 1e-6 side test is only meaningful
    // when the coordinates are order one.
    Vec3 centroid(0.0f, 0.0f, 0.0f);
    for (const Vec3& p : points) centroid += p;
    centroid = centroid * (1.0f / static_cast<float>(points.size()));
    float scale = 0.0f;
    for (const Vec3& p : points) scale = std::max(scale, Length(p - centroid));
    if (!(scale > 1e-6f)) return;

    std::vector<Vec3> local;
    std::vector<uint32_t> source;
    local.reserve(points.size());
    source.reserve(points.size());
    constexpr float kMergeSq = 1e-8f;  // 1e-4 of the polyhedron radius
    for (uint32_t i = 0; i < static_cast<uint32_t>(points.size()); ++i) {
        const Vec3 p = (points[i] - centroid) * (1.0f / scale);
        bool duplicate = false;
        for (const Vec3& q : local) {
            if (LengthSq(p - q) <= kMergeSq) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) continue;
        local.push_back(p);
        source.push_back(i);
    }
    const size_t n = local.size();
    if (n < 4) return;

    constexpr float kEps = 1e-6f;
    struct Face {
        Vec3 normal{0.0f, 1.0f, 0.0f};
        float distance = 0.0f;
        std::vector<uint32_t> points;
    };
    std::vector<Face> faces;
    faces.reserve(2 * n);
    bool degenerate = false;
    for (size_t i = 0; i < n; ++i) {
        for (size_t j = i + 1; j < n; ++j) {
            for (size_t k = j + 1; k < n; ++k) {
                Vec3 normal = Cross(local[j] - local[i], local[k] - local[i]);
                const float length = Length(normal);
                if (!(length > 1e-9f)) continue;
                normal = normal / length;
                float distance = Dot(normal, local[i]);
                int above = 0;
                int below = 0;
                for (size_t m = 0; m < n; ++m) {
                    const float side = Dot(normal, local[m]) - distance;
                    if (side > kEps) {
                        ++above;
                    } else if (side < -kEps) {
                        ++below;
                    }
                }
                if (above > 0 && below > 0) continue;         // not a hull plane
                if (above == 0 && below == 0) {               // coplanar input
                    degenerate = true;
                    continue;
                }
                if (above > 0) {  // orient the normal away from the interior
                    normal = -normal;
                    distance = -distance;
                }
                Face* face = nullptr;
                for (Face& candidate : faces) {
                    if (Dot(candidate.normal, normal) > 1.0f - 1e-5f &&
                        std::fabs(candidate.distance - distance) <= 1e-5f) {
                        face = &candidate;
                        break;
                    }
                }
                if (face == nullptr) {
                    faces.push_back(Face{normal, distance, {}});
                    face = &faces.back();
                }
                for (size_t m = 0; m < n; ++m) {
                    if (std::fabs(Dot(normal, local[m]) - distance) > kEps) continue;
                    const uint32_t index = static_cast<uint32_t>(m);
                    if (std::find(face->points.begin(), face->points.end(), index) == face->points.end()) {
                        face->points.push_back(index);
                    }
                }
            }
        }
    }
    if (degenerate || faces.size() < 4) return;

    for (const Face& face : faces) {
        if (face.points.size() < 3) continue;
        Vec3 inPlane = local[face.points[1]] - local[face.points[0]];
        inPlane = Normalize(inPlane);
        if (LengthSq(inPlane) < 1e-12f) continue;
        const Vec3 tangent = Cross(face.normal, inPlane);  // (u, v, n) is right handed
        Vec3 center(0.0f, 0.0f, 0.0f);
        for (uint32_t index : face.points) center += local[index];
        center = center * (1.0f / static_cast<float>(face.points.size()));
        std::vector<HullPoint2D> flat;
        flat.reserve(face.points.size());
        for (uint32_t index : face.points) {
            const Vec3 relative = local[index] - center;
            flat.push_back(HullPoint2D{Dot(relative, inPlane), Dot(relative, tangent), index});
        }
        const std::vector<uint32_t> polygon = ConvexHull2D(std::move(flat));
        if (polygon.size() < 3) continue;
        for (size_t t = 1; t + 1 < polygon.size(); ++t) {
            triangles.push_back(source[polygon[0]]);      // counter-clockwise
            triangles.push_back(source[polygon[t]]);      // seen from outside,
            triangles.push_back(source[polygon[t + 1]]);  // so the normal points out
        }
        for (size_t t = 0; t < polygon.size(); ++t) {
            const uint32_t a = source[polygon[t]];
            const uint32_t b = source[polygon[(t + 1) % polygon.size()]];
            if (a == b) continue;
            const uint32_t lo = std::min(a, b);
            const uint32_t hi = std::max(a, b);
            bool exists = false;
            for (size_t e = 0; e + 1 < edges.size(); e += 2) {
                if (edges[e] == lo && edges[e + 1] == hi) {
                    exists = true;
                    break;
                }
            }
            if (exists) continue;
            edges.push_back(lo);
            edges.push_back(hi);
        }
    }
}

// ---------------------------------------------------------------- public API
const char* SceneStageName(int stage) {
    switch (static_cast<SceneBuildStage>(stage)) {
        case SceneBuildStage::Idle: return "idle";
        case SceneBuildStage::Preparing: return "preparing";
        case SceneBuildStage::Atoms: return "atoms";
        case SceneBuildStage::Bonds: return "bonds";
        case SceneBuildStage::Polyhedra: return "polyhedra";
        case SceneBuildStage::Occlusion: return "occlusion";
        case SceneBuildStage::Finished: return "done";
    }
    return "idle";
}

Vec3 SceneMinimumImageDelta(const Cell& cell, const DVec3& fromCart, const DVec3& toCart) {
    if (!cell.valid) return (toCart - fromCart).F();
    return cell.MinimumImage(fromCart, toCart).F();
}

int DefaultPolyhedronCenterZ(const Structure& structure) {
    return PickDefaultCenterZ(structure, structure.bonds);
}

bool BuildScene(const Structure& structure, const SceneParams& params, SceneModel& out,
                BuildProgress* progress) {
    const Clock::time_point buildStart = Clock::now();
    out = SceneModel{};

    auto storeProgress = [progress](float fraction, SceneBuildStage stage) {
        if (!progress) return;
        progress->fraction.store(fraction, std::memory_order_relaxed);
        progress->stage.store(static_cast<int>(stage), std::memory_order_relaxed);
    };
    auto cancelled = [progress]() {
        return progress && progress->cancelled.load(std::memory_order_relaxed);
    };

    try {
        storeProgress(0.0f, SceneBuildStage::Preparing);

        const int unitAtoms = static_cast<int>(structure.atoms.size());
        if (unitAtoms <= 0) return false;
        if (params.maxAtoms <= 0) return false;

        const Cell& cell = structure.cell;
        const bool lattice = cell.valid && cell.volume > 1e-8;
        int nx = std::max(1, params.supercell.x);
        int ny = std::max(1, params.supercell.y);
        int nz = std::max(1, params.supercell.z);
        if (!lattice) {
            nx = 1;
            ny = 1;
            nz = 1;
        }
        const int atomBudget = params.maxAtoms;
        if (nx > atomBudget || ny > atomBudget || nz > atomBudget) return false;
        // Divide instead of multiplying: a hostile supercell must be rejected
        // without overflowing the 64-bit product.
        int64_t cellCount = 1;
        const int axes[3] = {nx, ny, nz};
        for (int axis = 0; axis < 3; ++axis) {
            const int value = axes[axis];
            if (value > atomBudget || cellCount > static_cast<int64_t>(atomBudget) / value) return false;
            cellCount *= value;
        }
        if (unitAtoms > atomBudget / cellCount) return false;
        const int64_t coreCount64 = cellCount * unitAtoms;
        if (coreCount64 > static_cast<int64_t>(std::numeric_limits<int32_t>::max()) - 16) return false;
        const int coreCount = static_cast<int>(coreCount64);

        // ---------------------------------------------------- unit cell data
        std::vector<DVec3> unitCart(static_cast<size_t>(unitAtoms));
        for (int i = 0; i < unitAtoms; ++i) {
            const Atom& atom = structure.atoms[static_cast<size_t>(i)];
            unitCart[static_cast<size_t>(i)] = lattice ? cell.ToCart(atom.frac) : atom.cart;
        }
        DVec3 blockCenter(0.0, 0.0, 0.0);
        if (lattice) {
            blockCenter = cell.ToCart(DVec3(nx * 0.5, ny * 0.5, nz * 0.5));
        } else {
            DVec3 lo(std::numeric_limits<double>::max(), std::numeric_limits<double>::max(),
                     std::numeric_limits<double>::max());
            DVec3 hi(-std::numeric_limits<double>::max(), -std::numeric_limits<double>::max(),
                     -std::numeric_limits<double>::max());
            for (const DVec3& p : unitCart) {
                lo.x = std::min(lo.x, p.x);
                lo.y = std::min(lo.y, p.y);
                lo.z = std::min(lo.z, p.z);
                hi.x = std::max(hi.x, p.x);
                hi.y = std::max(hi.y, p.y);
                hi.z = std::max(hi.z, p.z);
            }
            blockCenter = (lo + hi) * 0.5;
        }
        const DVec3 av = lattice ? cell.av : DVec3(0.0, 0.0, 0.0);
        const DVec3 bv = lattice ? cell.bv : DVec3(0.0, 0.0, 0.0);
        const DVec3 cv = lattice ? cell.cv : DVec3(0.0, 0.0, 0.0);

        // ---------------------------------------------------- core atoms
        storeProgress(0.02f, SceneBuildStage::Atoms);
        out.atoms.resize(static_cast<size_t>(coreCount));
        auto fillCellRange = [&](int64_t cellBegin, int64_t cellEnd, bool trackProgress) {
            for (int64_t linear = cellBegin; linear < cellEnd; ++linear) {
                const int cx = static_cast<int>(linear % nx);
                const int cy = static_cast<int>((linear / nx) % ny);
                const int cz = static_cast<int>(linear / (static_cast<int64_t>(nx) * ny));
                const DVec3 offset = av * static_cast<double>(cx) + bv * static_cast<double>(cy) +
                                     cv * static_cast<double>(cz);
                const bool cellOnFace =
                    (nx == 1 || cx == 0 || cx == nx - 1) || (ny == 1 || cy == 0 || cy == ny - 1) ||
                    (nz == 1 || cz == 0 || cz == nz - 1);
                size_t index = static_cast<size_t>(linear * unitAtoms);
                for (int s = 0; s < unitAtoms; ++s) {
                    const Atom& atom = structure.atoms[static_cast<size_t>(s)];
                    SceneAtom& target = out.atoms[index];
                    const DVec3 world = unitCart[static_cast<size_t>(s)] + offset - blockCenter;
                    target.pos = Vec3(static_cast<float>(world.x), static_cast<float>(world.y),
                                      static_cast<float>(world.z));
                    target.z = atom.z;
                    target.site = s;
                    target.cell = IVec3(cx, cy, cz);
                    target.occupancy = atom.occupancy;
                    target.ao = 1.0f;
                    uint32_t flags = 0;
                    bool surface = cellOnFace;
                    if (!surface) {
                        const DVec3 copy = atom.frac + DVec3(cx, cy, cz);
                        constexpr double kFaceEps = 1e-6;
                        surface = copy.x <= kFaceEps || copy.x >= nx - kFaceEps ||
                                  copy.y <= kFaceEps || copy.y >= ny - kFaceEps ||
                                  copy.z <= kFaceEps || copy.z >= nz - kFaceEps;
                    }
                    if (surface) flags |= kSceneAtomSurface;
                    if (atom.occupancy < 0.999f && atom.occupancy > 0.001f) {
                        flags |= kSceneAtomDisorderMinor;
                    }
                    target.flags = flags;
                    ++index;
                    if (trackProgress && (index & (kTrackStride - 1)) == 0) {
                        if (cancelled()) return;
                        storeProgress(0.02f + 0.23f * static_cast<float>(
                                                   static_cast<double>(index) / static_cast<double>(coreCount)),
                                      SceneBuildStage::Atoms);
                    }
                }
            }
        };
        const unsigned hwThreads = std::thread::hardware_concurrency();
        const int atomThreads = (coreCount > 16384 && cellCount >= 8)
                                    ? ClampInt(static_cast<int>(hwThreads == 0 ? 2u : hwThreads), 1, 16)
                                    : 1;
        if (atomThreads > 1) {
            std::vector<std::thread> workers;
            workers.reserve(static_cast<size_t>(atomThreads));
            for (int t = 0; t < atomThreads; ++t) {
                const int64_t begin = cellCount * t / atomThreads;
                const int64_t end = cellCount * (t + 1) / atomThreads;
                workers.emplace_back(fillCellRange, begin, end, false);
            }
            for (std::thread& w : workers) {
                if (w.joinable()) w.join();
            }
            if (cancelled()) return false;
            storeProgress(0.25f, SceneBuildStage::Atoms);
        } else {
            fillCellRange(0, cellCount, true);
            if (cancelled()) return false;
        }

        // ---------------------------------------------------- wrapped face copies
        // With boundary images off, atoms sitting on an outer face are also
        // shown on the opposite face. A conventional unit cell then looks like
        // the familiar textbook cell (corners/faces populated) and the periodic
        // bonds can terminate on visible atoms instead of poking out of the box.
        struct WrappedKey {
            int site = 0;
            int64_t qx = 0;
            int64_t qy = 0;
            int64_t qz = 0;
            bool operator==(const WrappedKey& o) const {
                return site == o.site && qx == o.qx && qy == o.qy && qz == o.qz;
            }
        };
        struct WrappedKeyHash {
            size_t operator()(const WrappedKey& k) const noexcept {
                uint64_t h = static_cast<uint64_t>(static_cast<uint32_t>(k.site)) * 0x9E3779B97F4A7C15ull;
                h ^= static_cast<uint64_t>(k.qx) * 0xC2B2AE3D27D4EB4Full;
                h ^= static_cast<uint64_t>(k.qy) * 0x165667B19E3779F9ull;
                h ^= static_cast<uint64_t>(k.qz) * 0x27D4EB2F165667C5ull;
                h ^= h >> 31;
                return static_cast<size_t>(h);
            }
        };
        const auto makeWrappedKey = [](int site, const DVec3& gp) -> WrappedKey {
            return WrappedKey{site, static_cast<int64_t>(std::llround(gp.x * 10000.0)),
                              static_cast<int64_t>(std::llround(gp.y * 10000.0)),
                              static_cast<int64_t>(std::llround(gp.z * 10000.0))};
        };
        std::unordered_map<WrappedKey, int32_t, WrappedKeyHash> wrappedAtomMap;
        bool wrapTruncated = false;
        if (params.completeCell && !params.includeBoundary && lattice) {
            const size_t coreAtoms = out.atoms.size();
            wrappedAtomMap.reserve(coreAtoms * 2 + 64);
            for (size_t i = 0; i < coreAtoms; ++i) {
                const SceneAtom& base = out.atoms[i];
                if (base.site < 0 || static_cast<size_t>(base.site) >= structure.atoms.size()) continue;
                const Atom& atom = structure.atoms[static_cast<size_t>(base.site)];
                const DVec3 g(base.cell.x + atom.frac.x, base.cell.y + atom.frac.y,
                              base.cell.z + atom.frac.z);
                wrappedAtomMap.emplace(makeWrappedKey(base.site, g), static_cast<int32_t>(i));
            }
            const double eps = 1e-6;
            for (size_t i = 0; i < coreAtoms; ++i) {
                if (out.atoms.size() >= static_cast<size_t>(atomBudget)) {
                    wrapTruncated = true;
                    break;
                }
                const SceneAtom base = out.atoms[i];
                if (base.site < 0 || static_cast<size_t>(base.site) >= structure.atoms.size()) continue;
                const Atom& atom = structure.atoms[static_cast<size_t>(base.site)];
                const DVec3 g(base.cell.x + atom.frac.x, base.cell.y + atom.frac.y,
                              base.cell.z + atom.frac.z);
                double options[3][3];
                int cellOpts[3][3];
                int optionCount[3] = {1, 1, 1};
                const double extents[3] = {static_cast<double>(nx), static_cast<double>(ny),
                                           static_cast<double>(nz)};
                const int extentInts[3] = {nx, ny, nz};
                const int baseCell[3] = {base.cell.x, base.cell.y, base.cell.z};
                for (int axis = 0; axis < 3; ++axis) {
                    options[axis][0] = g[axis];
                    cellOpts[axis][0] = baseCell[axis];
                    if (std::fabs(g[axis]) < eps) {
                        options[axis][optionCount[axis]] = extents[axis];
                        cellOpts[axis][optionCount[axis]] = extentInts[axis];
                        ++optionCount[axis];
                    } else if (std::fabs(g[axis] - extents[axis]) < eps) {
                        options[axis][optionCount[axis]] = 0.0;
                        cellOpts[axis][optionCount[axis]] = 0;
                        ++optionCount[axis];
                    }
                }
                for (int ox = 0; ox < optionCount[0]; ++ox) {
                    for (int oy = 0; oy < optionCount[1]; ++oy) {
                        for (int oz = 0; oz < optionCount[2]; ++oz) {
                            if (ox == 0 && oy == 0 && oz == 0) continue;
                            if (out.atoms.size() >= static_cast<size_t>(atomBudget)) {
                                wrapTruncated = true;
                                break;
                            }
                            const DVec3 gp(options[0][ox], options[1][oy], options[2][oz]);
                            const WrappedKey key = makeWrappedKey(base.site, gp);
                            if (wrappedAtomMap.find(key) != wrappedAtomMap.end()) continue;
                            const DVec3 world = cell.ToCart(gp) - blockCenter;
                            const Vec3 pos(static_cast<float>(world.x), static_cast<float>(world.y),
                                           static_cast<float>(world.z));
                            SceneAtom copy;
                            copy.pos = pos;
                            copy.z = base.z;
                            copy.site = base.site;
                            copy.cell = IVec3(cellOpts[0][ox], cellOpts[1][oy], cellOpts[2][oz]);
                            copy.occupancy = base.occupancy;
                            copy.ao = 1.0f;
                            copy.flags = kSceneAtomSurface | kSceneAtomWrap;
                            const int32_t newIdx = static_cast<int32_t>(out.atoms.size());
                            out.atoms.push_back(copy);
                            wrappedAtomMap.emplace(key, newIdx);
                        }
                    }
                }
            }
        }

        // ---------------------------------------------------- bond table
        storeProgress(0.25f, SceneBuildStage::Bonds);
        std::vector<Bond> localBonds;
        const std::vector<Bond>* bondTable = &structure.bonds;
        double bondMs = 0.0;
        if (bondTable->empty()) {
            const Clock::time_point bondStart = Clock::now();
            BondingReport bondReport;
            localBonds = BuildPeriodicBonds(structure, params.bonding, &bondReport);
            bondMs += ElapsedMs(bondStart);
            bondTable = &localBonds;
        }
        {
            const int64_t estimate = static_cast<int64_t>(bondTable->size()) * cellCount;
            out.bonds.reserve(static_cast<size_t>(std::min<int64_t>(estimate, static_cast<int64_t>(kBondLimit))));
        }

        // ---------------------------------------------------- materialise bonds
        const Clock::time_point materialiseStart = Clock::now();
        std::unordered_map<int64_t, int32_t> boundaryAtoms;
        std::unordered_set<uint64_t> wrappedBondPairs;
        const int boundaryBudget = params.includeBoundary ? atomBudget - coreCount : 0;
        int boundaryCount = 0;
        bool truncated = wrapTruncated;
        bool budgetExhausted = !params.includeBoundary;
        if (params.includeBoundary) boundaryAtoms.reserve(4096);
        int processedBonds = 0;
        bool aborted = false;

        const size_t bondCount = bondTable->size();
        for (int cz = 0; cz < nz && !aborted; ++cz) {
            for (int cy = 0; cy < ny && !aborted; ++cy) {
                for (int cx = 0; cx < nx && !aborted; ++cx) {
                    const int64_t cellLinear =
                        (static_cast<int64_t>(cz) * ny + cy) * nx + cx;
                    const int baseIndex = static_cast<int>(cellLinear * unitAtoms);
                    for (size_t b = 0; b < bondCount; ++b) {
                        if (out.bonds.size() >= kBondLimit) {
                            truncated = true;
                            aborted = true;
                            break;
                        }
                        const Bond& bond = (*bondTable)[b];
                        if (bond.a < 0 || bond.a >= unitAtoms || bond.b < 0 || bond.b >= unitAtoms) continue;
                        if (!lattice && (bond.shift.x != 0 || bond.shift.y != 0 || bond.shift.z != 0)) continue;
                        const int cellBX = cx + bond.shift.x;
                        const int cellBY = cy + bond.shift.y;
                        const int cellBZ = cz + bond.shift.z;
                        const bool inside = cellBX >= 0 && cellBX < nx && cellBY >= 0 && cellBY < ny &&
                                            cellBZ >= 0 && cellBZ < nz;
                        const int atomA = baseIndex + bond.a;
                        int atomB = -1;
                        Vec3 posA = out.atoms[static_cast<size_t>(atomA)].pos;
                        Vec3 posB;
                        if (inside) {
                            atomB = static_cast<int>(((static_cast<int64_t>(cellBZ) * ny + cellBY) * nx + cellBX) *
                                                         unitAtoms + bond.b);
                            posB = out.atoms[static_cast<size_t>(atomB)].pos;
                        } else if (params.completeCell && !params.includeBoundary && lattice) {
                            const Atom& source = structure.atoms[static_cast<size_t>(bond.b)];
                            const DVec3 gp(cellBX + source.frac.x, cellBY + source.frac.y,
                                           cellBZ + source.frac.z);
                            const double eps = 1e-5;
                            const bool onClosedBox = gp.x >= -eps && gp.x <= static_cast<double>(nx) + eps &&
                                                     gp.y >= -eps && gp.y <= static_cast<double>(ny) + eps &&
                                                     gp.z >= -eps && gp.z <= static_cast<double>(nz) + eps;
                            const DVec3 world = unitCart[static_cast<size_t>(bond.b)] +
                                                av * static_cast<double>(cellBX) + bv * static_cast<double>(cellBY) +
                                                cv * static_cast<double>(cellBZ) - blockCenter;
                            posB = Vec3(static_cast<float>(world.x), static_cast<float>(world.y),
                                        static_cast<float>(world.z));
                            if (onClosedBox) {
                                const WrappedKey key = makeWrappedKey(bond.b, gp);
                                const auto found = wrappedAtomMap.find(key);
                                if (found != wrappedAtomMap.end()) {
                                    atomB = found->second;
                                } else if (out.atoms.size() < static_cast<size_t>(atomBudget)) {
                                    SceneAtom copy;
                                    copy.pos = posB;
                                    copy.z = source.z;
                                    copy.site = bond.b;
                                    copy.cell = IVec3(cellBX, cellBY, cellBZ);
                                    copy.flags = kSceneAtomSurface | kSceneAtomWrap;
                                    copy.occupancy = source.occupancy;
                                    copy.ao = 1.0f;
                                    atomB = static_cast<int>(out.atoms.size());
                                    out.atoms.push_back(copy);
                                    wrappedAtomMap.emplace(key, atomB);
                                }
                            }
                        } else {
                            const DVec3 world = unitCart[static_cast<size_t>(bond.b)] +
                                                av * static_cast<double>(cellBX) + bv * static_cast<double>(cellBY) +
                                                cv * static_cast<double>(cellBZ) - blockCenter;
                            posB = Vec3(static_cast<float>(world.x), static_cast<float>(world.y),
                                        static_cast<float>(world.z));
                            const int64_t key = BoundaryKey(bond.b, cellBX, cellBY, cellBZ);
                            const auto found = boundaryAtoms.find(key);
                            if (found != boundaryAtoms.end()) {
                                atomB = found->second;
                            } else if (!budgetExhausted && boundaryCount < boundaryBudget) {
                                const Atom& source = structure.atoms[static_cast<size_t>(bond.b)];
                                SceneAtom image;
                                image.pos = posB;
                                image.z = source.z;
                                image.site = bond.b;
                                image.cell = IVec3(cellBX, cellBY, cellBZ);
                                image.flags = kSceneAtomBoundary;
                                image.occupancy = source.occupancy;
                                image.ao = 1.0f;
                                atomB = static_cast<int>(out.atoms.size());
                                out.atoms.push_back(image);
                                boundaryAtoms.emplace(key, atomB);
                                ++boundaryCount;
                            } else if (params.includeBoundary) {
                                budgetExhausted = true;
                                truncated = true;
                            }
                        }
                        if (params.completeCell && !params.includeBoundary && !inside && atomA >= 0 && atomB >= 0) {
                            const uint32_t lo = static_cast<uint32_t>(std::min(atomA, atomB));
                            const uint32_t hi = static_cast<uint32_t>(std::max(atomA, atomB));
                            const uint64_t pairKey = (static_cast<uint64_t>(lo) << 32) | hi;
                            if (!wrappedBondPairs.insert(pairKey).second) continue;
                        }
                        SceneBond sceneBond;
                        sceneBond.a = posA;
                        sceneBond.b = posB;
                        sceneBond.atomA = atomA;
                        sceneBond.atomB = atomB;
                        sceneBond.za = structure.atoms[static_cast<size_t>(bond.a)].z;
                        sceneBond.zb = structure.atoms[static_cast<size_t>(bond.b)].z;
                        sceneBond.length = bond.length > 0.0f ? bond.length : Length(posB - posA);
                        sceneBond.order = bond.order;
                        sceneBond.flags = bond.flags;
                        // A bond that ends on a boundary image is faded by the
                        // renderer exactly like that image, so the faint outer
                        // shell stays visually consistent.
                        if (!inside && params.includeBoundary && atomB >= 0) {
                            sceneBond.flags |= kBondFlagImage;
                        }
                        out.bonds.push_back(sceneBond);
                        ++processedBonds;
                        if ((processedBonds & (kTrackStride - 1)) == 0) {
                            if (cancelled()) return false;
                            const double done = static_cast<double>(cellLinear) + 1.0;
                            storeProgress(0.25f + 0.30f * static_cast<float>(done / static_cast<double>(cellCount)),
                                          SceneBuildStage::Bonds);
                        }
                    }
                }
            }
        }
        bondMs += ElapsedMs(materialiseStart);
        if (aborted && out.bonds.size() >= kBondLimit) truncated = true;
        if (cancelled()) return false;
        const int boundaryTotal = static_cast<int>(std::count_if(
            out.atoms.begin(), out.atoms.end(), [](const SceneAtom& atom) {
                return (atom.flags & kSceneAtomBoundary) != 0;
            }));

        // ---------------------------------------------------- polyhedra
        double polyMs = 0.0;
        bool polyhedraLimited = false;
        if (params.buildPolyhedra && params.maxPolyhedra > 0 && !out.bonds.empty()) {
            const Clock::time_point polyStart = Clock::now();
            storeProgress(0.55f, SceneBuildStage::Polyhedra);
            const int centerZ = params.polyhedronCenterZ != 0 ? params.polyhedronCenterZ
                                                              : PickDefaultCenterZ(structure, *bondTable);
            if (centerZ != 0) {
                const size_t atomTotal = out.atoms.size();
                std::vector<int> centerSlot(atomTotal, -1);
                std::vector<int> centers;
                centers.reserve(static_cast<size_t>(std::min<size_t>(atomTotal, static_cast<size_t>(params.maxPolyhedra))));
                for (int i = 0; i < coreCount; ++i) {
                    if ((i & 8191) == 0 && cancelled()) return false;
                    if (out.atoms[static_cast<size_t>(i)].z != centerZ) continue;
                    if ((out.atoms[static_cast<size_t>(i)].flags & kSceneAtomWrap) != 0) continue;
                    if (static_cast<int>(centers.size()) >= params.maxPolyhedra) {
                        polyhedraLimited = true;
                        break;
                    }
                    centerSlot[static_cast<size_t>(i)] = static_cast<int>(centers.size());
                    centers.push_back(i);
                }
                if (!centers.empty()) {
                    struct Ligand {
                        Vec3 pos;
                        int atom = -1;
                        int z = 0;
                    };
                    std::vector<std::vector<Ligand>> shells(centers.size());
                    int accumulated = 0;
                    for (const SceneBond& sceneBond : out.bonds) {
                        if ((++accumulated & 65535) == 0 && cancelled()) return false;
                        if (sceneBond.order == 0) continue;
                        if (sceneBond.atomA >= 0) {
                            const int slot = centerSlot[static_cast<size_t>(sceneBond.atomA)];
                            if (slot >= 0) {
                                shells[static_cast<size_t>(slot)].push_back(
                                    Ligand{sceneBond.b, sceneBond.atomB, sceneBond.zb});
                            }
                        }
                        if (sceneBond.atomB >= 0) {
                            const int slot = centerSlot[static_cast<size_t>(sceneBond.atomB)];
                            if (slot >= 0) {
                                shells[static_cast<size_t>(slot)].push_back(
                                    Ligand{sceneBond.a, sceneBond.atomA, sceneBond.za});
                            }
                        }
                    }

                    // A bond is only emitted once per a-cell, so an atom that
                    // is always the b-endpoint of every stored bond has an
                    // empty materialised shell (1x1x1 diamond is the classic
                    // case). For those centres the periodic table itself is
                    // used, which keeps their coordination polyhedra complete.
                    std::vector<int> siteStart;
                    std::vector<int> siteBonds;
                    std::vector<int> sitePeriodicDegree(static_cast<size_t>(unitAtoms), 0);
                    const size_t tableBonds = bondTable->size();
                    siteStart.assign(static_cast<size_t>(unitAtoms) + 1, 0);
                    for (size_t b = 0; b < tableBonds; ++b) {
                        const Bond& bond = (*bondTable)[b];
                        if (bond.order == 0) continue;
                        if (bond.a < 0 || bond.a >= unitAtoms || bond.b < 0 || bond.b >= unitAtoms) continue;
                        ++siteStart[static_cast<size_t>(bond.a) + 1];
                        ++sitePeriodicDegree[static_cast<size_t>(bond.a)];
                        if (bond.b != bond.a) {
                            ++siteStart[static_cast<size_t>(bond.b) + 1];
                            ++sitePeriodicDegree[static_cast<size_t>(bond.b)];
                        } else {
                            ++sitePeriodicDegree[static_cast<size_t>(bond.a)];
                        }
                    }
                    for (int i = 0; i < unitAtoms; ++i) {
                        siteStart[static_cast<size_t>(i) + 1] += siteStart[static_cast<size_t>(i)];
                    }
                    siteBonds.resize(static_cast<size_t>(siteStart[static_cast<size_t>(unitAtoms)]));
                    {
                        std::vector<int> cursor(siteStart.begin(), siteStart.end() - 1);
                        for (size_t b = 0; b < tableBonds; ++b) {
                            const Bond& bond = (*bondTable)[b];
                            if (bond.order == 0) continue;
                            if (bond.a < 0 || bond.a >= unitAtoms || bond.b < 0 || bond.b >= unitAtoms) continue;
                            siteBonds[static_cast<size_t>(cursor[static_cast<size_t>(bond.a)]++)] = static_cast<int>(b);
                            if (bond.b != bond.a) {
                                siteBonds[static_cast<size_t>(cursor[static_cast<size_t>(bond.b)]++)] = static_cast<int>(b);
                            }
                        }
                    }

                    out.polyhedra.reserve(centers.size());
                    std::vector<Ligand> unique;
                    std::vector<Vec3> vertices;
                    for (size_t c = 0; c < centers.size(); ++c) {
                        if (cancelled()) return false;
                        const int centerIndex = centers[c];
                        const SceneAtom& centerAtom = out.atoms[static_cast<size_t>(centerIndex)];
                        const Vec3 center = centerAtom.pos;
                        unique.clear();
                        auto pushUnique = [&](const Ligand& ligand) {
                            for (const Ligand& kept : unique) {
                                if (LengthSq(kept.pos - ligand.pos) <= kLigandDedupSq) return;
                            }
                            unique.push_back(ligand);
                        };
                        for (const Ligand& ligand : shells[c]) pushUnique(ligand);

                        const int site = centerAtom.site;
                        const size_t expectedDegree =
                            (site >= 0 && site < unitAtoms)
                                ? static_cast<size_t>(std::max(3, sitePeriodicDegree[static_cast<size_t>(site)]))
                                : 3u;
                        if (unique.size() < expectedDegree) {
                            if (site >= 0 && site < unitAtoms) {
                                const DVec3 centerOffset = av * static_cast<double>(centerAtom.cell.x) +
                                                           bv * static_cast<double>(centerAtom.cell.y) +
                                                           cv * static_cast<double>(centerAtom.cell.z);
                                auto lookupDisplayed = [&](int partnerSite, int sx, int sy, int sz) -> int {
                                    const int cx = centerAtom.cell.x + sx;
                                    const int cy = centerAtom.cell.y + sy;
                                    const int cz = centerAtom.cell.z + sz;
                                    if (cx >= 0 && cx < nx && cy >= 0 && cy < ny && cz >= 0 && cz < nz) {
                                        return static_cast<int>(((static_cast<int64_t>(cz) * ny + cy) * nx + cx) *
                                                                    unitAtoms + partnerSite);
                                    }
                                    const auto found = boundaryAtoms.find(BoundaryKey(partnerSite, cx, cy, cz));
                                    return found != boundaryAtoms.end() ? found->second : -1;
                                };
                                auto pushPeriodic = [&](int partnerSite, int shiftX, int shiftY, int shiftZ,
                                                        bool negative) {
                                    const double sx = negative ? -shiftX : shiftX;
                                    const double sy = negative ? -shiftY : shiftY;
                                    const double sz = negative ? -shiftZ : shiftZ;
                                    const DVec3 world = unitCart[static_cast<size_t>(partnerSite)] + centerOffset +
                                                        av * sx + bv * sy + cv * sz - blockCenter;
                                    Ligand ligand;
                                    ligand.pos = Vec3(static_cast<float>(world.x), static_cast<float>(world.y),
                                                      static_cast<float>(world.z));
                                    ligand.atom = lookupDisplayed(partnerSite, static_cast<int>(sx),
                                                                  static_cast<int>(sy), static_cast<int>(sz));
                                    ligand.z = structure.atoms[static_cast<size_t>(partnerSite)].z;
                                    pushUnique(ligand);
                                };
                                const int begin = siteStart[static_cast<size_t>(site)];
                                const int end = siteStart[static_cast<size_t>(site) + 1];
                                for (int slot = begin; slot < end; ++slot) {
                                    const Bond& bond = (*bondTable)[static_cast<size_t>(siteBonds[static_cast<size_t>(slot)])];
                                    if (bond.a == bond.b) {
                                        pushPeriodic(bond.b, bond.shift.x, bond.shift.y, bond.shift.z, false);
                                        pushPeriodic(bond.b, bond.shift.x, bond.shift.y, bond.shift.z, true);
                                    } else if (bond.a == site) {
                                        pushPeriodic(bond.b, bond.shift.x, bond.shift.y, bond.shift.z, false);
                                    } else {
                                        pushPeriodic(bond.a, bond.shift.x, bond.shift.y, bond.shift.z, true);
                                    }
                                }
                            }
                        }
                        if (unique.size() < 3) continue;
                        if (unique.size() > 24) {
                            std::partial_sort(unique.begin(), unique.begin() + 24, unique.end(),
                                              [&](const Ligand& lhs, const Ligand& rhs) {
                                                  return LengthSq(lhs.pos - center) < LengthSq(rhs.pos - center);
                                              });
                            unique.resize(24);
                        }
                        vertices.clear();
                        vertices.reserve(unique.size());
                        for (const Ligand& ligand : unique) vertices.push_back(ligand.pos);
                        std::vector<uint32_t> triangles;
                        std::vector<uint32_t> hullEdges;
                        BuildConvexHull(vertices, triangles, hullEdges);
                        if (triangles.empty() || hullEdges.empty()) continue;
                        ScenePolyhedron polyhedron;
                        polyhedron.centerAtom = centerIndex;
                        polyhedron.centerZ = centerZ;
                        polyhedron.center = center;
                        polyhedron.ligandAtoms.reserve(unique.size());
                        for (const Ligand& ligand : unique) polyhedron.ligandAtoms.push_back(ligand.atom);
                        polyhedron.vertices = vertices;
                        polyhedron.faces = std::move(triangles);
                        polyhedron.edges = std::move(hullEdges);
                        out.polyhedra.push_back(std::move(polyhedron));
                        if (((c + 1) & 255u) == 0) {
                            storeProgress(0.55f + 0.20f * static_cast<float>(
                                                       static_cast<double>(c + 1) / static_cast<double>(centers.size())),
                                          SceneBuildStage::Polyhedra);
                        }
                    }
                }
            }
            polyMs = ElapsedMs(polyStart);
        }

        // ---------------------------------------------------- ambient occlusion
        int threadsUsed = 1;
        if (params.computeAmbientOcclusion && !out.atoms.empty()) {
            storeProgress(0.75f, SceneBuildStage::Occlusion);
            const int workers = BakeAmbientOcclusion(out.atoms, params.aoRadius, progress);
            if (workers < 0) return false;
            threadsUsed = workers;
        }

        // ---------------------------------------------------- bounds & stats
        for (const SceneAtom& atom : out.atoms) out.bounds.Expand(atom.pos);
        if (!out.bounds.Valid()) {
            out.bounds.Reset();
            out.bounds.Expand(Vec3(0.0f, 0.0f, 0.0f));
        }
        out.center = out.bounds.Center();
        float radius = 0.0f;
        for (const SceneAtom& atom : out.atoms) radius = std::max(radius, Length(atom.pos - out.center));
        if (!(radius > 1e-4f)) radius = std::max(1.0f, out.bounds.Radius());
        out.radius = radius;

        out.stats.atoms = static_cast<int>(out.atoms.size());
        out.stats.boundaryAtoms = boundaryTotal;
        out.stats.bonds = static_cast<int>(out.bonds.size());
        out.stats.polyhedra = static_cast<int>(out.polyhedra.size());
        out.stats.supercellX = nx;
        out.stats.supercellY = ny;
        out.stats.supercellZ = nz;
        out.stats.completeCell = params.completeCell;
        out.stats.unitCellAtoms = unitAtoms;
        out.stats.unitCellBonds = static_cast<int>(bondTable->size());
        out.stats.truncated = truncated;
        out.stats.polyhedraLimited = polyhedraLimited;
        out.stats.bondMs = bondMs;
        out.stats.polyMs = polyMs;
        out.stats.buildMs = ElapsedMs(buildStart);
        out.stats.threadsUsed = threadsUsed;

        storeProgress(1.0f, SceneBuildStage::Finished);
        return true;
    } catch (...) {
        return false;
    }
}

}  // namespace cx
