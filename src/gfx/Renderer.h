// crystal++ — the GPU scene renderer: gemstone atoms, capsules, cell, lines,
// polyhedra, studio background and the cinematic post chain.
#pragma once

#include "app/Camera.h"
#include "core/CrystalAnalysis.h"
#include "core/ElementTable.h"
#include "core/SceneBuilder.h"
#include "core/Structure.h"
#include "gfx/GL.h"
#include "gfx/Shader.h"

#include <array>
#include <filesystem>
#include <string>
#include <vector>

namespace cx::gfx {

enum AtomStyle : int {
    kStyleBallStick = 0,
    kStyleSpaceFill = 1,
    kStylePolyhedral = 2,
};

enum AtomFlag : uint32_t {
    kAtomFlagBoundary = 1u << 0,
    kAtomFlagSelected = 1u << 1,
    kAtomFlagHover = 1u << 2,
    kAtomFlagAnchor = 1u << 3,
};

enum BondFlag : uint32_t {
    kBondFlagDash = 1u << 0,
    kBondFlagBoundary = 1u << 1,
    kBondFlagHighlight = 1u << 2,
};

struct ElementStyle {
    Color color = Color(0.6f, 0.6f, 0.6f);
    float radiusScale = 1.0f;
    bool useOverride = false;
};

struct RenderSettings {
    int style = kStyleBallStick;
    float atomScale = 0.32f;   // multiplier on the van der Waals radius for ball-and-stick
    float bondScale = 1.0f;    // multiplier on the base bond thickness
    float atomMinPixels = 0.9f;

    bool showBonds = true;
    bool showCell = true;
    bool showAxes = true;
    bool showPolyhedra = false;
    bool showBoundaryAtoms = true;
    bool showMeasurements = true;
    bool showLabels = false;
    bool showSubcellLines = true;
    bool showPolyhedronEdges = true;
    int bondColorMode = 0;  // 0 = element colours, 1 = neutral graphite

    bool orthographic = false;
    bool ambientOcclusion = true;
    bool bloom = false;
    bool gemShading = false;

    float exposure = 1.0f;
    float bloomStrength = 0.0f;
    float aoStrength = 0.55f;
    float vignette = 0.35f;
    float grain = 0.0f;
    float saturation = 1.0f;
    float contrast = 1.02f;
    float gemPolish = 1.0f;
    float refraction = 1.0f;
    float backgroundIntensity = 0.85f;
    float floorGrid = 0.0f;
    float floorShadow = 0.65f;
    float haze = 0.14f;
    float depthCue = 0.22f;
    int backgroundPreset = 0;  // 0=Obsidian, 1=PubWhite, 2=Sapphire, 3=WarmGallery, 4=Parchment
    bool transparentExport = false;
    bool clipEnabled = false;
    Vec4 clipPlane{0.0f, 1.0f, 0.0f, 0.0f};  // (nx, ny, nz, d) where dot(n, P) = d
    float clipThickness = 0.0f;              // > 0: slab thickness (A); <= 0: half-space cut
    float sharpness = 0.22f;
    float polyhedronAlpha = 0.24f;
    int msaaSamples = 4;
    int quality = 2;
    // Scene render scale relative to the viewport. Values below 1 trade
    // resolution for frame rate; values above 1 supersample the viewport.
    float renderScale = 1.0f;  // 0 = performance, 1 = balanced, 2 = quality, 3 = ultra

    Vec3 envTop{0.006f, 0.008f, 0.012f};
    Vec3 envHorizon{0.016f, 0.022f, 0.030f};
    Vec3 envBottom{0.003f, 0.005f, 0.008f};
    Vec3 envAccent{0.10f, 0.42f, 0.52f};
    Vec3 selectionColor{0.271f, 0.722f, 0.784f};
    Vec3 hoverColor{0.55f, 0.88f, 0.94f};
    Vec3 anchorColor{1.00f, 0.76f, 0.30f};
};

struct TopologySegment {
    Vec3 a{0, 0, 0};
    Vec3 b{0, 0, 0};
    Color color{0.4f, 0.7f, 0.8f, 0.7f};
};

struct MeasureVisual {
    int kind = 0;  // 0 distance, 1 angle, 2 dihedral/torsion
    Vec3 a{0, 0, 0};
    Vec3 b{0, 0, 0};
    Vec3 c{0, 0, 0};
    Vec3 d{0, 0, 0};
    int atomA = -1;
    int atomB = -1;
    int atomC = -1;
    int atomD = -1;
    bool pending = false;
};

struct FrameStats {
    double cpuSceneMs = 0.0;
    double gpuSceneMs = 0.0;
    double gpuPostMs = 0.0;
    double cpuPostMs = 0.0;
    double lastFrameMs = 0.0;
    int drawCalls = 0;
    int atomInstances = 0;
    int boundaryInstances = 0;
    int bondInstances = 0;
    int polyTriangles = 0;
    int lineInstances = 0;
    int width = 0;
    int height = 0;
    int outputWidth = 0;
    int outputHeight = 0;
    float renderScale = 1.0f;
    int msaa = 1;
    size_t gpuBytes = 0;
};

class Renderer {
public:
    bool Initialize(gl::Context* context, const std::filesystem::path& shaderDirectory, std::string* error);
    void Shutdown();
    void Resize(int width, int height);

