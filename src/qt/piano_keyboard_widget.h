#pragma once

#include "hardware_expression.h"
#include "midi_input.h"
#include "music_theory.h"
#include "theme_tokens.h"

#include <QFont>
#include <QWidget>
#include <array>
#include <vector>

namespace piano::qtui {

enum class PcKeyLayout {
    ThreeRow21   = 0, // Z-M (C3-B3), A-J (C4-B4), Q-U (C5-B5), Shift=Black, Tab=Sustain
    AutoPiano61  = 1, // 1-0, Q-P, A-L, Z-M (C2-C7, 36 white + 25 Shift black = 61 keys), Tab=Sustain
    DawChromatic = 2  // Z-M + S/D/G/H/J & Q-P + 2/3/5/6/7/9/0 (29 chromatic keys), Shift=Sustain
};

class PianoKeyboardWidget : public QWidget {
    Q_OBJECT
public:
    struct KeyColumn {
        float x = 0.0f;
        float width = 0.0f;
        float centerX = 0.0f;
        bool isBlack = false;
    };

    static void setGlobalKeyRange(int keyCount, int octaveOffset = 0);
    static int visibleMinMidi();
    static int visibleMaxMidi();
    static int globalKeyCount();
    static int globalOctaveOffset();
    static void computeKeyColumns(float widgetWidth, std::array<KeyColumn, 128>& outCols);

    explicit PianoKeyboardWidget(QWidget* parent = nullptr);

    void setKeyRange(int keyCount, int octaveOffset = 0);
    void setTheme(UiTheme theme);
    void setShowNoteLabels(bool show);
    void setShowSolfege(bool show);
    void setAnimationsEnabled(bool enabled);
    void setSelectedScaleIndex(int idx);
    void setHintNotes(const std::vector<int>& hintMidiNotes);
    void setPcKeyMap(bool enabled, int baseMidiNote, PcKeyLayout layout = PcKeyLayout::ThreeRow21);

    void updateLiveState(const std::array<KeyVisualState, 128>& keys, float dt, bool sustainPedal = false);
    void updateLiveState(const std::array<KeyVisualState, 128>& keys, float dt, const PedalState& pedals);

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

    void refreshFonts();
    int hitTest(const QPointF& pt) const;

    UiTheme theme_ = UiTheme::ConcertDark;
    QFont labelFont_;
    QFont capFont_;
    QFont pillFont_;
    bool showNoteLabels_ = true;
    bool showSolfege_ = false;
    bool animationsEnabled_ = true;
    int selectedScaleIndex_ = 0;
    bool pcKeyMapEnabled_ = false;
    int pcKeyBaseMidi_ = 48;
    PcKeyLayout pcKeyLayout_ = PcKeyLayout::ThreeRow21;
    std::array<bool, 128> hintNotes_{};
    float hintPulsePhase_ = 0.0f;
    bool sustainPedal_ = false;
    PedalState pedalState_{};

    std::array<KeyAnim, 128> anims_{};
    std::vector<KeyGeom> geoms_;
    std::vector<Halo> halos_;
    int hoveredKey_ = -1;
    int mousePressedKey_ = -1;
};

} // namespace piano::qtui
