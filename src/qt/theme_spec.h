#pragma once

// PianoStudio semantic theme data (Qt-free).
//
// This header is the single source of truth for the four built-in themes and
// for the settings compatibility rules.  It intentionally has no Qt include:
// piano_core_tests can compile and validate the token table, contrast ratios
// and legacy configuration mapping without linking Qt.
//
// The Qt-facing ThemeSpec (QColor view) is materialised once in
// theme_tokens.cpp from the table below.

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace piano::qtui {

enum class ThemeStyle : std::uint8_t {
    Concert = 0,   // 高雅黑白
    Industrial = 1 // 去黄·终末地工业黑白
};

enum class ThemeMode : std::uint8_t {
    Dark = 0,
    Light = 1
};

// Values 0/1 deliberately match the old settings.ini values
// (0 = ObsidianDark, 1 = ArchivalLight), so legacy configs map without a
// lookup ambiguity.  IndustrialDark/Light are new runtime values.
enum class UiTheme : std::uint8_t {
    ConcertDark = 0,
    ConcertLight = 1,
    IndustrialDark = 2,
    IndustrialLight = 3
};

inline constexpr std::size_t kThemeCount = 4;
inline constexpr UiTheme kDefaultTheme = UiTheme::ConcertDark;

struct Rgba {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
    std::uint8_t a = 255;

    constexpr bool operator==(const Rgba&) const = default;
};

constexpr Rgba hex(std::uint32_t rgb, std::uint8_t alpha = 255) {
    return Rgba{
        static_cast<std::uint8_t>((rgb >> 16) & 0xFF),
        static_cast<std::uint8_t>((rgb >> 8) & 0xFF),
        static_cast<std::uint8_t>(rgb & 0xFF),
        alpha
    };
}

// The complete semantic token table.  Field names mirror the Qt ThemeSpec.
struct ThemeSpecData {
    UiTheme id;
    ThemeStyle style;
    ThemeMode mode;
    bool isDark;

    // Surfaces and controls
    Rgba bgCanvas;
    Rgba bgSurface;
    Rgba bgElevated;
    Rgba bgControl;
    Rgba bgControlHover;
    Rgba bgControlPressed;
    Rgba bgOverlayDim;

    // Text
    Rgba textPrimary;
    Rgba textSecondary;
    Rgba textMuted;

    // Structure
    Rgba borderHairline;
    Rgba borderStrong;
    Rgba gridLine;

    // Inverse active state
    Rgba accentBg;
    Rgba accentFg;
    Rgba accentSoft;

    // The single restrained warning red
    Rgba danger;
    Rgba dangerFg;

    // Hands / waterfall / hints
    Rgba handLeft;
    Rgba handRight;
    Rgba notePlayback;
    Rgba scaleHint;
    Rgba waterfallBg;
    Rgba waterfallLane;
    Rgba waterfallNoteText;

    // Staff (音乐区强制纯色，不提供网格/噪点令牌)
    Rgba staffBg;
    Rgba staffLine;
    Rgba staffClef;

    // 88-key keyboard
    Rgba keyWhiteTop;
    Rgba keyWhiteBottom;
    Rgba keyWhiteBorder;
    Rgba keyWhiteLip;
    Rgba keyBlackTop;
    Rgba keyBlackBottom;
    Rgba keyLabel;
    Rgba keyFelt;
    Rgba middleC;
    Rgba keyCapBg;
    Rgba keyCapText;

    // Geometry
    int radiusControl;
    int radiusPanel;
    int radiusKey;
    int chamferSize;
    int borderWidth;

    // Decoration / typography switches
    bool showGridOverlay;
    bool showCornerBrackets;
    bool useMonoReadouts;
    bool sharpWaterfallNotes;
    bool showWaterfallLaneGuides;
    bool showWaterfallBursts;
};

inline constexpr std::array<ThemeSpecData, kThemeCount> kThemeSpecs = {{
    // ------------------------------------------------------------------
    // ConcertDark — 钢琴黑 / 哑光炭黑
    // ------------------------------------------------------------------
    {
        UiTheme::ConcertDark, ThemeStyle::Concert, ThemeMode::Dark, true,
        hex(0x0D0D0F), hex(0x161619), hex(0x1D1D21),
        hex(0x212125), hex(0x2B2B30), hex(0x19191D), hex(0x06060A, 150),
        hex(0xF3F0E8), hex(0xBDB8AD), hex(0x8C887F),
        hex(0x26262A), hex(0x3A3A40), hex(0x000000, 0),
        hex(0xF3F0E8), hex(0x0D0D0F), hex(0xF3F0E8, 26),
        hex(0xE06C64), hex(0x0D0D0F),
        hex(0x8FA6B4), hex(0xC4A986), hex(0xB8B3A8), hex(0xF3F0E8, 36),
        hex(0x111114), hex(0xF3F0E8, 8), hex(0x0D0D0F),
        hex(0x131316), hex(0xB8B3A7), hex(0xF0ECE3),
        hex(0xF5F2EB), hex(0xE7E2D8), hex(0x6B6863), hex(0xB2ABA0),
        hex(0x26262C), hex(0x121216), hex(0x5C5851), hex(0x5B1A22),
        hex(0x18181B), hex(0x1F1E22), hex(0xF5F2EB),
        5, 6, 2, 0, 1,
        false, false, false, false, true, true
    },
    // ------------------------------------------------------------------
    // ConcertLight — 象牙白 / 温润纸谱
    // ------------------------------------------------------------------
    {
        UiTheme::ConcertLight, ThemeStyle::Concert, ThemeMode::Light, false,
        hex(0xF7F5F0), hex(0xFFFFFF), hex(0xFFFFFF),
        hex(0xF0EDE6), hex(0xE7E2D8), hex(0xDDD7CB), hex(0x18181B, 97),
        hex(0x18181B), hex(0x55524C), hex(0x706B63),
        hex(0xE4E0D8), hex(0xC9C2B5), hex(0x000000, 0),
        hex(0x18181B), hex(0xFFFFFF), hex(0x18181B, 20),
        hex(0xB42318), hex(0xFFFFFF),
        hex(0x3B4A55), hex(0x6A5440), hex(0x6E665C), hex(0x18181B, 31),
        hex(0xFFFDF9), hex(0x18181B, 10), hex(0xFFFFFF),
        hex(0xFFFDF9), hex(0x2B2926), hex(0x1A1816),
        hex(0xFFFFFF), hex(0xF2EFE8), hex(0xB7B1A5), hex(0xC8C1B4),
        hex(0x2A2A30), hex(0x141418), hex(0x5C5851), hex(0x7A1C2A),
        hex(0x18181B), hex(0x18181B), hex(0xFFFFFF),
        5, 6, 2, 0, 1,
        false, false, false, false, true, true
    },
    // ------------------------------------------------------------------
    // IndustrialDark — 暗碳灰 / 极致黑白银
    // ------------------------------------------------------------------
    {
        UiTheme::IndustrialDark, ThemeStyle::Industrial, ThemeMode::Dark, true,
        hex(0x0B0C0E), hex(0x141619), hex(0x1B1E22),
        hex(0x1F2327), hex(0x2A2F35), hex(0x16191C), hex(0x040506, 153),
        hex(0xF2F4F6), hex(0xB4BCC5), hex(0x7F8892),
        hex(0x2A2F36), hex(0x454C55), hex(0xF2F4F6, 20),
        hex(0xF2F4F6), hex(0x0B0C0E), hex(0xF2F4F6, 26),
        hex(0xE06C64), hex(0x0B0C0E),
        hex(0xC9D1D8), hex(0x8E98A2), hex(0x7A838C), hex(0xF2F4F6, 36),
        hex(0x101214), hex(0xF2F4F6, 8), hex(0x0B0C0E),
        hex(0x15171A), hex(0xD8DDE2), hex(0xF2F4F6),
        hex(0xF7F8FA), hex(0xE2E5E9), hex(0x7A838D), hex(0xB8BEC5),
        hex(0x22262B), hex(0x0A0C0E), hex(0x4A525B), hex(0x3B424A),
        hex(0x0F1114), hex(0x1F2327), hex(0xF2F4F6),
        0, 2, 0, 10, 1,
        true, true, true, true, false, false
    },
    // ------------------------------------------------------------------
    // IndustrialLight — 浅灰混凝土白 / 极致黑白银
    // ------------------------------------------------------------------
    {
        UiTheme::IndustrialLight, ThemeStyle::Industrial, ThemeMode::Light, false,
        hex(0xE8EAEC), hex(0xF5F6F7), hex(0xFBFCFC),
        hex(0xE3E6E9), hex(0xD8DDE2), hex(0xCAD0D6), hex(0x0F1114, 94),
        hex(0x0F1114), hex(0x3E444B), hex(0x5F6872),
        hex(0xC5CBD3), hex(0x8E98A3), hex(0x0F1114, 26),
        hex(0x0F1114), hex(0xF5F6F7), hex(0x0F1114, 23),
        hex(0xB42318), hex(0xFFFFFF),
        hex(0x2A3036), hex(0x5A636C), hex(0x646D76), hex(0x0F1114, 31),
        hex(0xF0F2F4), hex(0x0F1114, 10), hex(0xF5F6F7),
        hex(0xFBFCFC), hex(0x0F1114), hex(0x0F1114),
        hex(0xFFFFFF), hex(0xE9ECEF), hex(0xA5AEB8), hex(0xC8CDD3),
        hex(0x24282D), hex(0x0D0F11), hex(0x485059), hex(0x6B747D),
        hex(0x0F1114), hex(0x0F1114), hex(0xF5F6F7),
        0, 2, 0, 10, 1,
        true, true, true, true, false, false
    }
}};

constexpr const ThemeSpecData& themeSpecData(UiTheme id) {
    const std::size_t idx = static_cast<std::size_t>(id);
    return kThemeSpecs[idx < kThemeCount ? idx : 0];
}

constexpr ThemeStyle themeStyleOf(UiTheme id) {
    return themeSpecData(id).style;
}

constexpr ThemeMode themeModeOf(UiTheme id) {
    return themeSpecData(id).mode;
}

constexpr bool isDarkTheme(UiTheme id) {
    return themeSpecData(id).isDark;
}

constexpr UiTheme composeTheme(ThemeStyle style, ThemeMode mode) {
    if (style == ThemeStyle::Industrial) {
        return mode == ThemeMode::Light ? UiTheme::IndustrialLight : UiTheme::IndustrialDark;
    }
    return mode == ThemeMode::Light ? UiTheme::ConcertLight : UiTheme::ConcertDark;
}

constexpr UiTheme toggleThemeMode(UiTheme id) {
    return composeTheme(themeStyleOf(id),
                        themeModeOf(id) == ThemeMode::Light ? ThemeMode::Dark : ThemeMode::Light);
}

constexpr UiTheme themeFromLegacyInt(int legacy) {
    return legacy == 1 ? UiTheme::ConcertLight : UiTheme::ConcertDark;
}

constexpr int legacyThemeMirror(UiTheme id) {
    return themeModeOf(id) == ThemeMode::Light ? 1 : 0;
}

constexpr const char* themeStyleKey(ThemeStyle style) {
    return style == ThemeStyle::Industrial ? "industrial" : "concert";
}

constexpr const char* themeModeKey(ThemeMode mode) {
    return mode == ThemeMode::Light ? "light" : "dark";
}

constexpr const char* themeKey(UiTheme id) {
    return id == UiTheme::ConcertDark     ? "concert-dark"
         : id == UiTheme::ConcertLight    ? "concert-light"
         : id == UiTheme::IndustrialDark  ? "industrial-dark"
                                          : "industrial-light";
}

inline std::string_view trimAscii(std::string_view value) {
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front()))) {
        value.remove_prefix(1);
    }
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) {
        value.remove_suffix(1);
    }
    return value;
}

