#pragma once

#include "theme_spec.h"

#include <QColor>
#include <QPalette>
#include <QString>

namespace piano::qtui {

// Qt runtime view of a ThemeSpecData entry.  Instances are cached in
// theme_tokens.cpp and never rebuilt inside paintEvent.
struct ThemeSpec {
    UiTheme id;
    ThemeStyle style;
    ThemeMode mode;
    bool isDark;

    QColor bgCanvas;
    QColor bgSurface;
    QColor bgElevated;
    QColor bgControl;
    QColor bgControlHover;
    QColor bgControlPressed;
    QColor bgOverlayDim;

    QColor textPrimary;
    QColor textSecondary;
    QColor textMuted;

    QColor borderHairline;
    QColor borderStrong;
    QColor gridLine;

    QColor accentBg;
    QColor accentFg;
    QColor accentSoft;

    QColor danger;
    QColor dangerFg;

    QColor handLeft;
    QColor handRight;
    QColor notePlayback;
    QColor scaleHint;
    QColor waterfallBg;
    QColor waterfallLane;
    QColor waterfallNoteText;

    QColor staffBg;
    QColor staffLine;
    QColor staffClef;

    QColor keyWhiteTop;
    QColor keyWhiteBottom;
    QColor keyWhiteBorder;
    QColor keyWhiteLip;
    QColor keyBlackTop;
    QColor keyBlackBottom;
    QColor keyLabel;
    QColor keyFelt;
    QColor middleC;
    QColor keyCapBg;
    QColor keyCapText;

    int radiusControl;
    int radiusPanel;
    int radiusKey;
    int chamferSize;
    int borderWidth;

    bool showGridOverlay;
    bool showCornerBrackets;
    bool useMonoReadouts;
    bool sharpWaterfallNotes;
    bool showWaterfallLaneGuides;
    bool showWaterfallBursts;
};

// Returns the cached, danger-switch-resolved runtime spec.
const ThemeSpec& themeSpec(UiTheme id);

// Runtime single-red switch.  The raw table always stores the warning red;
// when disabled, danger resolves to accentBg / dangerFg to accentFg.
void setDangerAccentEnabled(bool enabled);
bool dangerAccentEnabled();

QString buildGlobalStyleSheet(UiTheme id);
QPalette buildApplicationPalette(UiTheme id);

} // namespace piano::qtui
