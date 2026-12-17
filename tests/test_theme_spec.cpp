#include "theme_spec.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <initializer_list>
#include <limits>
#include <optional>
#include <string>

using namespace piano::qtui;

namespace {

constexpr std::array<UiTheme, kThemeCount> kAllThemes = {
    UiTheme::ConcertDark,
    UiTheme::ConcertLight,
    UiTheme::IndustrialDark,
    UiTheme::IndustrialLight,
};

static_assert(kThemeCount == 4, "PianoStudio ships four built-in themes");
static_assert(kDefaultTheme == UiTheme::ConcertDark, "default theme must stay legacy value 0");
static_assert(static_cast<int>(UiTheme::ConcertDark) == 0, "legacy theme=0 is Concert dark");
static_assert(static_cast<int>(UiTheme::ConcertLight) == 1, "legacy theme=1 is Concert light");
static_assert(static_cast<int>(UiTheme::IndustrialDark) == 2, "Industrial dark value");
static_assert(static_cast<int>(UiTheme::IndustrialLight) == 3, "Industrial light value");
static_assert(static_cast<int>(ThemeStyle::Concert) == 0, "Concert style value");
static_assert(static_cast<int>(ThemeStyle::Industrial) == 1, "Industrial style value");
static_assert(static_cast<int>(ThemeMode::Dark) == 0, "Dark mode value");
static_assert(static_cast<int>(ThemeMode::Light) == 1, "Light mode value");
static_assert(composeTheme(ThemeStyle::Concert, ThemeMode::Dark) == UiTheme::ConcertDark, "compose");
static_assert(composeTheme(ThemeStyle::Concert, ThemeMode::Light) == UiTheme::ConcertLight, "compose");
static_assert(composeTheme(ThemeStyle::Industrial, ThemeMode::Dark) == UiTheme::IndustrialDark, "compose");
static_assert(composeTheme(ThemeStyle::Industrial, ThemeMode::Light) == UiTheme::IndustrialLight, "compose");

// Look up a raw table entry by its stable ID.  This keeps the token/contrast
// assertions independent from the array layout while exposing lookup bugs in
// dedicated tests.
const ThemeSpecData& rawSpecById(UiTheme id) {
    for (const auto& data : kThemeSpecs) {
        if (data.id == id) return data;
    }
    ADD_FAILURE() << "missing raw ThemeSpecData for theme id " << static_cast<int>(id);
    return kThemeSpecs[0];
}

std::optional<std::string> optionalString(const char* value) {
    if (value == nullptr) return std::nullopt;
    return std::string(value);
}

UiTheme resolveTheme(const char* style, const char* mode, std::optional<int> legacy) {
    return resolveStoredTheme(optionalString(style), optionalString(mode), legacy);
}

} // namespace

TEST(ThemeSpecTest, FourThemesCoverTwoStylesAndTwoModes) {
    EXPECT_EQ(kThemeCount, std::size_t{4});
    EXPECT_EQ(kDefaultTheme, UiTheme::ConcertDark);

    std::array<UiTheme, kThemeCount> ids{};
    std::size_t count = 0;
    for (ThemeStyle style : {ThemeStyle::Concert, ThemeStyle::Industrial}) {
        for (ThemeMode mode : {ThemeMode::Dark, ThemeMode::Light}) {
            const UiTheme id = composeTheme(style, mode);
            ASSERT_LT(static_cast<std::size_t>(id), kThemeCount);
            ASSERT_LT(count, ids.size());
            ids[count++] = id;
        }
    }
    ASSERT_EQ(count, kThemeCount);
    std::sort(ids.begin(), ids.end(), [](UiTheme a, UiTheme b) {
        return static_cast<int>(a) < static_cast<int>(b);
    });
    for (std::size_t i = 0; i < kThemeCount; ++i) {
        EXPECT_EQ(static_cast<int>(ids[i]), static_cast<int>(i))
            << "2x2 style/mode composition must cover all four enum values";
    }

    EXPECT_EQ(composeTheme(ThemeStyle::Concert, ThemeMode::Dark), UiTheme::ConcertDark);
    EXPECT_EQ(composeTheme(ThemeStyle::Concert, ThemeMode::Light), UiTheme::ConcertLight);
    EXPECT_EQ(composeTheme(ThemeStyle::Industrial, ThemeMode::Dark), UiTheme::IndustrialDark);
    EXPECT_EQ(composeTheme(ThemeStyle::Industrial, ThemeMode::Light), UiTheme::IndustrialLight);
}

