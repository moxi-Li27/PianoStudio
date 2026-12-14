#pragma once

#include "sheet_music_widget.h"
#include "sheet_overlay_layer.h"
#include "song_library.h"
#include "theme_tokens.h"

#include <QWidget>
#include <vector>

namespace piano::qtui {

// Horizontal single-line continuous rolling grand staff score (横版单行连续滚谱模式).
// Completely independent class — zero bloat in sheet_music_widget.cpp!
class RollingScoreWidget : public QWidget {
    Q_OBJECT
public:
    explicit RollingScoreWidget(QWidget* parent = nullptr);

    void setTheme(UiTheme theme);
    void setZoomScale(float scale);
    void setShowLabels(bool show);
    void setOverlayConfig(const SheetOverlayConfig& cfg);

    void setSceneData(const SongData* song,
                      const std::vector<SheetNoteRenderState>& noteStates,
                      const std::vector<int>& wrongLiveNotes,
                      double currentBeat,
                      double loopA,
                      double loopB,
                      bool isWaiting,
                      int countInBeatLeft,
                      const QString& timingText,
                      int timingState);

signals:
    void seekRequested(double beat);

protected:
    void paintEvent(QPaintEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

private:
    float playheadX() const;
    float pxPerBeat() const;

    UiTheme theme_ = UiTheme::ObsidianDark;
    float zoomScale_ = 1.0f;
    bool showLabels_ = true;
    SheetOverlayConfig overlayCfg_{};

    const SongData* song_ = nullptr;
    std::vector<SheetNoteRenderState> states_;
    std::vector<int> wrongNotes_;
    double currentBeat_ = -1.5;
    double loopA_ = -1.0;
    double loopB_ = -1.0;
    bool isWaiting_ = false;
    int countInBeatLeft_ = 0;
    QString timingText_;
    int timingState_ = 0;
};

} // namespace piano::qtui
