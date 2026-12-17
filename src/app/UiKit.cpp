#include "app/UiKit.h"

#include "core/Text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace cx::app {

using gfx::FontFace;
using gfx::TextAlign;
using gfx::TextVAlign;

namespace {

Color Brighten(const Color& color, float amount) {
    return Color(color.r + (1.0f - color.r) * amount, color.g + (1.0f - color.g) * amount,
                 color.b + (1.0f - color.b) * amount, color.a);
}

Color Darken(const Color& color, float amount) {
    return Color(color.r * (1.0f - amount), color.g * (1.0f - amount), color.b * (1.0f - amount), color.a);
}

bool KeyIn(const std::vector<int>& keys, int vk) {
    return std::find(keys.begin(), keys.end(), vk) != keys.end();
}

}  // namespace

void Ui::Begin(gfx::UiRenderer* renderer, const UiInput& input, float dpiScale, float timeSeconds) {
    lastRects_ = std::move(frameRects_);
    frameRects_.clear();
    renderer_ = renderer;
    input_ = input;
    dpiScale_ = dpiScale > 0 ? dpiScale : 1.0f;
    time_ = timeSeconds;
    hoveredAny_ = false;
    consumedClick_ = false;
    cursor_ = CursorKind::Arrow;
    tooltip_ = TooltipState{};
}

void Ui::End() {
    DrawTooltip();
    // Keep only the hover/active state that is still valid.
    if (!input_.down[0]) {
        pressedId_.clear();
        activeId_.clear();
    }
}

float Ui::Anim(const std::string& id, float target, float speed) {
    return AnimKey(id, 0u, target, speed);
}

float Ui::AnimKey(std::string_view id, uint32_t salt, float target, float speed) {
    // 64-bit FNV-1a hash of (id, salt) avoids per-frame std::string heap allocations.
    uint64_t h = 14695981039346656037ull;
    for (unsigned char c : id) {
        h ^= c;
        h *= 1099511628211ull;
    }
    h ^= static_cast<uint64_t>(salt) * 0x9E3779B97F4A7C15ull;
    h ^= h >> 33;
    auto it = animKeys_.find(h);
    if (it == animKeys_.end()) {
        animKeys_.emplace(h, target);
        return target;
    }
    it->second = Damp(it->second, target, 1.0f / std::max(1.0f, speed), input_.dt);
    return it->second;
}

Color Ui::AnimColor(const std::string& id, const Color& target, float speed) {
    auto it = colorAnimations_.find(id);
    if (it == colorAnimations_.end()) {
        colorAnimations_.emplace(id, target);
        return target;
    }
    it->second = Damp(it->second, target, 1.0f / std::max(1.0f, speed), input_.dt);
    return it->second;
}

bool Ui::KeyPressed(int vk) const { return KeyIn(input_.keysPressed, vk); }

bool Ui::HitTest(const std::string& id, const Rect& rect, bool interactive) {
    RecordRect(id, rect);
    if (!interactive || inputBlocked_) return false;
    const bool hovered = rect.Contains(input_.mouse);
    if (hovered) {
        hoveredAny_ = true;
        SetCursor(CursorKind::Hand);
    }
    if (hovered && input_.pressed[0]) {
        pressedId_ = id;
        consumedClick_ = true;
    }
    bool clicked = false;
    if (hovered && pressedId_ == id && !input_.down[0]) {
        clicked = true;
        pressedId_.clear();
    }
    return clicked;
}

bool Ui::RectFor(const std::string& id, Rect& out) const {
    const auto it = lastRects_.find(id);
    if (it == lastRects_.end()) return false;
    out = it->second;
    return true;
}

void Ui::Text(std::string_view utf8, float x, float baseline, float size, FontFace face, const Color& color) {
    if (renderer_) renderer_->Text(utf8, x, baseline, size, face, color);
}

void Ui::TextRect(std::string_view utf8, const Rect& rect, float size, FontFace face, const Color& color,
                  TextAlign align, TextVAlign valign) {
    if (renderer_) renderer_->TextRect(utf8, rect, size, face, color, align, valign);
}

float Ui::Measure(std::string_view utf8, float size, FontFace face) {
    return renderer_ ? renderer_->Measure(utf8, size, face) : 0.0f;
}

float Ui::Ascent(float size, FontFace face) {
    return renderer_ ? renderer_->Ascent(size, face) : size * 0.8f;
}

void Ui::PlaceTooltip(const Rect& anchor, const std::string& text) {
    tooltip_.text = text;
    tooltip_.anchor = anchor;
}

