// crystal++ — inspector panels.
//
// The inspector is organised as independent scientific modules rather than one
// long list of controls: Structure, Atoms, Bonds, Cell, Polyhedra, Analysis,
// Render and Performance. Every module is built from collapsible groups with a
// consistent 4/8 px rhythm, one type ramp and the shared accent colour.
#include "app/App.h"

#include "core/Text.h"
#include "platform/Win32.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <numeric>
#include <shellapi.h>

namespace cx::app {

namespace {

using gfx::FontFace;
using gfx::TextAlign;
using gfx::TextVAlign;

const Color kPalette[12] = {
    Color::Hex(0xE8E8E8), Color::Hex(0x9AA3AD), Color::Hex(0xD96C6C), Color::Hex(0xD9985A),
    Color::Hex(0xD8C15B), Color::Hex(0x7FBF7F), Color::Hex(0x62B9A6), Color::Hex(0x5B9FD1),
    Color::Hex(0x7C8FD1), Color::Hex(0xB087C8), Color::Hex(0xD187A7), Color::Hex(0xB8A47C),
};

struct ModuleInfo {
    const char* zh;
    const char* en;
    const char* subtitleZh;
    const char* subtitleEn;
};

const ModuleInfo kModules[] = {
    {"结构", "Structure", "晶体学信息与元素组成", "Crystallographic data and composition"},
    {"原子", "Atoms", "样式、尺寸与元素配色", "Style, size and element colours"},
    {"化学键", "Bonds", "成键判定与键的显示", "Bond perception and appearance"},
    {"晶胞", "Cell", "超胞、边界与晶胞线框", "Supercell, boundary and cell frame"},
    {"多面体", "Polyhedra", "配位壳与配位统计", "Coordination shells and statistics"},
    {"分析", "Analysis", "键长、键角与结构统计", "Distances, angles and structure metrics"},
    {"渲染", "Render", "画质、材质、背景与导出", "Quality, materials, background and export"},
    {"性能", "Performance", "实时渲染与场景统计", "Live rendering and scene statistics"},
    {"设置", "Settings", "界面、快捷键与关于", "Interface, shortcuts and about"},
};

std::string Fixed(double value, int digits) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.*f", digits, value);
    return buffer;
}

std::string WithUnit(double value, int digits, const char* unit) {
    return Fixed(value, digits) + " " + unit;
}

}  // namespace

// ----------------------------------------------------------------------------- shell
void App::DrawPanel(const Rect& rect) {
    auto& r = uiRenderer_;
    r.FillRect(rect, theme::kPanel);
    r.FillRect(Rect(rect.Right() - 1.0f, rect.y, 1.0f, rect.h), theme::kBorderSoft);

    const int index = std::min<int>(static_cast<int>(panelTab_), static_cast<int>(std::size(kModules)) - 1);
    const ModuleInfo& module = kModules[index];
    const float headerHeight = Scale(66.0f);
    const float pad = Scale(theme::kPanelPadding);
    const Rect header(rect.x + pad, rect.y, rect.w - pad * 2.0f, headerHeight);

    r.Text(T(module.zh, module.en), header.x, header.y + Scale(26.0f), Scale(theme::kFontHeadline),
           FontFace::Medium, theme::kText);
    r.Text(T(module.subtitleZh, module.subtitleEn), header.x, header.y + Scale(44.0f),
           Scale(theme::kFontCaption), FontFace::Sans, theme::kTextMuted);
    const Rect collapse(rect.Right() - pad - Scale(24.0f), rect.y + Scale(15.0f), Scale(24.0f), Scale(24.0f));
    if (ui_.IconButton("panel:collapse", collapse, "\uE76B", T("收起面板  Tab", "Collapse panel  Tab"))) {
        panelOpen_ = false;
    }
    r.FillRect(Rect(rect.x + pad, rect.y + headerHeight, rect.w - pad * 2.0f, 1.0f), theme::kBorderSoft);

    const Rect scrollBox(rect.x + pad, rect.y + headerHeight + Scale(8.0f), rect.w - pad + Scale(4.0f),
                         rect.h - headerHeight - Scale(16.0f));
    const float scroll = ui_.ScrollArea("panel:scroll", scrollBox, panelContentHeight_, panelScroll_);
    const Rect content(rect.x + pad, scrollBox.y, rect.w - pad * 2.0f, scrollBox.h);
    r.PushClip(content);
    Rect shifted = content;
    shifted.y = content.y - scroll;
    float cursorY = shifted.y;
    switch (panelTab_) {
        case PanelTab::Structure: DrawStructurePanel(shifted, cursorY); break;
        case PanelTab::Atoms: DrawAtomsPanel(shifted, cursorY); break;
        case PanelTab::Bonds: DrawBondsPanel(shifted, cursorY); break;
        case PanelTab::Cell: DrawCellPanel(shifted, cursorY); break;
        case PanelTab::Polyhedra: DrawPolyhedraPanel(shifted, cursorY); break;
        case PanelTab::Analysis: DrawAnalysisPanel(shifted, cursorY); break;
        case PanelTab::Render: DrawRenderPanel(shifted, cursorY); break;
        case PanelTab::Performance: DrawPerformancePanel(shifted, cursorY); break;
        case PanelTab::Settings: DrawSettingsPanel(shifted, cursorY); break;
    }
    panelContentHeight_ = std::max(0.0f, cursorY - (content.y - scroll)) + Scale(24.0f);
    r.PopClip();
    DrawPanelResizeHandle(rect);
}

void App::DrawPanelResizeHandle(const Rect& panel) {
    const Rect handle(panel.Right() - Scale(5.0f), panel.y, Scale(5.0f), panel.h);
    ui_.RecordRect("panel:resize", handle);
    const bool hovered = ui_.MouseIn(handle);
    if (hovered) {
        ui_.SetCursor(CursorKind::ResizeHorizontal);
    }
    if (hovered && uiInput_.pressed[0]) {
        panelResizeActive_ = true;
        panelResizeStartX_ = uiInput_.mouse.x;
        panelResizeStartWidth_ = panelWidth_;
    }
    if (panelResizeActive_) {
        if (uiInput_.down[0]) {
            panelWidth_ = Clamp(panelResizeStartWidth_ + (uiInput_.mouse.x - panelResizeStartX_) / dpiScale_, 260.0f,
                                440.0f);
        } else {
            panelResizeActive_ = false;
        }
    }
    if (hovered || panelResizeActive_) {
        const float t = ui_.Anim("panel:resize:h", 1.0f, 18.0f);
        uiRenderer_.FillRect(Rect(panel.Right() - Scale(1.0f), panel.y, Scale(1.0f), panel.h),
                             theme::kAccent.WithAlpha(0.55f * t));
    }
}

// ----------------------------------------------------------------------------- helpers
namespace {

struct PanelLayout {
    gfx::UiRenderer& r;
    Ui& ui;
    std::unordered_map<std::string, bool>& groupOpen;
    Language language;
    Rect content;
    float y = 0.0f;
    float dpi = 1.0f;
    bool firstGroup = true;

    float Scale(float v) const { return v * dpi; }
    const char* T(const char* zh, const char* en) const {
        return language == Language::Chinese ? zh : en;
    }

    Rect Row(float height, float gap = 5.0f) {
        const Rect rr(content.x, y, content.w, height);
        y += height + Scale(gap);
        return rr;
    }

    bool Group(const char* key, const char* zh, const char* en, const char* icon) {
        if (!firstGroup) y += Scale(6.0f);
        firstGroup = false;
        auto result = groupOpen.emplace(key, true);
        bool& open = result.first->second;
        ui.GroupHeader(key, Row(Scale(theme::kGroupHeaderHeight), open ? 4.0f : 2.0f), T(zh, en), open, icon);
        return open;
    }

    void Value(const char* zh, const char* en, const std::string& text, const Color& color = theme::kText) {
        ui.ValueRow(Row(Scale(22.0f), 2.0f), T(zh, en), text, nullptr, color);
    }

    void Wrapped(std::string_view text, float logicalSize, const Color& color, float lineSpacing = 1.32f,
                 int maxLines = 0, float gap = 4.0f) {
        if (text.empty()) return;
        const float px = Scale(logicalSize);
        const float measured = r.MeasureWrappedHeight(text, px, FontFace::Sans, content.w, lineSpacing, maxLines);
        const float height = std::max(Scale(18.0f), measured + Scale(2.0f));
        r.TextWrapped(text, Row(height, gap), px, FontFace::Sans, color, lineSpacing, maxLines);
    }
};

}  // namespace

