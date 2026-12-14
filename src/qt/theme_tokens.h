#pragma once

#include <QColor>
#include <QString>

namespace piano::qtui {

enum class UiTheme {
    ObsidianDark = 0, // 哑光黑漆 + 香槟黄铜金（默认高雅深色）
    ArchivalLight = 1 // 暖白精装纸质乐谱（谱架小屏专用）
};

struct DesignPalette {
    QColor bgCanvas;
    QColor bgSurface;
    QColor bgElevated;
    QColor bgControl;
    QColor bgControlHover;
    QColor borderHairline;
    QColor borderFocus;

    QColor textPrimary;
    QColor textSecondary;
    QColor textMuted;

    QColor accentBrass;
    QColor accentBrassSoft;
    QColor handLeft;
    QColor handRight;
    QColor notePlayback;
    QColor scaleHint;
    QColor feltCrimson;
    QColor statusRecord;
    QColor statusOnline;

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
    QColor middleC;
};

inline DesignPalette getPalette(UiTheme theme) {
    DesignPalette p{};
    if (theme == UiTheme::ObsidianDark) {
        p.bgCanvas       = QColor("#0E0E11");
        p.bgSurface      = QColor("#151519");
        p.bgElevated     = QColor("#1B1B21");
        p.bgControl      = QColor("#23232B");
        p.bgControlHover = QColor("#2D2D37");
        p.borderHairline = QColor("#2A2A33");
        p.borderFocus    = QColor("#C9A45C");

        p.textPrimary    = QColor("#F3EFE6");
        p.textSecondary  = QColor("#ABA69C");
        p.textMuted      = QColor("#6E6B64");

        p.accentBrass     = QColor("#C9A45C");
        p.accentBrassSoft = QColor(201, 164, 92, 42);
        p.handLeft        = QColor("#6BA3BE");
        p.handRight       = QColor("#D9A85B");
        p.notePlayback    = QColor("#9E86C8");
        p.scaleHint       = QColor(92, 169, 132, 72);
        p.feltCrimson     = QColor("#7A1C2A");
        p.statusRecord    = QColor("#C94A4A");
        p.statusOnline    = QColor("#52A675");

        p.staffBg         = QColor("#131317");
        p.staffLine       = QColor("#46454E");
        p.staffClef       = QColor("#9C978C");

        p.keyWhiteTop     = QColor("#F5F2EB");
        p.keyWhiteBottom  = QColor("#E7E2D8");
        p.keyWhiteBorder  = QColor("#6B6863");
        p.keyWhiteLip     = QColor("#B2ABA0");
        p.keyBlackTop     = QColor("#26262C");
        p.keyBlackBottom  = QColor("#121216");
        p.keyLabel        = QColor("#5C5851");
        p.middleC         = QColor("#C9A45C");
    } else {
        p.bgCanvas       = QColor("#F4F0E6");
        p.bgSurface      = QColor("#ECE6D8");
        p.bgElevated     = QColor("#FAF8F2");
        p.bgControl      = QColor("#E4DDD0");
        p.bgControlHover = QColor("#D8CFC0");
        p.borderHairline = QColor("#D2C9B8");
        p.borderFocus    = QColor("#9A742E");

        p.textPrimary    = QColor("#1F1D1A");
        p.textSecondary  = QColor("#57524A");
        p.textMuted      = QColor("#8C857A");

        p.accentBrass     = QColor("#9A742E");
        p.accentBrassSoft = QColor(154, 116, 46, 36);
        p.handLeft        = QColor("#2B6B8F");
        p.handRight       = QColor("#B87A24");
        p.notePlayback    = QColor("#6E569E");
        p.scaleHint       = QColor(64, 145, 108, 62);
        p.feltCrimson     = QColor("#7A1C2A");
        p.statusRecord    = QColor("#C23B3B");
        p.statusOnline    = QColor("#2E8555");

        p.staffBg         = QColor("#FFFDFA");
        p.staffLine       = QColor("#2B2926");
        p.staffClef       = QColor("#1A1816");

        p.keyWhiteTop     = QColor("#FFFFFF");
        p.keyWhiteBottom  = QColor("#F2EFE8");
        p.keyWhiteBorder  = QColor("#9E988D");
        p.keyWhiteLip     = QColor("#C8C1B4");
        p.keyBlackTop     = QColor("#2A2A30");
        p.keyBlackBottom  = QColor("#141418");
        p.keyLabel        = QColor("#5C5851");
        p.middleC         = QColor("#9A742E");
    }
    return p;
}

inline QString buildGlobalStyleSheet(UiTheme theme) {
    const auto p = getPalette(theme);
    const QString textOnBrass = (theme == UiTheme::ObsidianDark) ? "#11100E" : "#FFFDFA";
    return QString(R"(
        QMainWindow, QDialog, QWidget#CentralRoot {
            background-color: %1;
            color: %2;
            font-family: "Microsoft YaHei UI", "Segoe UI", sans-serif;
            font-size: 13px;
        }
        QWidget#TopHeaderBar {
            background-color: %3;
            border-bottom: 1px solid %4;
        }
        QFrame#ModeSegment, QFrame#ViewSegment, QFrame#SpeedCapsule, QFrame#MetroCapsule {
            background-color: %9;
            border: 1px solid %4;
            border-radius: 7px;
        }
        QPushButton[seg="true"] {
            background-color: transparent;
            border: none;
            border-radius: 5px;
            color: %7;
            padding: 3px 9px;
            font-size: 12px;
            font-weight: 600;
        }
        QPushButton[seg="true"]:hover {
            color: %2;
            background-color: %10;
        }
        QPushButton[seg="true"][active="true"] {
            color: %12;
            background-color: %8;
        }
        QPushButton[iconBtn="true"] {
            padding: 3px 7px;
            min-width: 28px;
            font-size: 13px;
        }
        QPushButton#KeyboardHandleBtn {
            background-color: %3;
            color: %7;
            border: 1px solid %4;
            border-bottom: none;
            border-top-left-radius: 7px;
            border-top-right-radius: 7px;
            border-bottom-left-radius: 0px;
            border-bottom-right-radius: 0px;
            padding: 1px 14px;
            font-size: 11px;
            font-weight: 600;
        }
        QPushButton#KeyboardHandleBtn:hover {
            color: %8;
            border-color: %8;
        }
        QFrame#ChordFloatPill {
            background-color: %5;
            border: 1px solid %4;
            border-radius: 10px;
        }
        QFrame[card="true"] {
            background-color: %5;
            border: 1px solid %4;
            border-radius: 12px;
        }
        QLabel {
            background: transparent;
            color: %2;
        }
        QLabel[muted="true"] {
            color: %6;
            font-size: 12px;
        }
        QLabel[sectionTitle="true"] {
            color: %7;
            font-size: 12px;
            font-weight: 600;
            letter-spacing: 0.4px;
        }
        QLabel#BrandTitle {
            color: %8;
            font-size: 17px;
            font-weight: 700;
            letter-spacing: 0.8px;
        }
        QLabel#ChordSymbol {
            color: %8;
            font-size: 36px;
            font-weight: 700;
        }
        QLabel#ChordChinese {
            color: %2;
            font-size: 14px;
            font-weight: 600;
        }
        QPushButton {
            background-color: %9;
            color: %2;
            border: 1px solid %4;
            border-radius: 7px;
            padding: 4px 10px;
            font-size: 12px;
            font-weight: 500;
        }
        QPushButton:hover {
            background-color: %10;
            border-color: %8;
        }
        QPushButton:pressed {
            background-color: %5;
        }
        QPushButton[navTab="true"] {
            background-color: transparent;
            border: 1px solid transparent;
            color: %7;
            padding: 5px 10px;
            font-size: 13px;
            font-weight: 600;
        }
        QPushButton[navTab="true"]:hover {
            color: %2;
            background-color: %9;
        }
        QPushButton[navTab="true"][active="true"] {
            color: %8;
            background-color: %11;
            border: 1px solid %8;
        }
        QPushButton[accent="true"] {
            background-color: %8;
            color: %12;
            border: 1px solid %8;
            font-weight: 600;
        }
        QPushButton[accent="true"]:hover {
            background-color: %8;
        }
        QPushButton[danger="true"] {
            background-color: %13;
            color: #FFFFFF;
            border: 1px solid %13;
            font-weight: 600;
        }
        QPushButton[chip="true"] {
            padding: 4px 6px;
            border-radius: 6px;
            font-size: 11px;
        }
        QPushButton[chip="true"][active="true"] {
            background-color: %11;
            color: %8;
            border: 1px solid %8;
            font-weight: 600;
        }
        QMenu {
            background-color: %5;
            color: %2;
            border: 1px solid %4;
            border-radius: 6px;
            padding: 3px;
            menu-scrollable: 1;
        }
        QMenu::item {
            padding: 4px 16px 4px 22px;
            border-radius: 4px;
            margin: 1px 0px;
            font-size: 12px;
        }
        QMenu::item:selected {
            background-color: %11;
            color: %8;
        }
        QMenu::indicator {
            width: 12px;
            height: 12px;
            left: 5px;
        }
        QMenu::right-arrow {
            width: 8px;
            height: 8px;
            right: 6px;
        }
        QMenu::separator {
            height: 1px;
            background: %4;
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
            background: %4;
            border-radius: 4px;
            min-height: 28px;
        }
        QScrollBar::handle:vertical:hover {
            background: %8;
        }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
            height: 0px;
        }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
            background: none;
        }
        QComboBox {
            background-color: %9;
            color: %2;
            border: 1px solid %4;
            border-radius: 7px;
            padding: 5px 10px;
        }
        QComboBox:hover {
            border-color: %8;
        }
        QComboBox QAbstractItemView {
            background-color: %5;
            color: %2;
            border: 1px solid %4;
            selection-background-color: %11;
            selection-color: %8;
        }
        QSlider::groove:horizontal {
            height: 5px;
            background: %9;
            border-radius: 2px;
        }
        QSlider::sub-page:horizontal {
            background: %8;
            border-radius: 2px;
        }
        QSlider::handle:horizontal {
            width: 14px;
            height: 14px;
            margin: -5px 0;
            border-radius: 7px;
            background: %2;
            border: 2px solid %8;
        }
        QSpinBox, QLineEdit {
            background-color: %9;
            color: %2;
            border: 1px solid %4;
            border-radius: 6px;
            padding: 4px 8px;
        }
        QSpinBox:focus, QLineEdit:focus {
            border-color: %8;
        }
    )")
        .arg(p.bgCanvas.name())
        .arg(p.textPrimary.name())
        .arg(p.bgSurface.name())
        .arg(p.borderHairline.name())
        .arg(p.bgElevated.name())
        .arg(p.textMuted.name())
        .arg(p.textSecondary.name())
        .arg(p.accentBrass.name())
        .arg(p.bgControl.name())
        .arg(p.bgControlHover.name())
        .arg(QString("rgba(%1,%2,%3,%4)")
                 .arg(p.accentBrassSoft.red())
                 .arg(p.accentBrassSoft.green())
                 .arg(p.accentBrassSoft.blue())
                 .arg(p.accentBrassSoft.alpha()))
        .arg(textOnBrass)
        .arg(p.statusRecord.name());
}

} // namespace piano::qtui