TEST(ThemeSpecTest, LookupByThemeIdAndDerivedHelpersAreConsistent) {
    EXPECT_EQ(kThemeSpecs.size(), std::size_t{4});
    for (std::size_t i = 0; i < kThemeCount; ++i) {
        EXPECT_EQ(kThemeSpecs[i].id, static_cast<UiTheme>(i))
            << "kThemeSpecs must be indexed by UiTheme value";
    }
    for (const auto& data : kThemeSpecs) {
        EXPECT_EQ(rawSpecById(data.id).id, data.id);
        EXPECT_EQ(themeSpecData(data.id).id, data.id);
    }

    for (UiTheme id : kAllThemes) {
        SCOPED_TRACE(std::string(themeKey(id)));
        const ThemeSpecData& raw = rawSpecById(id);
        const ThemeSpecData& lookedUp = themeSpecData(id);

        // themeSpecData() must be indexed by the enum value, not by a display
        // order; otherwise dark/light tokens silently swap.
        EXPECT_EQ(lookedUp.id, id);
        EXPECT_EQ(lookedUp.style, raw.style);
        EXPECT_EQ(lookedUp.mode, raw.mode);
        EXPECT_EQ(lookedUp.isDark, raw.isDark);

        EXPECT_EQ(themeStyleOf(id), raw.style);
        EXPECT_EQ(themeModeOf(id), raw.mode);
        EXPECT_EQ(isDarkTheme(id), raw.isDark);

        EXPECT_EQ(legacyThemeMirror(id), raw.mode == ThemeMode::Light ? 1 : 0);
        EXPECT_EQ(toggleThemeMode(id),
                  composeTheme(raw.style,
                               raw.mode == ThemeMode::Dark ? ThemeMode::Light : ThemeMode::Dark));
        EXPECT_EQ(themeModeOf(themeFromLegacyInt(legacyThemeMirror(id))), raw.mode);
    }

    EXPECT_EQ(legacyThemeMirror(UiTheme::ConcertDark), 0);
    EXPECT_EQ(legacyThemeMirror(UiTheme::ConcertLight), 1);
    EXPECT_EQ(legacyThemeMirror(UiTheme::IndustrialDark), 0);
    EXPECT_EQ(legacyThemeMirror(UiTheme::IndustrialLight), 1);

    EXPECT_EQ(toggleThemeMode(UiTheme::ConcertDark), UiTheme::ConcertLight);
    EXPECT_EQ(toggleThemeMode(UiTheme::ConcertLight), UiTheme::ConcertDark);
    EXPECT_EQ(toggleThemeMode(UiTheme::IndustrialDark), UiTheme::IndustrialLight);
    EXPECT_EQ(toggleThemeMode(UiTheme::IndustrialLight), UiTheme::IndustrialDark);

    for (UiTheme id : kAllThemes) {
        SCOPED_TRACE(std::string(themeKey(id)));
        EXPECT_EQ(toggleThemeMode(toggleThemeMode(id)), id);
        EXPECT_EQ(themeStyleOf(toggleThemeMode(id)), themeStyleOf(id));
        EXPECT_EQ(isDarkTheme(toggleThemeMode(id)), !isDarkTheme(id));
    }
}

