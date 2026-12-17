// crystal++ — deterministic interaction automation used by the QA scripts.
//
// A script drives the application through the same host event handlers that
// Windows uses, so hit-testing, DPI mapping, widget press/release semantics and
// window state transitions are exercised for real. Frames are the unit of time:
// every `wait` blocks the script until the given number of frames has elapsed.
#include "app/App.h"

#include "core/ElementTable.h"
#include "core/Parsers.h"
#include "core/Text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <windows.h>

namespace cx::app {

namespace {

std::string TrimLine(std::string_view text) {
    size_t begin = 0;
    while (begin < text.size() && (text[begin] == ' ' || text[begin] == '\t' || text[begin] == '\r')) ++begin;
    size_t end = text.size();
    while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r')) --end;
    return std::string(text.substr(begin, end - begin));
}

std::vector<std::string> Tokenize(const std::string& line) {
    std::vector<std::string> tokens;
    std::istringstream stream(line);
    std::string token;
    while (stream >> token) tokens.push_back(token);
    return tokens;
}

bool ParseOnOff(const std::string& value, bool& out) {
    if (value == "on" || value == "1" || value == "true") {
        out = true;
        return true;
    }
    if (value == "off" || value == "0" || value == "false") {
        out = false;
        return true;
    }
    return false;
}

int VkFromName(const std::string& raw) {
    std::string name = raw;
    for (char& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    static const struct {
        const char* name;
        int vk;
    } table[] = {
        {"F1", VK_F1},         {"F2", VK_F2},           {"F3", VK_F3},         {"F4", VK_F4},
        {"F5", VK_F5},         {"F6", VK_F6},           {"F7", VK_F7},         {"F8", VK_F8},
        {"F9", VK_F9},         {"F10", VK_F10},         {"F11", VK_F11},       {"F12", VK_F12},
        {"ESC", VK_ESCAPE},    {"ESCAPE", VK_ESCAPE},   {"TAB", VK_TAB},       {"ENTER", VK_RETURN},
        {"RETURN", VK_RETURN}, {"BACKSPACE", VK_BACK},  {"DELETE", VK_DELETE}, {"HOME", VK_HOME},
        {"END", VK_END},       {"LEFT", VK_LEFT},       {"RIGHT", VK_RIGHT},   {"UP", VK_UP},
        {"DOWN", VK_DOWN},     {"SPACE", VK_SPACE},     {"PAGEUP", VK_PRIOR},  {"PAGEDOWN", VK_NEXT},
        {"PLUS", VK_OEM_PLUS}, {"MINUS", VK_OEM_MINUS},
    };
    for (const auto& entry : table) {
        if (name == entry.name) return entry.vk;
    }
    if (name.size() == 1) {
        const char c = name[0];
        if (c >= 'A' && c <= 'Z') return c;
        if (c >= '0' && c <= '9') return c;
    }
    return 0;
}

void AppendJsonEscaped(std::string& out, const std::string& text) {
    for (char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buffer[8];
                    std::snprintf(buffer, sizeof(buffer), "\\u%04x", static_cast<unsigned>(c));
                    out += buffer;
                } else {
                    out += c;
                }
        }
    }
}

std::string Num(double value) {
    if (!std::isfinite(value)) return "0";
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.6g", value);
    return buffer;
}

}  // namespace

