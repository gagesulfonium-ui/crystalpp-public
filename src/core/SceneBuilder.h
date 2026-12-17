// crystal++ 鈥?asynchronous display-scene construction.
//
// A Structure is the scientific unit cell. A SceneModel is everything the
// renderer draws: supercell atoms, boundary images, materialized bonds,
// coordination polyhedra, bounds and statistics. Building a scene is
// CPU-heavy for large supercells, so it always runs on the worker pool.
#pragma once

#include "Bonding.h"
#include "Cell.h"
#include "Structure.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace cx {

enum SceneAtomFlags : uint32_t {
    kSceneAtomBoundary = 1u << 0,   // sits outside the primary supercell
    kSceneAtomSurface = 1u << 1,    // on an outer supercell face
    kSceneAtomDisorderMinor = 1u << 2,
    kSceneAtomWrap = 1u << 3,       // display copy on the opposite outer face
};

struct SceneAtom {
    Vec3 pos;          // world space (脜), already centred on the scene
    int z = 0;
    int site = 0;      // source unit-cell atom index
    IVec3 cell{0, 0, 0};  // supercell lattice index (may be -1 or N for boundary)
    uint32_t flags = 0;
    float occupancy = 1.0f;
    float ao = 1.0f;   // baked ambient occlusion from neighbouring atoms
};

struct SceneBond {
    Vec3 a, b;
    int atomA = -1, atomB = -1;
    int za = 0, zb = 0;
    float length = 0.0f;
    uint8_t order = 1;
    uint8_t flags = 0;
};

struct ScenePolyhedron {
    int centerAtom = -1;
    int centerZ = 0;
    Vec3 center;
    std::vector<int> ligandAtoms;
    std::vector<Vec3> vertices;   // ligand positions (hull source)
    std::vector<uint32_t> faces;  // triangle indices into vertices
    std::vector<uint32_t> edges;  // index pairs into vertices
};

struct SceneStats {
    int atoms = 0;
    int boundaryAtoms = 0;
    int bonds = 0;
    int polyhedra = 0;
    int supercellX = 1, supercellY = 1, supercellZ = 1;
    int unitCellAtoms = 0;
    int unitCellBonds = 0;
    bool completeCell = true;
    bool truncated = false;
    bool polyhedraLimited = false;
    double buildMs = 0.0;
    double bondMs = 0.0;
    double polyMs = 0.0;
    int threadsUsed = 1;
};

struct SceneModel {
    std::vector<SceneAtom> atoms;
    std::vector<SceneBond> bonds;
    std::vector<ScenePolyhedron> polyhedra;
    Aabb bounds;
    Vec3 center{0, 0, 0};
    float radius = 1.0f;
    SceneStats stats;
};

struct SceneParams {
    IVec3 supercell{1, 1, 1};
    // When true, atoms bonded to the supercell across its faces are added as
    // faint "boundary" atoms so every drawn bond ends on a visible atom and
    // coordination shells are complete at the edges.
    bool includeBoundary = false;
    // When true (and includeBoundary is false), periodic copies of atoms on
    // the outer faces are folded back onto the opposite faces. This completes
    // the displayed unit-cell boundary without adding atoms outside the box.
    bool completeCell = true;
    BondingOptions bonding;
    bool buildPolyhedra = true;
    int polyhedronCenterZ = 0;      // 0 = auto (least electronegative element)
    int maxPolyhedra = 4000;
    int maxAtoms = 250000;
    bool computeAmbientOcclusion = true;
    float aoRadius = 4.2f;          // 脜
};

struct BuildProgress {
    std::atomic<float> fraction{0.0f};
    std::atomic<int> stage{0};       // see SceneBuildStage
    std::atomic<bool> cancelled{false};

    void Reset() {
        fraction.store(0.0f);
        stage.store(0);
        cancelled.store(false);
    }
};

enum class SceneBuildStage : int {
    Idle = 0,
    Preparing = 1,
    Atoms = 2,
    Bonds = 3,
    Polyhedra = 4,
    Occlusion = 5,
    Finished = 6,
};

const char* SceneStageName(int stage);

// Synchronous builder; call through ScenePipeline for the async path.
bool BuildScene(const Structure& structure, const SceneParams& params, SceneModel& out,
                BuildProgress* progress = nullptr);

// Picks the default polyhedron centre element (least electronegative non-H
// element present) for a structure.
int DefaultPolyhedronCenterZ(const Structure& structure);

// Minimum image displacement used by the scene builder; exposed for picking.
Vec3 SceneMinimumImageDelta(const Cell& cell, const DVec3& fromCart, const DVec3& toCart);

// Builds a convex hull from up to ~24 points. Returns triangle indices (CCW when
// seen from outside) and unique apex edge pairs. Used for coordination
// polyhedra.
void BuildConvexHull(const std::vector<Vec3>& points, std::vector<uint32_t>& triangles,
                     std::vector<uint32_t>& edges);

}  // namespace cx