bool Ui::Button(const std::string& id, const Rect& rect, const std::string& label,
                const ButtonOptions& options) {
    RecordRect(id, rect);
    const bool enabled = options.enabled;
    const bool hovered = enabled && MouseIn(rect);
    if (hovered) {
        hoveredAny_ = true;
        SetCursor(CursorKind::Hand);
    }
    if (hovered && input_.pressed[0]) {
        pressedId_ = id;
        consumedClick_ = true;
    }
    bool clicked = false;
    if (hovered && pressedId_ == id && !input_.down[0]) {
        clicked = true;
        pressedId_.clear();
    }
    const bool pressed = hovered && input_.down[0] && pressedId_ == id;

    const float hover = AnimKey(id, 1u, hovered ? 1.0f : 0.0f, 18.0f);
    const float press = AnimKey(id, 2u, pressed ? 1.0f : 0.0f, 30.0f);
    const float radius = Scale(theme::kRadiusSm);
    Rect r = rect.Offset(0.0f, press * Scale(1.0f));

    Color fillTop;
    Color fillBottom;
    Color border(0, 0, 0, 0);
    Color labelColor = theme::kText;
    float borderWidth = 0.0f;
    switch (options.kind) {
        case ButtonKind::Primary:
            fillTop = Lerp(theme::kAccent, theme::kAccentHover, hover * 0.75f);
            fillBottom = Lerp(theme::kAccentDeep, theme::kAccent, hover * 0.55f);
            labelColor = Color(0.97f, 0.996f, 1.0f, 1.0f);
            border = Lerp(theme::kAccentDeep, theme::kAccentHover, 0.35f + 0.35f * hover);
            borderWidth = Scale(1.0f);
            if (!enabled) {
                fillTop = Darken(fillTop, 0.48f);
                fillBottom = Darken(fillBottom, 0.48f);
                border = theme::kBorderSoft;
                labelColor = Color(1, 1, 1, 0.42f);
            }
            break;
        case ButtonKind::Secondary:
            fillTop = Lerp(theme::kPanelRaised, theme::kPanelHover, hover);
            fillBottom = Darken(fillTop, 0.06f);
            border = hover > 0.35f ? theme::kBorderStrong : theme::kBorder;
            borderWidth = Scale(1.0f);
            if (options.active) {
                fillTop = Lerp(fillTop, theme::kAccentSoft, 0.75f);
                fillBottom = fillTop;
                border = theme::kAccentDeep;
            }
            if (!enabled) labelColor = theme::kTextFaint;
            break;
        case ButtonKind::Ghost:
            fillTop = Color(1, 1, 1, 0.0f);
            fillBottom = Color(1, 1, 1, 0.0f);
            if (hover > 0.01f) {
                fillTop = Color(1, 1, 1, 0.055f * hover);
                fillBottom = Color(1, 1, 1, 0.045f * hover);
            }
            if (options.active) {
                fillTop = theme::kAccentSoft;
                fillBottom = theme::kAccentSoft;
            }
            labelColor = options.active ? theme::kAccent : theme::kTextSecondary;
            if (!enabled) labelColor = theme::kTextFaint;
            break;
        case ButtonKind::Subtle:
            fillTop = hover > 0.01f ? Color(1, 1, 1, 0.05f * hover) : Color(1, 1, 1, 0.0f);
            fillBottom = fillTop;
            labelColor = theme::kTextSecondary;
            border = Color(1, 1, 1, 0.05f);
            borderWidth = Scale(1.0f);
            break;
        case ButtonKind::Danger:
            fillTop = Lerp(theme::kPanelRaised, Color(theme::kDanger.r, theme::kDanger.g, theme::kDanger.b, 0.22f), hover);
            fillBottom = fillTop;
            border = Color(theme::kDanger.r, theme::kDanger.g, theme::kDanger.b, 0.35f);
            borderWidth = Scale(1.0f);
            labelColor = theme::kDanger;
            break;
    }

    if (options.kind == ButtonKind::Primary && enabled) {
        renderer_->Shadow(r.Offset(0.0f, Scale(2.0f)), radius, Scale(8.0f),
                          Color(theme::kAccent.r, theme::kAccent.g, theme::kAccent.b, 0.24f));
    }
    renderer_->FillRoundRectBorder(r, radius, fillTop, fillBottom, border, borderWidth);

    const float fontSize = Scale(options.small ? theme::kFontSmall : theme::kFontBody);
    const float iconSize = Scale(options.small ? theme::kFontSmall + 1.0f : theme::kFontIcon);
    if (options.icon && label.empty()) {
        renderer_->Icon(options.icon, r, iconSize, labelColor);
    } else if (options.icon) {
        const float textWidth = Measure(label, fontSize, FontFace::Sans);
        const float iconWidth = Measure(options.icon, iconSize, FontFace::Icons);
        const float gap = Scale(6.0f);
        const float totalWidth = textWidth + iconWidth + gap;
        const float startX = r.x + (r.w - totalWidth) * 0.5f;
        const float baseline = r.y + (r.h + Ascent_(fontSize)) * 0.5f - Scale(0.5f);
        renderer_->IconAt(options.icon, startX, baseline, iconSize, labelColor);
        Text(label, startX + iconWidth + gap, baseline, fontSize, FontFace::Sans, labelColor);
    } else {
        TextRect(label, r, fontSize,
                 options.kind == ButtonKind::Primary ? FontFace::Medium : FontFace::Sans, labelColor,
                 TextAlign::Center, TextVAlign::Middle);
    }
    if (!options.tooltip.empty() && hovered) PlaceTooltip(rect, options.tooltip);
    return clicked;
}