    // Uploads a freshly built scene. `cell` is used for the cell wireframe
    // and fractional bond clipping; it may be null for non-periodic structures.
    void SetScene(SceneModel scene, const Cell* cell = nullptr);
    void ClearScene();
    void SetSettings(const RenderSettings& settings);
    const RenderSettings& Settings() const { return settings_; }
    void SetElementStyle(int z, const ElementStyle& style);
    void ResetElementStyles();
    ElementStyle GetElementStyle(int z) const;

    void SetSelection(std::vector<int> selected, int hovered);
    void SetAnchors(std::vector<int> anchors);
    void SetMeasurements(std::vector<MeasureVisual> measurements);
    // Topology ring/trace overlay: connected world-space segments drawn on top
    // of the scene. `loop` closes the path back to the first point.
    void SetTopologyTrace(std::vector<Vec3> points, bool loop);
    void SetTopologyNetwork(std::vector<TopologySegment> segments);
    void SetLatticePlanes(std::vector<LatticePlaneMesh> planes);

    void Render(const Camera& camera, float timeSeconds);
    // Blits the tone-mapped result into a window-space rectangle (top-left origin).
    void Present(int x, int y, int width, int height, int windowHeight);
    // Same as Present but without binding the default framebuffer (used for
    // offscreen screenshots that include the UI).
    void PresentTo(int x, int y, int width, int height, int windowHeight);

    GLuint ResultTexture() const;
    const FrameStats& Stats() const { return stats_; }
    bool ReloadShaders(std::string* error);
    std::string LastShaderError() const { return shaderError_; }

    // Renders the scene (without UI) at an arbitrary resolution and writes a
    // PNG. Restores the previous render targets afterwards.
    bool CaptureHighResolution(const Camera& camera, float timeSeconds, int width, int height,
                               const std::wstring& path, std::string* error);

    bool HasScene() const { return atomInstanceCount_ > 0; }
    const SceneModel& Scene() const { return scene_; }
    // Analytic ray/sphere picking against the displayed atoms (nearest hit).
    int PickAtom(const Camera& camera, const Vec2& mousePixels, float* hitDistance = nullptr) const;
    Vec3 SceneCenter() const { return sceneCenter_; }
    float SceneRadius() const { return sceneRadius_; }
    float SceneFloorY() const { return floorY_; }

private:
    struct GpuElement {
        Vec4 color;
        Vec4 gem0;
        Vec4 gem1;
        Vec4 misc;
    };

    struct AtomInstance {
        Vec3 position;
        float radius;
        uint32_t z = 0;
        uint32_t flags = 0;
        float ao = 1.0f;
        float seed = 0.0f;
    };

    struct BondInstance {
        Vec3 a;
        float radius = 0.1f;
        Vec3 b;
        float za = 0.0f;
        uint32_t zaIndex = 0;
        uint32_t zbIndex = 0;
        uint32_t flags = 0;
        uint32_t reserved = 0;
    };

    struct LineInstance {
        Vec3 a;
        float widthPx = 1.5f;
        Vec3 b;
        float reserved = 0.0f;
        Vec4 colorA;
        Vec4 colorB;
        uint32_t flags = 0;
        uint32_t dashCount = 0;
        uint32_t dashDuty = 62;
        uint32_t reserved2 = 0;
    };

    struct PolyVertex {
        Vec3 position;
        Vec3 normal;
        float centerZ = 0.0f;
        float pad = 0.0f;
    };

    struct PlaneVertex {
        Vec3 position;
        Vec3 normal;
        Vec4 color;
    };

    void CreateTargets(int width, int height);
    void DestroyTargets();
    void EnsureTargets(int width, int height);
    void UploadMaterials();
    void UpdateAtomFlags();
    float ComputeAtomRadius(const SceneAtom& atom) const;
    void RebuildDecorationsIfNeeded();
    void SetupAtomVAO();
    void SetupBondVAO();
    void SetupLineVAO();
    void SetupPolyVAO();
    void SetupPlaneVAO();
    void SetupFullscreenVAO();
    void RenderBackground(const Camera& camera, float time);
    void RenderAtoms(const Camera& camera, float time, int count, bool boundary);
    void RenderBonds(const Camera& camera, float time);
    void RenderPolyhedra(const Camera& camera, float time);
    void RenderLatticePlanes(const Camera& camera);
    void RenderDecorations(const Camera& camera, int count, bool overlay);
    void RenderPost(const Camera& camera, float time);
    void ComputeFloor();
    bool IsLightBackground() const { return settings_.backgroundPreset == 1 || settings_.backgroundPreset == 4; }
    Vec3 BackgroundFogColor() const;

