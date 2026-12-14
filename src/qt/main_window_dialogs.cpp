#include "main_window.h"
#include "appearance_popover.h"
#include "audio_settings_dialog.h"
#include "clips_notes_drawer.h"
#include "hardware_settings_dialog.h"
#include "overlay_drawer.h"
#include "plugin_editor_window.h"
#include "plugin_manager_dialog.h"
#include "plugins/clap/clap_plugin_instance.h"
#include "plugins/clap/clap_scanner.h"
#include "practice_settings_popover.h"
#include "practice_stats_dialog.h"
#include "recordings_dialog.h"
#include "score_import_dialog.h"
#include "song_library_drawer.h"
#include "wizard/audio_troubleshooter_dialog.h"
#include "wizard/connect_piano_wizard.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QMenu>
#include <QPushButton>
#include <QScreen>

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace piano::qtui {

void PianoMainWindow::showMetronomeMenu(const QPoint& globalPos) {
    auto st = audio_.getMetronomeState();
    QMenu root(this);

    static const int kTempos[] = {
        40, 44, 48, 52, 56, 60, 63, 66, 69, 72, 76, 80, 84, 88, 92, 96, 100,
        104, 108, 112, 116, 120, 126, 132, 138, 144, 152, 160, 168, 176, 184, 192, 200, 208
    };
    static const std::pair<int, int> kSigs[] = {
        {1,1}, {2,2}, {2,4}, {3,4}, {4,4}, {5,4}, {8,4},
        {3,8}, {6,8}, {7,8}, {8,8}, {9,8}, {12,8}
    };
    static const float kVolDbs[] = {
        -100.0f, -35.0f, -30.0f, -25.0f, -20.0f, -15.0f, -10.0f, -7.0f, -5.0f,
        -3.0f, -2.0f, -1.0f, 0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 7.0f, 10.0f, 15.0f, 20.0f
    };
    static const QString kSounds[5] = {
        QStringLiteral("真实原木 (Realistic)"),
        QStringLiteral("鼓棒 (Drumsticks)"),
        QStringLiteral("机械 (Mechanical)"),
        QStringLiteral("木鱼 (Woodblock)"),
        QStringLiteral("电子 (Electronic)")
    };

    auto* tempoMenu = root.addMenu(QStringLiteral("速度"));
    for (int bpm : kTempos) {
        QAction* act = tempoMenu->addAction(QString("%1 bpm").arg(bpm));
        act->setCheckable(true);
        act->setChecked(st.bpm == bpm);
        connect(act, &QAction::triggered, this, [this, bpm]() {
            audio_.setMetronomeBpm(bpm);
            updateTopStatusButtons();
        });
    }
    tempoMenu->addSeparator();
    QAction* customAct = tempoMenu->addAction(QStringLiteral("自定义…"));
    connect(customAct, &QAction::triggered, this, [this, st]() {
        bool ok = false;
        int val = QInputDialog::getInt(this, QStringLiteral("自定义速度"),
                                       QStringLiteral("输入速度 (20–300 BPM):"),
                                       st.bpm, 20, 300, 1, &ok);
        if (ok) {
            audio_.setMetronomeBpm(val);
            updateTopStatusButtons();
        }
    });

    auto* sigMenu = root.addMenu(QStringLiteral("拍号"));
    for (auto sig : kSigs) {
        QAction* act = sigMenu->addAction(QString("%1/%2").arg(sig.first).arg(sig.second));
        act->setCheckable(true);
        act->setChecked(st.beatsPerBar == sig.first && st.beatUnit == sig.second);
        connect(act, &QAction::triggered, this, [this, sig]() {
            audio_.setMetronomeTimeSig(sig.first, sig.second);
            updateTopStatusButtons();
        });
    }

    auto* volMenu = root.addMenu(QStringLiteral("音量"));
    for (size_t i = 0; i < std::size(kVolDbs); ++i) {
        float db = kVolDbs[i];
        QString label = (i == 0) ? QStringLiteral("静音")
                                 : QString("%1%2 dB").arg(db >= 0 ? "+" : "").arg(static_cast<int>(db));
        QAction* act = volMenu->addAction(label);
        act->setCheckable(true);
        act->setChecked(i == 0 ? (st.volumeDb <= -99.0f) : (std::fabs(st.volumeDb - db) < 0.25f));
        connect(act, &QAction::triggered, this, [this, db]() {
            audio_.setMetronomeVolumeDb(db);
        });
    }

    auto* sndMenu = root.addMenu(QStringLiteral("音色"));
    for (int i = 0; i < 5; ++i) {
        QAction* act = sndMenu->addAction(kSounds[i]);
        act->setCheckable(true);
        act->setChecked(static_cast<int>(st.sound) == i);
        connect(act, &QAction::triggered, this, [this, i]() {
            audio_.setMetronomeSound(static_cast<MetronomeSound>(i));
        });
    }

    QAction* accAct = root.addAction(QStringLiteral("首拍重音"));
    accAct->setCheckable(true);
    accAct->setChecked(st.accentFirst);
    connect(accAct, &QAction::triggered, this, [this](bool checked) {
        audio_.setMetronomeAccent(checked);
    });

    root.exec(globalPos);
}

void PianoMainWindow::openQuickScoreImport() {
    if (waterfallPage_) waterfallPage_->pauseAndRelease();
    ScoreImportDialog dlg(songLibrary_, theme_, this);
    if (dlg.exec() == QDialog::Accepted && !dlg.firstImportedFilePath().isEmpty()) {
        if (waterfallPage_ && waterfallPage_->importExternalScoreFile(dlg.firstImportedFilePath())) {
            switchTab(1);
            if (dlg.importedCount() > 1) {
                showNotice(QStringLiteral("已成功导入 %1 首曲谱至「我的曲谱」书架！").arg(dlg.importedCount()));
            }
        }
    }
}

void PianoMainWindow::openAudioAccompanimentDialog() {
    if (!waterfallPage_) return;
    waterfallPage_->pauseAndRelease();
    QString filePath = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("导入原曲 / 人声伴奏轨"),
        QString(),
        QStringLiteral("音频伴奏文件 (*.wav *.flac *.mp3 *.ogg);;所有文件 (*.*)"));
    if (filePath.isEmpty()) return;
    waterfallPage_->setOutputSampleRate(audio_.sampleRate());
    if (waterfallPage_->loadAudioAccompaniment(filePath)) {
        if (clipsNotesDrawer_ && overlayDrawer_ && overlayDrawer_->isOpen() &&
            overlayDrawer_->currentContent() == clipsNotesDrawer_) {
            waterfallPage_->syncClipsNotesDrawer(clipsNotesDrawer_);
        }
    }
}

