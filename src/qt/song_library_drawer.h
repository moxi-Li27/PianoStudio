#pragma once

#include "song_library.h"
#include "theme_tokens.h"

#include <QWidget>
#include <array>

class QLabel;
class QPushButton;
class QStackedWidget;

namespace piano::qtui {

// Content panel hosted inside OverlayDrawer:
// 3-Book Progressive Curriculum + Custom Songs + Built-in "Import Score" button.
class SongLibraryDrawer : public QWidget {
    Q_OBJECT
public:
    explicit SongLibraryDrawer(SongLibrary& library, QWidget* parent = nullptr);

    void refresh(int currentSongIndex, const QString& practiceSummary);

signals:
    void songSelected(int index);
    void importScoreRequested();
    void practiceStatsRequested();

private:
    void rebuildTabs();

    SongLibrary& library_;
    int currentSongIndex_ = 0;
    int activeBookTab_ = 0;

    QLabel* summaryLbl_ = nullptr;
    std::array<QPushButton*, 4> tabBtns_{};
    QStackedWidget* stack_ = nullptr;
};

} // namespace piano::qtui
