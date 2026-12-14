#include "main_window.h"
#include "plugins/clap/clap_scanner.h"
#include "toggle_switch.h"

#include <QCoreApplication>
#include <QDate>
#include <QDir>
#include <QFileInfo>
#include <QPushButton>
#include <QSettings>
#include <QStyle>

#include <algorithm>
#include <optional>
#include <string>

namespace piano::qtui {

QString PianoMainWindow::settingsIniPath() const {
    QString baseDir = QCoreApplication::applicationDirPath();
    QString projectDir = QDir(baseDir + "/..").exists("soundfonts") ? QDir(baseDir + "/..").absolutePath() : baseDir;
    return projectDir + "/settings.ini";
}

QString PianoMainWindow::recordingsDirPath() const {
    QString baseDir = QCoreApplication::applicationDirPath();
    QString projectDir = QDir(baseDir + "/..").exists("soundfonts") ? QDir(baseDir + "/..").absolutePath() : baseDir;
    return projectDir + "/recordings";
}

void PianoMainWindow::updatePracticeSummary() {
    int mins = static_cast<int>(todayPracticeSec_ / 60.0);
    practiceSummaryText_ = QStringLiteral("✦ 今日有效练琴 %1 分钟 · 连续打卡 %2 天 · 累计弹奏 %3 音")
                               .arg(mins).arg(practiceStreakDays_).arg(totalNotesPlayed_);
    if (waterfallPage_) {
        waterfallPage_->setPracticeSummaryText(practiceSummaryText_);
    }
}

void PianoMainWindow::loadAppearanceSettings() {
    const QString path = settingsIniPath();
    std::optional<std::string> style;
    std::optional<std::string> mode;
    std::optional<int> legacy;
    bool dangerAccent = true;

    if (QFileInfo::exists(path)) {
        QSettings s(path, QSettings::IniFormat);
        s.beginGroup("UI");
        if (s.contains("themeStyle")) {
            style = s.value("themeStyle").toString().toStdString();
        }
        if (s.contains("themeMode")) {
            mode = s.value("themeMode").toString().toStdString();
        }
        if (s.contains("theme")) {
            bool ok = false;
            const int value = s.value("theme").toInt(&ok);
            if (ok) legacy = value;
        }
        dangerAccent = s.value("dangerAccent", true).toBool();
        s.endGroup();
    }

    const UiTheme resolved = resolveStoredTheme(style, mode, legacy);
    applyAppearance(resolved, dangerAccent, false);
}

void PianoMainWindow::saveAppearanceSettings() {
    QSettings s(settingsIniPath(), QSettings::IniFormat);
    s.beginGroup("UI");
    s.setValue("themeStyle", QString::fromLatin1(themeStyleKey(themeStyleOf(theme_))));
    s.setValue("themeMode", QString::fromLatin1(themeModeKey(themeModeOf(theme_))));
    s.setValue("theme", legacyThemeMirror(theme_));
    s.setValue("themeSchema", 2);
    s.setValue("dangerAccent", dangerAccent_);
    s.endGroup();
    s.sync();
}

void PianoMainWindow::saveUserSettings() {
    QSettings s(settingsIniPath(), QSettings::IniFormat);

    s.beginGroup("UI");
    s.setValue("themeStyle", QString::fromLatin1(themeStyleKey(themeStyleOf(theme_))));
    s.setValue("themeMode", QString::fromLatin1(themeModeKey(themeModeOf(theme_))));
    s.setValue("theme", legacyThemeMirror(theme_));
    s.setValue("themeSchema", 2);
    s.setValue("dangerAccent", dangerAccent_);
    s.setValue("geometry", saveGeometry());
    s.setValue("keyboardVisible", keyboardVisible_);
    s.setValue("showNoteLabels", showNoteLabels_);
    s.setValue("showSolfege", showSolfege_);
    s.setValue("animationsEnabled", animationsEnabled_);
    s.setValue("waterfallGpuEnabled", waterfallGpuEnabled_);
    s.setValue("selectedScaleIndex", selectedScaleIndex_);
    s.setValue("pcKeyBaseMidi", pcKeyBaseMidi_);
    s.setValue("pcKeyLayout", static_cast<int>(pcKeyLayout_));
    s.setValue("keyboardKeyCount", keyboardKeyCount_);
    s.setValue("keyboardOctaveOffset", keyboardOctaveOffset_);
    s.endGroup();

    s.beginGroup("Wizard");
    s.setValue("wizardCompleted", wizardCompleted_);
    s.endGroup();

    auto m = audio_.getMetronomeState();
    s.beginGroup("Metronome");
    s.setValue("bpm", m.bpm);
    s.setValue("beatsPerBar", m.beatsPerBar);
    s.setValue("beatUnit", m.beatUnit);
    s.setValue("volumeDb", static_cast<double>(m.volumeDb));
    s.setValue("sound", static_cast<int>(m.sound));
    s.setValue("accentFirst", m.accentFirst);
    s.endGroup();

    s.beginGroup("Audio");
    s.setValue("driverMode", static_cast<int>(audio_.currentMode()));
    s.setValue("deviceId", QString::fromStdWString(audio_.currentDeviceId()));
    s.setValue("captureDeviceId", QString::fromStdWString(audio_.captureDeviceId()));
    s.setValue("soundSource", static_cast<int>(audio_.soundSourceMode()));
    s.setValue("builtinTimbre", static_cast<int>(synth_.builtinTimbre()));
    s.setValue("soundBankPath", synth_.hasSoundFont()
                   ? QString::fromStdWString(synth_.loadedSoundFontPath())
                   : QStringLiteral("builtin"));
    s.setValue("masterVolume", static_cast<double>(synth_.masterVolume()));
    s.setValue("reverb", static_cast<double>(synth_.reverbAmount()));
    s.setValue("velocityCurve", static_cast<int>(synth_.velocityCurve()));
    const auto vp = synth_.velocityCurveProfile();
    s.setValue("velocityPreset", static_cast<int>(vp.preset));
    s.setValue("velocityP1x", static_cast<double>(vp.p1x));
    s.setValue("velocityP1y", static_cast<double>(vp.p1y));
    s.setValue("velocityP2x", static_cast<double>(vp.p2x));
    s.setValue("velocityP2y", static_cast<double>(vp.p2y));
    s.setValue("transpose", synth_.transpose());
    s.endGroup();

    s.beginGroup("Plugins");
    s.setValue("customClapDirs", customClapDirs_);
    if (IInstrumentPlugin* p = synthRouter_.activePlugin(); p && synthRouter_.hasActivePlugin()) {
        s.setValue("activeClapPath", QString::fromStdWString(p->descriptor().binaryPath));
        s.setValue("activeClapId", QString::fromStdString(p->descriptor().id));
    } else {
        s.setValue("activeClapPath", QString());
        s.setValue("activeClapId", QString());
    }
    s.endGroup();

    QString todayIso = practiceDate_.isEmpty() ? QDate::currentDate().toString(Qt::ISODate) : practiceDate_;
    dailyHistorySec_[todayIso] = todayPracticeSec_;

    s.beginGroup("Practice");
    s.setValue("date", todayIso);
    s.setValue("todaySec", todayPracticeSec_);
    s.setValue("streakDays", practiceStreakDays_);
    s.setValue("totalNotes", totalNotesPlayed_);
    s.endGroup();

    s.beginGroup("PracticeHistory");
    QDate cutoff = QDate::currentDate().addDays(-14);
    for (const auto& kv : dailyHistorySec_) {
        QDate d = QDate::fromString(kv.first, Qt::ISODate);
        if (d.isValid() && d >= cutoff && kv.second > 0.1) {
            s.setValue(kv.first, kv.second);
        }
    }
    s.endGroup();

    s.beginGroup("NoteErrors");
    s.remove("");
    for (int m = 21; m <= 108; ++m) {
        if (noteErrorCounts_[m] > 0) {
            s.setValue(QString::number(m), noteErrorCounts_[m]);
        }
    }
    s.endGroup();
    s.sync();
}

void PianoMainWindow::loadUserSettings() {
    QString path = settingsIniPath();
    if (!QFileInfo::exists(path)) {
        practiceDate_ = QDate::currentDate().toString(Qt::ISODate);
        updatePracticeSummary();
        return;
    }
    QSettings s(path, QSettings::IniFormat);

    s.beginGroup("UI");
    QByteArray geom = s.value("geometry").toByteArray();
    if (!geom.isEmpty()) restoreGeometry(geom);

    keyboardVisible_ = s.value("keyboardVisible", true).toBool();
    if (pianoWidget_) pianoWidget_->setVisible(keyboardVisible_);
    if (keyboardHandleBtn_) {
        keyboardHandleBtn_->setText(keyboardVisible_
            ? QStringLiteral("▾ 收起琴键")
            : QStringLiteral("▴ 展开琴键"));
    }

    showNoteLabels_      = s.value("showNoteLabels", true).toBool();
    showSolfege_         = s.value("showSolfege", false).toBool();
    animationsEnabled_   = s.value("animationsEnabled", true).toBool();
    waterfallGpuEnabled_ = s.value("waterfallGpuEnabled", true).toBool();
    if (labelsSwitch_)  labelsSwitch_->setIsToggled(showNoteLabels_);
    if (solfegeSwitch_) solfegeSwitch_->setIsToggled(showSolfege_);
    if (animSwitch_)    animSwitch_->setIsToggled(animationsEnabled_);
    if (staffWidget_) {
        staffWidget_->setShowNoteLabels(showNoteLabels_);
        staffWidget_->setShowSolfege(showSolfege_);
        staffWidget_->setAnimationsEnabled(animationsEnabled_);
    }
    if (pianoWidget_) {
        pianoWidget_->setShowNoteLabels(showNoteLabels_);
        pianoWidget_->setShowSolfege(showSolfege_);
        pianoWidget_->setAnimationsEnabled(animationsEnabled_);
    }
    if (waterfallPage_) {
        waterfallPage_->setShowSolfege(showSolfege_);
        waterfallPage_->setAnimationsEnabled(animationsEnabled_);
        waterfallPage_->setGpuAccelerationEnabled(waterfallGpuEnabled_);
    }

    int scaleIdx = s.value("selectedScaleIndex", 0).toInt();
    if (scaleIdx > 0) selectScaleHelper(scaleIdx, false);
    pcKeyBaseMidi_ = std::clamp(s.value("pcKeyBaseMidi", 48).toInt(), 24, 72);
    pcKeyLayout_ = static_cast<PcKeyLayout>(std::clamp(s.value("pcKeyLayout", 0).toInt(), 0, 2));
    if (pianoWidget_) pianoWidget_->setPcKeyMap(pcKeyPlayEnabled_, pcKeyBaseMidi_, pcKeyLayout_);
    int savedKeyCount = s.value("keyboardKeyCount", 88).toInt();
    int savedOctOff = s.value("keyboardOctaveOffset", 0).toInt();
    applyKeyboardRange(savedKeyCount, savedOctOff, false);
    s.endGroup();

    s.beginGroup("Wizard");
    wizardCompleted_ = s.value("wizardCompleted", false).toBool();
    s.endGroup();

    s.beginGroup("Metronome");
    audio_.setMetronomeBpm(s.value("bpm", 90).toInt());
    audio_.setMetronomeTimeSig(s.value("beatsPerBar", 4).toInt(), s.value("beatUnit", 4).toInt());
    audio_.setMetronomeVolumeDb(static_cast<float>(s.value("volumeDb", -5.0).toDouble()));
    audio_.setMetronomeSound(static_cast<MetronomeSound>(std::clamp(s.value("sound", 0).toInt(), 0, 4)));
    audio_.setMetronomeAccent(s.value("accentFirst", true).toBool());
    s.endGroup();

    s.beginGroup("Audio");
    synth_.setMasterVolume(static_cast<float>(s.value("masterVolume", 0.90).toDouble()));
    synth_.setReverbAmount(static_cast<float>(s.value("reverb", 0.25).toDouble()));
    synth_.setVelocityCurve(static_cast<VelocityCurve>(std::clamp(s.value("velocityCurve", 1).toInt(), 0, 2)));
    if (s.contains("velocityPreset")) {
        VelocityCurveProfile vp = VelocityCurveProfile::fromPreset(
            static_cast<VelocityPreset>(std::clamp(s.value("velocityPreset", 1).toInt(), 0, 4)));
        if (vp.preset == VelocityPreset::Custom) {
            vp.p1x = static_cast<float>(s.value("velocityP1x", 0.33).toDouble());
            vp.p1y = static_cast<float>(s.value("velocityP1y", 0.31).toDouble());
            vp.p2x = static_cast<float>(s.value("velocityP2x", 0.67).toDouble());
            vp.p2y = static_cast<float>(s.value("velocityP2y", 0.66).toDouble());
            vp.clampControlPoints();
        }
        synth_.setVelocityCurveProfile(vp);
    }
    synth_.setTranspose(std::clamp(s.value("transpose", 0).toInt(), -12, 12));
    synth_.setBuiltinTimbre(static_cast<BuiltinTimbre>(std::clamp(s.value("builtinTimbre", 0).toInt(), 0, 2)));
    QString savedBank = s.value("soundBankPath", "").toString();
    if (savedBank == QStringLiteral("builtin")) {
        synth_.unloadSoundFont();
    } else if (!savedBank.isEmpty() && QFileInfo::exists(savedBank)) {
        std::wstring sfErr;
        synth_.loadSoundFont(savedBank.toStdWString(), sfErr);
    }

    int savedDrv = std::clamp(s.value("driverMode", 0).toInt(), 0, 2);
    QString savedDev = s.value("deviceId", "").toString();
    if (savedDrv != static_cast<int>(audio_.currentMode()) || !savedDev.isEmpty()) {
        if (!audio_.start(static_cast<AudioDriverMode>(savedDrv), savedDev.toStdWString())) {
            audio_.start(AudioDriverMode::WasapiShared); // safe fallback
        }
    }
    QString savedCapDev = s.value("captureDeviceId", "").toString();
    audio_.setCaptureDeviceId(savedCapDev.toStdWString());
    int savedSrc = std::clamp(s.value("soundSource", 0).toInt(), 0, 2);
    audio_.setSoundSourceMode(static_cast<SoundSourceMode>(savedSrc));
    s.endGroup();

    s.beginGroup("Plugins");
    customClapDirs_ = s.value("customClapDirs").toStringList();
    QString savedClapPath = s.value("activeClapPath", "").toString();
    QString savedClapId = s.value("activeClapId", "").toString();
    s.endGroup();
    if (!savedClapPath.isEmpty() && QFileInfo::exists(savedClapPath)) {
        auto found = ClapScanner::scanFile(savedClapPath.toStdWString());
        for (const auto& d : found) {
            if (savedClapId.isEmpty() || QString::fromStdString(d.id) == savedClapId) {
                loadClapPlugin(d, true);
                break;
            }
        }
    }

    s.beginGroup("Practice");
    QString todayStr = QDate::currentDate().toString(Qt::ISODate);
    QString savedDate = s.value("date", "").toString();
    totalNotesPlayed_ = s.value("totalNotes", 0).toInt();
    if (savedDate == todayStr) {
        practiceDate_ = todayStr;
        todayPracticeSec_ = s.value("todaySec", 0.0).toDouble();
        practiceStreakDays_ = std::max(1, s.value("streakDays", 1).toInt());
    } else {
        practiceDate_ = todayStr;
        todayPracticeSec_ = 0.0;
        QDate prevD = QDate::fromString(savedDate, Qt::ISODate);
        if (prevD.isValid() && prevD.daysTo(QDate::currentDate()) == 1) {
            practiceStreakDays_ = s.value("streakDays", 1).toInt() + 1;
        } else {
            practiceStreakDays_ = 1;
        }
    }
    s.endGroup();
    s.beginGroup("PracticeHistory");
    for (const QString& k : s.childKeys()) {
        dailyHistorySec_[k] = std::max(0.0, s.value(k, 0.0).toDouble());
    }
    s.endGroup();
    dailyHistorySec_[todayStr] = todayPracticeSec_;

    s.beginGroup("NoteErrors");
    noteErrorCounts_.fill(0);
    for (const QString& k : s.childKeys()) {
        bool ok = false;
        int m = k.toInt(&ok);
        if (ok && m >= 21 && m <= 108) {
            noteErrorCounts_[m] = std::max(0, s.value(k, 0).toInt());
        }
    }
    s.endGroup();
    updatePracticeSummary();

    updateTopStatusButtons();
}

} // namespace piano::qtui