TEST(ThemeSpecTest, LegacyThemeIntAndKeyNamesAreStable) {
    EXPECT_EQ(themeFromLegacyInt(0), UiTheme::ConcertDark);
    EXPECT_EQ(themeFromLegacyInt(1), UiTheme::ConcertLight);
    for (int legacy : {2, 3, -1, 99,
                       std::numeric_limits<int>::min(),
                       std::numeric_limits<int>::max()}) {
        EXPECT_EQ(themeFromLegacyInt(legacy), UiTheme::ConcertDark) << "legacy=" << legacy;
    }

    EXPECT_STREQ(themeKey(UiTheme::ConcertDark), "concert-dark");
    EXPECT_STREQ(themeKey(UiTheme::ConcertLight), "concert-light");
    EXPECT_STREQ(themeKey(UiTheme::IndustrialDark), "industrial-dark");
    EXPECT_STREQ(themeKey(UiTheme::IndustrialLight), "industrial-light");
    EXPECT_STREQ(themeStyleKey(ThemeStyle::Concert), "concert");
    EXPECT_STREQ(themeStyleKey(ThemeStyle::Industrial), "industrial");
    EXPECT_STREQ(themeModeKey(ThemeMode::Dark), "dark");
    EXPECT_STREQ(themeModeKey(ThemeMode::Light), "light");
    EXPECT_STREQ(themeKey(composeTheme(ThemeStyle::Industrial, ThemeMode::Light)),
                 "industrial-light");
    EXPECT_STREQ(themeKey(composeTheme(ThemeStyle::Concert, ThemeMode::Dark)), "concert-dark");
}

TEST(ThemeSpecTest, ParseStyleAndModeAreTrimmedAndCaseInsensitive) {
    const auto concert = parseThemeStyle("  Concert \t");
    ASSERT_TRUE(concert.has_value());
    EXPECT_EQ(*concert, ThemeStyle::Concert);

    const auto industrial = parseThemeStyle("\nINDUSTRIAL  ");
    ASSERT_TRUE(industrial.has_value());
    EXPECT_EQ(*industrial, ThemeStyle::Industrial);

    for (const char* raw : {"", "   ", "neon", "concertt", "ind", "elegant"}) {
        EXPECT_FALSE(parseThemeStyle(raw).has_value()) << "style=" << raw;
    }

    const auto dark = parseThemeMode("DARK ");
    ASSERT_TRUE(dark.has_value());
    EXPECT_EQ(*dark, ThemeMode::Dark);

    const auto light = parseThemeMode("\tLight\n");
    ASSERT_TRUE(light.has_value());
    EXPECT_EQ(*light, ThemeMode::Light);

    for (const char* raw : {"", "  ", "sepia", "darker", "lightt"}) {
        EXPECT_FALSE(parseThemeMode(raw).has_value()) << "mode=" << raw;
    }
}

