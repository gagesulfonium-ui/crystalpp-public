// crystal++ — application chrome: toolbar, module rail, status bar and the
// viewport HUD. The shell is deliberately flat and precise: graphite surfaces,
// one accent hue, thin separators and a strict type scale.
#include "app/App.h"

#include "core/Text.h"
#include "platform/Win32.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace cx::app {

namespace {

using gfx::FontFace;
using gfx::TextAlign;
using gfx::TextVAlign;

std::string Fixed(double value, int digits) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.*f", digits, value);
    return buffer;
}

std::string FormatCount(int value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%d", value);
    return buffer;
}

// Small crystal mark used in the toolbar and empty state.
void DrawGemMark(gfx::UiRenderer& r, const Rect& rect, const Color& color) {
    const Vec2 c = rect.Center();
    const float w = rect.w;
    const float h = rect.h;
    const Vec2 top(c.x, rect.y);
    const Vec2 bottom(c.x, rect.Bottom());
    const Vec2 left(rect.x, rect.y + h * 0.42f);
    const Vec2 right(rect.Right(), rect.y + h * 0.58f);
    const Color soft = color.WithAlpha(0.45f);
    r.Line(top, left, 1.4f, color);
    r.Line(top, right, 1.4f, color);
    r.Line(left, bottom, 1.4f, color);
    r.Line(right, bottom, 1.4f, color);
    r.Line(left, Vec2(c.x, rect.y + h * 0.56f), 1.1f, soft);
    r.Line(right, Vec2(c.x, rect.y + h * 0.56f), 1.1f, soft);
    r.Line(top, Vec2(c.x, rect.y + h * 0.56f), 1.1f, soft);
    r.Line(bottom, Vec2(c.x, rect.y + h * 0.56f), 1.1f, soft);
}

}  // namespace

// ----------------------------------------------------------------------------- composition
void App::DrawUi() {
    const bool modalOpen = editAtomOpen_ || editCellOpen_ || showLibrary_;
    ui_.SetInputBlocked(modalOpen);
    DrawTitleBar(TitleBarRect());
    DrawRail(RailRect());
    if (panelOpen_ && PanelRect().w > 1.0f) DrawPanel(PanelRect());
    const Rect viewport = ViewportRect();
    DrawViewportOverlay(viewport);
    if (!topologyTracePoints_.empty()) {
        for (const Vec3& point : topologyTracePoints_) {
            Vec2 projected;
            if (!camera_.ProjectToScreen(point, projected, nullptr)) continue;
            const Vec2 at(projected.x + viewport.x, projected.y + viewport.y);
            if (!viewport.Contains(at)) continue;
            uiRenderer_.Circle(at, Scale(5.0f), Color(0.02f, 0.03f, 0.04f, 0.85f));
            uiRenderer_.Circle(at, Scale(2.6f), Color(0.46f, 0.90f, 0.96f, 1.0f));
        }
    }
    DrawStatusBar(StatusBarRect());
    DrawExportMenu();
    if (showPerformanceOverlay_) DrawPerformanceOverlay();
    if (showLibrary_ && !editAtomOpen_ && !editCellOpen_) DrawLibraryModal();
    DrawEditModal();
    DrawToast();
}

// ----------------------------------------------------------------------------- title bar
void App::DrawTitleBar(const Rect& rect) {
    auto& r = uiRenderer_;
    r.FillRect(rect, theme::kTitleBar);
    r.FillRect(Rect(rect.x, rect.Bottom() - 1.0f, rect.w, 1.0f), theme::kBorderSoft);

    // Brand mark + wordmark.
    const float mark = Scale(20.0f);
    const Rect logo(rect.x + Scale(18.0f), rect.y + (rect.h - mark) * 0.5f, mark, mark);
    DrawGemMark(r, logo, theme::kAccent);
    float x = logo.Right() + Scale(10.0f);
    const float wordSize = Scale(theme::kFontTitle);
    const float baseline = rect.y + (rect.h + ui_.Ascent(wordSize)) * 0.5f - Scale(1.0f);
    r.Text("crystal", x, baseline, wordSize, FontFace::Medium, theme::kText);
    x += r.Measure("crystal", wordSize, FontFace::Medium);
    r.Text("++", x, baseline, wordSize, FontFace::Medium, theme::kAccent);
    x += r.Measure("++", wordSize, FontFace::Medium) + Scale(16.0f);

    // Document identity separator.
    r.FillRect(Rect(x, rect.y + Scale(16.0f), 1.0f, rect.h - Scale(32.0f)), theme::kBorderSoft);
    x += Scale(16.0f);

    // Window controls (right-to-left) so document title gets the full remaining width.
    const float controlWidth = Scale(40.0f);
    const float controlHeight = Scale(30.0f);
    const float controlY = rect.y + (rect.h - controlHeight) * 0.5f;
    float right = rect.Right() - Scale(10.0f);
    const Rect closeRect(right - controlWidth, controlY, controlWidth, controlHeight);
    right -= controlWidth;
    const bool closeClicked = ui_.HitTest("win:close", closeRect);
    const bool closeHovered = ui_.MouseIn(closeRect);
    if (closeHovered) r.FillRoundRect(closeRect, Scale(theme::kRadiusSm), Color(0.76f, 0.26f, 0.26f, 0.90f));
    r.Icon("\uE8BB", closeRect, Scale(10.0f), closeHovered ? Color(1, 1, 1, 1) : theme::kTextSecondary);
    if (closeClicked) window_.Close();

    const Rect maxRect(right - controlWidth, controlY, controlWidth, controlHeight);
    right -= controlWidth;
    const bool maxClicked = ui_.HitTest("win:max", maxRect);
    const bool maxHovered = ui_.MouseIn(maxRect);
    if (maxHovered) r.FillRoundRect(maxRect, Scale(theme::kRadiusSm), Color(1, 1, 1, 0.06f));
    r.Icon(window_.IsMaximized() ? "\uE923" : "\uE922", maxRect, Scale(10.0f),
           maxHovered ? theme::kText : theme::kTextSecondary);
    if (maxClicked) window_.ToggleMaximize();

    const Rect minRect(right - controlWidth, controlY, controlWidth, controlHeight);
    right -= controlWidth;
    const bool minClicked = ui_.HitTest("win:min", minRect);
    const bool minHovered = ui_.MouseIn(minRect);
    if (minHovered) r.FillRoundRect(minRect, Scale(theme::kRadiusSm), Color(1, 1, 1, 0.06f));
    r.Icon("\uE921", minRect, Scale(10.0f), minHovered ? theme::kText : theme::kTextSecondary);
    if (minClicked) window_.Minimize();
    right -= Scale(10.0f);

    // Language pill.
    const Rect langRect(right - Scale(36.0f), rect.y + (rect.h - Scale(26.0f)) * 0.5f, Scale(36.0f), Scale(26.0f));
    const bool langClicked = ui_.HitTest("title:lang", langRect);
    const bool langHovered = ui_.MouseIn(langRect);
    r.FillRoundRectBorder(langRect, Scale(theme::kRadiusSm),
                          langHovered ? theme::kPanelHover : theme::kPanelRaised,
                          langHovered ? theme::kPanelHover : theme::kPanelRaised,
                          theme::kBorderSoft, Scale(1.0f));
    r.TextRect(language_ == Language::Chinese ? "中" : "EN", langRect, Scale(theme::kFontCaption),
               FontFace::Medium, langHovered ? theme::kText : theme::kTextSecondary, TextAlign::Center,
               TextVAlign::Middle);
    if (langClicked) ToggleLanguage();
    right -= Scale(36.0f) + Scale(10.0f);

    // Toolbar actions.
    auto action = [&](const std::string& id, float width, const char* icon, const std::string& label,
                      float& cursor, bool active, bool outlined) {
        const Rect box(cursor - width, rect.y + (rect.h - Scale(30.0f)) * 0.5f, width, Scale(30.0f));
        const bool clicked = ui_.HitTest(id, box);
        const bool hovered = ui_.MouseIn(box);
        if (active) {
            r.FillRoundRectBorder(box, Scale(theme::kRadiusSm), theme::kAccentSoft, theme::kAccentSoft,
                                  theme::kAccentDeep, Scale(1.0f));
        } else if (outlined || hovered) {
            const Color fill = hovered ? theme::kPanelHover : theme::kPanelRaised.WithAlpha(0.7f);
            r.FillRoundRectBorder(box, Scale(theme::kRadiusSm), fill, fill,
                                  hovered ? theme::kBorderStrong : theme::kBorderSoft, Scale(1.0f));
        }
        const Color fg = active ? theme::kAccent : (hovered ? theme::kText : theme::kTextSecondary);
        float textX = box.x + Scale(10.0f);
        if (icon) {
            r.Icon(icon, Rect(box.x + Scale(9.0f), box.y, Scale(16.0f), box.h), Scale(12.0f), fg);
            textX = box.x + Scale(28.0f);
        }
        r.TextRect(label, Rect(textX, box.y, box.Right() - textX - Scale(8.0f), box.h),
                   Scale(theme::kFontSmall), active ? FontFace::Medium : FontFace::Sans, fg,
                   TextAlign::Left, TextVAlign::Middle);
        cursor -= width + Scale(6.0f);
        return clicked;
    };

    const std::string exportLabel = T("导出", "Export");
    const std::string openLabel = T("导入", "Import");
    const std::string libraryLabel = T("晶体库", "Library");
    const float exportWidth = r.Measure(exportLabel, Scale(theme::kFontSmall), FontFace::Sans) + Scale(40.0f);
    const float openWidth = r.Measure(openLabel, Scale(theme::kFontSmall), FontFace::Sans) + Scale(40.0f);
    const float libraryWidth = r.Measure(libraryLabel, Scale(theme::kFontSmall), FontFace::Sans) + Scale(40.0f);
    exportButtonRect_ = Rect(right - exportWidth, rect.y + (rect.h - Scale(30.0f)) * 0.5f, exportWidth,
                             Scale(30.0f));
    if (action("title:export", exportWidth, "\uE74E", exportLabel, right, exportMenuOpen_, false)) {
        exportMenuOpen_ = !exportMenuOpen_;
        exportMenuArmed_ = false;
    }
    if (action("title:open", openWidth, "\uE8E5", openLabel, right, false, false)) OpenFileDialogAction();
    if (action("title:library", libraryWidth, "\uE8F1", libraryLabel, right, showLibrary_, true)) OpenLibraryModal();

    const float available = std::max(Scale(80.0f), right - Scale(12.0f) - x);
    std::string title = structure_ ? WideToUtf8(platform::FileName(currentPath_))
                                   : std::string(T("未打开结构", "No structure"));
    if (structure_ && modified_) title += T("  · 已修改", "  · Modified");
    std::string subtitle;
    if (structure_) {
        subtitle = structure_->cellContents.empty() ? structure_->formula : structure_->cellContents;
        if (!structure_->spaceGroupName.empty()) subtitle += "   ·   " + structure_->spaceGroupName;
        subtitle += "   ·   " + FormatCount(static_cast<int>(structure_->atoms.size())) +
                    T(" 原子/单胞", " atoms/cell");
    } else {
        subtitle = T("CIF · XYZ · VESTA · POSCAR · PDB", "CIF · XYZ · VESTA · POSCAR · PDB");
    }
    const Rect textBlock(x, rect.y, available, rect.h);
    r.TextRect(title, Rect(textBlock.x, rect.y + Scale(9.0f), textBlock.w, Scale(20.0f)),
               Scale(theme::kFontBody), FontFace::Medium,
               modified_ ? Lerp(theme::kText, theme::kGold, 0.25f) : theme::kText,
               TextAlign::Left, TextVAlign::Middle, true);
    r.TextRect(subtitle, Rect(textBlock.x, rect.y + Scale(28.0f), textBlock.w, Scale(16.0f)),
               Scale(theme::kFontCaption), FontFace::Sans, theme::kTextMuted, TextAlign::Left,
               TextVAlign::Middle, true);
}

