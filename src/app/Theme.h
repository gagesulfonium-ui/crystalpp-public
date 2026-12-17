// crystal++ — professional scientific visualization design tokens.
//
// The palette is deliberately restrained: graphite surfaces, a single cyan-teal
// accent for interaction, muted semantic colors, and a neutral type ramp. It is
// shared by every window, panel and widget; no screen-local colours should be
// introduced without extending this file.
#pragma once

#include "core/Math.h"

namespace cx::app::theme {

using cx::Color;

// ---------------------------------------------------------------- surfaces
inline const Color kInk = Color::Hex(0x0A0E13);
inline const Color kBg = Color::Hex(0x0F141B);
inline const Color kTitleBar = Color::Hex(0x131922);
inline const Color kToolbar = Color::Hex(0x151C26);
inline const Color kRail = Color::Hex(0x141B24);
inline const Color kPanel = Color::Hex(0x18202B);
inline const Color kCard = Color::Hex(0x1D2633);
inline const Color kPanelRaised = Color::Hex(0x222D3B);
inline const Color kPanelHover = Color::Hex(0x2A3748);
inline const Color kPanelSunken = Color::Hex(0x111720);
inline const Color kStatusBar = Color::Hex(0x131922);

// ---------------------------------------------------------------- lines
inline const Color kBorder = Color::Hex(0x2F3D4E);
inline const Color kBorderSoft = Color::Hex(0x242F3D);
inline const Color kBorderStrong = Color::Hex(0x3D4F63);

// ---------------------------------------------------------------- type
inline const Color kText = Color::Hex(0xEAF0F6);
inline const Color kTextSecondary = Color::Hex(0xA3B1C2);
inline const Color kTextMuted = Color::Hex(0x728295);
inline const Color kTextFaint = Color::Hex(0x526071);

// ---------------------------------------------------------------- accents
inline const Color kAccent = Color::Hex(0x46BDD0);
inline const Color kAccentHover = Color::Hex(0x5CD0E2);
inline const Color kAccentDeep = Color::Hex(0x2D8E9E);
inline const Color kAccentSoft = Color(0.275f, 0.741f, 0.816f, 0.15f);
// A restrained companion hue used only for data series, never for chrome.
inline const Color kAccentBlue = Color::Hex(0x5B8FB9);
inline const Color kGold = Color::Hex(0xD8A657);
inline const Color kGoldSoft = Color(0.847f, 0.651f, 0.341f, 0.14f);
inline const Color kDanger = Color::Hex(0xD96C6C);
inline const Color kSuccess = Color::Hex(0x62B98B);
inline const Color kSelection = Color(0.271f, 0.722f, 0.784f, 0.18f);

// ---------------------------------------------------------------- type scale
// Logical pixels at 100%; every text draw goes through Ui::Scale().
inline constexpr float kFontCaption = 11.0f;
inline constexpr float kFontSmall = 12.0f;
inline constexpr float kFontBody = 13.0f;
inline constexpr float kFontBodyLarge = 14.0f;
inline constexpr float kFontTitle = 15.0f;
inline constexpr float kFontHeadline = 18.0f;
inline constexpr float kFontDisplay = 26.0f;
inline constexpr float kFontMono = 11.0f;
inline constexpr float kFontIcon = 14.0f;
inline constexpr float kFontIconLarge = 18.0f;

// ---------------------------------------------------------------- geometry
inline constexpr float kRadiusSm = 5.0f;
inline constexpr float kRadius = 8.0f;
inline constexpr float kRadiusLg = 10.0f;
inline constexpr float kRadiusXl = 12.0f;
inline constexpr float kSpacing = 8.0f;
inline constexpr float kSpacingWide = 16.0f;
inline constexpr float kPanelPadding = 14.0f;
inline constexpr float kRowHeight = 28.0f;
inline constexpr float kControlHeight = 28.0f;
inline constexpr float kControlHeightSmall = 24.0f;
inline constexpr float kGroupHeaderHeight = 30.0f;
inline constexpr float kToolbarHeight = 56.0f;
inline constexpr float kStatusBarHeight = 26.0f;
inline constexpr float kRailWidth = 56.0f;

inline Color Alpha(const Color& color, float alpha) { return color.WithAlpha(alpha); }

inline Color Over(const Color& top, const Color& bottom) {
    const float a = top.a + bottom.a * (1.0f - top.a);
    if (a < 1e-5f) return Color(0, 0, 0, 0);
    return Color((top.r * top.a + bottom.r * bottom.a * (1.0f - top.a)) / a,
                 (top.g * top.a + bottom.g * bottom.a * (1.0f - top.a)) / a,
                 (top.b * top.a + bottom.b * bottom.a * (1.0f - top.a)) / a, a);
}

}  // namespace cx::app::theme
