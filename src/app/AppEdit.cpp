// crystal++ — atom/cell editing, undo/redo and the edit dialogs.
#include "app/App.h"

#include "core/ElementTable.h"
#include "core/SceneBuilder.h"
#include "core/Text.h"
#include "platform/Win32.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace cx::app {

using gfx::FontFace;
using gfx::TextAlign;
using gfx::TextVAlign;

namespace {

std::string CoordText(double value) {
    char text[64];
    std::snprintf(text, sizeof(text), "%.6f", value);
    return text;
}

bool ParseEditNumber(std::string_view raw, double& value) {
    const std::string text = Trim(raw);
    if (text.empty()) return false;
    const size_t slash = text.find('/');
    if (slash != std::string::npos) {
        double numerator = 0.0;
        double denominator = 0.0;
        if (!ParseDouble(text.substr(0, slash), numerator) ||
            !ParseDouble(text.substr(slash + 1), denominator) || std::fabs(denominator) < 1e-12) {
            return false;
        }
        value = numerator / denominator;
        return std::isfinite(value);
    }
    return ParseDouble(text, value) && std::isfinite(value);
}

}  // namespace

void App::PushUndoSnapshot() {
    if (!structure_) return;
    EditSnapshot snapshot;
    snapshot.structure = *structure_;
    snapshot.atomsEdited = atomsEdited_;
    snapshot.modified = modified_;
    undoStack_.push_back(std::move(snapshot));
    if (undoStack_.size() > 50) undoStack_.pop_front();
    redoStack_.clear();
}

void App::OpenEditAtomModal(bool addMode) {
    if (!structure_ || (!addMode && structure_->atoms.empty())) {
        SetStatus(T("请先载入结构", "Load a structure first"), 2.5);
        return;
    }
    if (!structure_->cell.valid) {
        SetStatus(T("当前结构没有可编辑的晶胞", "Current structure has no unit cell"), 2.5);
        return;
    }
    editError_.clear();
    editAtomAdd_ = addMode;
    if (!addMode) {
        int source = -1;
        if (!selectedAtoms_.empty()) {
            const int sceneIndex = selectedAtoms_.front();
            const auto& sceneAtoms = renderer_.Scene().atoms;
            if (sceneIndex >= 0 && static_cast<size_t>(sceneIndex) < sceneAtoms.size()) {
                source = sceneAtoms[static_cast<size_t>(sceneIndex)].site;
            }
        }
        if (source < 0 || static_cast<size_t>(source) >= structure_->atoms.size()) {
            SetStatus(T("请先在视窗中选中一个原子", "Select an atom in the viewport first"), 3.0);
            return;
        }
        const Atom& atom = structure_->atoms[static_cast<size_t>(source)];
        editElement_ = GetElement(atom.z).symbol;
        editX_ = CoordText(atom.frac.x);
        editY_ = CoordText(atom.frac.y);
        editZ_ = CoordText(atom.frac.z);
        char occupancy[32];
        std::snprintf(occupancy, sizeof(occupancy), "%.3f", atom.occupancy);
        editOcc_ = occupancy;
    } else {
        editElement_ = "C";
        editX_ = "0.500000";
        editY_ = "0.500000";
        editZ_ = "0.500000";
        editOcc_ = "1.000";
    }
    editAtomOpen_ = true;
    editCellOpen_ = false;
}

void App::OpenEditCellModal() {
    if (!structure_ || !structure_->cell.valid) {
        SetStatus(T("没有可编辑的晶胞", "No editable unit cell"), 2.5);
        return;
    }
    const Cell& cell = structure_->cell;
    editA_ = CoordText(cell.a);
    editB_ = CoordText(cell.b);
    editC_ = CoordText(cell.c);
    editAlpha_ = CoordText(cell.alpha);
    editBeta_ = CoordText(cell.beta);
    editGamma_ = CoordText(cell.gamma);
    editError_.clear();
    editCellOpen_ = true;
    editAtomOpen_ = false;
    ui_.ClearFocus();
}