// ----------------------------------------------------------------------------- export menu
void App::DrawExportMenu() {
    if (!exportMenuOpen_) return;
    auto& r = uiRenderer_;
    const Rect anchor = exportButtonRect_;
    const float width = Scale(242.0f);
    const float rowHeight = Scale(34.0f);
    constexpr int kExportItems = 5;
    const Rect menu(std::max(Scale(8.0f), anchor.Right() - width), anchor.Bottom() + Scale(6.0f), width,
                    rowHeight * static_cast<float>(kExportItems) + Scale(12.0f));
    const bool inside = menu.Contains(mousePos_);
    if (mouseDownState_[0] && !inside) {
        if (exportMenuArmed_) {
            exportMenuOpen_ = false;
            return;
        }
        exportMenuArmed_ = true;
    }
    const int hoverRow = inside ? static_cast<int>((mousePos_.y - (menu.y + Scale(6.0f))) / rowHeight) : -1;
    if (hoverRow < 0 || hoverRow >= kExportItems) {
        // Claim the padding/background so a click there does not start a camera drag.
        ui_.HitTest("export:menu", menu, true);
    }
    r.Shadow(menu.Offset(0.0f, Scale(4.0f)), Scale(theme::kRadius), Scale(18.0f),
             Color(0.0f, 0.0f, 0.0f, 0.52f));
    r.FillRoundRectBorder(menu, Scale(theme::kRadius), theme::kPanelRaised, theme::kCard,
                          theme::kBorderStrong, Scale(1.0f));

    struct Item {
        const char* id;
        const char* icon;
        const char* zh;
        const char* en;
        int format;  // 0 CIF, 1 XYZ, 2 POSCAR, 3 PDB, 99 PNG
    };
    const Item items[kExportItems] = {
        {"export:png", "\uE91B", "导出 PNG 图像", "Export PNG image", 99},
        {"export:cif", "\uE8A5", "导出 CIF 结构", "Export CIF structure", 0},
        {"export:xyz", "\uE8A5", "导出 XYZ 坐标", "Export XYZ coordinates", 1},
        {"export:poscar", "\uE8A5", "导出 VASP POSCAR", "Export VASP POSCAR", 2},
        {"export:pdb", "\uE8A5", "导出 PDB 结构", "Export PDB structure", 3}};
    int index = 0;
    for (const Item& item : items) {
        const Rect rowRect(menu.x + Scale(6.0f), menu.y + Scale(6.0f) + rowHeight * static_cast<float>(index),
                           menu.w - Scale(12.0f), rowHeight);
        const bool hovered = ui_.MouseIn(rowRect);
        if (hovered) r.FillRoundRect(rowRect, Scale(theme::kRadiusSm), theme::kPanelHover);
        r.Icon(item.icon, Rect(rowRect.x + Scale(10.0f), rowRect.y, Scale(16.0f), rowRect.h), Scale(11.0f),
               hovered ? theme::kAccent : theme::kTextMuted);
        r.TextRect(T(item.zh, item.en), Rect(rowRect.x + Scale(34.0f), rowRect.y, rowRect.w - Scale(40.0f), rowRect.h),
                   Scale(theme::kFontSmall), FontFace::Sans, hovered ? theme::kText : theme::kTextSecondary,
                   TextAlign::Left, TextVAlign::Middle);
        const bool clicked = ui_.HitTest(item.id, rowRect);
        if (clicked) {
            exportMenuOpen_ = false;
            if (item.format == 99) {
                ExportPngAction();
            } else {
                ExportStructureAction(item.format);
            }
        }
        ++index;
    }
}
// ----------------------------------------------------------------------------- rail
void App::DrawRailGlyph(int kind, const Rect& rect, const Color& color) {
    auto& r = uiRenderer_;
    const Vec2 c = rect.Center();
    const float w = 1.4f * Scale(1.0f * 1.22f);
    const float half = Scale(7.0f * 1.22f);
    switch (kind) {
        case 0: {  // structure: cube with an atom
            const Vec2 front[4] = {Vec2(c.x - half, c.y - half + Scale(2.0f * 1.22f)),
                                   Vec2(c.x + half, c.y - half + Scale(2.0f * 1.22f)),
                                   Vec2(c.x + half, c.y + half), Vec2(c.x - half, c.y + half)};
            const Vec2 offset(Scale(4.0f * 1.22f), -Scale(3.5f * 1.22f));
            const Vec2 back[4] = {front[0] + offset, front[1] + offset, front[2] + offset, front[3] + offset};
            for (int i = 0; i < 4; ++i) {
                r.Line(front[i], front[(i + 1) % 4], w, color);
                r.Line(back[i], back[(i + 1) % 4], w * 0.8f, Color(color.r, color.g, color.b, color.a * 0.5f));
                r.Line(front[i], back[i], w * 0.8f, Color(color.r, color.g, color.b, color.a * 0.4f));
            }
            r.Circle(c, Scale(2.0f * 1.22f), color);
            break;
        }
        case 1: {  // atom: nucleus + orbit
            r.Circle(c, Scale(2.2f * 1.22f), color);
            const float rx = Scale(8.0f * 1.22f);
            const float ry = Scale(3.4f * 1.22f);
            for (int ring = 0; ring < 2; ++ring) {
                const float rot = ring == 0 ? 0.55f : -0.55f;
                const float cr = std::cos(rot);
                const float sr = std::sin(rot);
                for (int i = 0; i < 28; ++i) {
                    const float a0 = static_cast<float>(i) / 28.0f * kPiF * 2.0f;
                    const float a1 = static_cast<float>(i + 1) / 28.0f * kPiF * 2.0f;
                    const auto orbit = [&](float a) {
                        const float ox = std::cos(a) * rx;
                        const float oy = std::sin(a) * ry;
                        return Vec2(c.x + ox * cr - oy * sr, c.y + ox * sr + oy * cr);
                    };
                    r.Line(orbit(a0), orbit(a1), w * 0.8f,
                           Color(color.r, color.g, color.b, color.a * 0.75f));
                }
            }
            r.Circle(Vec2(c.x + Scale(6.0f * 1.22f), c.y - Scale(1.0f * 1.22f)), Scale(1.5f * 1.22f), color);
            break;
        }
        case 2: {  // bond: two atoms joined by a rod
            const Vec2 a(c.x - Scale(6.5f * 1.22f), c.y + Scale(3.0f * 1.22f));
            const Vec2 b(c.x + Scale(6.5f * 1.22f), c.y - Scale(3.0f * 1.22f));
            r.Line(a, b, Scale(2.2f * 1.22f), Color(color.r, color.g, color.b, color.a * 0.8f));
            r.Circle(a, Scale(3.0f * 1.22f), color);
            r.Circle(b, Scale(3.0f * 1.22f), color);
            break;
        }
        case 3: {  // cell: lattice grid
            const float step = Scale(5.0f * 1.22f);
            for (int i = -1; i <= 1; ++i) {
                r.Line(Vec2(c.x - step, c.y + i * step), Vec2(c.x + step, c.y + i * step), w,
                       Color(color.r, color.g, color.b, color.a * 0.65f));
                r.Line(Vec2(c.x + i * step, c.y - step), Vec2(c.x + i * step, c.y + step), w,
                       Color(color.r, color.g, color.b, color.a * 0.65f));
            }
            r.Circle(Vec2(c.x + step, c.y - step), Scale(1.6f * 1.22f), color);
            r.Circle(Vec2(c.x - step, c.y + step), Scale(1.6f * 1.22f), color);
            break;
        }
        case 4: {  // polyhedron: tetrahedron
            const Vec2 top(c.x, c.y - Scale(7.0f * 1.22f));
            const Vec2 left(c.x - Scale(7.0f * 1.22f), c.y + Scale(5.0f * 1.22f));
            const Vec2 right(c.x + Scale(7.0f * 1.22f), c.y + Scale(5.0f * 1.22f));
            const Vec2 back(c.x, c.y + Scale(1.0f * 1.22f));
            r.Line(top, left, w, color);
            r.Line(top, right, w, color);
            r.Line(left, right, w, color);
            r.Line(top, back, w * 0.8f, Color(color.r, color.g, color.b, color.a * 0.5f));
            r.Line(left, back, w * 0.8f, Color(color.r, color.g, color.b, color.a * 0.5f));
            r.Line(right, back, w * 0.8f, Color(color.r, color.g, color.b, color.a * 0.5f));
            break;
        }
        case 5: {  // analysis: hexagon + node
            const float radius = Scale(7.0f * 1.22f);
            for (int i = 0; i < 6; ++i) {
                const float a0 = static_cast<float>(i) / 6.0f * kPiF * 2.0f + kPiF / 6.0f;
                const float a1 = static_cast<float>(i + 1) / 6.0f * kPiF * 2.0f + kPiF / 6.0f;
                r.Line(Vec2(c.x + std::cos(a0) * radius, c.y + std::sin(a0) * radius),
                       Vec2(c.x + std::cos(a1) * radius, c.y + std::sin(a1) * radius), w, color);
            }
            r.Circle(c, Scale(1.6f * 1.22f), color);
            r.Circle(Vec2(c.x + radius, c.y), Scale(2.2f * 1.22f), color);
            break;
        }
        case 6: {  // render: sphere with highlight
            r.Circle(c, Scale(8.0f * 1.22f), Color(color.r, color.g, color.b, color.a * 0.0f));
            for (int i = 0; i < 40; ++i) {
                const float a0 = static_cast<float>(i) / 40.0f * kPiF * 2.0f;
                const float a1 = static_cast<float>(i + 1) / 40.0f * kPiF * 2.0f;
                r.Line(Vec2(c.x + std::cos(a0) * Scale(8.0f * 1.22f), c.y + std::sin(a0) * Scale(8.0f * 1.22f)),
                       Vec2(c.x + std::cos(a1) * Scale(8.0f * 1.22f), c.y + std::sin(a1) * Scale(8.0f * 1.22f)), w, color);
            }
            r.Circle(Vec2(c.x - Scale(3.0f * 1.22f), c.y - Scale(3.0f * 1.22f)), Scale(2.0f * 1.22f),
                     Color(1, 1, 1, 0.85f));
            break;
        }
        case 7: {  // performance: gauge
            const float radius = Scale(8.0f * 1.22f);
            for (int i = 0; i <= 10; ++i) {
                const float t = static_cast<float>(i) / 10.0f;
                const float angle = kPiF * (0.75f + t * 1.5f);
                const Vec2 p(c.x + std::cos(angle) * radius, c.y + std::sin(angle) * radius);
                r.Circle(p, Scale(0.9f * 1.22f), Color(color.r, color.g, color.b, color.a * 0.75f));
            }
            r.Line(c, Vec2(c.x + std::cos(kPiF * 0.42f) * radius * 0.75f,
                           c.y + std::sin(kPiF * 0.42f) * radius * 0.75f),
                   Scale(1.6f * 1.22f), color);
            r.Circle(c, Scale(1.5f * 1.22f), color);
            break;
        }
        case 8: {  // settings: three sliders
            for (int i = 0; i < 3; ++i) {
                const float y = c.y + (static_cast<float>(i) - 1.0f) * Scale(5.4f * 1.22f);
                r.Line(Vec2(c.x - Scale(8.0f * 1.22f), y), Vec2(c.x + Scale(8.0f * 1.22f), y), Scale(1.2f * 1.22f),
                       Color(color.r, color.g, color.b, color.a * 0.65f));
                const float knobX = c.x + (i == 0 ? Scale(3.5f * 1.22f) : (i == 1 ? -Scale(4.0f * 1.22f) : Scale(1.0f * 1.22f)));
                r.Circle(Vec2(knobX, y), Scale(2.0f * 1.22f), color);
            }
            break;
        }
        case 9: {  // library: four cells
            const float cell = Scale(6.0f * 1.22f);
            for (int i = 0; i < 4; ++i) {
                const float gx = c.x - cell - Scale(1.5f * 1.22f) + (i % 2) * (cell + Scale(2.0f * 1.22f));
                const float gy = c.y - cell - Scale(1.5f * 1.22f) + (i / 2) * (cell + Scale(2.0f * 1.22f));
                r.FillRoundRect(Rect(gx, gy, cell, cell), Scale(1.5f * 1.22f), color);
            }
            break;
        }
        case 10: {  // help: circle + question mark
            for (int i = 0; i < 36; ++i) {
                const float a0 = static_cast<float>(i) / 36.0f * kPiF * 2.0f;
                const float a1 = static_cast<float>(i + 1) / 36.0f * kPiF * 2.0f;
                r.Line(Vec2(c.x + std::cos(a0) * Scale(8.0f * 1.22f), c.y + std::sin(a0) * Scale(8.0f * 1.22f)),
                       Vec2(c.x + std::cos(a1) * Scale(8.0f * 1.22f), c.y + std::sin(a1) * Scale(8.0f * 1.22f)), w, color);
            }
            r.TextRect("?", Rect(c.x - Scale(5.0f * 1.22f), c.y - Scale(6.0f * 1.22f), Scale(10.0f * 1.22f), Scale(12.0f * 1.22f)),
                       Scale(theme::kFontCaption), FontFace::Medium, color, TextAlign::Center,
                       TextVAlign::Middle);
            break;
        }
        default: break;
    }
}

