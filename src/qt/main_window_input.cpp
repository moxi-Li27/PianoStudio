#include "main_window.h"
#include "toast_banner.h"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMimeData>
#include <QPushButton>
#include <QStyle>
#include <QUrl>

#include <algorithm>

namespace piano::qtui {

int PianoMainWindow::mapQtKeyToCanonicalSlot(int qtKey) const {
    if (pcKeyLayout_ == PcKeyLayout::ThreeRow21) {
        switch (qtKey) {
            // Row 1 (Lower octave C..B)
            case Qt::Key_Z: return 0;  case Qt::Key_X: return 1;  case Qt::Key_C: return 2;
            case Qt::Key_V: return 3;  case Qt::Key_B: return 4;  case Qt::Key_N: return 5;  case Qt::Key_M: return 6;
            // Row 2 (Middle octave C4..B4)
            case Qt::Key_A: return 7;  case Qt::Key_S: return 8;  case Qt::Key_D: return 9;
            case Qt::Key_F: return 10; case Qt::Key_G: return 11; case Qt::Key_H: return 12; case Qt::Key_J: return 13;
            // Row 3 (Upper octave C5..B5)
            case Qt::Key_Q: return 14; case Qt::Key_W: return 15; case Qt::Key_E: return 16;
            case Qt::Key_R: return 17; case Qt::Key_T: return 18; case Qt::Key_Y: return 19; case Qt::Key_U: return 20;
            default: return -1;
        }
    }

    if (pcKeyLayout_ == PcKeyLayout::AutoPiano61) {
        switch (qtKey) {
            // 1..0 (with shifted symbols so Shift+number never gets stuck!)
            case Qt::Key_1: case Qt::Key_Exclam:     return 0;
            case Qt::Key_2: case Qt::Key_At:         return 1;
            case Qt::Key_3: case Qt::Key_NumberSign: return 2;
            case Qt::Key_4: case Qt::Key_Dollar:     return 3;
            case Qt::Key_5: case Qt::Key_Percent:    return 4;
            case Qt::Key_6: case Qt::Key_AsciiCircum:return 5;
            case Qt::Key_7: case Qt::Key_Ampersand:  return 6;
            case Qt::Key_8: case Qt::Key_Asterisk:   return 7;
            case Qt::Key_9: case Qt::Key_ParenLeft:  return 8;
            case Qt::Key_0: case Qt::Key_ParenRight: return 9;
            // Q..P
            case Qt::Key_Q: return 10; case Qt::Key_W: return 11; case Qt::Key_E: return 12;
            case Qt::Key_R: return 13; case Qt::Key_T: return 14; case Qt::Key_Y: return 15;
            case Qt::Key_U: return 16; case Qt::Key_I: return 17; case Qt::Key_O: return 18; case Qt::Key_P: return 19;
            // A..L
            case Qt::Key_A: return 20; case Qt::Key_S: return 21; case Qt::Key_D: return 22;
            case Qt::Key_F: return 23; case Qt::Key_G: return 24; case Qt::Key_H: return 25;
            case Qt::Key_J: return 26; case Qt::Key_K: return 27; case Qt::Key_L: return 28;
            // Z..M
            case Qt::Key_Z: return 29; case Qt::Key_X: return 30; case Qt::Key_C: return 31;
            case Qt::Key_V: return 32; case Qt::Key_B: return 33; case Qt::Key_N: return 34; case Qt::Key_M: return 35;
            default: return -1;
        }
    }

    // DawChromatic (29 chromatic keys)
    switch (qtKey) {
        case Qt::Key_Z: return 0;  case Qt::Key_S: return 1;  case Qt::Key_X: return 2;  case Qt::Key_D: return 3;
        case Qt::Key_C: return 4;  case Qt::Key_V: return 5;  case Qt::Key_G: return 6;  case Qt::Key_B: return 7;
        case Qt::Key_H: return 8;  case Qt::Key_N: return 9;  case Qt::Key_J: return 10; case Qt::Key_M: return 11;
        case Qt::Key_Q: return 12; case Qt::Key_2: case Qt::Key_At: return 13;
        case Qt::Key_W: return 14; case Qt::Key_3: case Qt::Key_NumberSign: return 15;
        case Qt::Key_E: return 16; case Qt::Key_R: return 17;
        case Qt::Key_5: case Qt::Key_Percent: return 18;
        case Qt::Key_T: return 19; case Qt::Key_6: case Qt::Key_AsciiCircum: return 20;
        case Qt::Key_Y: return 21; case Qt::Key_7: case Qt::Key_Ampersand: return 22;
        case Qt::Key_U: return 23; case Qt::Key_I: return 24;
        case Qt::Key_9: case Qt::Key_ParenLeft: return 25;
        case Qt::Key_O: return 26; case Qt::Key_0: case Qt::Key_ParenRight: return 27;
        case Qt::Key_P: return 28;
        default: return -1;
    }
}

int PianoMainWindow::slotToMidiNote(int slot, bool shiftHeld) const {
    if (pcKeyLayout_ == PcKeyLayout::ThreeRow21) {
        static const int kWhiteOffs[21] = {
            0, 2, 4, 5, 7, 9, 11,
            12, 14, 16, 17, 19, 21, 23,
            24, 26, 28, 29, 31, 33, 35
        };
        if (slot < 0 || slot >= 21) return -1;
        int midi = pcKeyBaseMidi_ + kWhiteOffs[slot];
        if (shiftHeld && MusicTheory::isBlackKey(midi + 1)) midi += 1;
        return std::clamp(midi, 21, 108);
    }

    if (pcKeyLayout_ == PcKeyLayout::AutoPiano61) {
        if (slot < 0 || slot >= 36) return -1;
        // 36 white keys C2 (36) .. C7 (96)
        static const int kWhiteMidi[36] = {
            36, 38, 40, 41, 43, 45, 47, 48, 50, 52, // 1..0 (C2..E3)
            53, 55, 57, 59, 60, 62, 64, 65, 67, 69, // Q..P (F3..A4, T=C4)
            71, 72, 74, 76, 77, 79, 81, 83, 84,     // A..L (B4..C6)
            86, 88, 89, 91, 93, 95, 96              // Z..M (D6..C7)
        };
        int midi = kWhiteMidi[slot];
        if (shiftHeld && midi < 96 && MusicTheory::isBlackKey(midi + 1)) midi += 1;
        return std::clamp(midi, 21, 108);
    }

    if (slot < 0 || slot >= 29) return -1;
    return std::clamp(pcKeyBaseMidi_ + slot, 21, 108);
}

void PianoMainWindow::releaseAllPcKeys() {
    bool sendHardwareMidi = (audio_.soundSourceMode() != SoundSourceMode::PcSynth && midi_.isOutputConnected());
    for (const auto& kv : activePcKeys_) {
        int midiNote = kv.second;
        if (sendHardwareMidi) midi_.sendShortMidiOut(0x80, static_cast<uint8_t>(midiNote), 0);
        midi_.injectNote(static_cast<uint8_t>(midiNote), 0, false);
    }
    activePcKeys_.clear();
    if (pcSustainHeld_) {
        pcSustainHeld_ = false;
        if (sendHardwareMidi) midi_.sendShortMidiOut(0xB0, 64, 0);
        midi_.injectControlChange(64, 0, false);
    }
}

void PianoMainWindow::showPcKeyMenu(const QPoint& globalPos) {
    QMenu menu(this);

    QAction* toggleAct = menu.addAction(pcKeyPlayEnabled_
        ? QStringLiteral("关闭电脑键盘弹琴（恢复 R / V 快捷键）")
        : QStringLiteral("开启电脑键盘弹琴"));
    QFont bf = toggleAct->font();
    bf.setBold(true);
    toggleAct->setFont(bf);
    connect(toggleAct, &QAction::triggered, this, [this]() {
        setPcKeyPlayEnabled(!pcKeyPlayEnabled_, true);
    });

    menu.addSeparator();

    struct LayoutOpt { PcKeyLayout id; QString text; };
    const LayoutOpt opts[3] = {
        { PcKeyLayout::ThreeRow21,   QStringLiteral("三排 21 键自然排（Z–M / A–J / Q–U · 推荐）") },
        { PcKeyLayout::AutoPiano61,  QStringLiteral("AutoPiano 标准 61 键（1–0 / Q–P / A–L / Z–M · 5 八度）") },
        { PcKeyLayout::DawChromatic, QStringLiteral("编曲 DAW 黑白仿真排（Z–M+SDGHJ / Q–P+23567）") }
    };
    for (const auto& o : opts) {
        QAction* act = menu.addAction(o.text);
        act->setCheckable(true);
        act->setChecked(pcKeyLayout_ == o.id);
        connect(act, &QAction::triggered, this, [this, o]() {
            setPcKeyLayout(o.id, true);
        });
    }

    menu.exec(globalPos);
}

void PianoMainWindow::setPcKeyLayout(PcKeyLayout layout, bool announce) {
    releaseAllPcKeys();
    pcKeyLayout_ = layout;
    if (!pcKeyPlayEnabled_) {
        setPcKeyPlayEnabled(true, false);
    }
    if (pianoWidget_) pianoWidget_->setPcKeyMap(pcKeyPlayEnabled_, pcKeyBaseMidi_, pcKeyLayout_);
    saveUserSettings();
    if (announce) {
        if (layout == PcKeyLayout::ThreeRow21) {
            int lowOct = (pcKeyBaseMidi_ / 12) - 1;
            showNotice(QStringLiteral("已切换「三排 21 键自然排」：Z–M / A–J / Q–U（C%1–B%2，Shift 黑键，Tab 延音，[ / ] 移八度）")
                           .arg(lowOct).arg(lowOct + 2));
        } else if (layout == PcKeyLayout::AutoPiano61) {
            showNotice(QStringLiteral("已切换「AutoPiano 标准 61 键」：1–0 / Q–P / A–L / Z–M（C2–C7，T=中央C，Shift 黑键，Tab 延音）"));
        } else {
            int lowOct = (pcKeyBaseMidi_ / 12) - 1;
            showNotice(QStringLiteral("已切换「编曲 DAW 黑白仿真排」：Z–M / Q–P（C%1–E%2，免 Shift 弹黑键，Shift 延音）")
                           .arg(lowOct).arg(lowOct + 2));
        }
    }
}

void PianoMainWindow::setPcKeyPlayEnabled(bool enabled, bool announce) {
    if (!enabled) releaseAllPcKeys();
    pcKeyPlayEnabled_ = enabled;
    if (pianoWidget_) pianoWidget_->setPcKeyMap(pcKeyPlayEnabled_, pcKeyBaseMidi_, pcKeyLayout_);
    if (pcKeyBtn_) {
        pcKeyBtn_->setText(pcKeyPlayEnabled_ ? QStringLiteral("键弹 开 ▾") : QStringLiteral("键弹 ▾"));
        pcKeyBtn_->setProperty("accent", pcKeyPlayEnabled_);
        pcKeyBtn_->style()->unpolish(pcKeyBtn_);
        pcKeyBtn_->style()->polish(pcKeyBtn_);
    }
    if (announce) {
        if (pcKeyPlayEnabled_) {
            setPcKeyLayout(pcKeyLayout_, true);
        } else {
            showNotice(QStringLiteral("电脑键盘弹琴已关闭（恢复课程页 R / V 快捷键）"));
        }
    }
}

bool PianoMainWindow::focusNextPrevChild(bool next) {
    if (pcKeyPlayEnabled_) return false; // Keep Tab available for sustain pedal!
    return QMainWindow::focusNextPrevChild(next);
}

void PianoMainWindow::changeEvent(QEvent* event) {
    if (event->type() == QEvent::ActivationChange && !isActiveWindow()) {
        releaseAllPcKeys();
    }
    QMainWindow::changeEvent(event);
}

void PianoMainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    if (toastBanner_ && toastBanner_->isVisible()) {
        toastBanner_->reposition();
    }
}

