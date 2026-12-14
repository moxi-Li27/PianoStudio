#include "theme_spec.h"
#include "theme_tokens.h"

#include <gtest/gtest.h>

#include <QColor>
#include <QPalette>
#include <QString>

#include <array>
#include <cstddef>
#include <string>

using namespace piano::qtui;

namespace {

constexpr std::array<UiTheme, kThemeCount> kAllThemes = {
    UiTheme::ConcertDark,
    UiTheme::ConcertLight,
    UiTheme::IndustrialDark,
    UiTheme::IndustrialLight,
};

// Look up the raw table entry by its stable ID so the Qt runtime view is
// compared against the semantic source rather than against itself.
const ThemeSpecData& rawSpecById(UiTheme id) {
    for (const auto& data : kThemeSpecs) {
        if (data.id == id) return data;
    }
    ADD_FAILURE() << "missing raw ThemeSpecData for theme id " << static_cast<int>(id);
    return kThemeSpecs[0];
}

QColor qcolor(Rgba c) {
    return QColor(c.r, c.g, c.b, c.a);
}

// Mirrors theme_tokens.cpp cssColor() for opaque tokens (all tokens asserted
// below are opaque, so the stylesheet uses QColor::HexRgb).
QString cssHex(Rgba c) {
    return qcolor(c).name(QColor::HexRgb);
}

// QColor comparison with a readable field label on failure.
#define EXPECT_QCOLOR_EQ(actual, expected) \
    EXPECT_EQ((actual).rgba(), qcolor(expected).rgba()) << #actual

class ThemeQtTest : public ::testing::Test {
protected:
    // The single-red runtime switch is process-global; always start and end
    // every test with the default (enabled) state.
    void SetUp() override { setDangerAccentEnabled(true); }
    void TearDown() override { setDangerAccentEnabled(true); }
};

} // namespace

TEST_F(ThemeQtTest, RuntimeSpecMatchesRawSpecForEveryTheme) {
    for (UiTheme id : kAllThemes) {
        SCOPED_TRACE(std::string(themeKey(id)));
        const ThemeSpecData& raw = rawSpecById(id);
        const ThemeSpec& spec = themeSpec(id);

        EXPECT_EQ(spec.id, id);
        EXPECT_EQ(spec.style, raw.style);
        EXPECT_EQ(spec.mode, raw.mode);
        EXPECT_EQ(spec.isDark, raw.isDark);

        EXPECT_QCOLOR_EQ(spec.bgCanvas, raw.bgCanvas);
        EXPECT_QCOLOR_EQ(spec.bgSurface, raw.bgSurface);
        EXPECT_QCOLOR_EQ(spec.bgElevated, raw.bgElevated);
        EXPECT_QCOLOR_EQ(spec.bgControl, raw.bgControl);
        EXPECT_QCOLOR_EQ(spec.bgControlHover, raw.bgControlHover);
        EXPECT_QCOLOR_EQ(spec.bgControlPressed, raw.bgControlPressed);
        EXPECT_QCOLOR_EQ(spec.bgOverlayDim, raw.bgOverlayDim);

        EXPECT_QCOLOR_EQ(spec.textPrimary, raw.textPrimary);
        EXPECT_QCOLOR_EQ(spec.textSecondary, raw.textSecondary);
        EXPECT_QCOLOR_EQ(spec.textMuted, raw.textMuted);

        EXPECT_QCOLOR_EQ(spec.borderHairline, raw.borderHairline);
        EXPECT_QCOLOR_EQ(spec.borderStrong, raw.borderStrong);
        EXPECT_QCOLOR_EQ(spec.gridLine, raw.gridLine);

        EXPECT_QCOLOR_EQ(spec.accentBg, raw.accentBg);
        EXPECT_QCOLOR_EQ(spec.accentFg, raw.accentFg);
        EXPECT_QCOLOR_EQ(spec.accentSoft, raw.accentSoft);

        EXPECT_QCOLOR_EQ(spec.danger, raw.danger);
        EXPECT_QCOLOR_EQ(spec.dangerFg, raw.dangerFg);

        EXPECT_QCOLOR_EQ(spec.handLeft, raw.handLeft);
        EXPECT_QCOLOR_EQ(spec.handRight, raw.handRight);
        EXPECT_QCOLOR_EQ(spec.notePlayback, raw.notePlayback);
        EXPECT_QCOLOR_EQ(spec.scaleHint, raw.scaleHint);
        EXPECT_QCOLOR_EQ(spec.waterfallBg, raw.waterfallBg);
        EXPECT_QCOLOR_EQ(spec.waterfallLane, raw.waterfallLane);
        EXPECT_QCOLOR_EQ(spec.waterfallNoteText, raw.waterfallNoteText);

        EXPECT_QCOLOR_EQ(spec.staffBg, raw.staffBg);
        EXPECT_QCOLOR_EQ(spec.staffLine, raw.staffLine);
        EXPECT_QCOLOR_EQ(spec.staffClef, raw.staffClef);

        EXPECT_QCOLOR_EQ(spec.keyWhiteTop, raw.keyWhiteTop);
        EXPECT_QCOLOR_EQ(spec.keyWhiteBottom, raw.keyWhiteBottom);
        EXPECT_QCOLOR_EQ(spec.keyWhiteBorder, raw.keyWhiteBorder);
        EXPECT_QCOLOR_EQ(spec.keyWhiteLip, raw.keyWhiteLip);
        EXPECT_QCOLOR_EQ(spec.keyBlackTop, raw.keyBlackTop);
        EXPECT_QCOLOR_EQ(spec.keyBlackBottom, raw.keyBlackBottom);
        EXPECT_QCOLOR_EQ(spec.keyLabel, raw.keyLabel);
        EXPECT_QCOLOR_EQ(spec.keyFelt, raw.keyFelt);
        EXPECT_QCOLOR_EQ(spec.middleC, raw.middleC);
        EXPECT_QCOLOR_EQ(spec.keyCapBg, raw.keyCapBg);
        EXPECT_QCOLOR_EQ(spec.keyCapText, raw.keyCapText);

        EXPECT_EQ(spec.radiusControl, raw.radiusControl);
        EXPECT_EQ(spec.radiusPanel, raw.radiusPanel);
        EXPECT_EQ(spec.radiusKey, raw.radiusKey);
        EXPECT_EQ(spec.chamferSize, raw.chamferSize);
        EXPECT_EQ(spec.borderWidth, raw.borderWidth);

        EXPECT_EQ(spec.showGridOverlay, raw.showGridOverlay);
        EXPECT_EQ(spec.showCornerBrackets, raw.showCornerBrackets);
        EXPECT_EQ(spec.useMonoReadouts, raw.useMonoReadouts);
        EXPECT_EQ(spec.sharpWaterfallNotes, raw.sharpWaterfallNotes);
        EXPECT_EQ(spec.showWaterfallLaneGuides, raw.showWaterfallLaneGuides);
        EXPECT_EQ(spec.showWaterfallBursts, raw.showWaterfallBursts);
    }
}