bool App::ApplyAtomEditValues(int z, double x, double y, double zcoord, double occupancy, bool add,
                              std::string* error, int* newSource) {
    if (!structure_) {
        if (error) *error = T("没有结构", "No structure");
        return false;
    }
    if (z < 1 || z > 118) {
        if (error) *error = T("未知元素符号", "Unknown element symbol");
        return false;
    }
    if (!std::isfinite(occupancy) || occupancy <= 0.0 || occupancy > 1.0 + 1e-6) {
        if (error) *error = T("占位率必须在 (0, 1] 之间", "Occupancy must be in (0, 1]");
        return false;
    }
    occupancy = std::min(1.0, occupancy);
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(zcoord) || !structure_->cell.valid) {
        if (error) *error = T("坐标或晶胞无效", "Invalid coordinates or unit cell");
        return false;
    }
    int source = -1;
    if (!add) {
        if (selectedAtoms_.empty()) {
            if (error) *error = T("请先选中一个原子", "Select an atom first");
            return false;
        }
        const auto& sceneAtoms = renderer_.Scene().atoms;
        const int sceneIndex = selectedAtoms_.front();
        if (sceneIndex < 0 || static_cast<size_t>(sceneIndex) >= sceneAtoms.size()) {
            if (error) *error = T("所选原子无效", "Selected atom is invalid");
            return false;
        }
        source = sceneAtoms[static_cast<size_t>(sceneIndex)].site;
        if (source < 0 || static_cast<size_t>(source) >= structure_->atoms.size()) {
            if (error) *error = T("所选原子不在原胞中", "Selected atom is not in the primary cell");
            return false;
        }
    }
    PushUndoSnapshot();
    const DVec3 frac(x, y, zcoord);
    const DVec3 cart = structure_->cell.ToCart(frac);
    if (add) {
        Atom atom;
        atom.frac = frac;
        atom.cart = cart;
        atom.z = z;
        atom.site = -1;
        atom.symOp = 0;
        atom.occupancy = static_cast<float>(occupancy);
        atom.generated = false;
        structure_->atoms.push_back(atom);
        source = static_cast<int>(structure_->atoms.size()) - 1;
        atomsEdited_ = true;
        modified_ = true;
    } else {
        Atom& atom = structure_->atoms[static_cast<size_t>(source)];
        atom.frac = frac;
        atom.cart = cart;
        atom.z = z;
        atom.site = -1;
        atom.occupancy = static_cast<float>(occupancy);
        atomsEdited_ = true;
        modified_ = true;
    }
    if (newSource) *newSource = source;
    RefreshAfterStructureChange(source);
    SetStatus(add ? T("原子已添加", "Atom added") : T("原子已修改", "Atom updated"), 3.0);
    return true;
}

bool App::ApplyCellEditValues(double a, double b, double c, double alpha, double beta, double gamma,
                              std::string* error) {
    if (!structure_) {
        if (error) *error = T("没有结构", "No structure");
        return false;
    }
    Cell cell;
    if (!cell.SetFromParameters(a, b, c, alpha, beta, gamma)) {
        if (error) *error = T("晶胞参数无效：边长需为正，角度需在 0–180° 之间",
                              "Invalid cell: lengths must be positive and angles between 0 and 180 degrees");
        return false;
    }
    PushUndoSnapshot();
    structure_->cell = cell;
    for (Atom& atom : structure_->atoms) atom.cart = cell.ToCart(atom.frac);
    for (AtomSite& site : structure_->sites) site.cart = cell.ToCart(site.frac);
    modified_ = true;
    RefreshAfterStructureChange(-1);
    SetStatus(T("晶胞参数已更新", "Cell parameters updated"), 3.0);
    return true;
}

