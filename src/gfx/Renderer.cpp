#include "gfx/Renderer.h"

#include "core/ElementTable.h"
#include "core/Text.h"
#include "platform/Png.h"

#include <algorithm>
#include <fstream>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

namespace cx::gfx {

namespace {

#ifndef GL_UNIFORM_BUFFER
#define GL_UNIFORM_BUFFER 0x8A11
#endif
#ifndef GL_MAX_SAMPLES
#define GL_MAX_SAMPLES 0x8D57
#endif
#ifndef GL_MAX_TEXTURE_SIZE
#define GL_MAX_TEXTURE_SIZE 0x0D33
#endif
#ifndef GL_UNSIGNED_INT
#define GL_UNSIGNED_INT 0x1405
#endif

const float kCornerQuad[8] = {-1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f};

float HashSeed(uint32_t x) {
    x ^= x >> 17;
    x *= 0xed5ad4bbu;
    x ^= x >> 11;
    x *= 0xac4c1b51u;
    x ^= x >> 15;
    return static_cast<float>(x & 0xFFFFFF) / static_cast<float>(0xFFFFFF);
}

const ElementStyle& StyleFor(const std::array<ElementStyle, 119>& styles, int z) {
    const int index = (z >= 0 && z < 119) ? z : 0;
    return styles[static_cast<size_t>(index)];
}

}  // namespace

// ---------------------------------------------------------------------- init
bool Renderer::Initialize(gl::Context* context, const std::filesystem::path& shaderDirectory,
                          std::string* error) {
    context_ = context;
    shaders_.SetAssetDirectory(shaderDirectory);
    for (int z = 0; z <= 118; ++z) {
        const ElementInfo& element = GetElement(z);
        ElementStyle style;
        style.color = Color::FromRgbaPacked(element.cpkColor);
        style.radiusScale = 1.0f;
        elementStyles_[static_cast<size_t>(z)] = style;
    }

    struct ProgramDef {
        const char* name;
        const char* vertex;
        const char* fragment;
    };
    const ProgramDef programs[] = {
        {"gem", "gem.vert", "gem.frag"},
        {"bond", "bond.vert", "bond.frag"},
        {"line", "line.vert", "line.frag"},
        {"poly", "poly.vert", "poly.frag"},
        {"plane", "plane.vert", "plane.frag"},
        {"background", "fullscreen.vert", "background.frag"},
        {"bloom_down", "fullscreen.vert", "bloom_down.frag"},
        {"bloom_up", "fullscreen.vert", "bloom_up.frag"},
        {"ssao", "fullscreen.vert", "ssao.frag"},
        {"ao_blur", "fullscreen.vert", "ao_blur.frag"},
        {"composite", "fullscreen.vert", "composite.frag"},
        {"blit", "fullscreen.vert", "blit.frag"},
    };
    for (const auto& def : programs) {
        std::string shaderError;
        if (!shaders_.Load(def.name, def.vertex, def.fragment, std::string(), &shaderError)) {
            shaderError_ = shaderError;
            if (error) *error = shaderError;
            return false;
        }
    }

    cornerBuffer_.Create();
    cornerBuffer_.Upload(kCornerQuad, sizeof(kCornerQuad), GL_STATIC_DRAW);
    SetupAtomVAO();
    SetupBondVAO();
    SetupLineVAO();
    SetupPolyVAO();
    SetupPlaneVAO();
    SetupFullscreenVAO();

    materialUBO_.Create();
    materialUBO_.Upload(materials_.data(), sizeof(GpuElement) * materials_.size(), GL_DYNAMIC_DRAW);
    gl::api.BindBufferBase(GL_UNIFORM_BUFFER, 0, materialUBO_.id());

    const unsigned char white[4] = {255, 255, 255, 255};
    const unsigned char black[4] = {0, 0, 0, 255};
    whiteTexture_.Create(1, 1, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, white, false);
    blackTexture_.Create(1, 1, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, black, false);

    sceneTimer_.Create();
    postTimer_.Create();
    GLint maxSamples = 1;
    glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
    maxSamples_ = std::max(1, static_cast<int>(maxSamples));
    UploadMaterials();
    initialized_ = true;
    glEnable(GL_MULTISAMPLE);
    width_ = 1;
    height_ = 1;
    return true;
}

void Renderer::Shutdown() {
    if (!initialized_) return;
    DestroyTargets();
    atomBuffer_.Destroy();
    atomVAO_.Destroy();
    boundaryBuffer_.Destroy();
    boundaryVAO_.Destroy();
    bondBuffer_.Destroy();
    bondVAO_.Destroy();
    lineBuffer_.Destroy();
    lineVAO_.Destroy();
    overlayLineBuffer_.Destroy();
    overlayLineVAO_.Destroy();
    polyBuffer_.Destroy();
    polyVAO_.Destroy();
    planeBuffer_.Destroy();
    planeVAO_.Destroy();
    fullscreenVAO_.Destroy();
    cornerBuffer_.Destroy();
    cornerQuadVAO_.Destroy();
    materialUBO_.Destroy();
    whiteTexture_.Destroy();
    blackTexture_.Destroy();
    sceneTimer_.Destroy();
    postTimer_.Destroy();
    initialized_ = false;
}

void Renderer::SetupFullscreenVAO() { fullscreenVAO_.Create(); }

void Renderer::SetupAtomVAO() {
    atomVAO_.Create();
    boundaryVAO_.Create();
    for (gl::VertexArray* vao : {&atomVAO_, &boundaryVAO_}) {
        gl::Buffer* buffer = (vao == &atomVAO_) ? &atomBuffer_ : &boundaryBuffer_;
        buffer->Create();
        gl::api.BindVertexArray(vao->id());
        gl::api.BindBuffer(GL_ARRAY_BUFFER, cornerBuffer_.id());
        gl::api.EnableVertexAttribArray(0);
        gl::api.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
        gl::api.VertexAttribDivisor(0, 0);
        gl::api.BindBuffer(GL_ARRAY_BUFFER, buffer->id());
        const GLsizei stride = sizeof(AtomInstance);
        gl::api.EnableVertexAttribArray(1);
        gl::api.VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(AtomInstance, position)));
        gl::api.VertexAttribDivisor(1, 1);
        gl::api.EnableVertexAttribArray(2);
        gl::api.VertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(AtomInstance, radius)));
        gl::api.VertexAttribDivisor(2, 1);
        gl::api.EnableVertexAttribArray(3);
        gl::api.VertexAttribIPointer(3, 1, GL_UNSIGNED_INT, stride, reinterpret_cast<void*>(offsetof(AtomInstance, z)));
        gl::api.VertexAttribDivisor(3, 1);
        gl::api.EnableVertexAttribArray(4);
        gl::api.VertexAttribIPointer(4, 1, GL_UNSIGNED_INT, stride, reinterpret_cast<void*>(offsetof(AtomInstance, flags)));
        gl::api.VertexAttribDivisor(4, 1);
        gl::api.EnableVertexAttribArray(5);
        gl::api.VertexAttribPointer(5, 1, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(AtomInstance, ao)));
        gl::api.VertexAttribDivisor(5, 1);
        gl::api.EnableVertexAttribArray(6);
        gl::api.VertexAttribPointer(6, 1, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(AtomInstance, seed)));
        gl::api.VertexAttribDivisor(6, 1);
    }
    gl::api.BindVertexArray(0);
}