// ----------------------------------------------------------------------------- structure
void App::DrawStructurePanel(const Rect& content, float& cursorY) {
    auto& r = uiRenderer_;
    PanelLayout L{r, ui_, groupOpen_, language_, content, cursorY, dpiScale_};
    auto row = [&](float h, float gap = 5.0f) { return L.Row(h, gap); };
    auto group = [&](const char* k, const char* zh, const char* en, const char* icon) {
        return L.Group(k, zh, en, icon);
    };
    auto value = [&](const char* zh, const char* en, const std::string& text,
                     const Color& color = theme::kText) { L.Value(zh, en, text, color); };

    if (!structure_) {
        L.Wrapped(T("尚未载入结构。使用顶部“导入”或按 Ctrl+O 打开 CIF / XYZ / VESTA 文件。",
                    "No structure loaded. Use Import or Ctrl+O to open a CIF, XYZ or VESTA file."),
                  theme::kFontSmall, theme::kTextMuted, 1.35f, 3, 8.0f);
        cursorY = L.y;
        return;
    }

    if (group("structure.summary", "结构概要", "Summary", "\uE946")) {
        value("化学式", "Formula",
              structure_->cellContents.empty() ? structure_->formula : structure_->cellContents);
        value("空间群", "Space group",
              structure_->spaceGroupName.empty() ? "--" : structure_->spaceGroupName);
        value("晶胞体积", "Cell volume", WithUnit(structure_->cell.volume, 2, "Å³"));
        value("原子 / 单胞", "Atoms / cell", std::to_string(structure_->atoms.size()));
        value("独立位点", "Sites", std::to_string(structure_->sites.size()));
        double mass = 0.0;
        for (const auto& [z, count] : structure_->elementCounts) {
            mass += static_cast<double>(GetElement(z).atomicMass) * count;
        }
        if (mass > 0.0 && structure_->cell.volume > 1e-6) {
            const double density = mass * 1.66053907 / structure_->cell.volume;
            value("计算密度", "Density", WithUnit(density, 3, "g/cm³"));
        }
        if (ui_.Button("structure:copy", row(Scale(28.0f), 4.0f), T("复制结构摘要", "Copy structure summary"))) {
            char cellText[160];
            std::snprintf(cellText, sizeof(cellText), "a=%.4f b=%.4f c=%.4f  alpha=%.2f beta=%.2f gamma=%.2f",
                          structure_->cell.a, structure_->cell.b, structure_->cell.c,
                          structure_->cell.alpha, structure_->cell.beta, structure_->cell.gamma);
            std::string summary = structure_->title.empty() ? std::string("crystal++") : structure_->title;
            summary += "\n";
            summary += T("化学式", "Formula") + std::string(": ") +
                       (structure_->cellContents.empty() ? structure_->formula : structure_->cellContents) + "\n";
            summary += T("空间群", "Space group") + std::string(": ") + structure_->spaceGroupName;
            if (structure_->spaceGroupNumber > 0) summary += " (#" + std::to_string(structure_->spaceGroupNumber) + ")";
            summary += "\n";
            summary += T("晶胞", "Cell") + std::string(": ") + cellText + "\n";
            summary += T("原子 / 位点", "Atoms / sites") + std::string(": ") +
                       std::to_string(structure_->atoms.size()) + " / " + std::to_string(structure_->sites.size()) +
                       "\n";
            summary += T("化学键", "Bonds") + std::string(": ") + std::to_string(structure_->bonds.size()) + "\n";
            summary += T("体积", "Volume") + std::string(": ") + Fixed(structure_->cell.volume, 3) + " Å³\n";
            if (!currentPath_.empty()) {
                summary += T("来源", "Source") + std::string(": ") + WideToUtf8(currentPath_);
            }
            platform::CopyTextToClipboard(window_.hwnd(), Utf8ToWide(summary));
            SetStatus(T("结构摘要已复制", "Structure summary copied"), 2.5);
        }
        const Rect historyRow = row(Scale(28.0f), 4.0f);
        const float half = (historyRow.w - Scale(6.0f)) * 0.5f;
        ButtonOptions undoOptions;
        undoOptions.enabled = !undoStack_.empty();
        if (ui_.Button("history:undo", Rect(historyRow.x, historyRow.y, half, historyRow.h),
                       T("撤销  Ctrl+Z", "Undo  Ctrl+Z"), undoOptions)) {
            Undo();
        }
        ButtonOptions redoOptions;
        redoOptions.enabled = !redoStack_.empty();
        if (ui_.Button("history:redo",
                       Rect(historyRow.Right() - half, historyRow.y, half, historyRow.h),
                       T("重做  Ctrl+Y", "Redo  Ctrl+Y"), redoOptions)) {
            Redo();
        }
        if (modified_) {
            r.TextRect(T("已修改 · 原子编辑按 P1 导出", "Modified · atom edits export as P1"),
                       row(Scale(20.0f), 2.0f), Scale(theme::kFontCaption), FontFace::Sans,
                       theme::kGold, TextAlign::Left, TextVAlign::Middle);
        }
    }

    if (group("structure.notes", "备注", "Notes", "\uE946")) {
        if (!structure_ || structure_->note.empty()) {
            L.Wrapped(T("CIF 未提供备注。", "No notes were provided by the CIF."),
                      theme::kFontCaption, theme::kTextFaint, 1.3f, 2, 4.0f);
        } else {
            L.Wrapped(structure_->note, theme::kFontCaption, theme::kTextMuted, 1.35f, 5, 4.0f);
            if (ui_.Button("structure:copynote", row(Scale(26.0f), 4.0f),
                           T("复制备注", "Copy notes"))) {
                platform::CopyTextToClipboard(window_.hwnd(), Utf8ToWide(structure_->note));
                SetStatus(T("备注已复制", "Notes copied"), 2.5);
            }
        }
    }
    if (group("structure.composition", "元素组成", "Composition", "\uE8EF")) {
        for (int z : structure_->elementOrder) {
            const auto countIt = structure_->elementCounts.find(z);
            const int count = countIt != structure_->elementCounts.end() ? countIt->second : 0;
            if (count <= 0) continue;
            const ElementInfo& element = GetElement(z);
            const gfx::ElementStyle style = renderer_.GetElementStyle(z);
            const Rect listRow = row(Scale(30.0f), 2.0f);
            const std::string title = std::string(element.symbol) + "   " +
                                      (language_ == Language::Chinese ? element.nameZh : element.nameEn);
            const std::string subtitle = std::to_string(count) + T(" 个原子", " atoms");
            if (ui_.ListRow("element:" + std::to_string(z), listRow, title, subtitle, false, theme::kAccent,
                            nullptr, true)) {
                panelTab_ = PanelTab::Atoms;
                elementEditorOpen_ = true;
                elementEditorZ_ = z;
            }
            r.FillRoundRect(Rect(listRow.x + Scale(2.0f), listRow.Center().y - Scale(7.0f), Scale(3.0f),
                                 Scale(14.0f)),
                            Scale(1.5f), style.color);
        }
    }

    if (group("structure.file", "来源文件", "Source", "\uE8A5")) {
        const std::string name = currentPath_.empty() ? "--" : WideToUtf8(platform::FileName(currentPath_));
        value("文件", "File", name);
        const char* format = "unknown";
        switch (structure_->format) {
            case SourceFormat::Cif: format = "CIF"; break;
            case SourceFormat::Xyz: format = "XYZ"; break;
            case SourceFormat::Vesta: format = "VESTA"; break;
            default: break;
        }
        value("格式", "Format", format);
        value("对称操作", "Symmetry ops", std::to_string(structure_->symmetryOpCount));
        if (!currentPath_.empty()) {
            r.TextRect(WideToUtf8(currentPath_), row(Scale(20.0f), 2.0f), Scale(theme::kFontCaption),
                       FontFace::Mono, theme::kTextFaint, TextAlign::Left, TextVAlign::Middle, true);
        }
    }

    cursorY = L.y;
}

// ----------------------------------------------------------------------------- atoms
void App::DrawAtomsPanel(const Rect& content, float& cursorY) {
    auto& r = uiRenderer_;
    PanelLayout L{r, ui_, groupOpen_, language_, content, cursorY, dpiScale_};
    auto row = [&](float h, float gap = 5.0f) { return L.Row(h, gap); };
    auto group = [&](const char* k, const char* zh, const char* en, const char* icon) {
        return L.Group(k, zh, en, icon);
    };

    if (group("atoms.edit", "编辑", "Edit", "\uE70F")) {
        const Rect actions = row(Scale(28.0f), 4.0f);
        const float half = (actions.w - Scale(6.0f)) * 0.5f;
        if (ui_.Button("atom:edit", Rect(actions.x, actions.y, half, actions.h),
                       T("编辑选中原子", "Edit atom"))) {
            OpenEditAtomModal(false);
        }
        if (ui_.Button("atom:add", Rect(actions.Right() - half, actions.y, half, actions.h),
                       T("添加原子…", "Add atom…"))) {
            OpenEditAtomModal(true);
        }
        L.Wrapped(T("F2 编辑选中原子 · Ctrl+E 编辑晶胞 · Ctrl+Z / Ctrl+Y 撤销重做。",
                    "F2 edits the selection · Ctrl+E edits the cell · Ctrl+Z / Ctrl+Y undo/redo."),
                  theme::kFontCaption, theme::kTextFaint, 1.28f, 2, 2.0f);
    }
    if (group("atoms.display", "显示样式", "Display", "\uE790")) {
        const std::vector<std::string> styles = {T("球棍", "Ball & stick"), T("空间填充", "Space fill"),
                                                 T("多面体", "Polyhedral")};
        const int style = settings_.style;
        const int newStyle = ui_.Segmented("style:seg", row(Scale(28.0f), 8.0f), styles, style);
        if (newStyle != style) {
            settings_.style = newStyle;
            renderer_.SetSettings(settings_);
        }
        float atomScale = settings_.atomScale;
        if (ui_.Slider("style:atom", row(Scale(38.0f), 4.0f), T("原子半径", "Atom radius"), atomScale, 0.10f, 1.00f,
                       Fixed(atomScale * 100.0f, 0) + "%")) {
            settings_.atomScale = atomScale;
            renderer_.SetSettings(settings_);
        }
        bool boundary = includeBoundary_;
        if (ui_.Toggle("vis:boundary", row(Scale(28.0f), 4.0f), T("边界原子", "Boundary atoms"), boundary,
                       T("补全超胞外侧的成键原子", "Complete coordination outside the supercell"))) {
            includeBoundary_ = boundary;
            RequestSceneRebuild(false);
        }
    }

    if (group("atoms.labels", "标签与辅助", "Labels & guides", "\uE8B3")) {
        ui_.Toggle("vis:labels", row(Scale(28.0f), 2.0f), T("原子标签", "Atom labels"), settings_.showLabels);
        ui_.Toggle("vis:axes", row(Scale(28.0f), 2.0f), T("结构坐标轴", "Structure axes"), settings_.showAxes);
        ui_.Toggle("vis:measure", row(Scale(28.0f), 2.0f), T("测量标注", "Measurement overlay"),
                   settings_.showMeasurements);
        ui_.Toggle("vis:legend", row(Scale(28.0f), 2.0f), T("元素图例", "Element legend"), showLegend_);
    }

    if (group("atoms.sites", "位点列表", "Positions", "\uE8EF")) {
        if (!structure_ || structure_->sites.empty()) {
            r.TextWrapped(T("当前结构没有可列出的位点。", "No positions available for this structure."),
                          row(Scale(28.0f), 4.0f), Scale(theme::kFontCaption), FontFace::Sans,
                          theme::kTextFaint, 1.3f, 2);
        } else {
            int selectedSite = -1;
            if (!selectedAtoms_.empty()) {
                const auto& sceneAtoms = renderer_.Scene().atoms;
                const int sceneIndex = selectedAtoms_.front();
                if (sceneIndex >= 0 && static_cast<size_t>(sceneIndex) < sceneAtoms.size()) {
                    const int source = sceneAtoms[static_cast<size_t>(sceneIndex)].site;
                    if (source >= 0 && static_cast<size_t>(source) < structure_->atoms.size()) {
                        selectedSite = structure_->atoms[static_cast<size_t>(source)].site;
                    }
                }
            }
            for (size_t i = 0; i < structure_->sites.size(); ++i) {
                const AtomSite& site = structure_->sites[i];
                const Rect listRow = row(Scale(30.0f), 2.0f);
                char coords[96];
                std::snprintf(coords, sizeof(coords), "%.3f  %.3f  %.3f", site.frac.x, site.frac.y,
                              site.frac.z);
                const std::string subtitle = std::string(coords) + "  ·  " + Fixed(site.occupancy, 2);
                if (ui_.ListRow("site:" + std::to_string(i), listRow, site.label, subtitle,
                                selectedSite == static_cast<int>(i), theme::kAccent, nullptr, false)) {
                    int source = -1;
                    for (size_t a = 0; a < structure_->atoms.size(); ++a) {
                        if (structure_->atoms[a].site == static_cast<int>(i)) {
                            source = static_cast<int>(a);
                            break;
                        }
                    }
                    if (source >= 0) {
                        for (size_t a = 0; a < renderer_.Scene().atoms.size(); ++a) {
                            if (renderer_.Scene().atoms[a].site == source) {
                                selectedAtoms_.assign(1, static_cast<int>(a));
                                break;
                            }
                        }
                    }
                }
            }
        }
    }
    if (group("atoms.elements", "元素样式", "Element styles", "\uE8B8")) {
        if (!availableElements_.empty()) {
            for (int z : availableElements_) {
                const ElementInfo& element = GetElement(z);
                const gfx::ElementStyle style = renderer_.GetElementStyle(z);
                const Rect listRow = row(Scale(34.0f), 2.0f);
                int count = 0;
                if (structure_) {
                    const auto it = structure_->elementCounts.find(z);
                    if (it != structure_->elementCounts.end()) count = it->second;
                }
                const bool selected = elementEditorOpen_ && elementEditorZ_ == z;
                const std::string title = std::string(element.symbol) + "   " +
                                          (language_ == Language::Chinese ? element.nameZh : element.nameEn);
                const std::string subtitle = std::to_string(count) + T(" 个原子 · 半径 ", " atoms · radius ") +
                                             Fixed(style.radiusScale * 100.0f, 0) + "%";
                if (ui_.ListRow("element:" + std::to_string(z), listRow, title, subtitle, selected,
                                theme::kAccent, nullptr, true)) {
                    elementEditorOpen_ = !elementEditorOpen_ || elementEditorZ_ != z;
                    elementEditorZ_ = z;
                }
                r.FillRoundRect(Rect(listRow.x + Scale(2.0f), listRow.Center().y - Scale(7.0f), Scale(3.0f),
                                     Scale(14.0f)),
                                Scale(1.5f), style.color);
            }
            if (elementEditorOpen_) {
                DrawElementEditor(row(Scale(176.0f), 6.0f));
            }
        } else {
            r.TextRect(T("载入结构后可编辑元素颜色与半径。", "Load a structure to edit element colours."),
                       row(Scale(30.0f), 4.0f), Scale(theme::kFontCaption), FontFace::Sans, theme::kTextFaint,
                       TextAlign::Left, TextVAlign::Middle);
        }
    }

    if (group("atoms.material", "材质", "Material", "\uE7B8")) {
        bool gem = settings_.gemShading;
        if (ui_.Toggle("vis:gem", row(Scale(28.0f), 2.0f), T("宝石光学", "Gemstone optics"), gem,
                       T("启用色散与内部折射；关闭后使用专业 PBR 球体材质",
                         "Enable dispersion and internal refraction; off uses a scientific PBR material"))) {
            settings_.gemShading = gem;
            renderer_.SetSettings(settings_);
        }
    }

    cursorY = L.y;
}