void App::ApplyAtomEdit() {
    int z = AtomicNumberFromText(Trim(editElement_));
    double x = 0.0;
    double y = 0.0;
    double zcoord = 0.0;
    double occupancy = 1.0;
    if (z <= 0) {
        editError_ = T("未知元素符号", "Unknown element symbol");
        return;
    }
    if (!ParseEditNumber(editX_, x) || !ParseEditNumber(editY_, y) || !ParseEditNumber(editZ_, zcoord)) {
        editError_ = T("坐标必须是数字或分数（如 1/2）", "Coordinates must be numbers or fractions (e.g. 1/2)");
        return;
    }
    if (!ParseEditNumber(editOcc_, occupancy)) {
        editError_ = T("占位率无效", "Invalid occupancy");
        return;
    }
    std::string error;
    if (!ApplyAtomEditValues(z, x, y, zcoord, occupancy, editAtomAdd_, &error, nullptr)) {
        editError_ = error;
        return;
    }
    editAtomOpen_ = false;
    ui_.ClearFocus();
}

void App::ApplyCellEdit() {
    double a = 0.0;
    double b = 0.0;
    double c = 0.0;
    double alpha = 0.0;
    double beta = 0.0;
    double gamma = 0.0;
    if (!ParseEditNumber(editA_, a) || !ParseEditNumber(editB_, b) || !ParseEditNumber(editC_, c) ||
        !ParseEditNumber(editAlpha_, alpha) || !ParseEditNumber(editBeta_, beta) ||
        !ParseEditNumber(editGamma_, gamma)) {
        editError_ = T("所有晶胞参数都必须是数字", "All cell parameters must be numbers");
        return;
    }
    std::string error;
    if (!ApplyCellEditValues(a, b, c, alpha, beta, gamma, &error)) {
        editError_ = error;
        return;
    }
    editCellOpen_ = false;
    ui_.ClearFocus();
}

void App::DeleteSelectedAtom() {
    if (!structure_ || structure_->atoms.empty()) {
        SetStatus(T("没有可删除的原子", "No atoms to delete"), 2.5);
        return;
    }
    if (structure_->atoms.size() <= 1) {
        SetStatus(T("不能删除最后一个原子", "Cannot delete the last atom"), 2.5);
        return;
    }
    if (selectedAtoms_.empty()) {
        SetStatus(T("请先选中一个原子", "Select an atom first"), 2.5);
        return;
    }
    const auto& sceneAtoms = renderer_.Scene().atoms;
    const int sceneIndex = selectedAtoms_.front();
    if (sceneIndex < 0 || static_cast<size_t>(sceneIndex) >= sceneAtoms.size()) {
        SetStatus(T("所选原子无效", "Selected atom is invalid"), 2.5);
        return;
    }
    const int source = sceneAtoms[static_cast<size_t>(sceneIndex)].site;
    if (source < 0 || static_cast<size_t>(source) >= structure_->atoms.size()) {
        SetStatus(T("所选原子不在原胞中", "Selected atom is not in the primary cell"), 2.5);
        return;
    }
    PushUndoSnapshot();
    structure_->atoms.erase(structure_->atoms.begin() + source);
    atomsEdited_ = true;
    modified_ = true;
    selectedAtoms_.clear();
    pendingSelectSource_ = -1;
    RefreshAfterStructureChange(-1);
    SetStatus(T("原子已删除", "Atom deleted"), 3.0);
}

void App::RefreshStructureMetadata() {
    if (!structure_) return;
    RefreshStructure(*structure_);
    availableElements_ = structure_->elementOrder;
    std::sort(availableElements_.begin(), availableElements_.end(), [this](int a, int b) {
        const auto ita = structure_->elementCounts.find(a);
        const auto itb = structure_->elementCounts.find(b);
        const int ca = ita != structure_->elementCounts.end() ? ita->second : 0;
        const int cb = itb != structure_->elementCounts.end() ? itb->second : 0;
        return ca != cb ? ca > cb : a < b;
    });
    if (structure_->elementCounts.find(polyCenterZ_) == structure_->elementCounts.end()) {
        polyCenterZ_ = DefaultPolyhedronCenterZ(*structure_);
    }
    polyCenterChoice_ = 0;
    for (size_t i = 0; i < availableElements_.size(); ++i) {
        if (availableElements_[i] == polyCenterZ_) polyCenterChoice_ = static_cast<int>(i);
    }
    documentSubtitle_ = structure_->cellContents.empty() ? structure_->formula : structure_->cellContents;
}

