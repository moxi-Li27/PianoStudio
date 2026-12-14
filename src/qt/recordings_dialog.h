#pragma once

#include "recorder.h"
#include "song_library.h"
#include "theme_tokens.h"

#include <QDialog>
#include <QString>

class QVBoxLayout;
class QWidget;

namespace piano::qtui {

class RecordingsDialog : public QDialog {
    Q_OBJECT
public:
    RecordingsDialog(MidiRecorder& recorder,
                     SongLibrary& library,
                     const QString& recordingsDir,
                     int currentBpm,
                     UiTheme theme,
                     QWidget* parent = nullptr);
    void setTheme(UiTheme theme);

signals:
    void playCurrentTakeRequested();
    void saveCurrentTakeRequested();
    void reviewCurrentTakeRequested();
    void playSavedFileRequested(const QString& midiPath);
    void reviewSavedFileRequested(const QString& midiPath);

private:
    void rebuildFileList();

    MidiRecorder& recorder_;
    SongLibrary& library_;
    QString recordingsDir_;
    int currentBpm_ = 90;
    UiTheme theme_;
    QWidget* listContainer_ = nullptr;
    QVBoxLayout* listLay_ = nullptr;
};

} // namespace piano::qtui
