#include "waterfall_gpu_canvas.h"
#include "piano_keyboard_widget.h"

#include <QMouseEvent>
#include <QPainter>
#include <QStaticText>
#include <QVector4D>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <unordered_map>

namespace piano::qtui {

namespace {

const char* kVertexShaderSrc = R"(
#version 120
attribute vec2 aPos;
attribute vec2 aLocal;
attribute vec2 aHalfSize;
attribute vec3 aStyle;     // x=radius, y=borderW, z=gradT
attribute vec4 aCol0;
attribute vec4 aCol1;
attribute vec4 aBorderCol;
attribute float aPulse;    // signed: >0 fill+border pulse, <0 border-only pulse

uniform vec2 uViewport;

varying vec2 vLocal;
varying vec2 vHalfSize;
varying vec3 vStyle;
varying vec4 vCol0;
varying vec4 vCol1;
varying vec4 vBorderCol;
varying float vPulse;

void main() {
    vec2 ndc;
    ndc.x = (aPos.x / max(uViewport.x, 1.0)) * 2.0 - 1.0;
    ndc.y = 1.0 - (aPos.y / max(uViewport.y, 1.0)) * 2.0;
    gl_Position = vec4(ndc, 0.0, 1.0);
    vLocal = aLocal;
    vHalfSize = aHalfSize;
    vStyle = aStyle;
    vCol0 = aCol0;
    vCol1 = aCol1;
    vBorderCol = aBorderCol;
    vPulse = aPulse;
}
)";

const char* kFragmentShaderSrc = R"(
#version 120
uniform float uDpr;
uniform float uCornerScale;
uniform vec4 uPulseColor;
uniform vec4 uPulseFg;

varying vec2 vLocal;
varying vec2 vHalfSize;
varying vec3 vStyle;
varying vec4 vCol0;
varying vec4 vCol1;
varying vec4 vBorderCol;
varying float vPulse;

void main() {
    float radius = min(vStyle.x * uCornerScale, min(vHalfSize.x, vHalfSize.y));
    float borderW = vStyle.y;
    float gradT = clamp(vStyle.z, 0.0, 1.0);

    vec2 q = abs(vLocal) - (vHalfSize - vec2(radius));
    float dist = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;

    float aa = max(0.65, 1.0 / max(uDpr, 1.0));
    float outerAlpha = 1.0 - smoothstep(-aa * 0.5, aa * 0.5, dist);
    if (outerAlpha <= 0.002) discard;

    float pulse = clamp(vPulse, -1.0, 1.0);
    float pulseFill = max(pulse, 0.0);
    float pulseBorder = abs(pulse);

    vec4 fillCol = mix(vCol0, vCol1, gradT);
    fillCol = mix(fillCol, vec4(uPulseColor.rgb, fillCol.a), pulseFill);
    vec4 borderCol = mix(vBorderCol, vec4(uPulseFg.rgb, 1.0), pulseBorder);
    vec4 finalCol = fillCol;
    if (borderW > 0.05) {
        float innerMask = 1.0 - smoothstep(-borderW - aa * 0.5, -borderW + aa * 0.5, dist);
        finalCol = mix(borderCol, fillCol, innerMask);
    }
    gl_FragColor = vec4(finalCol.rgb, finalCol.a * outerAlpha);
}
)";

} // namespace

WaterfallGpuCanvas::WaterfallGpuCanvas(QWidget* parent) : QOpenGLWidget(parent) {
    setMinimumHeight(180);
    setMouseTracking(true);
    setUpdateBehavior(QOpenGLWidget::NoPartialUpdate);
    verts_.reserve(1024 * 4);
    pendingLabels_.reserve(256);
}

WaterfallGpuCanvas::~WaterfallGpuCanvas() {
    if (context()) {
        makeCurrent();
        vbo_.destroy();
        ebo_.destroy();
        doneCurrent();
    }
}

void WaterfallGpuCanvas::addHitBurst(int midiNote, bool isLeft) {
    if (!animationsEnabled_ || !themeSpec(theme_).showWaterfallBursts) return;
    bursts_.push_back({ midiNote, isLeft, 0.0f });
}

void WaterfallGpuCanvas::tickAnimations(float dt) {
    pulsePhase_ += dt * 5.0f;
    if (pulsePhase_ > 6.283185f) pulsePhase_ -= 6.283185f;
    for (auto& b : bursts_) b.age += dt;
    bursts_.erase(std::remove_if(bursts_.begin(), bursts_.end(),
                                 [](const WaterfallHitBurst& b) { return b.age >= 0.45f; }),
                  bursts_.end());
}

