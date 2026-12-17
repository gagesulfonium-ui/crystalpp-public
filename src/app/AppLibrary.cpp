// crystal++ — the offline crystal library browser.
#include "app/App.h"

#include "core/Parsers.h"
#include "core/Text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace cx::app {

namespace {

using gfx::FontFace;
using gfx::TextAlign;
using gfx::TextVAlign;

std::string NormalizeSearch(std::string_view text) {
    // Fold Unicode subscript digits (U+2080..U+2089) to ASCII '0'..'9', lower
    // ASCII letters, and strip whitespace / hyphens / dots so "SiO2" matches
    // "SiO₂" and "fm-3m" matches "F m -3 m".
    std::string compact;
    compact.reserve(text.size());
    size_t index = 0;
    while (index < text.size()) {
        const char32_t cp = DecodeUtf8(text, index);
        if (cp >= 0x2080 && cp <= 0x2089) {
            compact.push_back(static_cast<char>('0' + (cp - 0x2080)));
            continue;
        }
        if (cp == U' ' || cp == U'\t' || cp == U'-' || cp == U'_') continue;
        if (cp < 0x80) {
            const char ch = static_cast<char>(cp);
            compact.push_back((ch >= 'A' && ch <= 'Z') ? static_cast<char>(ch - 'A' + 'a') : ch);
        } else {
            AppendUtf8(compact, cp);
        }
    }
    return compact;
}

}  // namespace

void App::LoadLibraryIndex() {
    libraryEntries_.clear();
    const std::filesystem::path indexPath = libraryDirectory_ / L"index.tsv";
    std::string text;
    if (!ReadTextFile(indexPath.wstring(), text, nullptr)) return;
    size_t cursor = 0;
    bool firstLine = true;
    while (cursor <= text.size()) {
        size_t lineEnd = text.find('\n', cursor);
        if (lineEnd == std::string::npos) lineEnd = text.size();
        std::string line = text.substr(cursor, lineEnd - cursor);
        cursor = lineEnd + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        if (firstLine) {
            firstLine = false;
            if (line.rfind("file\t", 0) == 0) continue;
        }
        std::vector<std::string> parts = Split(line, '\t');
        if (parts.size() < 3) continue;
        LibraryEntry entry;
        entry.file = Trim(parts[0]);
        if (entry.file.empty()) continue;
        entry.zh = parts.size() > 1 ? Trim(parts[1]) : std::string();
        entry.en = parts.size() > 2 ? Trim(parts[2]) : std::string();
        entry.formula = parts.size() > 3 ? Trim(parts[3]) : std::string();
        entry.spaceGroup = parts.size() > 4 ? Trim(parts[4]) : std::string();
        entry.cod = parts.size() > 5 ? Trim(parts[5]) : std::string();
        entry.path = (libraryDirectory_ / Utf8ToWide(entry.file)).wstring();
        entry.searchKey = NormalizeSearch(entry.en + " " + entry.zh + " " + entry.formula + " " +
                                          entry.spaceGroup + " " + entry.cod + " " + entry.file);
        libraryEntries_.push_back(std::move(entry));
    }
    std::sort(libraryEntries_.begin(), libraryEntries_.end(), [](const LibraryEntry& a, const LibraryEntry& b) {
        return ToLower(a.en) < ToLower(b.en);
    });
    FilterLibrary();
}

void App::FilterLibrary() {
    libraryMatches_.clear();
    libraryMatches_.reserve(libraryEntries_.size());
    const std::string query = NormalizeSearch(librarySearch_);
    for (size_t i = 0; i < libraryEntries_.size(); ++i) {
        if (query.empty() || libraryEntries_[i].searchKey.find(query) != std::string::npos) {
            libraryMatches_.push_back(static_cast<int>(i));
        }
    }
    libraryScroll_ = 0.0f;
    if (libraryMatches_.empty()) {
        librarySelected_ = -1;
    } else if (!query.empty() && librarySelected_ < 0) {
        librarySelected_ = 0;
    } else if (librarySelected_ >= static_cast<int>(libraryMatches_.size())) {
        librarySelected_ = 0;
    }
}