// ----------------------------------------------------------------------------- bonds
void App::DrawBondsPanel(const Rect& content, float& cursorY) {
    auto& r = uiRenderer_;
    PanelLayout L{r, ui_, groupOpen_, language_, content, cursorY, dpiScale_};
    auto row = [&](float h, float gap = 5.0f) { return L.Row(h, gap); };
    auto group = [&](const char* k, const char* zh, const char* en, const char* icon) {
        return L.Group(k, zh, en, icon);
    };

    if (group("bonds.perception", "成键判定", "Perception", "\uE8C8")) {
        float tolerance = bonding_.tolerance;
        if (ui_.Slider("bond:tolerance", row(Scale(38.0f), 4.0f), T("键长容差", "Bond tolerance"), tolerance,
                       1.00f, 1.60f, Fixed(tolerance, 2),
                       T("共价半径之和的倍数", "Multiplier of the covalent radii sum"))) {
            bonding_.tolerance = tolerance;
        }
        bool hbonds = bonding_.includeHydrogenBonds;
        if (ui_.Toggle("bond:h", row(Scale(28.0f), 4.0f), T("氢键", "Hydrogen bonds"), hbonds,
                       T("显示 N/O/F 之间的氢键虚线", "Dashed N/O/F hydrogen bonds"))) {
            bonding_.includeHydrogenBonds = hbonds;
            RebuildBondsNow();
        }
        if (ui_.Button("bond:rebuild", row(Scale(30.0f), 4.0f), T("重新计算化学键", "Rebuild bonds"))) {
            RebuildBondsNow();
        }
    }

    if (group("bonds.display", "显示", "Display", "\uE790")) {
        ui_.Toggle("vis:bonds", row(Scale(28.0f), 2.0f), T("显示化学键", "Show bonds"), settings_.showBonds);
        float bondScale = settings_.bondScale;
        if (ui_.Slider("style:bond", row(Scale(38.0f), 4.0f), T("键粗细", "Bond width"), bondScale, 0.3f, 2.5f,
                       Fixed(bondScale, 2))) {
            settings_.bondScale = bondScale;
            renderer_.SetSettings(settings_);
        }
        const std::vector<std::string> colors = {T("按元素", "By element"), T("单色", "Neutral")};
        const int mode = ui_.Segmented("bond:color", row(Scale(28.0f), 4.0f), colors,
                                       settings_.bondColorMode == 0 ? 0 : 1);
        settings_.bondColorMode = mode == 0 ? 0 : 1;
    }

    if (group("bonds.stats", "键统计", "Statistics", "\uE9D2")) {
        float minLength = 1e9f;
        float maxLength = 0.0f;
        double sum = 0.0;
        int count = 0;
        if (hasScene_) {
            for (const SceneBond& bond : renderer_.Scene().bonds) {
                const float length = bond.length > 0.0f ? bond.length : Length(bond.b - bond.a);
                if (!(length > 0.01f)) continue;
                minLength = std::min(minLength, length);
                maxLength = std::max(maxLength, length);
                sum += length;
                ++count;
            }
        }
        ui_.ValueRow(row(Scale(22.0f), 2.0f), T("显示键数", "Bonds shown"),
                     std::to_string(hasScene_ ? renderer_.Scene().bonds.size() : 0));
        if (count > 0) {
            ui_.ValueRow(row(Scale(22.0f), 2.0f), T("平均键长", "Mean length"), WithUnit(sum / count, 3, "Å"));
            ui_.ValueRow(row(Scale(22.0f), 2.0f), T("最短 / 最长", "Min / max"),
                         Fixed(minLength, 3) + " / " + Fixed(maxLength, 3) + " Å");
        }
    }

    cursorY = L.y;
}