void App::DrawRail(const Rect& rect) {
    auto& r = uiRenderer_;
    r.FillRect(rect, theme::kRail);
    r.FillRect(Rect(rect.Right() - 1.0f, rect.y, 1.0f, rect.h), theme::kBorderSoft);

    const char* labels[8] = {T("结构", "Structure"),   T("原子", "Atoms"),     T("化学键", "Bonds"),
                             T("晶胞", "Cell"),         T("多面体", "Polyhedra"), T("分析", "Analysis"),
                             T("渲染", "Render"),       T("性能", "Performance")};
    const float buttonSize = Scale(40.0f);
    float y = rect.y + Scale(10.0f);
    for (int i = 0; i < 8; ++i) {
        const Rect button(rect.x + (rect.w - buttonSize) * 0.5f, y, buttonSize, buttonSize);
        const bool active = static_cast<int>(panelTab_) == i && panelOpen_;
        const bool hovered = ui_.MouseIn(button);
        const bool clicked = ui_.HitTest("rail:" + std::to_string(i), button);
        const float hover = ui_.Anim("rail:" + std::to_string(i) + ":h", hovered ? 1.0f : 0.0f, 18.0f);
        if (active) {
            r.FillRoundRect(button, Scale(theme::kRadiusSm), theme::kAccentSoft);
        } else if (hover > 0.01f) {
            r.FillRoundRect(button, Scale(theme::kRadiusSm), Color(1, 1, 1, 0.04f * hover));
        }
        if (active) {
            r.FillRoundRect(Rect(rect.x + 1.0f, button.Center().y - Scale(9.0f), Scale(2.0f), Scale(18.0f)),
                            Scale(1.0f), theme::kAccent);
        }
        const Color iconColor = active ? theme::kAccent
                                       : (hover > 0.15f ? theme::kText : theme::kTextSecondary);
        DrawRailGlyph(i, button, iconColor);
        if (hovered) ui_.Tooltip("rail:" + std::to_string(i), button, labels[i]);
        if (clicked) {
            if (panelOpen_ && static_cast<int>(panelTab_) == i) {
                panelOpen_ = false;
            } else {
                panelTab_ = static_cast<PanelTab>(i);
                panelOpen_ = true;
                panelScroll_ = 0.0f;
            }
        }
        y += buttonSize + Scale(5.0f);
    }

    // Bottom utility row.
    struct Utility {
        const char* id;
        int glyph;
        const char* zh;
        const char* en;
    };
    const Utility utilities[3] = {
        {"rail:settings", 8, "设置", "Settings"},
        {"rail:library", 9, "晶体库", "Library"},
        {"rail:help", 10, "帮助", "Help"},
    };
    float bottom = rect.Bottom() - Scale(10.0f) - buttonSize;
    const float topUtilityY = bottom - 2.0f * (buttonSize + Scale(5.0f));
    if (topUtilityY - Scale(10.0f) > y) {
        r.FillRect(Rect(rect.x + Scale(12.0f), topUtilityY - Scale(8.0f), rect.w - Scale(24.0f), 1.0f),
                   theme::kBorderSoft);
    }
    for (int i = 2; i >= 0; --i) {
        const Rect button(rect.x + (rect.w - buttonSize) * 0.5f, bottom, buttonSize, buttonSize);
        const bool isSettings = std::string_view(utilities[i].id) == "rail:settings";
        const bool active = isSettings && panelTab_ == PanelTab::Settings && panelOpen_;
        const bool hovered = ui_.MouseIn(button);
        const bool clicked = ui_.HitTest(utilities[i].id, button);
        const float hover = ui_.Anim(std::string(utilities[i].id) + ":h", hovered ? 1.0f : 0.0f, 18.0f);
        if (active) {
            r.FillRoundRect(button, Scale(theme::kRadiusSm), theme::kAccentSoft);
            r.FillRoundRect(Rect(rect.x + 1.0f, button.Center().y - Scale(9.0f), Scale(2.0f), Scale(18.0f)),
                            Scale(1.0f), theme::kAccent);
        } else if (hover > 0.01f) {
            r.FillRoundRect(button, Scale(theme::kRadiusSm), Color(1, 1, 1, 0.045f * hover));
        }
        DrawRailGlyph(utilities[i].glyph, button,
                      active ? theme::kAccent : (hover > 0.15f ? theme::kText : theme::kTextSecondary));
        if (hovered) ui_.Tooltip(utilities[i].id, button, T(utilities[i].zh, utilities[i].en));
        if (clicked) {
            if (isSettings) {
                if (panelOpen_ && panelTab_ == PanelTab::Settings) {
                    panelOpen_ = false;
                } else {
                    panelTab_ = PanelTab::Settings;
                    panelOpen_ = true;
                    panelScroll_ = 0.0f;
                }
            } else if (std::string_view(utilities[i].id) == "rail:library") {
                OpenLibraryModal();
            } else {
                panelTab_ = PanelTab::Settings;
                panelOpen_ = true;
                panelScroll_ = 0.0f;
            }
        }
        bottom -= buttonSize + Scale(5.0f);
    }
}

