#pragma once

#include "audio_engine.h"
#include "grand_staff_widget.h"
#include "midi_input.h"
#include "piano_keyboard_widget.h"
#include "recorder.h"
#include "sight_reading_page.h"
#include "song_library.h"
#include "synth_engine.h"
#include "theme_tokens.h"
#include "theory_guide_page.h"
#include "waterfall_page.h"

#include <QMainWindow>
#include <array>
#include <cstdint>
#include <map>
#include <unordered_map>
#include <vector>

class QLabel;
class QPushButton;
class QStackedWidget;
class QTimer;

namespace piano::qtui {

class ToastBanner;
class ToggleSwitch;
class VelocityMeterWidget;

class PianoMainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit PianoMainWindow(QWidget* parent = nullptr);
    ~PianoMainWindow() override;

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    bool focusNextPrevChild(bool next) override;
    void changeEvent(QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    void setupEngines();
    void buildUi();
    QWidget* buildTopHeaderBar();
    QWidget* buildFreePlayPage();
    QWidget* buildPlaceholderPage(const QString& title, const QString& desc);

    void applyTheme(UiTheme theme);
    void applyWindowsTitleBarTheme(UiTheme theme);
    void switchTab(int index);
    void selectScaleHelper(int scaleIndex, bool announce = true);
    void playDemoSequence(const std::vector<DemoNoteEvent>& events);
    void stopDemoNotes();

    void showMetronomeMenu(const QPoint& globalPos);
    void openQuickScoreImport();
    void openRecordingsLibrary();
    void openPracticeStats();
    void reviewCurrentRecording();
    void playSavedRecordingFile(const QString& midiPath);
    void openAudioSettings();
    void openSoundFontDialog();
    void autoLoadSoundFont();
    void loadSoundFontFile(const QString& path);
    void saveRecordingDialog();
    void toggleFullscreenMode();
    void showPcKeyMenu(const QPoint& globalPos);
    void setPcKeyPlayEnabled(bool enabled, bool announce = true);
    void setPcKeyLayout(PcKeyLayout layout, bool announce = true);
    void releaseAllPcKeys();
    int mapQtKeyToCanonicalSlot(int qtKey) const;
    int slotToMidiNote(int slot, bool shiftHeld) const;
    void showNotice(const QString& msg, bool isWarning = false);

    void onUiTick();
    void updateTopStatusButtons();
    QString settingsIniPath() const;
    QString recordingsDirPath() const;
    void loadUserSettings();
    void saveUserSettings();
    void updatePracticeSummary();

    PianoSynthEngine synth_;
    AudioEngine audio_;
    MidiInputManager midi_;
    MidiRecorder recorder_;
    SongLibrary songLibrary_;

    UiTheme theme_ = UiTheme::ObsidianDark;
    int activeTab_ = 0;
    int selectedScaleIndex_ = 0;
    bool showNoteLabels_ = true;
    bool showSolfege_ = false;
    bool animationsEnabled_ = true;
    bool waterfallGpuEnabled_ = true;
    bool keyboardVisible_ = true;
    bool pcKeyPlayEnabled_ = false;
    PcKeyLayout pcKeyLayout_ = PcKeyLayout::ThreeRow21;
    int pcKeyBaseMidi_ = 48; // C3..B5 (ThreeRow21) / C3..E5 (DawChromatic)
    bool pcSustainHeld_ = false;
    std::unordered_map<int, int> activePcKeys_;
    double lastTickSec_ = 0.0;
    double lastHotplugCheckSec_ = 0.0;

    // Header widgets
    std::array<QPushButton*, 4> navBtns_{};
    QPushButton* recBtn_ = nullptr;
    QPushButton* playRecBtn_ = nullptr;
    QPushButton* saveRecBtn_ = nullptr;
    QPushButton* metroToggleBtn_ = nullptr;
    QPushButton* metroMenuBtn_ = nullptr;
    QPushButton* audioStatusBtn_ = nullptr;
    QPushButton* pcKeyBtn_ = nullptr;
    QPushButton* keyboardToggleBtn_ = nullptr;
    QPushButton* themeBtn_ = nullptr;
    QPushButton* fullscreenBtn_ = nullptr;

    // Main stage & keyboard
    QStackedWidget* stageStack_ = nullptr;
    GrandStaffWidget* staffWidget_ = nullptr;
    SightReadingPage* sightReadingPage_ = nullptr;
    WaterfallPage* waterfallPage_ = nullptr;
    TheoryGuidePage* theoryGuidePage_ = nullptr;
    PianoKeyboardWidget* pianoWidget_ = nullptr;

    uint64_t demoGeneration_ = 0;
    std::vector<int> activeDemoNotes_;
    std::array<bool, 128> prevTheoryPressed_{};

    // Daily active practice stats & 7-day history + per-note weak-spot counts
    QString practiceDate_;
    double todayPracticeSec_ = 0.0;
    int practiceStreakDays_ = 1;
    int totalNotesPlayed_ = 0;
    float activePracticeGraceSec_ = 0.0f;
    std::map<QString, double> dailyHistorySec_;
    std::array<int, 128> noteErrorCounts_{};

    // Right inspector widgets
    QLabel* chordSymbolLbl_ = nullptr;
    QLabel* chordChineseLbl_ = nullptr;
    QLabel* chordNotesLbl_ = nullptr;
    std::vector<QPushButton*> scaleChips_;
    VelocityMeterWidget* leftMeter_ = nullptr;
    VelocityMeterWidget* rightMeter_ = nullptr;
    QLabel* pedalLampLbl_ = nullptr;
    ToggleSwitch* labelsSwitch_ = nullptr;
    ToggleSwitch* solfegeSwitch_ = nullptr;
    ToggleSwitch* animSwitch_ = nullptr;
    ToastBanner* toastBanner_ = nullptr;

    QTimer* uiTimer_ = nullptr;
    QString lastChordSym_;
};

} // namespace piano::qtui