TEST_F(ThemeQtTest, AllFourThemesResolveToDistinctPalettes) {
    for (std::size_t i = 0; i < kThemeCount; ++i) {
        for (std::size_t j = i + 1; j < kThemeCount; ++j) {
            const UiTheme a = kAllThemes[i];
            const UiTheme b = kAllThemes[j];
            SCOPED_TRACE(std::string(themeKey(a)) + " vs " + themeKey(b));
            EXPECT_NE(themeSpec(a).bgCanvas.rgba(), themeSpec(b).bgCanvas.rgba());
            EXPECT_NE(themeSpec(a).accentBg.rgba(), themeSpec(b).accentBg.rgba());
        }
    }
}

TEST_F(ThemeQtTest, DangerAccentSwitchFallsBackToAccentTokens) {
    for (UiTheme id : kAllThemes) {
        SCOPED_TRACE(std::string(themeKey(id)));
        const ThemeSpecData& raw = rawSpecById(id);

        ASSERT_TRUE(dangerAccentEnabled());
        EXPECT_QCOLOR_EQ(themeSpec(id).danger, raw.danger);
        EXPECT_QCOLOR_EQ(themeSpec(id).dangerFg, raw.dangerFg);
        EXPECT_NE(raw.danger, raw.accentBg);

        setDangerAccentEnabled(false);
        EXPECT_FALSE(dangerAccentEnabled());

        const ThemeSpec& off = themeSpec(id);
        EXPECT_QCOLOR_EQ(off.danger, raw.accentBg);
        EXPECT_QCOLOR_EQ(off.dangerFg, raw.accentFg);
        EXPECT_EQ(off.danger.rgba(), off.accentBg.rgba());
        EXPECT_EQ(off.dangerFg.rgba(), off.accentFg.rgba());
        EXPECT_QCOLOR_EQ(off.bgCanvas, raw.bgCanvas);
        EXPECT_QCOLOR_EQ(off.accentBg, raw.accentBg);

        // The stylesheet is generated from the runtime (disabled) spec, so the
        // raw warning red must not leak into it while the switch is off.
        const QString qss = buildGlobalStyleSheet(id);
        EXPECT_FALSE(qss.contains(cssHex(raw.danger), Qt::CaseInsensitive));
        EXPECT_TRUE(qss.contains(cssHex(raw.accentBg), Qt::CaseInsensitive));

        setDangerAccentEnabled(true);
        EXPECT_TRUE(dangerAccentEnabled());
        EXPECT_QCOLOR_EQ(themeSpec(id).danger, raw.danger);
        EXPECT_QCOLOR_EQ(themeSpec(id).dangerFg, raw.dangerFg);
    }
}