// ----------------------------------------------------------------------------- status bar
void App::DrawStatusBar(const Rect& rect) {
    auto& r = uiRenderer_;
    r.FillRect(rect, theme::kStatusBar);
    r.FillRect(Rect(rect.x, rect.y, rect.w, 1.0f), theme::kBorderSoft);

    float x = Scale(16.0f);
    r.Circle(Vec2(x + Scale(2.5f), rect.Center().y), Scale(2.5f),
             structure_ ? theme::kAccent : theme::kTextFaint);
    x += Scale(12.0f);
    std::string left;
    if (structure_) {
        left = structure_->cellContents.empty() ? structure_->formula : structure_->cellContents;
        if (!structure_->spaceGroupName.empty()) left += "  ·  " + structure_->spaceGroupName;
        if (hasScene_) {
            left += "  ·  " + FormatCount(renderer_.Stats().atomInstances) + T(" 原子", " atoms");
            left += "  ·  " + FormatCount(renderer_.Stats().bondInstances) + T(" 键", " bonds");
            const int polyCount = static_cast<int>(renderer_.Scene().polyhedra.size());
            if (polyCount > 0) left += "  ·  " + FormatCount(polyCount) + T(" 多面体", " polyhedra");
        }
    } else {
        left = T("未载入结构", "No structure");
    }
    r.TextRect(left, Rect(x, rect.y, rect.w - Scale(460.0f), rect.h), Scale(theme::kFontCaption), FontFace::Sans,
               theme::kTextMuted, TextAlign::Left, TextVAlign::Middle);

    std::string middle;
    if (!statusText_.empty()) {
        middle = statusText_;
    } else if (hoveredAtom_ >= 0 && hoveredAtom_ < static_cast<int>(renderer_.Scene().atoms.size())) {
        middle = AtomLabel(hoveredAtom_);
        const ElementInfo& element = GetElement(renderer_.Scene().atoms[hoveredAtom_].z);
        middle += "  ·  ";
        middle += language_ == Language::Chinese ? element.nameZh : element.nameEn;
    }
    if (!middle.empty()) {
        r.TextRect(middle, Rect(rect.w * 0.28f, rect.y, rect.w * 0.44f, rect.h), Scale(theme::kFontCaption),
                   FontFace::Sans, theme::kAccent, TextAlign::Center, TextVAlign::Middle, true);
    }

    char threads[32];
    std::snprintf(threads, sizeof(threads), "%d", pipeline_.Pool().ThreadCount());
    char fpsText[32];
    std::snprintf(fpsText, sizeof(fpsText), "%d", static_cast<int>(std::lround(fps_)));
    char gpuText[48];
    const double gpuMs = renderer_.Stats().gpuSceneMs + renderer_.Stats().gpuPostMs;
    if (gpuMs > 0.0) std::snprintf(gpuText, sizeof(gpuText), "%.2f ms", gpuMs);
    else std::snprintf(gpuText, sizeof(gpuText), "--");
    const std::string rightText =
        std::string(threads) + T(" 线程", " threads") + "      " + fpsText + " FPS      GPU " + gpuText;
    r.TextRect(rightText, Rect(rect.x, rect.y, rect.w - Scale(16.0f), rect.h), Scale(theme::kFontCaption),
               FontFace::Mono, theme::kTextFaint, TextAlign::Right, TextVAlign::Middle);
}