bool Ui::IconButton(const std::string& id, const Rect& rect, const char* icon, const std::string& tooltip,
                    bool active, bool enabled) {
    RecordRect(id, rect);
    const bool hovered = enabled && MouseIn(rect);
    if (hovered) {
        hoveredAny_ = true;
        SetCursor(CursorKind::Hand);
    }
    if (hovered && input_.pressed[0]) {
        pressedId_ = id;
        consumedClick_ = true;
    }
    bool clicked = false;
    if (hovered && pressedId_ == id && !input_.down[0]) {
        clicked = true;
        pressedId_.clear();
    }
    const float hover = AnimKey(id, 1u, hovered ? 1.0f : 0.0f, 20.0f);
    const float radius = Scale(theme::kRadiusSm);
    if (hover > 0.01f || active) {
        Color fill = Color(1, 1, 1, 0.06f * hover);
        if (active) fill = theme::kAccentSoft;
        renderer_->FillRoundRect(rect, radius, fill);
    }
    Color iconColor = active ? theme::kAccent : theme::kTextSecondary;
    if (hover > 0.0f) iconColor = Lerp(iconColor, theme::kText, hover);
    if (!enabled) iconColor = theme::kTextFaint;
    renderer_->Icon(icon, rect, Scale(theme::kFontIcon), iconColor);
    if (!enabled) {
        renderer_->FillRoundRect(rect, radius, Color(0, 0, 0, 0.18f));
    }
    if (!tooltip.empty() && hovered) PlaceTooltip(rect, tooltip);
    return clicked;
}

bool Ui::Toggle(const std::string& id, const Rect& rect, const std::string& label, bool& value,
                const std::string& tooltip) {
    RecordRect(id, rect);
    const bool hovered = MouseIn(rect);
    if (hovered) {
        hoveredAny_ = true;
        SetCursor(CursorKind::Hand);
    }
    if (hovered && input_.pressed[0]) {
        pressedId_ = id;
        consumedClick_ = true;
    }
    bool changed = false;
    if (hovered && pressedId_ == id && !input_.down[0]) {
        value = !value;
        changed = true;
        pressedId_.clear();
    }
    const float s = Scale(1.0f);
    const float trackWidth = 32.0f * s;
    const float trackHeight = 16.0f * s;
    const float knob = 12.0f * s;
    Rect track(rect.Right() - trackWidth, rect.y + (rect.h - trackHeight) * 0.5f, trackWidth, trackHeight);
    const float t = AnimKey(id, 3u, value ? 1.0f : 0.0f, 22.0f);
    const float hover = AnimKey(id, 1u, hovered ? 1.0f : 0.0f, 18.0f);
    Color trackColor = Lerp(theme::kPanelSunken, theme::kAccentDeep, t);
    if (hover > 0.0f) trackColor = Brighten(trackColor, 0.04f * hover);
    renderer_->FillRoundRect(track, trackHeight * 0.5f, trackColor);
    renderer_->FillRoundRectBorder(track, trackHeight * 0.5f, Color(0, 0, 0, 0), Color(0, 0, 0, 0),
                                   t > 0.5f ? theme::kAccentDeep : theme::kBorder, Scale(1.0f));
    const float knobX = track.x + trackHeight * 0.5f + (track.w - trackHeight) * t;
    renderer_->Circle(Vec2(knobX, track.Center().y), knob * 0.5f, Color(0.97f, 0.99f, 1.0f, 1.0f));
    Rect labelRect(rect.x, rect.y, rect.w - trackWidth - 12.0f * s, rect.h);
    TextRect(label, labelRect, Scale(theme::kFontSmall + 0.5f), FontFace::Sans,
             value ? theme::kText : theme::kTextSecondary, TextAlign::Left, TextVAlign::Middle);
    if (!tooltip.empty() && hovered) PlaceTooltip(rect, tooltip);
    return changed;
}

bool Ui::Slider(const std::string& id, const Rect& rect, const std::string& label, float& value, float min,
                float max, const std::string& valueText, const std::string& tooltip) {
    RecordRect(id, rect);
    const float s = Scale(1.0f);
    const float labelHeight = 16.0f * s;
    Rect header(rect.x, rect.y, rect.w, labelHeight);
    Rect trackArea(rect.x, rect.y + labelHeight + 4.0f * s, rect.w, 18.0f * s);
    const bool hovered = MouseIn(rect);
    if (hovered) {
        hoveredAny_ = true;
        SetCursor(CursorKind::ResizeHorizontal);
    }
    bool changed = false;
    if (hovered && input_.pressed[0]) {
        activeId_ = id;
        consumedClick_ = true;
    }
    if (!input_.down[0] && activeId_ == id) activeId_.clear();

    const float trackHeight = 4.0f * s;
    const float knobPad = 7.0f * s;
    Rect track(trackArea.x + knobPad, trackArea.Center().y - trackHeight * 0.5f,
               std::max(4.0f * s, trackArea.w - knobPad * 2.0f), trackHeight);
    if (activeId_ == id && input_.down[0]) {
        const float newT = Clamp((input_.mouse.x - track.x) / std::max(1.0f, track.w), 0.0f, 1.0f);
        const float newValue = min + newT * (max - min);
        changed = std::fabs(newValue - value) > 1e-5f;
        value = newValue;
    }
    const float v = (max > min) ? Clamp((value - min) / (max - min), 0.0f, 1.0f) : 0.0f;
    const float hover = AnimKey(id, 1u, hovered ? 1.0f : 0.0f, 18.0f);
    const float glow = AnimKey(id, 4u, (activeId_ == id) ? 1.0f : hover, 20.0f);
    renderer_->FillRoundRect(track, trackHeight * 0.5f, theme::kPanelSunken);
    renderer_->FillRoundRectBorder(track, trackHeight * 0.5f, Color(0, 0, 0, 0), Color(0, 0, 0, 0),
                                   theme::kBorderSoft, Scale(1.0f));
    if (v > 0.0001f) {
        Rect filled(track.x, track.y, std::max(trackHeight, track.w * v), track.h);
        renderer_->FillRoundRectGradient(filled, trackHeight * 0.5f, theme::kAccentHover, theme::kAccentDeep);
    }
    const float knobX = track.x + track.w * v;
    const float knobRadius = (5.2f + 0.6f * glow) * s;
    if (glow > 0.01f) {
        renderer_->Circle(Vec2(knobX, track.Center().y), knobRadius + 2.0f * s,
                          Color(theme::kAccent.r, theme::kAccent.g, theme::kAccent.b, 0.20f * glow));
    }
    renderer_->Circle(Vec2(knobX, track.Center().y), knobRadius, Color(0.95f, 0.98f, 1.0f, 1.0f));
    renderer_->Circle(Vec2(knobX, track.Center().y), 1.8f * s, theme::kAccentDeep);
    TextRect(label, header, Scale(theme::kFontSmall), FontFace::Sans, theme::kTextSecondary, TextAlign::Left,
             TextVAlign::Middle);
    TextRect(valueText, header, Scale(theme::kFontMono), FontFace::Mono, theme::kText, TextAlign::Right,
             TextVAlign::Middle);
    if (!tooltip.empty() && hovered) PlaceTooltip(rect, tooltip);
    return changed;
}