void Renderer::SetupBondVAO() {
    bondBuffer_.Create();
    bondVAO_.Create();
    gl::api.BindVertexArray(bondVAO_.id());
    gl::api.BindBuffer(GL_ARRAY_BUFFER, cornerBuffer_.id());
    gl::api.EnableVertexAttribArray(0);
    gl::api.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
    gl::api.VertexAttribDivisor(0, 0);
    gl::api.BindBuffer(GL_ARRAY_BUFFER, bondBuffer_.id());
    const GLsizei stride = sizeof(BondInstance);
    gl::api.EnableVertexAttribArray(1);
    gl::api.VertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(BondInstance, a)));
    gl::api.VertexAttribDivisor(1, 1);
    gl::api.EnableVertexAttribArray(2);
    gl::api.VertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(BondInstance, b)));
    gl::api.VertexAttribDivisor(2, 1);
    gl::api.EnableVertexAttribArray(3);
    gl::api.VertexAttribIPointer(3, 4, GL_UNSIGNED_INT, stride, reinterpret_cast<void*>(offsetof(BondInstance, zaIndex)));
    gl::api.VertexAttribDivisor(3, 1);
    gl::api.BindVertexArray(0);
}

void Renderer::SetupLineVAO() {
    lineBuffer_.Create();
    overlayLineBuffer_.Create();
    lineVAO_.Create();
    overlayLineVAO_.Create();
    for (gl::VertexArray* vao : {&lineVAO_, &overlayLineVAO_}) {
        gl::Buffer* buffer = (vao == &lineVAO_) ? &lineBuffer_ : &overlayLineBuffer_;
        gl::api.BindVertexArray(vao->id());
        gl::api.BindBuffer(GL_ARRAY_BUFFER, cornerBuffer_.id());
        gl::api.EnableVertexAttribArray(0);
        gl::api.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
        gl::api.VertexAttribDivisor(0, 0);
        gl::api.BindBuffer(GL_ARRAY_BUFFER, buffer->id());
        const GLsizei stride = sizeof(LineInstance);
        gl::api.EnableVertexAttribArray(1);
        gl::api.VertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(LineInstance, a)));
        gl::api.VertexAttribDivisor(1, 1);
        gl::api.EnableVertexAttribArray(2);
        gl::api.VertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(LineInstance, b)));
        gl::api.VertexAttribDivisor(2, 1);
        gl::api.EnableVertexAttribArray(3);
        gl::api.VertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(LineInstance, colorA)));
        gl::api.VertexAttribDivisor(3, 1);
        gl::api.EnableVertexAttribArray(4);
        gl::api.VertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(LineInstance, colorB)));
        gl::api.VertexAttribDivisor(4, 1);
        gl::api.EnableVertexAttribArray(5);
        gl::api.VertexAttribIPointer(5, 4, GL_UNSIGNED_INT, stride, reinterpret_cast<void*>(offsetof(LineInstance, flags)));
        gl::api.VertexAttribDivisor(5, 1);
    }
    gl::api.BindVertexArray(0);
}