// ----------------------------------------------------------------------------- viewport hud
void App::DrawViewportOverlay(const Rect& viewport) {
    auto& r = uiRenderer_;
    const float s = Scale(1.0f);

    // View controls.
    const float vcButtonSize = Scale(28.0f);
    const float vcGap = Scale(2.0f);
    const float orthoWidth = Scale(48.0f);
    const float vcWidth = Scale(10.0f) * 2.0f + vcButtonSize * 3.0f + orthoWidth + vcGap * 3.0f;
    const Rect bar(viewport.Right() - vcWidth - Scale(16.0f), viewport.y + Scale(14.0f), vcWidth, Scale(34.0f));

    if (structure_) {
        const std::string name = WideToUtf8(platform::FileName(currentPath_));
        const std::string formula =
            structure_->cellContents.empty() ? structure_->formula : structure_->cellContents;
        const float textSize = Scale(theme::kFontSmall);
        const float nameWidth = r.Measure(name, textSize, FontFace::Medium);
        const float formulaWidth = r.Measure(formula, textSize, FontFace::Sans);
        const float maxChipW = std::max(Scale(120.0f), bar.x - viewport.x - Scale(28.0f));
        const float width = std::min(maxChipW, Scale(34.0f) + nameWidth + Scale(14.0f) + formulaWidth);
        const Rect chip(viewport.x + Scale(16.0f), viewport.y + Scale(14.0f), width, Scale(32.0f));
        r.Shadow(chip.Offset(0.0f, Scale(2.0f)), Scale(theme::kRadius), Scale(12.0f), Color(0, 0, 0, 0.35f));
        r.FillRoundRectBorder(chip, Scale(theme::kRadius), Color(0.075f, 0.098f, 0.126f, 0.88f),
                              Color(0.058f, 0.076f, 0.098f, 0.88f), theme::kBorder, Scale(1.0f));
        r.Circle(Vec2(chip.x + Scale(12.0f), chip.Center().y), Scale(2.6f), theme::kAccent);
        r.PushClip(chip.Inset(Scale(4.0f), 0.0f));
        const float baseline = chip.y + (chip.h + ui_.Ascent(textSize)) * 0.5f - Scale(0.5f);
        r.Text(name, chip.x + Scale(22.0f), baseline, textSize, FontFace::Medium, theme::kText);
        r.Text(formula, chip.x + Scale(22.0f) + nameWidth + Scale(12.0f), baseline, textSize,
               FontFace::Sans, theme::kTextSecondary);
        r.PopClip();
    }

    {
        r.Shadow(bar.Offset(0.0f, Scale(2.0f)), Scale(theme::kRadius), Scale(12.0f), Color(0, 0, 0, 0.35f));
        r.FillRoundRectBorder(bar, Scale(theme::kRadius), Color(0.075f, 0.098f, 0.126f, 0.90f),
                              Color(0.058f, 0.076f, 0.098f, 0.90f), theme::kBorder, Scale(1.0f));
        float x = bar.x + Scale(6.0f);
        const float y = bar.y + Scale(3.0f);
        if (ui_.IconButton("vp:fit", Rect(x, y, vcButtonSize, vcButtonSize), "\uE9A6",
                           T("适应视图  R", "Fit view  R"), false, true)) {
            ResetView(true);
        }
        x += vcButtonSize + vcGap;
        if (ui_.IconButton("vp:reset", Rect(x, y, vcButtonSize, vcButtonSize), "\uE72C",
                           T("重置视角  Home", "Reset view  Home"))) {
            camera_.Focus(sceneBounds_.Valid() ? sceneBounds_.Center() : Vec3(0, 0, 0),
                          sceneBounds_.Valid() ? sceneBounds_.Radius() * 2.6f : 20.0f, true);
        }
        x += vcButtonSize + vcGap;
        const Rect orthoRect(x, y, orthoWidth, vcButtonSize);
        const bool orthoHovered = ui_.MouseIn(orthoRect);
        if (orthoHovered || settings_.orthographic) {
            r.FillRoundRect(orthoRect, Scale(theme::kRadiusSm),
                            settings_.orthographic ? theme::kAccentSoft : Color(1, 1, 1, 0.06f));
        }
        if (ui_.HitTest("vp:ortho", orthoRect)) settings_.orthographic = !settings_.orthographic;
        r.TextRect(settings_.orthographic ? T("正交", "ORTH") : T("透视", "PERSP"), orthoRect,
                   Scale(theme::kFontCaption), FontFace::Medium,
                   settings_.orthographic ? theme::kAccent : theme::kTextSecondary, TextAlign::Center,
                   TextVAlign::Middle);
        x += orthoWidth + vcGap;
        if (ui_.IconButton("vp:export", Rect(x, y, vcButtonSize, vcButtonSize), "\uE74E",
                           T("导出 PNG  Ctrl+S", "Export PNG  Ctrl+S"))) {
            ExportPngAction();
        }
    }

    DrawProgressOverlay(viewport);
    if (!hasScene_) DrawEmptyState(viewport);
    if (showLegend_ && structure_ && !structure_->elementOrder.empty()) {
        const int rows = std::min<int>(6, static_cast<int>(structure_->elementOrder.size()));
        const float rowHeight = Scale(21.0f);
        const float padding = Scale(8.0f);
        const float width = Scale(132.0f);
        const float height = static_cast<float>(rows) * rowHeight + padding * 2.0f;
        const Rect panel(viewport.Right() - width - Scale(14.0f), viewport.y + Scale(64.0f), width,
                         height);
        if (panel.Bottom() < viewport.Bottom() - Scale(40.0f)) {
            r.Shadow(panel.Offset(0.0f, Scale(2.0f)), Scale(theme::kRadius), Scale(12.0f), Color(0, 0, 0, 0.32f));
            r.FillRoundRectBorder(panel, Scale(theme::kRadius), Color(0.055f, 0.072f, 0.094f, 0.88f),
                                  Color(0.042f, 0.056f, 0.074f, 0.88f), theme::kBorderSoft, Scale(1.0f));
            for (int row = 0; row < rows; ++row) {
                const int z = structure_->elementOrder[static_cast<size_t>(row)];
                const ElementInfo& element = GetElement(z);
                const gfx::ElementStyle style = renderer_.GetElementStyle(z);
                const float rowY = panel.y + padding + static_cast<float>(row) * rowHeight;
                r.Circle(Vec2(panel.x + padding + Scale(4.0f), rowY + rowHeight * 0.5f), Scale(3.6f),
                         style.color);
                r.TextRect(element.symbol, Rect(panel.x + padding + Scale(14.0f), rowY,
                                                panel.w - padding * 2.0f - Scale(36.0f), rowHeight),
                           Scale(theme::kFontMono), FontFace::Mono, theme::kTextSecondary,
                           TextAlign::Left, TextVAlign::Middle);
                const auto countIt = structure_->elementCounts.find(z);
                const int count = countIt == structure_->elementCounts.end() ? 0 : countIt->second;
                r.TextRect(std::to_string(count),
                           Rect(panel.Right() - padding - Scale(26.0f), rowY, Scale(26.0f), rowHeight),
                           Scale(theme::kFontCaption), FontFace::Mono, theme::kTextFaint,
                           TextAlign::Right, TextVAlign::Middle);
            }
        }
    }
    DrawOrientationGizmo(viewport);
    DrawHoverCard(viewport);

    // Measurement markers: endpoint rings and a floating value chip.
    if (settings_.showMeasurements && hasScene_ && !measurements_.empty()) {
        for (const Measurement& measure : measurements_) {
            Vec2 pa, pb, pc, pd;
            if (!camera_.ProjectToScreen(measure.pa, pa, nullptr)) continue;
            if (!camera_.ProjectToScreen(measure.pb, pb, nullptr)) continue;
            const bool angle = measure.kind == 1;
            const bool dihedral = measure.kind == 2;
            if ((angle || dihedral) && !camera_.ProjectToScreen(measure.pc, pc, nullptr)) continue;
            if (dihedral && !camera_.ProjectToScreen(measure.pd, pd, nullptr)) continue;
            const Vec2 a(pa.x + viewport.x, pa.y + viewport.y);
            const Vec2 b(pb.x + viewport.x, pb.y + viewport.y);
            const Vec2 cc((angle || dihedral) ? pc.x + viewport.x : 0.0f,
                          (angle || dihedral) ? pc.y + viewport.y : 0.0f);
            const Vec2 dd(dihedral ? pd.x + viewport.x : 0.0f, dihedral ? pd.y + viewport.y : 0.0f);
            const Color accent = dihedral ? theme::kAccent : Color(0.92f, 0.72f, 0.34f, 1.0f);
            auto marker = [&](const Vec2& p) {
                r.Circle(p, Scale(5.5f), Color(0.05f, 0.06f, 0.07f, 0.85f));
                r.Circle(p, Scale(2.8f), accent);
            };
            marker(a);
            marker(b);
            if (angle || dihedral) marker(cc);
            if (dihedral) marker(dd);
            const Vec2 mid = dihedral ? Vec2((b.x + cc.x) * 0.5f, (b.y + cc.y) * 0.5f)
                                      : (angle ? b : Vec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f));
            char value[48];
            if (dihedral) std::snprintf(value, sizeof(value), "%+.2f°", measure.value);
            else if (angle) std::snprintf(value, sizeof(value), "%.2f°", measure.value);
            else std::snprintf(value, sizeof(value), "%.3f Å", measure.value);
            const std::string label(value);
            const float textWidth = r.Measure(label, Scale(theme::kFontCaption), FontFace::Mono);
            const float width = textWidth + Scale(16.0f);
            const Rect chip(mid.x - width * 0.5f, mid.y - Scale(30.0f), width, Scale(20.0f));
            if (viewport.Contains(Vec2(chip.x, chip.y)) && viewport.Contains(Vec2(chip.Right(), chip.Bottom()))) {
                r.FillRoundRect(chip, Scale(3.0f), Color(0.06f, 0.07f, 0.085f, 0.92f));
                r.FillRoundRectBorder(chip, Scale(3.0f), Color(0, 0, 0, 0), Color(0, 0, 0, 0),
                                      Color(accent.r, accent.g, accent.b, 0.35f), Scale(1.0f));
                r.TextRect(label, chip, Scale(theme::kFontCaption), FontFace::Mono, accent,
                           TextAlign::Center, TextVAlign::Middle);
            }
        }
    }

    if (settings_.showLabels && hasScene_ && renderer_.Scene().atoms.size() <= 900) {
        const bool lightBg = settings_.backgroundPreset == 1 || settings_.backgroundPreset == 4;
        const Color labelCol = lightBg ? Color(0.10f, 0.14f, 0.20f, 0.86f)
                                       : Color(0.86f, 0.90f, 0.96f, 0.62f);
        for (size_t i = 0; i < renderer_.Scene().atoms.size(); ++i) {
            Vec2 screen;
            float depth = 0.0f;
            if (!camera_.ProjectToScreen(renderer_.Scene().atoms[i].pos, screen, &depth)) continue;
            const Vec2 inWindow(screen.x + viewport.x, screen.y + viewport.y);
            if (!viewport.Contains(inWindow)) continue;
            const std::string label = AtomLabel(static_cast<int>(i));
            r.Text(label, inWindow.x + Scale(6.0f), inWindow.y - Scale(6.0f), Scale(theme::kFontCaption),
                   FontFace::Mono, labelCol);
        }
    }

    if (measureMode_) {
        const float y = viewport.Bottom() - Scale(54.0f);
        const std::string hint = measureKind_ == 0
                                     ? T("测量模式 · 依次点击两个原子测得距离",
                                         "Measure: click two atoms for a distance")
                                     : (measureKind_ == 1
                                            ? T("测量模式 · 依次点击三个原子测得角度",
                                                "Measure: click three atoms for an angle")
                                            : T("测量模式 · 依次点击四个原子测得二面角",
                                                "Measure: click four atoms for a torsion angle"));
        const float width = r.Measure(hint, Scale(theme::kFontSmall), FontFace::Sans) + Scale(28.0f);
        const Rect pill(viewport.Center().x - width * 0.5f, y, width, Scale(28.0f));
        r.FillRoundRect(pill, Scale(theme::kRadiusSm), Color(0.10f, 0.12f, 0.14f, 0.9f));
        r.FillRoundRectBorder(pill, Scale(theme::kRadiusSm), Color(0, 0, 0, 0), Color(0, 0, 0, 0),
                              theme::kBorderSoft, Scale(1.0f));
        r.Circle(Vec2(pill.x + Scale(12.0f), pill.Center().y), Scale(2.2f), theme::kGold);
        r.TextRect(hint, Rect(pill.x + Scale(20.0f), pill.y, pill.w - Scale(26.0f), pill.h),
                   Scale(theme::kFontSmall), FontFace::Sans, theme::kTextSecondary, TextAlign::Left,
                   TextVAlign::Middle);
    }
    (void)s;
}

