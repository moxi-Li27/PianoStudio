#pragma once

#include "song_library.h"
#include "theme_tokens.h"

#include <QDialog>
#include <QString>

namespace piano::qtui {

// Structured 3-Book + Custom Textbook Browser Dialog
class CourseDrawerDialog : public QDialog {
    Q_OBJECT
public:
    CourseDrawerDialog(SongLibrary& lib,
                       int currentIndex,
                       const QString& practiceSummary,
                       UiTheme theme,
                       QWidget* parent = nullptr);

    int chosenIndex() const { return chosenIndex_; }
    bool statsRequested() const { return statsRequested_; }

private:
    SongLibrary& lib_;
    int chosenIndex_ = 0;
    bool statsRequested_ = false;
};

} // namespace piano::qtui