void PianoMainWindow::keyPressEvent(QKeyEvent* event) {
    if (pcKeyPlayEnabled_ && !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier))) {
        int sustainKey = (pcKeyLayout_ == PcKeyLayout::DawChromatic) ? Qt::Key_Shift : Qt::Key_Tab;
        if (event->key() == sustainKey && !event->isAutoRepeat()) {
            pcSustainHeld_ = true;
            if (audio_.soundSourceMode() != SoundSourceMode::PcSynth && midi_.isOutputConnected()) {
                midi_.sendShortMidiOut(0xB0, 64, 127);
            }
            midi_.injectControlChange(64, 127, false);
            return;
        }
        if (pcKeyLayout_ != PcKeyLayout::AutoPiano61) {
            if (event->key() == Qt::Key_BracketLeft || event->key() == Qt::Key_Minus) {
                if (!event->isAutoRepeat() && pcKeyBaseMidi_ > 24) {
                    releaseAllPcKeys();
                    pcKeyBaseMidi_ -= 12;
                    if (pianoWidget_) pianoWidget_->setPcKeyMap(true, pcKeyBaseMidi_, pcKeyLayout_);
                    int lowOct = (pcKeyBaseMidi_ / 12) - 1;
                    showNotice(QStringLiteral("电脑键盘音域已降至 C%1 起").arg(lowOct));
                }
                return;
            }
            if (event->key() == Qt::Key_BracketRight || event->key() == Qt::Key_Equal) {
                int maxBase = (pcKeyLayout_ == PcKeyLayout::ThreeRow21) ? 60 : 72;
                if (!event->isAutoRepeat() && pcKeyBaseMidi_ < maxBase) {
                    releaseAllPcKeys();
                    pcKeyBaseMidi_ += 12;
                    if (pianoWidget_) pianoWidget_->setPcKeyMap(true, pcKeyBaseMidi_, pcKeyLayout_);
                    int lowOct = (pcKeyBaseMidi_ / 12) - 1;
                    showNotice(QStringLiteral("电脑键盘音域已升至 C%1 起").arg(lowOct));
                }
                return;
            }
        }
        int slot = mapQtKeyToCanonicalSlot(event->key());
        if (slot >= 0) {
            if (!event->isAutoRepeat() && activePcKeys_.find(slot) == activePcKeys_.end()) {
                bool shiftHeld = (event->modifiers() & Qt::ShiftModifier) != 0;
                int midiNote = slotToMidiNote(slot, shiftHeld);
                if (midiNote >= 21 && midiNote <= 108) {
                    activePcKeys_[slot] = midiNote;
                    if (audio_.soundSourceMode() != SoundSourceMode::PcSynth && midi_.isOutputConnected()) {
                        midi_.sendShortMidiOut(0x90, static_cast<uint8_t>(midiNote), 94);
                    }
                    midi_.injectNote(static_cast<uint8_t>(midiNote), 94, false);
                }
            }
            return;
        }
    }

    if (event->key() == Qt::Key_F11) {
        toggleFullscreenMode();
    } else if (event->key() == Qt::Key_Escape && isFullScreen()) {
        toggleFullscreenMode();
    } else if (event->key() == Qt::Key_PageDown && activeTab_ == 2 && waterfallPage_) {
        waterfallPage_->scrollSheetPages(1);
    } else if (event->key() == Qt::Key_PageUp && activeTab_ == 2 && waterfallPage_) {
        waterfallPage_->scrollSheetPages(-1);
    } else if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && activeTab_ == 2 && waterfallPage_) {
        waterfallPage_->togglePlayShortcut();
    } else if (event->key() == Qt::Key_R && !(event->modifiers() & Qt::ControlModifier) && activeTab_ == 2 && waterfallPage_) {
        waterfallPage_->restartShortcut();
    } else if (event->key() == Qt::Key_V && activeTab_ == 2 && waterfallPage_) {
        waterfallPage_->toggleViewShortcut();
    } else if (event->key() == Qt::Key_Left && activeTab_ == 2 && waterfallPage_) {
        waterfallPage_->nudgeMeasures(-1);
    } else if (event->key() == Qt::Key_Right && activeTab_ == 2 && waterfallPage_) {
        waterfallPage_->nudgeMeasures(1);
    } else if (event->key() == Qt::Key_Space) {
        auto st = audio_.getMetronomeState();
        audio_.setMetronomeEnabled(!st.enabled);
        updateTopStatusButtons();
    } else if (event->modifiers() & Qt::ControlModifier) {
        if (event->key() == Qt::Key_T) {
            applyTheme(theme_ == UiTheme::ObsidianDark ? UiTheme::ArchivalLight : UiTheme::ObsidianDark);
        } else if (event->key() == Qt::Key_O) {
            openSoundFontDialog();
        } else if (event->key() == Qt::Key_R) {
            recBtn_->click();
        }
    } else {
        QMainWindow::keyPressEvent(event);
    }
}