// ----------------------------------------------------------------------------- progress
void App::DrawProgressOverlay(const Rect& viewport) {
    if (!pipeline_.Busy() || sceneRequest_ == 0) return;
    auto& r = uiRenderer_;
    const float width = Scale(260.0f);
    const Rect pill(viewport.Center().x - width * 0.5f, viewport.y + Scale(16.0f), width, Scale(38.0f));
    r.FillRoundRect(pill, Scale(theme::kRadiusSm), Color(0.075f, 0.094f, 0.118f, 0.92f));
    r.FillRoundRectBorder(pill, Scale(theme::kRadiusSm), Color(0, 0, 0, 0), Color(0, 0, 0, 0), theme::kBorderSoft,
                          Scale(1.0f));
    const float progress = pipeline_.Progress();
    const Rect ring(pill.x + Scale(8.0f), pill.Center().y - Scale(11.0f), Scale(22.0f), Scale(22.0f));
    ui_.ProgressRing(ring, progress, theme::kAccent, Color(1, 1, 1, 0.08f));
    const std::string stage = SceneStageName(pipeline_.Stage());
    std::string label = T("正在构建场景", "Building scene");
    if (!stage.empty()) label += "  ·  " + stage;
    r.Text(label, pill.x + Scale(38.0f), pill.y + Scale(16.0f), Scale(theme::kFontCaption), FontFace::Medium,
           theme::kText);
    char percent[32];
    std::snprintf(percent, sizeof(percent), "%d%%", static_cast<int>(progress * 100.0f));
    r.TextRect(percent, Rect(pill.x, pill.y, pill.w - Scale(10.0f), pill.h), Scale(theme::kFontCaption),
               FontFace::Mono, theme::kTextMuted, TextAlign::Right, TextVAlign::Middle);
}