void WaterfallGpuCanvas::wheelEvent(QWheelEvent* event) {
    if (!scene_.song) return;
    double delta = (event->angleDelta().y() > 0) ? -1.0 : 1.0;
    double target = std::clamp(scene_.currentBeat + delta, -1.5, std::max(0.0, scene_.song->totalBeats));
    emit seekRequested(target);
    event->accept();
}

void WaterfallGpuCanvas::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || !scene_.song) return;
    if (scene_.finished) {
        if (replayBtnRect_.contains(event->position())) {
            emit replayRequested();
            return;
        }
        if (nextBtnRect_.contains(event->position())) {
            emit nextLessonRequested();
            return;
        }
        if (scene_.worstMeasureIdx >= 0 && worstBtnRect_.contains(event->position())) {
            emit loopWorstMeasureRequested(scene_.worstMeasureIdx);
            return;
        }
    }
    if (event->position().y() <= 18.0 && scene_.song->totalBeats > 0.0) {
        scrubbing_ = true;
        scrubAtX(event->position().x());
    }
}

void WaterfallGpuCanvas::mouseMoveEvent(QMouseEvent* event) {
    if (scrubbing_ && scene_.song && scene_.song->totalBeats > 0.0) {
        scrubAtX(event->position().x());
    }
}

void WaterfallGpuCanvas::mouseReleaseEvent(QMouseEvent*) {
    scrubbing_ = false;
}

void WaterfallGpuCanvas::scrubAtX(double x) {
    std::array<PianoKeyboardWidget::KeyColumn, 128> cols{};
    PianoKeyboardWidget::computeKeyColumns(static_cast<float>(width()), cols);
    int minM = PianoKeyboardWidget::visibleMinMidi();
    int maxM = PianoKeyboardWidget::visibleMaxMidi();
    double left = cols[minM].x;
    double span = std::max(10.0, static_cast<double>(cols[maxM].x + cols[maxM].width - cols[minM].x));
    double frac = std::clamp((x - left) / span, 0.0, 1.0);
    emit seekRequested(frac * scene_.song->totalBeats);
}

void WaterfallGpuCanvas::initializeGL() {
    initializeOpenGLFunctions();
    const char* rend = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    const char* ver  = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    rendererInfo_ = QString("%1 (%2)")
                        .arg(rend ? QString::fromLatin1(rend) : QStringLiteral("Unknown GPU"))
                        .arg(ver ? QString::fromLatin1(ver) : QStringLiteral("OpenGL"));

    if (!shader_.addShaderFromSourceCode(QOpenGLShader::Vertex, kVertexShaderSrc) ||
        !shader_.addShaderFromSourceCode(QOpenGLShader::Fragment, kFragmentShaderSrc) ||
        !shader_.link()) {
        gpuReady_ = false;
        emit gpuInitFailed(QStringLiteral("OpenGL 着色器编译失败，已自动回退 CPU 渲染"));
        return;
    }

    uViewportLoc_  = shader_.uniformLocation("uViewport");
    uDprLoc_       = shader_.uniformLocation("uDpr");
    uCornerScaleLoc_ = shader_.uniformLocation("uCornerScale");
    uPulseColorLoc_  = shader_.uniformLocation("uPulseColor");
    uPulseFgLoc_     = shader_.uniformLocation("uPulseFg");
    attrPos_       = shader_.attributeLocation("aPos");
    attrLocal_     = shader_.attributeLocation("aLocal");
    attrHalfSize_  = shader_.attributeLocation("aHalfSize");
    attrStyle_     = shader_.attributeLocation("aStyle");
    attrCol0_      = shader_.attributeLocation("aCol0");
    attrCol1_      = shader_.attributeLocation("aCol1");
    attrBorderCol_ = shader_.attributeLocation("aBorderCol");
    attrPulse_     = shader_.attributeLocation("aPulse");

    if (!vbo_.create() || !ebo_.create()) {
        gpuReady_ = false;
        emit gpuInitFailed(QStringLiteral("无法创建 OpenGL 顶点缓冲，已自动回退 CPU 渲染"));
        return;
    }

    vbo_.bind();
    vbo_.setUsagePattern(QOpenGLBuffer::StreamDraw);
    vbo_.allocate(kMaxBatchQuads * 4 * static_cast<int>(sizeof(GpuQuadVert)));
    vbo_.release();

    std::vector<uint32_t> indices(static_cast<size_t>(kMaxBatchQuads) * 6);
    for (int i = 0; i < kMaxBatchQuads; ++i) {
        uint32_t base = static_cast<uint32_t>(i * 4);
        indices[static_cast<size_t>(i) * 6 + 0] = base + 0;
        indices[static_cast<size_t>(i) * 6 + 1] = base + 1;
        indices[static_cast<size_t>(i) * 6 + 2] = base + 2;
        indices[static_cast<size_t>(i) * 6 + 3] = base + 0;
        indices[static_cast<size_t>(i) * 6 + 4] = base + 2;
        indices[static_cast<size_t>(i) * 6 + 5] = base + 3;
    }
    ebo_.bind();
    ebo_.setUsagePattern(QOpenGLBuffer::StaticDraw);
    ebo_.allocate(indices.data(), static_cast<int>(indices.size() * sizeof(uint32_t)));
    ebo_.release();

    gpuReady_ = true;
}