void PianoMainWindow::keyReleaseEvent(QKeyEvent* event) {
    if (event->isAutoRepeat()) {
        QMainWindow::keyReleaseEvent(event);
        return;
    }
    int sustainKey = (pcKeyLayout_ == PcKeyLayout::DawChromatic) ? Qt::Key_Shift : Qt::Key_Tab;
    if (event->key() == sustainKey && pcSustainHeld_) {
        pcSustainHeld_ = false;
        if (audio_.soundSourceMode() != SoundSourceMode::PcSynth && midi_.isOutputConnected()) {
            midi_.sendShortMidiOut(0xB0, 64, 0);
        }
        midi_.injectControlChange(64, 0, false);
        return;
    }
    int slot = mapQtKeyToCanonicalSlot(event->key());
    if (slot >= 0) {
        auto it = activePcKeys_.find(slot);
        if (it != activePcKeys_.end()) {
            int midiNote = it->second;
            activePcKeys_.erase(it);
            if (audio_.soundSourceMode() != SoundSourceMode::PcSynth && midi_.isOutputConnected()) {
                midi_.sendShortMidiOut(0x80, static_cast<uint8_t>(midiNote), 0);
            }
            midi_.injectNote(static_cast<uint8_t>(midiNote), 0, false);
            return;
        }
    }
    QMainWindow::keyReleaseEvent(event);
}

void PianoMainWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) event->acceptProposedAction();
}

void PianoMainWindow::dropEvent(QDropEvent* event) {
    for (const QUrl& url : event->mimeData()->urls()) {
        QString local = url.toLocalFile();
        if (local.endsWith(".sf2", Qt::CaseInsensitive)) {
            loadSoundFontFile(local);
            break;
        } else if (local.endsWith(".mid", Qt::CaseInsensitive) ||
                   local.endsWith(".midi", Qt::CaseInsensitive) ||
                   local.endsWith(".musicxml", Qt::CaseInsensitive) ||
                   local.endsWith(".xml", Qt::CaseInsensitive) ||
                   local.endsWith(".mxl", Qt::CaseInsensitive)) {
            if (waterfallPage_ && waterfallPage_->importExternalScoreFile(local)) {
                switchTab(2);
            }
            break;
        }
    }
}

} // namespace piano::qtui