// ----------------------------------------------------------------------------- empty state
void App::DrawEmptyState(const Rect& viewport) {
    if (pipeline_.Busy()) return;
    auto& r = uiRenderer_;
    const float width = Scale(420.0f);
    const float height = Scale(230.0f);
    const Rect card(viewport.Center().x - width * 0.5f, viewport.Center().y - height * 0.5f, width, height);
    r.FillRoundRect(card, Scale(theme::kRadius), Color(0.075f, 0.094f, 0.118f, 0.9f));
    r.FillRoundRectBorder(card, Scale(theme::kRadius), Color(0, 0, 0, 0), Color(0, 0, 0, 0), theme::kBorderSoft,
                          Scale(1.0f));
    r.FillRoundRect(Rect(card.x, card.y + Scale(20.0f), Scale(2.0f), card.h - Scale(40.0f)), Scale(1.0f),
                    theme::kAccent);
    const Rect logo(card.x + Scale(28.0f), card.y + Scale(26.0f), Scale(26.0f), Scale(26.0f));
    DrawGemMark(r, logo, theme::kAccent);
    r.TextRect(T("打开晶体结构", "Open a crystal structure"),
               Rect(card.x + Scale(66.0f), card.y + Scale(20.0f), card.w - Scale(88.0f), Scale(28.0f)),
               Scale(theme::kFontBodyLarge), FontFace::Medium, theme::kText, TextAlign::Left,
               TextVAlign::Middle);
    r.TextWrapped(T("拖放 CIF / XYZ / VESTA / POSCAR / PDB 文件，或从晶体库中选择一个示例结构。",
                    "Drop a CIF / XYZ / VESTA / POSCAR / PDB file, or start from the crystal library."),
                  Rect(card.x + Scale(28.0f), card.y + Scale(60.0f), card.w - Scale(56.0f), Scale(42.0f)),
                  Scale(theme::kFontSmall), FontFace::Sans, theme::kTextMuted, 1.35f, 2);
    const float buttonWidth = Scale(138.0f);
    const Rect openButton(card.x + Scale(28.0f), card.Bottom() - Scale(54.0f), buttonWidth, Scale(32.0f));
    const Rect libraryButton(openButton.Right() + Scale(8.0f), openButton.y, buttonWidth, Scale(32.0f));
    ButtonOptions primary;
    primary.kind = ButtonKind::Primary;
    if (ui_.Button("empty:open", openButton, T("导入文件", "Import file"), primary)) OpenFileDialogAction();
    if (ui_.Button("empty:library", libraryButton, T("晶体库", "Library"))) OpenLibraryModal();
}

// ----------------------------------------------------------------------------- gizmo + scale
void App::DrawOrientationGizmo(const Rect& viewport) {
    auto& r = uiRenderer_;
    const float size = Scale(72.0f);
    const Rect box(viewport.x + Scale(18.0f), viewport.Bottom() - size - Scale(44.0f), size, size);
    r.FillRoundRect(box, size * 0.5f, Color(0.075f, 0.094f, 0.118f, 0.82f));
    r.FillRoundRectBorder(box, size * 0.5f, Color(0, 0, 0, 0), Color(0, 0, 0, 0), theme::kBorderSoft, Scale(1.0f));

    const Vec2 center = box.Center();
    const float radius = size * 0.32f;
    const Mat4 view = camera_.ViewMatrix();
    DVec3 axes[3] = {DVec3(1, 0, 0), DVec3(0, 1, 0), DVec3(0, 0, 1)};
    const char* labels[3] = {"a", "b", "c"};
    const Color colors[3] = {Color(0.72f, 0.42f, 0.42f, 0.95f), Color(0.42f, 0.68f, 0.50f, 0.95f),
                             Color(0.42f, 0.56f, 0.72f, 0.95f)};
    if (structure_ && structure_->cell.valid) {
        axes[0] = Normalize(structure_->cell.av);
        axes[1] = Normalize(structure_->cell.bv);
        axes[2] = Normalize(structure_->cell.cv);
    }
    struct AxisDraw {
        Vec2 end;
        float depth;
        int index;
    };
    AxisDraw draws[3];
    for (int i = 0; i < 3; ++i) {
        const Vec3 dir = Vec3(static_cast<float>(axes[i].x), static_cast<float>(axes[i].y),
                              static_cast<float>(axes[i].z));
        const Vec3 viewDir = view.TransformDirection(dir);
        draws[i].end = Vec2(center.x + viewDir.x * radius, center.y - viewDir.y * radius);
        draws[i].depth = viewDir.z;
        draws[i].index = i;
    }
    std::sort(std::begin(draws), std::end(draws),
              [](const AxisDraw& a, const AxisDraw& b) { return a.depth < b.depth; });
    for (const AxisDraw& draw : draws) {
        const Color color = colors[draw.index];
        const bool behind = draw.depth > 0.0f;
        r.Line(center, draw.end, Scale(1.4f), Color(color.r, color.g, color.b, behind ? 0.35f : 0.95f));
        r.Circle(draw.end, Scale(2.2f), Color(color.r, color.g, color.b, behind ? 0.5f : 1.0f));
        r.Text(labels[draw.index], draw.end.x + Scale(4.0f), draw.end.y - Scale(4.0f),
               Scale(theme::kFontCaption), FontFace::Mono, Color(color.r, color.g, color.b, behind ? 0.5f : 1.0f));
    }

    // Scale bar to the right of the gizmo.
    const float targetPixels = Scale(86.0f);
    float worldLength = camera_.WorldLengthForPixels(targetPixels);
    if (!(worldLength > 0.0f)) worldLength = 1.0f;
    const float exponent = std::floor(std::log10(worldLength));
    const float base = std::pow(10.0f, exponent);
    float nice = base;
    if (worldLength / base >= 5.0f) nice = base * 5.0f;
    else if (worldLength / base >= 2.0f) nice = base * 2.0f;
    const float pixels = nice / std::max(1e-9f, camera_.WorldLengthForPixels(1.0f));
    const float y = viewport.Bottom() - Scale(20.0f);
    const float x0 = box.Right() + Scale(18.0f);
    r.Line(Vec2(x0, y), Vec2(x0 + pixels, y), Scale(1.2f), Color(0.78f, 0.84f, 0.90f, 0.55f));
    r.Line(Vec2(x0, y - Scale(4.0f)), Vec2(x0, y + Scale(4.0f)), Scale(1.2f),
           Color(0.78f, 0.84f, 0.90f, 0.55f));
    r.Line(Vec2(x0 + pixels, y - Scale(4.0f)), Vec2(x0 + pixels, y + Scale(4.0f)), Scale(1.2f),
           Color(0.78f, 0.84f, 0.90f, 0.55f));
    char label[32];
    std::snprintf(label, sizeof(label), "%s Å", FormatNumber(nice, nice >= 10.0f ? 0 : 1).c_str());
    r.TextRect(label, Rect(x0, y - Scale(22.0f), Scale(120.0f), Scale(14.0f)), Scale(theme::kFontCaption),
               FontFace::Mono, Color(0.78f, 0.84f, 0.90f, 0.6f), TextAlign::Left, TextVAlign::Middle);
}