// ----------------------------------------------------------------------------- cell
void App::DrawCellPanel(const Rect& content, float& cursorY) {
    auto& r = uiRenderer_;
    PanelLayout L{r, ui_, groupOpen_, language_, content, cursorY, dpiScale_};
    auto row = [&](float h, float gap = 5.0f) { return L.Row(h, gap); };
    auto group = [&](const char* k, const char* zh, const char* en, const char* icon) {
        return L.Group(k, zh, en, icon);
    };
    auto value = [&](const char* zh, const char* en, const std::string& text) { L.Value(zh, en, text); };

    if (group("cell.edit", "编辑", "Edit", "\uE70F")) {
        if (ui_.Button("cell:edit", row(Scale(30.0f), 4.0f),
                       T("编辑晶胞参数… (Ctrl+E)", "Edit cell parameters… (Ctrl+E)"))) {
            OpenEditCellModal();
        }
        L.Wrapped(T("修改 a/b/c 与 α/β/γ；分数坐标保持不变，键与场景自动重建。",
                    "Edit a/b/c and angles; fractional coordinates stay fixed and bonds/scene rebuild."),
                  theme::kFontCaption, theme::kTextFaint, 1.3f, 3, 2.0f);
    }
    if (group("cell.supercell", "超胞", "Supercell", "\uE8A9")) {
        bool changed = false;
        changed |= ui_.Stepper("scell:x", row(Scale(26.0f), 4.0f), T("a 方向", "a repeat"), supercellX_, 1, 16);
        changed |= ui_.Stepper("scell:y", row(Scale(26.0f), 4.0f), T("b 方向", "b repeat"), supercellY_, 1, 16);
        changed |= ui_.Stepper("scell:z", row(Scale(26.0f), 4.0f), T("c 方向", "c repeat"), supercellZ_, 1, 16);
        if (structure_) {
            const long long repeatCount =
                static_cast<long long>(supercellX_) * supercellY_ * supercellZ_;
            const long long projected = static_cast<long long>(structure_->atoms.size()) * repeatCount;
            const long long visible = hasScene_
                                          ? static_cast<long long>(renderer_.Scene().atoms.size())
                                          : projected;
            value("重复", "Repeat",
                  std::to_string(supercellX_) + " × " + std::to_string(supercellY_) + " × " +
                      std::to_string(supercellZ_));
            value("可见原子", "Visible atoms", std::to_string(visible));
            if (visible > projected) {
                L.Wrapped(T("含晶胞外表面的周期副本；边界原子开关只控制外侧配位镜像。",
                            "Includes periodic copies on the outer cell faces; the boundary toggle only "
                            "controls the outer coordination images."),
                          theme::kFontCaption, theme::kTextFaint, 1.28f, 3, 2.0f);
            }
            if (repeatCount > 1) {
                const auto blockLength = [](const DVec3& v) {
                    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
                };
                const DVec3 av = structure_->cell.av * static_cast<double>(supercellX_);
                const DVec3 bv = structure_->cell.bv * static_cast<double>(supercellY_);
                const DVec3 cv = structure_->cell.cv * static_cast<double>(supercellZ_);
                value("超胞尺寸", "Block size",
                      Fixed(blockLength(av), 2) + " × " + Fixed(blockLength(bv), 2) + " × " +
                          Fixed(blockLength(cv), 2) + " Å");
                value("超胞体积", "Block volume",
                      Fixed(structure_->cell.volume * static_cast<double>(repeatCount), 2) + " Å³");
                L.Wrapped(T("尺寸单位 Å；晶胞参数按单胞显示，超胞尺寸/体积是重复后的外框。",
                            "Size in Å; cell parameters are per unit cell, while block size/volume describe "
                            "the repeated box."),
                          theme::kFontCaption, theme::kTextFaint, 1.28f, 3, 2.0f);
            }
            if (projected > sceneParams_.maxAtoms) {
                const Rect warning = row(Scale(28.0f), 6.0f);
                r.FillRoundRect(warning, Scale(theme::kRadiusSm),
                                Color(theme::kDanger.r, theme::kDanger.g, theme::kDanger.b, 0.12f));
                r.TextRect(T("超出显示上限，请减少重复次数", "Beyond the atom budget; reduce repeats"), warning,
                           Scale(theme::kFontCaption), FontFace::Sans, theme::kDanger, TextAlign::Center,
                           TextVAlign::Middle);
            }
        }
        if (changed) RequestSceneRebuild(false);
    }

    if (group("cell.display", "晶胞显示", "Cell display", "\uE8A9")) {
        ui_.Toggle("vis:cell", row(Scale(28.0f), 2.0f), T("晶胞线框", "Cell frame"), settings_.showCell);
        ui_.Toggle("cell:subcells", row(Scale(28.0f), 2.0f), T("子晶胞网格", "Subcell grid"),
                   settings_.showSubcellLines);
        ui_.Toggle("vis:axes", row(Scale(28.0f), 2.0f), T("结构坐标轴", "Structure axes"), settings_.showAxes);

        bool boundary = includeBoundary_;
        if (ui_.Toggle("scell:boundary", row(Scale(28.0f), 2.0f), T("边界原子", "Boundary atoms"), boundary,
                       T("补全超胞外侧的成键原子", "Complete coordination outside the supercell"))) {
            includeBoundary_ = boundary;
            RequestSceneRebuild(false);
        }
        bool complete = completeCell_;
        if (ui_.Toggle("cell:complete", row(Scale(28.0f), 2.0f), T("边界副本", "Boundary copies"), complete,
                       T("在晶胞外表面补全周期副本；关闭后只显示核心原子",
                         "Complete periodic copies on the outer cell faces; off shows core atoms only"))) {
            completeCell_ = complete;
            RequestSceneRebuild(false);
        }
    }

    if (group("cell.metrics", "单胞参数", "Unit-cell parameters", "\uE9D2")) {
        if (structure_) {
            const Cell& cell = structure_->cell;
            value("a", "a", WithUnit(cell.a, 4, "Å"));
            value("b", "b", WithUnit(cell.b, 4, "Å"));
            value("c", "c", WithUnit(cell.c, 4, "Å"));
            value("α", "alpha", WithUnit(cell.alpha, 3, "°"));
            value("β", "beta", WithUnit(cell.beta, 3, "°"));
            value("γ", "gamma", WithUnit(cell.gamma, 3, "°"));
            value("单胞体积", "Unit-cell volume", WithUnit(cell.volume, 3, "Å³"));
        }
    }

    cursorY = L.y;
}

// ----------------------------------------------------------------------------- polyhedra
void App::DrawPolyhedraPanel(const Rect& content, float& cursorY) {
    auto& r = uiRenderer_;
    PanelLayout L{r, ui_, groupOpen_, language_, content, cursorY, dpiScale_};
    auto row = [&](float h, float gap = 5.0f) { return L.Row(h, gap); };
    auto group = [&](const char* k, const char* zh, const char* en, const char* icon) {
        return L.Group(k, zh, en, icon);
    };

    if (group("poly.enable", "配位多面体", "Coordination polyhedra", "\uE8F1")) {
        bool poly = buildPolyhedra_;
        if (ui_.Toggle("poly:enable", row(Scale(28.0f), 4.0f), T("显示配位多面体", "Show polyhedra"), poly,
                       T("以半透明多面体呈现中心原子的配位壳", "Show coordination shells as translucent solids"))) {
            buildPolyhedra_ = poly;
            RequestSceneRebuild(false);
        }
        if (buildPolyhedra_) {
            float alpha = settings_.polyhedronAlpha;
            if (ui_.Slider("poly:alpha", row(Scale(38.0f), 4.0f), T("透明度", "Opacity"), alpha, 0.05f, 0.7f,
                           Fixed(alpha * 100.0f, 0) + "%")) {
                settings_.polyhedronAlpha = alpha;
            }
            ui_.Toggle("poly:edges", row(Scale(28.0f), 4.0f), T("棱边", "Edges"),
                       settings_.showPolyhedronEdges);
        }
    }

    if (buildPolyhedra_ && group("poly.center", "中心元素", "Centre element", "\uE8EF")) {
        if (!availableElements_.empty()) {
            const float chipW = Scale(54.0f);
            const float chipH = Scale(28.0f);
            const float gap = Scale(6.0f);
            const int perRow = std::max(1, static_cast<int>((content.w + gap) / (chipW + gap)));
            int column = 0;
            for (int z : availableElements_) {
                const float rowY = L.y + static_cast<float>(column / perRow) * (chipH + gap);
                const float x = content.x + static_cast<float>(column % perRow) * (chipW + gap);
                const Rect chip(x, rowY, chipW, chipH);
                const bool selected = z == polyCenterZ_;
                const bool hovered = ui_.MouseIn(chip);
                const Color color = renderer_.GetElementStyle(z).color;
                const Color fill = selected ? Color(color.r, color.g, color.b, 0.22f)
                                            : (hovered ? theme::kPanelHover : theme::kPanelRaised);
                r.FillRoundRectBorder(chip, Scale(theme::kRadiusSm), fill, fill,
                                      selected ? color : theme::kBorderSoft, Scale(1.0f));
                r.Circle(Vec2(chip.x + Scale(12.0f), chip.Center().y), Scale(3.6f), color);
                r.TextRect(GetElement(z).symbol,
                           Rect(chip.x + Scale(20.0f), chip.y, chip.w - Scale(24.0f), chip.h),
                           Scale(theme::kFontMono), FontFace::Mono,
                           selected ? theme::kText : theme::kTextSecondary,
                           TextAlign::Left, TextVAlign::Middle);
                if (ui_.HitTest("poly:z:" + std::to_string(z), chip)) {
                    polyCenterZ_ = z;
                    RequestSceneRebuild(false);
                }
                ++column;
            }
            const int rows = (static_cast<int>(availableElements_.size()) + perRow - 1) / perRow;
            L.y += static_cast<float>(rows) * (chipH + gap) + Scale(4.0f);
        }
    }

    if (group("poly.stats", "配位统计", "Coordination", "\uE9D2")) {
        if (hasScene_ && !coordination_.empty()) {
            std::map<int, int> histogram;
            for (int value : coordination_) {
                if (value > 0) ++histogram[value];
            }
            int entries = 0;
            for (const auto& [coordination, count] : histogram) {
                if (entries++ >= 6) break;
                const std::string digits = std::to_string(coordination) + T(" 配位", "-coordinate");
                ui_.ValueRow(row(Scale(22.0f), 2.0f), digits, std::to_string(count) + T(" 个原子", " atoms"));
            }
            if (histogram.empty()) {
                L.Wrapped(T("当前显示范围没有成键原子。", "No bonded atoms in the current view."),
                          theme::kFontCaption, theme::kTextFaint, 1.3f, 2, 2.0f);
            }
        } else {
            L.Wrapped(T("启用多面体后显示配位数分布。",
                        "Coordination statistics appear when polyhedra are built."),
                      theme::kFontCaption, theme::kTextFaint, 1.3f, 2, 2.0f);
        }
    }

    cursorY = L.y;
}

// ----------------------------------------------------------------------------- element editor
void App::DrawElementEditor(const Rect& rect) {
    auto& r = uiRenderer_;
    r.FillRoundRectBorder(rect, Scale(theme::kRadius), theme::kPanelRaised, theme::kPanelRaised, theme::kBorder,
                          Scale(1.0f));
    const ElementInfo& element = GetElement(elementEditorZ_);
    gfx::ElementStyle style = renderer_.GetElementStyle(elementEditorZ_);
    const Rect header(rect.x + Scale(10.0f), rect.y + Scale(8.0f), rect.w - Scale(20.0f), Scale(22.0f));
    r.FillRoundRect(Rect(header.x, header.y + Scale(3.0f), Scale(16.0f), Scale(16.0f)),
                    Scale(theme::kRadiusSm), style.color);
    r.TextRect(std::string(element.symbol) + "   " +
                   (language_ == Language::Chinese ? element.nameZh : element.nameEn),
               Rect(header.x + Scale(24.0f), header.y, header.w - Scale(48.0f), header.h),
               Scale(theme::kFontSmall), FontFace::Medium, theme::kText, TextAlign::Left, TextVAlign::Middle);
    const Rect close(rect.Right() - Scale(28.0f), rect.y + Scale(8.0f), Scale(20.0f), Scale(20.0f));
    if (ui_.IconButton("editor:close", close, "\uE711", T("关闭", "Close"))) {
        elementEditorOpen_ = false;
    }

    const float swatch = Scale(20.0f);
    const float gap = Scale(5.0f);
    const int perRow = std::max(1, static_cast<int>((rect.w - Scale(20.0f) + gap) / (swatch + gap)));
    for (int i = 0; i < 12; ++i) {
        const float col = static_cast<float>(i % perRow);
        const float rowIndex = static_cast<float>(i / perRow);
        const Rect cell(rect.x + Scale(10.0f) + col * (swatch + gap),
                        rect.y + Scale(36.0f) + rowIndex * (swatch + gap), swatch, swatch);
        const bool selected = std::fabs(style.color.r - kPalette[i].r) < 0.004f &&
                              std::fabs(style.color.g - kPalette[i].g) < 0.004f &&
                              std::fabs(style.color.b - kPalette[i].b) < 0.004f;
        if (ui_.Swatch("editor:swatch" + std::to_string(i), cell, kPalette[i], selected)) {
            gfx::ElementStyle update = style;
            update.color = kPalette[i];
            update.useOverride = true;
            renderer_.SetElementStyle(elementEditorZ_, update);
        }
    }
    const float rowsY = rect.y + Scale(36.0f) + 2.0f * (swatch + gap) + Scale(2.0f);
    float scaleValue = style.radiusScale;
    if (ui_.Slider("editor:radius", Rect(rect.x + Scale(10.0f), rowsY, rect.w - Scale(20.0f), Scale(36.0f)),
                   T("半径比例", "Radius scale"), scaleValue, 0.25f, 3.0f,
                   Fixed(scaleValue * 100.0f, 0) + "%")) {
        gfx::ElementStyle update = renderer_.GetElementStyle(elementEditorZ_);
        update.radiusScale = scaleValue;
        renderer_.SetElementStyle(elementEditorZ_, update);
    }
    const Rect reset(rect.x + Scale(10.0f), rect.Bottom() - Scale(30.0f), Scale(100.0f), Scale(24.0f));
    if (ui_.Button("editor:reset", reset, T("恢复默认", "Reset"))) {
        gfx::ElementStyle defaults;
        defaults.color = Color::FromRgbaPacked(element.cpkColor);
        defaults.radiusScale = 1.0f;
        renderer_.SetElementStyle(elementEditorZ_, defaults);
    }
}