void PianoMainWindow::openRecordingsLibrary() {
    auto metro = audio_.getMetronomeState();
    RecordingsDialog dlg(recorder_, songLibrary_, recordingsDirPath(), metro.bpm, theme_, this);
    connect(&dlg, &RecordingsDialog::playCurrentTakeRequested, this, [this]() {
        if (!recorder_.startPlayback()) {
            showNotice(QStringLiteral("当前没有可回放的录音"), true);
        }
        updateTopStatusButtons();
    });
    connect(&dlg, &RecordingsDialog::saveCurrentTakeRequested, this, &PianoMainWindow::saveRecordingDialog);
    connect(&dlg, &RecordingsDialog::reviewCurrentTakeRequested, this, &PianoMainWindow::reviewCurrentRecording);
    connect(&dlg, &RecordingsDialog::playSavedFileRequested, this, &PianoMainWindow::playSavedRecordingFile);
    connect(&dlg, &RecordingsDialog::reviewSavedFileRequested, this, [this](const QString& path) {
        if (waterfallPage_ && waterfallPage_->importExternalScoreFile(path)) {
            waterfallPage_->setViewMode(PracticeViewMode::FullSheetScore);
            switchTab(1);
            showNotice(QStringLiteral("已将历史录音载入复盘视图（可自由切换五线谱/瀑布流）"));
        }
    });
    dlg.exec();
}

void PianoMainWindow::openPracticeStats() {
    PracticeStatsSnapshot snap{};
    snap.todaySec = todayPracticeSec_;
    snap.streakDays = practiceStreakDays_;
    snap.totalNotes = totalNotesPlayed_;
    snap.noteErrors = noteErrorCounts_;

    QDate today = QDate::currentDate();
    QString todayIso = today.toString(Qt::ISODate);
    dailyHistorySec_[todayIso] = todayPracticeSec_;

    snap.last7Days.reserve(7);
    for (int d = 6; d >= 0; --d) {
        QDate dt = today.addDays(-d);
        QString iso = dt.toString(Qt::ISODate);
        double sec = dailyHistorySec_.count(iso) ? dailyHistorySec_[iso] : 0.0;
        snap.last7Days.push_back({ dt.toString("MM/dd"), sec / 60.0 });
    }

    PracticeStatsDialog dlg(snap, songLibrary_, theme_, this);
    connect(&dlg, &PracticeStatsDialog::resetMistakesRequested, this, [this]() {
        noteErrorCounts_.fill(0);
        saveUserSettings();
        showNotice(QStringLiteral("已清空 88 键错音热力图统计"));
    });
    dlg.exec();
}

