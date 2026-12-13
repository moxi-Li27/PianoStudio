#pragma once

#include "audio_engine.h"
#include "midi_input.h"
#include "music_theory.h"
#include "theme_tokens.h"

#include <QWidget>
#include <array>

namespace piano::qtui {

class GrandStaffWidget : public QWidget {
    Q_OBJECT
public:
    explicit GrandStaffWidget(QWidget* parent = nullptr);

    void setTheme(UiTheme theme);
    void setShowNoteLabels(bool show);
    void setShowSolfege(bool show);
    void setAnimationsEnabled(bool enabled);
    void setSelectedScaleIndex(int idx);

    void updateLiveState(const std::array<KeyVisualState, 128>& keys,
                         const MetronomeState& metro,
                         float dt);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    struct NoteAnim {
        float alpha = 0.0f;
        float pop = 0.0f;
        bool wasPressed = false;
        bool lastPlayback = false;
    };

    void drawTrebleClef(QPainter& p, float x, float gLineY, float stepH, const QColor& col);
    void drawBassClef(QPainter& p, float x, float fLineY, float stepH, const QColor& col);
    void drawPendulum(QPainter& p, const QRectF& box, const DesignPalette& pal);

    UiTheme theme_ = UiTheme::ObsidianDark;
    bool showNoteLabels_ = true;
    bool showSolfege_ = false;
    bool animationsEnabled_ = true;
    int selectedScaleIndex_ = 0;

    std::array<NoteAnim, 128> anims_{};
    MetronomeState metro_{};
};

} // namespace piano::qtui