int Ui::Segmented(const std::string& id, const Rect& rect, const std::vector<std::string>& items, int index,
                  bool enabled) {
    RecordRect(id, rect);
    if (items.empty()) return index;
    const bool hovered = MouseIn(rect);
    if (hovered && enabled) hoveredAny_ = true;
    const float radius = Scale(theme::kRadiusSm);
    renderer_->FillRoundRect(rect, radius, theme::kPanelSunken);
    renderer_->FillRoundRectBorder(rect, radius, Color(0, 0, 0, 0), Color(0, 0, 0, 0), theme::kBorderSoft,
                                   Scale(1.0f));
    const float segmentWidth = rect.w / static_cast<float>(items.size());
    const float inset = Scale(2.5f);
    int result = index;
    for (size_t i = 0; i < items.size(); ++i) {
        Rect segment(rect.x + segmentWidth * static_cast<float>(i) + inset, rect.y + inset,
                     segmentWidth - inset * 2.0f, rect.h - inset * 2.0f);
        const bool isHovered = enabled && MouseIn(segment);
        const bool selected = static_cast<int>(i) == index;
        const float hover = AnimKey(id, 100u + static_cast<uint32_t>(i), isHovered ? 1.0f : 0.0f, 18.0f);
        if (selected) {
            renderer_->FillRoundRectBorder(
                segment, radius - inset * 0.5f, theme::kPanelHover, theme::kPanelRaised,
                Color(theme::kAccent.r, theme::kAccent.g, theme::kAccent.b, 0.42f), Scale(1.0f));
        } else if (hover > 0.01f) {
            renderer_->FillRoundRect(segment, radius - inset * 0.5f, Color(1, 1, 1, 0.055f * hover));
        }
        const Color textColor = selected ? theme::kText
                                         : (isHovered ? theme::kTextSecondary : theme::kTextMuted);
        TextRect(items[i], segment, Scale(theme::kFontSmall),
                 selected ? FontFace::Medium : FontFace::Sans, textColor, TextAlign::Center,
                 TextVAlign::Middle);
        if (isHovered) SetCursor(CursorKind::Hand);
        if (isHovered && input_.pressed[0]) {
            result = static_cast<int>(i);
            consumedClick_ = true;
        }
    }
    return result;
}

bool Ui::Stepper(const std::string& id, const Rect& rect, const std::string& label, int& value, int min,
                 int max) {
    RecordRect(id, rect);
    const float s = Scale(1.0f);
    Rect labelRect(rect.x, rect.y, rect.w * 0.45f, rect.h);
    TextRect(label, labelRect, Scale(theme::kFontSmall), FontFace::Sans, theme::kTextSecondary,
             TextAlign::Left, TextVAlign::Middle);
    const float buttonSize = rect.h;
    Rect minusRect(rect.Right() - buttonSize * 2.0f - Scale(44.0f), rect.y, buttonSize, rect.h);
    Rect valueRect(minusRect.Right(), rect.y, Scale(44.0f), rect.h);
    Rect plusRect(valueRect.Right(), rect.y, buttonSize, rect.h);
    bool result = false;
    auto drawStepButton = [&](const Rect& r, const char* glyph, uint32_t salt, bool hit, bool canStep) {
        const float hover = AnimKey(id, salt, (hit && canStep) ? 1.0f : 0.0f, 20.0f);
        const Color fill = Lerp(theme::kPanelRaised, theme::kPanelHover, hover);
        renderer_->FillRoundRectBorder(r, Scale(theme::kRadiusSm - 1.0f), fill, fill,
                                       hover > 0.2f ? theme::kBorderStrong : theme::kBorderSoft, Scale(1.0f));
        renderer_->Icon(glyph, r, Scale(theme::kFontSmall - 1.0f),
                        !canStep ? theme::kTextFaint : (hover > 0.1f ? theme::kText : theme::kTextSecondary));
        if (hit && canStep) {
            SetCursor(CursorKind::Hand);
            hoveredAny_ = true;
        }
    };
    const bool minusHover = MouseIn(minusRect);
    const bool plusHover = MouseIn(plusRect);
    drawStepButton(minusRect, "\uE738", 11u, minusHover, value > min);
    drawStepButton(plusRect, "\uE710", 12u, plusHover, value < max);
    renderer_->FillRoundRectBorder(valueRect.Inset(Scale(2.0f), 0.0f), Scale(theme::kRadiusSm - 1.0f),
                                   theme::kPanelSunken, theme::kPanelSunken, theme::kBorderSoft, Scale(1.0f));
    TextRect(std::to_string(value), valueRect, Scale(theme::kFontMono), FontFace::Mono, theme::kText,
             TextAlign::Center, TextVAlign::Middle);
    if (minusHover && input_.pressed[0]) {
        value = std::max(min, value - 1);
        result = true;
        consumedClick_ = true;
    }
    if (plusHover && input_.pressed[0]) {
        value = std::min(max, value + 1);
        result = true;
        consumedClick_ = true;
    }
    return result;
}

