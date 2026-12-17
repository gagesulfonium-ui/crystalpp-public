// crystal++ — application shell: window, UI, documents, async scene pipeline.
#pragma once

#include "app/Camera.h"
#include "app/UiKit.h"
#include "core/AsyncJobs.h"
#include "core/Bonding.h"
#include "core/CrystalAnalysis.h"
#include "core/SceneBuilder.h"
#include "core/Structure.h"
#include "core/Topology.h"
#include "gfx/GL.h"
#include "gfx/Renderer.h"
#include "gfx/TextRenderer.h"
#include "gfx/UiRenderer.h"
#include "platform/Window.h"

#include <deque>
#include <unordered_map>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace cx::app {

struct AppOptions {
    bool screenshotMode = false;
    bool screenshotWithUi = false;
    std::wstring screenshotPath;
    int screenshotWidth = 1920;
    int screenshotHeight = 1080;
    std::wstring scenePath;
    bool benchmark = false;
    int benchmarkFrames = 120;
    bool verbose = false;
    int initialTab = 0;
    bool openLibraryAtStart = false;
    bool supercellSpecified = false;
    int supercellX = 1;
    int supercellY = 1;
    int supercellZ = 1;
    int styleOverride = -1;
    int qualityOverride = -1;
    bool demoMeasure = false;
    int boundaryOverride = -1;
    int polyhedraOverride = -1;
    int bgPresetOverride = -1;
    bool transparentExportOverride = false;
    std::wstring scriptPath;
    std::wstring scriptOutDir;
    std::wstring windowShotPath;
    double windowShotDelay = 2.5;
    bool windowShotQuit = true;
};

enum class PanelTab {
    Structure = 0,
    Atoms = 1,
    Bonds = 2,
    Cell = 3,
    Polyhedra = 4,
    Analysis = 5,
    Render = 6,
    Performance = 7,
    Settings = 8
};
enum class Language { Chinese = 0, English = 1 };

struct LibraryEntry {
    std::wstring path;
    std::string file;
    std::string zh;
    std::string en;
    std::string formula;
    std::string spaceGroup;
    std::string cod;
    std::string searchKey;
};

struct Measurement {
    int kind = 0;  // 0 = distance, 1 = angle, 2 = dihedral/torsion
    std::string a;
    std::string b;
    std::string c;
    std::string d;
    Vec3 pa{0, 0, 0};
    Vec3 pb{0, 0, 0};
    Vec3 pc{0, 0, 0};
    Vec3 pd{0, 0, 0};
    float value = 0.0f;
};

class App : public platform::WindowHost {
public:
    int Run(HINSTANCE instance, const AppOptions& options);

    void OnWindowResize(int width, int height) override;
    void OnWindowDpiChanged(float scale) override;
    void OnWindowRenderRequest() override;
    void OnWindowMouseMove(float x, float y) override;
    void OnWindowMouseLeave() override;
    void OnWindowMouseButton(int button, bool down, float x, float y) override;
    void OnWindowMouseWheel(float x, float y, float delta, bool horizontal) override;
    void OnWindowKey(int vk, bool down, bool repeat) override;
    void OnWindowChar(wchar_t ch) override;
    void OnWindowFilesDropped(const std::vector<std::wstring>& files) override;
    void OnWindowActivate(bool active) override;
    void OnWindowCloseRequest() override;

private:
    // ---------------------------------------------------------------- automation
    struct AutomationOp {
        enum class Kind {
            Wait, Move, Down, Up, Wheel, Key, Char, Resize, Shot, State, DumpUi, Quit,
            ClickId, ClickIdFrac, ClickAtom, ClickViewport, DragId, Ctrl, Shift, Alt, Tab, Language,
            MeasureMode, MeasureKind, Library, Scene, Supercell, Boundary, Polyhedra, RenderScale, Dynamic,
            SaveCif, SaveXyz, Spin, Fov, Topology, TopologyRing, EditAtom, AddAtom, DeleteAtom, EditCell,
            Undo, Redo, SelectAtom, Expect, ExpectAtLeast
        };
        Kind kind = Kind::Wait;
        int frames = 0;
        int button = 0;
        int key = 0;
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        float w = 0.0f;
        std::string text;
    };
    void LoadAutomationScript(const std::wstring& path);
    void RunAutomation();
    void QueueAutomationClick(float x, float y, int button);
    void QueueAutomationDrag(float x0, float y0, float x1, float y1, int steps);
    void DumpAutomationState(const std::string& name);
    void DumpAutomationRects(const std::string& name);
    bool QueryAutomationMetric(const std::string& key, double& out);
    void FinishAutomation();