TEST(ThemeSpecTest, ResolveStoredThemeTruthTable) {
    struct ResolveCase {
        const char* style;
        const char* mode;
        std::optional<int> legacy;
        UiTheme expected;
    };

    // New keys win; missing/invalid style falls back to Concert; missing/invalid
    // mode falls back to the legacy brightness (1 = Light) and finally Dark.
    const ResolveCase cases[] = {
        // Both new keys present.
        {"concert", "dark", std::nullopt, UiTheme::ConcertDark},
        {"concert", "light", 0, UiTheme::ConcertLight},
        {"industrial", "dark", 1, UiTheme::IndustrialDark},
        {"industrial", "light", 0, UiTheme::IndustrialLight},
        {"industrial", "light", 99, UiTheme::IndustrialLight},
        // Style present, mode absent/invalid.
        {"industrial", nullptr, std::nullopt, UiTheme::IndustrialDark},
        {"industrial", nullptr, 0, UiTheme::IndustrialDark},
        {"industrial", nullptr, 1, UiTheme::IndustrialLight},
        {"industrial", nullptr, 2, UiTheme::IndustrialDark},
        {"industrial", nullptr, -1, UiTheme::IndustrialDark},
        {"industrial", "sepia", std::nullopt, UiTheme::IndustrialDark},
        {"industrial", "sepia", 0, UiTheme::IndustrialDark},
        {"industrial", "sepia", 1, UiTheme::IndustrialLight},
        {"industrial", "", 1, UiTheme::IndustrialLight},
        {"concert", nullptr, std::nullopt, UiTheme::ConcertDark},
        {"concert", nullptr, 0, UiTheme::ConcertDark},
        {"concert", nullptr, 1, UiTheme::ConcertLight},
        {"concert", "sepia", std::nullopt, UiTheme::ConcertDark},
        // Mode present, style absent/invalid.
        {nullptr, "light", std::nullopt, UiTheme::ConcertLight},
        {nullptr, "dark", 1, UiTheme::ConcertDark},
        {nullptr, "light", 0, UiTheme::ConcertLight},
        {nullptr, "light", 2, UiTheme::ConcertLight},
        {nullptr, "light", -1, UiTheme::ConcertLight},
        {nullptr, "dark", std::nullopt, UiTheme::ConcertDark},
        {"neon", "light", std::nullopt, UiTheme::ConcertLight},
        {"neon", "dark", 1, UiTheme::ConcertDark},
        {"neon", nullptr, 1, UiTheme::ConcertLight},
        {"neon", "sepia", 1, UiTheme::ConcertLight},
        {"neon", "", std::nullopt, UiTheme::ConcertDark},
        {"", "dark", std::nullopt, UiTheme::ConcertDark},
        {" ", "light", 1, UiTheme::ConcertLight},
        // Only the legacy theme int is present.
        {nullptr, nullptr, std::nullopt, UiTheme::ConcertDark},
        {nullptr, nullptr, 0, UiTheme::ConcertDark},
        {nullptr, nullptr, 1, UiTheme::ConcertLight},
        {nullptr, nullptr, 2, UiTheme::ConcertDark},
        {nullptr, nullptr, 3, UiTheme::ConcertDark},
        {nullptr, nullptr, -1, UiTheme::ConcertDark},
        {nullptr, nullptr, 99, UiTheme::ConcertDark},
        // Case/whitespace tolerance on the new keys.
        {" Concert ", " Light ", std::nullopt, UiTheme::ConcertLight},
        {"INDUSTRIAL", "DARK", 1, UiTheme::IndustrialDark},
        {"industrial", " light ", 0, UiTheme::IndustrialLight},
    };

    for (const auto& testCase : cases) {
        std::string trace = "style=";
        trace += testCase.style != nullptr ? testCase.style : "<absent>";
        trace += " mode=";
        trace += testCase.mode != nullptr ? testCase.mode : "<absent>";
        trace += " legacy=";
        trace += testCase.legacy.has_value() ? std::to_string(*testCase.legacy) : "<absent>";
        SCOPED_TRACE(trace);

        const UiTheme actual = resolveTheme(testCase.style, testCase.mode, testCase.legacy);
        EXPECT_EQ(actual, testCase.expected);
        EXPECT_LT(static_cast<std::size_t>(actual), kThemeCount);
    }
}

TEST(ThemeSpecTest, WithDangerAccentFallsBackToAccentWhenDisabled) {
    for (UiTheme id : kAllThemes) {
        SCOPED_TRACE(std::string(themeKey(id)));
        const ThemeSpecData& base = rawSpecById(id);
        EXPECT_EQ(base.id, id);

        const ThemeSpecData enabled = withDangerAccent(base, true);
        EXPECT_EQ(enabled.danger, base.danger);
        EXPECT_EQ(enabled.dangerFg, base.dangerFg);
        EXPECT_EQ(enabled.accentBg, base.accentBg);
        EXPECT_EQ(enabled.accentFg, base.accentFg);

        const ThemeSpecData disabled = withDangerAccent(base, false);
        EXPECT_EQ(disabled.danger, base.accentBg);
        EXPECT_EQ(disabled.dangerFg, base.accentFg);
        EXPECT_EQ(disabled.danger, disabled.accentBg);
        EXPECT_EQ(disabled.dangerFg, disabled.accentFg);
        EXPECT_EQ(disabled.accentBg, base.accentBg);
        EXPECT_EQ(disabled.accentFg, base.accentFg);
        EXPECT_NE(base.danger, base.accentBg);
    }
}