void Renderer::SetupPolyVAO() {
    polyBuffer_.Create();
    polyVAO_.Create();
    gl::api.BindVertexArray(polyVAO_.id());
    gl::api.BindBuffer(GL_ARRAY_BUFFER, polyBuffer_.id());
    const GLsizei stride = sizeof(PolyVertex);
    gl::api.EnableVertexAttribArray(0);
    gl::api.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(PolyVertex, position)));
    gl::api.EnableVertexAttribArray(1);
    gl::api.VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(PolyVertex, normal)));
    gl::api.EnableVertexAttribArray(2);
    gl::api.VertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(PolyVertex, centerZ)));
    gl::api.BindVertexArray(0);
}

void Renderer::SetupPlaneVAO() {
    planeBuffer_.Create();
    planeVAO_.Create();
    gl::api.BindVertexArray(planeVAO_.id());
    gl::api.BindBuffer(GL_ARRAY_BUFFER, planeBuffer_.id());
    const GLsizei stride = sizeof(PlaneVertex);
    gl::api.EnableVertexAttribArray(0);
    gl::api.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(PlaneVertex, position)));
    gl::api.EnableVertexAttribArray(1);
    gl::api.VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(PlaneVertex, normal)));
    gl::api.EnableVertexAttribArray(2);
    gl::api.VertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(offsetof(PlaneVertex, color)));
    gl::api.BindVertexArray(0);
}

