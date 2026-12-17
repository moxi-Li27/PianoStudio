#pragma once

#include "accompaniment/accompaniment_player.h"
#include "audio_engine.h"
#include "grand_staff_widget.h"
#include "midi_input.h"
#include "piano_keyboard_widget.h"
#include "plugins/instrument_plugin.h"
#include "plugins/synth_router.h"
#include "recorder.h"
#include "sight_reading_page.h"
#include "song_library.h"
#include "synth_engine.h"
#include "theme_tokens.h"
#include "theory_guide_page.h"
#include "waterfall_page.h"

#include <QMainWindow>
#include <QPointer>
#include <array>
#include <cstdint>
#include <map>
#include <unordered_map>
#include <vector>

class QFrame;
class QLabel;
class QPushButton;
class QStackedWidget;
class QTimer;

namespace piano::qtui {

class AppearancePopover;
class ChromeFrame;
class ClipsNotesDrawer;
class HardwareSettingsDialog;
class OverlayDrawer;
class PluginEditorWindow;
class PracticeSettingsPopover;
class SongLibraryDrawer;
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
    QFrame* buildFreePlayAssistPopover();
    QWidget* buildKeyboardHandleBar();

    void applyAppearance(UiTheme theme, bool dangerAccent, bool persist);
    void applyThemeToWidgets();
    void syncAppearanceUi();
    void switchTab(int index);
    void updateTopBarForMode();
    void updatePracticeControlsUi();
    void toggleKeyboardVisible();
    void selectScaleHelper(int scaleIndex, bool announce = true);
    void playDemoSequence(const std::vector<DemoNoteEvent>& events);
    void stopDemoNotes();

    // Drawers, popovers & menus
    void openSongLibraryDrawer();
    void openTheoryGuideDrawer();
    void openClipsNotesDrawer();
    void showPracticeSettingsPopover();
    void showFreePlayAssistPopover();
    void showAppearancePopover();
    void showConnectPianoMenu(const QPoint& globalPos);
    void showSettingsGearMenu(const QPoint& globalPos);
    void openConnectPianoWizard(bool isFirstLaunch = false);
    void openAudioTroubleshooter();

    void showMetronomeMenu(const QPoint& globalPos);
    void openQuickScoreImport();
    void openAudioAccompanimentDialog();
    void openRecordingsLibrary();
    void openPracticeStats();
    void reviewCurrentRecording();
    void playSavedRecordingFile(const QString& midiPath);
    void openAudioSettings();
    void openHardwareSettings();
    void openPluginManager();
    bool loadClapPlugin(const PluginDescriptor& desc, bool restoreSavedState = false);
    void unloadClapPlugin(bool announce = true);
    void openPluginEditor();
    void saveActivePluginStateFile() const;
    QString pluginStateFilePath() const;
    void applyKeyboardRange(int keyCount, int octaveOffset, bool announce = false);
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
    void loadAppearanceSettings();
    void saveAppearanceSettings();
    void loadUserSettings();
    void saveUserSettings();
    void updatePracticeSummary();
    void repositionFreePlayChordPill();

    PianoSynthEngine synth_;
    SynthRouter synthRouter_;
    AccompanimentPlayer accompaniment_;
    AudioEngine audio_;
    MidiInputManager midi_;
    MidiRecorder recorder_;
    SongLibrary songLibrary_;
    QStringList customClapDirs_;
    PluginEditorWindow* pluginEditorWin_ = nullptr;

    UiTheme theme_ = UiTheme::ConcertDark;
    bool dangerAccent_ = true;
    int activeTab_ = 0; // 0 = 自由弹, 1 = 练曲, 2 = 识谱练耳
    int selectedScaleIndex_ = 0;
    bool showNoteLabels_ = true;
    bool showSolfege_ = false;
    bool animationsEnabled_ = true;
    bool waterfallGpuEnabled_ = true;
    bool wizardCompleted_ = false;
    bool keyboardVisible_ = true;
    int keyboardKeyCount_ = 88;
    int keyboardOctaveOffset_ = 0;
    bool pcKeyPlayEnabled_ = false;
    PcKeyLayout pcKeyLayout_ = PcKeyLayout::ThreeRow21;
    int pcKeyBaseMidi_ = 48;
    bool pcSustainHeld_ = false;
    std::unordered_map<int, int> activePcKeys_;
    double lastTickSec_ = 0.0;
    double lastHotplugCheckSec_ = 0.0;