TEST(ThemeSpecTest, SemanticTokenPairsMeetContrastThresholds) {
    // Validate the WCAG helper itself before using it for token policy.
    EXPECT_NEAR(contrastRatio(hex(0x000000), hex(0xFFFFFF)), 21.0, 0.05);
    EXPECT_NEAR(contrastRatio(hex(0x336699), hex(0x336699)), 1.0, 1e-9);

    struct ContrastPair {
        const char* label;
        Rgba ThemeSpecData::*foreground;
        Rgba ThemeSpecData::*background;
        double minimum;
    };

    const ContrastPair pairs[] = {
        // Text and labels: 4.5 minimum.
        {"textPrimary on bgCanvas", &ThemeSpecData::textPrimary, &ThemeSpecData::bgCanvas, 4.5},
        {"textPrimary on bgSurface", &ThemeSpecData::textPrimary, &ThemeSpecData::bgSurface, 4.5},
        {"textPrimary on bgElevated", &ThemeSpecData::textPrimary, &ThemeSpecData::bgElevated, 4.5},
        {"textPrimary on staffBg", &ThemeSpecData::textPrimary, &ThemeSpecData::staffBg, 4.5},
        {"textSecondary on bgCanvas", &ThemeSpecData::textSecondary, &ThemeSpecData::bgCanvas, 4.5},
        {"textSecondary on bgSurface", &ThemeSpecData::textSecondary, &ThemeSpecData::bgSurface, 4.5},
        {"textSecondary on bgElevated", &ThemeSpecData::textSecondary, &ThemeSpecData::bgElevated, 4.5},
        {"textSecondary on staffBg", &ThemeSpecData::textSecondary, &ThemeSpecData::staffBg, 4.5},
        {"textMuted on bgCanvas", &ThemeSpecData::textMuted, &ThemeSpecData::bgCanvas, 4.5},
        {"textMuted on bgSurface", &ThemeSpecData::textMuted, &ThemeSpecData::bgSurface, 4.5},
        {"textMuted on bgElevated", &ThemeSpecData::textMuted, &ThemeSpecData::bgElevated, 4.5},
        {"textMuted on staffBg", &ThemeSpecData::textMuted, &ThemeSpecData::staffBg, 4.5},
        {"accentFg on accentBg", &ThemeSpecData::accentFg, &ThemeSpecData::accentBg, 4.5},
        // accentBg doubles as inverted text (links, stars, chord symbol, selected chips).
        {"accentBg on bgCanvas", &ThemeSpecData::accentBg, &ThemeSpecData::bgCanvas, 4.5},
        {"accentBg on bgSurface", &ThemeSpecData::accentBg, &ThemeSpecData::bgSurface, 4.5},
        {"accentBg on bgElevated", &ThemeSpecData::accentBg, &ThemeSpecData::bgElevated, 4.5},
        {"accentBg on bgControl", &ThemeSpecData::accentBg, &ThemeSpecData::bgControl, 4.5},
        {"danger on bgCanvas", &ThemeSpecData::danger, &ThemeSpecData::bgCanvas, 4.5},
        {"danger on bgSurface", &ThemeSpecData::danger, &ThemeSpecData::bgSurface, 4.5},
        {"danger on staffBg", &ThemeSpecData::danger, &ThemeSpecData::staffBg, 4.5},
        {"dangerFg on danger", &ThemeSpecData::dangerFg, &ThemeSpecData::danger, 4.5},
        {"waterfallNoteText on handLeft",
         &ThemeSpecData::waterfallNoteText, &ThemeSpecData::handLeft, 4.5},
        {"waterfallNoteText on handRight",
         &ThemeSpecData::waterfallNoteText, &ThemeSpecData::handRight, 4.5},
        {"waterfallNoteText on notePlayback",
         &ThemeSpecData::waterfallNoteText, &ThemeSpecData::notePlayback, 4.5},
        {"waterfallNoteText on accentBg",
         &ThemeSpecData::waterfallNoteText, &ThemeSpecData::accentBg, 4.5},
        {"keyLabel on keyWhiteTop", &ThemeSpecData::keyLabel, &ThemeSpecData::keyWhiteTop, 4.5},
        {"keyLabel on keyWhiteBottom", &ThemeSpecData::keyLabel, &ThemeSpecData::keyWhiteBottom, 4.5},
        {"keyCapText on keyCapBg", &ThemeSpecData::keyCapText, &ThemeSpecData::keyCapBg, 4.5},
        // Graphics and note marks: 3.0 minimum.
        {"handLeft on waterfallBg", &ThemeSpecData::handLeft, &ThemeSpecData::waterfallBg, 3.0},
        {"handLeft on staffBg", &ThemeSpecData::handLeft, &ThemeSpecData::staffBg, 3.0},
        {"handRight on waterfallBg", &ThemeSpecData::handRight, &ThemeSpecData::waterfallBg, 3.0},
        {"handRight on staffBg", &ThemeSpecData::handRight, &ThemeSpecData::staffBg, 3.0},
        {"staffLine on staffBg", &ThemeSpecData::staffLine, &ThemeSpecData::staffBg, 3.0},
        {"staffClef on staffBg", &ThemeSpecData::staffClef, &ThemeSpecData::staffBg, 3.0},
        {"middleC on keyWhiteTop", &ThemeSpecData::middleC, &ThemeSpecData::keyWhiteTop, 3.0},
    };

    for (UiTheme id : kAllThemes) {
        SCOPED_TRACE(std::string(themeKey(id)));
        const ThemeSpecData& theme = rawSpecById(id);
        for (const auto& pair : pairs) {
            const double ratio = contrastRatio(theme.*pair.foreground, theme.*pair.background);
            EXPECT_GE(ratio, pair.minimum)
                << pair.label << " ratio=" << ratio << " required=" << pair.minimum;
        }
    }
}