void App::RefreshAfterStructureChange(int selectSource) {
    if (!structure_) return;
    ClearTopology();
    RebuildBondTable(*structure_, bonding_);
    RefreshStructureMetadata();
    selectedAtoms_.clear();
    measureAnchors_.clear();
    measurements_.clear();
    hoveredAtom_ = -1;
    pendingSelectSource_ = selectSource;
    RequestSceneRebuild(true);
    UpdateWindowTitle();
}

void App::Undo() {
    if (!structure_ || undoStack_.empty()) return;
    EditSnapshot current;
    current.structure = *structure_;
    current.atomsEdited = atomsEdited_;
    current.modified = modified_;
    EditSnapshot previous = std::move(undoStack_.back());
    undoStack_.pop_back();
    redoStack_.push_back(std::move(current));
    if (redoStack_.size() > 50) redoStack_.pop_front();
    *structure_ = std::move(previous.structure);
    atomsEdited_ = previous.atomsEdited;
    modified_ = previous.modified;
    RefreshAfterStructureChange(-1);
    SetStatus(T("已撤销", "Undone"), 2.5);
}

void App::Redo() {
    if (!structure_ || redoStack_.empty()) return;
    EditSnapshot current;
    current.structure = *structure_;
    current.atomsEdited = atomsEdited_;
    current.modified = modified_;
    EditSnapshot next = std::move(redoStack_.back());
    redoStack_.pop_back();
    undoStack_.push_back(std::move(current));
    if (undoStack_.size() > 50) undoStack_.pop_front();
    *structure_ = std::move(next.structure);
    atomsEdited_ = next.atomsEdited;
    modified_ = next.modified;
    RefreshAfterStructureChange(-1);
    SetStatus(T("已重做", "Redone"), 2.5);
}

