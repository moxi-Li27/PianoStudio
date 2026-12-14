#pragma once

#include "sheet_overlay_layer.h"
#include "song_library.h"
#include "theme_tokens.h"

#include <QWidget>
#include <QString>
#include <vector>

namespace piano::qtui {

enum class SheetDisplayMode {
    FullScore = 0,      // 整曲多行纸质乐谱排版（可滚动全览、点小节跳转、自动翻页）
    ScrollingStrip = 1  // 单行水平滚动大谱表（配合底部瀑布流双模对照）
};

struct SheetNoteRenderState {
    bool hit = false;
    bool isAuto = false;
    bool isWaiting = false;
};

class SheetMusicWidget : public QWidget {
    Q_OBJECT
public:
    explicit SheetMusicWidget(QWidget* parent = nullptr);

    void setDisplayMode(SheetDisplayMode mode);
    void setTheme(UiTheme theme);
    void setShowLabels(bool show);
    void setShowSolfege(bool solfege);
    void setZoomScale(float scale);
    float zoomScale() const { return zoomScale_; }
    void setTwoPageSpread(bool enabled);
    bool twoPageSpread() const { return twoPageSpread_; }
    void setOverlayConfig(const SheetOverlayConfig& cfg) { overlayCfg_ = cfg; update(); }

    void setSceneData(const SongData* song,
                      const std::vector<SheetNoteRenderState>& noteStates,
                      const std::vector<int>& measureMistakes,
                      const std::vector<int>& wrongLiveNotes,
                      double currentBeat,
                      double loopA,
                      double loopB,
                      bool playing,
                      bool isWaiting,
                      int countInBeatLeft,
                      const QString& timingText,
                      int timingState, // -1=early, 0=good/none, +1=late
                      const QString& repeatPassText,
                      bool finished,
                      bool isDemoMode,
                      int accuracyPct,
                      int starsEarned,
                      int worstMeasureIdx,
                      int worstMeasureMistakes);

    void scrollByPages(int deltaPages);
    void resetScroll();

signals:
    void seekRequested(double beat);
    void replayRequested();
    void nextOrPracticeRequested();
    void loopWorstMeasureRequested(int measureIdx);

protected:
    void paintEvent(QPaintEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    struct MeasureBox {
        int measureIdx = 0;
        double startBeat = 0.0;
        QRectF rect;
    };

    void paintFullScore(QPainter& p, const DesignPalette& pal);
    void paintScrollingStrip(QPainter& p, const DesignPalette& pal);
    void paintStatusOverlays(QPainter& p, const DesignPalette& pal);

    void drawGrandBrace(QPainter& p, float x, float topY, float botY, const QColor& col) const;
    void drawTrebleClef(QPainter& p, float x, float gLineY, float s, const QColor& col) const;
    void drawBassClef(QPainter& p, float x, float fLineY, float s, const QColor& col) const;
    void drawKeySignature(QPainter& p, float x, float trebleE4Y, float bassA3Y, float stepH,
                          int fifths, const QColor& col) const;
    void drawEngravedNote(QPainter& p, float nx, float ny, int step, int acc, double durBeat,
                          bool isBass, int finger, int midiNote, bool preferFlats,
                          float stepH, float midY, float trebleE4Y, float bassA3Y,
                          const DesignPalette& pal, const QColor& col, bool glowRing) const;

    SheetDisplayMode mode_ = SheetDisplayMode::FullScore;
    UiTheme theme_ = UiTheme::ObsidianDark;
    bool showLabels_ = true;
    bool showSolfege_ = false;
    SheetOverlayConfig overlayCfg_{};

    const SongData* song_ = nullptr;
    std::vector<SheetNoteRenderState> states_;
    std::vector<int> measureMistakes_;
    std::vector<int> wrongNotes_;

    double currentBeat_ = -1.5;
    double loopA_ = -1.0;
    double loopB_ = -1.0;
    bool playing_ = false;
    bool isWaiting_ = false;
    int countInBeatLeft_ = 0;
    QString timingText_;
    int timingState_ = 0;
    QString repeatPassText_;
    float zoomScale_ = 1.0f;
    bool twoPageSpread_ = true;

    bool finished_ = false;
    bool isDemoMode_ = false;
    int accuracyPct_ = 100;
    int starsEarned_ = 0;
    int worstMeasureIdx_ = -1;
    int worstMeasureMistakes_ = 0;

    float scrollY_ = 0.0f;
    float maxScrollY_ = 0.0f;
    int hoveredMeasureIdx_ = -1;
    std::vector<MeasureBox> measureBoxes_;
    QRectF replayBtnRect_;
    QRectF nextBtnRect_;
    QRectF worstBtnRect_;
};

} // namespace piano::qtui