// ----------------------------------------------------------------------------- loading
void App::LoadAutomationScript(const std::wstring& path) {
    std::string text;
    if (!ReadTextFile(path, text, nullptr)) {
        automationLog_ += "cannot open script\n";
        automationFailures_.push_back("cannot open script");
        automationActive_ = true;
        return;
    }
    std::istringstream lines(text);
    std::string raw;
    int lineNumber = 0;
    while (std::getline(lines, raw)) {
        ++lineNumber;
        const size_t comment = raw.find('#');
        if (comment != std::string::npos) raw = raw.substr(0, comment);
        raw = TrimLine(raw);
        if (raw.empty()) continue;
        const std::vector<std::string> tokens = Tokenize(raw);
        if (tokens.empty()) continue;
        const std::string& command = tokens[0];
        auto fail = [&](const char* why) {
            const std::string msg = "line " + std::to_string(lineNumber) + ": " + command + " " + why;
            automationLog_ += msg + "\n";
            automationFailures_.push_back(msg);
        };
        auto push = [&](AutomationOp op) { automation_.push_back(std::move(op)); };
        auto op = [&](AutomationOp::Kind kind) {
            AutomationOp step;
            step.kind = kind;
            return step;
        };

        if (command == "wait") {
            AutomationOp step = op(AutomationOp::Kind::Wait);
            const float ms = tokens.size() > 1 ? static_cast<float>(std::atof(tokens[1].c_str())) : 16.0f;
            step.frames = std::max(0, static_cast<int>(ms / 8.0f));
            push(std::move(step));
        } else if (command == "frames") {
            AutomationOp step = op(AutomationOp::Kind::Wait);
            step.frames = tokens.size() > 1 ? std::max(0, std::atoi(tokens[1].c_str())) : 1;
            push(std::move(step));
        } else if (command == "move") {
            if (tokens.size() < 3) { fail("needs x y"); continue; }
            AutomationOp step = op(AutomationOp::Kind::Move);
            step.x = static_cast<float>(std::atof(tokens[1].c_str()));
            step.y = static_cast<float>(std::atof(tokens[2].c_str()));
            push(std::move(step));
        } else if (command == "down" || command == "up") {
            AutomationOp step = op(command == "down" ? AutomationOp::Kind::Down : AutomationOp::Kind::Up);
            step.button = tokens.size() > 1 ? std::atoi(tokens[1].c_str()) : 0;
            push(std::move(step));
        } else if (command == "click" || command == "dblclick") {
            if (tokens.size() < 3) { fail("needs x y"); continue; }
            AutomationOp move = op(AutomationOp::Kind::Move);
            move.x = static_cast<float>(std::atof(tokens[1].c_str()));
            move.y = static_cast<float>(std::atof(tokens[2].c_str()));
            push(std::move(move));
            const int clickCount = command == "dblclick" ? 2 : 1;
            for (int c = 0; c < clickCount; ++c) {
                AutomationOp press = op(AutomationOp::Kind::Down);
                push(std::move(press));
                AutomationOp hold = op(AutomationOp::Kind::Wait);
                hold.frames = 2;
                push(std::move(hold));
                AutomationOp release = op(AutomationOp::Kind::Up);
                push(std::move(release));
                AutomationOp settle = op(AutomationOp::Kind::Wait);
                settle.frames = 2;
                push(std::move(settle));
            }
        } else if (command == "clickid") {
            if (tokens.size() < 2) { fail("needs id"); continue; }
            AutomationOp step = op(AutomationOp::Kind::ClickId);
            step.text = tokens[1];
            step.button = tokens.size() > 2 ? std::atoi(tokens[2].c_str()) : 0;
            push(std::move(step));
        } else if (command == "clickidfrac") {
            if (tokens.size() < 4) { fail("needs id fx fy"); continue; }
            AutomationOp step = op(AutomationOp::Kind::ClickIdFrac);
            step.text = tokens[1];
            step.x = static_cast<float>(std::atof(tokens[2].c_str()));
            step.y = static_cast<float>(std::atof(tokens[3].c_str()));
            push(std::move(step));
        } else if (command == "dragid") {
            if (tokens.size() < 4) { fail("needs id dx dy"); continue; }
            AutomationOp step = op(AutomationOp::Kind::DragId);
            step.text = tokens[1];
            step.x = static_cast<float>(std::atof(tokens[2].c_str()));
            step.y = static_cast<float>(std::atof(tokens[3].c_str()));
            push(std::move(step));
        } else if (command == "selectatom") {
            if (tokens.size() < 2) { fail("needs atom index"); continue; }
            AutomationOp step = op(AutomationOp::Kind::SelectAtom);
            step.key = std::atoi(tokens[1].c_str());
            push(std::move(step));
        } else if (command == "clickatom") {
            if (tokens.size() < 2) { fail("needs atom index"); continue; }
            AutomationOp step = op(AutomationOp::Kind::ClickAtom);
            step.key = std::atoi(tokens[1].c_str());
            push(std::move(step));
        } else if (command == "clickviewport") {
            if (tokens.size() < 3) { fail("needs fx fy"); continue; }
            AutomationOp step = op(AutomationOp::Kind::ClickViewport);
            step.x = static_cast<float>(std::atof(tokens[1].c_str()));
            step.y = static_cast<float>(std::atof(tokens[2].c_str()));
            push(std::move(step));
        } else if (command == "drag") {
            if (tokens.size() < 5) { fail("needs x1 y1 x2 y2"); continue; }
            const float x1 = static_cast<float>(std::atof(tokens[1].c_str()));
            const float y1 = static_cast<float>(std::atof(tokens[2].c_str()));
            const float x2 = static_cast<float>(std::atof(tokens[3].c_str()));
            const float y2 = static_cast<float>(std::atof(tokens[4].c_str()));
            const int steps = tokens.size() > 5 ? std::max(1, std::atoi(tokens[5].c_str())) : 10;
            AutomationOp move = op(AutomationOp::Kind::Move);
            move.x = x1;
            move.y = y1;
            push(std::move(move));
            push(op(AutomationOp::Kind::Down));
            for (int i = 1; i <= steps; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(steps);
                AutomationOp step = op(AutomationOp::Kind::Move);
                step.x = x1 + (x2 - x1) * t;
                step.y = y1 + (y2 - y1) * t;
                push(std::move(step));
                AutomationOp gap = op(AutomationOp::Kind::Wait);
                gap.frames = 1;
                push(std::move(gap));
            }
            push(op(AutomationOp::Kind::Up));
            AutomationOp settle = op(AutomationOp::Kind::Wait);
            settle.frames = 3;
            push(std::move(settle));
        } else if (command == "wheel") {
            if (tokens.size() < 4) { fail("needs x y delta"); continue; }
            AutomationOp move = op(AutomationOp::Kind::Move);
            move.x = static_cast<float>(std::atof(tokens[1].c_str()));
            move.y = static_cast<float>(std::atof(tokens[2].c_str()));
            push(std::move(move));
            AutomationOp step = op(AutomationOp::Kind::Wheel);
            step.x = static_cast<float>(std::atof(tokens[3].c_str()));
            push(std::move(step));
        } else if (command == "key") {
            if (tokens.size() < 2) { fail("needs key"); continue; }
            const int vk = VkFromName(tokens[1]);
            if (vk == 0) { fail("unknown key"); continue; }
            AutomationOp step = op(AutomationOp::Kind::Key);
            step.key = vk;
            push(std::move(step));
        } else if (command == "type") {
            const size_t at = raw.find("type");
            const std::string rest = at == std::string::npos ? std::string() : TrimLine(raw.substr(at + 4));
            AutomationOp step = op(AutomationOp::Kind::Char);
            step.text = rest;
            push(std::move(step));
        } else if (command == "ctrl" || command == "shift" || command == "alt") {
            bool value = false;
            if (tokens.size() < 2 || !ParseOnOff(tokens[1], value)) { fail("needs on|off"); continue; }
            AutomationOp step = op(command == "ctrl"    ? AutomationOp::Kind::Ctrl
                                   : command == "shift" ? AutomationOp::Kind::Shift
                                                        : AutomationOp::Kind::Alt);
            step.frames = value ? 1 : 0;
            push(std::move(step));
        } else if (command == "resize") {
            if (tokens.size() < 3) { fail("needs w h"); continue; }
            AutomationOp step = op(AutomationOp::Kind::Resize);
            step.x = static_cast<float>(std::atof(tokens[1].c_str()));
            step.y = static_cast<float>(std::atof(tokens[2].c_str()));
            push(std::move(step));
        } else if (command == "shot" || command == "state" || command == "dumpui") {
            if (tokens.size() < 2) { fail("needs file name"); continue; }
            AutomationOp step = op(command == "shot"    ? AutomationOp::Kind::Shot
                                   : command == "state" ? AutomationOp::Kind::State
                                                        : AutomationOp::Kind::DumpUi);
            step.text = tokens[1];
            push(std::move(step));
        } else if (command == "tab") {
            if (tokens.size() < 2) { fail("needs tab"); continue; }
            AutomationOp step = op(AutomationOp::Kind::Tab);
            step.key = tokens[1] == "structure"   ? 0
                       : tokens[1] == "appearance" ? 1
                       : tokens[1] == "atoms"      ? 1
                       : tokens[1] == "bonds"      ? 2
                       : tokens[1] == "cell"       ? 3
                       : tokens[1] == "polyhedra"  ? 4
                       : tokens[1] == "analysis"   ? 5
                       : tokens[1] == "measure"    ? 5
                       : tokens[1] == "render"     ? 6
                       : tokens[1] == "performance" ? 7
                       : tokens[1] == "settings"   ? 8
                                                  : -1;
            if (step.key < 0) { fail("unknown tab"); continue; }
            push(std::move(step));
        } else if (command == "language") {
            AutomationOp step = op(AutomationOp::Kind::Language);
            step.key = tokens.size() > 1 && tokens[1] == "en" ? 1 : 0;
            push(std::move(step));
        } else if (command == "measuremode") {
            AutomationOp step = op(AutomationOp::Kind::MeasureMode);
            bool value = false;
            if (tokens.size() < 2 || !ParseOnOff(tokens[1], value)) { fail("needs on|off"); continue; }
            step.frames = value ? 1 : 0;
            push(std::move(step));
        } else if (command == "measurekind") {
            AutomationOp step = op(AutomationOp::Kind::MeasureKind);
            step.key = tokens.size() > 1 && tokens[1] == "angle" ? 1 : 0;
            push(std::move(step));
        } else if (command == "library") {
            AutomationOp step = op(AutomationOp::Kind::Library);
            bool value = true;
            if (tokens.size() > 1) ParseOnOff(tokens[1], value);
            step.frames = value ? 1 : 0;
            push(std::move(step));
        } else if (command == "scene") {
            if (tokens.size() < 2) { fail("needs path"); continue; }
            AutomationOp step = op(AutomationOp::Kind::Scene);
            step.text = tokens[1];
            push(std::move(step));
        } else if (command == "supercell") {
            if (tokens.size() < 4) { fail("needs x y z"); continue; }
            AutomationOp step = op(AutomationOp::Kind::Supercell);
            step.x = static_cast<float>(std::atoi(tokens[1].c_str()));
            step.y = static_cast<float>(std::atoi(tokens[2].c_str()));
            step.z = static_cast<float>(std::atoi(tokens[3].c_str()));
            push(std::move(step));
        } else if (command == "editatom" || command == "addatom") {
            if (tokens.size() < 6) { fail("needs element x y z occupancy"); continue; }
            AutomationOp step = op(command == "editatom" ? AutomationOp::Kind::EditAtom
                                                         : AutomationOp::Kind::AddAtom);
            step.text = tokens[1];
            step.x = static_cast<float>(std::atof(tokens[2].c_str()));
            step.y = static_cast<float>(std::atof(tokens[3].c_str()));
            step.z = static_cast<float>(std::atof(tokens[4].c_str()));
            step.w = static_cast<float>(std::atof(tokens[5].c_str()));
            push(std::move(step));
        } else if (command == "deleteatom") {
            push(op(AutomationOp::Kind::DeleteAtom));
        } else if (command == "editcell") {
            if (tokens.size() < 7) { fail("needs a b c alpha beta gamma"); continue; }
            AutomationOp step = op(AutomationOp::Kind::EditCell);
            step.x = static_cast<float>(std::atof(tokens[1].c_str()));
            step.y = static_cast<float>(std::atof(tokens[2].c_str()));
            step.z = static_cast<float>(std::atof(tokens[3].c_str()));
            step.text = tokens[4] + "," + tokens[5] + "," + tokens[6];
            push(std::move(step));
        } else if (command == "undo") {
            push(op(AutomationOp::Kind::Undo));
        } else if (command == "redo") {
            push(op(AutomationOp::Kind::Redo));
        } else if (command == "topology") {
            push(op(AutomationOp::Kind::Topology));
        } else if (command == "topologyring") {
            bool value = false;
            if (tokens.size() < 2 || !ParseOnOff(tokens[1], value)) { fail("topologyring needs on|off"); continue; }
            AutomationOp step = op(AutomationOp::Kind::TopologyRing);
            step.frames = value ? 1 : 0;
            push(std::move(step));
        } else if (command == "spin") {
            bool value = false;
            if (tokens.size() < 2 || !ParseOnOff(tokens[1], value)) { fail("spin needs on|off"); continue; }
            AutomationOp step = op(AutomationOp::Kind::Spin);
            step.frames = value ? 1 : 0;
            push(std::move(step));
        } else if (command == "fov") {
            if (tokens.size() < 2) { fail("fov needs degrees"); continue; }
            AutomationOp step = op(AutomationOp::Kind::Fov);
            step.x = static_cast<float>(std::atof(tokens[1].c_str()));
            push(std::move(step));
        } else if (command == "savecif" || command == "savexyz") {
            if (tokens.size() < 2) { fail("save needs a path"); continue; }
            AutomationOp step = op(command == "savecif" ? AutomationOp::Kind::SaveCif
                                                        : AutomationOp::Kind::SaveXyz);
            step.text = tokens[1];
            push(std::move(step));
        } else if (command == "renderscale") {
            if (tokens.size() < 2) { fail("renderscale needs a value"); continue; }
            AutomationOp step = op(AutomationOp::Kind::RenderScale);
            step.x = static_cast<float>(std::atof(tokens[1].c_str()));
            push(std::move(step));
        } else if (command == "dynamic") {
            bool value = false;
            if (tokens.size() < 2 || !ParseOnOff(tokens[1], value)) { fail("dynamic needs on|off"); continue; }
            AutomationOp step = op(AutomationOp::Kind::Dynamic);
            step.frames = value ? 1 : 0;
            push(std::move(step));
        } else if (command == "boundary" || command == "polyhedra") {
            bool value = false;
            if (tokens.size() < 2 || !ParseOnOff(tokens[1], value)) { fail("needs on|off"); continue; }
            AutomationOp step = op(command == "boundary" ? AutomationOp::Kind::Boundary
                                                         : AutomationOp::Kind::Polyhedra);
            step.frames = value ? 1 : 0;
            push(std::move(step));
        } else if (command == "expect") {
            if (tokens.size() < 3) { fail("needs key value"); continue; }
            AutomationOp step = op(AutomationOp::Kind::Expect);
            step.text = tokens[1];
            step.x = static_cast<float>(std::atof(tokens[2].c_str()));
            push(std::move(step));
        } else if (command == "expectatleast") {
            if (tokens.size() < 3) { fail("needs key value"); continue; }
            AutomationOp step = op(AutomationOp::Kind::ExpectAtLeast);
            step.text = tokens[1];
            step.x = static_cast<float>(std::atof(tokens[2].c_str()));
            push(std::move(step));
        } else if (command == "quit") {
            push(op(AutomationOp::Kind::Quit));
        } else {
            fail("unknown command");
        }
    }
    // Give the window and the first asynchronous scene a moment to settle.
    AutomationOp settle;
    settle.kind = AutomationOp::Kind::Wait;
    settle.frames = 45;
    automation_.push_front(std::move(settle));
    automationActive_ = true;
    automationLog_ += "script loaded, " + std::to_string(automation_.size()) + " ops\n";
}