bool Ui::GroupHeader(const std::string& id, const Rect& rect, const std::string& title, bool& open,
                     const char* icon) {
    RecordRect(id, rect);
    const bool hovered = MouseIn(rect);
    if (hovered) {
        hoveredAny_ = true;
        SetCursor(CursorKind::Hand);
    }
    if (hovered && input_.pressed[0]) {
        pressedId_ = id;
        consumedClick_ = true;
    }
    bool clicked = false;
    if (hovered && pressedId_ == id && !input_.down[0]) {
        open = !open;
        clicked = true;
        pressedId_.clear();
    }
    const float hover = AnimKey(id, 1u, hovered ? 1.0f : 0.0f, 18.0f);
    if (hover > 0.01f) {
        renderer_->FillRoundRect(rect, Scale(theme::kRadiusSm), Color(1, 1, 1, 0.035f * hover));
    }
    float x = rect.x + Scale(2.0f);
    const float iconSize = Scale(theme::kFontIcon - 1.5f);
    if (icon) {
        const Color iconTint = open ? theme::kAccent.WithAlpha(0.82f) : theme::kTextFaint;
        renderer_->Icon(icon, Rect(x, rect.y, iconSize + Scale(2.0f), rect.h), iconSize,
                        hovered ? theme::kAccent : iconTint, TextAlign::Left);
        x += iconSize + Scale(8.0f);
    }
    TextRect(title, Rect(x, rect.y, rect.w - (x - rect.x) - Scale(20.0f), rect.h),
             Scale(theme::kFontSmall + 0.5f), FontFace::Medium,
             Lerp(open ? theme::kText : theme::kTextSecondary, theme::kText, hover * 0.7f),
             TextAlign::Left, TextVAlign::Middle);
    renderer_->Icon(open ? "\uE70E" : "\uE70D",
                    Rect(rect.Right() - Scale(16.0f), rect.y, Scale(14.0f), rect.h), Scale(9.0f),
                    hovered ? theme::kTextSecondary : theme::kTextMuted);
    renderer_->FillRect(Rect(rect.x, rect.Bottom() - 1.0f, rect.w, 1.0f),
                        theme::kBorderSoft.WithAlpha(0.85f));
    return clicked;
}

void Ui::Section(const Rect& rect, const std::string& title, const char* icon) {
    float x = rect.x;
    if (icon) {
        const float iconSize = Scale(theme::kFontCaption + 1.0f);
        renderer_->Icon(icon, Rect(x, rect.y, iconSize + Scale(2.0f), rect.h), iconSize, theme::kTextMuted,
                        TextAlign::Left);
        x += iconSize + Scale(9.0f);
    }
    const float font = Scale(theme::kFontCaption);
    TextRect(title, Rect(x, rect.y, rect.w, rect.h), font, FontFace::Medium, theme::kTextMuted,
             TextAlign::Left, TextVAlign::Middle);
    const float textWidth = Measure(title, font, FontFace::Medium);
    const float lineX = x + textWidth + Scale(10.0f);
    if (lineX < rect.Right()) {
        renderer_->FillRect(Rect(lineX, rect.Center().y, rect.Right() - lineX, 1.0f), theme::kBorderSoft);
    }
}

void Ui::Label(const Rect& rect, const std::string& text, const Color& color, float size, TextAlign align,
               TextVAlign valign) {
    TextRect(text, rect, size, FontFace::Sans, color, align, valign);
}

