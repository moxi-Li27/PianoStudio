#pragma once

#include "midi_input.h"
#include "music_theory.h"
#include "theme_tokens.h"

#include <QWidget>
#include <array>
#include <vector>

namespace piano::qtui {

class PianoKeyboardWidget : public QWidget {
    Q_OBJECT
public:
    struct KeyColumn {
        float x = 0.0f;
        float width = 0.0f;
        float centerX = 0.0f;
        bool isBlack = false;
    };

    static void computeKeyColumns(float widgetWidth, std::array<KeyColumn, 128>& outCols);

    explicit PianoKeyboardWidget(QWidget* parent = nullptr);

    void setTheme(UiTheme theme);
    void setShowNoteLabels(bool show);
    void setShowSolfege(bool show);
    void setAnimationsEnabled(bool enabled);
    void setSelectedScaleIndex(int idx);
    void setHintNotes(const std::vector<int>& hintMidiNotes);

    void updateLiveState(const std::array<KeyVisualState, 128>& keys, float dt, bool sustainPedal = false);

signals:
    void keyPressedByMouse(int midiNote, int velocity);
    void keyReleasedByMouse(int midiNote);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    struct KeyAnim {
        float press = 0.0f;
        float glow = 0.0f;
        bool wasPressed = false;
        bool lastPlayback = false;
    };
    struct KeyGeom {
        int midi = 21;
        bool isBlack = false;
        QRectF rect;
    };
    struct Halo {
        int midi = 60;
        float age = 0.0f;
        float life = 0.5f;
        float strength = 1.0f;
        bool isLeft = false;
        bool isPlayback = false;
    };

    int hitTest(const QPointF& pt) const;

    UiTheme theme_ = UiTheme::ObsidianDark;
    bool showNoteLabels_ = true;
    bool showSolfege_ = false;
    bool animationsEnabled_ = true;
    int selectedScaleIndex_ = 0;
    std::array<bool, 128> hintNotes_{};
    float hintPulsePhase_ = 0.0f;
    bool sustainPedal_ = false;

    std::array<KeyAnim, 128> anims_{};
    std::vector<KeyGeom> geoms_;
    std::vector<Halo> halos_;
    int hoveredKey_ = -1;
    int mousePressedKey_ = -1;
};

} // namespace piano::qtui