// ----------------------------------------------------------------------------- execution
void App::QueueAutomationClick(float x, float y, int button) {
    std::vector<AutomationOp> ops;
    AutomationOp move;
    move.kind = AutomationOp::Kind::Move;
    move.x = x;
    move.y = y;
    ops.push_back(move);
    AutomationOp moveSettle;
    moveSettle.kind = AutomationOp::Kind::Wait;
    moveSettle.frames = 1;
    ops.push_back(moveSettle);
    AutomationOp down;
    down.kind = AutomationOp::Kind::Down;
    down.button = button;
    ops.push_back(down);
    AutomationOp hold;
    hold.kind = AutomationOp::Kind::Wait;
    hold.frames = 4;
    ops.push_back(hold);
    AutomationOp up;
    up.kind = AutomationOp::Kind::Up;
    up.button = button;
    ops.push_back(up);
    AutomationOp settle;
    settle.kind = AutomationOp::Kind::Wait;
    settle.frames = 4;
    ops.push_back(settle);
    for (auto it = ops.rbegin(); it != ops.rend(); ++it) automation_.push_front(std::move(*it));
}

void App::QueueAutomationDrag(float x0, float y0, float x1, float y1, int steps) {
    std::vector<AutomationOp> ops;
    AutomationOp move;
    move.kind = AutomationOp::Kind::Move;
    move.x = x0;
    move.y = y0;
    ops.push_back(move);
    AutomationOp moveSettle;
    moveSettle.kind = AutomationOp::Kind::Wait;
    moveSettle.frames = 1;
    ops.push_back(moveSettle);
    AutomationOp down;
    down.kind = AutomationOp::Kind::Down;
    ops.push_back(down);
    AutomationOp settle;
    settle.kind = AutomationOp::Kind::Wait;
    settle.frames = 1;
    ops.push_back(settle);
    for (int i = 1; i <= steps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        AutomationOp step;
        step.kind = AutomationOp::Kind::Move;
        step.x = x0 + (x1 - x0) * t;
        step.y = y0 + (y1 - y0) * t;
        ops.push_back(step);
        AutomationOp gap;
        gap.kind = AutomationOp::Kind::Wait;
        gap.frames = 1;
        ops.push_back(gap);
    }
    AutomationOp up;
    up.kind = AutomationOp::Kind::Up;
    ops.push_back(up);
    AutomationOp after;
    after.kind = AutomationOp::Kind::Wait;
    after.frames = 2;
    ops.push_back(after);
    for (auto it = ops.rbegin(); it != ops.rend(); ++it) automation_.push_front(std::move(*it));
}

