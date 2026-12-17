#include "song_library_drawer.h"
#include "waterfall_scene.h"

#include <QDesktopServices>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStyle>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace piano::qtui {

SongLibraryDrawer::SongLibraryDrawer(SongLibrary& library, QWidget* parent)
    : QWidget(parent), library_(library) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);

    // Top action bar: Import Score (primary) + Practice Stats + Open Songs Folder
    auto* actRow = new QHBoxLayout();
    actRow->setSpacing(6);

    auto* importBtn = new QPushButton(QStringLiteral("＋ 导入乐谱 (.mid / .musicxml / .mxl)"), this);
    importBtn->setProperty("accent", true);
    importBtn->setCursor(Qt::PointingHandCursor);
    connect(importBtn, &QPushButton::clicked, this, &SongLibraryDrawer::importScoreRequested);
    actRow->addWidget(importBtn);

    auto* statsBtn = new QPushButton(QStringLiteral("练习统计"), this);
    statsBtn->setCursor(Qt::PointingHandCursor);
    connect(statsBtn, &QPushButton::clicked, this, &SongLibraryDrawer::practiceStatsRequested);
    actRow->addWidget(statsBtn);

    auto* openDirBtn = new QPushButton(QStringLiteral("曲谱目录"), this);
    openDirBtn->setToolTip(QStringLiteral("打开本地 songs 教材文件夹"));
    openDirBtn->setCursor(Qt::PointingHandCursor);
    connect(openDirBtn, &QPushButton::clicked, this, [this]() {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdWString(library_.songsDirectory())));
    });
    actRow->addWidget(openDirBtn);
    actRow->addStretch();
    root->addLayout(actRow);

    summaryLbl_ = new QLabel(this);
    summaryLbl_->setProperty("sectionTitle", true);
    summaryLbl_->hide();
    root->addWidget(summaryLbl_);

    // 4-Book Segmented Tabs
    auto* tabRow = new QHBoxLayout();
    tabRow->setSpacing(6);
    static const QString kTabs[4] = {
        QStringLiteral("第一册 · 零基础"),
        QStringLiteral("第二册 · 双手"),
        QStringLiteral("第三册 · 名曲"),
        QStringLiteral("我的曲谱")
    };
    for (int b = 0; b < 4; ++b) {
        auto* tb = new QPushButton(kTabs[b], this);
        tb->setProperty("chip", true);
        tb->setProperty("active", b == 0);
        tb->setCursor(Qt::PointingHandCursor);
        connect(tb, &QPushButton::clicked, this, [this, b]() {
            activeBookTab_ = b;
            if (stack_) stack_->setCurrentIndex(b);
            for (int k = 0; k < 4; ++k) {
                tabBtns_[k]->setProperty("active", k == b);
                tabBtns_[k]->style()->unpolish(tabBtns_[k]);
                tabBtns_[k]->style()->polish(tabBtns_[k]);
            }
        });
        tabBtns_[b] = tb;
        tabRow->addWidget(tb);
    }
    tabRow->addStretch();
    root->addLayout(tabRow);

    stack_ = new QStackedWidget(this);
    root->addWidget(stack_, 1);
}

void SongLibraryDrawer::refresh(int currentSongIndex, const QString& practiceSummary) {
    currentSongIndex_ = currentSongIndex;
    if (!practiceSummary.isEmpty()) {
        summaryLbl_->setText(practiceSummary);
        summaryLbl_->show();
    } else {
        summaryLbl_->hide();
    }
    if (currentSongIndex >= 0 && currentSongIndex < static_cast<int>(library_.songs().size())) {
        activeBookTab_ = std::clamp(library_.songs()[currentSongIndex].bookIndex, 0, 3);
    }
    rebuildTabs();
    tabBtns_[activeBookTab_]->click();
}

void SongLibraryDrawer::rebuildTabs() {
    while (stack_->count() > 0) {
        QWidget* w = stack_->widget(0);
        stack_->removeWidget(w);
        delete w;
    }

    const auto& songs = library_.songs();
    for (int b = 0; b < 4; ++b) {
        auto* scroll = new QScrollArea(stack_);
        scroll->setWidgetResizable(true);
        auto* cont = new QWidget(scroll);
        auto* vlay = new QVBoxLayout(cont);
        vlay->setContentsMargins(0, 4, 6, 4);
        vlay->setSpacing(8);

        int count = 0;
        for (size_t i = 0; i < songs.size(); ++i) {
            if (songs[i].bookIndex != b) continue;
            count++;
            const auto& s = songs[i];
            auto prog = library_.getProgress(s.id);
            const bool isCur = (static_cast<int>(i) == currentSongIndex_);

            auto* card = new QFrame(cont);
            card->setProperty("card", true);
            auto* cl = new QHBoxLayout(card);
            cl->setContentsMargins(12, 9, 12, 9);
            cl->setSpacing(10);

            auto* info = new QVBoxLayout();
            info->setSpacing(2);
            auto* nameLbl = new QLabel(QString::fromStdWString(s.title), card);
            nameLbl->setStyleSheet("font-size: 13px; font-weight: 700;");
            auto* metaLbl = new QLabel(
                QStringLiteral("%1/%2 拍 · 推荐 %3 速度 · %4 音%5")
                    .arg(s.beatsPerBar).arg(s.beatUnit).arg(s.defaultBpm)
                    .arg(s.notes.size())
                    .arg(prog.completions > 0
                             ? QStringLiteral(" · 最佳 %1%").arg(prog.bestAccuracy)
                             : QString()),
                card);
            metaLbl->setProperty("sectionTitle", true);
            auto* tipLbl = new QLabel(QString::fromStdWString(s.lessonTip), card);
            tipLbl->setProperty("muted", true);
            tipLbl->setWordWrap(true);
            info->addWidget(nameLbl);
            info->addWidget(metaLbl);
            info->addWidget(tipLbl);
            cl->addLayout(info, 1);

            auto* rightCol = new QVBoxLayout();
            rightCol->setAlignment(Qt::AlignCenter);
            rightCol->setSpacing(4);
            auto* starLbl = new QLabel(waterfallStarsText(prog.stars), card);
            starLbl->setProperty("stars", true);
            starLbl->setStyleSheet("font-size: 14px;");
            starLbl->setAlignment(Qt::AlignCenter);
            auto* pickBtn = new QPushButton(isCur ? QStringLiteral("练习中") : QStringLiteral("选择"), card);
            pickBtn->setProperty("accent", isCur);
            pickBtn->setFixedWidth(68);
            pickBtn->setCursor(Qt::PointingHandCursor);
            connect(pickBtn, &QPushButton::clicked, this, [this, idx = static_cast<int>(i)]() {
                emit songSelected(idx);
            });
            rightCol->addWidget(starLbl);
            rightCol->addWidget(pickBtn);
            cl->addLayout(rightCol);
            vlay->addWidget(card);
        }

        if (count == 0) {
            auto* emptyLbl = new QLabel(
                QStringLiteral("还没有导入外部曲谱。\n\n点击上方「＋ 导入乐谱」或直接把 .mid / .musicxml / .mxl 拖进窗口，\n即可立刻进入瀑布流与整曲五线谱跟弹！"),
                cont);
            emptyLbl->setProperty("muted", true);
            emptyLbl->setWordWrap(true);
            emptyLbl->setAlignment(Qt::AlignCenter);
            emptyLbl->setContentsMargins(16, 36, 16, 36);
            vlay->addWidget(emptyLbl);
        }
        vlay->addStretch();
        scroll->setWidget(cont);
        stack_->addWidget(scroll);
    }
}

} // namespace piano::qtui