// ---------------------------------------------------------------------- scene
void Renderer::SetScene(SceneModel scene, const Cell* cell) {
    topologyTrace_.clear();
    topologyTraceLoop_ = false;
    topologySegments_.clear();
    scene_ = std::move(scene);
    hasScene_ = !scene_.atoms.empty();
    cellValid_ = cell != nullptr && cell->valid;
    if (cellValid_) cell_ = *cell;
    supercell_ = IVec3(scene_.stats.supercellX, scene_.stats.supercellY, scene_.stats.supercellZ);
    sceneCenter_ = scene_.center;
    sceneRadius_ = std::max(1.0f, scene_.radius);
    if (cellValid_) {
        blockCenter_ = cell_.ToCart(DVec3(supercell_.x * 0.5, supercell_.y * 0.5, supercell_.z * 0.5)).F();
    } else {
        blockCenter_ = Vec3(0, 0, 0);
    }
    ComputeFloor();

    atomInstances_.clear();
    boundaryInstances_.clear();
    bondInstances_.clear();
    polyVertices_.clear();
    sceneGroup_.assign(scene_.atoms.size(), 0);
    sceneInstanceIndex_.assign(scene_.atoms.size(), -1);
    atomFlags_.assign(scene_.atoms.size(), 0);

    // With coordination polyhedra on, the central cation is represented by the
    // translucent solid itself; keeping its sphere would hide the faces.
    polyCenterMask_.assign(scene_.atoms.size(), 0);
    if (!scene_.polyhedra.empty()) {
        for (const ScenePolyhedron& poly : scene_.polyhedra) {
            if (poly.centerAtom >= 0 && poly.centerAtom < static_cast<int>(polyCenterMask_.size())) {
                polyCenterMask_[static_cast<size_t>(poly.centerAtom)] = 1;
            }
        }
    }

    // Element radius multipliers for the current display style.
    for (size_t i = 0; i < scene_.atoms.size(); ++i) {
        const SceneAtom& atom = scene_.atoms[i];
        AtomInstance instance;
        instance.position = atom.pos;
        instance.radius = ComputeAtomRadius(atom);
        instance.z = static_cast<uint32_t>(std::max(0, atom.z));
        instance.flags = 0;
        instance.ao = atom.ao;
        instance.seed = HashSeed(static_cast<uint32_t>(i * 2654435761u + 17));
        if (polyCenterMask_[i] != 0) instance.radius *= 0.02f;
        const bool boundary = (atom.flags & kSceneAtomBoundary) != 0;
        if (boundary) {
            instance.flags |= kAtomFlagBoundary;
            sceneGroup_[i] = 1;
            sceneInstanceIndex_[i] = static_cast<int>(boundaryInstances_.size());
            boundaryInstances_.push_back(instance);
        } else {
            sceneGroup_[i] = 0;
            sceneInstanceIndex_[i] = static_cast<int>(atomInstances_.size());
            atomInstances_.push_back(instance);
        }
        atomFlags_[i] = instance.flags;
    }
    atomInstanceCount_ = static_cast<int>(atomInstances_.size());
    boundaryInstanceCount_ = static_cast<int>(boundaryInstances_.size());

    // When boundary images are hidden, bonds are cut at the faces of the cell
    // block. Clipping in fractional space keeps triclinic cells exact.
    const bool clipBondsToCell = cellValid_ && scene_.stats.boundaryAtoms == 0;
    DVec3 fracOffset{0.0, 0.0, 0.0};
    if (clipBondsToCell) {
        fracOffset = cell_.toFrac * DVec3(blockCenter_.x, blockCenter_.y, blockCenter_.z);
    }
    bondInstances_.reserve(scene_.bonds.size());
    for (const SceneBond& bond : scene_.bonds) {
        BondInstance instance;
        instance.a = bond.a;
        instance.b = bond.b;
        if (clipBondsToCell) {
            const DVec3 fa = cell_.toFrac * DVec3(bond.a.x, bond.a.y, bond.a.z) + fracOffset;
            const DVec3 fb = cell_.toFrac * DVec3(bond.b.x, bond.b.y, bond.b.z) + fracOffset;
            const double lo[3] = {0.0, 0.0, 0.0};
            const double hi[3] = {static_cast<double>(supercell_.x), static_cast<double>(supercell_.y),
                                  static_cast<double>(supercell_.z)};
            const double fa3[3] = {fa.x, fa.y, fa.z};
            const double d3[3] = {fb.x - fa.x, fb.y - fa.y, fb.z - fa.z};
            double t0 = 0.0;
            double t1 = 1.0;
            bool keep = true;
            for (int axis = 0; axis < 3 && keep; ++axis) {
                if (std::fabs(d3[axis]) < 1e-9) {
                    if (fa3[axis] < lo[axis] || fa3[axis] > hi[axis]) keep = false;
                } else {
                    double ta = (lo[axis] - fa3[axis]) / d3[axis];
                    double tb = (hi[axis] - fa3[axis]) / d3[axis];
                    if (ta > tb) std::swap(ta, tb);
                    t0 = std::max(t0, ta);
                    t1 = std::min(t1, tb);
                    if (t0 >= t1) keep = false;
                }
            }
            if (!keep || t1 - t0 < 1e-6) continue;
            const DVec3 ca(fa.x + d3[0] * t0, fa.y + d3[1] * t0, fa.z + d3[2] * t0);
            const DVec3 cb(fa.x + d3[0] * t1, fa.y + d3[1] * t1, fa.z + d3[2] * t1);
            const DVec3 wa = cell_.ToCart(ca) - DVec3(blockCenter_.x, blockCenter_.y, blockCenter_.z);
            const DVec3 wb = cell_.ToCart(cb) - DVec3(blockCenter_.x, blockCenter_.y, blockCenter_.z);
            instance.a = Vec3(static_cast<float>(wa.x), static_cast<float>(wa.y), static_cast<float>(wa.z));
            instance.b = Vec3(static_cast<float>(wb.x), static_cast<float>(wb.y), static_cast<float>(wb.z));
        }
        instance.radius = 0.062f * settings_.bondScale;
        instance.zaIndex = static_cast<uint32_t>(std::max(0, bond.za));
        instance.zbIndex = static_cast<uint32_t>(std::max(0, bond.zb));
        instance.flags = 0;
        if (bond.flags & kBondFlagHydrogen) instance.flags |= kBondFlagDash;
        if (bond.flags & kBondFlagImage) instance.flags |= kBondFlagBoundary;
        bondInstances_.push_back(instance);
    }
    bondInstanceCount_ = static_cast<int>(bondInstances_.size());
    size_t polyTris = 0;
    for (const ScenePolyhedron& poly : scene_.polyhedra) {
        const size_t faceCount = poly.faces.size() / 3;
        polyTris += faceCount;
    }
    polyVertices_.reserve(polyTris * 3);
    for (const ScenePolyhedron& poly : scene_.polyhedra) {
        const float centerZ = static_cast<float>(poly.centerZ);
        for (size_t f = 0; f + 2 < poly.faces.size(); f += 3) {
            const Vec3& p0 = poly.vertices[poly.faces[f]];
            const Vec3& p1 = poly.vertices[poly.faces[f + 1]];
            const Vec3& p2 = poly.vertices[poly.faces[f + 2]];
            Vec3 normal = Normalize(Cross(p1 - p0, p2 - p0));
            if (LengthSq(normal) < 1e-8f) continue;
            PolyVertex v;
            v.centerZ = centerZ;
            v.position = p0; v.normal = normal; polyVertices_.push_back(v);
            v.position = p1; v.normal = normal; polyVertices_.push_back(v);
            v.position = p2; v.normal = normal; polyVertices_.push_back(v);
        }
    }
    polyVertexCount_ = static_cast<int>(polyVertices_.size());

    atomBuffersDirty_ = true;
    gemSortedUploaded_ = false;
    bondBuffersDirty_ = true;
    polyBuffersDirty_ = true;
    decorationsDirty_ = true;
    materialUBO_.Upload(materials_.data(), sizeof(GpuElement) * materials_.size(), GL_DYNAMIC_DRAW);
    gl::api.BindBufferBase(GL_UNIFORM_BUFFER, 0, materialUBO_.id());

    selected_.clear();
    hovered_ = -1;
    anchors_.clear();
    measurements_.clear();
}