    // Minimalist 42px Top Header Widgets
    QPushButton* songDrawerBtn_ = nullptr;
    std::array<QPushButton*, 3> modeBtns_{};

    QPushButton* playPracticeBtn_ = nullptr;
    QPushButton* recBtn_ = nullptr;
    QFrame* speedCapsule_ = nullptr;
    QPushButton* speedMinusBtn_ = nullptr;
    QPushButton* speedValueBtn_ = nullptr;
    QPushButton* speedPlusBtn_ = nullptr;
    QFrame* metroCapsule_ = nullptr;
    QPushButton* metroToggleBtn_ = nullptr;
    QPushButton* metroMenuBtn_ = nullptr;
    QPushButton* practiceSettingsBtn_ = nullptr;
    QPushButton* freeAssistBtn_ = nullptr;

    QFrame* viewSegment_ = nullptr;
    QPushButton* viewSheetBtn_ = nullptr;
    QPushButton* viewRollingBtn_ = nullptr;
    QPushButton* viewWaterfallBtn_ = nullptr;
    QPushButton* connectPianoBtn_ = nullptr;
    QPushButton* appearanceBtn_ = nullptr;
    QPushButton* fullscreenBtn_ = nullptr;
    QPushButton* settingsGearBtn_ = nullptr;

    // Bottom keyboard collapse handle + adaptive octave shift controls
    QPushButton* keyboardHandleBtn_ = nullptr;
    QPushButton* kbOctDownBtn_ = nullptr;
    QLabel* kbRangeLbl_ = nullptr;
    QPushButton* kbOctUpBtn_ = nullptr;
    QPointer<HardwareSettingsDialog> activeHardwareDlg_;

    // Main stage & overlay components
    QStackedWidget* stageStack_ = nullptr;
    ChromeFrame* rootFrame_ = nullptr;
    QWidget* freePlayPage_ = nullptr;
    GrandStaffWidget* staffWidget_ = nullptr;
    WaterfallPage* waterfallPage_ = nullptr;
    SightReadingPage* sightReadingPage_ = nullptr;
    TheoryGuidePage* theoryGuidePage_ = nullptr; // Hosted inside OverlayDrawer
    PianoKeyboardWidget* pianoWidget_ = nullptr;

    OverlayDrawer* overlayDrawer_ = nullptr;
    SongLibraryDrawer* songLibraryDrawer_ = nullptr;
    ClipsNotesDrawer* clipsNotesDrawer_ = nullptr;
    PracticeSettingsPopover* practicePopover_ = nullptr;
    AppearancePopover* appearancePopover_ = nullptr;
    QFrame* freeAssistPopover_ = nullptr;

    // Floating FreePlay chord pill (zero layout squeeze)
    ChromeFrame* chordFloatPill_ = nullptr;
    QLabel* chordSymbolLbl_ = nullptr;
    QLabel* chordChineseLbl_ = nullptr;
    QLabel* chordNotesLbl_ = nullptr;
    QLabel* pedalLampLbl_ = nullptr;

    // FreePlay Assist Popover controls
    std::vector<QPushButton*> scaleChips_;
    VelocityMeterWidget* leftMeter_ = nullptr;
    VelocityMeterWidget* rightMeter_ = nullptr;
    ToggleSwitch* labelsSwitch_ = nullptr;
    ToggleSwitch* solfegeSwitch_ = nullptr;
    ToggleSwitch* animSwitch_ = nullptr;

    ToastBanner* toastBanner_ = nullptr;

    uint64_t demoGeneration_ = 0;
    std::vector<int> activeDemoNotes_;
    std::array<bool, 128> prevTheoryPressed_{};

    // Daily active practice stats & 7-day history + per-note weak-spot counts
    QString practiceDate_;
    double todayPracticeSec_ = 0.0;
    int practiceStreakDays_ = 1;
    int totalNotesPlayed_ = 0;
    float activePracticeGraceSec_ = 0.0f;
    QString practiceSummaryText_;
    std::map<QString, double> dailyHistorySec_;
    std::array<int, 128> noteErrorCounts_{};

    QTimer* uiTimer_ = nullptr;
    QString lastChordSym_;
};

} // namespace piano::qtui
