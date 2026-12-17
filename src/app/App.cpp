#include "app/App.h"

#include "core/Parsers.h"
#include "core/Text.h"
#include "platform/Png.h"
#include "platform/Win32.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

namespace cx::app {

namespace {


double NowSeconds() {
    static const auto start = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(now - start).count();
}

std::string StatusJoined(const char* first, const std::string& second) {
    std::string result(first);
    result += second;
    return result;
}

}  // namespace

// ----------------------------------------------------------------------------- run
int App::Run(HINSTANCE instance, const AppOptions& options) {
    (void)instance;
    if (!Initialize(options, !options.screenshotMode)) {
        Shutdown();
        return 1;
    }

    if (options.screenshotMode) {
        const double deadline = NowSeconds() + 30.0;
        while (!hasScene_ && NowSeconds() < deadline) {
            UpdateAsyncScene();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        width_ = std::max(480, options.screenshotWidth);
        height_ = std::max(320, options.screenshotHeight);
        dpiScale_ = 1.0f;
        uiInput_.mouse = Vec2(-10000.0f, -10000.0f);
        const Rect shotViewport = ViewportRect();
        camera_.SetViewport(static_cast<int>(shotViewport.w), static_cast<int>(shotViewport.h), 1.0f);
        if (hasScene_) {
            camera_.SetBounds(sceneBounds_, false);
            camera_.ResetView(false);
        }
        settings_.renderScale = 1.0f;
        std::string error;
        bool ok = false;
        if (options.screenshotWithUi) {
            renderer_.SetSettings(settings_);
            renderer_.Resize(static_cast<int>(shotViewport.w), static_cast<int>(shotViewport.h));
            renderer_.SetSelection(selectedAtoms_, hoveredAtom_);
            renderer_.SetAnchors(measureAnchors_);
            renderer_.SetMeasurements(BuildMeasureVisuals());
            renderer_.Render(camera_, static_cast<float>(timeSeconds_));
            gl::Framebuffer shotFbo;
            if (shotFbo.CreateSimple(width_, height_, GL_RGBA8, false)) {
                shotFbo.Bind();
                glViewport(0, 0, width_, height_);
                glClearColor(theme::kBg.r, theme::kBg.g, theme::kBg.b, 1.0f);
                glClear(GL_COLOR_BUFFER_BIT);
                renderer_.PresentTo(static_cast<int>(shotViewport.x), static_cast<int>(shotViewport.y),
                                    static_cast<int>(shotViewport.w), static_cast<int>(shotViewport.h), height_);
                uiRenderer_.Begin(width_, height_, dpiScale_, renderer_.ResultTexture(),
                                  Rect(shotViewport.x, static_cast<float>(height_) - shotViewport.Bottom(),
                                       shotViewport.w, shotViewport.h));
                ui_.Begin(&uiRenderer_, uiInput_, dpiScale_, static_cast<float>(timeSeconds_));
                DrawUi();
                ui_.End();
                uiRenderer_.End();
                std::vector<uint8_t> rgba(static_cast<size_t>(width_) * height_ * 4);
                gl::api.ReadBuffer(GL_COLOR_ATTACHMENT0);
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
                glReadPixels(0, 0, width_, height_, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
                gl::api.BindFramebuffer(GL_FRAMEBUFFER, 0);
                ok = platform::SavePng(options.screenshotPath, width_, height_, rgba.data(), &error);
            } else {
                error = "cannot create the screenshot framebuffer";
            }
        } else {
            renderer_.SetSettings(settings_);
            renderer_.SetSelection(selectedAtoms_, hoveredAtom_);
            renderer_.SetAnchors(measureAnchors_);
            renderer_.SetMeasurements(BuildMeasureVisuals());
            ok = renderer_.CaptureHighResolution(camera_, static_cast<float>(timeSeconds_),
                                                 static_cast<int>(shotViewport.w),
                                                 static_cast<int>(shotViewport.h), options.screenshotPath, &error);
        }
        if (!ok) {
            std::fprintf(stderr, "screenshot failed: %s\n", error.c_str());
            Shutdown();
            return 2;
        }
        if (options.verbose) {
            std::printf("wrote %s (%dx%d)\n", WideToUtf8(options.screenshotPath).c_str(), width_, height_);
        }
        Shutdown();
        return 0;
    }

    if (options.benchmark) {
        const double deadline = NowSeconds() + 25.0;
        while (!hasScene_ && NowSeconds() < deadline) {
            UpdateAsyncScene();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        width_ = 1600;
        height_ = 1000;
        camera_.SetViewport(width_, height_, dpiScale_);
        if (hasScene_) {
            camera_.SetBounds(sceneBounds_, false);
            camera_.ResetView(false);
        }
        settings_.renderScale = 1.0f;
        renderer_.Resize(width_, height_);
        const int frames = std::max(10, options.benchmarkFrames);
        for (int i = 0; i < 20; ++i) renderer_.Render(camera_, static_cast<float>(timeSeconds_));
        glFinish();
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < frames; ++i) {
            renderer_.Render(camera_, static_cast<float>(timeSeconds_ + i * 0.016));
        }
        glFinish();
        const auto end = std::chrono::steady_clock::now();
        const double totalMs = std::chrono::duration<double, std::milli>(end - start).count();
        std::printf("benchmark: %d frames, %.1f ms total, %.2f ms/frame, %.1f fps\n", frames, totalMs,
                    totalMs / frames, 1000.0 * frames / totalMs);
        std::printf("atoms=%d bonds=%d polys=%d draws=%d msaa=%d\n", renderer_.Stats().atomInstances,
                    renderer_.Stats().bondInstances, renderer_.Stats().polyTriangles, renderer_.Stats().drawCalls,
                    renderer_.Stats().msaa);
        {
            std::ofstream benchFile(std::filesystem::path(executableDirectory_) / L"crystal++-bench.txt");
            benchFile << "frames=" << frames << " totalMs=" << totalMs << " msPerFrame=" << (totalMs / frames)
                      << " fps=" << (1000.0 * frames / totalMs) << "\n";
            benchFile << "atoms=" << renderer_.Stats().atomInstances
                      << " bonds=" << renderer_.Stats().bondInstances
                      << " polyTriangles=" << renderer_.Stats().polyTriangles
                      << " drawCalls=" << renderer_.Stats().drawCalls
                      << " msaa=" << renderer_.Stats().msaa << "\n";
            benchFile << "sceneBuildMs=" << renderer_.Scene().stats.buildMs
                      << " unitAtoms=" << renderer_.Scene().stats.unitCellAtoms
                      << " boundaryAtoms=" << renderer_.Scene().stats.boundaryAtoms
                      << " truncated=" << (renderer_.Scene().stats.truncated ? 1 : 0) << "\n";
        }
        Shutdown();
        return 0;
    }

    while (!quit_) {
        if (!window_.PumpMessages()) break;
        if (quit_) break;
        if (window_.IsMinimized()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(24));
            continue;
        }
        const double now = NowSeconds();
        float delta = static_cast<float>(std::min(0.1, std::max(0.0005, now - lastFrameTime_)));
        if (lastFrameTime_ <= 0.0) delta = 1.0f / 60.0f;
        lastFrameTime_ = now;
        Frame(delta);
    }
    Shutdown();
    return automationFailures_.empty() ? 0 : 3;
}

// ----------------------------------------------------------------------------- setup
bool App::Initialize(const AppOptions& options, bool visible) {
    executableDirectory_ = platform::ExecutableDirectory();
    shaderDirectory_ = std::filesystem::path(executableDirectory_) / L"shaders";
    libraryDirectory_ = std::filesystem::path(executableDirectory_) / L"library";

    platform::WindowCreateInfo info;
    info.title = L"crystal++";
    info.width = 1500;
    info.height = 940;
    info.minWidth = 1120;
    info.minHeight = 700;
    info.visible = visible;
    if (!window_.Create(this, GetModuleHandleW(nullptr), info)) return false;
    width_ = window_.ClientWidth();
    height_ = window_.ClientHeight();
    dpiScale_ = window_.DpiScale();

    std::string error;
    if (!gl::CreateContext(window_.hwnd(), 4, false, glContext_, &error)) {
        MessageBoxW(window_.hwnd(), Utf8ToWide(error).c_str(), L"crystal++", MB_ICONERROR | MB_OK);
        return false;
    }
    if (!text_.Initialize(&error)) {
        MessageBoxW(window_.hwnd(), Utf8ToWide(error).c_str(), L"crystal++", MB_ICONERROR | MB_OK);
        return false;
    }
    if (!renderer_.Initialize(&glContext_, shaderDirectory_, &error)) {
        std::ofstream log(std::filesystem::path(executableDirectory_) / L"crystal++-log.txt");
        log << "renderer init failed:\n" << error << "\n";
        MessageBoxW(window_.hwnd(), Utf8ToWide(error).c_str(), L"crystal++ — shader error", MB_ICONERROR | MB_OK);
        return false;
    }
    if (!uiRenderer_.Initialize(&glContext_, &text_, shaderDirectory_, &error)) {
        std::ofstream log(std::filesystem::path(executableDirectory_) / L"crystal++-log.txt");
        log << "ui renderer init failed:\n" << error << "\n";
        MessageBoxW(window_.hwnd(), Utf8ToWide(error).c_str(), L"crystal++ — UI shader error",
                    MB_ICONERROR | MB_OK);
        return false;
    }

    cursors_[0] = LoadCursorW(nullptr, IDC_ARROW);
    cursors_[1] = LoadCursorW(nullptr, IDC_HAND);
    cursors_[2] = LoadCursorW(nullptr, IDC_SIZEWE);
    cursors_[3] = LoadCursorW(nullptr, IDC_CROSS);
    cursors_[4] = LoadCursorW(nullptr, IDC_IBEAM);
    cursors_[5] = LoadCursorW(nullptr, IDC_SIZEALL);

    gl::SetSwapInterval(glContext_, 1);
    settings_ = gfx::RenderSettings{};
    settings_.style = gfx::kStyleBallStick;
    settings_.atomScale = 0.32f;
    ApplyQualityPreset(2);
    renderer_.SetSettings(settings_);
    camera_.SetViewport(width_, height_, dpiScale_);
    camera_.ResetView(false);

    sceneParams_ = SceneParams{};
    bonding_ = BondingOptions{};
    pipeline_.Initialize();
    LoadLibraryIndex();
    initialized_ = true;

    if (!options.scenePath.empty()) {
        OpenStructure(options.scenePath);
        if (options.supercellSpecified) {
            supercellX_ = std::max(1, options.supercellX);
            supercellY_ = std::max(1, options.supercellY);
            supercellZ_ = std::max(1, options.supercellZ);
        }
        if (options.boundaryOverride >= 0) includeBoundary_ = options.boundaryOverride != 0;
        if (options.polyhedraOverride >= 0) buildPolyhedra_ = options.polyhedraOverride != 0;
        if (structure_) RequestSceneRebuild(true);
    } else {
        const std::filesystem::path candidates[] = {
            libraryDirectory_ / L"halite.cif",
            libraryDirectory_ / L"quartz.cif",
            libraryDirectory_ / L"diamond.cif",
        };
        for (const auto& candidate : candidates) {
            if (platform::FileExists(candidate.wstring())) {
                OpenStructure(candidate.wstring());
                break;
            }
        }
    }
    panelTab_ = static_cast<PanelTab>(std::max(0, std::min(8, options.initialTab)));
    if (options.styleOverride >= 0 && options.styleOverride <= 2) {
        settings_.style = options.styleOverride;
        renderer_.SetSettings(settings_);
    }
    if (options.qualityOverride >= 0 && options.qualityOverride <= 3) {
        ApplyQualityPreset(options.qualityOverride);
        renderer_.SetSettings(settings_);
    }
    if (options.openLibraryAtStart) OpenLibraryModal();
    if (options.demoMeasure) {
        measureMode_ = true;
        measureKind_ = 0;
        demoMeasurePending_ = true;
    }
    if (!options.scriptPath.empty()) {
        automationOutDir_ = options.scriptOutDir.empty()
                                ? (std::filesystem::path(executableDirectory_) / L"qa").wstring()
                                : options.scriptOutDir;
        std::error_code ec;
        std::filesystem::create_directories(automationOutDir_, ec);
        LoadAutomationScript(options.scriptPath);
    }
    UpdateWindowTitle();
    if (!options.windowShotPath.empty()) {
        windowCapturePending_ = true;
        windowCapturePath_ = options.windowShotPath;
        windowCaptureDue_ = options.windowShotDelay;
        windowCaptureQuit_ = options.windowShotQuit;
    }
    return true;
}

void App::Shutdown() {
    if (!initialized_ && !window_.hwnd()) return;
    pipeline_.Shutdown();
    renderer_.Shutdown();
    uiRenderer_.Shutdown();
    text_.Shutdown();
    gl::DestroyContext(glContext_);
    window_.Destroy();
    initialized_ = false;
}

void App::ApplyQualityPreset(int quality) {
    settings_.quality = Clamp(quality, 0, 3);
    switch (settings_.quality) {
        case 0:
            settings_.msaaSamples = 1;
            settings_.ambientOcclusion = false;
            break;
        case 1:
            settings_.msaaSamples = 2;
            settings_.ambientOcclusion = true;
            break;
        case 2:
            settings_.msaaSamples = 4;
            settings_.ambientOcclusion = true;
            break;
        default:
            settings_.msaaSamples = 8;
            settings_.ambientOcclusion = true;
            break;
    }
    settings_.bloom = settings_.bloomStrength > 0.001f;
}

// ----------------------------------------------------------------------------- frame
void App::Frame(float deltaSeconds) {
    frameDelta_ = Clamp(deltaSeconds, 0.0005f, 0.1f);
    timeSeconds_ += frameDelta_;

    if (automationActive_) RunAutomation();

    uiInput_ = UiInput{};
    uiInput_.mouse = mousePos_;
    uiInput_.delta = mousePos_ - lastFrameMouse_;
    uiInput_.dt = frameDelta_;
    for (int i = 0; i < 3; ++i) {
        uiInput_.down[i] = mouseDownState_[i];
        uiInput_.pressed[i] = pendingPress_[i];
        uiInput_.released[i] = pendingRelease_[i];
    }
    uiInput_.wheel = wheelAccumulator_;
    uiInput_.horizontalWheel = horizontalWheelAccumulator_;
    const platform::Modifiers mods = platform::CurrentModifiers();
    uiInput_.ctrl = mods.ctrl || automationCtrl_;
    uiInput_.shift = mods.shift || automationShift_;
    uiInput_.alt = mods.alt || automationAlt_;
    uiInput_.doubleClick = pendingDoubleClick_ || doubleClickLatch_;
    uiInput_.keysPressed = pendingKeys_;
    uiInput_.chars = pendingChars_;

    const Rect viewport = ViewportRect();
    camera_.SetViewport(static_cast<int>(viewport.w), static_cast<int>(viewport.h), dpiScale_);
    camera_.SetOrthographic(settings_.orthographic);

    const auto uiStart = std::chrono::steady_clock::now();
    const Rect backdropGl(viewport.x, static_cast<float>(height_) - viewport.Bottom(), viewport.w, viewport.h);
    uiRenderer_.Begin(width_, height_, dpiScale_, renderer_.ResultTexture(), backdropGl);
    ui_.Begin(&uiRenderer_, uiInput_, dpiScale_, static_cast<float>(timeSeconds_));
    DrawUi();
    ui_.End();
    const auto uiEnd = std::chrono::steady_clock::now();
    uiBuildMs_ = static_cast<float>(std::chrono::duration<double, std::milli>(uiEnd - uiStart).count());

    HandleShortcut(0, false);
    const bool modalOpen = showLibrary_ || editAtomOpen_ || editCellOpen_;
    if (!modalOpen) {
        UpdateCameraInput(deltaSeconds);
        UpdateHover();
        SyncTopologySelection();
    } else {
        hoveredAtom_ = -1;
        cameraDragButton_ = -1;
    }
    camera_.Update(deltaSeconds);
    if (autoSpin_ && !mouseDownState_[0] && !camera_.Animating() && !modalOpen) {
        camera_.Orbit(spinSpeed_ * deltaSeconds / 0.0072f, 0.0f);
    }
    UpdateAsyncScene();

    renderer_.SetSettings(settings_);
    renderer_.Resize(static_cast<int>(viewport.w), static_cast<int>(viewport.h));
    renderer_.SetSelection(selectedAtoms_, hoveredAtom_);
    renderer_.SetAnchors(measureAnchors_);
    renderer_.SetMeasurements(BuildMeasureVisuals());
    renderer_.Render(camera_, static_cast<float>(timeSeconds_));
    renderCpuMs_ = static_cast<float>(renderer_.Stats().cpuSceneMs);

    gl::api.BindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, width_, height_);
    glClearColor(theme::kBg.r, theme::kBg.g, theme::kBg.b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    renderer_.Present(static_cast<int>(viewport.x), static_cast<int>(viewport.y),
                      static_cast<int>(viewport.w), static_cast<int>(viewport.h), height_);
    uiRenderer_.End();
    if (windowCapturePending_ && timeSeconds_ >= windowCaptureDue_) {
        CaptureWindowFrame(windowCapturePath_);
        windowCapturePending_ = false;
        if (windowCaptureQuit_) quit_ = true;
    }
    SwapBuffers(glContext_.hdc);

    window_.SetCursor(cursors_[static_cast<int>(ui_.Cursor())]);
    UpdatePerformance(deltaSeconds);

    for (int i = 0; i < 3; ++i) {
        pendingPress_[i] = false;
        pendingRelease_[i] = false;
    }
    if (!mouseDownState_[0]) doubleClickLatch_ = false;
    pendingKeys_.clear();
    pendingChars_.clear();
    pendingDoubleClick_ = false;
    wheelAccumulator_ = 0.0f;
    horizontalWheelAccumulator_ = 0.0f;
    lastFrameMouse_ = mousePos_;
    ++frameCounter_;
}

void App::UpdateCameraInput(float deltaSeconds) {
    (void)deltaSeconds;
    const Rect viewport = ViewportRect();
    const Vec2 mouse = uiInput_.mouse;
    const bool overViewport = viewport.Contains(mouse) && !ui_.AnyHover() && !exportMenuOpen_;
    const bool anyPress = uiInput_.pressed[0] || uiInput_.pressed[1] || uiInput_.pressed[2];

    if (uiInput_.pressed[0] && !ui_.WantCaptureMouse() && TitleBarRect().Contains(mouse)) {
        if (uiInput_.doubleClick) {
            window_.ToggleMaximize();
        } else {
            window_.StartSystemMove();
            mouseDownState_[0] = false;
        }
        return;
    }
    if (anyPress && overViewport && cameraDragButton_ < 0) {
        cameraDragButton_ = uiInput_.pressed[0] ? 0 : (uiInput_.pressed[1] ? 1 : 2);
        cameraDragStart_ = mouse;
        cameraDragMoved_ = false;
    }
    if (cameraDragButton_ >= 0) {
        const Vec2 delta = mouse - lastCameraMouse_;
        if (Length(mouse - cameraDragStart_) > Scale(4.0f)) cameraDragMoved_ = true;
        if (cameraDragMoved_) {
            const bool pan = cameraDragButton_ != 0 || uiInput_.ctrl;
            if (pan) camera_.Pan(delta.x, delta.y);
            else camera_.Orbit(delta.x, delta.y);
        }
        if (uiInput_.released[cameraDragButton_] || !uiInput_.down[cameraDragButton_]) {
            if (!cameraDragMoved_ && cameraDragButton_ == 0 && viewport.Contains(mouse)) {
                HandleViewportClick(mouse.x, mouse.y, uiInput_.doubleClick);
            }
            cameraDragButton_ = -1;
        }
    }
    if (std::fabs(uiInput_.wheel) > 0.0001f && overViewport) {
        camera_.Zoom(uiInput_.wheel, mouse - viewport.Min());
    }
    lastCameraMouse_ = mouse;
}

void App::UpdateAsyncScene() {
    if (sceneRequest_ == 0) return;
    if (!pipeline_.Ready()) return;
    if (pipeline_.Generation() != sceneRequest_) return;
    if (pipeline_.Failed()) {
        toastText_ = pipeline_.Error();
        toastExpiry_ = timeSeconds_ + 6.0;
        SetStatus(T("场景构建失败", "Scene build failed"), 4.0);
        sceneRequest_ = 0;
        return;
    }
    SceneModel model;
    if (!pipeline_.Take(model)) return;
    sceneBounds_ = model.bounds;
    // Frame the cell block itself: boundary ghosts may stick out far enough to
    // unbalance the composition, and cells whose contents do not fill the box
    // (halite) would otherwise be over-zoomed.
    if (structure_ && structure_->cell.valid) {
        const Cell& cell = structure_->cell;
        const int nx = std::max(1, supercellX_);
        const int ny = std::max(1, supercellY_);
        const int nz = std::max(1, supercellZ_);
        const DVec3 blockCenter = cell.ToCart(DVec3(nx * 0.5, ny * 0.5, nz * 0.5));
        Aabb cellBounds;
        for (int i = 0; i < 8; ++i) {
            const DVec3 frac((i & 1) ? nx : 0.0, (i & 2) ? ny : 0.0, (i & 4) ? nz : 0.0);
            const DVec3 world = cell.ToCart(frac) - blockCenter;
            cellBounds.Expand(Vec3(static_cast<float>(world.x), static_cast<float>(world.y),
                                   static_cast<float>(world.z)));
        }
        if (cellBounds.Valid()) sceneBounds_ = cellBounds;
    }
    coordination_.assign(model.atoms.size(), 0);
    for (const SceneBond& bond : model.bonds) {
        if (bond.atomA >= 0 && bond.atomA < static_cast<int>(coordination_.size())) ++coordination_[bond.atomA];
        if (bond.atomB >= 0 && bond.atomB < static_cast<int>(coordination_.size())) ++coordination_[bond.atomB];
    }
    const bool fit = firstSceneForDocument_;
    renderer_.SetScene(std::move(model),
                       (structure_ && structure_->cell.valid) ? &structure_->cell : nullptr);
    hasScene_ = renderer_.HasScene();
    sceneRequest_ = 0;
    firstSceneForDocument_ = false;
    if (pendingSelectSource_ >= 0) {
        for (size_t i = 0; i < renderer_.Scene().atoms.size(); ++i) {
            if (renderer_.Scene().atoms[i].site == pendingSelectSource_) {
                selectedAtoms_.assign(1, static_cast<int>(i));
                break;
            }
        }
        pendingSelectSource_ = -1;
    }
    if (topology_) {
        UpdateTopologyNetwork();
        if (topologyRingHighlight_) UpdateTopologyTrace();
    }
    camera_.SetBoundsPassive(sceneBounds_);
    if (fit) {
        camera_.ResetView(true);
    }
    if (demoMeasurePending_ && renderer_.Scene().atoms.size() >= 2) {
        int a = 0;
        int b = 1;
        for (const SceneBond& bond : renderer_.Scene().bonds) {
            if (bond.atomA >= 0 && bond.atomB >= 0) {
                a = bond.atomA;
                b = bond.atomB;
                break;
            }
        }
        measureAnchors_.clear();
        measureAnchors_.push_back(a);
        measureAnchors_.push_back(b);
        CompleteMeasurement();
        selectedAtoms_.assign(1, a);
        demoMeasurePending_ = false;
    }
    UpdateWindowTitle();
}

void App::UpdatePerformance(float deltaSeconds) {
    fpsAccumulator_ += deltaSeconds;
    ++fpsFrames_;
    if (fpsAccumulator_ >= 0.35) {
        fps_ = static_cast<float>(fpsFrames_ / fpsAccumulator_);
        fpsAccumulator_ = 0.0;
        fpsFrames_ = 0;
        fpsHistory_.push_back(fps_);
        if (fpsHistory_.size() > 120) fpsHistory_.pop_front();
    }
    const float frameMs = deltaSeconds * 1000.0f;
    cpuFrameMs_ = Damp(cpuFrameMs_, frameMs, 0.4f, deltaSeconds);
    smoothedFrameMs_ = smoothedFrameMs_ * 0.9f + frameMs * 0.1f;
    // Dynamic resolution: spend spare GPU time on supersampling and back off
    // when the GPU timer approaches a 14 ms budget.
    if (dynamicResolution_) {
        dynamicTimer_ += deltaSeconds;
        if (dynamicTimer_ >= 0.5f) {
            dynamicTimer_ = 0.0f;
            if (smoothedGpuMs_ > 14.0f && dynamicScale_ > 0.60f) {
                dynamicScale_ = std::max(0.60f, dynamicScale_ - 0.05f);
            } else if (smoothedGpuMs_ < 9.0f && dynamicScale_ < 1.25f) {
                dynamicScale_ = std::min(1.25f, dynamicScale_ + 0.05f);
            }
        }
        settings_.renderScale = dynamicScale_;
    } else {
        settings_.renderScale = userRenderScale_;
    }
    frameHistory_.push_back(frameMs);
    if (frameHistory_.size() > 120) frameHistory_.pop_front();
    float gpuMs = static_cast<float>(renderer_.Stats().gpuSceneMs + renderer_.Stats().gpuPostMs);
    if (gpuMs <= 0.0f) gpuMs = smoothedGpuMs_ > 0.0f ? smoothedGpuMs_ : frameMs * 0.55f;
    smoothedGpuMs_ = smoothedGpuMs_ * 0.85f + gpuMs * 0.15f;
    gpuHistory_.push_back(gpuMs);
    if (gpuHistory_.size() > 120) gpuHistory_.pop_front();
    cpuHistory_.push_back(uiBuildMs_ + renderCpuMs_);
    if (cpuHistory_.size() > 120) cpuHistory_.pop_front();
    if (!toastText_.empty() && timeSeconds_ > toastExpiry_) toastText_.clear();
    if (!statusText_.empty() && timeSeconds_ > statusExpiry_) statusText_.clear();
}

// ----------------------------------------------------------------------------- input
void App::OnWindowResize(int width, int height) {
    width_ = std::max(1, width);
    height_ = std::max(1, height);
    wantsRender_ = true;
}

void App::OnWindowDpiChanged(float scale) { dpiScale_ = scale; }

void App::OnWindowRenderRequest() { wantsRender_ = true; }

void App::OnWindowMouseMove(float x, float y) {
    mousePos_ = Vec2(x, y);
    mouseInside_ = true;
}

void App::OnWindowMouseLeave() { mouseInside_ = false; }

void App::OnWindowMouseButton(int button, bool down, float x, float y) {
    if (button < 0 || button > 2) return;
    mousePos_ = Vec2(x, y);
    mouseDownState_[button] = down;
    if (down) {
        pendingPress_[button] = true;
        if (button == 0 && timeSeconds_ - lastClickTime_ < 0.36 &&
            Length(mousePos_ - lastClickPos_) < Scale(6.0f)) {
            pendingDoubleClick_ = true;
            doubleClickLatch_ = true;
        }
        lastClickTime_ = timeSeconds_;
        lastClickPos_ = mousePos_;
    } else {
        pendingRelease_[button] = true;
    }
}

void App::OnWindowMouseWheel(float x, float y, float delta, bool horizontal) {
    mousePos_ = Vec2(x, y);
    if (horizontal) horizontalWheelAccumulator_ += delta;
    else wheelAccumulator_ += delta;
}

void App::OnWindowKey(int vk, bool down, bool repeat) {
    if (!down) return;
    if (!repeat) pendingKeys_.push_back(vk);
    if (vk == VK_ESCAPE) {
        if (editAtomOpen_ || editCellOpen_) {
            editAtomOpen_ = false;
            editCellOpen_ = false;
            ui_.ClearFocus();
        } else if (exportMenuOpen_) {
            exportMenuOpen_ = false;
        } else if (showLibrary_) {
            showLibrary_ = false;
        } else if (!measureAnchors_.empty()) {
            measureAnchors_.clear();
        } else if (measureMode_) {
            measureMode_ = false;
        } else {
            ClearSelection();
        }
    }
}

void App::OnWindowChar(wchar_t ch) {
    if (ch >= 32 || ch == 8 || ch == 13) pendingChars_.push_back(ch);
}

void App::OnWindowFilesDropped(const std::vector<std::wstring>& files) {
    if (!files.empty()) OpenStructure(files.front());
}

void App::OnWindowActivate(bool active) {
    activeWindow_ = active;
    for (int i = 0; i < 3; ++i) mouseDownState_[i] = false;
    cameraDragButton_ = -1;
    doubleClickLatch_ = false;
}

void App::OnWindowCloseRequest() {
    quit_ = true;
}

// ----------------------------------------------------------------------------- shortcuts
void App::HandleShortcut(int vk, bool repeat) {
    (void)vk;
    (void)repeat;
    if (ui_.TextInputFocused()) return;
    if (showLibrary_ || editAtomOpen_ || editCellOpen_) return;
    const bool ctrl = uiInput_.ctrl;
    const bool shift = uiInput_.shift;
    const auto pressed = [this](int key) {
        return std::find(uiInput_.keysPressed.begin(), uiInput_.keysPressed.end(), key) !=
               uiInput_.keysPressed.end();
    };
    if (ctrl && pressed('O')) OpenFileDialogAction();
    if (ctrl && pressed('L')) OpenLibraryModal();
    if (ctrl && pressed('S')) ExportPngAction();
    if (ctrl && pressed('Z')) Undo();
    if (ctrl && pressed('Y')) Redo();
    if (ctrl && pressed('E')) OpenEditCellModal();
    if (pressed(VK_F2)) OpenEditAtomModal(false);
    if (ctrl && pressed('C')) CopyMeasurements();
    if (ctrl && pressed('A')) {
        selectedAtoms_.clear();
        for (size_t i = 0; i < renderer_.Scene().atoms.size(); ++i) {
            selectedAtoms_.push_back(static_cast<int>(i));
        }
    }
    if (pressed(VK_F1)) {
        if (panelTab_ == PanelTab::Performance && panelOpen_) {
            panelOpen_ = false;
        } else {
            panelTab_ = PanelTab::Performance;
            panelOpen_ = true;
            panelScroll_ = 0.0f;
        }
    }
    if (pressed(VK_F5)) {
        std::string error;
        const bool ok = renderer_.ReloadShaders(&error) && uiRenderer_.ReloadShaders(&error);
        if (ok) {
            SetStatus(T("着色器已重新加载", "Shaders reloaded"), 3.0);
        } else {
            toastText_ = error.substr(0, 240);
            toastExpiry_ = timeSeconds_ + 8.0;
        }
    }
    if (pressed(VK_F11)) window_.ToggleMaximize();
    if (pressed(VK_F12)) {
        windowCapturePending_ = true;
        windowCapturePath_ = (std::filesystem::path(executableDirectory_) / L"crystal++-screenshot.png").wstring();
        windowCaptureDue_ = timeSeconds_;
        windowCaptureQuit_ = false;
    }
    if (!ctrl && pressed('R')) ResetView(true);
    if (!ctrl && pressed('F')) ResetView(true);
    if (pressed(VK_HOME)) {
        camera_.ResetView(true);
    }
    const Rect viewport = ViewportRect();
    const Vec2 vpCenter(viewport.w * 0.5f, viewport.h * 0.5f);
    if (!ctrl && pressed('1')) camera_.SetAxisView(0, true);
    if (!ctrl && pressed('2')) camera_.SetAxisView(1, true);
    if (!ctrl && pressed('3')) camera_.SetAxisView(2, true);
    if (!ctrl && pressed('4')) camera_.SetAxisView(3, true);
    if (!ctrl && pressed('5')) camera_.SetAxisView(4, true);
    if (!ctrl && pressed('6')) camera_.SetAxisView(5, true);
    if (!ctrl && pressed('0')) camera_.SetIsometric(true);
    if (pressed(VK_ADD) || pressed(VK_OEM_PLUS)) camera_.Zoom(1.0f, vpCenter);
    if (pressed(VK_SUBTRACT) || pressed(VK_OEM_MINUS)) camera_.Zoom(-1.0f, vpCenter);
    if (pressed(VK_LEFT)) camera_.Orbit(-8.0f * dpiScale_, 0.0f);
    if (pressed(VK_RIGHT)) camera_.Orbit(8.0f * dpiScale_, 0.0f);
    if (pressed(VK_UP)) camera_.Orbit(0.0f, -6.0f * dpiScale_);
    if (pressed(VK_DOWN)) camera_.Orbit(0.0f, 6.0f * dpiScale_);
    if (!ctrl && pressed('D')) {
        measureMode_ = true;
        measureKind_ = 0;
        measureAnchors_.clear();
    }
    if (!ctrl && pressed('A')) {
        measureMode_ = true;
        measureKind_ = 1;
        measureAnchors_.clear();
    }
    if (!ctrl && pressed('M')) measureMode_ = !measureMode_;
    if (!ctrl && pressed('T')) {
        settings_.style = (settings_.style + 1) % 3;
    }
    if (!ctrl && pressed('P')) settings_.orthographic = !settings_.orthographic;
    if (!ctrl && pressed('B')) settings_.showBonds = !settings_.showBonds;
    if (!ctrl && pressed('C')) settings_.showCell = !settings_.showCell;
    if (!ctrl && pressed('H')) settings_.showLabels = !settings_.showLabels;
    if (!ctrl && pressed('L')) ToggleLanguage();
    if (!ctrl && pressed('G')) showPerformanceOverlay_ = !showPerformanceOverlay_;
    if (pressed(VK_TAB)) panelOpen_ = !panelOpen_;
    if (pressed(VK_DELETE)) {
        if (!selectedAtoms_.empty()) ClearSelection();
        else if (!measurements_.empty()) measurements_.pop_back();
    }
    if (shift && pressed('F')) FocusSelection();
}

// ----------------------------------------------------------------------------- data
void App::OpenFileDialogAction() {
    const std::vector<platform::FileFilter> filters = {
        {L"晶体结构 (*.cif;*.xyz;*.vesta;*.vta)", L"*.cif;*.xyz;*.vesta;*.vta"},
        {L"CIF (*.cif)", L"*.cif"},
        {L"XYZ (*.xyz)", L"*.xyz"},
        {L"VESTA (*.vesta)", L"*.vesta"},
        {L"所有文件 (*.*)", L"*.*"},
    };
    if (auto path = platform::OpenFileDialog(window_.hwnd(), filters,
                                             Utf8ToWide(T("打开晶体结构", "Open crystal structure")))) {
        OpenStructure(*path);
    }
}

void App::OpenStructure(const std::wstring& path) {
    auto structure = std::make_shared<Structure>();
    ParseError error;
    ParseOptions parseOptions;
    if (!LoadStructureFile(path, *structure, error, parseOptions)) {
        toastText_ = "无法打开文件 · " + error.message;
        toastExpiry_ = timeSeconds_ + 6.0;
        SetStatus(T("打开失败", "Open failed"), 4.0);
        return;
    }
    pipeline_.Cancel();
    renderer_.ClearScene();
    hasScene_ = false;
    structure_ = structure;
    currentPath_ = path;
    documentTitle_ = WideToUtf8(platform::FileName(path));
    documentSubtitle_ = structure_->cellContents.empty() ? structure_->formula : structure_->cellContents;
    supercellX_ = supercellY_ = supercellZ_ = 1;
    includeBoundary_ = false;
    completeCell_ = true;
    buildPolyhedra_ = false;
    selectedAtoms_.clear();
    measureAnchors_.clear();
    measurements_.clear();
    undoStack_.clear();
    redoStack_.clear();
    atomsEdited_ = false;
    modified_ = false;
    pendingSelectSource_ = -1;
    ClearTopology();
    hoveredAtom_ = -1;
    firstSceneForDocument_ = true;
    polyCenterZ_ = DefaultPolyhedronCenterZ(*structure_);
    availableElements_.clear();
    for (const auto& entry : structure_->elementCounts) availableElements_.push_back(entry.first);
    std::sort(availableElements_.begin(), availableElements_.end(), [this](int a, int b) {
        return structure_->elementCounts.at(a) > structure_->elementCounts.at(b);
    });
    polyCenterChoice_ = 0;
    for (size_t i = 0; i < availableElements_.size(); ++i) {
        if (availableElements_[i] == polyCenterZ_) polyCenterChoice_ = static_cast<int>(i);
    }
    bonding_ = BondingOptions{};
    // LoadStructureFile already built the bond table with default BondingOptions.
    // Small unit cells look considerably better as a 2x2x2 crystal block.
    if (structure_->atoms.size() > 0 && structure_->atoms.size() <= 20) {
        supercellX_ = supercellY_ = supercellZ_ = 2;
    }

    RequestSceneRebuild(true);
    UpdateWindowTitle();
    SetStatus(T("已载入", "Loaded"), 3.0);
}

void App::RequestSceneRebuild(bool immediate) {
    (void)immediate;
    if (!structure_) return;
    sceneParams_.supercell = IVec3(std::max(1, supercellX_), std::max(1, supercellY_), std::max(1, supercellZ_));
    sceneParams_.includeBoundary = includeBoundary_;
    sceneParams_.completeCell = completeCell_;
    sceneParams_.buildPolyhedra = buildPolyhedra_;
    sceneParams_.polyhedronCenterZ = polyCenterZ_;
    sceneParams_.bonding = bonding_;
    auto copy = std::make_shared<Structure>(*structure_);
    sceneRequest_ = pipeline_.Request(std::move(copy), sceneParams_);
    lastRequestTime_ = NowSeconds();
    sceneDirty_ = false;
}

void App::RebuildBondsNow() {
    if (!structure_) return;
    ClearTopology();
    BondingReport report;
    RebuildBondTable(*structure_, bonding_, &report);
    for (int atom : selectedAtoms_) (void)atom;
    RequestSceneRebuild(true);
    SetStatus(report.summary, 4.0);
}

// ----------------------------------------------------------------------------- picking
int App::PickAtom(const Vec2& mouse) const {
    const Rect viewport = ViewportRect();
    if (!viewport.Contains(mouse)) return -1;
    return renderer_.PickAtom(camera_, mouse - viewport.Min(), nullptr);
}

Vec3 App::AtomWorldPosition(int sceneAtom) const {
    const auto& atoms = renderer_.Scene().atoms;
    if (sceneAtom < 0 || sceneAtom >= static_cast<int>(atoms.size())) return Vec3(0, 0, 0);
    return atoms[static_cast<size_t>(sceneAtom)].pos;
}

std::string App::AtomLabel(int sceneAtom) const {
    const auto& atoms = renderer_.Scene().atoms;
    if (sceneAtom < 0 || sceneAtom >= static_cast<int>(atoms.size())) return {};
    const SceneAtom& atom = atoms[static_cast<size_t>(sceneAtom)];
    const ElementInfo& element = GetElement(atom.z);
    std::string label = element.symbol;
    if (structure_ && atom.site >= 0 && atom.site < static_cast<int>(structure_->atoms.size())) {
        const int site = structure_->atoms[static_cast<size_t>(atom.site)].site;
        if (site >= 0 && site < static_cast<int>(structure_->sites.size())) {
            label = structure_->sites[static_cast<size_t>(site)].label;
        }
    }
    return label;
}

void App::UpdateHover() {
    const Rect viewport = ViewportRect();
    if (!mouseInside_ || !viewport.Contains(uiInput_.mouse) || ui_.AnyHover() || cameraDragButton_ >= 0) {
        hoveredAtom_ = -1;
        return;
    }
    hoveredAtom_ = PickAtom(uiInput_.mouse);
}

void App::HandleViewportClick(float x, float y, bool doubleClick) {
    const int atom = PickAtom(Vec2(x, y));
    if (atom < 0) {
        if (!uiInput_.ctrl) {
            selectedAtoms_.clear();
            measureAnchors_.clear();
        }
        return;
    }
    if (measureMode_) {
        measureAnchors_.push_back(atom);
        const size_t need = measureKind_ == 1 ? 3 : 2;
        if (measureAnchors_.size() >= need) CompleteMeasurement();
        return;
    }
    if (doubleClick) {
        selectedAtoms_.assign(1, atom);
        FocusSelection();
        return;
    }
    if (uiInput_.ctrl) {
        auto it = std::find(selectedAtoms_.begin(), selectedAtoms_.end(), atom);
        if (it != selectedAtoms_.end()) selectedAtoms_.erase(it);
        else selectedAtoms_.push_back(atom);
    } else {
        selectedAtoms_.assign(1, atom);
    }
}

void App::CompleteMeasurement() {
    if (measureAnchors_.size() < 2) return;
    if (measureKind_ == 1 && measureAnchors_.size() >= 3) {
        Measurement m;
        m.kind = 1;
        m.a = AtomLabel(measureAnchors_[0]);
        m.b = AtomLabel(measureAnchors_[1]);
        m.c = AtomLabel(measureAnchors_[2]);
        m.pa = AtomWorldPosition(measureAnchors_[0]);
        m.pb = AtomWorldPosition(measureAnchors_[1]);
        m.pc = AtomWorldPosition(measureAnchors_[2]);
        const Vec3 u = Normalize(m.pa - m.pb);
        const Vec3 v = Normalize(m.pc - m.pb);
        m.value = Degrees(std::acos(Clamp(Dot(u, v), -1.0f, 1.0f)));
        measurements_.push_back(m);
    } else {
        Measurement m;
        m.kind = 0;
        m.a = AtomLabel(measureAnchors_[0]);
        m.b = AtomLabel(measureAnchors_[1]);
        m.pa = AtomWorldPosition(measureAnchors_[0]);
        m.pb = AtomWorldPosition(measureAnchors_[1]);
        m.pc = m.pb;
        m.value = Length(m.pb - m.pa);
        measurements_.push_back(m);
    }
    measureAnchors_.clear();
    SetStatus(T("测量已记录", "Measurement recorded"), 2.0);
}

void App::FocusSelection() {
    if (selectedAtoms_.empty()) return;
    Vec3 center(0, 0, 0);
    for (int atom : selectedAtoms_) center += AtomWorldPosition(atom);
    center = center / static_cast<float>(selectedAtoms_.size());
    const float radius = std::max(2.0f, renderer_.SceneRadius() * 0.25f);
    camera_.Focus(center, radius * 2.4f, true);
}

std::vector<gfx::MeasureVisual> App::BuildMeasureVisuals() const {
    std::vector<gfx::MeasureVisual> visuals;
    for (const Measurement& m : measurements_) {
        gfx::MeasureVisual visual;
        visual.kind = m.kind;
        visual.a = m.pa;
        visual.b = m.pb;
        visual.c = m.pc;
        visuals.push_back(visual);
    }
    if (!measureAnchors_.empty()) {
        gfx::MeasureVisual pending;
        pending.kind = 0;
        pending.pending = true;
        pending.a = AtomWorldPosition(measureAnchors_[0]);
        if (measureAnchors_.size() >= 2) {
            pending.b = AtomWorldPosition(measureAnchors_[1]);
            visuals.push_back(pending);
            if (measureKind_ == 1 && hoveredAtom_ >= 0) {
                gfx::MeasureVisual second;
                second.kind = 0;
                second.pending = true;
                second.a = AtomWorldPosition(measureAnchors_[1]);
                second.b = AtomWorldPosition(hoveredAtom_);
                visuals.push_back(second);
            }
        } else if (hoveredAtom_ >= 0) {
            pending.b = AtomWorldPosition(hoveredAtom_);
            visuals.push_back(pending);
        }
    }
    return visuals;
}

// ----------------------------------------------------------------------------- actions
void App::ResetView(bool animate) {
    if (sceneBounds_.Valid()) camera_.SetBounds(sceneBounds_, animate);
    if (animate) camera_.ResetView(true);
}

void App::ClearSelection() {
    selectedAtoms_.clear();
    measureAnchors_.clear();
}

void App::ClearMeasurements() {
    measurements_.clear();
    measureAnchors_.clear();
}

void App::CopyMeasurements() {
    std::string text;
    for (const Measurement& m : measurements_) {
        if (m.kind == 0) {
            text += FormatNumber(m.value, 3) + " A\t" + m.a + " - " + m.b + "\r\n";
        } else {
            text += FormatNumber(m.value, 2) + " deg\t" + m.a + " - " + m.b + " - " + m.c + "\r\n";
        }
    }
    if (text.empty()) {
        SetStatus(T("没有测量结果", "No measurements"), 2.0);
        return;
    }
    platform::CopyTextToClipboard(window_.hwnd(), Utf8ToWide(text));
    SetStatus(T("测量结果已复制", "Measurements copied"), 2.5);
}

// ----------------------------------------------------------------------------- topology
int App::SelectedUnitCellAtom() const {
    if (!structure_ || structure_->atoms.empty()) return -1;
    if (selectedAtoms_.empty()) return 0;
    const int sceneIndex = selectedAtoms_.front();
    const auto& sceneAtoms = renderer_.Scene().atoms;
    if (sceneIndex >= 0 && static_cast<size_t>(sceneIndex) < sceneAtoms.size()) {
        const int source = sceneAtoms[static_cast<size_t>(sceneIndex)].site;
        if (source >= 0 && static_cast<size_t>(source) < structure_->atoms.size()) return source;
    }
    if (sceneIndex >= 0 && static_cast<size_t>(sceneIndex) < structure_->atoms.size()) return sceneIndex;
    return 0;
}

const LocalTopology& App::EnsureLocalTopology(int site) {
    if (!topology_ || site < 0 || !structure_ || static_cast<size_t>(site) >= structure_->atoms.size()) {
        topologyLocal_ = LocalTopology{};
        topologyLocalSite_ = -1;
        return topologyLocal_;
    }
    if (topologyLocalSite_ == site) return topologyLocal_;
    try {
        topologyLocal_ = AnalyzeSite(*topology_, site);
        topologyLocalSite_ = site;
    } catch (...) {
        topologyLocal_ = LocalTopology{};
        topologyLocalSite_ = -1;
    }
    return topologyLocal_;
}

void App::ClearTopology() {
    topology_.reset();
    topologySite_ = -1;
    topologyLocal_ = LocalTopology{};
    topologyLocalSite_ = -1;
    topologyRingHighlight_ = false;
    topologySupplied_ = false;
    topologyOnlyNet_ = -1;
    topologyTracePoints_.clear();
    renderer_.SetTopologyTrace({}, false);
    renderer_.SetTopologyNetwork({});
}

void App::AnalyzeTopologyNow() {
    if (!structure_ || structure_->atoms.empty()) {
        SetStatus(T("没有可分析的结构", "No structure to analyze"), 2.5);
        return;
    }
    if (!structure_->periodic) {
        SetStatus(T("拓扑分析需要周期性晶胞", "Topology needs a periodic cell"), 3.0);
        return;
    }
    std::vector<Bond> edges = structure_->bonds;
    topologySupplied_ = false;
    if (!currentPath_.empty()) {
        std::filesystem::path companion(currentPath_);
        companion.replace_extension(L".clnet");
        std::ifstream table(companion, std::ios::binary);
        if (table) {
            try {
                edges = ReadNetEdges(table, *structure_);
                topologySupplied_ = true;
            } catch (const std::exception& error) {
                toastText_ = error.what();
                toastExpiry_ = timeSeconds_ + 5.0;
            }
        }
    }
    try {
        topology_ = std::make_shared<PeriodicTopology>(AnalyzeTopology(*structure_, edges));
        topology_->supplied = topologySupplied_;
        topologyOnlyNet_ = -1;
        topologyLocal_ = LocalTopology{};
        topologyLocalSite_ = -1;
        topologySite_ = SelectedUnitCellAtom();
        EnsureLocalTopology(topologySite_);
        if (topologyRingHighlight_) {
            UpdateTopologyTrace();
        } else {
            renderer_.SetTopologyTrace({}, false);
        }
        UpdateTopologyNetwork();
        SetStatus(T("已分析周期网络", "Periodic topology analyzed"), 3.0);
    } catch (const std::exception& error) {
        topology_.reset();
        topologySite_ = -1;
        topologyLocal_ = LocalTopology{};
        topologyLocalSite_ = -1;
        topologyRingHighlight_ = false;
        renderer_.SetTopologyTrace({}, false);
        toastText_ = error.what();
        toastExpiry_ = timeSeconds_ + 6.0;
        SetStatus(T("拓扑分析失败", "Topology analysis failed"), 3.0);
    }
}

void App::UpdateTopologyTrace() {
    if (!topology_ || !structure_ || !structure_->cell.valid || topologySite_ < 0 || !topologyRingHighlight_) {
        topologyTracePoints_.clear();
        renderer_.SetTopologyTrace({}, false);
        return;
    }
    const LocalTopology& local = EnsureLocalTopology(topologySite_);
    if (local.limited || local.ringPath.size() < 3) {
        topologyTracePoints_.clear();
        renderer_.SetTopologyTrace({}, false);
        return;
    }
    const auto& sceneStats = renderer_.Scene().stats;
    const int nx = std::max(1, hasScene_ && sceneStats.supercellX > 0 ? sceneStats.supercellX : supercellX_);
    const int ny = std::max(1, hasScene_ && sceneStats.supercellY > 0 ? sceneStats.supercellY : supercellY_);
    const int nz = std::max(1, hasScene_ && sceneStats.supercellZ > 0 ? sceneStats.supercellZ : supercellZ_);
    const DVec3 blockCenter = structure_->cell.ToCart(DVec3(nx * 0.5, ny * 0.5, nz * 0.5));
    std::vector<Vec3> points;
    points.reserve(local.ringPath.size());
    for (const NetVertex& vertex : local.ringPath) {
        if (vertex.atom < 0 || static_cast<size_t>(vertex.atom) >= structure_->atoms.size()) continue;
        const DVec3 frac = structure_->atoms[static_cast<size_t>(vertex.atom)].frac +
                           DVec3(static_cast<double>(vertex.cell[0]), static_cast<double>(vertex.cell[1]),
                                 static_cast<double>(vertex.cell[2]));
        const DVec3 world = structure_->cell.ToCart(frac) - blockCenter;
        points.emplace_back(static_cast<float>(world.x), static_cast<float>(world.y),
                            static_cast<float>(world.z));
    }
    topologyTracePoints_ = points;
    renderer_.SetTopologyTrace(std::move(points), true);
}

void App::UpdateTopologyNetwork() {
    if (!topology_ || !structure_ || !structure_->cell.valid) {
        renderer_.SetTopologyNetwork({});
        return;
    }
    const auto& sceneStats = renderer_.Scene().stats;
    const int cellX = std::max(1, hasScene_ && sceneStats.supercellX > 0 ? sceneStats.supercellX : supercellX_);
    const int cellY = std::max(1, hasScene_ && sceneStats.supercellY > 0 ? sceneStats.supercellY : supercellY_);
    const int cellZ = std::max(1, hasScene_ && sceneStats.supercellZ > 0 ? sceneStats.supercellZ : supercellZ_);
    const DVec3 blockCenter = structure_->cell.ToCart(DVec3(cellX * 0.5, cellY * 0.5, cellZ * 0.5));
    std::vector<gfx::TopologySegment> segments;
    // Draw one copy per displayed cell so translationally distinct nets show up
    // with their own colour inside a supercell.
    segments.reserve(topology_->edges.size() * static_cast<size_t>(cellX * cellY * cellZ));
    for (const Bond& edge : topology_->edges) {
        if (edge.a < 0 || edge.b < 0 || static_cast<size_t>(edge.a) >= structure_->atoms.size() ||
            static_cast<size_t>(edge.b) >= structure_->atoms.size()) {
            continue;
        }
        const DVec3 baseA = structure_->cell.ToCart(structure_->atoms[static_cast<size_t>(edge.a)].frac) - blockCenter;
        const DVec3 baseB = structure_->cell.ToCart(structure_->atoms[static_cast<size_t>(edge.b)].frac) - blockCenter;
        for (int ix = 0; ix < cellX; ++ix) {
            for (int iy = 0; iy < cellY; ++iy) {
                for (int iz = 0; iz < cellZ; ++iz) {
                    const Translation total{edge.shift.x + ix, edge.shift.y + iy, edge.shift.z + iz};
                    const int64_t netId = topology_->NetId(edge.a, total);
                    if (topologyOnlyNet_ >= 0 && netId != topologyOnlyNet_) continue;
                    const DVec3 offsetA = structure_->cell.ToCart(
                        DVec3(static_cast<double>(ix), static_cast<double>(iy), static_cast<double>(iz)));
                    const DVec3 offsetB = structure_->cell.ToCart(
                        DVec3(static_cast<double>(total[0]), static_cast<double>(total[1]),
                              static_cast<double>(total[2])));
                    const Vec3 a(static_cast<float>(baseA.x + offsetA.x),
                                 static_cast<float>(baseA.y + offsetA.y),
                                 static_cast<float>(baseA.z + offsetA.z));
                    const Vec3 b(static_cast<float>(baseB.x + offsetB.x),
                                 static_cast<float>(baseB.y + offsetB.y),
                                 static_cast<float>(baseB.z + offsetB.z));
                    const uint32_t packed = NetColor(netId);
                    const Color color(static_cast<float>((packed >> 16) & 0xFF) / 255.0f,
                                      static_cast<float>((packed >> 8) & 0xFF) / 255.0f,
                                      static_cast<float>(packed & 0xFF) / 255.0f, 0.90f);
                    segments.push_back({a, b, color});
                }
            }
        }
    }
    renderer_.SetTopologyNetwork(std::move(segments));
}

void App::SyncTopologySelection() {
    if (!topology_) return;
    const int wanted = SelectedUnitCellAtom();
    if (wanted == topologySite_) return;
    topologySite_ = wanted;
    EnsureLocalTopology(topologySite_);
    if (topologyRingHighlight_) UpdateTopologyTrace();
}

void App::ImportTopologyTable() {
    if (!structure_) return;
    const std::vector<platform::FileFilter> filters = {{L"周期连接表 (*.clnet)", L"*.clnet"}};
    auto path = platform::OpenFileDialog(window_.hwnd(), filters,
                                         Utf8ToWide(T("导入周期连接表", "Import periodic edge table")));
    if (!path) return;
    std::ifstream table(*path, std::ios::binary);
    if (!table) {
        SetStatus(T("无法读取连接表", "Cannot read edge table"), 3.0);
        return;
    }
    try {
        const std::vector<Bond> edges = ReadNetEdges(table, *structure_);
        topology_ = std::make_shared<PeriodicTopology>(AnalyzeTopology(*structure_, edges));
        topology_->supplied = true;
        topologySupplied_ = true;
        topologyOnlyNet_ = -1;
        topologyLocal_ = LocalTopology{};
        topologyLocalSite_ = -1;
        topologySite_ = SelectedUnitCellAtom();
        EnsureLocalTopology(topologySite_);
        UpdateTopologyNetwork();
        UpdateTopologyTrace();
        SetStatus(T("连接表已导入", "Edge table imported"), 3.0);
    } catch (const std::exception& error) {
        toastText_ = error.what();
        toastExpiry_ = timeSeconds_ + 6.0;
        SetStatus(T("连接表导入失败", "Edge table import failed"), 3.0);
    }
}

void App::ExportTopologyTable() {
    if (!structure_ || !topology_) {
        SetStatus(T("请先分析拓扑", "Analyze the topology first"), 2.5);
        return;
    }
    const std::vector<platform::FileFilter> filters = {{L"周期连接表 (*.clnet)", L"*.clnet"}};
    const std::wstring base = currentPath_.empty() ? L"crystal++" : platform::FileStem(currentPath_);
    auto path = platform::SaveFileDialog(window_.hwnd(), filters,
                                         Utf8ToWide(T("导出周期连接表", "Export periodic edge table")),
                                         base + L".clnet", L"clnet");
    if (!path) return;
    std::ostringstream text;
    WriteNetEdges(text, *structure_, topology_->edges);
    std::ofstream table(*path, std::ios::binary);
    table << text.str();
    table.close();
    if (!table) {
        SetStatus(T("连接表导出失败", "Edge table export failed"), 3.0);
        return;
    }
    SetStatus(T("连接表已导出", "Edge table exported"), 3.0);
}
bool App::SaveStructureForExport(bool cif, const std::wstring& path, std::string* error) {
    if (!structure_) {
        if (error) *error = "no structure";
        return false;
    }
    if (cif && atomsEdited_) {
        // Atom edits break the original asymmetric unit. Write the edited
        // expanded cell as a P1 structure instead of silently discarding them.
        Structure exported = *structure_;
        exported.sites.clear();
        exported.sites.reserve(exported.atoms.size());
        for (size_t i = 0; i < exported.atoms.size(); ++i) {
            const Atom& atom = exported.atoms[i];
            AtomSite site;
            site.label = GetElement(atom.z).symbol + std::to_string(i + 1);
            site.element = GetElement(atom.z).symbol;
            site.z = atom.z;
            site.frac = atom.frac;
            site.cart = atom.cart;
            site.occupancy = atom.occupancy;
            site.hasCartesian = true;
            exported.sites.push_back(std::move(site));
        }
        exported.symmetryOps.clear();
        exported.spaceGroupNumber = 1;
        exported.spaceGroupName = "P 1";
        exported.hallName.clear();
        exported.symmetryExpanded = false;
        exported.formula = exported.cellContents;
        return SaveStructureToCif(exported, path, error);
    }
    return cif ? SaveStructureToCif(*structure_, path, error)
               : SaveStructureToXyz(*structure_, path, error);
}
void App::ExportStructureAction(int format) {
    if (!structure_) {
        SetStatus(T("没有可导出的结构", "No structure to export"), 2.5);
        return;
    }
    const bool cif = format == 0;
    const std::vector<platform::FileFilter> filters =
        cif ? std::vector<platform::FileFilter>{{L"CIF 晶体文件 (*.cif)", L"*.cif"}}
            : std::vector<platform::FileFilter>{{L"XYZ 坐标文件 (*.xyz)", L"*.xyz"}};
    const std::wstring base = currentPath_.empty() ? L"crystal++" : platform::FileStem(currentPath_);
    const std::wstring suggested = base + (cif ? L"-crystal.cif" : L"-cell.xyz");
    auto path = platform::SaveFileDialog(window_.hwnd(), filters,
                                         Utf8ToWide(T("导出结构", "Export structure")), suggested,
                                         cif ? L"cif" : L"xyz");
    if (!path) return;
    std::string error;
    const bool ok = SaveStructureForExport(cif, *path, &error);
    if (ok) {
        SetStatus(T("结构已导出", "Structure exported"), 4.0);
    } else {
        toastText_ = error.empty() ? T("结构导出失败", "Structure export failed") : error;
        toastExpiry_ = timeSeconds_ + 6.0;
        SetStatus(T("导出失败", "Export failed"), 4.0);
    }
}
void App::ExportPngAction() {
    const std::vector<platform::FileFilter> filters = {{L"PNG 图像 (*.png)", L"*.png"}};
    const std::wstring base = currentPath_.empty() ? L"crystal++" : platform::FileStem(currentPath_);
    const std::wstring suggested = base + L"-" + std::to_wstring(exportScale_) + L"x.png";
    auto path = platform::SaveFileDialog(window_.hwnd(), filters,
                                         Utf8ToWide(T("导出高质量 PNG", "Export PNG")), suggested, L"png");
    if (!path) return;
    const Rect viewport = ViewportRect();
    const int w = static_cast<int>(viewport.w) * std::max(1, exportScale_);
    const int h = static_cast<int>(viewport.h) * std::max(1, exportScale_);
    std::string error;
    if (renderer_.CaptureHighResolution(camera_, static_cast<float>(timeSeconds_), w, h, *path, &error)) {
        SetStatus(T("PNG 已导出", "PNG exported"), 4.0);
    } else {
        toastText_ = error;
        toastExpiry_ = timeSeconds_ + 6.0;
        SetStatus(T("导出失败", "Export failed"), 4.0);
    }
}

void App::SetStatus(const std::string& text, double seconds) {
    statusText_ = text;
    statusExpiry_ = timeSeconds_ + seconds;
}

void App::ToggleLanguage() {
    language_ = language_ == Language::Chinese ? Language::English : Language::Chinese;
}

const char* App::T(const char* chinese, const char* english) const {
    return language_ == Language::Chinese ? chinese : english;
}

void App::CaptureWindowFrame(const std::wstring& path) {
    if (!glContext_.valid) return;
    std::vector<uint8_t> rgba(static_cast<size_t>(width_) * height_ * 4);
    gl::api.BindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    gl::api.ReadBuffer(GL_BACK);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width_, height_, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    std::string error;
    if (platform::SavePng(path, width_, height_, rgba.data(), &error)) {
        SetStatus(T("窗口截图已保存", "Window screenshot saved"), 3.0);
    } else {
        toastText_ = error;
        toastExpiry_ = timeSeconds_ + 6.0;
    }
}

void App::UpdateWindowTitle() {
    std::wstring title = L"crystal++";
    if (!currentPath_.empty()) title += L"  —  " + platform::FileName(currentPath_);
    if (modified_) title += L"  *";
    window_.SetTitle(title);
}

// ----------------------------------------------------------------------------- layout
Rect App::TitleBarRect() const {
    return Rect(0, 0, static_cast<float>(width_), Scale(theme::kToolbarHeight));
}

Rect App::StatusBarRect() const {
    const float h = Scale(theme::kStatusBarHeight);
    return Rect(0, static_cast<float>(height_) - h, static_cast<float>(width_), h);
}

Rect App::RailRect() const {
    const float top = TitleBarRect().h;
    return Rect(0, top, Scale(theme::kRailWidth), static_cast<float>(height_) - top - StatusBarRect().h);
}

Rect App::PanelRect() const {
    const Rect rail = RailRect();
    const float width = panelOpen_ ? Scale(panelWidth_) : 0.0f;
    return Rect(rail.Right(), rail.y, width, rail.h);
}

Rect App::ViewportRect() const {
    const Rect panel = PanelRect();
    const float x = panel.Right();
    return Rect(x, panel.y, static_cast<float>(width_) - x, panel.h);
}

}  // namespace cx::app