void Renderer::ClearScene() {
    topologyTrace_.clear();
    topologyTraceLoop_ = false;
    topologySegments_.clear();
    scene_ = SceneModel{};
    hasScene_ = false;
    cellValid_ = false;
    atomInstances_.clear();
    boundaryInstances_.clear();
    bondInstances_.clear();
    polyVertices_.clear();
    atomFlags_.clear();
    polyCenterMask_.clear();
    sceneGroup_.clear();
    sceneInstanceIndex_.clear();
    atomInstanceCount_ = boundaryInstanceCount_ = bondInstanceCount_ = polyVertexCount_ = 0;
    atomBuffersDirty_ = bondBuffersDirty_ = polyBuffersDirty_ = true;
    decorationsDirty_ = true;
    planeBuffersDirty_ = true;
    latticePlanes_.clear();
    planeVertices_.clear();
    planeVertexCount_ = 0;
    gemSortedUploaded_ = false;
    selected_.clear();
    anchors_.clear();
    measurements_.clear();
    hovered_ = -1;
}

void Renderer::ComputeFloor() {
    float minY = sceneCenter_.y - sceneRadius_;
    if (hasScene_ && scene_.bounds.Valid()) minY = scene_.bounds.min.y;
    floorY_ = minY - std::max(0.6f, sceneRadius_ * 0.06f);
}

void Renderer::SetSettings(const RenderSettings& settings) {
    const RenderSettings previous = settings_;
    const bool atomGeometryChanged = settings.style != previous.style || settings.atomScale != previous.atomScale;
    const bool bondGeometryChanged = settings.bondScale != previous.bondScale;
    const bool materialsChanged = settings.gemShading != previous.gemShading ||
                                  settings.gemPolish != previous.gemPolish;
    const bool decorationsChanged = settings.showCell != previous.showCell ||
                                    settings.showSubcellLines != previous.showSubcellLines ||
                                    settings.showAxes != previous.showAxes ||
                                    settings.showPolyhedronEdges != previous.showPolyhedronEdges ||
                                    settings.showMeasurements != previous.showMeasurements ||
                                    settings.backgroundPreset != previous.backgroundPreset;
    settings_ = settings;
    if (decorationsChanged) decorationsDirty_ = true;
    if (materialsChanged) UploadMaterials();
    if (!hasScene_) return;
    if (atomGeometryChanged) {
        for (size_t i = 0; i < scene_.atoms.size(); ++i) {
            if (sceneInstanceIndex_[i] < 0) continue;
            const int index = sceneInstanceIndex_[i];
            AtomInstance& instance = (sceneGroup_[i] == 1) ? boundaryInstances_[static_cast<size_t>(index)]
                                                           : atomInstances_[static_cast<size_t>(index)];
            float radius = ComputeAtomRadius(scene_.atoms[i]);
            if (i < polyCenterMask_.size() && polyCenterMask_[i] != 0) radius *= 0.02f;
            instance.radius = radius;
        }
        atomBuffersDirty_ = true;
    }
    if (bondGeometryChanged) {
        for (BondInstance& bond : bondInstances_) bond.radius = 0.062f * settings_.bondScale;
        bondBuffersDirty_ = true;
    }
}

