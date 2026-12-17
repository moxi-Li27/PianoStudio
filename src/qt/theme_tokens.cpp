#include "theme_tokens.h"

#include <array>
#include <atomic>

namespace piano::qtui {

namespace {

std::atomic_bool gDangerAccentEnabled{ true };

QColor toColor(Rgba c) {
    return QColor(c.r, c.g, c.b, c.a);
}

ThemeSpec makeSpec(const ThemeSpecData& data, bool dangerAccent) {
    const ThemeSpecData& d = withDangerAccent(data, dangerAccent);
    ThemeSpec s{};
    s.id = d.id;
    s.style = d.style;
    s.mode = d.mode;
    s.isDark = d.isDark;

    s.bgCanvas = toColor(d.bgCanvas);
    s.bgSurface = toColor(d.bgSurface);
    s.bgElevated = toColor(d.bgElevated);
    s.bgControl = toColor(d.bgControl);
    s.bgControlHover = toColor(d.bgControlHover);
    s.bgControlPressed = toColor(d.bgControlPressed);
    s.bgOverlayDim = toColor(d.bgOverlayDim);

    s.textPrimary = toColor(d.textPrimary);
    s.textSecondary = toColor(d.textSecondary);
    s.textMuted = toColor(d.textMuted);

    s.borderHairline = toColor(d.borderHairline);
    s.borderStrong = toColor(d.borderStrong);
    s.gridLine = toColor(d.gridLine);

    s.accentBg = toColor(d.accentBg);
    s.accentFg = toColor(d.accentFg);
    s.accentSoft = toColor(d.accentSoft);

    s.danger = toColor(d.danger);
    s.dangerFg = toColor(d.dangerFg);

    s.handLeft = toColor(d.handLeft);
    s.handRight = toColor(d.handRight);
    s.notePlayback = toColor(d.notePlayback);
    s.scaleHint = toColor(d.scaleHint);
    s.waterfallBg = toColor(d.waterfallBg);
    s.waterfallLane = toColor(d.waterfallLane);
    s.waterfallNoteText = toColor(d.waterfallNoteText);

    s.staffBg = toColor(d.staffBg);
    s.staffLine = toColor(d.staffLine);
    s.staffClef = toColor(d.staffClef);

    s.keyWhiteTop = toColor(d.keyWhiteTop);
    s.keyWhiteBottom = toColor(d.keyWhiteBottom);
    s.keyWhiteBorder = toColor(d.keyWhiteBorder);
    s.keyWhiteLip = toColor(d.keyWhiteLip);
    s.keyBlackTop = toColor(d.keyBlackTop);
    s.keyBlackBottom = toColor(d.keyBlackBottom);
    s.keyLabel = toColor(d.keyLabel);
    s.keyFelt = toColor(d.keyFelt);
    s.middleC = toColor(d.middleC);
    s.keyCapBg = toColor(d.keyCapBg);
    s.keyCapText = toColor(d.keyCapText);

    s.radiusControl = d.radiusControl;
    s.radiusPanel = d.radiusPanel;
    s.radiusKey = d.radiusKey;
    s.chamferSize = d.chamferSize;
    s.borderWidth = d.borderWidth;

    s.showGridOverlay = d.showGridOverlay;
    s.showCornerBrackets = d.showCornerBrackets;
    s.useMonoReadouts = d.useMonoReadouts;
    s.sharpWaterfallNotes = d.sharpWaterfallNotes;
    s.showWaterfallLaneGuides = d.showWaterfallLaneGuides;
    s.showWaterfallBursts = d.showWaterfallBursts;
    return s;
}

const std::array<ThemeSpec, kThemeCount * 2>& runtimeSpecs() {
    static const std::array<ThemeSpec, kThemeCount * 2> specs = [] {
        std::array<ThemeSpec, kThemeCount * 2> out{};
        for (std::size_t i = 0; i < kThemeCount; ++i) {
            out[i] = makeSpec(kThemeSpecs[i], true);
            out[i + kThemeCount] = makeSpec(kThemeSpecs[i], false);
        }
        return out;
    }();
    return specs;
}

QString cssColor(const QColor& color) {
    if (color.alpha() == 255) return color.name(QColor::HexRgb);
    return QStringLiteral("rgba(%1,%2,%3,%4)")
        .arg(color.red()).arg(color.green()).arg(color.blue()).arg(color.alpha());
}

QString styleSheetTemplate() {
    return QStringLiteral(R"QSS(
QMainWindow, QDialog, QWidget#CentralRoot {
    background-color: {{bgCanvas}};
    color: {{textPrimary}};
    font-family: "Microsoft YaHei UI", "Segoe UI", sans-serif;
    font-size: 13px;
}
QWidget#TopHeaderBar {
    background-color: {{bgSurface}};
    border-bottom: 1px solid {{borderHairline}};
}
QFrame#ModeSegment, QFrame#ViewSegment, QFrame#SpeedCapsule, QFrame#MetroCapsule {
    background-color: {{bgControl}};
    border: 1px solid {{borderHairline}};
    border-radius: {{radiusControl}}px;
}
QPushButton[seg="true"] {
    background-color: transparent;
    border: none;
    border-radius: {{radiusControl}}px;
    color: {{textSecondary}};
    padding: 3px 9px;
    font-size: 12px;
    font-weight: 600;
}
QPushButton[seg="true"]:hover {
    color: {{textPrimary}};
    background-color: {{bgControlHover}};
}
QPushButton[seg="true"][active="true"] {
    color: {{accentFg}};
    background-color: {{accentBg}};
}
QPushButton[iconBtn="true"] {
    padding: 3px 7px;
    min-width: 28px;
    font-size: 13px;
}
QPushButton#KeyboardHandleBtn {
    background-color: {{bgSurface}};
    color: {{textSecondary}};
    border: 1px solid {{borderHairline}};
    border-bottom: none;
    border-top-left-radius: {{radiusControl}}px;
    border-top-right-radius: {{radiusControl}}px;
    border-bottom-left-radius: 0px;
    border-bottom-right-radius: 0px;
    padding: 1px 14px;
    font-size: 11px;
    font-weight: 600;
}
QPushButton#KeyboardHandleBtn:hover {
    color: {{accentBg}};
    border-color: {{accentBg}};
}
QFrame[card="true"] {
    background-color: {{bgElevated}};
    border: 1px solid {{borderHairline}};
    border-radius: {{radiusPanel}}px;
}
QFrame[card="true"][selected="true"] {
    border: 2px solid {{accentBg}};
}
QFrame#OverlayDrawerHeader {
    background: transparent;
    border-bottom: 1px solid {{borderHairline}};
}
QLabel#OverlayDrawerTitle {
    color: {{textPrimary}};
    font-size: 14px;
    font-weight: 700;
}
QFrame#PracticeSettingsPopover, QFrame#FreeAssistPopover, QFrame#AppearancePopover {
    background-color: {{bgElevated}};
    border: 1px solid {{borderHairline}};
    border-radius: {{radiusPanel}}px;
}
QFrame#PopoverDivider {
    background-color: {{borderHairline}};
    border: none;
}
QFrame#ToastBanner {
    background-color: {{bgElevated}};
    border: 1px solid {{borderHairline}};
    border-radius: {{radiusPanel}}px;
}
QFrame#ToastBanner[tone="danger"] {
    border-color: {{danger}};
}
QFrame#ToastBanner[tone="ok"] {
    border-color: {{accentBg}};
}
QLabel#ToastDot {
    color: {{accentBg}};
    font-size: 12px;
    font-weight: 700;
}
QLabel#ToastDot[tone="danger"] {
    color: {{danger}};
}
QLabel#ToastText {
    color: {{textPrimary}};
    font-size: 12px;
    font-weight: 500;
}
QLabel {
    background: transparent;
    color: {{textPrimary}};
}
QLabel[muted="true"] {
    color: {{textMuted}};
    font-size: 12px;
}
QLabel[sectionTitle="true"] {
    color: {{textSecondary}};
    font-size: 12px;
    font-weight: 600;
    letter-spacing: 0.4px;
}
QLabel[stars="true"] {
    color: {{accentBg}};
}
QLabel[tone="ok"] {
    color: {{accentBg}};
}
QLabel[tone="danger"] {
    color: {{danger}};
}
QLabel[tone="muted"] {
    color: {{textMuted}};
}
QLabel#ChordSymbol {
    color: {{accentBg}};
    font-size: 26px;
    font-weight: 700;
}
QLabel#ChordChinese {
    color: {{textPrimary}};
    font-size: 13px;
    font-weight: 600;
}
QPushButton {
    background-color: {{bgControl}};
    color: {{textPrimary}};
    border: 1px solid {{borderHairline}};
    border-radius: {{radiusControl}}px;
    padding: 4px 10px;
    font-size: 12px;
    font-weight: 500;
}
QPushButton:hover {
    background-color: {{bgControlHover}};
    border-color: {{accentBg}};
}
QPushButton:pressed {
    background-color: {{bgControlPressed}};
}
QPushButton:disabled {
    color: {{textMuted}};
    background-color: {{bgControl}};
    border-color: {{borderHairline}};
}
QPushButton[navTab="true"] {
    background-color: transparent;
    border: 1px solid transparent;
    color: {{textSecondary}};
    padding: 5px 10px;
    font-size: 13px;
    font-weight: 600;
}
QPushButton[navTab="true"]:hover {
    color: {{textPrimary}};
    background-color: {{bgControl}};
}
QPushButton[navTab="true"][active="true"] {
    color: {{accentFg}};
    background-color: {{accentBg}};
    border: 1px solid {{accentBg}};
}
QPushButton[accent="true"] {
    background-color: {{accentBg}};
    color: {{accentFg}};
    border: 1px solid {{accentBg}};
    font-weight: 600;
}
QPushButton[accent="true"]:hover {
    background-color: {{accentBg}};
    color: {{accentFg}};
    border-color: {{accentBg}};
}
QPushButton[danger="true"] {
    background-color: {{danger}};
    color: {{dangerFg}};
    border: 1px solid {{danger}};
    font-weight: 600;
}
QPushButton[danger="true"]:hover {
    background-color: {{danger}};
    color: {{dangerFg}};
    border-color: {{danger}};
}
QPushButton[connected="true"] {
    color: {{accentBg}};
    font-weight: 600;
}
QPushButton[chip="true"] {
    padding: 4px 6px;
    border-radius: {{radiusControl}}px;
    font-size: 11px;
}
QPushButton[chip="true"][active="true"] {
    background-color: {{accentBg}};
    color: {{accentFg}};
    border: 1px solid {{accentBg}};
    font-weight: 600;
}
QPushButton[chip="true"][active="true"]:hover {
    background-color: {{accentBg}};
    color: {{accentFg}};
    border-color: {{accentBg}};
}
QLabel[pedalActive="true"] {
    color: {{accentBg}};
    font-weight: 700;
}
QMenu {
    background-color: {{bgElevated}};
    color: {{textPrimary}};
    border: 1px solid {{borderHairline}};
    border-radius: {{radiusControl}}px;
    padding: 3px;
    menu-scrollable: 1;
}
QMenu::item {
    padding: 4px 16px 4px 22px;
    border-radius: {{radiusControl}}px;
    margin: 1px 0px;
    font-size: 12px;
}
QMenu::item:selected {
    background-color: {{accentBg}};
    color: {{accentFg}};
}
QMenu::item:disabled {
    color: {{textMuted}};
}
QMenu::indicator {
    width: 12px;
    height: 12px;
    left: 5px;
}
QMenu::indicator:unchecked {
    background-color: transparent;
    border: 1px solid {{borderStrong}};
    border-radius: 2px;
}
QMenu::indicator:checked {
    background-color: {{accentBg}};
    border: 1px solid {{accentBg}};
    border-radius: 2px;
}
QMenu::right-arrow {
    width: 8px;
    height: 8px;
    right: 6px;
}
QMenu::separator {
    height: 1px;
    background: {{borderHairline}};
    margin: 3px 6px;
}
QScrollArea {
    background: transparent;
    border: none;
}
QScrollBar:vertical {
    background: transparent;
    width: 8px;
    margin: 2px;
}
QScrollBar::handle:vertical {
    background: {{borderStrong}};
    border-radius: {{radiusControl}}px;
    min-height: 28px;
}
QScrollBar::handle:vertical:hover {
    background: {{accentBg}};
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
    height: 0px;
}
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
    background: none;
}
QScrollBar:horizontal {
    background: transparent;
    height: 8px;
    margin: 2px;
}
QScrollBar::handle:horizontal {
    background: {{borderStrong}};
    border-radius: {{radiusControl}}px;
    min-width: 28px;
}
QScrollBar::handle:horizontal:hover {
    background: {{accentBg}};
}
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {
    width: 0px;
}
QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {
    background: none;
}
QComboBox {
    background-color: {{bgControl}};
    color: {{textPrimary}};
    border: 1px solid {{borderHairline}};
    border-radius: {{radiusControl}}px;
    padding: 5px 10px;
}
QComboBox:hover {
    border-color: {{accentBg}};
}
QComboBox::drop-down {
    border: none;
    width: 22px;
}
QComboBox::down-arrow {
    image: url({{comboArrow}});
    width: 10px;
    height: 10px;
}
QComboBox QAbstractItemView {
    background-color: {{bgElevated}};
    color: {{textPrimary}};
    border: 1px solid {{borderHairline}};
    selection-background-color: {{accentBg}};
    selection-color: {{accentFg}};
    outline: 0;
}
QSlider::groove:horizontal {
    height: 5px;
    background: {{bgControl}};
    border-radius: {{radiusControl}}px;
}
QSlider::sub-page:horizontal {
    background: {{accentBg}};
    border-radius: {{radiusControl}}px;
}
QSlider::add-page:horizontal {
    background: {{bgControl}};
    border-radius: {{radiusControl}}px;
}
QSlider::handle:horizontal {
    width: 14px;
    height: 14px;
    margin: -5px 0;
    border-radius: {{radiusControl}}px;
    background: {{accentBg}};
    border: 2px solid {{accentFg}};
}
QSpinBox, QLineEdit {
    background-color: {{bgControl}};
    color: {{textPrimary}};
    border: 1px solid {{borderHairline}};
    border-radius: {{radiusControl}}px;
    padding: 4px 8px;
}
QSpinBox:focus, QLineEdit:focus {
    border-color: {{accentBg}};
}
QSpinBox::up-button, QSpinBox::down-button {
    width: 16px;
    border: none;
    background: transparent;
}
QSpinBox::up-button:hover, QSpinBox::down-button:hover {
    background: {{bgControlHover}};
}
QProgressBar {
    background-color: {{bgControl}};
    color: {{textPrimary}};
    border: 1px solid {{borderHairline}};
    border-radius: {{radiusControl}}px;
    text-align: center;
    font-size: 11px;
}
QProgressBar::chunk {
    background-color: {{accentBg}};
    border-radius: {{radiusControl}}px;
}
QListWidget {
    background-color: {{bgSurface}};
    color: {{textPrimary}};
    border: 1px solid {{borderHairline}};
    border-radius: {{radiusPanel}}px;
    padding: 4px;
    outline: 0;
}
QListWidget::item {
    padding: 5px 8px;
    border-radius: {{radiusControl}}px;
}
QListWidget::item:hover {
    background-color: {{bgControlHover}};
}
QListWidget::item:selected {
    background-color: {{accentBg}};
    color: {{accentFg}};
}
QToolTip {
    background-color: {{bgElevated}};
    color: {{textPrimary}};
    border: 1px solid {{borderHairline}};
    padding: 4px 6px;
    font-size: 12px;
}
{{readoutRule}}
)QSS");
}

} // namespace