    // ---------------------------------------------------------------- lifecycle
    bool Initialize(const AppOptions& options, bool visible);
    void Shutdown();
    void Frame(float deltaSeconds);
    void DrawUi();
    void UpdateCameraInput(float deltaSeconds);
    void UpdateAsyncScene();
    void UpdatePerformance(float deltaSeconds);

    // ---------------------------------------------------------------- layout
    Rect TitleBarRect() const;
    Rect RailRect() const;
    Rect PanelRect() const;
    Rect ViewportRect() const;
    Rect StatusBarRect() const;
    float Scale(float value) const { return value * dpiScale_; }
    const char* T(const char* chinese, const char* english) const;

    // ---------------------------------------------------------------- chrome
    void DrawTitleBar(const Rect& rect);
    void DrawRail(const Rect& rect);
    void DrawStatusBar(const Rect& rect);
    void DrawViewportOverlay(const Rect& viewport);
    void DrawOrientationGizmo(const Rect& viewport);
    void DrawEmptyState(const Rect& viewport);
    void DrawProgressOverlay(const Rect& viewport);
    void DrawHoverCard(const Rect& viewport);
    void DrawPerformanceOverlay();
    void DrawToast();
    void DrawRailGlyph(int kind, const Rect& rect, const Color& color);

    // ---------------------------------------------------------------- panels
    void DrawPanel(const Rect& rect);
    void DrawPanelResizeHandle(const Rect& panel);
    void DrawStructurePanel(const Rect& content, float& cursorY);
    void DrawAtomsPanel(const Rect& content, float& cursorY);
    void DrawBondsPanel(const Rect& content, float& cursorY);
    void DrawCellPanel(const Rect& content, float& cursorY);
    void DrawPolyhedraPanel(const Rect& content, float& cursorY);
    void DrawAnalysisPanel(const Rect& content, float& cursorY);
    void DrawSettingsPanel(const Rect& content, float& cursorY);
    void DrawPerformancePanel(const Rect& content, float& cursorY);


    void DrawRenderPanel(const Rect& content, float& cursorY);

    void DrawElementEditor(const Rect& rect);
    void ApplyQualityPreset(int quality);

    // ---------------------------------------------------------------- library
    void LoadLibraryIndex();
    void OpenLibraryModal();
    void DrawLibraryModal();
    void OpenEditAtomModal(bool addMode);
    void OpenEditCellModal();
    void DrawEditModal();
    void ApplyAtomEdit();
    void ApplyCellEdit();
    void DeleteSelectedAtom();
    bool ApplyAtomEditValues(int z, double x, double y, double zcoord, double occupancy, bool add,
                             std::string* error, int* newSource);
    bool ApplyCellEditValues(double a, double b, double c, double alpha, double beta, double gamma,
                             std::string* error);
    void PushUndoSnapshot();
    void Undo();
    void Redo();
    void RefreshAfterStructureChange(int selectSource);
    void RefreshStructureMetadata();
    void FilterLibrary();

