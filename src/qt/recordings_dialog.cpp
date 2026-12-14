#include "recordings_dialog.h"
#include "theme_manager.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QUrl>
#include <QVBoxLayout>

namespace piano::qtui {

RecordingsDialog::RecordingsDialog(MidiRecorder& recorder,
                                   SongLibrary& library,
                                   const QString& recordingsDir,
                                   int currentBpm,
                                   UiTheme theme,
                                   QWidget* parent)
    : QDialog(parent),
      recorder_(recorder),
      library_(library),
      recordingsDir_(recordingsDir),
      currentBpm_(currentBpm),
      theme_(theme) {
    setWindowTitle(QStringLiteral("录音库与一键看谱复盘"));
    resize(660, 480);
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this](UiTheme t, bool) { setTheme(t); });

    QDir().mkpath(recordingsDir_);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(12);

    // Top Header
    auto* topRow = new QHBoxLayout();
    auto* hdr = new QLabel(QStringLiteral("我的演奏录音库（支持随时回放与转入五线谱/瀑布流复盘）"), this);
    hdr->setStyleSheet("font-size: 14px; font-weight: 700;");
    topRow->addWidget(hdr);
    topRow->addStretch();

    auto* openDirBtn = new QPushButton(QStringLiteral("打开 recordings 文件夹"), this);
    openDirBtn->setCursor(Qt::PointingHandCursor);
    connect(openDirBtn, &QPushButton::clicked, this, [this]() {
        QDesktopServices::openUrl(QUrl::fromLocalFile(recordingsDir_));
    });
    topRow->addWidget(openDirBtn);
    root->addLayout(topRow);

    // Current In-Memory Take Card
    auto* curCard = new QFrame(this);
    curCard->setProperty("card", true);
    auto* curLay = new QHBoxLayout(curCard);
    curLay->setContentsMargins(14, 10, 14, 10);
    curLay->setSpacing(10);

    auto* curInfo = new QVBoxLayout();
    auto* curTitle = new QLabel(QStringLiteral("刚刚录制的演奏（内存暂存）"), curCard);
    curTitle->setStyleSheet("font-size: 13px; font-weight: 700;");
    QString curDetail = recorder_.hasRecording()
        ? QStringLiteral("时长 %1 秒 · 共 %2 条 MIDI 事件 · 按当前 %3 BPM 复盘")
              .arg(recorder_.durationSec(), 0, 'f', 1)
              .arg(recorder_.eventCount())
              .arg(currentBpm_)
        : QStringLiteral("暂无刚录制的演奏。点击主界面顶部「● 录音」弹奏一段后即可在此复盘或保存。");
    auto* curSub = new QLabel(curDetail, curCard);
    curSub->setProperty("muted", true);
    curSub->setProperty("readout", true);
    curInfo->addWidget(curTitle);
    curInfo->addWidget(curSub);
    curLay->addLayout(curInfo, 1);

    auto* playCurBtn = new QPushButton(QStringLiteral("▶ 听回放"), curCard);
    playCurBtn->setEnabled(recorder_.hasRecording());
    playCurBtn->setCursor(Qt::PointingHandCursor);
    connect(playCurBtn, &QPushButton::clicked, this, [this]() {
        emit playCurrentTakeRequested();
        accept();
    });

    auto* revCurBtn = new QPushButton(QStringLiteral("看谱/瀑布流复盘"), curCard);
    revCurBtn->setProperty("accent", true);
    revCurBtn->setEnabled(recorder_.hasRecording());
    revCurBtn->setCursor(Qt::PointingHandCursor);
    connect(revCurBtn, &QPushButton::clicked, this, [this]() {
        emit reviewCurrentTakeRequested();
        accept();
    });

    auto* saveCurBtn = new QPushButton(QStringLiteral("存.mid"), curCard);
    saveCurBtn->setEnabled(recorder_.hasRecording());
    saveCurBtn->setCursor(Qt::PointingHandCursor);
    connect(saveCurBtn, &QPushButton::clicked, this, [this]() {
        emit saveCurrentTakeRequested();
        rebuildFileList();
    });

    curLay->addWidget(playCurBtn);
    curLay->addWidget(revCurBtn);
    curLay->addWidget(saveCurBtn);
    root->addWidget(curCard);

    // Saved Recordings List
    auto* listTitle = new QLabel(QStringLiteral("已保存的历史录音 (.mid)"), this);
    listTitle->setProperty("sectionTitle", true);
    root->addWidget(listTitle);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    listContainer_ = new QWidget(scroll);
    listLay_ = new QVBoxLayout(listContainer_);
    listLay_->setContentsMargins(0, 2, 6, 4);
    listLay_->setSpacing(8);
    scroll->setWidget(listContainer_);
    root->addWidget(scroll, 1);

    rebuildFileList();
}