void Ui::ValueRow(const Rect& rect, const std::string& label, const std::string& value, const char* icon,
                  const Color& valueColor) {
    float left = rect.x;
    if (icon) {
        const float iconSize = Scale(theme::kFontSmall);
        renderer_->Icon(icon, Rect(left, rect.y, iconSize + Scale(2.0f), rect.h), iconSize, theme::kTextMuted,
                        TextAlign::Left);
        left += iconSize + Scale(8.0f);
    }
    const float valueWidth = rect.w * 0.60f;
    const float labelWidth = std::max(Scale(24.0f), rect.Right() - left - valueWidth);
    TextRect(label, Rect(left, rect.y, labelWidth, rect.h), Scale(theme::kFontSmall), FontFace::Sans,
             theme::kTextMuted, TextAlign::Left, TextVAlign::Middle);
    TextRect(value, Rect(rect.Right() - valueWidth, rect.y, valueWidth, rect.h),
             Scale(theme::kFontCaption), FontFace::Mono, valueColor, TextAlign::Right, TextVAlign::Middle);
}
bool Ui::ListRow(const std::string& id, const Rect& rect, const std::string& title, const std::string& subtitle,
                 bool selected, const Color& accent, const char* icon, bool chevron) {
    RecordRect(id, rect);
    const bool hovered = MouseIn(rect);
    if (hovered) {
        hoveredAny_ = true;
        SetCursor(CursorKind::Hand);
    }
    if (hovered && input_.pressed[0]) {
        pressedId_ = id;
        consumedClick_ = true;
    }
    bool clicked = false;
    if (hovered && pressedId_ == id && !input_.down[0]) {
        clicked = true;
        pressedId_.clear();
    }
    const float hover = AnimKey(id, 1u, hovered ? 1.0f : 0.0f, 18.0f);
    const float selectAnim = AnimKey(id, 5u, selected ? 1.0f : 0.0f, 20.0f);
    const float radius = Scale(theme::kRadiusSm);
    if (hover > 0.01f || selectAnim > 0.01f) {
        Color bg = Color(1, 1, 1, 0.045f * hover);
        bg = theme::Over(Color(accent.r, accent.g, accent.b, 0.14f * selectAnim), bg);
        renderer_->FillRoundRect(rect, radius, bg);
    }
    if (selectAnim > 0.01f) {
        const float barHeight = rect.h * 0.42f;
        renderer_->FillRoundRect(Rect(rect.x + Scale(1.0f), rect.Center().y - barHeight * 0.5f, Scale(2.5f),
                                      barHeight),
                                 Scale(1.2f), Color(accent.r, accent.g, accent.b, 0.9f * selectAnim));
    }
    float textX = rect.x + Scale(12.0f);
    if (icon) {
        const float iconSize = Scale(theme::kFontIcon);
        renderer_->Icon(icon, Rect(rect.x + Scale(10.0f), rect.y, iconSize, rect.h), iconSize,
                        selected ? accent : theme::kTextMuted, TextAlign::Left);
        textX += iconSize + Scale(8.0f);
    }
    const float rightPad = chevron ? Scale(28.0f) : Scale(10.0f);
    const float textW = std::max(Scale(16.0f), rect.Right() - textX - rightPad);
    const Color titleColor =
        selected ? theme::kText : Lerp(theme::kTextSecondary, theme::kText, hover);
    if (subtitle.empty()) {
        renderer_->TextRect(title, Rect(textX, rect.y, textW, rect.h), Scale(theme::kFontBody),
                            selected ? FontFace::Medium : FontFace::Sans, titleColor, TextAlign::Left,
                            TextVAlign::Middle, true);
    } else if (rect.h < Scale(44.0f)) {
        const float midY = rect.Center().y;
        renderer_->TextRect(title, Rect(textX, midY - Scale(13.5f), textW, Scale(14.5f)),
                            Scale(theme::kFontSmall), selected ? FontFace::Medium : FontFace::Sans,
                            titleColor, TextAlign::Left, TextVAlign::Middle, true);
        renderer_->TextRect(subtitle, Rect(textX, midY + Scale(1.0f), textW, Scale(13.0f)),
                            Scale(theme::kFontCaption - 0.5f), FontFace::Sans, theme::kTextMuted,
                            TextAlign::Left, TextVAlign::Middle, true);
    } else {
        const float midY = rect.Center().y;
        renderer_->TextRect(title, Rect(textX, midY - Scale(17.0f), textW, Scale(18.0f)),
                            Scale(theme::kFontBody), selected ? FontFace::Medium : FontFace::Sans,
                            titleColor, TextAlign::Left, TextVAlign::Middle, true);
        renderer_->TextRect(subtitle, Rect(textX, midY + Scale(1.5f), textW, Scale(15.0f)),
                            Scale(theme::kFontCaption), FontFace::Sans, theme::kTextMuted, TextAlign::Left,
                            TextVAlign::Middle, true);
    }
    if (chevron) {
        renderer_->Icon("\uE76C", Rect(rect.Right() - Scale(24.0f), rect.y, Scale(16.0f), rect.h),
                        Scale(theme::kFontSmall - 1.5f),
                        hovered ? theme::kTextSecondary : theme::kTextFaint, TextAlign::Right);
    }
    return clicked;
}

bool Ui::Swatch(const std::string& id, const Rect& rect, const Color& color, bool selected,
                const std::string& tooltip) {
    RecordRect(id, rect);
    const bool hovered = MouseIn(rect);
    if (hovered) {
        hoveredAny_ = true;
        SetCursor(CursorKind::Hand);
    }
    if (hovered && input_.pressed[0]) {
        pressedId_ = id;
        consumedClick_ = true;
    }
    bool clicked = false;
    if (hovered && pressedId_ == id && !input_.down[0]) {
        clicked = true;
        pressedId_.clear();
    }
    const float hover = AnimKey(id, 1u, hovered ? 1.0f : 0.0f, 18.0f);
    const float radius = Scale(theme::kRadiusSm - 2.0f);
    Rect r = rect;
    if (selected) {
        renderer_->FillRoundRectBorder(r.Expanded(Scale(2.0f)), radius + Scale(2.0f), Color(0, 0, 0, 0),
                                       Color(0, 0, 0, 0), theme::kAccent, Scale(1.5f));
    } else if (hover > 0.01f) {
        renderer_->FillRoundRect(r.Expanded(Scale(1.0f)), radius + Scale(1.0f),
                                 Color(1, 1, 1, 0.10f * hover));
    }
    renderer_->FillRoundRectBorder(r, radius, color, Darken(color, 0.12f), Color(1, 1, 1, 0.13f), Scale(1.0f));
    if (!tooltip.empty() && hovered) PlaceTooltip(rect, tooltip);
    return clicked;
}