// ----------------------------------------------------------------------------- analysis
void App::DrawAnalysisPanel(const Rect& content, float& cursorY) {
    auto& r = uiRenderer_;
    PanelLayout L{r, ui_, groupOpen_, language_, content, cursorY, dpiScale_};
    auto row = [&](float h, float gap = 5.0f) { return L.Row(h, gap); };
    auto group = [&](const char* k, const char* zh, const char* en, const char* icon) {
        return L.Group(k, zh, en, icon);
    };

    if (group("analysis.topology", "拓扑与环", "Topology & rings", "\uE8A9")) {
        if (!structure_ || structure_->atoms.empty()) {
            L.Wrapped(T("载入周期性结构后可分析独立网络、邻壳与最短环。",
                        "Load a periodic structure to analyze independent nets, shells and rings."),
                      theme::kFontCaption, theme::kTextFaint, 1.3f, 3, 4.0f);
        } else {
            if (ui_.Button("analysis:topology", row(Scale(30.0f), 4.0f),
                           T("分析周期网络", "Analyze periodic topology"))) {
                AnalyzeTopologyNow();
            }
            if (!topology_) {
                const Rect demos = row(Scale(58.0f), 4.0f);
                const float half = (demos.w - Scale(6.0f)) * 0.5f;
                auto demo = [&](const char* id, const Rect& rect, const char* zh, const char* en,
                                const wchar_t* file) {
                    if (ui_.Button(id, rect, T(zh, en))) {
                        const std::filesystem::path path =
                            std::filesystem::path(executableDirectory_) / L"examples" / L"topology" / file;
                        OpenStructure(path.wstring());
                        AnalyzeTopologyNow();
                    }
                };
                demo("analysis:demo7", Rect(demos.x, demos.y, half, Scale(26.0f)), "七重互穿", "7-fold",
                     L"dia-c7-axial.cif");
                demo("analysis:demo5", Rect(demos.Right() - half, demos.y, half, Scale(26.0f)), "五重互穿",
                     "5-fold", L"atc-dia-c5-centers.cif");
                demo("analysis:democgn", Rect(demos.x, demos.y + Scale(30.0f), half, Scale(26.0f)), "cg-N 十元环",
                     "cg-N 10-ring", L"cg-N.cif");
                demo("analysis:demodia", Rect(demos.Right() - half, demos.y + Scale(30.0f), half,
                                              Scale(26.0f)),
                     "金刚石单网", "Diamond", L"diamond.cif");
                L.Wrapped(T("三配位/四配位骨架、互穿网络与环分析。若同目录存在同名 .clnet 连接表会自动载入。",
                            "Framework/network analysis with ring search. A companion .clnet edge table "
                            "next to the CIF is loaded automatically."),
                          theme::kFontCaption, theme::kTextFaint, 1.3f, 4, 4.0f);
            } else {
                const int front =
                    (topologySite_ >= 0 && topologySite_ < static_cast<int>(structure_->atoms.size()))
                        ? topologySite_
                        : SelectedUnitCellAtom();
                const int64_t netCount = topology_->fullNets > 0 ? topology_->fullNets : topology_->GroupCount();
                ui_.ValueRow(row(Scale(22.0f), 2.0f), T("独立三维网", "Independent 3D nets"),
                             std::to_string(netCount));
                ui_.ValueRow(row(Scale(22.0f), 2.0f), T("平移族", "Translation families"),
                             std::to_string(topology_->families.size()));
                ui_.ValueRow(row(Scale(22.0f), 2.0f), T("周期边", "Periodic edges"),
                             std::to_string(topology_->edges.size()));
                ui_.ValueRow(row(Scale(22.0f), 2.0f), T("来源", "Source"),
                             topologySupplied_ || topology_->supplied ? T("连接表", "edge table")
                                                                     : T("距离规则", "distance rules"));
                if (front >= 0) {
                    const auto& atom = structure_->atoms[static_cast<size_t>(front)];
                    std::string label = "Atom " + std::to_string(front + 1);
                    if (atom.site >= 0 && atom.site < static_cast<int>(structure_->sites.size())) {
                        label = structure_->sites[static_cast<size_t>(atom.site)].label;
                    }
                    const auto& family = topology_->families[static_cast<size_t>(
                        topology_->family[static_cast<size_t>(front)])];
                    const int64_t netId = topology_->NetId(front, {});
                    const std::string rank = family.basis.size() >= 3 ? T("三维网", "3D net")
                                       : family.basis.size() == 2 ? T("二维层", "2D sheet")
                                       : family.basis.size() == 1 ? T("一维链", "1D chain")
                                                                  : T("零维组分", "0D unit");
                    ui_.ValueRow(row(Scale(22.0f), 2.0f), T("所选位点", "Selected site"),
                                 label + "  ·  " + rank + " " + std::to_string(netId + 1));
                    ui_.ValueRow(row(Scale(22.0f), 2.0f), T("配位", "Coordination"),
                                 std::to_string(topology_->neighbors[static_cast<size_t>(front)].size()));
                    const LocalTopology& local = EnsureLocalTopology(front);
                    std::string shellsText;
                    for (size_t i = 0; i < local.shells.size(); ++i) {
                        if (i) shellsText += " · ";
                        shellsText += std::to_string(local.shells[i]);
                    }
                    const Rect shellsRow = row(Scale(34.0f), 2.0f);
                    r.TextRect(T("邻壳 1–5", "Shells 1–5"),
                               Rect(shellsRow.x, shellsRow.y, shellsRow.w, Scale(15.0f)),
                               Scale(theme::kFontCaption), FontFace::Sans, theme::kTextMuted,
                               TextAlign::Left, TextVAlign::Middle);
                    r.TextRect(shellsText,
                               Rect(shellsRow.x, shellsRow.y + Scale(15.0f), shellsRow.w, Scale(16.0f)),
                               Scale(theme::kFontMono), FontFace::Mono, theme::kTextSecondary,
                               TextAlign::Left, TextVAlign::Middle);
                    ui_.ValueRow(row(Scale(22.0f), 2.0f), T("最短环", "Shortest ring"),
                                 local.limited ? T("搜索上限", "search limit")
                                               : (local.ring ? std::to_string(local.ring) + T(" 元环", "-ring")
                                                             : T("10 步内无", "none ≤10")));
                    bool highlight = topologyRingHighlight_;
                    if (ui_.Toggle("analysis:ring", row(Scale(28.0f), 4.0f),
                                   T("高亮最短环", "Highlight shortest ring"), highlight)) {
                        topologyRingHighlight_ = highlight;
                        UpdateTopologyTrace();
                        if (highlight && local.ring == 0) {
                            SetStatus(T("该位点 10 步内未找到环", "No ring within 10 edges"), 2.5);
                        }
                    }
                }
                const size_t listCount = std::min<size_t>(topology_->families.size(), 4);
                auto netColor = [](int64_t id) {
                    const uint32_t packed = NetColor(id);
                    return Color(static_cast<float>((packed >> 16) & 0xFF) / 255.0f,
                                 static_cast<float>((packed >> 8) & 0xFF) / 255.0f,
                                 static_cast<float>(packed & 0xFF) / 255.0f, 1.0f);
                };
                for (size_t i = 0; i < listCount; ++i) {
                    const NetFamily& family = topology_->families[i];
                    std::string line = "#" + std::to_string(family.firstNet + 1);
                    if (family.multiplicity > 1) {
                        line += "–" + std::to_string(family.firstNet + family.multiplicity);
                    }
                    line += "  " + std::to_string(family.basis.size()) + "D · " +
                            std::to_string(family.sites) + T(" 节点", " sites");
                    std::string degrees;
                    for (const auto& [degree, count] : family.degrees) {
                        if (!degrees.empty()) degrees += " · ";
                        degrees += std::to_string(degree) + "×" + std::to_string(count);
                    }
                    const Rect lineRect = row(Scale(20.0f), 2.0f);
                    r.FillRoundRect(Rect(lineRect.x, lineRect.y + Scale(4.0f), Scale(3.0f),
                                         lineRect.h - Scale(8.0f)),
                                    Scale(1.5f), netColor(family.firstNet));
                    r.TextRect(line + (degrees.empty() ? "" : " · " + degrees),
                               Rect(lineRect.x + Scale(9.0f), lineRect.y, lineRect.w - Scale(9.0f),
                                    lineRect.h),
                               Scale(theme::kFontCaption), FontFace::Mono, theme::kTextMuted,
                               TextAlign::Left, TextVAlign::Middle);
                }
                if (topology_->families.size() > listCount) {
                    r.TextRect(T("仅列出前 4 个平移族", "First 4 translation families shown"),
                               row(Scale(20.0f), 4.0f), Scale(theme::kFontCaption), FontFace::Sans,
                               theme::kTextFaint, TextAlign::Left, TextVAlign::Middle);
                }
                const int64_t groupCount = topology_->GroupCount();
                const int shownNets = static_cast<int>(std::min<int64_t>(groupCount, 7));
                if (shownNets > 0) {
                    r.TextRect(T("显示网络", "Show net"), row(Scale(18.0f), 2.0f),
                               Scale(theme::kFontCaption), FontFace::Sans, theme::kTextMuted,
                               TextAlign::Left, TextVAlign::Middle);
                    const float gap = Scale(4.0f);
                    const float chipWidth = (content.w - 3.0f * gap) / 4.0f;
                    auto chip = [&](const std::string& id, const Rect& chipRect, const std::string& label,
                                    int64_t net, bool all) {
                        const bool selected = all ? topologyOnlyNet_ < 0 : topologyOnlyNet_ == net;
                        const bool hovered = ui_.MouseIn(chipRect);
                        const bool clicked = ui_.HitTest(id, chipRect);
                        const Color tone = all ? theme::kAccent : netColor(net);
                        const Color fill = selected
                                               ? Color(tone.r * 0.24f, tone.g * 0.24f, tone.b * 0.24f, 1.0f)
                                               : (hovered ? theme::kPanelHover : theme::kPanelRaised);
                        r.FillRoundRectBorder(chipRect, Scale(theme::kRadiusSm), fill, fill,
                                              selected ? tone : theme::kBorderSoft, Scale(1.0f));
                        r.TextRect(label, chipRect, Scale(theme::kFontMono), FontFace::Mono,
                                   selected ? theme::kText : theme::kTextSecondary, TextAlign::Center,
                                   TextVAlign::Middle);
                        if (clicked) {
                            topologyOnlyNet_ = all ? -1 : static_cast<int>(net);
                            UpdateTopologyNetwork();
                        }
                    };
                    float chipY = L.y;
                    float chipX = content.x;
                    chip("analysis:netall", Rect(chipX, chipY, chipWidth, Scale(24.0f)),
                         T("全部", "All"), -1, true);
                    chipX += chipWidth + gap;
                    for (int i = 0; i < 3 && i < shownNets; ++i) {
                        chip("analysis:net" + std::to_string(i),
                             Rect(chipX, chipY, chipWidth, Scale(24.0f)), "#" + std::to_string(i + 1),
                             i, false);
                        chipX += chipWidth + gap;
                    }
                    L.y += Scale(26.0f);
                    chipY = L.y;
                    chipX = content.x;
                    for (int i = 3; i < shownNets; ++i) {
                        chip("analysis:net" + std::to_string(i),
                             Rect(chipX, chipY, chipWidth, Scale(24.0f)), "#" + std::to_string(i + 1),
                             i, false);
                        chipX += chipWidth + gap;
                    }
                    if (shownNets > 3) L.y += Scale(28.0f);
                    if (groupCount > shownNets) {
                        r.TextRect(T("仅显示前 7 张网", "First 7 nets shown"), row(Scale(18.0f), 2.0f),
                                   Scale(theme::kFontCaption), FontFace::Sans, theme::kTextFaint,
                                   TextAlign::Left, TextVAlign::Middle);
                    }
                }
                const Rect tableActions = row(Scale(28.0f), 4.0f);
                const float half = (tableActions.w - Scale(6.0f)) * 0.5f;
                if (ui_.Button("analysis:netload", Rect(tableActions.x, tableActions.y, half, tableActions.h),
                               T("导入 .clnet…", "Import .clnet…"))) {
                    ImportTopologyTable();
                }
                if (ui_.Button("analysis:netsave",
                               Rect(tableActions.Right() - half, tableActions.y, half, tableActions.h),
                               T("导出 .clnet…", "Export .clnet…"))) {
                    ExportTopologyTable();
                }
                if (ui_.Button("analysis:topoclear", row(Scale(26.0f), 4.0f),
                               T("清除拓扑高亮", "Clear topology"))) {
                    ClearTopology();
                }
                L.Wrapped(T("示例：examples/topology/dia-c7-axial.cif（七重互穿）与 atc-dia-c5-centers.cif（五重）。",
                            "Demos: examples/topology/dia-c7-axial.cif (7-fold) and "
                            "atc-dia-c5-centers.cif (5-fold)."),
                          theme::kFontCaption, theme::kTextFaint, 1.3f, 4, 2.0f);
            }
        }
    }
    if (group("analysis.measure", "测量", "Measurement", "\uE8EF")) {
        ButtonOptions primary;
        primary.kind = ButtonKind::Primary;
        const Rect modeRow = row(Scale(30.0f), 6.0f);
        if (ui_.Button("measure:mode", modeRow,
                       measureMode_ ? T("结束测量", "Stop measuring") : T("开始测量", "Start measuring"), primary)) {
            measureMode_ = !measureMode_;
            measureAnchors_.clear();
        }
        const std::vector<std::string> kinds = {T("距离", "Distance"), T("角度", "Angle")};
        const int newKind = ui_.Segmented("measure:kind", row(Scale(28.0f), 6.0f), kinds, measureKind_);
        if (newKind != measureKind_) {
            measureKind_ = newKind;
            measureAnchors_.clear();
        }
        L.Wrapped(T("依次点击原子：2 个测距，3 个测角；Esc 取消当前点。",
                    "Click atoms: two for a distance, three for an angle; Esc cancels."),
                  theme::kFontCaption, theme::kTextMuted, 1.32f, 3, 6.0f);
        if (measurements_.empty()) {
            r.TextRect(T("还没有测量结果", "No measurements yet"), row(Scale(26.0f), 6.0f),
                       Scale(theme::kFontSmall), FontFace::Sans, theme::kTextFaint, TextAlign::Left,
                       TextVAlign::Middle);
        } else {
            int removeIndex = -1;
            for (size_t i = 0; i < measurements_.size(); ++i) {
                const Measurement& m = measurements_[i];
                const Rect card = row(Scale(52.0f), 4.0f);
                r.FillRoundRectBorder(card, Scale(theme::kRadius), theme::kPanelRaised, theme::kPanelRaised,
                                      theme::kBorderSoft, Scale(1.0f));
                r.FillRoundRect(Rect(card.x + Scale(1.0f), card.y + Scale(8.0f), Scale(2.0f), card.h - Scale(16.0f)),
                                Scale(1.0f), m.kind == 0 ? theme::kAccent : theme::kGold);
                r.Text(m.kind == 0 ? Fixed(m.value, 3) + " Å" : Fixed(m.value, 2) + "°",
                       card.x + Scale(10.0f), card.y + Scale(22.0f), Scale(theme::kFontTitle), FontFace::Medium,
                       theme::kText);
                const std::string atomsText =
                    m.kind == 0 ? (m.a + "  —  " + m.b) : (m.a + "  —  " + m.b + "  —  " + m.c);
                r.Text(atomsText, card.x + Scale(10.0f), card.y + Scale(38.0f), Scale(theme::kFontCaption),
                       FontFace::Mono, theme::kTextMuted);
                const Rect remove(card.Right() - Scale(28.0f), card.y + Scale(12.0f), Scale(20.0f), Scale(20.0f));
                if (ui_.IconButton("measure:remove" + std::to_string(i), remove, "\uE711",
                                   T("删除该测量", "Remove"))) {
                    removeIndex = static_cast<int>(i);
                }
            }
            if (removeIndex >= 0) measurements_.erase(measurements_.begin() + removeIndex);
            const Rect actions = row(Scale(30.0f), 4.0f);
            const float half = (actions.w - Scale(6.0f)) * 0.5f;
            if (ui_.Button("measure:copy", Rect(actions.x, actions.y, half, actions.h),
                           T("复制全部", "Copy all"))) {
                CopyMeasurements();
            }
            if (ui_.Button("measure:clear", Rect(actions.Right() - half, actions.y, half, actions.h),
                           T("清空", "Clear"), ButtonOptions{ButtonKind::Danger})) {
                ClearMeasurements();
            }
        }
    }

    if (group("analysis.stats", "结构统计", "Structure metrics", "\uE9D2")) {
        if (structure_) {
            float minLength = 1e9f;
            float maxLength = 0.0f;
            double sum = 0.0;
            int count = 0;
            if (hasScene_) {
                for (const SceneBond& bond : renderer_.Scene().bonds) {
                    const float length = bond.length > 0.0f ? bond.length : Length(bond.b - bond.a);
                    if (!(length > 0.01f)) continue;
                    minLength = std::min(minLength, length);
                    maxLength = std::max(maxLength, length);
                    sum += length;
                    ++count;
                }
            }
            if (count > 0) {
                ui_.ValueRow(row(Scale(22.0f), 2.0f), T("平均键长", "Mean bond"),
                             WithUnit(sum / count, 3, "Å"));
                ui_.ValueRow(row(Scale(22.0f), 2.0f), T("键长范围", "Bond range"),
                             Fixed(minLength, 3) + " – " + Fixed(maxLength, 3) + " Å");
            }
            ui_.ValueRow(row(Scale(22.0f), 2.0f), T("最大配位数", "Max coordination"),
                         std::to_string(coordination_.empty() ? 0 : *std::max_element(coordination_.begin(),
                                                                                       coordination_.end())));
            ui_.ValueRow(row(Scale(22.0f), 2.0f), T("晶胞体积", "Cell volume"),
                         WithUnit(structure_->cell.volume, 2, "Å³"));
        }
    }

    if (group("analysis.hbond", "氢键与特殊键", "Hydrogen bonds", "\uE8C8")) {
        bool hbonds = bonding_.includeHydrogenBonds;
        if (ui_.Toggle("bond:h2", row(Scale(28.0f), 2.0f), T("显示氢键", "Show hydrogen bonds"), hbonds)) {
            bonding_.includeHydrogenBonds = hbonds;
            RebuildBondsNow();
        }
        L.Wrapped(T("氢键使用虚线绘制，参与原子为 N、O、F 与 H。",
                    "Hydrogen bonds are dashed and connect N, O or F to H."),
                  theme::kFontCaption, theme::kTextFaint, 1.3f, 3, 4.0f);
    }

    cursorY = L.y;
}