// ----------------------------------------------------------------------------- dialog
void App::DrawEditModal() {
    if (!editAtomOpen_ && !editCellOpen_) return;
    ui_.SetInputBlocked(false);
    auto& r = uiRenderer_;
    const bool cellMode = editCellOpen_;
    r.FillRect(Rect(0.0f, 0.0f, static_cast<float>(width_), static_cast<float>(height_)),
               Color(0.0f, 0.0f, 0.0f, 0.58f));

    const float panelWidth = Scale(500.0f);
    const float panelHeight = Scale(cellMode ? 548.0f : 520.0f);
    const Rect panel(static_cast<float>(width_) * 0.5f - panelWidth * 0.5f,
                     static_cast<float>(height_) * 0.5f - panelHeight * 0.5f, panelWidth, panelHeight);
    r.Shadow(panel.Offset(0.0f, Scale(8.0f)), Scale(14.0f), Scale(34.0f), Color(0.0f, 0.0f, 0.0f, 0.62f));
    r.FillRoundRectGradient(panel, Scale(14.0f), Color(0.086f, 0.110f, 0.138f, 0.99f),
                            Color(0.056f, 0.072f, 0.092f, 0.99f));
    r.StrokeRoundRect(panel, Scale(14.0f), theme::kBorderStrong, Scale(1.0f));

    const Rect header(panel.x + Scale(24.0f), panel.y + Scale(18.0f), panel.w - Scale(72.0f),
                      Scale(38.0f));
    const std::string title = cellMode ? T("编辑晶胞参数", "Edit unit cell")
                                       : (editAtomAdd_ ? T("添加原子", "Add atom")
                                                       : T("编辑原子", "Edit atom"));
    r.Text(title, header.x, header.y + Scale(26.0f), Scale(theme::kFontHeadline), FontFace::Medium,
           theme::kText);
    const Rect close(panel.Right() - Scale(48.0f), panel.y + Scale(18.0f), Scale(28.0f),
                     Scale(28.0f));
    if (ui_.IconButton("edit:close", close, "\uE711", T("关闭", "Close"))) {
        editAtomOpen_ = false;
        editCellOpen_ = false;
        ui_.ClearFocus();
        return;
    }

    const Rect hint(panel.x + Scale(24.0f), panel.y + Scale(60.0f), panel.w - Scale(48.0f),
                    Scale(36.0f));
    r.TextWrapped(cellMode ? T("分数坐标保持不变，笛卡尔坐标、键长与场景会按新晶胞重算。",
                               "Fractional coordinates stay fixed; Cartesian positions, bonds and the scene "
                               "are rebuilt for the new cell.")
                           : T("编辑当前单胞中的展开原子；修改后按 P1 写出 CIF。Ctrl+Z 可撤销。",
                               "Edits the expanded atoms of the current cell; the CIF is written as P1 after "
                               "an atom edit. Ctrl+Z undoes."),
                  hint, Scale(theme::kFontCaption), FontFace::Sans, theme::kTextMuted, 1.35f, 2);

    float y = panel.y + Scale(108.0f);
    bool submit = false;
    auto field = [&](const char* id, const char* zh, const char* en, std::string& value,
                     const char* placeholder) {
        const Rect label(panel.x + Scale(28.0f), y, Scale(132.0f), Scale(38.0f));
        r.TextRect(T(zh, en), label, Scale(theme::kFontSmall), FontFace::Sans, theme::kTextSecondary,
                   TextAlign::Left, TextVAlign::Middle);
        const Rect input(panel.x + Scale(164.0f), y, panel.w - Scale(192.0f), Scale(36.0f));
        if (ui_.TextField(id, input, value, placeholder)) submit = true;
        y += Scale(46.0f);
    };

    if (cellMode) {
        field("editcell:a", "a (Å)", "a (Å)", editA_, "5.640");
        field("editcell:b", "b (Å)", "b (Å)", editB_, "5.640");
        field("editcell:c", "c (Å)", "c (Å)", editC_, "5.640");
        field("editcell:alpha", "α (°)", "α (°)", editAlpha_, "90");
        field("editcell:beta", "β (°)", "β (°)", editBeta_, "90");
        field("editcell:gamma", "γ (°)", "γ (°)", editGamma_, "90");
    } else {
        field("edit:element", "元素", "Element", editElement_, "Na");
        field("edit:x", "分数坐标 a", "Fractional a", editX_, "0.000000");
        field("edit:y", "分数坐标 b", "Fractional b", editY_, "0.000000");
        field("edit:z", "分数坐标 c", "Fractional c", editZ_, "0.000000");
        field("edit:occupancy", "占位率", "Occupancy", editOcc_, "1.000");
    }

    if (submit) {
        if (cellMode) {
            ApplyCellEdit();
        } else {
            ApplyAtomEdit();
        }
        if (!editAtomOpen_ && !editCellOpen_) return;
    }

    if (!editError_.empty()) {
        r.TextWrapped(editError_, Rect(panel.x + Scale(28.0f), y, panel.w - Scale(56.0f), Scale(34.0f)),
                      Scale(theme::kFontCaption), FontFace::Sans, theme::kDanger, 1.3f, 2);
    }
    y = panel.Bottom() - Scale(52.0f);
    if (!cellMode && !editAtomAdd_) {
        if (ui_.Button("edit:delete", Rect(panel.x + Scale(24.0f), y, Scale(128.0f), Scale(32.0f)),
                       T("删除原子", "Delete atom"), ButtonOptions{ButtonKind::Danger})) {
            DeleteSelectedAtom();
            editAtomOpen_ = false;
            ui_.ClearFocus();
            return;
        }
    }
    const float buttonWidth = Scale(104.0f);
    if (ui_.Button("edit:cancel",
                   Rect(panel.Right() - Scale(24.0f) - buttonWidth * 2.0f - Scale(8.0f), y,
                        buttonWidth, Scale(32.0f)),
                   T("取消", "Cancel"))) {
        editAtomOpen_ = false;
        editCellOpen_ = false;
        ui_.ClearFocus();
        return;
    }
    ButtonOptions primary;
    primary.kind = ButtonKind::Primary;
    const Rect applyRect(panel.Right() - Scale(24.0f) - buttonWidth, y, buttonWidth, Scale(32.0f));
    if (ui_.Button("edit:apply", applyRect, T("应用", "Apply"), primary)) {
        if (cellMode) {
            ApplyCellEdit();
        } else {
            ApplyAtomEdit();
        }
    }
}
}  // namespace cx::app