inline std::optional<ThemeStyle> parseThemeStyle(std::string_view raw) {
    std::string lower;
    lower.reserve(raw.size());
    for (char c : trimAscii(raw)) {
        lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    if (lower == "concert") return ThemeStyle::Concert;
    if (lower == "industrial") return ThemeStyle::Industrial;
    return std::nullopt;
}

inline std::optional<ThemeMode> parseThemeMode(std::string_view raw) {
    std::string lower;
    lower.reserve(raw.size());
    for (char c : trimAscii(raw)) {
        lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    if (lower == "dark") return ThemeMode::Dark;
    if (lower == "light") return ThemeMode::Light;
    return std::nullopt;
}

// New keys (themeStyle/themeMode) take precedence.  A missing/invalid mode
// falls back to the legacy brightness mirror; a missing/invalid style falls
// back to Concert.  No legacy key at all means ConcertDark.
inline UiTheme resolveStoredTheme(std::optional<std::string> styleValue,
                                  std::optional<std::string> modeValue,
                                  std::optional<int> legacyTheme) {
    const auto style = styleValue ? parseThemeStyle(*styleValue) : std::nullopt;
    const auto mode = modeValue ? parseThemeMode(*modeValue) : std::nullopt;
    const ThemeStyle resolvedStyle = style.value_or(ThemeStyle::Concert);
    ThemeMode resolvedMode = ThemeMode::Dark;
    if (mode.has_value()) {
        resolvedMode = *mode;
    } else if (legacyTheme.has_value() && *legacyTheme == 1) {
        resolvedMode = ThemeMode::Light;
    }
    return composeTheme(resolvedStyle, resolvedMode);
}

// Raw spec with the single-red switch applied.  The Qt layer exposes the same
// rule through themeSpec(); tests validate both the base red and the fallback.
inline ThemeSpecData withDangerAccent(const ThemeSpecData& base, bool enabled) {
    if (enabled) return base;
    ThemeSpecData resolved = base;
    resolved.danger = base.accentBg;
    resolved.dangerFg = base.accentFg;
    return resolved;
}

inline double relativeLuminance(Rgba color) {
    auto channel = [](std::uint8_t value) {
        const double c = static_cast<double>(value) / 255.0;
        return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * channel(color.r) + 0.7152 * channel(color.g) + 0.0722 * channel(color.b);
}

inline double contrastRatio(Rgba a, Rgba b) {
    const double la = relativeLuminance(a);
    const double lb = relativeLuminance(b);
    const double hi = std::max(la, lb);
    const double lo = std::min(la, lb);
    return (hi + 0.05) / (lo + 0.05);
}

inline int maxChannelDelta(Rgba color) {
    const int hi = std::max({ color.r, color.g, color.b });
    const int lo = std::min({ color.r, color.g, color.b });
    return hi - lo;
}

} // namespace piano::qtui