void PianoMainWindow::reviewCurrentRecording() {
    auto evs = recorder_.getEventsCopy();
    if (evs.empty()) {
        showNotice(QStringLiteral("暂无录音内容可复盘"), true);
        return;
    }
    auto metro = audio_.getMetronomeState();
    int bpm = std::clamp(metro.bpm, 40, 220);
    double beatsPerSec = bpm / 60.0;

    SongData s{};
    s.id = "rec_latest_take";
    s.title = L"刚才的演奏录音（复盘）";
    s.bookTitle = L"我的录音复盘";
    s.lessonTip = L"【录音复盘】按录制时速度自动转为五线谱与瀑布流，可直接查看双手对齐、音高与节奏精准度。";
    s.bookIndex = 3;
    s.defaultBpm = bpm;
    s.beatsPerBar = metro.beatsPerBar;
    s.beatUnit = metro.beatUnit;

    struct ActiveN { bool on = false; double startSec = 0.0; int vel = 86; };
    ActiveN active[128]{};
    double firstNoteSec = -1.0;

    for (const auto& ev : evs) {
        uint8_t type = ev.status & 0xF0;
        if (type == 0x90 && ev.data2 > 0 && ev.data1 >= 21 && ev.data1 <= 108) {
            if (firstNoteSec < 0.0) firstNoteSec = ev.timeSec;
            if (active[ev.data1].on) {
                double sb = std::max(0.0, (active[ev.data1].startSec - firstNoteSec) * beatsPerSec);
                double db = std::max(0.15, (ev.timeSec - active[ev.data1].startSec) * beatsPerSec);
                s.notes.push_back({ ev.data1, active[ev.data1].vel, sb, db, ev.data1 < 60 ? 1 : 0, 0 });
            }
            active[ev.data1] = { true, ev.timeSec, ev.data2 };
        } else if ((type == 0x80 || (type == 0x90 && ev.data2 == 0)) && ev.data1 >= 21 && ev.data1 <= 108) {
            if (active[ev.data1].on && firstNoteSec >= 0.0) {
                double sb = std::max(0.0, (active[ev.data1].startSec - firstNoteSec) * beatsPerSec);
                double db = std::max(0.15, (ev.timeSec - active[ev.data1].startSec) * beatsPerSec);
                s.notes.push_back({ ev.data1, active[ev.data1].vel, sb, db, ev.data1 < 60 ? 1 : 0, 0 });
                active[ev.data1].on = false;
            }
        }
    }
    if (s.notes.empty()) {
        showNotice(QStringLiteral("录音中未检测到有效钢琴音符"), true);
        return;
    }
    std::sort(s.notes.begin(), s.notes.end(), [](const SongNote& a, const SongNote& b) {
        return a.startBeat < b.startBeat;
    });
    double maxEnd = 4.0;
    for (const auto& n : s.notes) maxEnd = std::max(maxEnd, n.startBeat + n.durationBeat);
    double barBeats = static_cast<double>(s.beatsPerBar) * (4.0 / std::max(1, s.beatUnit));
    s.totalBeats = std::ceil(maxEnd / barBeats) * barBeats;

    if (waterfallPage_) {
        waterfallPage_->loadCustomSong(s, true);
        switchTab(1);
        showNotice(QStringLiteral("已将刚才的录音转为整曲五线谱复盘！"));
    }
}

void PianoMainWindow::playSavedRecordingFile(const QString& midiPath) {
    SongData s{};
    std::wstring err;
    if (!songLibrary_.loadExternalMidi(midiPath.toStdWString(), s, err)) {
        showNotice(QStringLiteral("读取录音失败: ") + QString::fromStdWString(err), true);
        return;
    }
    double secPerBeat = 60.0 / std::max(30, s.defaultBpm);
    std::vector<RecordedMidiEvent> evs;
    evs.reserve(s.notes.size() * 2);
    for (const auto& n : s.notes) {
        evs.push_back({ n.startBeat * secPerBeat, 0x90, static_cast<uint8_t>(n.midiNote), static_cast<uint8_t>(n.velocity) });
        evs.push_back({ (n.startBeat + n.durationBeat) * secPerBeat, 0x80, static_cast<uint8_t>(n.midiNote), 0 });
    }
    std::sort(evs.begin(), evs.end(), [](const RecordedMidiEvent& a, const RecordedMidiEvent& b) {
        return a.timeSec < b.timeSec;
    });
    recorder_.loadEvents(std::move(evs));
    recorder_.startPlayback();
    updateTopStatusButtons();
    showNotice(QStringLiteral("正在回放历史录音: ") + QFileInfo(midiPath).fileName());
}

