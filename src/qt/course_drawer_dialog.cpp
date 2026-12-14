#include "course_drawer_dialog.h"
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
#include <array>

namespace piano::qtui {

CourseDrawerDialog::CourseDrawerDialog(SongLibrary& lib,
                                       int currentIndex,
                                       const QString& practiceSummary,
                                       UiTheme theme,
                                       QWidget* parent)
    : QDialog(parent), lib_(lib), chosenIndex_(currentIndex) {
    setWindowTitle(QStringLiteral("系统钢琴课程与教材书架"));
    resize(780, 560);
    setStyleSheet(buildGlobalStyleSheet(theme));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    auto* topRow = new QHBoxLayout();
    auto* title = new QLabel(QStringLiteral("选择课程（支持 MIDI 与 MusicXML 整曲五线谱 / 瀑布流）"), this);
    title->setStyleSheet("font-size: 15px; font-weight: 700;");
    topRow->addWidget(title);
    topRow->addStretch();

    auto* statsBtn = new QPushButton(QStringLiteral("📊 练琴报告"), this);
    statsBtn->setProperty("accent", true);
    statsBtn->setCursor(Qt::PointingHandCursor);
    connect(statsBtn, &QPushButton::clicked, this, [this]() {
        statsRequested_ = true;
        reject();
    });
    topRow->addWidget(statsBtn);

    auto* openDirBtn = new QPushButton(QStringLiteral("打开 songs 教材文件夹"), this);
    openDirBtn->setCursor(Qt::PointingHandCursor);
    connect(openDirBtn, &QPushButton::clicked, this, [this]() {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdWString(lib_.songsDirectory())));
    });
    topRow->addWidget(openDirBtn);
    root->addLayout(topRow);

    if (!practiceSummary.isEmpty()) {
        auto* sumLbl = new QLabel(practiceSummary, this);
        sumLbl->setProperty("sectionTitle", true);
        root->addWidget(sumLbl);
    }

    auto* tabRow = new QHBoxLayout();
    tabRow->setSpacing(6);
    static const QString kTabs[4] = {
        QStringLiteral("第一册 · 零基础入门"),
        QStringLiteral("第二册 · 双手协调"),
        QStringLiteral("第三册 · 流畅名曲"),
        QStringLiteral("我的教材 (songs/)")
    };

    auto* stack = new QStackedWidget(this);
    std::array<QPushButton*, 4> tabs{};
    for (int b = 0; b < 4; ++b) {
        auto* tb = new QPushButton(kTabs[b], this);
        tb->setProperty("chip", true);
        tb->setProperty("active", b == 0);
        tb->setCursor(Qt::PointingHandCursor);
        tabs[b] = tb;
        tabRow->addWidget(tb);

        auto* scroll = new QScrollArea(this);
        scroll->setWidgetResizable(true);
        auto* cont = new QWidget(scroll);
        auto* vlay = new QVBoxLayout(cont);
        vlay->setContentsMargins(2, 4, 6, 4);
        vlay->setSpacing(8);

        int count = 0;
        const auto& songs = lib_.songs();
        for (size_t i = 0; i < songs.size(); ++i) {
            if (songs[i].bookIndex != b) continue;
            count++;
            const auto& s = songs[i];
            auto prog = lib_.getProgress(s.id);

            auto* card = new QFrame(cont);
            card->setProperty("card", true);
            auto* cl = new QHBoxLayout(card);
            cl->setContentsMargins(14, 10, 14, 10);
            cl->setSpacing(12);

            auto* info = new QVBoxLayout();
            info->setSpacing(3);
            auto* nameLbl = new QLabel(QString::fromStdWString(s.title), card);
            nameLbl->setStyleSheet("font-size: 13px; font-weight: 700;");
            auto* metaLbl = new QLabel(
                QStringLiteral("%1 · %2/%3 拍 · 推荐 %4 BPM · %5 个音符%6")
                    .arg(QString::fromStdWString(s.bookTitle))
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
            auto* starLbl = new QLabel(waterfallStarsText(prog.stars), card);
            starLbl->setStyleSheet("font-size: 15px; color: #C9A45C;");
            starLbl->setAlignment(Qt::AlignCenter);
            auto* pickBtn = new QPushButton(static_cast<int>(i) == currentIndex
                                                ? QStringLiteral("正在练习")
                                                : QStringLiteral("开始本课"),
                                            card);
            pickBtn->setProperty("accent", static_cast<int>(i) == currentIndex);
            pickBtn->setCursor(Qt::PointingHandCursor);
            connect(pickBtn, &QPushButton::clicked, this, [this, idx = static_cast<int>(i)]() {
                chosenIndex_ = idx;
                accept();
            });
            rightCol->addWidget(starLbl);
            rightCol->addWidget(pickBtn);
            cl->addLayout(rightCol);
            vlay->addWidget(card);
        }

        if (count == 0) {
            auto* emptyLbl = new QLabel(
                QStringLiteral("还没有放入外部教材文件。\n\n支持 .mid / .musicxml / .xml / .mxl（MuseScore 导出真乐谱！）\n把你的小汤 1/2/3 或任意曲谱放入：\n%1\n或直接拖进 PianoStudio 窗口即可立即跟弹与看整曲五线谱！")
                    .arg(QString::fromStdWString(lib_.songsDirectory())),
                cont);
            emptyLbl->setProperty("muted", true);
            emptyLbl->setWordWrap(true);
            emptyLbl->setAlignment(Qt::AlignCenter);
            emptyLbl->setContentsMargins(20, 40, 20, 40);
            vlay->addWidget(emptyLbl);
        }
        vlay->addStretch();
        scroll->setWidget(cont);
        stack->addWidget(scroll);
    }

    for (int b = 0; b < 4; ++b) {
        connect(tabs[b], &QPushButton::clicked, this, [stack, tabs, b]() {
            stack->setCurrentIndex(b);
            for (int k = 0; k < 4; ++k) {
                tabs[k]->setProperty("active", k == b);
                tabs[k]->style()->unpolish(tabs[k]);
                tabs[k]->style()->polish(tabs[k]);
            }
        });
    }
    tabRow->addStretch();

    if (currentIndex >= 0 && currentIndex < static_cast<int>(lib_.songs().size())) {
        int initBook = std::clamp(lib_.songs()[currentIndex].bookIndex, 0, 3);
        tabs[initBook]->click();
    }

    root->addLayout(tabRow);
    root->addWidget(stack, 1);
}

} // namespace piano::qtui
