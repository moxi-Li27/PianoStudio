#pragma once

#include "waterfall_scene.h"

#include <QFont>
#include <QOpenGLBuffer>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLWidget>

#include <cstdint>
#include <vector>

namespace piano::qtui {

// GPU Hardware-Accelerated Waterfall Canvas (QOpenGLWidget + Single-Draw-Call SDF Shader).
// Automatically emits gpuInitFailed() if the host OpenGL driver cannot compile the shader,
// allowing WaterfallPage to fall back seamlessly to WaterfallCpuCanvas.
class WaterfallGpuCanvas : public QOpenGLWidget, protected QOpenGLFunctions {
    Q_OBJECT
public:
    explicit WaterfallGpuCanvas(QWidget* parent = nullptr);
    ~WaterfallGpuCanvas() override;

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
    bool isGpuReady() const { return gpuReady_; }
    QString rendererInfo() const { return rendererInfo_; }
    uint64_t renderedFrameCount() const { return renderedFrames_; }

signals:
    void seekRequested(double beat);
    void replayRequested();
    void nextLessonRequested();
    void loopWorstMeasureRequested(int measureIdx);
    void gpuInitFailed(const QString& reason);

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;

    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    struct GpuQuadVert {
        float x, y;
        float lx, ly;
        float hw, hh;
        float radius;
        float borderW;
        float gradT;
        float r0, g0, b0, a0;
        float r1, g1, b1, a1;
        float br, bg, bb, ba;
        float pulse; // signed: >0 = fill+border pulse (hit), <0 = border-only pulse (waiting)
    };

    struct PendingTextLabel {
        QRectF rect;
        QString text;
        bool isBar = false;
    };

    void pushQuad(float x, float y, float w, float h,
                  float radius, float borderW,
                  const QColor& col0, const QColor& col1,
                  const QColor& borderCol, float pulse = 0.0f);
    void scrubAtX(double x);

    static constexpr int kMaxBatchQuads = 4096;

    UiTheme theme_ = UiTheme::ConcertDark;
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

    // OpenGL resources
    bool gpuReady_ = false;
    QString rendererInfo_;
    uint64_t renderedFrames_ = 0;
    QOpenGLShaderProgram shader_;
    QOpenGLBuffer vbo_{ QOpenGLBuffer::VertexBuffer };
    QOpenGLBuffer ebo_{ QOpenGLBuffer::IndexBuffer };
    int uViewportLoc_ = -1;
    int uDprLoc_ = -1;
    int uCornerScaleLoc_ = -1;
    int uPulseColorLoc_ = -1;
    int uPulseFgLoc_ = -1;
    int attrPos_ = -1;
    int attrLocal_ = -1;
    int attrHalfSize_ = -1;
    int attrStyle_ = -1;
    int attrCol0_ = -1;
    int attrCol1_ = -1;
    int attrBorderCol_ = -1;
    int attrPulse_ = -1;

    // Pre-reserved per-frame scratch buffers (zero steady-state heap allocations)
    std::vector<GpuQuadVert> verts_;
    std::vector<PendingTextLabel> pendingLabels_;
    QFont barFont_{ "Microsoft YaHei UI", 8, QFont::DemiBold };
    QFont noteFont_{ "Microsoft YaHei UI", 8, QFont::Bold };
};

} // namespace piano::qtui
