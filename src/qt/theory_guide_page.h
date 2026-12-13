#pragma once

#include "theme_tokens.h"

#include <QWidget>
#include <array>
#include <functional>
#include <vector>

class QPushButton;
class QStackedWidget;
class QLabel;

namespace piano::qtui {

struct DemoNoteEvent {
    int midiNote = 60;
    int velocity = 90;
    int startMs = 0;
    int durationMs = 400;
};

class LiveDynamicGaugeWidget;
class SymbolCanvasWidget;

class TheoryGuidePage : public QWidget {
    Q_OBJECT
public:
    explicit TheoryGuidePage(QWidget* parent = nullptr);

    void setTheme(UiTheme theme);
    void onLiveNoteVelocity(int midiNote, int velocity);
    void tick(float dt);

signals:
    void demoSequenceRequested(const std::vector<DemoNoteEvent>& events);
    void scaleHighlightRequested(int scaleIndex);
    void metronomePreviewRequested(int beatsPerBar, int beatUnit, int bpm);

private:
    enum class SymbolKind {
        TrebleClef, BassClef, GrandBrace, MiddleCLedger,
        Sharp, Flat, Natural,
        KeyC, KeyG, KeyD, KeyF, KeyBb, KeyAm,
        WholeNote, HalfNote, QuarterNote, EighthNote, SixteenthNote, DottedHalf, RestsGroup,
        Time44, Time34, Time24, Time68,
        DynPP, DynP, DynMP, DynMF, DynF, DynFF, Crescendo, Diminuendo,
        SlurVsTie, Staccato, Accent, Fermata, PedalMark, RepeatBar, VoltaBrackets
    };

    void buildUi();
    void switchCategory(int index);
    QWidget* createCategoryScrollPage(const std::vector<QWidget*>& cards, QWidget* topBanner = nullptr);
    QWidget* createSymbolCard(SymbolKind kind,
                              const QString& title,
                              const QString& badge,
                              const QString& plainDesc,
                              const QString& actionText = QString(),
                              std::function<void()> onAction = nullptr);

    UiTheme theme_ = UiTheme::ObsidianDark;
    int activeCategory_ = 0;
    std::array<QPushButton*, 6> catBtns_{};
    QStackedWidget* catStack_ = nullptr;
    LiveDynamicGaugeWidget* dynGauge_ = nullptr;
    std::vector<SymbolCanvasWidget*> canvases_;
};

} // namespace piano::qtui