TEST(ThemeSpecTest, IndustrialOpaqueTokensAreNeutralExceptDanger) {
    struct ColorField {
        const char* name;
        Rgba ThemeSpecData::*member;
    };

    const ColorField fields[] = {
        {"bgCanvas", &ThemeSpecData::bgCanvas},
        {"bgSurface", &ThemeSpecData::bgSurface},
        {"bgElevated", &ThemeSpecData::bgElevated},
        {"bgControl", &ThemeSpecData::bgControl},
        {"bgControlHover", &ThemeSpecData::bgControlHover},
        {"bgControlPressed", &ThemeSpecData::bgControlPressed},
        {"bgOverlayDim", &ThemeSpecData::bgOverlayDim},
        {"textPrimary", &ThemeSpecData::textPrimary},
        {"textSecondary", &ThemeSpecData::textSecondary},
        {"textMuted", &ThemeSpecData::textMuted},
        {"borderHairline", &ThemeSpecData::borderHairline},
        {"borderStrong", &ThemeSpecData::borderStrong},
        {"gridLine", &ThemeSpecData::gridLine},
        {"accentBg", &ThemeSpecData::accentBg},
        {"accentFg", &ThemeSpecData::accentFg},
        {"accentSoft", &ThemeSpecData::accentSoft},
        {"danger", &ThemeSpecData::danger},
        {"dangerFg", &ThemeSpecData::dangerFg},
        {"handLeft", &ThemeSpecData::handLeft},
        {"handRight", &ThemeSpecData::handRight},
        {"notePlayback", &ThemeSpecData::notePlayback},
        {"scaleHint", &ThemeSpecData::scaleHint},
        {"waterfallBg", &ThemeSpecData::waterfallBg},
        {"waterfallLane", &ThemeSpecData::waterfallLane},
        {"waterfallNoteText", &ThemeSpecData::waterfallNoteText},
        {"staffBg", &ThemeSpecData::staffBg},
        {"staffLine", &ThemeSpecData::staffLine},
        {"staffClef", &ThemeSpecData::staffClef},
        {"keyWhiteTop", &ThemeSpecData::keyWhiteTop},
        {"keyWhiteBottom", &ThemeSpecData::keyWhiteBottom},
        {"keyWhiteBorder", &ThemeSpecData::keyWhiteBorder},
        {"keyWhiteLip", &ThemeSpecData::keyWhiteLip},
        {"keyBlackTop", &ThemeSpecData::keyBlackTop},
        {"keyBlackBottom", &ThemeSpecData::keyBlackBottom},
        {"keyLabel", &ThemeSpecData::keyLabel},
        {"keyFelt", &ThemeSpecData::keyFelt},
        {"middleC", &ThemeSpecData::middleC},
        {"keyCapBg", &ThemeSpecData::keyCapBg},
        {"keyCapText", &ThemeSpecData::keyCapText},
    };

    EXPECT_EQ(maxChannelDelta(hex(0xFF0000)), 255);
    EXPECT_EQ(maxChannelDelta(hex(0x808080)), 0);

    for (UiTheme id : {UiTheme::IndustrialDark, UiTheme::IndustrialLight}) {
        SCOPED_TRACE(std::string(themeKey(id)));
        const ThemeSpecData& theme = rawSpecById(id);
        EXPECT_EQ(theme.id, id);
        EXPECT_EQ(theme.style, ThemeStyle::Industrial);

        for (const auto& field : fields) {
            if (field.member == &ThemeSpecData::danger) continue;
            const Rgba color = theme.*field.member;
            if (color.a != 255) continue;
            EXPECT_LE(maxChannelDelta(color), 24)
                << field.name << " is not neutral in the Industrial style";
        }

        // The single warning red is deliberately the only saturated opaque token.
        EXPECT_GT(maxChannelDelta(theme.danger), 24);
    }
}