void Renderer::SetElementStyle(int z, const ElementStyle& style) {
    if (z < 0 || z > 118) return;
    elementStyles_[static_cast<size_t>(z)] = style;
    materialsDirty_ = true;
    decorationsDirty_ = true;
    UploadMaterials();
    // Atom radii depend on the element radius scale.
    if (hasScene_) {
        bool touched = false;
        for (size_t i = 0; i < scene_.atoms.size(); ++i) {
            if (scene_.atoms[i].z != z || sceneInstanceIndex_[i] < 0) continue;
            touched = true;
            float radius = ComputeAtomRadius(scene_.atoms[i]);
            if (i < polyCenterMask_.size() && polyCenterMask_[i] != 0) radius *= 0.02f;
            AtomInstance* instance = (sceneGroup_[i] == 1)
                                         ? (boundaryInstances_.empty() ? nullptr : &boundaryInstances_[static_cast<size_t>(sceneInstanceIndex_[i])])
                                         : (atomInstances_.empty() ? nullptr : &atomInstances_[static_cast<size_t>(sceneInstanceIndex_[i])]);
            if (instance) instance->radius = radius;
        }
        if (touched) atomBuffersDirty_ = true;
    }
}

void Renderer::ResetElementStyles() {
    for (int z = 0; z <= 118; ++z) {
        const ElementInfo& element = GetElement(z);
        ElementStyle style;
        style.color = Color::FromRgbaPacked(element.cpkColor);
        style.radiusScale = 1.0f;
        elementStyles_[static_cast<size_t>(z)] = style;
    }
    UploadMaterials();
    decorationsDirty_ = true;
    if (hasScene_) {
        for (size_t i = 0; i < scene_.atoms.size(); ++i) {
            if (sceneInstanceIndex_[i] < 0) continue;
            const int index = sceneInstanceIndex_[i];
            AtomInstance& instance = (sceneGroup_[i] == 1) ? boundaryInstances_[static_cast<size_t>(index)]
                                                           : atomInstances_[static_cast<size_t>(index)];
            float radius = ComputeAtomRadius(scene_.atoms[i]);
            if (i < polyCenterMask_.size() && polyCenterMask_[i] != 0) radius *= 0.02f;
            instance.radius = radius;
        }
        atomBuffersDirty_ = true;
    }
}

ElementStyle Renderer::GetElementStyle(int z) const {
    if (z < 0 || z > 118) return ElementStyle{};
    return elementStyles_[static_cast<size_t>(z)];
}

void Renderer::UploadMaterials() {
    for (int z = 0; z <= 118; ++z) {
        const ElementInfo& element = GetElement(z);
        const ElementStyle& style = elementStyles_[static_cast<size_t>(z)];
        GpuElement& gpu = materials_[static_cast<size_t>(z)];
        Color color = style.useOverride ? style.color : Color::FromRgbaPacked(element.cpkColor);
        gpu.color = Vec4(color.r, color.g, color.b, 1.0f);
        float roughness = element.roughness;
        float transmission = element.transmission;
        float sparkle = element.sparkle;
        float metallic = element.metallic;
        if (!settings_.gemShading) {
            roughness = 0.62f;
            transmission = 0.0f;
            sparkle = 0.0f;
            metallic = 0.0f;
        }
        gpu.gem0 = Vec4(element.ior, element.dispersion, roughness * settings_.gemPolish, metallic);
        gpu.gem1 = Vec4(transmission, element.absorption, sparkle, element.emissive);
        gpu.misc = Vec4(style.radiusScale, 0, 0, 0);
    }
    if (initialized_) {
        materialUBO_.Upload(materials_.data(), sizeof(GpuElement) * materials_.size(), GL_DYNAMIC_DRAW);
        gl::api.BindBufferBase(GL_UNIFORM_BUFFER, 0, materialUBO_.id());
    }
}

// ---------------------------------------------------------------------- selection
void Renderer::SetSelection(std::vector<int> selected, int hovered) {
    if (hovered == hovered_ && selected == selected_) return;
    selected_ = std::move(selected);
    hovered_ = hovered;
    UpdateAtomFlags();
}