// ----------------------------------------------------------------------------- render
void App::DrawRenderPanel(const Rect& content, float& cursorY) {
    auto& r = uiRenderer_;
    PanelLayout L{r, ui_, groupOpen_, language_, content, cursorY, dpiScale_};
    auto row = [&](float h, float gap = 5.0f) { return L.Row(h, gap); };
    auto group = [&](const char* k, const char* zh, const char* en, const char* icon) {
        return L.Group(k, zh, en, icon);
    };

    if (group("render.quality", "画质", "Quality", "\uE9D9")) {
        const std::vector<std::string> qualities = {T("性能", "Fast"), T("均衡", "Balanced"),
                                                    T("画质", "Quality"), T("极致", "Ultra")};
        const int newQuality = ui_.Segmented("render:quality", row(Scale(28.0f), 6.0f), qualities,
                                             settings_.quality);
        if (newQuality != settings_.quality) ApplyQualityPreset(newQuality);
        ui_.ValueRow(row(Scale(22.0f), 2.0f), T("多重采样", "MSAA"),
                     std::to_string(settings_.msaaSamples) + "×");
        ui_.Toggle("render:ao", row(Scale(28.0f), 2.0f), T("环境光遮蔽", "Ambient occlusion"),
                   settings_.ambientOcclusion);
        float ao = settings_.aoStrength;
        if (ui_.Slider("render:aostrength", row(Scale(38.0f), 4.0f), T("遮蔽强度", "AO strength"), ao, 0.0f, 1.0f,
                       Fixed(ao, 2))) {
            settings_.aoStrength = ao;
        }
    }

    if (group("render.optics", "光学与色彩", "Optics", "\uE790")) {
        float exposure = settings_.exposure;
        if (ui_.Slider("render:exposure", row(Scale(38.0f), 4.0f), T("曝光", "Exposure"), exposure, 0.35f, 2.2f,
                       Fixed(exposure, 2))) {
            settings_.exposure = exposure;
        }
        float bloom = settings_.bloomStrength;
        if (ui_.Slider("render:bloom", row(Scale(38.0f), 4.0f), T("泛光", "Bloom"), bloom, 0.0f, 1.2f,
                       Fixed(bloom, 2))) {
            settings_.bloomStrength = bloom;
            settings_.bloom = bloom > 0.001f;
        }
        float vignette = settings_.vignette;
        if (ui_.Slider("render:vignette", row(Scale(38.0f), 4.0f), T("暗角", "Vignette"), vignette, 0.0f, 1.0f,
                       Fixed(vignette, 2))) {
            settings_.vignette = vignette;
        }
        float grain = settings_.grain;
        if (ui_.Slider("render:grain", row(Scale(38.0f), 4.0f), T("颗粒", "Film grain"), grain, 0.0f, 0.05f,
                       Fixed(grain, 3))) {
            settings_.grain = grain;
        }
        bool gem = settings_.gemShading;
        if (ui_.Toggle("render:gem", row(Scale(28.0f), 2.0f), T("宝石光学", "Gemstone optics"), gem)) {
            settings_.gemShading = gem;
            renderer_.SetSettings(settings_);
        }
        float refraction = settings_.refraction;
        if (ui_.Slider("render:refraction", row(Scale(38.0f), 4.0f), T("色散强度", "Dispersion"), refraction,
                       0.0f, 2.0f, Fixed(refraction, 1))) {
            settings_.refraction = refraction;
        }
    }

    if (group("render.view", "视图", "View", "\uE7B3")) {
        bool spin = autoSpin_;
        if (ui_.Toggle("render:spin", row(Scale(28.0f), 2.0f), T("自动旋转", "Auto-spin"), spin)) {
            autoSpin_ = spin;
        }
        float speed = spinSpeed_;
        if (ui_.Slider("render:spinSpeed", row(Scale(38.0f), 4.0f), T("旋转速度", "Spin speed"), speed, 0.05f,
                       1.50f, Fixed(speed, 2) + " rad/s",
                       T("围绕当前目标缓慢旋转，拖动或切换视角时暂停。",
                         "Slow orbit around the current target; pauses while dragging."))) {
            spinSpeed_ = speed;
        }
        float fov = camera_.FieldOfView() * 57.2957795f;
        if (ui_.Slider("render:fov", row(Scale(38.0f), 4.0f), T("视场角", "Field of view"), fov, 12.0f,
                       80.0f, Fixed(fov, 0) + "°",
                       T("较小视场更接近正交投影，较大视场增强透视。",
                         "A narrow field is closer to orthographic; wide fields exaggerate perspective."))) {
            camera_.SetFieldOfView(fov);
        }
        if (ui_.Button("render:viewReset", row(Scale(28.0f), 4.0f),
                       T("重置视角参数", "Reset view settings"))) {
            camera_.SetFieldOfView(32.0f);
            autoSpin_ = false;
            spinSpeed_ = 0.35f;
        }
    }
    if (group("render.background", "背景", "Background", "\uE7B8")) {
        float background = settings_.backgroundIntensity;
        if (ui_.Slider("render:background", row(Scale(38.0f), 4.0f), T("亮度", "Brightness"), background, 0.0f,
                       2.0f, Fixed(background, 2))) {
            settings_.backgroundIntensity = background;
        }
        float grid = settings_.floorGrid;
        if (ui_.Slider("render:grid", row(Scale(38.0f), 4.0f), T("地面网格", "Floor grid"), grid, 0.0f, 1.5f,
                       Fixed(grid, 2))) {
            settings_.floorGrid = grid;
        }
        float haze = settings_.haze;
        if (ui_.Slider("render:haze", row(Scale(38.0f), 4.0f), T("雾气", "Haze"), haze, 0.0f, 1.0f,
                       Fixed(haze, 2))) {
            settings_.haze = haze;
        }
    }

    if (group("render.export", "导出", "Export", "\uE74E")) {
        const std::vector<std::string> scales = {"1×", "2×", "4×"};
        const int scaleIndex = exportScale_ == 1 ? 0 : (exportScale_ == 2 ? 1 : 2);
        const int newScale = ui_.Segmented("render:scale", row(Scale(28.0f), 6.0f), scales, scaleIndex);
        if (newScale != scaleIndex) exportScale_ = newScale == 0 ? 1 : (newScale == 1 ? 2 : 4);
        ButtonOptions primary;
        primary.kind = ButtonKind::Primary;
        if (ui_.Button("render:export", row(Scale(32.0f), 4.0f), T("导出高质量 PNG", "Export high-quality PNG"),
                       primary)) {
            ExportPngAction();
        }
        const Rect viewport = ViewportRect();
        r.TextRect(std::to_string(static_cast<int>(viewport.w) * exportScale_) + " × " +
                       std::to_string(static_cast<int>(viewport.h) * exportScale_) + " px",
                   row(Scale(20.0f), 4.0f), Scale(theme::kFontCaption), FontFace::Mono, theme::kTextMuted,
                   TextAlign::Left, TextVAlign::Middle);
        if (ui_.Button("render:reload", row(Scale(28.0f), 4.0f), T("重新加载着色器  F5", "Reload shaders  F5"))) {
            std::string error;
            if (!renderer_.ReloadShaders(&error) || !uiRenderer_.ReloadShaders(&error)) {
                toastText_ = error.substr(0, 240);
                toastExpiry_ = timeSeconds_ + 8.0;
            } else {
                SetStatus(T("着色器已重新加载", "Shaders reloaded"), 3.0);
            }
        }
    }

    cursorY = L.y;
}