void App::RunAutomation() {
    int guard = 0;
    while (guard++ < 128) {
        if (automationWait_ > 0) {
            --automationWait_;
            return;
        }
        if (automation_.empty()) {
            FinishAutomation();
            return;
        }
        AutomationOp step = std::move(automation_.front());
        automation_.pop_front();
        switch (step.kind) {
            case AutomationOp::Kind::Wait:
                if (step.frames > 0) automationWait_ = step.frames;
                break;
            case AutomationOp::Kind::Move:
                OnWindowMouseMove(step.x, step.y);
                break;
            case AutomationOp::Kind::Down:
                OnWindowMouseButton(step.button, true, mousePos_.x, mousePos_.y);
                break;
            case AutomationOp::Kind::Up:
                OnWindowMouseButton(step.button, false, mousePos_.x, mousePos_.y);
                break;
            case AutomationOp::Kind::Wheel:
                OnWindowMouseWheel(mousePos_.x, mousePos_.y, step.x, false);
                break;
            case AutomationOp::Kind::Key:
                OnWindowKey(step.key, true, false);
                if (step.key == VK_RETURN) OnWindowChar(13);
                else if (step.key == VK_BACK) OnWindowChar(8);
                break;
            case AutomationOp::Kind::Char: {
                size_t cursor = 0;
                while (cursor < step.text.size()) {
                    const char32_t cp = DecodeUtf8(step.text, cursor);
                    if (cp <= 0xFFFF) {
                        OnWindowChar(static_cast<wchar_t>(cp));
                    } else {
                        const char32_t v = cp - 0x10000;
                        OnWindowChar(static_cast<wchar_t>(0xD800 + (v >> 10)));
                        OnWindowChar(static_cast<wchar_t>(0xDC00 + (v & 0x3FF)));
                    }
                }
                break;
            }
            case AutomationOp::Kind::Resize: {
                RECT rect{};
                GetWindowRect(window_.hwnd(), &rect);
                SetWindowPos(window_.hwnd(), nullptr, rect.left, rect.top,
                             static_cast<int>(step.x), static_cast<int>(step.y),
                             SWP_NOZORDER | SWP_NOACTIVATE);
                automationWait_ = 4;
                break;
            }
            case AutomationOp::Kind::Shot: {
                windowCapturePending_ = true;
                windowCapturePath_ =
                    (std::filesystem::path(automationOutDir_) / Utf8ToWide(step.text)).wstring();
                windowCaptureDue_ = timeSeconds_;
                windowCaptureQuit_ = false;
                automationWait_ = 3;
                break;
            }
            case AutomationOp::Kind::State:
                DumpAutomationState(step.text);
                automationWait_ = 1;
                break;
            case AutomationOp::Kind::DumpUi:
                DumpAutomationRects(step.text);
                break;
            case AutomationOp::Kind::ClickId: {
                Rect rect;
                if (!ui_.RectFor(step.text, rect)) {
                    automationLog_ += "clickid missing: " + step.text + "\n";
                    automationFailures_.push_back("clickid missing: " + step.text);
                } else {
                    QueueAutomationClick(rect.Center().x, rect.Center().y, step.button);
                }
                break;
            }
            case AutomationOp::Kind::ClickIdFrac: {
                Rect rect;
                if (!ui_.RectFor(step.text, rect)) {
                    automationLog_ += "clickidfrac missing: " + step.text + "\n";
                    automationFailures_.push_back("clickidfrac missing: " + step.text);
                } else {
                    QueueAutomationClick(rect.x + rect.w * step.x, rect.y + rect.h * step.y, 0);
                }
                break;
            }
            case AutomationOp::Kind::DragId: {
                Rect rect;
                if (!ui_.RectFor(step.text, rect)) {
                    automationLog_ += "dragid missing: " + step.text + "\n";
                    automationFailures_.push_back("dragid missing: " + step.text);
                } else {
                    QueueAutomationDrag(rect.Center().x, rect.Center().y, rect.Center().x + step.x,
                                        rect.Center().y + step.y, 8);
                }
                break;
            }
            case AutomationOp::Kind::SelectAtom: {
                const auto& atoms = renderer_.Scene().atoms;
                if (step.key >= 0 && step.key < static_cast<int>(atoms.size())) {
                    selectedAtoms_.assign(1, step.key);
                }
                automationWait_ = 1;
                break;
            }
            case AutomationOp::Kind::ClickAtom: {
                const auto& atoms = renderer_.Scene().atoms;
                if (step.key < 0 || step.key >= static_cast<int>(atoms.size())) {
                    automationLog_ += "clickatom out of range\n";
                    break;
                }
                Vec2 screen;
                if (!camera_.ProjectToScreen(atoms[static_cast<size_t>(step.key)].pos, screen, nullptr)) {
                    automationLog_ += "clickatom behind camera\n";
                    break;
                }
                const Rect viewport = ViewportRect();
                QueueAutomationClick(screen.x + viewport.x, screen.y + viewport.y, 0);
                break;
            }
            case AutomationOp::Kind::ClickViewport: {
                const Rect viewport = ViewportRect();
                QueueAutomationClick(viewport.x + viewport.w * step.x, viewport.y + viewport.h * step.y, 0);
                break;
            }
            case AutomationOp::Kind::Ctrl:
                automationCtrl_ = step.frames != 0;
                break;
            case AutomationOp::Kind::Shift:
                automationShift_ = step.frames != 0;
                break;
            case AutomationOp::Kind::Alt:
                automationAlt_ = step.frames != 0;
                break;
            case AutomationOp::Kind::Tab:
                panelTab_ = static_cast<PanelTab>(step.key);
                panelOpen_ = true;
                panelScroll_ = 0.0f;
                break;
            case AutomationOp::Kind::Language:
                language_ = step.key == 1 ? Language::English : Language::Chinese;
                break;
            case AutomationOp::Kind::MeasureMode:
                measureMode_ = step.frames != 0;
                break;
            case AutomationOp::Kind::MeasureKind:
                measureKind_ = step.key;
                break;
            case AutomationOp::Kind::Library:
                if (step.frames != 0) OpenLibraryModal();
                else showLibrary_ = false;
                break;
            case AutomationOp::Kind::Scene: {
                OpenStructure(Utf8ToWide(step.text));
                automationWait_ = 2;
                break;
            }
            case AutomationOp::Kind::Supercell:
                supercellX_ = std::max(1, static_cast<int>(step.x));
                supercellY_ = std::max(1, static_cast<int>(step.y));
                supercellZ_ = std::max(1, static_cast<int>(step.z));
                if (structure_) RequestSceneRebuild(true);
                automationWait_ = 2;
                break;
            case AutomationOp::Kind::Boundary:
                includeBoundary_ = step.frames != 0;
                if (structure_) RequestSceneRebuild(true);
                automationWait_ = 2;
                break;
            case AutomationOp::Kind::SaveCif:
            case AutomationOp::Kind::SaveXyz: {
                std::string saveError;
                const bool ok = structure_ &&
                                SaveStructureForExport(step.kind == AutomationOp::Kind::SaveCif,
                                                       Utf8ToWide(step.text), &saveError);
                if (!ok) automationFailures_.push_back("save failed: " + saveError);
                automationWait_ = 2;
                break;
            }
            case AutomationOp::Kind::EditAtom:
            case AutomationOp::Kind::AddAtom: {
                const int z = AtomicNumberFromText(step.text);
                std::string error;
                if (!ApplyAtomEditValues(z, step.x, step.y, step.z, step.w,
                                         step.kind == AutomationOp::Kind::AddAtom, &error, nullptr)) {
                    automationFailures_.push_back("edit atom: " + error);
                }
                automationWait_ = 2;
                break;
            }
            case AutomationOp::Kind::DeleteAtom:
                DeleteSelectedAtom();
                automationWait_ = 2;
                break;
            case AutomationOp::Kind::EditCell: {
                double alpha = 90.0;
                double beta = 90.0;
                double gamma = 90.0;
                std::sscanf(step.text.c_str(), "%lf,%lf,%lf", &alpha, &beta, &gamma);
                std::string error;
                if (!ApplyCellEditValues(step.x, step.y, step.z, alpha, beta, gamma, &error)) {
                    automationFailures_.push_back("edit cell: " + error);
                }
                automationWait_ = 2;
                break;
            }
            case AutomationOp::Kind::Undo:
                Undo();
                automationWait_ = 2;
                break;
            case AutomationOp::Kind::Redo:
                Redo();
                automationWait_ = 2;
                break;
            case AutomationOp::Kind::Topology:
                AnalyzeTopologyNow();
                automationWait_ = 2;
                break;
            case AutomationOp::Kind::TopologyRing:
                topologyRingHighlight_ = step.frames != 0;
                UpdateTopologyTrace();
                automationWait_ = 2;
                break;
            case AutomationOp::Kind::Spin:
                autoSpin_ = step.frames != 0;
                automationWait_ = 2;
                break;
            case AutomationOp::Kind::Fov:
                camera_.SetFieldOfView(std::clamp(step.x, 12.0f, 80.0f));
                automationWait_ = 2;
                break;
            case AutomationOp::Kind::RenderScale:
                userRenderScale_ = std::clamp(step.x, 0.5f, 1.5f);
                dynamicResolution_ = false;
                settings_.renderScale = userRenderScale_;
                automationWait_ = 2;
                break;
            case AutomationOp::Kind::Dynamic:
                dynamicResolution_ = step.frames != 0;
                if (!dynamicResolution_) settings_.renderScale = userRenderScale_;
                automationWait_ = 2;
                break;
            case AutomationOp::Kind::Polyhedra:
                buildPolyhedra_ = step.frames != 0;
                if (structure_) RequestSceneRebuild(true);
                automationWait_ = 2;
                break;
            case AutomationOp::Kind::Expect: {
                double actual = 0.0;
                const std::string& key = step.text;
                if (!QueryAutomationMetric(key, actual)) {
                    automationFailures_.push_back("unknown expect key: " + key);
                } else if (std::fabs(actual - static_cast<double>(step.x)) > 1e-3) {
                    char buffer[160];
                    std::snprintf(buffer, sizeof(buffer), "expect %s=%g got %g", key.c_str(),
                                  static_cast<double>(step.x), actual);
                    automationFailures_.push_back(buffer);
                }
                break;
            }
            case AutomationOp::Kind::ExpectAtLeast: {
                double actual = 0.0;
                const std::string& key = step.text;
                if (!QueryAutomationMetric(key, actual)) {
                    automationFailures_.push_back("unknown expect key: " + key);
                } else if (actual + 1e-3 < static_cast<double>(step.x)) {
                    char buffer[160];
                    std::snprintf(buffer, sizeof(buffer), "expectatleast %s=%g got %g", key.c_str(),
                                  static_cast<double>(step.x), actual);
                    automationFailures_.push_back(buffer);
                }
                break;
            }
            case AutomationOp::Kind::Quit:
                FinishAutomation();
                return;
        }
        if (automationWait_ > 0) return;
    }
}