void Renderer::SetAnchors(std::vector<int> anchors) {
    if (anchors == anchors_) return;
    anchors_ = std::move(anchors);
    UpdateAtomFlags();
}

void Renderer::UpdateAtomFlags() {
    if (!hasScene_) return;

    std::vector<int> changedIndices;
    std::vector<int> sortedSelected = selected_;
    std::sort(sortedSelected.begin(), sortedSelected.end());
    std::vector<int> sortedAnchors = anchors_;
    std::sort(sortedAnchors.begin(), sortedAnchors.end());
    const auto contains = [](const std::vector<int>& sorted, int value) {
        return std::binary_search(sorted.begin(), sorted.end(), value);
    };
    for (size_t i = 0; i < atomFlags_.size(); ++i) {
        const uint32_t boundaryFlag = (scene_.atoms[i].flags & kSceneAtomBoundary) ? kAtomFlagBoundary : 0;
        uint32_t flags = boundaryFlag;
        if (contains(sortedSelected, static_cast<int>(i))) flags |= kAtomFlagSelected;
        if (static_cast<int>(i) == hovered_) flags |= kAtomFlagHover;
        if (contains(sortedAnchors, static_cast<int>(i))) flags |= kAtomFlagAnchor;
        if (flags != atomFlags_[i]) {
            atomFlags_[i] = flags;
            changedIndices.push_back(static_cast<int>(i));
        }
    }
    if (changedIndices.empty()) return;

    for (int index : changedIndices) {
        const size_t i = static_cast<size_t>(index);
        if (sceneInstanceIndex_[i] < 0) continue;
        AtomInstance& instance = (sceneGroup_[i] == 1)
                                     ? boundaryInstances_[static_cast<size_t>(sceneInstanceIndex_[i])]
                                     : atomInstances_[static_cast<size_t>(sceneInstanceIndex_[i])];
        instance.flags = atomFlags_[i];
    }

    const bool transparentGems = settings_.gemShading && atomInstanceCount_ <= 4096;
    if (atomBuffersDirty_ || gemSortedUploaded_ || transparentGems || changedIndices.size() > 256) {
        atomBuffersDirty_ = true;
        return;
    }
    for (int index : changedIndices) {
        const size_t i = static_cast<size_t>(index);
        if (sceneInstanceIndex_[i] < 0) continue;
        const AtomInstance& instance = (sceneGroup_[i] == 1)
                                           ? boundaryInstances_[static_cast<size_t>(sceneInstanceIndex_[i])]
                                           : atomInstances_[static_cast<size_t>(sceneInstanceIndex_[i])];
        gl::Buffer& buffer = (sceneGroup_[i] == 1) ? boundaryBuffer_ : atomBuffer_;
        buffer.Bind();
        gl::api.BufferSubData(
            GL_ARRAY_BUFFER,
            static_cast<gl::GLintptrCX>(offsetof(AtomInstance, flags) +
                                        sizeof(AtomInstance) * static_cast<size_t>(sceneInstanceIndex_[i])),
            sizeof(uint32_t), &instance.flags);
    }
    gl::api.BindBuffer(GL_ARRAY_BUFFER, 0);
}

void Renderer::SetMeasurements(std::vector<MeasureVisual> measurements) {
    bool same = measurements.size() == measurements_.size();
    for (size_t i = 0; same && i < measurements.size(); ++i) {
        const auto& a = measurements[i];
        const auto& b = measurements_[i];
        if (a.kind != b.kind || a.pending != b.pending || LengthSq(a.a - b.a) > 1e-8f ||
            LengthSq(a.b - b.b) > 1e-8f || LengthSq(a.c - b.c) > 1e-8f || LengthSq(a.d - b.d) > 1e-8f) {
            same = false;
        }
    }
    if (same) return;
    measurements_ = std::move(measurements);
    decorationsDirty_ = true;
}

void Renderer::SetTopologyTrace(std::vector<Vec3> points, bool loop) {
    topologyTrace_ = std::move(points);
    topologyTraceLoop_ = loop;
    decorationsDirty_ = true;
}

void Renderer::SetTopologyNetwork(std::vector<TopologySegment> segments) {
    topologySegments_ = std::move(segments);
    decorationsDirty_ = true;
}