TEST(ThemeSpecTest, GeometryAndFlagsFollowStyleContract) {
    for (UiTheme id : kAllThemes) {
        SCOPED_TRACE(std::string(themeKey(id)));
        const ThemeSpecData& theme = rawSpecById(id);

        EXPECT_EQ(theme.id, id);
        EXPECT_EQ(theme.isDark, theme.mode == ThemeMode::Dark);
        EXPECT_EQ(theme.borderWidth, 1);

        if (theme.style == ThemeStyle::Concert) {
            EXPECT_EQ(theme.radiusControl, 5);
            EXPECT_EQ(theme.radiusPanel, 6);
            EXPECT_EQ(theme.radiusKey, 2);
            EXPECT_EQ(theme.chamferSize, 0);
            EXPECT_FALSE(theme.showGridOverlay);
            EXPECT_FALSE(theme.showCornerBrackets);
            EXPECT_FALSE(theme.useMonoReadouts);
            EXPECT_FALSE(theme.sharpWaterfallNotes);
            EXPECT_TRUE(theme.showWaterfallLaneGuides);
            EXPECT_TRUE(theme.showWaterfallBursts);
        } else {
            EXPECT_EQ(theme.style, ThemeStyle::Industrial);
            EXPECT_EQ(theme.radiusControl, 0);
            EXPECT_EQ(theme.radiusPanel, 2);
            EXPECT_EQ(theme.radiusKey, 0);
            EXPECT_EQ(theme.chamferSize, 10);
            EXPECT_TRUE(theme.showGridOverlay);
            EXPECT_TRUE(theme.showCornerBrackets);
            EXPECT_TRUE(theme.useMonoReadouts);
            EXPECT_TRUE(theme.sharpWaterfallNotes);
            EXPECT_FALSE(theme.showWaterfallLaneGuides);
            EXPECT_FALSE(theme.showWaterfallBursts);
        }

        // Decoration switches are driven by the style, not the brightness.
        const bool industrial = theme.style == ThemeStyle::Industrial;
        EXPECT_EQ(theme.showGridOverlay, industrial);
        EXPECT_EQ(theme.showCornerBrackets, industrial);
        EXPECT_EQ(theme.useMonoReadouts, industrial);
        EXPECT_EQ(theme.sharpWaterfallNotes, industrial);
        EXPECT_EQ(theme.showWaterfallLaneGuides, !industrial);
        EXPECT_EQ(theme.showWaterfallBursts, !industrial);
    }
}