bool App::QueryAutomationMetric(const std::string& key, double& actual) {
    if (key == "panel") actual = static_cast<double>(panelTab_);
    else if (key == "panelOpen") actual = panelOpen_ ? 1.0 : 0.0;
    else if (key == "language") actual = static_cast<double>(language_);
    else if (key == "library.open") actual = showLibrary_ ? 1.0 : 0.0;
    else if (key == "library.matches") actual = static_cast<double>(libraryMatches_.size());
    else if (key == "measure.mode") actual = measureMode_ ? 1.0 : 0.0;
    else if (key == "measure.kind") actual = static_cast<double>(measureKind_);
    else if (key == "measure.anchors") actual = static_cast<double>(measureAnchors_.size());
    else if (key == "measure.count") actual = static_cast<double>(measurements_.size());
    else if (key == "selected") actual = static_cast<double>(selectedAtoms_.size());
    else if (key == "scene.atoms") actual = static_cast<double>(renderer_.Scene().atoms.size());
    else if (key == "scene.bonds") actual = static_cast<double>(renderer_.Scene().bonds.size());
    else if (key == "scene.polyhedra") actual = static_cast<double>(renderer_.Scene().polyhedra.size());
    else if (key == "camera.ortho") actual = camera_.Orthographic() ? 1.0 : 0.0;
    else if (key == "perf" || key == "floating") actual = showPerformanceOverlay_ ? 1.0 : 0.0;
    else if (key == "showBonds") actual = settings_.showBonds ? 1.0 : 0.0;
    else if (key == "showLabels") actual = settings_.showLabels ? 1.0 : 0.0;
    else if (key == "elementEditor") actual = elementEditorOpen_ ? 1.0 : 0.0;
    else if (key == "supercell.x") actual = static_cast<double>(supercellX_);
    else if (key == "supercell.y") actual = static_cast<double>(supercellY_);
    else if (key == "supercell.z") actual = static_cast<double>(supercellZ_);
    else if (key == "boundary") actual = includeBoundary_ ? 1.0 : 0.0;
    else if (key == "completeCell") actual = completeCell_ ? 1.0 : 0.0;
    else if (key == "polyhedra") actual = buildPolyhedra_ ? 1.0 : 0.0;
    else if (key == "showCell") actual = settings_.showCell ? 1.0 : 0.0;
    else if (key == "showAxes") actual = settings_.showAxes ? 1.0 : 0.0;
    else if (key == "showMeasure") actual = settings_.showMeasurements ? 1.0 : 0.0;
    else if (key == "legend") actual = showLegend_ ? 1.0 : 0.0;
    else if (key == "gem") actual = settings_.gemShading ? 1.0 : 0.0;
    else if (key == "quality") actual = static_cast<double>(settings_.quality);
    else if (key == "panelWidth") actual = static_cast<double>(panelWidth_);
    else if (key == "renderScale") actual = static_cast<double>(settings_.renderScale);
    else if (key == "spin") actual = autoSpin_ ? 1.0 : 0.0;
    else if (key == "netCount") actual = topology_ ? static_cast<double>(topology_->fullNets) : 0.0;
    else if (key == "ringSize") {
        actual = (topology_ && topologySite_ >= 0)
                     ? static_cast<double>(EnsureLocalTopology(topologySite_).ring)
                     : 0.0;
    } else if (key == "ringHighlight") actual = topologyRingHighlight_ ? 1.0 : 0.0;
    else if (key == "topologyOnlyNet") actual = static_cast<double>(topologyOnlyNet_);
    else if (key == "atomTable") actual = structure_ ? static_cast<double>(structure_->atoms.size()) : 0.0;
    else if (key == "firstZ")
        actual = (structure_ && !structure_->atoms.empty()) ? static_cast<double>(structure_->atoms.front().z) : 0.0;
    else if (key == "cellA") actual = structure_ ? structure_->cell.a : 0.0;
    else if (key == "undoDepth") actual = static_cast<double>(undoStack_.size());
    else if (key == "redoDepth") actual = static_cast<double>(redoStack_.size());
    else if (key == "modified") actual = modified_ ? 1.0 : 0.0;
    else if (key == "atomsEdited") actual = atomsEdited_ ? 1.0 : 0.0;
    else if (key == "editAtomOpen") actual = editAtomOpen_ ? 1.0 : 0.0;
    else if (key == "editCellOpen") actual = editCellOpen_ ? 1.0 : 0.0;
    else if (key == "fov") actual = static_cast<double>(camera_.FieldOfView() * 57.2957795f);
    else if (key == "dynamic") actual = dynamicResolution_ ? 1.0 : 0.0;
    else if (key == "bondColor") actual = static_cast<double>(settings_.bondColorMode);
    else if (key == "style") actual = static_cast<double>(settings_.style);
    else if (key == "hovered") actual = static_cast<double>(hoveredAtom_);
    else return false;
    return true;
}