void Renderer::SetLatticePlanes(std::vector<LatticePlaneMesh> planes) {
    latticePlanes_ = std::move(planes);
    planeVertices_.clear();
    for (const LatticePlaneMesh& mesh : latticePlanes_) {
        if (mesh.polygon.size() < 3) continue;
        const Vec4 col(mesh.color.r, mesh.color.g, mesh.color.b, mesh.color.a);
        for (size_t i = 1; i + 1 < mesh.polygon.size(); ++i) {
            planeVertices_.push_back(PlaneVertex{mesh.polygon[0], mesh.normal, col});
            planeVertices_.push_back(PlaneVertex{mesh.polygon[i], mesh.normal, col});
            planeVertices_.push_back(PlaneVertex{mesh.polygon[i + 1], mesh.normal, col});
        }
    }
    planeVertexCount_ = static_cast<int>(planeVertices_.size());
    planeBuffersDirty_ = true;
    decorationsDirty_ = true;
}

// ---------------------------------------------------------------------- targets
void Renderer::Resize(int width, int height) {
    outputWidth_ = std::max(1, width);
    outputHeight_ = std::max(1, height);
    float scale = std::clamp(settings_.renderScale, 0.5f, 2.0f);
    // Supersampling beyond the display refresh quickly becomes a memory and
    // bandwidth problem on 4K/HiDPI windows. Keep the scene target under a
    // 6 Mpixel budget regardless of what the UI or the dynamic controller asks.
    constexpr double kMaxScenePixels = 6.0e6;
    const double basePixels = static_cast<double>(outputWidth_) * static_cast<double>(outputHeight_);
    if (basePixels > 1.0 && basePixels * scale * scale > kMaxScenePixels) {
        scale = static_cast<float>(std::sqrt(kMaxScenePixels / basePixels));
    }
    width_ = std::max(1, static_cast<int>(std::lround(static_cast<float>(outputWidth_) * scale)));
    height_ = std::max(1, static_cast<int>(std::lround(static_cast<float>(outputHeight_) * scale)));
}

void Renderer::EnsureTargets(int width, int height) {
    const int wantedSamples = std::clamp(settings_.msaaSamples, 1, std::max(1, maxSamples_));
    if (sceneFbo_.valid() && sceneFbo_.width() == width && sceneFbo_.height() == height &&
        sceneFbo_.samples() == wantedSamples) {
        return;
    }
    CreateTargets(width, height);
}

void Renderer::DestroyTargets() {
    sceneFbo_.Destroy();
    ldrFbo_.Destroy();
    aoFbo_.Destroy();
    aoBlurFbo_.Destroy();
    for (auto& fbo : bloomFbos_) fbo.Destroy();
    gpuBytes_ = 0;
}

void Renderer::CreateTargets(int width, int height) {
    DestroyTargets();
    width_ = std::max(1, width);
    height_ = std::max(1, height);
    int samples = std::clamp(settings_.msaaSamples, 1, std::max(1, maxSamples_));
    std::string targetError;
    if (!sceneFbo_.Create(width_, height_, true, samples, true, &targetError)) {
        samples = 1;
        if (!sceneFbo_.Create(width_, height_, true, 1, true, &targetError)) {
            shaderError_ = "scene framebuffer: " + targetError;
            return;
        }
    }
    ldrFbo_.CreateSimple(width_, height_, GL_RGBA8, false);
    const int halfW = std::max(1, width_ / 2);
    const int halfH = std::max(1, height_ / 2);
    aoFbo_.CreateSimple(halfW, halfH, GL_RGBA16F, false);
    aoBlurFbo_.CreateSimple(halfW, halfH, GL_RGBA16F, false);
    int bw = halfW;
    int bh = halfH;
    size_t bloomBytes = 0;
    for (int i = 0; i < 4; ++i) {
        bloomWidths_[i] = std::max(1, bw);
        bloomHeights_[i] = std::max(1, bh);
        bloomFbos_[i].CreateSimple(bloomWidths_[i], bloomHeights_[i], GL_RGBA16F, false);
        bloomBytes += static_cast<size_t>(bloomWidths_[i]) * static_cast<size_t>(bloomHeights_[i]) * 8;
        bw = std::max(1, bw / 2);
        bh = std::max(1, bh / 2);
    }
    gpuBytes_ = static_cast<size_t>(width_) * height_ * (8 + 4) * samples +
                static_cast<size_t>(width_) * height_ * 4 +
                static_cast<size_t>(halfW) * halfH * 8 * 2 + bloomBytes;
    stats_.msaa = sceneFbo_.samples();
    stats_.width = width_;
    stats_.height = height_;
    stats_.outputWidth = outputWidth_;
    stats_.outputHeight = outputHeight_;
    stats_.renderScale = width_ > 0 ? static_cast<float>(width_) / static_cast<float>(std::max(1, outputWidth_)) : 1.0f;
}

}  // namespace cx::gfx