    // ---------------------------------------------------------------- actions
    void OpenFileDialogAction();
    void OpenStructure(const std::wstring& path);
    void RequestSceneRebuild(bool immediate = false);
    void ResetView(bool animate);
    void SetStatus(const std::string& text, double seconds = 3.5);
    void ExportPngAction();
    void ExportStructureAction(int format);  // 0 = CIF, 1 = XYZ, 2 = POSCAR, 3 = PDB
    bool SaveStructureForExport(bool cif, const std::wstring& path, std::string* error);
    void ExportXrdCsvAction();
    void EnsureXrdPattern();
    void EnsureRdfResult();
    void RebuildLatticePlanes();
    void SyncClipPlaneFromMiller();
    void ApplyBackgroundPreset(int preset);
    void AnalyzeTopologyNow();
    void UpdateTopologyTrace();
    void UpdateTopologyNetwork();
    void ClearTopology();
    void ImportTopologyTable();
    void ExportTopologyTable();
    void SyncTopologySelection();
    int SelectedUnitCellAtom() const;
    const LocalTopology& EnsureLocalTopology(int site);
    void DrawExportMenu();
    struct EditSnapshot {
        Structure structure;
        bool atomsEdited = false;
        bool modified = false;
    };
    std::deque<EditSnapshot> undoStack_;
    std::deque<EditSnapshot> redoStack_;
    bool editAtomOpen_ = false;
    bool editAtomAdd_ = false;
    bool editCellOpen_ = false;
    std::string editError_;
    std::string editElement_;
    std::string editX_;
    std::string editY_;
    std::string editZ_;
    std::string editOcc_;
    std::string editA_;
    std::string editB_;
    std::string editC_;
    std::string editAlpha_;
    std::string editBeta_;
    std::string editGamma_;
    bool atomsEdited_ = false;
    bool modified_ = false;
    int pendingSelectSource_ = -1;
    void CopyMeasurements();
    void ClearMeasurements();
    void ClearSelection();
    void FocusSelection();
    void ToggleLanguage();
    void HandleShortcut(int vk, bool repeat);
    void UpdateWindowTitle();
    void CaptureWindowFrame(const std::wstring& path);
    void RebuildBondsNow();

    // ---------------------------------------------------------------- picking
    int PickAtom(const Vec2& mouse) const;
    Vec3 AtomWorldPosition(int sceneAtom) const;
    void UpdateHover();
    void HandleViewportClick(float x, float y, bool doubleClick);
    std::string AtomLabel(int sceneAtom) const;
    std::vector<gfx::MeasureVisual> BuildMeasureVisuals() const;
    void CompleteMeasurement();

    // ---------------------------------------------------------------- data
    platform::Window window_;
    gl::Context glContext_;
    gfx::Renderer renderer_;
    gfx::TextRenderer text_;
    gfx::UiRenderer uiRenderer_;
    Ui ui_;
    Camera camera_;
    gfx::RenderSettings settings_;

    std::wstring executableDirectory_;
    std::filesystem::path shaderDirectory_;
    std::filesystem::path libraryDirectory_;

    std::shared_ptr<Structure> structure_;
    bool hasScene_ = false;
    bool sceneDirty_ = true;
    SceneParams sceneParams_;
    ScenePipeline pipeline_;
    uint64_t sceneRequest_ = 0;
    double lastRequestTime_ = 0.0;
    bool firstSceneForDocument_ = true;
    Aabb sceneBounds_;
    BondingOptions bonding_;

    std::wstring currentPath_;
    std::string documentTitle_ = "crystal++";
    std::string documentSubtitle_;
    std::string statusText_;
    double statusExpiry_ = 0.0;
    std::string toastText_;
    double toastExpiry_ = 0.0;

    // UI state
    PanelTab panelTab_ = PanelTab::Structure;
    Language language_ = Language::Chinese;
    bool panelOpen_ = true;
    bool showPerformance_ = false;
    bool showPerformanceOverlay_ = false;
    bool showLegend_ = true;
    std::shared_ptr<PeriodicTopology> topology_;
    int topologySite_ = -1;
    LocalTopology topologyLocal_{};
    int topologyLocalSite_ = -1;
    bool topologyRingHighlight_ = false;
    bool topologySupplied_ = false;
    int topologyOnlyNet_ = -1;
    std::vector<Vec3> topologyTracePoints_;
    bool autoSpin_ = false;
    float spinSpeed_ = 0.35f;
    bool exportMenuOpen_ = false;
    bool exportMenuArmed_ = false;
    Rect exportButtonRect_{};
    float userRenderScale_ = 1.0f;
    bool dynamicResolution_ = true;
    float dynamicScale_ = 1.0f;
    float dynamicTimer_ = 0.0f;
    float smoothedFrameMs_ = 16.7f;
    float smoothedGpuMs_ = 0.0f;
    bool showLibrary_ = false;
    bool measureMode_ = false;
    int measureKind_ = 0;  // 0 distance, 1 angle, 2 dihedral
    bool vsync_ = true;