void Ui::SetInputBlocked(bool blocked) {
    if (inputBlocked_ == blocked) return;
    inputBlocked_ = blocked;
}

bool Ui::TextField(const std::string& id, const Rect& rect, std::string& text, const std::string& placeholder,
                   bool* focusedOut) {
    RecordRect(id, rect);
    const bool hovered = MouseIn(rect);
    if (hovered) {
        hoveredAny_ = true;
        SetCursor(CursorKind::Text);
    }
    const bool focused = focusedId_ == id;
    if (hovered && input_.pressed[0]) {
        focusedId_ = id;
        caret_ = text.size();
        consumedClick_ = true;
        caretBlink_ = 0.0f;
    } else if (input_.pressed[0] && !hovered && focused) {
        focusedId_.clear();
    }
    bool submit = false;
    if (focused) {
        caret_ = std::min(caret_, text.size());
        for (wchar_t ch : input_.chars) {
            if (ch == 8) {
                if (caret_ > 0) {
                    // Remove one UTF-8 codepoint before the caret.
                    size_t index = 0;
                    size_t previous = 0;
                    while (index < caret_) {
                        previous = index;
                        size_t probe = index;
                        char32_t cp = DecodeUtf8(text, probe);
                        (void)cp;
                        index = probe;
                    }
                    text.erase(previous, caret_ - previous);
                    caret_ = previous;
                }
            } else if (ch == 13) {
                submit = true;
                focusedId_.clear();
            } else if (ch == 27) {
                focusedId_.clear();
            } else if (ch >= 32) {
                std::string encoded;
                AppendUtf8(encoded, static_cast<char32_t>(ch));
                text.insert(caret_, encoded);
                caret_ += encoded.size();
            }
        }
        if (KeyPressed(37) && caret_ > 0) {
            size_t index = 0;
            size_t previous = 0;
            while (index < caret_) {
                previous = index;
                size_t probe = index;
                DecodeUtf8(text, probe);
                index = probe;
            }
            caret_ = previous;
        }
        if (KeyPressed(39) && caret_ < text.size()) {
            size_t probe = caret_;
            DecodeUtf8(text, probe);
            caret_ = std::min(probe, text.size());
        }
        if (KeyPressed(36)) caret_ = 0;
        if (KeyPressed(35)) caret_ = text.size();
        if (KeyPressed(46) && caret_ < text.size()) {
            size_t probe = caret_;
            DecodeUtf8(text, probe);
            text.erase(caret_, probe - caret_);
        }
        caretBlink_ += input_.dt;
    }
    const float radius = Scale(theme::kRadiusSm);
    renderer_->FillRoundRect(rect, radius, theme::kPanelSunken);
    renderer_->FillRoundRectBorder(rect, radius, Color(0, 0, 0, 0), Color(0, 0, 0, 0),
                                   focused ? theme::kAccent : theme::kBorderSoft, Scale(1.0f));
    const float font = Scale(theme::kFontBody);
    const Rect textRect = rect.Inset(Scale(10.0f), 0.0f);
    renderer_->PushClip(textRect);
    const float baseline = rect.y + (rect.h + Ascent_(font)) * 0.5f - Scale(0.5f);
    if (text.empty() && !focused) {
        Text(placeholder, textRect.x, baseline, font, FontFace::Sans, theme::kTextFaint);
    } else {
        const float caretWidth = Measure(text.substr(0, caret_), font, FontFace::Sans);
        float offset = 0.0f;
        if (caretWidth > textRect.w - Scale(2.0f)) offset = textRect.w - Scale(2.0f) - caretWidth;
        Text(text, textRect.x + offset, baseline, font, FontFace::Sans, theme::kText);
        if (focused && std::fmod(caretBlink_, 1.1f) < 0.62f) {
            const float caretX = textRect.x + offset + caretWidth;
            renderer_->FillRect(Rect(caretX, rect.y + rect.h * 0.28f, Scale(1.4f), rect.h * 0.44f),
                                theme::kAccent);
        }
    }
    renderer_->PopClip();
    if (focusedOut) *focusedOut = focused;
    return submit;
}

void Ui::ProgressRing(const Rect& rect, float progress, const Color& color, const Color& track) {
    const Vec2 center = rect.Center();
    const float radius = std::min(rect.w, rect.h) * 0.5f - Scale(1.5f);
    const int segments = 48;
    const int filled = static_cast<int>(std::round(Clamp(progress, 0.0f, 1.0f) * segments));
    for (int i = 0; i < segments; ++i) {
        const float a0 = -kPiF * 0.5f + (static_cast<float>(i) / segments) * kPiF * 2.0f;
        const float a1 = -kPiF * 0.5f + (static_cast<float>(i + 1) / segments) * kPiF * 2.0f;
        const Vec2 p0(center.x + std::cos(a0) * radius, center.y + std::sin(a0) * radius);
        const Vec2 p1(center.x + std::cos(a1) * radius, center.y + std::sin(a1) * radius);
        renderer_->Line(p0, p1, Scale(2.4f), i < filled ? color : track);
    }
}