void PianoMainWindow::openAudioSettings() {
    AudioSettingsDialog dlg(audio_, synth_, midi_, theme_, waterfallGpuEnabled_, this);
    connect(&dlg, &AudioSettingsDialog::soundFontRequested, this, &PianoMainWindow::openSoundFontDialog);
    connect(&dlg, &AudioSettingsDialog::pluginManagerRequested, this, &PianoMainWindow::openPluginManager);
    connect(&dlg, &AudioSettingsDialog::waterfallGpuToggled, this, [this](bool enabled) {
        waterfallGpuEnabled_ = enabled;
        if (waterfallPage_) waterfallPage_->setGpuAccelerationEnabled(enabled);
        saveUserSettings();
    });
    connect(&dlg, &AudioSettingsDialog::settingsChanged, this, [this](const QString& msg) {
        // Sync master volume & transpose to any active CLAP plugin as well
        synthRouter_.setMasterVolume(synth_.masterVolume());
        synthRouter_.setTranspose(synth_.transpose());
        showNotice(msg);
        updateTopStatusButtons();
        saveUserSettings();
    });
    dlg.exec();
    synthRouter_.setMasterVolume(synth_.masterVolume());
    synthRouter_.setTranspose(synth_.transpose());
    updateTopStatusButtons();
    saveUserSettings();
}

void PianoMainWindow::autoLoadSoundFont() {
    QString baseDir = QCoreApplication::applicationDirPath();
    // Search both adjacent soundfonts/ and parent d:\piano\soundfonts/
    QStringList dirs = { baseDir + "/soundfonts", QDir(baseDir + "/..").absoluteFilePath("soundfonts") };
    QDir().mkpath(baseDir + "/recordings");

    QFileInfo bestSf2;
    qint64 bestSize = 0;
    for (const auto& dPath : dirs) {
        QDir dir(dPath);
        if (!dir.exists()) continue;
        for (const QFileInfo& fi : dir.entryInfoList(QStringList{"*.sf2"}, QDir::Files)) {
            if (fi.size() > 100000 && fi.size() > bestSize) {
                bestSize = fi.size();
                bestSf2 = fi;
            }
        }
    }
    if (bestSf2.exists()) {
        std::wstring err;
        synth_.loadSoundFont(bestSf2.absoluteFilePath().toStdWString(), err);
    }
}

void PianoMainWindow::loadSoundFontFile(const QString& path) {
    std::wstring err;
    if (synth_.loadSoundFont(path.toStdWString(), err)) {
        showNotice(QStringLiteral("已加载音色库: ") + QString::fromStdWString(synth_.activeSoundName()));
        updateTopStatusButtons();
    } else {
        showNotice(QStringLiteral("加载音色库失败: ") + QString::fromStdWString(err), true);
    }
}

void PianoMainWindow::openSoundFontDialog() {
    QString initDir = QDir(QCoreApplication::applicationDirPath() + "/..").absoluteFilePath("soundfonts");
    QString file = QFileDialog::getOpenFileName(this, QStringLiteral("选择 SoundFont 2 (.sf2) 钢琴音色库"),
                                                initDir, QStringLiteral("SoundFont 2 (*.sf2)"));
    if (!file.isEmpty()) loadSoundFontFile(file);
}

void PianoMainWindow::saveRecordingDialog() {
    if (!recorder_.hasRecording()) {
        showNotice(QStringLiteral("请先点击「● 录音」弹奏一段再保存"), true);
        return;
    }
    QString recDir = recordingsDirPath();
    QDir().mkpath(recDir);
    QString defName = recDir + "/piano_" + QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss") + ".mid";
    QString file = QFileDialog::getSaveFileName(this, QStringLiteral("保存录音为标准 MIDI 文件"),
                                                defName, QStringLiteral("标准 MIDI 文件 (*.mid)"));
    if (file.isEmpty()) return;
    std::wstring err;
    if (recorder_.saveToMidiFile(file.toStdWString(), err)) {
        showNotice(QStringLiteral("录音已保存: ") + QFileInfo(file).fileName());
    } else {
        showNotice(QStringLiteral("保存失败: ") + QString::fromStdWString(err), true);
    }
}