void WaterfallGpuCanvas::resizeGL(int w, int h) {
    const qreal dpr = devicePixelRatioF();
    glViewport(0, 0, std::max(1, static_cast<int>(std::round(w * dpr))),
               std::max(1, static_cast<int>(std::round(h * dpr))));
}

void WaterfallGpuCanvas::pushQuad(float x, float y, float w, float h,
                                  float radius, float borderW,
                                  const QColor& col0, const QColor& col1,
                                  const QColor& borderCol, float pulse) {
    if (w <= 0.0f || h <= 0.0f) return;
    if (static_cast<int>(verts_.size() / 4) >= kMaxBatchQuads) return;

    const float hw = w * 0.5f;
    const float hh = h * 0.5f;
    const float r0 = static_cast<float>(col0.redF()), g0 = static_cast<float>(col0.greenF()),
                b0 = static_cast<float>(col0.blueF()), a0 = static_cast<float>(col0.alphaF());
    const float r1 = static_cast<float>(col1.redF()), g1 = static_cast<float>(col1.greenF()),
                b1 = static_cast<float>(col1.blueF()), a1 = static_cast<float>(col1.alphaF());
    const float br = static_cast<float>(borderCol.redF()), bg = static_cast<float>(borderCol.greenF()),
                bb = static_cast<float>(borderCol.blueF()), ba = static_cast<float>(borderCol.alphaF());

    verts_.push_back({ x,     y,     -hw, -hh, hw, hh, radius, borderW, 0.0f, r0, g0, b0, a0, r1, g1, b1, a1, br, bg, bb, ba, pulse });
    verts_.push_back({ x + w, y,     +hw, -hh, hw, hh, radius, borderW, 1.0f, r0, g0, b0, a0, r1, g1, b1, a1, br, bg, bb, ba, pulse });
    verts_.push_back({ x + w, y + h, +hw, +hh, hw, hh, radius, borderW, 1.0f, r0, g0, b0, a0, r1, g1, b1, a1, br, bg, bb, ba, pulse });
    verts_.push_back({ x,     y + h, -hw, +hh, hw, hh, radius, borderW, 0.0f, r0, g0, b0, a0, r1, g1, b1, a1, br, bg, bb, ba, pulse });
}

