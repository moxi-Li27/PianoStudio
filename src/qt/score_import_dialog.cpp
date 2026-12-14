#include "score_import_dialog.h"
#include "theme_manager.h"

#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QPainter>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

#include <filesystem>

namespace piano::qtui {

namespace {

bool isSupportedScoreExt(const QString& path) {
    QString low = path.toLower();
    return low.endsWith(".mid") || low.endsWith(".midi") ||
           low.endsWith(".musicxml") || low.endsWith(".xml") || low.endsWith(".mxl");
}

} // namespace

// ============================================================================
// Tactile Dashed Drag-and-Drop Target Zone
// ============================================================================
class DropZoneWidget : public QWidget {
    Q_OBJECT
public:
    explicit DropZoneWidget(UiTheme theme, QWidget* parent = nullptr)
        : QWidget(parent), theme_(theme) {
        setAcceptDrops(true);
        setMinimumHeight(200);
        setCursor(Qt::PointingHandCursor);
    }

    void setTheme(UiTheme theme) {
        theme_ = theme;
        update();
    }

signals:
    void pathsDropped(const QStringList& localPaths);
    void clickedToBrowse();

protected:
    void dragEnterEvent(QDragEnterEvent* event) override {
        if (event->mimeData()->hasUrls()) {
            dragging_ = true;
            event->acceptProposedAction();
            update();
        }
    }

    void dragLeaveEvent(QDragLeaveEvent*) override {
        dragging_ = false;
        update();
    }

    void dropEvent(QDropEvent* event) override {
        dragging_ = false;
        update();
        QStringList paths;
        for (const QUrl& u : event->mimeData()->urls()) {
            QString lp = u.toLocalFile();
            if (!lp.isEmpty()) paths.append(lp);
        }
        if (!paths.isEmpty()) {
            event->acceptProposedAction();
            emit pathsDropped(paths);
        }
    }

    void mouseReleaseEvent(QMouseEvent*) override {
        emit clickedToBrowse();
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);

        const auto& pal = themeSpec(theme_);
        QRectF r = rect().adjusted(2, 2, -2, -2);

        QColor bg = dragging_ ? pal.accentSoft : pal.bgElevated;
        QColor border = dragging_ ? pal.accentBg : pal.borderStrong;
        QPen dashPen(border, dragging_ ? 2.4 : 1.8, Qt::DashLine);
        p.setPen(dashPen);
        p.setBrush(bg);
        p.drawRoundedRect(r, pal.radiusPanel, pal.radiusPanel);

        float cx = static_cast<float>(r.center().x());
        float cy = static_cast<float>(r.center().y());

        // Crisp music sheet icon
        p.setFont(QFont("Segoe UI Symbol", 32));
        p.setPen(pal.accentBg);
        p.drawText(QRectF(cx - 40, cy - 66, 80, 48), Qt::AlignCenter, QStringLiteral("𝄞"));

        // Primary prompt
        p.setFont(QFont("Microsoft YaHei UI", 13, QFont::Bold));
        p.setPen(dragging_ ? pal.accentBg : pal.textPrimary);
        p.drawText(QRectF(r.left() + 16, cy - 10, r.width() - 32, 28),
                   Qt::AlignCenter,
                   dragging_ ? QStringLiteral("松手即可自动导入书架并打开！")
                             : QStringLiteral("把曲谱文件（或整套教材文件夹）拖到这里"));

        // Subtitle
        p.setFont(QFont("Microsoft YaHei UI", 9));
        p.setPen(pal.textSecondary);
        p.drawText(QRectF(r.left() + 16, cy + 22, r.width() - 32, 22),
                   Qt::AlignCenter,
                   QStringLiteral("支持 .mid · .midi · .musicxml · .xml · .mxl（也可点击此区域选择文件）"));

        p.setFont(QFont("Microsoft YaHei UI", 8));
        p.setPen(pal.textMuted);
        p.drawText(QRectF(r.left() + 16, cy + 48, r.width() - 32, 20),
                   Qt::AlignCenter,
                   QStringLiteral("拖入的文件会自动复制到 songs/ 书架永久保留，原文件不受任何影响"));
    }

private:
    UiTheme theme_;
    bool dragging_ = false;
};