void PianoMainWindow::openSongLibraryDrawer() {
    if (!overlayDrawer_ || !songLibraryDrawer_) return;
    if (waterfallPage_) waterfallPage_->pauseAndRelease();
    songLibraryDrawer_->refresh(waterfallPage_ ? waterfallPage_->currentSongIndex() : 0, practiceSummaryText_);
    overlayDrawer_->openWithContent(QStringLiteral("曲库与我的教材"),
                                    songLibraryDrawer_,
                                    OverlayDrawer::Side::Left,
                                    540);
}

void PianoMainWindow::openTheoryGuideDrawer() {
    if (!overlayDrawer_ || !theoryGuidePage_) return;
    overlayDrawer_->openWithContent(QStringLiteral("互动乐理速查"),
                                    theoryGuidePage_,
                                    OverlayDrawer::Side::Right,
                                    620);
}

void PianoMainWindow::showPracticeSettingsPopover() {
    if (!practicePopover_ || !waterfallPage_ || !practiceSettingsBtn_) return;
    practicePopover_->syncState(waterfallPage_->practiceSettingsSnapshot());
    practicePopover_->showBelow(practiceSettingsBtn_);
}

void PianoMainWindow::showFreePlayAssistPopover() {
    if (!freeAssistPopover_ || !freeAssistBtn_) return;
    freeAssistPopover_->adjustSize();
    QPoint pt = freeAssistBtn_->mapToGlobal(QPoint(freeAssistBtn_->width() - freeAssistPopover_->width(),
                                                   freeAssistBtn_->height() + 6));
    if (QScreen* scr = QApplication::screenAt(pt)) {
        QRect avail = scr->availableGeometry();
        pt.setX(std::clamp(pt.x(), avail.left() + 8, avail.right() - freeAssistPopover_->width() - 8));
        pt.setY(std::clamp(pt.y(), avail.top() + 8, avail.bottom() - freeAssistPopover_->height() - 8));
    }
    freeAssistPopover_->move(pt);
    freeAssistPopover_->show();
    freeAssistPopover_->raise();
}

void PianoMainWindow::showAppearancePopover() {
    if (!appearancePopover_ || !appearanceBtn_) return;
    if (appearancePopover_->isVisible()) {
        appearancePopover_->hide();
        return;
    }
    appearancePopover_->setTheme(theme_);
    appearancePopover_->syncState(theme_, dangerAccent_);
    appearancePopover_->showBelow(appearanceBtn_);
}

void PianoMainWindow::showConnectPianoMenu(const QPoint& globalPos) {
    QMenu menu(this);

    QString devHeader = midi_.isConnected()
        ? QStringLiteral("● 已连接：%1").arg(QString::fromStdWString(midi_.currentDeviceName()))
        : QStringLiteral("○ 尚未检测到实体钢琴");
    QAction* hdr = menu.addAction(devHeader);
    hdr->setEnabled(false);
    menu.addSeparator();

    const SoundSourceMode srcMode = audio_.soundSourceMode();

    QAction* pcHeadphone = menu.addAction(QStringLiteral("耳机插在电脑上（电脑低延迟发声）"));
    pcHeadphone->setCheckable(true);
    pcHeadphone->setChecked(srcMode == SoundSourceMode::PcSynth && !pcKeyPlayEnabled_);
    connect(pcHeadphone, &QAction::triggered, this, [this]() {
        audio_.setSoundSourceMode(SoundSourceMode::PcSynth);
        if (!audio_.isRunning()) audio_.start(AudioDriverMode::WasapiShared, L"");
        if (midi_.isConnected() && pcKeyPlayEnabled_) setPcKeyPlayEnabled(false, false);
        updateTopStatusButtons();
        saveUserSettings();
        showNotice(QStringLiteral("已切至「耳机插在电脑上」：电脑本地低延迟发声"));
    });

    QAction* pianoHeadphone = menu.addAction(QStringLiteral("耳机插在电钢上（静默伴学，防回声）"));
    pianoHeadphone->setCheckable(true);
    pianoHeadphone->setChecked(srcMode == SoundSourceMode::PianoDirectMonitor);
    connect(pianoHeadphone, &QAction::triggered, this, [this]() {
        midi_.openPreferredOutput();
        audio_.setSoundSourceMode(SoundSourceMode::PianoDirectMonitor);
        if (pcKeyPlayEnabled_) setPcKeyPlayEnabled(false, false);
        updateTopStatusButtons();
        saveUserSettings();
        showNotice(QStringLiteral("已切至「耳机插在电钢上」：电脑静默伴学，防重音回声"));
    });

    QAction* pcKeyTry = menu.addAction(QStringLiteral("先用电脑键盘试玩"));
    pcKeyTry->setCheckable(true);
    pcKeyTry->setChecked(pcKeyPlayEnabled_);
    connect(pcKeyTry, &QAction::triggered, this, [this]() {
        audio_.setSoundSourceMode(SoundSourceMode::PcSynth);
        if (!audio_.isRunning()) audio_.start(AudioDriverMode::WasapiShared, L"");
        setPcKeyPlayEnabled(!pcKeyPlayEnabled_, true);
        updateTopStatusButtons();
        saveUserSettings();
    });

    menu.addSeparator();

    QAction* wizardAct = menu.addAction(QStringLiteral("打开 3 步连接钢琴向导…"));
    connect(wizardAct, &QAction::triggered, this, [this]() { openConnectPianoWizard(false); });

    QAction* fixAct = menu.addAction(QStringLiteral("没声音？一键排查…"));
    connect(fixAct, &QAction::triggered, this, &PianoMainWindow::openAudioTroubleshooter);

    menu.exec(globalPos);
}