void WaterfallGpuCanvas::paintGL() {
    ++renderedFrames_;
    const ThemeSpec& pal = themeSpec(theme_);
    const float W = static_cast<float>(width());
    const float H = static_cast<float>(height());
    const float dpr = static_cast<float>(devicePixelRatioF());

    glViewport(0, 0, std::max(1, static_cast<int>(std::round(W * dpr))),
               std::max(1, static_cast<int>(std::round(H * dpr))));
    glClearColor(static_cast<float>(pal.bgCanvas.redF()),
                 static_cast<float>(pal.bgCanvas.greenF()),
                 static_cast<float>(pal.bgCanvas.blueF()), 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    if (!gpuReady_) return;

    verts_.clear();
    pendingLabels_.clear();

    std::array<PianoKeyboardWidget::KeyColumn, 128> cols{};
    PianoKeyboardWidget::computeKeyColumns(W, cols);
    const int minM = PianoKeyboardWidget::visibleMinMidi();
    const int maxM = PianoKeyboardWidget::visibleMaxMidi();
    const float bedLeft  = cols[minM].x;
    const float bedRight = cols[maxM].x + cols[maxM].width;
    const float bedW     = std::max(100.0f, bedRight - bedLeft);

    const float scrubH = 12.0f;
    const float stageTop = scrubH + 2.0f;
    const float hitY = H - 3.0f;
    const float stageH = std::max(60.0f, hitY - stageTop);
    const double visibleBeats = 6.2;
    const double pxPerBeat = stageH / visibleBeats;

    const QColor noBorder(0, 0, 0, 0);

    // 0. Stage background + outer borders
    pushQuad(bedLeft, stageTop, bedW, stageH, 0.0f, 0.0f, pal.waterfallBg, pal.waterfallBg, noBorder);
    if (bedLeft > 10.0f) {
        pushQuad(bedLeft - 1.5f, stageTop, 1.0f, stageH, 0.0f, 0.0f, pal.borderHairline, pal.borderHairline, noBorder);
        pushQuad(bedRight + 0.5f, stageTop, 1.0f, stageH, 0.0f, 0.0f, pal.borderHairline, pal.borderHairline, noBorder);
    }

    // 1. Key-lane guides: decorative black-key lanes / octave lines follow the
    //    theme switch.  The middle-C anchor is a functional reference and is
    //    kept for every theme (accentBg).
    QColor octaveLineCol = pal.borderHairline; octaveLineCol.setAlphaF(0.42);
    QColor midCCol = pal.accentBg; midCCol.setAlphaF(0.32);
    const bool showLaneGuides = pal.showWaterfallLaneGuides;

    for (int m = minM; m <= maxM; ++m) {
        const auto& c = cols[m];
        if (c.width <= 0.0f) continue;
        if (c.isBlack) {
            if (showLaneGuides) {
                pushQuad(c.x, stageTop, c.width, stageH, 0.0f, 0.0f, pal.waterfallLane, pal.waterfallLane, noBorder);
            }
        } else if ((m % 12) == 0) {
            if (m == 60) {
                pushQuad(c.x - 0.7f, stageTop, 1.4f, stageH, 0.0f, 0.0f, midCCol, midCCol, noBorder);
            } else if (showLaneGuides) {
                pushQuad(c.x - 0.45f, stageTop, 0.9f, stageH, 0.0f, 0.0f, octaveLineCol, octaveLineCol, noBorder);
            }
        }
    }

    const SongData* song = scene_.song;
    if (song) {
        // 2. Measure & Beat Gridlines + A-B Loop Band
        double barBeats = static_cast<double>(song->beatsPerBar) * (4.0 / std::max(1, song->beatUnit));
        if (barBeats <= 0.0) barBeats = 4.0;
        double beatStep = 4.0 / std::max(1, song->beatUnit);

        if (scene_.loopA >= 0.0 && scene_.loopB > scene_.loopA) {
            float yTop = static_cast<float>(hitY - (scene_.loopB - scene_.currentBeat) * pxPerBeat);
            float yBot = static_cast<float>(hitY - (scene_.loopA - scene_.currentBeat) * pxPerBeat);
            float cy0 = std::clamp(yTop, stageTop, hitY);
            float cy1 = std::clamp(yBot, stageTop, hitY);
            if (cy1 > cy0) {
                QColor lc = pal.accentBg;
                lc.setAlphaF(0.08);
                pushQuad(bedLeft, cy0, bedW, cy1 - cy0, 0.0f, 0.0f, lc, lc, noBorder);
            }
            if (yBot >= stageTop && yBot <= hitY) {
                pushQuad(bedLeft, yBot - 0.7f, bedW, 1.4f, 0.0f, 0.0f, pal.accentBg, pal.accentBg, noBorder);
            }
            if (yTop >= stageTop && yTop <= hitY) {
                pushQuad(bedLeft, yTop - 0.7f, bedW, 1.4f, 0.0f, 0.0f, pal.accentBg, pal.accentBg, noBorder);
            }
        }

        QColor barLineCol = pal.borderStrong; barLineCol.setAlphaF(0.75);
        QColor beatLineCol = pal.borderHairline; beatLineCol.setAlphaF(0.22);

        double startVis = std::floor(scene_.currentBeat / beatStep) * beatStep;
        double endVis = scene_.currentBeat + visibleBeats + 1.0;
        for (double b = std::max(0.0, startVis); b <= endVis; b += beatStep) {
            float y = static_cast<float>(hitY - (b - scene_.currentBeat) * pxPerBeat);
            if (y < stageTop || y > hitY) continue;
            bool isBar = (std::fmod(b + 1e-4, barBeats) < 0.02);
            float lh = isBar ? 1.1f : 0.7f;
            const QColor& lcol = isBar ? barLineCol : beatLineCol;
            pushQuad(bedLeft, y - lh * 0.5f, bedW, lh, 0.0f, 0.0f, lcol, lcol, noBorder);
            if (isBar) {
                int barNum = static_cast<int>(std::round(b / barBeats)) + 1;
                pendingLabels_.push_back({
                    QRectF(bedLeft + 6.0f, y - 16.0f, 70.0f, 15.0f),
                    QStringLiteral("第 %1 小节").arg(barNum),
                    true
                });
            }
        }

        // 3. Falling Note Bars (Batched GPU Analytical SDF Rounded Rects!)
        const float waitPulse = 0.55f + 0.45f * std::sin(pulsePhase_);
        const bool preferFlats = (song->keyFifths < 0);

        for (int pass = 0; pass < 2; ++pass) {
            const bool drawBlackPass = (pass == 1);
            for (size_t i = 0; i < song->notes.size(); ++i) {
                const auto& n = song->notes[i];
                int displayMidi = std::clamp(n.midiNote + scene_.transposeSemitones, 21, 108);
                const auto& c = cols[displayMidi];
                if (c.width <= 0.0f || c.isBlack != drawBlackPass) continue;

                double noteEnd = n.startBeat + n.durationBeat;
                if (noteEnd < scene_.currentBeat - 0.15 || n.startBeat > scene_.currentBeat + visibleBeats + 0.3) continue;

                float yBot = static_cast<float>(hitY - (n.startBeat - scene_.currentBeat) * pxPerBeat);
                float yTop = static_cast<float>(hitY - (noteEnd - scene_.currentBeat) * pxPerBeat);
                float clampedBot = std::min(hitY, yBot);
                float clampedTop = std::max(stageTop, yTop);
                float barH = clampedBot - clampedTop;
                if (barH < 2.0f) continue;

                float padX = c.isBlack ? 0.8f : 1.6f;
                float bx = c.x + padX;
                float bw = std::max(4.0f, c.width - padX * 2.0f);

                bool isAutoHand = (scene_.handMode == PracticeHandMode::DemoAuto) ||
                                  (scene_.handMode == PracticeHandMode::RightOnly && n.hand == 1) ||
                                  (scene_.handMode == PracticeHandMode::LeftOnly && n.hand == 0);
                bool isHit = (i < scene_.states.size() && scene_.states[i].hit);
                bool isWaitingNote = scene_.isWaiting && !isAutoHand && !isHit && (n.startBeat <= scene_.currentBeat + 0.08);

                QColor baseCol;
                if (isAutoHand)      baseCol = pal.notePlayback;
                else if (isHit)      baseCol = pal.accentBg;
                else                 baseCol = (n.hand == 1) ? pal.handLeft : pal.handRight;
                if (c.isBlack) baseCol = baseCol.darker(118);

                // Auto-played notes stay fully opaque so the note-name label
                // keeps its contrast; no ghosted alpha layer is allowed.
                QColor topCol = baseCol.lighter(115);
                QColor botCol = baseCol;

                QColor borderCol = baseCol.darker(135);
                borderCol.setAlphaF(0.85);
                float borderW = 1.0f;
                float pulse = 0.0f;
                if (isHit && !isAutoHand) {
                    // +1: shader mixes fill -> accentBg and border -> accentFg.
                    pulse = 1.0f;
                } else if (isWaitingNote) {
                    // -waitPulse: border-only pulse toward accentFg; fill stays hand color.
                    pulse = -waitPulse;
                    borderW = 2.2f;
                }

                pushQuad(bx, clampedTop, bw, barH, 4.5f, borderW, topCol, botCol, borderCol, pulse);

                if (showLabels_ && barH >= 15.0f && bw >= 11.0f) {
                    const QString& baseLbl = cachedWaterfallNoteLabel(displayMidi, showSolfege_, preferFlats);
                    QString lbl = baseLbl;
                    if (n.finger >= 1 && n.finger <= 5 && barH >= 28.0f) {
                        lbl = waterfallFingerCircled(n.finger) + "\n" + baseLbl;
                    } else if (n.finger >= 1 && n.finger <= 5 && bw >= 24.0f) {
                        lbl = baseLbl + waterfallFingerCircled(n.finger);
                    }
                    QRectF textRect(bx, std::max(clampedTop, clampedBot - 32.0f),
                                    bw, std::min<double>(barH, 30.0));
                    pendingLabels_.push_back({ textRect, std::move(lbl), false });
                }
            }
        }

        // 4. Hit-Line & Top Scrubber Bar
        QColor hitCol = scene_.isWaiting ? pal.accentBg : pal.borderHairline;
        float hitH = scene_.isWaiting ? 2.2f : 1.4f;
        pushQuad(bedLeft, hitY - hitH * 0.5f, bedW, hitH, 0.0f, 0.0f, hitCol, hitCol, noBorder);

        pushQuad(bedLeft, 3.0f, bedW, 6.0f, 3.0f, 0.0f, pal.bgControl, pal.bgControl, noBorder);
        if (song->totalBeats > 0.0) {
            double frac = std::clamp(scene_.currentBeat / song->totalBeats, 0.0, 1.0);
            float fw = static_cast<float>(bedW * frac);
            if (fw >= 1.0f) {
                pushQuad(bedLeft, 3.0f, fw, 6.0f, 3.0f, 0.0f, pal.accentBg, pal.accentBg, noBorder);
            }
            if (scene_.loopA >= 0.0 && scene_.loopB > scene_.loopA) {
                double fa = std::clamp(scene_.loopA / song->totalBeats, 0.0, 1.0);
                double fb = std::clamp(scene_.loopB / song->totalBeats, 0.0, 1.0);
                QColor lc = pal.handLeft; lc.setAlphaF(0.75);
                pushQuad(bedLeft + static_cast<float>(bedW * fa), 3.0f,
                         static_cast<float>(std::max(3.0, bedW * (fb - fa))), 6.0f,
                         0.0f, 0.0f, lc, lc, noBorder);
            }
        }
    }

    // --- Flush single batched GPU draw call ---
    const int quadCount = static_cast<int>(verts_.size() / 4);
    if (quadCount > 0) {
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDisable(GL_DEPTH_TEST);

        shader_.bind();
        shader_.setUniformValue(uViewportLoc_, QVector2D(W, H));
        shader_.setUniformValue(uDprLoc_, dpr);
        shader_.setUniformValue(uCornerScaleLoc_, pal.sharpWaterfallNotes ? 0.0f : 1.0f);
        const QColor& pulseColor = pal.accentBg;
        const QColor& pulseFg = pal.accentFg;
        shader_.setUniformValue(uPulseColorLoc_, QVector4D(pulseColor.redF(), pulseColor.greenF(), pulseColor.blueF(), 1.0f));
        shader_.setUniformValue(uPulseFgLoc_, QVector4D(pulseFg.redF(), pulseFg.greenF(), pulseFg.blueF(), 1.0f));

        vbo_.bind();
        vbo_.write(0, verts_.data(), static_cast<int>(verts_.size() * sizeof(GpuQuadVert)));
        ebo_.bind();

        const int stride = static_cast<int>(sizeof(GpuQuadVert));
        shader_.enableAttributeArray(attrPos_);
        shader_.enableAttributeArray(attrLocal_);
        shader_.enableAttributeArray(attrHalfSize_);
        shader_.enableAttributeArray(attrStyle_);
        shader_.enableAttributeArray(attrCol0_);
        shader_.enableAttributeArray(attrCol1_);
        shader_.enableAttributeArray(attrBorderCol_);
        shader_.enableAttributeArray(attrPulse_);

        shader_.setAttributeBuffer(attrPos_,       GL_FLOAT, static_cast<int>(offsetof(GpuQuadVert, x)),       2, stride);
        shader_.setAttributeBuffer(attrLocal_,     GL_FLOAT, static_cast<int>(offsetof(GpuQuadVert, lx)),      2, stride);
        shader_.setAttributeBuffer(attrHalfSize_,  GL_FLOAT, static_cast<int>(offsetof(GpuQuadVert, hw)),      2, stride);
        shader_.setAttributeBuffer(attrStyle_,     GL_FLOAT, static_cast<int>(offsetof(GpuQuadVert, radius)),  3, stride);
        shader_.setAttributeBuffer(attrCol0_,      GL_FLOAT, static_cast<int>(offsetof(GpuQuadVert, r0)),      4, stride);
        shader_.setAttributeBuffer(attrCol1_,      GL_FLOAT, static_cast<int>(offsetof(GpuQuadVert, r1)),      4, stride);
        shader_.setAttributeBuffer(attrBorderCol_, GL_FLOAT, static_cast<int>(offsetof(GpuQuadVert, br)),      4, stride);
        shader_.setAttributeBuffer(attrPulse_,     GL_FLOAT, static_cast<int>(offsetof(GpuQuadVert, pulse)),   1, stride);

        glDrawElements(GL_TRIANGLES, quadCount * 6, GL_UNSIGNED_INT, nullptr);

        shader_.disableAttributeArray(attrPos_);
        shader_.disableAttributeArray(attrLocal_);
        shader_.disableAttributeArray(attrHalfSize_);
        shader_.disableAttributeArray(attrStyle_);
        shader_.disableAttributeArray(attrCol0_);
        shader_.disableAttributeArray(attrCol1_);
        shader_.disableAttributeArray(attrBorderCol_);
        shader_.disableAttributeArray(attrPulse_);

        ebo_.release();
        vbo_.release();
        shader_.release();
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDisable(GL_BLEND);
    }

    // --- Pass 2: Lightweight GPU-backed QPainter overlay ONLY for text, bursts & HUD cards ---
    const bool needOverlay = !pendingLabels_.empty() || (!bursts_.empty() && pal.showWaterfallBursts) ||
                             (scene_.isWaiting && !scene_.finished) ||
                             !scene_.timingText.isEmpty() ||
                             scene_.countInBeatLeft > 0 ||
                             scene_.finished;
    if (!needOverlay) return;

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    if (!pendingLabels_.empty()) {
        p.setFont(barFont_);
        p.setPen(pal.textMuted);
        for (const auto& lbl : pendingLabels_) {
            if (lbl.isBar) {
                p.drawText(lbl.rect, Qt::AlignLeft | Qt::AlignVCenter, lbl.text);
            }
        }
        p.setFont(noteFont_);
        p.setPen(pal.waterfallNoteText);
        static std::unordered_map<std::string, QStaticText> sStaticCache;
        auto getCachedStatic = [&](const QString& txt) -> const QStaticText& {
            std::string key = txt.toStdString();
            auto it = sStaticCache.find(key);
            if (it == sStaticCache.end()) {
                QStaticText st(txt);
                st.setTextFormat(Qt::PlainText);
                st.prepare(QTransform(), noteFont_);
                it = sStaticCache.emplace(std::move(key), std::move(st)).first;
            }
            return it->second;
        };
        for (const auto& lbl : pendingLabels_) {
            if (!lbl.isBar) {
                int nl = lbl.text.indexOf(QLatin1Char('\n'));
                if (nl >= 0) {
                    const QStaticText& topSt = getCachedStatic(lbl.text.left(nl));
                    const QStaticText& botSt = getCachedStatic(lbl.text.mid(nl + 1));
                    qreal totH = topSt.size().height() + botSt.size().height() - 2.0;
                    qreal y0 = lbl.rect.top() + (lbl.rect.height() - totH) * 0.5;
                    p.drawStaticText(QPointF(lbl.rect.left() + (lbl.rect.width() - topSt.size().width()) * 0.5, y0), topSt);
                    p.drawStaticText(QPointF(lbl.rect.left() + (lbl.rect.width() - botSt.size().width()) * 0.5,
                                             y0 + topSt.size().height() - 2.0), botSt);
                } else {
                    const QStaticText& st = getCachedStatic(lbl.text);
                    const QSizeF sz = st.size();
                    p.drawStaticText(QPointF(lbl.rect.left() + (lbl.rect.width() - sz.width()) * 0.5,
                                             lbl.rect.top() + (lbl.rect.height() - sz.height()) * 0.5), st);
                }
            }
        }
    }

    // Hit Sparkle Bursts (disabled for Industrial themes; no extra translucent layer)
    if (pal.showWaterfallBursts) {
        for (const auto& b : bursts_) {
            if (b.midi < 21 || b.midi > 108) continue;
            float t = std::clamp(b.age / 0.45f, 0.0f, 1.0f);
            float inv = 1.0f - t;
            QColor bc = b.isLeft ? pal.handLeft : pal.accentBg;
            bc.setAlphaF(inv * inv * 0.75f);
            p.setPen(QPen(bc, 1.8));
            p.setBrush(Qt::NoBrush);
            float rx = cols[b.midi].width * (0.45f + t * 0.85f);
            p.drawEllipse(QPointF(cols[b.midi].centerX, hitY - 4.0f), rx, 5.0f + t * 10.0f);
        }
    }

    if (scene_.isWaiting && !scene_.finished) {
        QRectF pill(W * 0.5f - 115.0f, stageTop + 8.0f, 230.0f, 26.0f);
        QColor bg = pal.bgElevated; bg.setAlphaF(0.92);
        p.setPen(QPen(pal.accentBg, 1.2));
        p.setBrush(bg);
        p.drawRoundedRect(pill, pal.radiusControl, pal.radiusControl);
        p.setFont(QFont("Microsoft YaHei UI", 9, QFont::DemiBold));
        p.setPen(pal.accentBg);
        p.drawText(pill, Qt::AlignCenter, QStringLiteral("等待按键… 请弹下下方高亮琴键"));
    }

    if (!scene_.timingText.isEmpty()) {
        QRectF pill(W - 156.0f, stageTop + 8.0f, 138.0f, 24.0f);
        QColor tc = (scene_.timingState == 0) ? pal.accentBg : ((scene_.timingState < 0) ? pal.handLeft : pal.accentBg);
        QColor bg = pal.bgElevated; bg.setAlphaF(0.92);
        p.setPen(QPen(tc, 1.1));
        p.setBrush(bg);
        p.drawRoundedRect(pill, pal.radiusControl, pal.radiusControl);
        p.setFont(QFont("Microsoft YaHei UI", 8, QFont::DemiBold));
        p.setPen(tc);
        p.drawText(pill, Qt::AlignCenter, scene_.timingText);
    }

    if (scene_.countInBeatLeft > 0) {
        QRectF badge(W * 0.5f - 64.0f, H * 0.5f - 44.0f, 128.0f, 88.0f);
        QColor bg = pal.bgElevated; bg.setAlphaF(0.94);
        p.setPen(QPen(pal.accentBg, 2.0));
        p.setBrush(bg);
        p.drawRoundedRect(badge, pal.radiusControl, pal.radiusControl);
        p.setFont(QFont("Microsoft YaHei UI", 9, QFont::DemiBold));
        p.setPen(pal.textSecondary);
        p.drawText(QRectF(badge.left(), badge.top() + 8, badge.width(), 18), Qt::AlignCenter, QStringLiteral("预备拍"));
        p.setFont(QFont("Georgia", 30, QFont::Bold));
        p.setPen(pal.accentBg);
        p.drawText(QRectF(badge.left(), badge.top() + 24, badge.width(), 54), Qt::AlignCenter, QString::number(scene_.countInBeatLeft));
    }

    if (scene_.finished) {
        const bool isDemo = (scene_.handMode == PracticeHandMode::DemoAuto);
        const bool hasWorst = (!isDemo && scene_.worstMeasureIdx >= 0 && scene_.worstMeasureMistakes > 0);
        float boxH = hasWorst ? 196.0f : 164.0f;
        QRectF box(W * 0.5f - 205.0f, H * 0.5f - boxH * 0.5f, 410.0f, boxH);
        QColor ov = pal.bgElevated; ov.setAlphaF(0.96);
        p.setPen(QPen(pal.accentBg, 1.6));
        p.setBrush(ov);
        p.drawRoundedRect(box, pal.radiusControl, pal.radiusControl);

        QString headline, subline, leftBtnText, rightBtnText;
        if (isDemo) {
            headline = QStringLiteral("全曲示范播放完毕");
            subline = QStringLiteral("示范模式仅供试听参考，不计入通关成绩与星级");
            leftBtnText = QStringLiteral("↺ 重听示范");
            rightBtnText = QStringLiteral("开始双手跟弹 →");
        } else if (scene_.starsEarned <= 0) {
            headline = QStringLiteral("本轮未达通关线（需 ≥ 60%）");
            subline = QStringLiteral("本轮准确度 %1% · 建议开启等待模式或放慢倍速再练").arg(scene_.accuracyPct);
            leftBtnText = QStringLiteral("↺ 再练一遍");
            rightBtnText = QStringLiteral("下一课 →");
        } else {
            headline = QStringLiteral("本课练习完成！ ") + waterfallStarsText(scene_.starsEarned);
            subline = QStringLiteral("本轮准确度 %1% · 进度已自动保存").arg(scene_.accuracyPct);
            leftBtnText = QStringLiteral("↺ 再练一遍");
            rightBtnText = QStringLiteral("下一课 →");
        }

        p.setFont(QFont("Microsoft YaHei UI", 13, QFont::Bold));
        p.setPen(isDemo ? pal.notePlayback : (scene_.starsEarned > 0 ? pal.accentBg : pal.textPrimary));
        p.drawText(QRectF(box.left() + 12, box.top() + 16, box.width() - 24, 28), Qt::AlignCenter, headline);

        p.setFont(QFont("Microsoft YaHei UI", 10));
        p.setPen(pal.textSecondary);
        p.drawText(QRectF(box.left() + 16, box.top() + 50, box.width() - 32, 22), Qt::AlignCenter, subline);

        if (hasWorst) {
            worstBtnRect_ = QRectF(box.left() + 48, box.top() + 84, box.width() - 96, 32);
            QColor wb = pal.danger; wb.setAlphaF(0.18);
            p.setPen(QPen(pal.danger, 1.2));
            p.setBrush(wb);
            p.drawRoundedRect(worstBtnRect_, pal.radiusControl, pal.radiusControl);
            p.setFont(QFont("Microsoft YaHei UI", 9, QFont::DemiBold));
            p.setPen(pal.danger);
            p.drawText(worstBtnRect_, Qt::AlignCenter,
                       QStringLiteral("死磕难点：第 %1 小节（错 %2 次）→ 一键设 A-B 循环")
                           .arg(scene_.worstMeasureIdx + 1).arg(scene_.worstMeasureMistakes));
        } else {
            worstBtnRect_ = QRectF();
        }

        replayBtnRect_ = QRectF(box.left() + 36, box.bottom() - 50, 152, 34);
        nextBtnRect_   = QRectF(box.right() - 188, box.bottom() - 50, 152, 34);

        p.setPen(QPen(pal.borderHairline, 1.0));
        p.setBrush(pal.bgControl);
        p.drawRoundedRect(replayBtnRect_, pal.radiusControl, pal.radiusControl);
        p.setFont(QFont("Microsoft YaHei UI", 9, QFont::DemiBold));
        p.setPen(pal.textPrimary);
        p.drawText(replayBtnRect_, Qt::AlignCenter, leftBtnText);

        p.setPen(Qt::NoPen);
        p.setBrush(pal.accentBg);
        p.drawRoundedRect(nextBtnRect_, pal.radiusControl, pal.radiusControl);
        p.setPen(pal.accentFg);
        p.drawText(nextBtnRect_, Qt::AlignCenter, rightBtnText);
    }
}

} // namespace piano::qtui