    // Crystallography analysis state (Powder XRD, RDF, Miller planes & slicing)
    XrdRadiation xrdRadiation_ = XrdRadiation::CuKa;
    XrdPattern xrdPattern_;
    bool xrdDirty_ = true;
    RdfResult rdfResult_;
    bool rdfDirty_ = true;
    CrystalMetrics crystalMetrics_;
    int planeH_ = 1;
    int planeK_ = 0;
    int planeL_ = 0;
    float planeOffset_ = 0.5f;
    std::vector<LatticePlaneSpec> latticePlanes_;
    float panelScroll_ = 0.0f;
    float panelWidth_ = 320.0f;
    bool panelResizeActive_ = false;
    float panelResizeStartX_ = 0.0f;
    float panelResizeStartWidth_ = 0.0f;
    std::unordered_map<std::string, bool> groupOpen_;
    float panelContentHeight_ = 0.0f;
    std::string librarySearch_;
    std::vector<LibraryEntry> libraryEntries_;
    std::vector<int> libraryMatches_;
    int librarySelected_ = -1;
    float libraryScroll_ = 0.0f;
    int elementEditorZ_ = 0;
    bool elementEditorOpen_ = false;
    bool demoMeasurePending_ = false;

    // Supercell / scene controls
    int supercellX_ = 1;
    int supercellY_ = 1;
    int supercellZ_ = 1;
    bool includeBoundary_ = false;
    bool completeCell_ = true;
    bool buildPolyhedra_ = false;
    int polyCenterZ_ = 0;
    int polyCenterChoice_ = 0;
    std::vector<int> availableElements_;
    std::vector<int> coordination_;

    // Scene interaction
    int hoveredAtom_ = -1;
    std::vector<int> selectedAtoms_;
    std::vector<int> measureAnchors_;
    std::vector<Measurement> measurements_;
    int cameraDragButton_ = -1;
    bool cameraDragMoved_ = false;
    Vec2 cameraDragStart_{0, 0};
    Vec2 lastCameraMouse_{0, 0};
    Vec2 mousePos_{0, 0};
    Vec2 lastFrameMouse_{0, 0};
    double lastClickTime_ = -10.0;
    Vec2 lastClickPos_{0, 0};

    // Frame / performance
    double timeSeconds_ = 0.0;
    double lastFrameTime_ = 0.0;
    float frameDelta_ = 1.0f / 60.0f;
    int width_ = 1440;
    int height_ = 900;
    float dpiScale_ = 1.0f;
    int frameCounter_ = 0;
    double fpsAccumulator_ = 0.0;
    int fpsFrames_ = 0;
    float fps_ = 60.0f;
    std::deque<float> fpsHistory_;
    std::deque<float> frameHistory_;
    std::deque<float> gpuHistory_;
    std::deque<float> cpuHistory_;
    float cpuFrameMs_ = 16.0f;
    float uiBuildMs_ = 0.0f;
    float renderCpuMs_ = 0.0f;
    int exportScale_ = 2;
    bool benchmarkMode_ = false;
    int benchmarkTotal_ = 0;
    double benchmarkAccumulator_ = 0.0;
    double benchmarkStart_ = 0.0;
    bool quit_ = false;
    HCURSOR cursors_[6] = {};

    // Input accumulation
    UiInput uiInput_;
    bool mouseDownState_[3] = {false, false, false};
    bool pendingPress_[3] = {false, false, false};
    bool pendingRelease_[3] = {false, false, false};
    float wheelAccumulator_ = 0.0f;
    float horizontalWheelAccumulator_ = 0.0f;
    bool pendingDoubleClick_ = false;
    bool doubleClickLatch_ = false;
    std::vector<int> pendingKeys_;
    std::vector<wchar_t> pendingChars_;
    bool mouseInside_ = false;
    bool activeWindow_ = true;
    bool initialized_ = false;
    bool wantsRender_ = true;
    bool windowCapturePending_ = false;
    bool automationActive_ = false;
    std::deque<AutomationOp> automation_;
    int automationWait_ = 0;
    bool automationCtrl_ = false;
    bool automationShift_ = false;
    bool automationAlt_ = false;
    std::wstring automationOutDir_;
    std::string automationLog_;
    std::vector<std::string> automationFailures_;
    std::wstring windowCapturePath_;
    double windowCaptureDue_ = 0.0;
    bool windowCaptureQuit_ = false;
};

}  // namespace cx::app