void PianoMainWindow::showSettingsGearMenu(const QPoint& globalPos) {
    QMenu menu(this);

    QAction* recLibAct = menu.addAction(QStringLiteral("录音库与看谱复盘…"));
    connect(recLibAct, &QAction::triggered, this, &PianoMainWindow::openRecordingsLibrary);

    if (recorder_.hasRecording()) {
        QAction* playRecAct = menu.addAction(recorder_.isPlaying()
            ? QStringLiteral("■ 停止回放刚才录音")
            : QStringLiteral("▶ 回放刚才的录音"));
        connect(playRecAct, &QAction::triggered, this, [this]() {
            if (recorder_.isPlaying()) recorder_.stopPlayback();
            else recorder_.startPlayback();
            updateTopStatusButtons();
        });
        QAction* saveRecAct = menu.addAction(QStringLiteral("导出刚才录音为 .mid…"));
        connect(saveRecAct, &QAction::triggered, this, &PianoMainWindow::saveRecordingDialog);
    }

    QAction* statsAct = menu.addAction(QStringLiteral("练习统计与错音报告…"));
    connect(statsAct, &QAction::triggered, this, &PianoMainWindow::openPracticeStats);

    QAction* theoryAct = menu.addAction(QStringLiteral("乐理速查（滑出抽屉）"));
    connect(theoryAct, &QAction::triggered, this, &PianoMainWindow::openTheoryGuideDrawer);

    QAction* clipsAct = menu.addAction(QStringLiteral("片段书签、小节笔记与弱点分析…"));
    connect(clipsAct, &QAction::triggered, this, &PianoMainWindow::openClipsNotesDrawer);

    menu.addSeparator();

    QMenu* pcSub = menu.addMenu(QStringLiteral("电脑键盘试弹"));
    QAction* pcToggle = pcSub->addAction(pcKeyPlayEnabled_ ? QStringLiteral("关闭电脑键盘弹琴") : QStringLiteral("开启电脑键盘弹琴"));
    connect(pcToggle, &QAction::triggered, this, [this]() { setPcKeyPlayEnabled(!pcKeyPlayEnabled_, true); });
    pcSub->addSeparator();
    const std::pair<PcKeyLayout, QString> layouts[3] = {
        { PcKeyLayout::ThreeRow21,   QStringLiteral("三排 21 键自然排（推荐）") },
        { PcKeyLayout::AutoPiano61,  QStringLiteral("AutoPiano 标准 61 键") },
        { PcKeyLayout::DawChromatic, QStringLiteral("编曲黑白仿真排") }
    };
    for (const auto& [layId, label] : layouts) {
        QAction* a = pcSub->addAction(label);
        a->setCheckable(true);
        a->setChecked(pcKeyLayout_ == layId);
        connect(a, &QAction::triggered, this, [this, layId]() { setPcKeyLayout(layId, true); });
    }

    menu.addSeparator();

    QAction* hwAct = menu.addAction(QStringLiteral("硬件与手感（力度曲线 / 三踏板 / 琴键数）…"));
    connect(hwAct, &QAction::triggered, this, &PianoMainWindow::openHardwareSettings);

    QAction* pluginAct = menu.addAction(QStringLiteral("专业音源插件（CLAP 外接钢琴音源）…"));
    connect(pluginAct, &QAction::triggered, this, &PianoMainWindow::openPluginManager);

    QAction* advAudioAct = menu.addAction(QStringLiteral("高级音频设置…"));
    connect(advAudioAct, &QAction::triggered, this, &PianoMainWindow::openAudioSettings);

    menu.exec(globalPos);
}