// ----------------------------------------------------------------------------- performance
void App::DrawPerformancePanel(const Rect& content, float& cursorY) {
    auto& r = uiRenderer_;
    PanelLayout L{r, ui_, groupOpen_, language_, content, cursorY, dpiScale_};
    auto row = [&](float h, float gap = 5.0f) { return L.Row(h, gap); };
    auto group = [&](const char* k, const char* zh, const char* en, const char* icon) {
        return L.Group(k, zh, en, icon);
    };

    if (group("perf.live", "实时帧率", "Live frame rate", "\uE9D9")) {
        const float fps = fps_;
        const Color fpsColor = fps >= 55.0f ? theme::kSuccess : (fps >= 30.0f ? theme::kGold : theme::kDanger);
        const Rect headline = row(Scale(48.0f), 4.0f);
        r.Text(Fixed(fps, 0), headline.x, headline.y + Scale(36.0f), Scale(theme::kFontDisplay), FontFace::Medium,
               fpsColor);
        r.Text("FPS", headline.x + Scale(62.0f), headline.y + Scale(34.0f), Scale(theme::kFontCaption),
               FontFace::Sans, theme::kTextMuted);
        r.TextRect(Fixed(cpuFrameMs_, 2) + " ms", headline, Scale(theme::kFontMono), FontFace::Mono,
                   theme::kTextSecondary, TextAlign::Right, TextVAlign::Bottom);
        const Rect spark = row(Scale(40.0f), 6.0f);
        r.FillRoundRectBorder(spark, Scale(theme::kRadiusSm), theme::kPanelSunken, theme::kPanelSunken,
                              theme::kBorderSoft, Scale(1.0f));
        if (fpsHistory_.size() > 1) {
            ui_.Sparkline(spark.Inset(Scale(5.0f)), fpsHistory_, fpsColor, 0.0f, 120.0f);
        }
    }

    if (group("perf.cpu", "CPU", "CPU", "\uE950")) {
        ui_.ValueRow(row(Scale(22.0f), 2.0f), T("场景提交", "Scene submit"),
                     Fixed(renderer_.Stats().cpuSceneMs, 2) + " ms");
        ui_.ValueRow(row(Scale(22.0f), 2.0f), T("界面构建", "UI build"), Fixed(uiBuildMs_, 2) + " ms");
        ui_.ValueRow(row(Scale(22.0f), 2.0f), T("后期提交", "Post submit"),
                     Fixed(renderer_.Stats().cpuPostMs, 2) + " ms");
    }

    if (group("perf.gpu", "GPU", "GPU", "\uE7F4")) {
        const float sceneMs = static_cast<float>(renderer_.Stats().gpuSceneMs);
        const float postMs = static_cast<float>(renderer_.Stats().gpuPostMs);
        ui_.ValueRow(row(Scale(22.0f), 2.0f), T("场景渲染", "Scene render"), Fixed(sceneMs, 2) + " ms");
        ui_.ValueRow(row(Scale(22.0f), 2.0f), T("后期处理", "Post process"), Fixed(postMs, 2) + " ms");
        const float budget = 1000.0f / std::max(30.0f, fps_);
        const float usage = Clamp((sceneMs + postMs) / std::max(1.0f, budget), 0.0f, 1.0f);
        const Rect usageRow = row(Scale(18.0f), 2.0f);
        r.TextRect(T("GPU 时间 / 帧间隔", "GPU time / frame interval"), usageRow,
                   Scale(theme::kFontCaption), FontFace::Sans, theme::kTextMuted, TextAlign::Left,
                   TextVAlign::Middle);
        r.TextRect(Fixed(usage * 100.0f, 0) + "%", usageRow, Scale(theme::kFontMono), FontFace::Mono,
                   theme::kTextSecondary, TextAlign::Right, TextVAlign::Middle);
        const Rect bar = row(Scale(8.0f), 4.0f);
        r.FillRoundRect(Rect(bar.x, bar.y + Scale(1.0f), bar.w, Scale(5.0f)), Scale(2.5f), theme::kPanelSunken);
        if (usage > 0.001f) {
            r.FillRoundRect(Rect(bar.x, bar.y + Scale(1.0f), std::max(Scale(5.0f), bar.w * usage), Scale(5.0f)),
                            Scale(2.5f), usage > 0.9f ? theme::kDanger : theme::kAccent);
        }
    }

    if (group("perf.resolution", "渲染分辨率", "Render resolution", "\uE7F4")) {
        const auto& stats = renderer_.Stats();
        const int outW = stats.outputWidth > 0 ? stats.outputWidth : stats.width;
        const int outH = stats.outputHeight > 0 ? stats.outputHeight : stats.height;
        ui_.ValueRow(row(Scale(22.0f), 2.0f), T("输出分辨率", "Output size"),
                     std::to_string(outW) + " × " + std::to_string(outH));
        ui_.ValueRow(row(Scale(22.0f), 2.0f), T("场景分辨率", "Scene size"),
                     std::to_string(stats.width) + " × " + std::to_string(stats.height));
        ui_.ValueRow(row(Scale(22.0f), 2.0f), T("实际倍率", "Actual scale"),
                     Fixed(stats.renderScale, 2) + "×");
        bool dynamic = dynamicResolution_;
        if (ui_.Toggle("perf:dynamic", row(Scale(28.0f), 2.0f), T("动态分辨率", "Dynamic resolution"),
                       dynamic)) {
            dynamicResolution_ = dynamic;
            if (!dynamicResolution_) settings_.renderScale = userRenderScale_;
        }
        if (dynamicResolution_) {
            ui_.ValueRow(row(Scale(22.0f), 2.0f), T("当前渲染倍率", "Current render scale"),
                         Fixed(settings_.renderScale, 2) + "×");
        } else {
            float scale = userRenderScale_;
            if (ui_.Slider("perf:scale", row(Scale(38.0f), 4.0f), T("渲染倍率", "Render scale"), scale,
                           0.50f, 1.50f, Fixed(scale, 2) + "×",
                           T("50% 降低分辨率换取帧率；100% 原生；超过 100% 超采样。",
                             "Below 100% trades resolution for frame rate; above 100% supersamples."))) {
                userRenderScale_ = scale;
                settings_.renderScale = userRenderScale_;
            }
        }
        L.Wrapped(T("动态模式在 0.60×–1.25× 之间调整：优先用空闲 GPU 时间超采样，接近 14 ms 预算时自动降档。",
                    "Dynamic mode scales between 0.60× and 1.25×: spare GPU time becomes supersampling, "
                    "and it backs off near a 14 ms budget."),
                  theme::kFontCaption, theme::kTextFaint, 1.3f, 4, 4.0f);
    }
    if (group("perf.scene", "场景", "Scene", "\uE8A9")) {
        ui_.ValueRow(row(Scale(22.0f), 2.0f), T("绘制调用", "Draw calls"),
                     std::to_string(renderer_.Stats().drawCalls));
        ui_.ValueRow(row(Scale(22.0f), 2.0f), T("原子实例", "Atom instances"),
                     std::to_string(renderer_.Stats().atomInstances));
        ui_.ValueRow(row(Scale(22.0f), 2.0f), T("边界原子", "Boundary atoms"),
                     std::to_string(renderer_.Stats().boundaryInstances));
        ui_.ValueRow(row(Scale(22.0f), 2.0f), T("键实例", "Bond instances"),
                     std::to_string(renderer_.Stats().bondInstances));
        ui_.ValueRow(row(Scale(22.0f), 2.0f), T("场景构建", "Scene build"),
                     Fixed(renderer_.Scene().stats.buildMs, 2) + " ms");
        ui_.ValueRow(row(Scale(22.0f), 2.0f), T("工作线程", "Worker threads"),
                     std::to_string(pipeline_.Pool().ThreadCount()));
        L.Wrapped(T("以上数值直接来自每帧的 CPU 计时与 GL 计时查询，不包含任何模拟数据。",
                    "All values come from per-frame CPU timers and GL timer queries; no simulated data."),
                  theme::kFontCaption, theme::kTextFaint, 1.3f, 3, 4.0f);
    }

    cursorY = L.y;
}

