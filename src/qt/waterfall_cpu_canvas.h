#pragma once

#include "waterfall_scene.h"

#include <QWidget>
#include <vector>

namespace piano::qtui {

// Pure CPU QPainter fallback waterfall canvas (pixel-aligned to 88-key keyboard).
class WaterfallCpuCanvas : public QWidget {
    Q_OBJECT
public:
    explicit WaterfallCpuCanvas(QWidget* parent = nullptr);

    void setTheme(UiTheme t) { theme_ = t; update(); }
    void setShowLabels(bool show) { showLabels_ = show; update(); }
    void setShowSolfege(bool solfege) { showSolfege_ = solfege; update(); }
    void setAnimationsEnabled(bool on) { animationsEnabled_ = on; update(); }

    void setSceneSnapshot(const WaterfallSceneSnapshot& snap) {
        scene_ = snap;
        update();
    }

    void addHitBurst(int midiNote, bool isLeft);
    void tickAnimations(float dt);
    uint64_t renderedFrameCount() const { return renderedFrames_; }

signals:
    void seekRequested(double beat);
    void replayRequested();
    void nextLessonRequested();
    void loopWorstMeasureRequested(int measureIdx);

protected:
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    void scrubAtX(double x);

    UiTheme theme_ = UiTheme::ObsidianDark;
    WaterfallSceneSnapshot scene_;
    bool showLabels_ = true;
    bool showSolfege_ = false;
    bool animationsEnabled_ = true;
    bool scrubbing_ = false;
    float pulsePhase_ = 0.0f;
    std::vector<WaterfallHitBurst> bursts_;
    QRectF replayBtnRect_;
    QRectF nextBtnRect_;
    QRectF worstBtnRect_;
    uint64_t renderedFrames_ = 0;
};

} // namespace piano::qtui