void PianoMainWindow::openHardwareSettings() {
    HardwareSettingsDialog dlg(theme_, synth_.velocityCurveProfile(), keyboardKeyCount_, this);
    activeHardwareDlg_ = &dlg;
    dlg.updateLivePedals(midi_.getPedalState());
    connect(&dlg, &HardwareSettingsDialog::velocityProfileChanged, this, [this](const VelocityCurveProfile& p) {
        synth_.setVelocityCurveProfile(p);
        saveUserSettings();
    });
    connect(&dlg, &HardwareSettingsDialog::keyboardKeyCountChanged, this, [this](int keyCount) {
        applyKeyboardRange(keyCount, 0, true);
        saveUserSettings();
    });
    dlg.exec();
    activeHardwareDlg_ = nullptr;
}

void PianoMainWindow::openClipsNotesDrawer() {
    if (!overlayDrawer_ || !clipsNotesDrawer_ || !waterfallPage_) return;
    switchTab(1);
    waterfallPage_->syncClipsNotesDrawer(clipsNotesDrawer_);
    overlayDrawer_->openWithContent(QStringLiteral("片段书签 · 小节笔记 · 薄弱小节热力图"),
                                    clipsNotesDrawer_, OverlayDrawer::Side::Right, 440);
}

QString PianoMainWindow::pluginStateFilePath() const {
    return QFileInfo(settingsIniPath()).absolutePath() + "/plugin_state.bin";
}

void PianoMainWindow::saveActivePluginStateFile() const {
    IInstrumentPlugin* p = synthRouter_.activePlugin();
    if (!p || !synthRouter_.hasActivePlugin()) return;
    std::vector<uint8_t> bytes;
    if (!p->saveState(bytes) || bytes.empty()) return;
    QFile f(pluginStateFilePath());
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<qint64>(bytes.size()));
    }
}

bool PianoMainWindow::loadClapPlugin(const PluginDescriptor& desc, bool restoreSavedState) {
    if (pluginEditorWin_) pluginEditorWin_->closeEditor();

    std::wstring err;
    auto inst = ClapPluginInstance::create(desc, err);
    if (!inst) {
        showNotice(QStringLiteral("加载 CLAP 插件失败（已安全保持内置音源）：") + QString::fromStdWString(err), true);
        return false;
    }

    int sr = std::max(44100, audio_.sampleRate());
    if (!inst->activate(sr, 32, 2048)) {
        showNotice(QStringLiteral("激活 CLAP 插件失败（已安全保持内置音源）：") + QString::fromStdWString(inst->lastError()), true);
        return false;
    }

    if (restoreSavedState) {
        QFile f(pluginStateFilePath());
        if (f.open(QIODevice::ReadOnly)) {
            QByteArray raw = f.readAll();
            if (!raw.isEmpty()) {
                std::vector<uint8_t> bytes(raw.begin(), raw.end());
                inst->loadState(bytes);
            }
        }
    }

    if (!synthRouter_.setPlugin(std::move(inst))) {
        showNotice(QStringLiteral("挂载 CLAP 插件失败，已自动降级回本地钢琴音源"), true);
        return false;
    }

    audio_.setSoundSourceMode(SoundSourceMode::PcSynth);
    if (!audio_.isRunning()) audio_.start(AudioDriverMode::WasapiShared, L"");

    double latMs = synthRouter_.activePluginLatencyMs();
    showNotice(latMs > 0.1
        ? QStringLiteral("已启用 CLAP 音源：%1（延迟 %2 ms 已自动补偿）").arg(QString::fromStdWString(desc.name)).arg(latMs, 0, 'f', 1)
        : QStringLiteral("已启用 CLAP 音源：%1").arg(QString::fromStdWString(desc.name)));
    saveUserSettings();
    updateTopStatusButtons();
    return true;
}