const ThemeSpec& themeSpec(UiTheme id) {
    const auto& specs = runtimeSpecs();
    const std::size_t base = static_cast<std::size_t>(id);
    const std::size_t idx = (base < kThemeCount ? base : 0) +
                            (gDangerAccentEnabled.load(std::memory_order_relaxed) ? 0 : kThemeCount);
    return specs[idx];
}

void setDangerAccentEnabled(bool enabled) {
    gDangerAccentEnabled.store(enabled, std::memory_order_relaxed);
}

bool dangerAccentEnabled() {
    return gDangerAccentEnabled.load(std::memory_order_relaxed);
}

QString buildGlobalStyleSheet(UiTheme id) {
    const ThemeSpec& s = themeSpec(id);
    QString qss = styleSheetTemplate();
    auto put = [&qss](const char* token, const QString& value) {
        qss.replace(QStringLiteral("{{%1}}").arg(QLatin1String(token)), value);
    };

    put("bgCanvas", cssColor(s.bgCanvas));
    put("bgSurface", cssColor(s.bgSurface));
    put("bgElevated", cssColor(s.bgElevated));
    put("bgControl", cssColor(s.bgControl));
    put("bgControlHover", cssColor(s.bgControlHover));
    put("bgControlPressed", cssColor(s.bgControlPressed));
    put("textPrimary", cssColor(s.textPrimary));
    put("textSecondary", cssColor(s.textSecondary));
    put("textMuted", cssColor(s.textMuted));
    put("borderHairline", cssColor(s.borderHairline));
    put("borderStrong", cssColor(s.borderStrong));
    put("accentBg", cssColor(s.accentBg));
    put("accentFg", cssColor(s.accentFg));
    put("accentSoft", cssColor(s.accentSoft));
    put("danger", cssColor(s.danger));
    put("dangerFg", cssColor(s.dangerFg));
    put("radiusControl", QString::number(s.radiusControl));
    put("radiusPanel", QString::number(s.radiusPanel));
    put("readoutRule", s.useMonoReadouts
        ? QStringLiteral(
              "QLabel[readout=\"true\"], QPushButton[readout=\"true\"] {\n"
              "    font-family: \"Cascadia Mono\", \"Consolas\", \"Courier New\", monospace;\n"
              "}")
        : QString());
    put("comboArrow", s.isDark
        ? QStringLiteral(":/icons/chevron-down-dark.svg")
        : QStringLiteral(":/icons/chevron-down-light.svg"));
    return qss;
}

