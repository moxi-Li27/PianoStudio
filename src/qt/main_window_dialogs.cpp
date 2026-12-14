#include "main_window.h"
#include "audio_settings_dialog.h"
#include "practice_stats_dialog.h"
#include "recordings_dialog.h"
#include "score_import_dialog.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QMenu>
#include <QPushButton>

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
            switchTab(2);
            if (dlg.importedCount() > 1) {
                showNotice(QStringLiteral("已成功导入 %1 首曲谱至「我的教材」书架！").arg(dlg.importedCount()));
            }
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
            waterfallPage_->toggleViewShortcut(); // ensure easy visual check
            switchTab(2);
            showNotice(QStringLiteral("已将历史录音载入复盘视图（可自由切换瀑布流/整曲五线谱）"));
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
        switchTab(2);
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
    connect(&dlg, &AudioSettingsDialog::waterfallGpuToggled, this, [this](bool enabled) {
        waterfallGpuEnabled_ = enabled;
        if (waterfallPage_) waterfallPage_->setGpuAccelerationEnabled(enabled);
        saveUserSettings();
    });
    connect(&dlg, &AudioSettingsDialog::settingsChanged, this, [this](const QString& msg) {
        showNotice(msg);
        updateTopStatusButtons();
        saveUserSettings();
    });
    dlg.exec();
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

} // namespace piano::qtui