// ----------------------------------------------------------------------------- settings
void App::DrawSettingsPanel(const Rect& content, float& cursorY) {
    auto& r = uiRenderer_;
    PanelLayout L{r, ui_, groupOpen_, language_, content, cursorY, dpiScale_};
    auto row = [&](float h, float gap = 5.0f) { return L.Row(h, gap); };
    auto group = [&](const char* k, const char* zh, const char* en, const char* icon) {
        return L.Group(k, zh, en, icon);
    };

    if (group("settings.interface", "界面", "Interface", "\uE713")) {
        const std::vector<std::string> languages = {"中文", "English"};
        const int newLanguage = ui_.Segmented("settings:language", row(Scale(28.0f), 6.0f), languages,
                                              static_cast<int>(language_));
        if (newLanguage != static_cast<int>(language_)) {
            language_ = static_cast<Language>(newLanguage);
        }
        ui_.Toggle("settings.floating", row(Scale(28.0f), 2.0f), T("浮动性能监视器", "Floating performance"),
                   showPerformanceOverlay_);
    }

    if (group("settings.shortcuts", "快捷键", "Shortcuts", "\uE765")) {
        struct Shortcut {
            const char* keys;
            const char* zh;
            const char* en;
        };
        const Shortcut shortcuts[] = {
            {"Ctrl + O", "打开文件", "Open file"},          {"Ctrl + L", "晶体库", "Crystal library"},
            {"Ctrl + S", "导出 PNG", "Export PNG"},         {"Ctrl + E", "编辑晶胞", "Edit unit cell"},
            {"F2", "编辑选中原子", "Edit atom"},            {"Ctrl + Z / Y", "撤销 / 重做", "Undo / redo"},
            {"Ctrl + C", "复制测量", "Copy measurements"},  {"R / Home", "适应 / 重置视角", "Fit / reset view"},
            {"M", "测量模式", "Measure mode"},              {"T", "切换显示样式", "Cycle display style"},
            {"P", "正交 / 透视", "Ortho / perspective"},    {"B / C / H", "键 / 晶胞 / 标签", "Bonds / cell / labels"},
            {"F1 / F5", "性能 / 重载着色器", "Perf / reload"}, {"Tab / Esc", "收起面板 / 取消选择", "Collapse / clear"},
        };
        for (const Shortcut& shortcut : shortcuts) {
            const Rect shortcutRow = row(Scale(24.0f), 2.0f);
            const float keyFont = Scale(theme::kFontMono);
            const float keyWidth = std::min(shortcutRow.w * 0.48f,
                                            r.Measure(shortcut.keys, keyFont, FontFace::Mono) + Scale(14.0f));
            const Rect keyPill(shortcutRow.x, shortcutRow.y + Scale(2.0f), keyWidth, shortcutRow.h - Scale(4.0f));
            r.FillRoundRectBorder(keyPill, Scale(4.0f), theme::kPanelRaised, theme::kCard,
                                  theme::kBorderSoft, Scale(1.0f));
            r.TextRect(shortcut.keys, keyPill, keyFont, FontFace::Mono, theme::kTextSecondary,
                       TextAlign::Center, TextVAlign::Middle);
            r.TextRect(T(shortcut.zh, shortcut.en),
                       Rect(keyPill.Right() + Scale(8.0f), shortcutRow.y,
                            shortcutRow.Right() - keyPill.Right() - Scale(8.0f), shortcutRow.h),
                       Scale(theme::kFontCaption), FontFace::Sans, theme::kTextMuted, TextAlign::Right,
                       TextVAlign::Middle);
        }
    }

    if (group("settings.about", "关于", "About", "\uE946")) {
#ifndef CRYSTALPP_VERSION_STRING
#define CRYSTALPP_VERSION_STRING "crystal++ 1.6.0"
#endif
        ui_.ValueRow(row(Scale(22.0f), 2.0f), T("版本", "Version"), CRYSTALPP_VERSION_STRING);
        ui_.ValueRow(row(Scale(22.0f), 2.0f), T("图形设备", "GPU"),
                     glContext_.info.renderer.empty() ? "--" : glContext_.info.renderer.substr(0, 32));
        ui_.ValueRow(row(Scale(22.0f), 2.0f), T("OpenGL", "OpenGL"),
                     glContext_.info.version.empty() ? "--" : glContext_.info.version.substr(0, 28));
        ui_.ValueRow(row(Scale(22.0f), 2.0f), T("工作线程", "Worker threads"),
                     std::to_string(pipeline_.Pool().ThreadCount()));
        L.Wrapped(T("面向科研与专业展示的原生晶体学工作台。所有晶体数据、成键与统计均由本地引擎计算。",
                    "A native crystallography workstation for research and professional presentation. "
                    "All crystal data, bonding and statistics are computed locally."),
                  theme::kFontCaption, theme::kTextFaint, 1.3f, 4, 6.0f);
        if (ui_.Button("settings:data", row(Scale(30.0f), 4.0f), T("打开晶体库文件夹", "Open library folder"))) {
            ShellExecuteW(nullptr, L"open", libraryDirectory_.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        if (ui_.Button("settings:reset", row(Scale(30.0f), 4.0f), T("恢复默认显示设置", "Reset display settings"))) {
            settings_ = gfx::RenderSettings{};
            settings_.style = gfx::kStyleBallStick;
            settings_.atomScale = 0.32f;
            ApplyQualityPreset(2);
            renderer_.ResetElementStyles();
            renderer_.SetSettings(settings_);
            panelWidth_ = 320.0f;
            SetStatus(T("显示设置已恢复默认", "Display settings restored"), 3.0);
        }
    }

    cursorY = L.y;
}

}  // namespace cx::app
