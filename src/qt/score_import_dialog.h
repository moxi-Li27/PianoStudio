#pragma once

#include "song_library.h"
#include "theme_tokens.h"

#include <QDialog>
#include <QStringList>

class QLabel;
class QLineEdit;

namespace piano::qtui {

class DropZoneWidget;

class ScoreImportDialog : public QDialog {
    Q_OBJECT
public:
    ScoreImportDialog(SongLibrary& library, UiTheme theme, QWidget* parent = nullptr);
    void setTheme(UiTheme theme);

    QString firstImportedFilePath() const { return firstImportedPath_; }
    int importedCount() const { return importedCount_; }

private:
    void handleDroppedUrls(const QStringList& localPaths);
    void browseFiles();

    SongLibrary& library_;
    UiTheme theme_;
    QLineEdit* folderEdit_ = nullptr;
    DropZoneWidget* dropZone_ = nullptr;
    QLabel* resultLbl_ = nullptr;

    QString firstImportedPath_;
    int importedCount_ = 0;
};

} // namespace piano::qtui