// ----------------------------------------------------------------------------- performance overlay
void App::DrawPerformanceOverlay() {
    const Rect viewport = ViewportRect();
    auto& r = uiRenderer_;
    const float width = Scale(272.0f);
    const float height = Scale(228.0f);
    const Rect panel(viewport.Right() - width - Scale(14.0f), viewport.Bottom() - height - Scale(14.0f), width,
                     height);
    r.Shadow(panel.Offset(0.0f, Scale(4.0f)), Scale(theme::kRadius), Scale(18.0f), Color(0, 0, 0, 0.45f));
    r.FillRoundRectBorder(panel, Scale(theme::kRadius), Color(0.082f, 0.106f, 0.134f, 0.95f),
                          Color(0.056f, 0.074f, 0.096f, 0.95f), theme::kBorder, Scale(1.0f));
    r.Text(T("性能监视", "Performance"), panel.x + Scale(14.0f), panel.y + Scale(22.0f),
           Scale(theme::kFontSmall), FontFace::Medium, theme::kTextSecondary);
    const Rect close(panel.Right() - Scale(30.0f), panel.y + Scale(6.0f), Scale(22.0f), Scale(22.0f));
    if (ui_.IconButton("perf:close", close, "\uE711", T("关闭  F1", "Close  F1"))) {
        showPerformanceOverlay_ = false;
    }
    const float fps = fps_;
    const Color fpsColor = fps >= 55.0f ? theme::kSuccess : (fps >= 30.0f ? theme::kGold : theme::kDanger);
    r.Text(Fixed(fps, 0), panel.x + Scale(14.0f), panel.y + Scale(58.0f), Scale(theme::kFontDisplay),
           FontFace::Medium, fpsColor);
    r.Text("FPS", panel.x + Scale(74.0f), panel.y + Scale(56.0f), Scale(theme::kFontCaption), FontFace::Sans,
           theme::kTextMuted);
    r.TextRect(Fixed(cpuFrameMs_, 2) + " ms", Rect(panel.x, panel.y + Scale(34.0f), panel.w - Scale(14.0f), Scale(24.0f)),
               Scale(theme::kFontMono), FontFace::Mono, theme::kTextSecondary, TextAlign::Right,
               TextVAlign::Bottom);
    struct Row {
        const char* zh;
        const char* en;
        std::string value;
    };
    const Row rows[] = {
        {"场景提交", "Scene submit", Fixed(renderer_.Stats().cpuSceneMs, 2) + " ms"},
        {"GPU 场景", "GPU scene", Fixed(renderer_.Stats().gpuSceneMs, 2) + " ms"},
        {"GPU 后期", "GPU post", Fixed(renderer_.Stats().gpuPostMs, 2) + " ms"},
        {"绘制调用", "Draw calls", std::to_string(renderer_.Stats().drawCalls)},
        {"原子实例", "Atom instances", std::to_string(renderer_.Stats().atomInstances)},
        {"键实例", "Bond instances", std::to_string(renderer_.Stats().bondInstances)},
    };
    float y = panel.y + Scale(74.0f);
    for (const Row& row : rows) {
        r.Text(T(row.zh, row.en), panel.x + Scale(14.0f), y + Scale(12.0f), Scale(theme::kFontCaption),
               FontFace::Sans, theme::kTextMuted);
        r.TextRect(row.value, Rect(panel.Right() - Scale(14.0f) - Scale(90.0f), y, Scale(90.0f), Scale(18.0f)),
                   Scale(theme::kFontMono), FontFace::Mono, theme::kTextSecondary, TextAlign::Right,
                   TextVAlign::Middle);
        y += Scale(18.0f);
    }
    r.TextRect(T("实时计时数据", "Live timer data"), Rect(panel.x + Scale(14.0f), panel.Bottom() - Scale(20.0f),
                                                          panel.w - Scale(28.0f), Scale(14.0f)),
               Scale(theme::kFontCaption), FontFace::Sans, theme::kTextFaint, TextAlign::Left,
               TextVAlign::Middle);
}

// ----------------------------------------------------------------------------- hover card
void App::DrawHoverCard(const Rect& viewport) {
    if (hoveredAtom_ < 0 || !hasScene_ || measureMode_) return;
    const auto& atoms = renderer_.Scene().atoms;
    if (hoveredAtom_ >= static_cast<int>(atoms.size())) return;
    const SceneAtom& atom = atoms[static_cast<size_t>(hoveredAtom_)];
    const ElementInfo& element = GetElement(atom.z);
    auto& r = uiRenderer_;
    const float width = Scale(236.0f);
    const float height = Scale(98.0f);
    Vec2 position(uiInput_.mouse.x + Scale(16.0f), uiInput_.mouse.y + Scale(16.0f));
    if (position.x + width > viewport.Right() - Scale(8.0f)) position.x = uiInput_.mouse.x - width - Scale(12.0f);
    if (position.y + height > viewport.Bottom() - Scale(8.0f)) position.y = viewport.Bottom() - height - Scale(8.0f);
    position.y = std::max(position.y, viewport.y + Scale(8.0f));
    const Rect card(position.x, position.y, width, height);
    r.Shadow(card.Offset(0.0f, Scale(4.0f)), Scale(theme::kRadius), Scale(16.0f), Color(0, 0, 0, 0.48f));
    r.FillRoundRectBorder(card, Scale(theme::kRadius), Color(0.086f, 0.110f, 0.138f, 0.97f),
                          Color(0.060f, 0.078f, 0.100f, 0.97f), theme::kBorderStrong, Scale(1.0f));
    const Color elementColor = renderer_.GetElementStyle(atom.z).color;
    const Rect swatch(card.x + Scale(10.0f), card.y + Scale(10.0f), Scale(22.0f), Scale(22.0f));
    r.FillRoundRect(swatch, Scale(theme::kRadiusSm), elementColor);
    r.Text(element.symbol, card.x + Scale(42.0f), card.y + Scale(27.0f), Scale(theme::kFontTitle),
           FontFace::Medium, theme::kText);
    const bool chinese = language_ == Language::Chinese;
    r.Text(chinese ? element.nameZh : element.nameEn, card.x + Scale(80.0f), card.y + Scale(26.0f),
           Scale(theme::kFontSmall), FontFace::Sans, theme::kTextSecondary);
    char zText[32];
    std::snprintf(zText, sizeof(zText), "Z = %d", atom.z);
    r.Text(zText, card.x + Scale(42.0f), card.y + Scale(42.0f), Scale(theme::kFontCaption), FontFace::Mono,
           theme::kTextMuted);

    std::string coords = "--";
    if (structure_ && atom.site >= 0 && atom.site < static_cast<int>(structure_->atoms.size())) {
        const Atom& source = structure_->atoms[static_cast<size_t>(atom.site)];
        const DVec3 frac = source.frac + DVec3(atom.cell.x, atom.cell.y, atom.cell.z);
        char buffer[96];
        std::snprintf(buffer, sizeof(buffer), "%.3f   %.3f   %.3f", frac.x, frac.y, frac.z);
        coords = buffer;
    }
    r.Text(T("分数坐标", "fractional"), card.x + Scale(10.0f), card.y + Scale(64.0f), Scale(theme::kFontCaption),
           FontFace::Sans, theme::kTextMuted);
    r.TextRect(coords, Rect(card.x, card.y + Scale(57.0f), card.w - Scale(10.0f), Scale(14.0f)),
               Scale(theme::kFontMono), FontFace::Mono, theme::kTextSecondary, TextAlign::Right,
               TextVAlign::Middle);
    int coordination = 0;
    if (static_cast<size_t>(hoveredAtom_) < coordination_.size()) coordination = coordination_[hoveredAtom_];
    char coordText[64];
    std::snprintf(coordText, sizeof(coordText), "%s %d", T("配位数", "coordination"), coordination);
    r.Text(coordText, card.x + Scale(10.0f), card.y + Scale(82.0f), Scale(theme::kFontCaption), FontFace::Sans,
           theme::kTextMuted);
    char occText[32];
    std::snprintf(occText, sizeof(occText), "occ  %.2f", atom.occupancy);
    r.TextRect(occText, Rect(card.x, card.y + Scale(75.0f), card.w - Scale(10.0f), Scale(14.0f)),
               Scale(theme::kFontMono), FontFace::Mono, theme::kTextMuted, TextAlign::Right,
               TextVAlign::Middle);
}

// ----------------------------------------------------------------------------- toast
void App::DrawToast() {
    if (toastText_.empty()) return;
    auto& r = uiRenderer_;
    const float remaining = static_cast<float>(toastExpiry_ - timeSeconds_);
    const float alpha = Clamp(remaining / 0.6f, 0.0f, 1.0f);
    const float width = std::min(static_cast<float>(width_) - Scale(80.0f),
                                 r.Measure(toastText_, Scale(theme::kFontSmall), FontFace::Sans) + Scale(38.0f));
    const Rect pill(static_cast<float>(width_) * 0.5f - width * 0.5f, StatusBarRect().y - Scale(46.0f), width,
                    Scale(32.0f));
    r.SetGlobalOpacity(alpha);
    r.Shadow(pill.Offset(0.0f, Scale(3.0f)), Scale(theme::kRadiusSm), Scale(14.0f), Color(0, 0, 0, 0.45f));
    r.FillRoundRectBorder(pill, Scale(theme::kRadiusSm), Color(0.16f, 0.095f, 0.095f, 0.97f),
                          Color(0.12f, 0.075f, 0.075f, 0.97f),
                          Color(theme::kDanger.r, theme::kDanger.g, theme::kDanger.b, 0.55f), Scale(1.0f));
    r.Circle(Vec2(pill.x + Scale(14.0f), pill.Center().y), Scale(2.4f), theme::kDanger);
    r.TextRect(toastText_, Rect(pill.x + Scale(24.0f), pill.y, pill.w - Scale(30.0f), pill.h),
               Scale(theme::kFontSmall), FontFace::Sans, theme::kText, TextAlign::Left, TextVAlign::Middle);
    r.SetGlobalOpacity(1.0f);
}

}  // namespace cx::app