namespace {

template <typename Seq>
void DrawSparklineImpl(gfx::UiRenderer* renderer, float scale, const Rect& rect, const Seq& values,
                       const Color& color, float minValue, float maxValue) {
    if (!renderer || values.size() < 2) return;
    const float range = std::max(0.0001f, maxValue - minValue);
    const Color fill = color.WithAlpha(0.11f);
    Vec2 previous;
    for (size_t i = 0; i < values.size(); ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(values.size() - 1);
        const float v = Clamp((values[i] - minValue) / range, 0.0f, 1.0f);
        const Vec2 point(rect.x + rect.w * t, rect.Bottom() - v * rect.h);
        if (i > 0) {
            const Vec2 b0(previous.x, rect.Bottom());
            const Vec2 b1(point.x, rect.Bottom());
            renderer->Triangle(previous, point, b1, fill);
            renderer->Triangle(previous, b1, b0, fill);
            renderer->Line(previous, point, 1.35f * scale, color);
        }
        previous = point;
    }
    renderer->Circle(previous, 2.1f * scale, color);
}

}  // namespace

void Ui::Sparkline(const Rect& rect, const std::vector<float>& values, const Color& color, float minValue,
                   float maxValue) {
    DrawSparklineImpl(renderer_, dpiScale_, rect, values, color, minValue, maxValue);
}

void Ui::Sparkline(const Rect& rect, const std::deque<float>& values, const Color& color, float minValue,
                   float maxValue) {
    DrawSparklineImpl(renderer_, dpiScale_, rect, values, color, minValue, maxValue);
}

float Ui::ScrollArea(const std::string& id, const Rect& rect, float contentHeight, float& scrollOffset) {
    RecordRect(id, rect);
    ScrollState& state = scrollStates_[id];
    const float maxOffset = std::max(0.0f, contentHeight - rect.h);
    if (std::fabs(scrollOffset - state.offset) > 0.5f) {
        state.offset = Clamp(scrollOffset, 0.0f, maxOffset);
        state.target = state.offset;
    }
    const bool hovered = MouseIn(rect);
    if (hovered) {
        hoveredAny_ = true;
        if (std::fabs(input_.wheel) > 0.001f) state.target -= input_.wheel * Scale(72.0f);
    }
    state.target = Clamp(state.target, 0.0f, maxOffset);
    state.offset = Damp(state.offset, state.target, 0.055f, input_.dt);
    if (std::fabs(state.offset - state.target) < 0.4f) state.offset = state.target;
    scrollOffset = state.offset;

    if (maxOffset > 0.5f) {
        const float trackWidth = Scale(3.5f);
        const float thumbHeight = std::max(Scale(28.0f), rect.h * (rect.h / contentHeight));
        const float t = state.offset / maxOffset;
        const float y = rect.y + (rect.h - thumbHeight) * t;
        renderer_->FillRoundRect(Rect(rect.Right() - trackWidth, rect.y, trackWidth, rect.h),
                                 trackWidth * 0.5f, Color(1, 1, 1, 0.045f));
        renderer_->FillRoundRect(Rect(rect.Right() - trackWidth, y, trackWidth, thumbHeight),
                                 trackWidth * 0.5f,
                                 hovered ? theme::kBorderStrong : theme::kBorder);
        if (hovered) SetCursor(CursorKind::Arrow);
    }
    return state.offset;
}

void Ui::Tooltip(const std::string& id, const Rect& rect, const std::string& text) {
    (void)id;
    if (text.empty()) return;
    if (MouseIn(rect) && pressedId_.empty()) PlaceTooltip(rect, text);
}

void Ui::DrawTooltip() {
    if (tooltip_.text.empty() || !renderer_) return;
    if (!MouseIn(tooltip_.anchor)) return;
    const float s = Scale(1.0f);
    const float font = Scale(theme::kFontSmall);
    const float width = std::min(Measure(tooltip_.text, font, FontFace::Sans) + 20.0f * s,
                                 static_cast<float>(renderer_->Width()) - 24.0f * s);
    const float height = 26.0f * s;
    Vec2 position(input_.mouse.x + 14.0f * s, input_.mouse.y + 20.0f * s);
    if (position.x + width > renderer_->Width() - 8.0f * s) position.x = renderer_->Width() - width - 8.0f * s;
    if (position.y + height > renderer_->Height() - 8.0f * s) position.y = input_.mouse.y - height - 12.0f * s;
    Rect rect(position.x, position.y, width, height);
    renderer_->Shadow(rect.Offset(0.0f, 2.0f * s), Scale(6.0f), Scale(12.0f), Color(0, 0, 0, 0.45f));
    renderer_->FillRoundRectBorder(rect, Scale(6.0f), theme::kPanelRaised, theme::kCard,
                                   theme::kBorderStrong, Scale(1.0f));
    TextRect(tooltip_.text, rect.Inset(10.0f * s, 0.0f), font, FontFace::Sans, theme::kText,
             TextAlign::Left, TextVAlign::Middle);
}

float Ui::Ascent_(float font) { return renderer_ ? renderer_->Ascent(font, FontFace::Sans) : font * 0.8f; }

}  // namespace cx::app