// ============================================================================
// ScoreImportDialog
// ============================================================================
ScoreImportDialog::ScoreImportDialog(SongLibrary& library, UiTheme theme, QWidget* parent)
    : QDialog(parent), library_(library), theme_(theme) {
    setWindowTitle(QStringLiteral("快捷导入钢琴曲谱"));
    resize(560, 390);
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this](UiTheme t, bool) { setTheme(t); });

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);

    // Bookshelf subfolder selector row
    auto* grpRow = new QHBoxLayout();
    grpRow->setSpacing(6);
    auto* grpLbl = new QLabel(QStringLiteral("放入书架分组："), this);
    grpLbl->setProperty("sectionTitle", true);
    folderEdit_ = new QLineEdit(this);
    folderEdit_->setPlaceholderText(QStringLiteral("留空放入默认书架，或填如：小汤1"));
    grpRow->addWidget(grpLbl);
    grpRow->addWidget(folderEdit_, 1);

    static const QString kPresets[4] = {
        QStringLiteral("小汤1"), QStringLiteral("小汤2"),
        QStringLiteral("小汤3"), QStringLiteral("流行曲")
    };
    for (const auto& name : kPresets) {
        auto* chip = new QPushButton(name, this);
        chip->setProperty("chip", true);
        chip->setCursor(Qt::PointingHandCursor);
        connect(chip, &QPushButton::clicked, this, [this, name]() {
            folderEdit_->setText(name);
        });
        grpRow->addWidget(chip);
    }
    root->addLayout(grpRow);

    // Big Drop Zone
    dropZone_ = new DropZoneWidget(theme, this);
    connect(dropZone_, &DropZoneWidget::pathsDropped, this, &ScoreImportDialog::handleDroppedUrls);
    connect(dropZone_, &DropZoneWidget::clickedToBrowse, this, &ScoreImportDialog::browseFiles);
    root->addWidget(dropZone_, 1);

    // Status feedback line
    resultLbl_ = new QLabel(QStringLiteral("小提示：一次可以拖入多首曲子，或直接拖入整个文件夹（如「小汤1」目录）。"), this);
    resultLbl_->setProperty("muted", true);
    resultLbl_->setWordWrap(true);
    root->addWidget(resultLbl_);

    // Bottom buttons
    auto* btnRow = new QHBoxLayout();
    auto* openDirBtn = new QPushButton(QStringLiteral("打开 songs 文件夹"), this);
    openDirBtn->setCursor(Qt::PointingHandCursor);
    connect(openDirBtn, &QPushButton::clicked, this, [this]() {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdWString(library_.songsDirectory())));
    });

    auto* browseBtn = new QPushButton(QStringLiteral("选择曲谱文件…"), this);
    browseBtn->setCursor(Qt::PointingHandCursor);
    connect(browseBtn, &QPushButton::clicked, this, &ScoreImportDialog::browseFiles);

    auto* closeBtn = new QPushButton(QStringLiteral("关闭"), this);
    closeBtn->setCursor(Qt::PointingHandCursor);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::reject);

    btnRow->addWidget(openDirBtn);
    btnRow->addWidget(browseBtn);
    btnRow->addStretch();
    btnRow->addWidget(closeBtn);
    root->addLayout(btnRow);
    setTheme(theme_);
}

void ScoreImportDialog::setTheme(UiTheme theme) {
    theme_ = theme;
    if (dropZone_) dropZone_->setTheme(theme);
}

void ScoreImportDialog::browseFiles() {
    QStringList files = QFileDialog::getOpenFileNames(
        this, QStringLiteral("选择要导入的钢琴曲谱"),
        QString(),
        QStringLiteral("钢琴曲谱 (*.mid *.midi *.musicxml *.xml *.mxl)"));
    if (!files.isEmpty()) {
        handleDroppedUrls(files);
    }
}

void ScoreImportDialog::handleDroppedUrls(const QStringList& localPaths) {
    QString songsRoot = QString::fromStdWString(library_.songsDirectory());
    QString customGroup = folderEdit_->text().trimmed();
    // Sanitize illegal Windows path characters
    for (QChar bad : QStringLiteral("\\/:*?\"<>|")) customGroup.remove(bad);

    int okCount = 0;
    int failCount = 0;
    QString firstDst;

    auto importOneFile = [&](const QString& srcFile, const QString& subFolder) {
        if (!isSupportedScoreExt(srcFile)) return;
        SongData probe{};
        std::wstring err;
        if (!library_.loadExternalScore(srcFile.toStdWString(), probe, err)) {
            failCount++;
            return;
        }

        QString dstDir = subFolder.isEmpty() ? songsRoot : (songsRoot + "/" + subFolder);
        QDir().mkpath(dstDir);
        QFileInfo fi(srcFile);
        QString dstPath = QDir(dstDir).absoluteFilePath(fi.fileName());

        // Copy into songs/ bookshelf (if not already the exact same path)
        if (QFileInfo(srcFile).canonicalFilePath() != QFileInfo(dstPath).canonicalFilePath()) {
            if (QFile::exists(dstPath)) QFile::remove(dstPath);
            if (!QFile::copy(srcFile, dstPath)) {
                dstPath = srcFile; // fallback to direct load
            }
        }

        // Reload with canonical bookshelf path & group label
        if (library_.loadExternalScore(dstPath.toStdWString(), probe, err)) {
            if (!subFolder.isEmpty()) {
                probe.bookTitle = (QStringLiteral("我的教材 · ") + subFolder).toStdWString();
            } else {
                probe.bookTitle = L"我的教材 (songs/)";
            }
            library_.addOrUpdateExternalSong(probe);
            if (firstDst.isEmpty()) firstDst = dstPath;
            okCount++;
        } else {
            failCount++;
        }
    };

    for (const QString& p : localPaths) {
        QFileInfo fi(p);
        if (fi.isDir()) {
            QString folderGroup = customGroup.isEmpty() ? fi.fileName() : customGroup;
            std::error_code ec;
            for (auto it = std::filesystem::recursive_directory_iterator(p.toStdWString(), ec);
                 !ec && it != std::filesystem::recursive_directory_iterator(); ++it) {
                if (it->is_regular_file(ec)) {
                    importOneFile(QString::fromStdWString(it->path().wstring()), folderGroup);
                }
            }
        } else if (fi.isFile()) {
            importOneFile(p, customGroup);
        }
    }

    if (okCount > 0) {
        importedCount_ = okCount;
        firstImportedPath_ = firstDst;
        accept(); // close & jump straight to practice!
    } else {
        resultLbl_->setText(
            failCount > 0
                ? QStringLiteral("未导入成功：所选文件可能不是有效的标准 MIDI 或 MusicXML 曲谱。")
                : QStringLiteral("未发现支持的曲谱格式（请拖入 .mid / .midi / .musicxml / .xml / .mxl 文件）。"));
    }
}

} // namespace piano::qtui

#include "score_import_dialog.moc"