TEST_F(ThemeQtTest, GlobalStyleSheetIsSubstitutedAndCoversExpectedSelectors) {
    for (UiTheme id : kAllThemes) {
        SCOPED_TRACE(std::string(themeKey(id)));
        const ThemeSpecData& raw = rawSpecById(id);
        const QString qss = buildGlobalStyleSheet(id);

        // Every {{token}} placeholder must be replaced (including readoutRule).
        EXPECT_FALSE(qss.contains("{{"));
        EXPECT_FALSE(qss.contains("}}"));
        EXPECT_FALSE(qss.contains("{{bgCanvas}}"));

        // Widgets used by drawers, menus, lists, progress and tooltips.
        for (const char* selector : {"QToolTip", "QProgressBar", "QListWidget", "QMenu", "QDialog"}) {
            EXPECT_TRUE(qss.contains(QString::fromLatin1(selector))) << selector;
        }

        // Each theme's stylesheet must carry its own tokens, not a fixed palette.
        EXPECT_TRUE(qss.contains(cssHex(raw.bgCanvas), Qt::CaseInsensitive));
        EXPECT_TRUE(qss.contains(cssHex(raw.accentBg), Qt::CaseInsensitive));
        EXPECT_TRUE(qss.contains(cssHex(raw.danger), Qt::CaseInsensitive));
        EXPECT_TRUE(qss.contains(cssHex(raw.textPrimary), Qt::CaseInsensitive));

        // The old warm-gold palette must not leak into the new themes.
        EXPECT_FALSE(qss.contains("#C9A45C", Qt::CaseInsensitive));
        EXPECT_FALSE(qss.contains("#9A742E", Qt::CaseInsensitive));
    }
}

TEST_F(ThemeQtTest, ApplicationPaletteUsesResolvedThemeTokens) {
    for (UiTheme id : kAllThemes) {
        SCOPED_TRACE(std::string(themeKey(id)));
        const ThemeSpecData& raw = rawSpecById(id);
        const QPalette pal = buildApplicationPalette(id);

        EXPECT_QCOLOR_EQ(pal.color(QPalette::Window), raw.bgCanvas);
        EXPECT_QCOLOR_EQ(pal.color(QPalette::WindowText), raw.textPrimary);
        EXPECT_QCOLOR_EQ(pal.color(QPalette::Base), raw.bgSurface);
        EXPECT_QCOLOR_EQ(pal.color(QPalette::AlternateBase), raw.bgElevated);
        EXPECT_QCOLOR_EQ(pal.color(QPalette::Text), raw.textPrimary);
        EXPECT_QCOLOR_EQ(pal.color(QPalette::Button), raw.bgControl);
        EXPECT_QCOLOR_EQ(pal.color(QPalette::ButtonText), raw.textPrimary);
        EXPECT_QCOLOR_EQ(pal.color(QPalette::Highlight), raw.accentBg);
        EXPECT_QCOLOR_EQ(pal.color(QPalette::HighlightedText), raw.accentFg);
        EXPECT_QCOLOR_EQ(pal.color(QPalette::ToolTipBase), raw.bgElevated);
        EXPECT_QCOLOR_EQ(pal.color(QPalette::ToolTipText), raw.textPrimary);
        EXPECT_QCOLOR_EQ(pal.color(QPalette::Link), raw.accentBg);
        EXPECT_QCOLOR_EQ(pal.color(QPalette::LinkVisited), raw.accentBg);
        EXPECT_QCOLOR_EQ(pal.color(QPalette::PlaceholderText), raw.textMuted);

        EXPECT_QCOLOR_EQ(pal.color(QPalette::Disabled, QPalette::Text), raw.textMuted);
        EXPECT_QCOLOR_EQ(pal.color(QPalette::Disabled, QPalette::ButtonText), raw.textMuted);
        EXPECT_QCOLOR_EQ(pal.color(QPalette::Disabled, QPalette::WindowText), raw.textMuted);
        EXPECT_QCOLOR_EQ(pal.color(QPalette::Disabled, QPalette::Base), raw.bgSurface);
        EXPECT_QCOLOR_EQ(pal.color(QPalette::Disabled, QPalette::Button), raw.bgControl);
    }
}