    gl::Context* context_ = nullptr;
    bool initialized_ = false;
    int width_ = 1;
    int height_ = 1;
    int outputWidth_ = 1;
    int outputHeight_ = 1;

    ShaderLibrary shaders_;
    std::string shaderError_;

    // Scene GPU state.
    SceneModel scene_;
    bool hasScene_ = false;
    Cell cell_;
    IVec3 supercell_{1, 1, 1};
    bool cellValid_ = false;
    Vec3 blockCenter_{0, 0, 0};
    Vec3 sceneCenter_{0, 0, 0};
    float sceneRadius_ = 8.0f;
    float floorY_ = -8.0f;

    std::vector<AtomInstance> atomInstances_;
    std::vector<AtomInstance> boundaryInstances_;
    std::vector<BondInstance> bondInstances_;
    std::vector<PolyVertex> polyVertices_;
    std::array<GpuElement, 119> materials_{};
    std::array<ElementStyle, 119> elementStyles_{};
    bool materialsDirty_ = true;

    gl::Buffer atomBuffer_;
    gl::VertexArray atomVAO_;
    gl::Buffer boundaryBuffer_;
    gl::VertexArray boundaryVAO_;
    gl::Buffer bondBuffer_;
    gl::VertexArray bondVAO_;
    gl::Buffer lineBuffer_;
    gl::VertexArray lineVAO_;
    gl::Buffer overlayLineBuffer_;
    gl::VertexArray overlayLineVAO_;
    gl::Buffer polyBuffer_;
    gl::VertexArray polyVAO_;
    gl::Buffer planeBuffer_;
    gl::VertexArray planeVAO_;
    gl::VertexArray fullscreenVAO_;
    gl::Buffer materialUBO_;
    gl::Buffer cornerBuffer_;
    gl::VertexArray cornerQuadVAO_;
    gl::Texture2D whiteTexture_;
    gl::Texture2D blackTexture_;

    int atomInstanceCount_ = 0;
    int boundaryInstanceCount_ = 0;
    int bondInstanceCount_ = 0;
    int polyVertexCount_ = 0;
    int planeVertexCount_ = 0;
    int sceneLineCount_ = 0;
    int overlayLineCount_ = 0;

    std::vector<uint32_t> atomFlags_;
    std::vector<uint8_t> polyCenterMask_;
    std::vector<uint8_t> sceneGroup_;     // 0 = core, 1 = boundary
    std::vector<int> sceneInstanceIndex_;
    std::vector<LineInstance> sceneLines_;
    std::vector<LineInstance> overlayLines_;
    std::vector<AtomInstance> sortedAtoms_;
    std::vector<AtomInstance> sortedBoundary_;
    Vec3 lastSortEye_{0.0f, 0.0f, 0.0f};
    bool atomBuffersDirty_ = false;
    bool gemSortedUploaded_ = false;
    bool bondBuffersDirty_ = false;
    bool polyBuffersDirty_ = false;
    bool planeBuffersDirty_ = false;
    bool decorationsDirty_ = true;
    bool transparentPass_ = false;
    std::vector<PlaneVertex> planeVertices_;
    std::vector<LatticePlaneMesh> latticePlanes_;
    std::vector<int> selected_;
    int hovered_ = -1;
    std::vector<int> anchors_;
    std::vector<MeasureVisual> measurements_;
    std::vector<TopologySegment> topologySegments_;
    std::vector<Vec3> topologyTrace_;
    bool topologyTraceLoop_ = false;

    RenderSettings settings_;

    // Render targets.
    gl::Framebuffer sceneFbo_;
    gl::Framebuffer ldrFbo_;
    gl::Framebuffer aoFbo_;
    gl::Framebuffer aoBlurFbo_;
    gl::Framebuffer bloomFbos_[4];
    int bloomWidths_[4] = {0, 0, 0, 0};
    int bloomHeights_[4] = {0, 0, 0, 0};

    gl::TimerQuery sceneTimer_;
    gl::TimerQuery postTimer_;
    FrameStats stats_;
    float elapsed_ = 0.0f;
    int drawCalls_ = 0;
    size_t gpuBytes_ = 0;
    int maxSamples_ = 1;
};

}  // namespace cx::gfx