void RecordingsDialog::setTheme(UiTheme theme) {
    theme_ = theme;
    update();
}

void RecordingsDialog::rebuildFileList() {
    while (QLayoutItem* item = listLay_->takeAt(0)) {
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }

    QDir dir(recordingsDir_);
    QFileInfoList files = dir.entryInfoList(QStringList{"*.mid", "*.midi"}, QDir::Files, QDir::Time);

    if (files.isEmpty()) {
        auto* empty = new QLabel(
            QStringLiteral("录音库中还没有已保存的 .mid 文件。\n弹完录音后点击「存.mid」，以后随时可以在这里打开回放或转成五线谱复盘！"),
            listContainer_);
        empty->setProperty("muted", true);
        empty->setAlignment(Qt::AlignCenter);
        empty->setContentsMargins(20, 36, 20, 36);
        listLay_->addWidget(empty);
    } else {
        for (const QFileInfo& fi : files) {
            auto* rowCard = new QFrame(listContainer_);
            rowCard->setProperty("card", true);
            auto* rl = new QHBoxLayout(rowCard);
            rl->setContentsMargins(14, 9, 14, 9);
            rl->setSpacing(10);

            auto* info = new QVBoxLayout();
            info->setSpacing(2);
            auto* name = new QLabel(fi.fileName(), rowCard);
            name->setStyleSheet("font-size: 13px; font-weight: 600;");
            auto* meta = new QLabel(
                QStringLiteral("%1 · %2 KB")
                    .arg(fi.lastModified().toString("yyyy-MM-dd HH:mm"))
                    .arg(std::max<qint64>(1, fi.size() / 1024)),
                rowCard);
            meta->setProperty("muted", true);
            meta->setProperty("readout", true);
            info->addWidget(name);
            info->addWidget(meta);
            rl->addLayout(info, 1);

            QString fullPath = fi.absoluteFilePath();

            auto* playBtn = new QPushButton(QStringLiteral("▶ 回放"), rowCard);
            playBtn->setCursor(Qt::PointingHandCursor);
            connect(playBtn, &QPushButton::clicked, this, [this, fullPath]() {
                emit playSavedFileRequested(fullPath);
                accept();
            });

            auto* revBtn = new QPushButton(QStringLiteral("复盘"), rowCard);
            revBtn->setProperty("accent", true);
            revBtn->setCursor(Qt::PointingHandCursor);
            connect(revBtn, &QPushButton::clicked, this, [this, fullPath]() {
                emit reviewSavedFileRequested(fullPath);
                accept();
            });

            auto* delBtn = new QPushButton(QStringLiteral("删除"), rowCard);
            delBtn->setCursor(Qt::PointingHandCursor);
            connect(delBtn, &QPushButton::clicked, this, [this, fullPath]() {
                QFile::remove(fullPath);
                rebuildFileList();
            });

            rl->addWidget(playBtn);
            rl->addWidget(revBtn);
            rl->addWidget(delBtn);
            listLay_->addWidget(rowCard);
        }
    }
    listLay_->addStretch();
}

} // namespace piano::qtui