void App::OpenLibraryModal() {
    if (libraryEntries_.empty()) LoadLibraryIndex();
    showLibrary_ = true;
    librarySearch_.clear();
    FilterLibrary();
    librarySelected_ = -1;
    libraryScroll_ = 0.0f;
}

void App::DrawLibraryModal() {
    ui_.SetInputBlocked(false);
    auto& r = uiRenderer_;
    // Dim the whole window.
    r.FillRect(Rect(0, 0, static_cast<float>(width_), static_cast<float>(height_)), Color(0, 0, 0, 0.58f));

    const float panelWidth = std::min(Scale(780.0f), static_cast<float>(width_) - Scale(96.0f));
    const float panelHeight = std::min(Scale(620.0f), static_cast<float>(height_) - Scale(120.0f));
    const Rect panel(static_cast<float>(width_) * 0.5f - panelWidth * 0.5f,
                     static_cast<float>(height_) * 0.5f - panelHeight * 0.5f, panelWidth, panelHeight);
    r.Shadow(panel.Offset(0.0f, Scale(10.0f)), Scale(16.0f), Scale(36.0f), Color(0, 0, 0, 0.62f));
    r.FillRoundRectGradient(panel, Scale(16.0f), Color(0.086f, 0.110f, 0.138f, 0.99f),
                            Color(0.054f, 0.070f, 0.090f, 0.99f));
    r.StrokeRoundRect(panel, Scale(16.0f), theme::kBorderStrong, Scale(1.0f));

    // Click outside closes.
    if (!panel.Contains(uiInput_.mouse) && uiInput_.pressed[0]) {
        showLibrary_ = false;
        ui_.ClearFocus();
        return;
    }

    const Rect header(panel.x + Scale(28.0f), panel.y + Scale(22.0f), panel.w - Scale(56.0f), Scale(40.0f));
    r.Text(T("晶体库", "Crystal library"), header.x, header.y + Scale(28.0f), Scale(theme::kFontHeadline),
           FontFace::Medium, theme::kText);
    char count[64];
    std::snprintf(count, sizeof(count), "%d / %d", static_cast<int>(libraryMatches_.size()),
                  static_cast<int>(libraryEntries_.size()));
    r.TextRect(count, Rect(panel.Right() - Scale(190.0f), header.y, Scale(120.0f), header.h),
               Scale(theme::kFontMono), FontFace::Mono, theme::kTextMuted, TextAlign::Right, TextVAlign::Middle);
    const Rect close(panel.Right() - Scale(52.0f), panel.y + Scale(24.0f), Scale(28.0f), Scale(28.0f));
    if (ui_.IconButton("library:close", close, "\uE711", T("关闭", "Close"))) {
        showLibrary_ = false;
        ui_.ClearFocus();
        return;
    }

    const Rect search(panel.x + Scale(28.0f), panel.y + Scale(72.0f), panel.w - Scale(56.0f), Scale(38.0f));
    bool focused = false;
    const std::string before = librarySearch_;
    const bool submitted = ui_.TextField(
        "library:search", search, librarySearch_,
        T("搜索名称、化学式、空间群或 COD 编号…", "Search name, formula, space group or COD id…"), &focused);
    if (librarySearch_ != before) FilterLibrary();
    if ((submitted || (!focused && ui_.KeyPressed(VK_RETURN))) && !libraryMatches_.empty()) {
        const int pick = (librarySelected_ >= 0 &&
                          static_cast<size_t>(librarySelected_) < libraryMatches_.size())
                             ? librarySelected_
                             : 0;
        const int entryIndex = libraryMatches_[static_cast<size_t>(pick)];
        const std::wstring path = libraryEntries_[static_cast<size_t>(entryIndex)].path;
        showLibrary_ = false;
        ui_.ClearFocus();
        OpenStructure(path);
        return;
    }

    const Rect list(panel.x + Scale(20.0f), search.Bottom() + Scale(12.0f), panel.w - Scale(40.0f),
                    panel.Bottom() - search.Bottom() - Scale(74.0f));
    r.FillRoundRectBorder(list, Scale(theme::kRadius), theme::kPanelSunken.WithAlpha(0.55f),
                          theme::kPanelSunken.WithAlpha(0.55f), theme::kBorderSoft, Scale(1.0f));
    const float rowHeight = Scale(56.0f);
    const float contentHeight = static_cast<float>(libraryMatches_.size()) * (rowHeight + Scale(4.0f));
    const float scroll = ui_.ScrollArea("library:scroll", list, contentHeight, libraryScroll_);
    r.PushClip(list);
    if (libraryMatches_.empty()) {
        r.TextRect(T("没有匹配的晶体结构", "No matching crystal structures"), list,
                   Scale(theme::kFontBody), FontFace::Sans, theme::kTextMuted, TextAlign::Center,
                   TextVAlign::Middle);
    } else {
        const int firstVisible = std::max(0, static_cast<int>(scroll / (rowHeight + Scale(4.0f))) - 1);
        const int lastVisible = std::min(static_cast<int>(libraryMatches_.size()) - 1,
                                         static_cast<int>((scroll + list.h) / (rowHeight + Scale(4.0f))) + 1);
        int doubleClickedEntry = -1;
        for (int i = firstVisible; i <= lastVisible; ++i) {
            const int entryIndex = libraryMatches_[static_cast<size_t>(i)];
            const LibraryEntry& entry = libraryEntries_[static_cast<size_t>(entryIndex)];
            const float rowTop = list.y + Scale(4.0f) + static_cast<float>(i) * (rowHeight + Scale(4.0f)) - scroll;
            const Rect row(list.x + Scale(8.0f), rowTop, list.w - Scale(18.0f), rowHeight);
            if (row.Bottom() < list.y || row.y > list.Bottom()) continue;
            const std::string title = language_ == Language::Chinese && !entry.zh.empty() ? entry.zh : entry.en;
            std::string subtitle = entry.formula;
            if (!entry.spaceGroup.empty()) subtitle += "  ·  " + entry.spaceGroup;
            if (!entry.cod.empty()) subtitle += "  ·  COD " + entry.cod;
            const bool selected = librarySelected_ == i;
            const bool clicked = ui_.ListRow("library:row:" + std::to_string(i), row, title, subtitle, selected,
                                             theme::kAccent, "\uE8A9", false);
            if (clicked) {
                librarySelected_ = i;
                if (uiInput_.doubleClick) {
                    doubleClickedEntry = entryIndex;
                    break;
                }
            }
        }
        if (doubleClickedEntry >= 0) {
            r.PopClip();
            const std::wstring path = libraryEntries_[static_cast<size_t>(doubleClickedEntry)].path;
            showLibrary_ = false;
            ui_.ClearFocus();
            OpenStructure(path);
            return;
        }
    }
    r.PopClip();

    // Footer.
    const Rect footer(panel.x + Scale(28.0f), panel.Bottom() - Scale(52.0f), panel.w - Scale(56.0f), Scale(34.0f));
    r.TextRect(T("双击或按 Enter 打开 · Esc 关闭", "Double-click or press Enter to open · Esc to close"),
               Rect(footer.x, footer.y, footer.w * 0.62f, footer.h), Scale(theme::kFontCaption), FontFace::Sans,
               theme::kTextMuted, TextAlign::Left, TextVAlign::Middle);
    const Rect openButton(footer.Right() - Scale(120.0f), footer.y + Scale(1.0f), Scale(120.0f), Scale(32.0f));
    const bool validSelection =
        librarySelected_ >= 0 && static_cast<size_t>(librarySelected_) < libraryMatches_.size();
    ButtonOptions primary;
    primary.kind = ButtonKind::Primary;
    primary.enabled = validSelection;
    if (ui_.Button("library:open", openButton, T("打开", "Open"), primary) && validSelection) {
        const int entryIndex = libraryMatches_[static_cast<size_t>(librarySelected_)];
        const std::wstring path = libraryEntries_[static_cast<size_t>(entryIndex)].path;
        showLibrary_ = false;
        ui_.ClearFocus();
        OpenStructure(path);
        return;
    }
}

}  // namespace cx::app
