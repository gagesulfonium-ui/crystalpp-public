// crystal++ — standalone rendering probe used during development to validate
// shaders and the post chain without the full application stack.
#include "app/Camera.h"
#include "core/ElementTable.h"
#include "core/Structure.h"
#include "gfx/GL.h"
#include "gfx/Renderer.h"

#include <windows.h>
#include <objbase.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace {

LRESULT CALLBACK ProbeProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

cx::SceneModel MakeDemoScene() {
    cx::SceneModel scene;
    const int elements[] = {6, 14, 26, 79, 16, 8, 22, 11, 17};
    const float spacing = 3.5f;
    for (int i = 0; i < 9; ++i) {
        const int cx = i % 3;
        const int cz = i / 3;
        cx::SceneAtom atom;
        atom.pos = cx::Vec3((cx - 1) * spacing, (i % 2 == 0 ? 0.25f : -0.2f), (cz - 1) * spacing);
        atom.z = elements[i];
        atom.site = i;
        atom.ao = 0.72f + 0.24f * (i % 3) / 2.0f;
        scene.atoms.push_back(atom);
        scene.bounds.Expand(atom.pos, 1.6f);
    }
    for (int i = 0; i < 9; ++i) {
        for (int j = i + 1; j < 9; ++j) {
            const cx::Vec3 d = scene.atoms[j].pos - scene.atoms[i].pos;
            if (cx::Length(d) > spacing * 1.35f) continue;
            cx::SceneBond bond;
            bond.a = scene.atoms[i].pos;
            bond.b = scene.atoms[j].pos;
            bond.atomA = i;
            bond.atomB = j;
            bond.za = scene.atoms[i].z;
            bond.zb = scene.atoms[j].z;
            bond.length = cx::Length(d);
            scene.bonds.push_back(bond);
        }
    }
    scene.center = scene.bounds.Center();
    scene.radius = scene.bounds.Radius();
    scene.stats.atoms = static_cast<int>(scene.atoms.size());
    scene.stats.bonds = static_cast<int>(scene.bonds.size());
    scene.stats.supercellX = 1;
    scene.stats.supercellY = 1;
    scene.stats.supercellZ = 1;
    return scene;
}

}  // namespace

// Run from the repository root to load assets/shaders.
int wmain(int argc, wchar_t** argv) {
    std::wstring output = L"probe.png";
    int width = 1600;
    int height = 1000;
    if (argc > 1) output = argv[1];
    if (argc > 3) {
        width = _wtoi(argv[2]);
        height = _wtoi(argv[3]);
    }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = ProbeProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"CrystalPPProbe";
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowExW(0, L"CrystalPPProbe", L"probe", WS_POPUP, 0, 0, 640, 480, nullptr, nullptr,
                                wc.hInstance, nullptr);
    if (!hwnd) {
        std::printf("window creation failed\n");
        return 1;
    }

    cx::gl::Context context;
    std::string error;
    if (!cx::gl::CreateContext(hwnd, 1, false, context, &error)) {
        std::printf("GL context failed: %s\n", error.c_str());
        return 1;
    }
    std::printf("GL %s | %s | %s\n", context.info.version.c_str(), context.info.renderer.c_str(),
                context.info.glslVersion.c_str());

    cx::gfx::Renderer renderer;
    const std::filesystem::path shaderDir = L"assets/shaders";
    if (!renderer.Initialize(&context, shaderDir, &error)) {
        std::printf("renderer init failed:\n%s\n", error.c_str());
        return 2;
    }
    cx::gfx::RenderSettings settings;
    settings.atomScale = 0.62f;
    settings.quality = 2;
    settings.msaaSamples = 4;
    renderer.SetSettings(settings);

    cx::SceneModel scene = MakeDemoScene();
    cx::Structure structure;
    structure.cell.SetFromParameters(13.0, 13.0, 13.0, 90.0, 90.0, 90.0);
    structure.cell.valid = true;
    renderer.SetScene(std::move(scene), &structure.cell);
    renderer.Resize(width, height);

    cx::Camera camera;
    camera.SetViewport(width, height, 1.0f);
    cx::Aabb bounds;
    bounds.Expand(renderer.SceneCenter(), renderer.SceneRadius());
    camera.SetBounds(bounds, false);
    camera.SetIsometric(false);

    const auto start = std::chrono::steady_clock::now();
    if (!renderer.CaptureHighResolution(camera, 1.25f, width, height, output, &error)) {
        std::printf("capture failed: %s\n", error.c_str());
        return 3;
    }
    const auto end = std::chrono::steady_clock::now();
    std::printf("wrote %ls (%dx%d) in %.1f ms\n", output.c_str(), width, height,
                std::chrono::duration<double, std::milli>(end - start).count());
    std::printf("stats: atoms=%d bonds=%d tris=%d draws=%d gpuScene=%.2fms gpuPost=%.2fms\n",
                renderer.Stats().atomInstances, renderer.Stats().bondInstances, renderer.Stats().polyTriangles,
                renderer.Stats().drawCalls, renderer.Stats().gpuSceneMs, renderer.Stats().gpuPostMs);
    renderer.Shutdown();
    cx::gl::DestroyContext(context);
    CoUninitialize();
    return 0;
}