QPalette buildApplicationPalette(UiTheme id) {
    const ThemeSpec& s = themeSpec(id);
    QPalette p;
    p.setColor(QPalette::Window, s.bgCanvas);
    p.setColor(QPalette::WindowText, s.textPrimary);
    p.setColor(QPalette::Base, s.bgSurface);
    p.setColor(QPalette::AlternateBase, s.bgElevated);
    p.setColor(QPalette::Text, s.textPrimary);
    p.setColor(QPalette::Button, s.bgControl);
    p.setColor(QPalette::ButtonText, s.textPrimary);
    p.setColor(QPalette::Highlight, s.accentBg);
    p.setColor(QPalette::HighlightedText, s.accentFg);
    p.setColor(QPalette::ToolTipBase, s.bgElevated);
    p.setColor(QPalette::ToolTipText, s.textPrimary);
    p.setColor(QPalette::Link, s.accentBg);
    p.setColor(QPalette::LinkVisited, s.accentBg);
    p.setColor(QPalette::PlaceholderText, s.textMuted);
    p.setColor(QPalette::Disabled, QPalette::Text, s.textMuted);
    p.setColor(QPalette::Disabled, QPalette::ButtonText, s.textMuted);
    p.setColor(QPalette::Disabled, QPalette::WindowText, s.textMuted);
    p.setColor(QPalette::Disabled, QPalette::Base, s.bgSurface);
    p.setColor(QPalette::Disabled, QPalette::Button, s.bgControl);
    return p;
}

} // namespace piano::qtui