void App::FinishAutomation() {
    automationActive_ = false;
    std::error_code ec;
    std::filesystem::create_directories(automationOutDir_, ec);
    {
        std::ofstream log(std::filesystem::path(automationOutDir_) / L"automation-log.txt", std::ios::binary);
        log << automationLog_;
        for (const std::string& failure : automationFailures_) log << "FAIL " << failure << "\n";
        log << "failures=" << automationFailures_.size() << "\n";
    }
    quit_ = true;
}

// ----------------------------------------------------------------------------- dumps
void App::DumpAutomationState(const std::string& name) {
    std::error_code ec;
    std::filesystem::create_directories(automationOutDir_, ec);
    std::ofstream out(std::filesystem::path(automationOutDir_) / Utf8ToWide(name), std::ios::binary);
    if (!out) return;
    const Rect viewport = ViewportRect();
    std::string json = "{\n";
    json += "  \"frame\": " + std::to_string(frameCounter_) + ",\n";
    json += "  \"time\": " + Num(timeSeconds_) + ",\n";
    json += "  \"width\": " + std::to_string(width_) + ",\n";
    json += "  \"height\": " + std::to_string(height_) + ",\n";
    json += "  \"dpi\": " + Num(dpiScale_) + ",\n";
    json += "  \"panel\": " + std::to_string(static_cast<int>(panelTab_)) + ",\n";
    json += "  \"panelOpen\": " + std::string(panelOpen_ ? "true" : "false") + ",\n";
    json += "  \"panelWidth\": " + Num(panelWidth_) + ",\n";
    json += "  \"renderScale\": " + Num(settings_.renderScale) + ",\n";
    json += "  \"spin\": " + std::string(autoSpin_ ? "true" : "false") + ",\n";
    const int topologyRing =
        (topology_ && topologySite_ >= 0) ? EnsureLocalTopology(topologySite_).ring : 0;
    json += "  \"netCount\": " + std::to_string(topology_ ? topology_->fullNets : 0) + ",\n";
    json += "  \"topologyFamilies\": " + std::to_string(topology_ ? topology_->families.size() : 0) + ",\n";
    json += "  \"ringSize\": " + std::to_string(topologyRing) + ",\n";
    json += "  \"ringHighlight\": " + std::string(topologyRingHighlight_ ? "true" : "false") + ",\n";
    json += "  \"atomTable\": " + std::to_string(structure_ ? structure_->atoms.size() : 0) + ",\n";
    json += "  \"firstZ\": " + std::to_string(structure_ && !structure_->atoms.empty() ? structure_->atoms.front().z : 0) + ",\n";
    json += "  \"cellA\": " + Num(structure_ ? structure_->cell.a : 0.0) + ",\n";
    json += "  \"cellB\": " + Num(structure_ ? structure_->cell.b : 0.0) + ",\n";
    json += "  \"cellC\": " + Num(structure_ ? structure_->cell.c : 0.0) + ",\n";
    json += "  \"undoDepth\": " + std::to_string(undoStack_.size()) + ",\n";
    json += "  \"redoDepth\": " + std::to_string(redoStack_.size()) + ",\n";
    json += "  \"modified\": " + std::string(modified_ ? "true" : "false") + ",\n";
    json += "  \"atomsEdited\": " + std::string(atomsEdited_ ? "true" : "false") + ",\n";
    json += "  \"editAtomOpen\": " + std::string(editAtomOpen_ ? "true" : "false") + ",\n";
    json += "  \"editCellOpen\": " + std::string(editCellOpen_ ? "true" : "false") + ",\n";
    json += "  \"uiBlocked\": " + std::string(ui_.InputBlocked() ? "true" : "false") + ",\n";
    auto jsonString = [](const std::string& value) {
        std::string out = "\"";
        AppendJsonEscaped(out, value);
        out += "\"";
        return out;
    };
    json += "  \"editElement\": " + jsonString(editElement_) + ",\n";
    json += "  \"editX\": " + jsonString(editX_) + ",\n";
    json += "  \"editError\": " + jsonString(editError_) + ",\n";
    json += "  \"topologyOnlyNet\": " + std::to_string(topologyOnlyNet_) + ",\n";
    json += "  \"fov\": " + Num(camera_.FieldOfView() * 57.2957795f) + ",\n";
    json += "  \"yaw\": " + Num(camera_.Yaw()) + ",\n";
    json += "  \"userRenderScale\": " + Num(userRenderScale_) + ",\n";
    json += "  \"dynamicResolution\": " + std::string(dynamicResolution_ ? "true" : "false") + ",\n";
    json += "  \"renderWidth\": " + std::to_string(renderer_.Stats().width) + ",\n";
    json += "  \"renderHeight\": " + std::to_string(renderer_.Stats().height) + ",\n";
    json += "  \"panelScroll\": " + Num(panelScroll_) + ",\n";
    json += "  \"language\": " + std::to_string(static_cast<int>(language_)) + ",\n";
    json += "  \"perf\": " + std::string(showPerformanceOverlay_ ? "true" : "false") + ",\n";
    json += "  \"library\": {\"open\": " + std::string(showLibrary_ ? "true" : "false") +
            ", \"matches\": " + std::to_string(libraryMatches_.size()) +
            ", \"selected\": " + std::to_string(librarySelected_) + ", \"search\": \"";
    AppendJsonEscaped(json, librarySearch_);
    json += "\"},\n";
    json += "  \"measure\": {\"mode\": " + std::string(measureMode_ ? "true" : "false") +
            ", \"kind\": " + std::to_string(measureKind_) +
            ", \"anchors\": " + std::to_string(measureAnchors_.size()) +
            ", \"count\": " + std::to_string(measurements_.size()) + "},\n";
    json += "  \"selected\": [";
    for (size_t i = 0; i < selectedAtoms_.size(); ++i) {
        if (i) json += ", ";
        json += std::to_string(selectedAtoms_[i]);
    }
    json += "],\n";
    json += "  \"hovered\": " + std::to_string(hoveredAtom_) + ",\n";
    json += "  \"mouse\": [" + Num(mousePos_.x) + ", " + Num(mousePos_.y) + "],\n";
    json += "  \"mouseDown\": [" + std::string(mouseDownState_[0] ? "true" : "false") + ", " +
            (mouseDownState_[1] ? "true" : "false") + ", " + (mouseDownState_[2] ? "true" : "false") + "],\n";
    json += "  \"boundsRadius\": " + Num(sceneBounds_.Radius()) + ",\n";
    json += "  \"camera\": {\"distance\": " + Num(camera_.Distance()) + ", \"yaw\": " + Num(camera_.Yaw()) +
            ", \"pitch\": " + Num(camera_.Pitch()) + ", \"ortho\": " +
            (camera_.Orthographic() ? "true" : "false") + "},\n";
    const auto& stats = renderer_.Scene().stats;
    json += "  \"scene\": {\"atoms\": " + std::to_string(renderer_.Scene().atoms.size()) +
            ", \"bonds\": " + std::to_string(renderer_.Scene().bonds.size()) +
            ", \"polyhedra\": " + std::to_string(renderer_.Scene().polyhedra.size()) +
            ", \"boundaryAtoms\": " + std::to_string(stats.boundaryAtoms) +
            ", \"buildMs\": " + Num(stats.buildMs) +
            ", \"truncated\": " + (stats.truncated ? "true" : "false") + "},\n";
    json += "  \"style\": " + std::to_string(settings_.style) + ",\n";
    json += "  \"showCell\": " + std::string(settings_.showCell ? "true" : "false") + ",\n";
    json += "  \"showAxes\": " + std::string(settings_.showAxes ? "true" : "false") + ",\n";
    json += "  \"showMeasure\": " + std::string(settings_.showMeasurements ? "true" : "false") + ",\n";
    json += "  \"legend\": " + std::string(showLegend_ ? "true" : "false") + ",\n";
    json += "  \"gem\": " + std::string(settings_.gemShading ? "true" : "false") + ",\n";
    json += "  \"quality\": " + std::to_string(settings_.quality) + ",\n";
    json += "  \"floating\": " + std::string(showPerformanceOverlay_ ? "true" : "false") + ",\n";
    json += "  \"bondColor\": " + std::to_string(settings_.bondColorMode) + ",\n";
    json += "  \"supercell\": [" + std::to_string(supercellX_) + ", " + std::to_string(supercellY_) + ", " +
            std::to_string(supercellZ_) + "],\n";
    json += "  \"boundary\": " + std::string(includeBoundary_ ? "true" : "false") + ",\n";
    json += "  \"completeCell\": " + std::string(completeCell_ ? "true" : "false") + ",\n";
    json += "  \"polyhedra\": " + std::string(buildPolyhedra_ ? "true" : "false") + ",\n";
    json += "  \"elementEditor\": " + std::string(elementEditorOpen_ ? "true" : "false") + ",\n";
    json += "  \"fps\": " + Num(fps_) + ",\n";
    json += "  \"uiMs\": " + Num(uiBuildMs_) + ",\n";
    json += "  \"status\": \"";
    AppendJsonEscaped(json, statusText_);
    json += "\",\n";
    json += "  \"viewport\": [" + Num(viewport.x) + ", " + Num(viewport.y) + ", " + Num(viewport.w) + ", " +
            Num(viewport.h) + "]\n";
    json += "}\n";
    out << json;
}

void App::DumpAutomationRects(const std::string& name) {
    std::error_code ec;
    std::filesystem::create_directories(automationOutDir_, ec);
    std::ofstream out(std::filesystem::path(automationOutDir_) / Utf8ToWide(name), std::ios::binary);
    if (!out) return;
    std::string json = "{\n";
    bool first = true;
    for (const auto& entry : ui_.DebugRects()) {
        if (!first) json += ",\n";
        first = false;
        json += "  \"";
        AppendJsonEscaped(json, entry.first);
        json += "\": [" + Num(entry.second.x) + ", " + Num(entry.second.y) + ", " + Num(entry.second.w) + ", " +
                Num(entry.second.h) + "]";
    }
    json += "\n}\n";
    out << json;
}

}  // namespace cx::app