void PianoMainWindow::unloadClapPlugin(bool announce) {
    saveActivePluginStateFile();
    if (pluginEditorWin_) pluginEditorWin_->closeEditor();
    synthRouter_.clearPlugin();
    if (announce) {
        showNotice(QStringLiteral("已停用外接插件，切回本地钢琴音源：") + QString::fromStdWString(synth_.activeSoundName()));
    }
    saveUserSettings();
    updateTopStatusButtons();
}

void PianoMainWindow::openPluginEditor() {
    IInstrumentPlugin* p = synthRouter_.activePlugin();
    if (!p || !synthRouter_.hasActivePlugin()) {
        showNotice(QStringLiteral("请先启用一个 CLAP 乐器插件"), true);
        return;
    }
    if (!pluginEditorWin_) {
        pluginEditorWin_ = new PluginEditorWindow(theme_, this);
    }
    if (!pluginEditorWin_->openForPlugin(p)) {
        showNotice(QStringLiteral("该插件未提供原生图形界面，可使用下方参数滑块调节"), true);
    }
}

void PianoMainWindow::openPluginManager() {
    PluginManagerDialog dlg(synthRouter_, customClapDirs_, theme_, this);
    connect(&dlg, &PluginManagerDialog::customSearchDirsChanged, this, [this](const QStringList& dirs) {
        customClapDirs_ = dirs;
        saveUserSettings();
    });
    connect(&dlg, &PluginManagerDialog::pluginLoadRequested, this, [this](const PluginDescriptor& desc) {
        loadClapPlugin(desc, false);
    });
    connect(&dlg, &PluginManagerDialog::pluginUnloadRequested, this, [this]() {
        unloadClapPlugin(true);
    });
    connect(&dlg, &PluginManagerDialog::openPluginEditorRequested, this, &PianoMainWindow::openPluginEditor);
    dlg.exec();
    saveActivePluginStateFile();
    saveUserSettings();
}

void PianoMainWindow::openConnectPianoWizard(bool isFirstLaunch) {
    if (waterfallPage_) waterfallPage_->pauseAndRelease();
    ConnectPianoWizard dlg(audio_, synth_, midi_, theme_, this);
    const int res = dlg.exec();

    // Persist wizardCompleted=true on both completion and skip so future launches never interrupt
    wizardCompleted_ = true;

    if (res == QDialog::Accepted) {
        auto choice = dlg.chosenMode();
        if (choice == WizardMonitorChoice::HeadphonesOnPc) {
            audio_.setSoundSourceMode(SoundSourceMode::PcSynth);
            if (!audio_.isRunning()) audio_.start(AudioDriverMode::WasapiShared, L"");
            if (midi_.isConnected() && pcKeyPlayEnabled_) setPcKeyPlayEnabled(false, false);
            showNotice(QStringLiteral("配置完成！耳机插电脑模式已就绪，开始练琴吧"));
        } else if (choice == WizardMonitorChoice::HeadphonesOnPiano) {
            midi_.openPreferredOutput();
            audio_.setSoundSourceMode(SoundSourceMode::PianoDirectMonitor);
            if (pcKeyPlayEnabled_) setPcKeyPlayEnabled(false, false);
            showNotice(QStringLiteral("配置完成！耳机插电钢静默伴学模式已就绪"));
        } else if (choice == WizardMonitorChoice::PlayWithPcKeyboard) {
            audio_.setSoundSourceMode(SoundSourceMode::PcSynth);
            if (!audio_.isRunning()) audio_.start(AudioDriverMode::WasapiShared, L"");
            setPcKeyPlayEnabled(true, false);
            showNotice(QStringLiteral("已开启电脑键盘试玩（Z–M / A–J / Q–U），随时可从右上角连接实体钢琴"));
        }
    } else if (isFirstLaunch && !midi_.isConnected()) {
        setPcKeyPlayEnabled(true, false);
        showNotice(QStringLiteral("已跳过向导并开启电脑键盘试玩，随时可点右上角「连接钢琴 ▾」重新连接"));
    }

    updateTopStatusButtons();
    saveUserSettings();
}

void PianoMainWindow::openAudioTroubleshooter() {
    AudioTroubleshooterDialog dlg(audio_, synth_, midi_, theme_, this);
    connect(&dlg, &AudioTroubleshooterDialog::openAdvancedAudioRequested, this, &PianoMainWindow::openAudioSettings);
    connect(&dlg, &AudioTroubleshooterDialog::settingsRepaired, this, [this](const QString& msg) {
        showNotice(msg);
        updateTopStatusButtons();
        saveUserSettings();
    });
    dlg.exec();
    updateTopStatusButtons();
}

} // namespace piano::qtui
