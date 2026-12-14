#include "clips_notes_drawer.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace piano::qtui {

namespace {
void clearLayoutItems(QLayout* lay) {
    if (!lay) return;
    while (QLayoutItem* item = lay->takeAt(0)) {
        if (QWidget* w = item->widget()) w->deleteLater();
        delete item;
    }
}
} // namespace

ClipsNotesDrawer::ClipsNotesDrawer(QWidget* parent) : QWidget(parent) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    outer->addWidget(scroll);

    auto* body = new QWidget(scroll);
    auto* root = new QVBoxLayout(body);
    root->setContentsMargins(14, 12, 14, 18);
    root->setSpacing(12);
    scroll->setWidget(body);

    songTitleLbl_ = new QLabel(QStringLiteral("当前曲目"), body);
    songTitleLbl_->setStyleSheet("font-weight:700; font-size:13px;");
    root->addWidget(songTitleLbl_);

    // 1. Weak-Measure Heatmap + Auto-Ramp A-B Loop
    auto* weakCard = new QFrame(body);
    weakCard->setProperty("card", true);
    auto* wl = new QVBoxLayout(weakCard);
    wl->setContentsMargins(12, 10, 12, 10);
    wl->setSpacing(8);

    auto* wh = new QLabel(QStringLiteral("🎯 薄弱小节热力图与自动提速攻克"), weakCard);
    wh->setStyleSheet("font-weight:700;");
    weakSummaryLbl_ = new QLabel(QStringLiteral("练完一遍或复盘录音后，系统会自动标出易错与抢/拖拍小节。"), weakCard);
    weakSummaryLbl_->setWordWrap(true);
    weakSummaryLbl_->setProperty("muted", true);

    applyWeakLoopBtn_ = new QPushButton(QStringLiteral("🎯 一键生成薄弱小节 A–B 渐进提速循环"), weakCard);
    applyWeakLoopBtn_->setProperty("accent", true);
    applyWeakLoopBtn_->setCursor(Qt::PointingHandCursor);
    connect(applyWeakLoopBtn_, &QPushButton::clicked, this, [this]() {
        if (lastWeakRec_.valid) {
            emit applyWeakLoopRequested(lastWeakRec_.startMeasure, lastWeakRec_.endMeasure, lastWeakRec_.suggestedStartSpeedPct);
        }
    });

    auto* recAnalyzeBtn = new QPushButton(QStringLiteral("📊 用刚才的录音分析当前曲目热力图"), weakCard);
    recAnalyzeBtn->setCursor(Qt::PointingHandCursor);
    connect(recAnalyzeBtn, &QPushButton::clicked, this, &ClipsNotesDrawer::analyzeRecordingHeatmapRequested);

    wl->addWidget(wh);
    wl->addWidget(weakSummaryLbl_);
    wl->addWidget(applyWeakLoopBtn_);
    wl->addWidget(recAnalyzeBtn);
    root->addWidget(weakCard);

    // 2. Clips (Fragment Bookmarks)
    auto* clipCard = new QFrame(body);
    clipCard->setProperty("card", true);
    auto* cl = new QVBoxLayout(clipCard);
    cl->setContentsMargins(12, 10, 12, 10);
    cl->setSpacing(8);

    auto* ch = new QLabel(QStringLiteral("🔖 片段书签（Clips）"), clipCard);
    ch->setStyleSheet("font-weight:700;");
    cl->addWidget(ch);

    clipNameEdit_ = new QLineEdit(clipCard);
    clipNameEdit_->setPlaceholderText(QStringLiteral("片段名称（如：副歌左手跨指难点）"));
    cl->addWidget(clipNameEdit_);

    auto* spinRow = new QHBoxLayout();
    spinRow->setSpacing(6);
    clipStartSpin_ = new QSpinBox(clipCard);
    clipStartSpin_->setPrefix(QStringLiteral("第"));
    clipStartSpin_->setSuffix(QStringLiteral("小节"));
    clipStartSpin_->setRange(1, 999);
    clipEndSpin_ = new QSpinBox(clipCard);
    clipEndSpin_->setPrefix(QStringLiteral("至第"));
    clipEndSpin_->setSuffix(QStringLiteral("小节"));
    clipEndSpin_->setRange(1, 999);
    clipSpeedSpin_ = new QSpinBox(clipCard);
    clipSpeedSpin_->setRange(25, 125);
    clipSpeedSpin_->setSingleStep(5);
    clipSpeedSpin_->setSuffix(QStringLiteral("%"));
    clipSpeedSpin_->setValue(80);

    spinRow->addWidget(clipStartSpin_, 1);
    spinRow->addWidget(clipEndSpin_, 1);
    spinRow->addWidget(clipSpeedSpin_);
    cl->addLayout(spinRow);

    auto* addClipBtn = new QPushButton(QStringLiteral("+ 保存为片段书签"), clipCard);
    addClipBtn->setCursor(Qt::PointingHandCursor);
    connect(addClipBtn, &QPushButton::clicked, this, [this]() {
        int sBar = std::max(0, clipStartSpin_->value() - 1);
        int eBar = std::max(sBar, clipEndSpin_->value() - 1);
        emit addClipRequested(clipNameEdit_->text().trimmed(), sBar, eBar, clipSpeedSpin_->value());
        clipNameEdit_->clear();
    });
    cl->addWidget(addClipBtn);

    clipsListLay_ = new QVBoxLayout();
    clipsListLay_->setSpacing(5);
    cl->addLayout(clipsListLay_);
    root->addWidget(clipCard);

    // 3. Measure Practice Notes
    auto* noteCard = new QFrame(body);
    noteCard->setProperty("card", true);
    auto* nl = new QVBoxLayout(noteCard);
    nl->setContentsMargins(12, 10, 12, 10);
    nl->setSpacing(8);

    auto* nh = new QLabel(QStringLiteral("📝 小节练琴笔记"), noteCard);
    nh->setStyleSheet("font-weight:700;");
    nl->addWidget(nh);

    auto* nRow = new QHBoxLayout();
    nRow->setSpacing(6);
    noteMeasureSpin_ = new QSpinBox(noteCard);
    noteMeasureSpin_->setPrefix(QStringLiteral("第"));
    noteMeasureSpin_->setSuffix(QStringLiteral("小节"));
    noteMeasureSpin_->setRange(1, 999);
    noteTextEdit_ = new QLineEdit(noteCard);
    noteTextEdit_->setPlaceholderText(QStringLiteral("记下指法/手腕/踏板要点…"));
    auto* saveNoteBtn = new QPushButton(QStringLiteral("保存"), noteCard);
    saveNoteBtn->setCursor(Qt::PointingHandCursor);
    connect(saveNoteBtn, &QPushButton::clicked, this, [this]() {
        emit saveMeasureNoteRequested(std::max(0, noteMeasureSpin_->value() - 1), noteTextEdit_->text().trimmed());
    });
    nRow->addWidget(noteMeasureSpin_);
    nRow->addWidget(noteTextEdit_, 1);
    nRow->addWidget(saveNoteBtn);
    nl->addLayout(nRow);

    notesListLay_ = new QVBoxLayout();
    notesListLay_->setSpacing(5);
    nl->addLayout(notesListLay_);
    root->addWidget(noteCard);

    // 4. Phase 3B: Song Accompaniment Track Quick Binding
    auto* accCard = new QFrame(body);
    accCard->setProperty("card", true);
    auto* al = new QVBoxLayout(accCard);
    al->setContentsMargins(12, 10, 12, 10);
    al->setSpacing(8);

    auto* ah = new QLabel(QStringLiteral("🎵 原曲伴奏轨（WAV / FLAC / MP3 / Ogg）"), accCard);
    ah->setStyleSheet("font-weight:700;");
    accInfoLbl_ = new QLabel(QStringLiteral("未绑定原曲伴奏。导入后自动跟随变速与 A–B 循环，变速不变调。"), accCard);
    accInfoLbl_->setWordWrap(true);
    accInfoLbl_->setProperty("muted", true);

    auto* accBtnRow = new QHBoxLayout();
    accBtnRow->setSpacing(6);
    auto* accImpBtn = new QPushButton(QStringLiteral("导入 / 更换伴奏轨…"), accCard);
    accImpBtn->setCursor(Qt::PointingHandCursor);
    connect(accImpBtn, &QPushButton::clicked, this, &ClipsNotesDrawer::importAccompanimentRequested);
    accClearBtn_ = new QPushButton(QStringLiteral("解绑"), accCard);
    accClearBtn_->setCursor(Qt::PointingHandCursor);
    connect(accClearBtn_, &QPushButton::clicked, this, &ClipsNotesDrawer::clearAccompanimentRequested);
    accBtnRow->addWidget(accImpBtn, 1);
    accBtnRow->addWidget(accClearBtn_);

    al->addWidget(ah);
    al->addWidget(accInfoLbl_);
    al->addLayout(accBtnRow);
    root->addWidget(accCard);

    root->addStretch(1);
}

void ClipsNotesDrawer::setTheme(UiTheme theme) {
    theme_ = theme;
    setStyleSheet(buildGlobalStyleSheet(theme_));
}

void ClipsNotesDrawer::refreshData(const std::string& songId,
                                   const QString& songTitle,
                                   int totalBars,
                                   int currentMeasureIdx,
                                   int loopStartBar,
                                   int loopEndBar,
                                   int currentSpeedPct,
                                   const std::vector<MeasureHeatmapCell>& heatmap,
                                   const std::vector<PracticeClip>& clips,
                                   const std::vector<MeasureNote>& notes,
                                   const QString& accompanimentName,
                                   int accompanimentOffsetMs) {
    songId_ = songId;
    totalBars_ = std::max(1, totalBars);
    currentMeasureIdx_ = std::clamp(currentMeasureIdx, 0, totalBars_ - 1);

    songTitleLbl_->setText(QStringLiteral("当前曲目：%1（共 %2 小节）").arg(songTitle).arg(totalBars_));
    clipStartSpin_->setRange(1, totalBars_);
    clipEndSpin_->setRange(1, totalBars_);
    noteMeasureSpin_->setRange(1, totalBars_);

    int defStart = (loopStartBar >= 0) ? (loopStartBar + 1) : (currentMeasureIdx_ + 1);
    int defEnd = (loopEndBar >= loopStartBar && loopStartBar >= 0) ? (loopEndBar + 1) : std::min(totalBars_, defStart + 1);
    clipStartSpin_->setValue(std::clamp(defStart, 1, totalBars_));
    clipEndSpin_->setValue(std::clamp(defEnd, 1, totalBars_));
    clipSpeedSpin_->setValue(std::clamp(currentSpeedPct, 25, 125));
    noteMeasureSpin_->setValue(currentMeasureIdx_ + 1);

    // Pre-fill note editor if current measure already has a note
    QString curNote;
    for (const auto& n : notes) {
        if (n.measureIdx == currentMeasureIdx_) {
            curNote = QString::fromStdWString(n.text);
            break;
        }
    }
    noteTextEdit_->setText(curNote);

    // Weak-measure summary
    lastWeakRec_ = findWeakestLoopWindow(heatmap, 4);
    if (lastWeakRec_.valid) {
        weakSummaryLbl_->setText(QString::fromStdWString(lastWeakRec_.summary));
        applyWeakLoopBtn_->setEnabled(true);
    } else {
        weakSummaryLbl_->setText(QStringLiteral("当前未检测到明显薄弱小节。弹完一遍或点击下方分析刚才的录音即可生成热力图。"));
        applyWeakLoopBtn_->setEnabled(false);
    }

    // Rebuild Clips list
    clearLayoutItems(clipsListLay_);
    if (clips.empty()) {
        auto* emptyLbl = new QLabel(QStringLiteral("暂无片段书签，可将难点小节保存以便随时回练。"), this);
        emptyLbl->setProperty("muted", true);
        clipsListLay_->addWidget(emptyLbl);
    } else {
        for (const auto& c : clips) {
            auto* rowW = new QWidget(this);
            auto* rl = new QHBoxLayout(rowW);
            rl->setContentsMargins(0, 0, 0, 0);
            rl->setSpacing(6);

            auto* goBtn = new QPushButton(
                QStringLiteral("▶ %1  (第%2–%3小节 · %4%)")
                    .arg(QString::fromStdWString(c.name))
                    .arg(c.startMeasure + 1)
                    .arg(c.endMeasure + 1)
                    .arg(c.targetSpeedPct),
                rowW);
            goBtn->setCursor(Qt::PointingHandCursor);
            goBtn->setStyleSheet("text-align:left; padding:5px 8px;");
            connect(goBtn, &QPushButton::clicked, this, [this, c]() {
                emit activateClipRequested(c.startMeasure, c.endMeasure, c.targetSpeedPct);
            });

            auto* delBtn = new QPushButton(QStringLiteral("✕"), rowW);
            delBtn->setFixedWidth(28);
            delBtn->setCursor(Qt::PointingHandCursor);
            connect(delBtn, &QPushButton::clicked, this, [this, id = c.id]() {
                emit removeClipRequested(id);
            });

            rl->addWidget(goBtn, 1);
            rl->addWidget(delBtn);
            clipsListLay_->addWidget(rowW);
        }
    }

    // Rebuild Measure Notes list
    clearLayoutItems(notesListLay_);
    if (notes.empty()) {
        auto* emptyLbl = new QLabel(QStringLiteral("暂无小节笔记。"), this);
        emptyLbl->setProperty("muted", true);
        notesListLay_->addWidget(emptyLbl);
    } else {
        for (const auto& mn : notes) {
            auto* rowW = new QWidget(this);
            auto* rl = new QHBoxLayout(rowW);
            rl->setContentsMargins(0, 0, 0, 0);
            rl->setSpacing(6);

            auto* jumpBtn = new QPushButton(
                QStringLiteral("第 %1 小节：%2")
                    .arg(mn.measureIdx + 1)
                    .arg(QString::fromStdWString(mn.text)),
                rowW);
            jumpBtn->setCursor(Qt::PointingHandCursor);
            jumpBtn->setStyleSheet("text-align:left; padding:5px 8px;");
            connect(jumpBtn, &QPushButton::clicked, this, [this, m = mn.measureIdx]() {
                emit jumpToMeasureRequested(m);
            });

            auto* delBtn = new QPushButton(QStringLiteral("✕"), rowW);
            delBtn->setFixedWidth(28);
            delBtn->setCursor(Qt::PointingHandCursor);
            connect(delBtn, &QPushButton::clicked, this, [this, m = mn.measureIdx]() {
                emit saveMeasureNoteRequested(m, QString());
            });

            rl->addWidget(jumpBtn, 1);
            rl->addWidget(delBtn);
            notesListLay_->addWidget(rowW);
        }
    }

    if (accInfoLbl_ && accClearBtn_) {
        if (accompanimentName.isEmpty()) {
            accInfoLbl_->setText(QStringLiteral("未绑定原曲伴奏。导入后自动跟随变速、移调与 A–B 循环。"));
            accClearBtn_->setVisible(false);
        } else {
            accInfoLbl_->setText(QStringLiteral("已绑定：%1（对齐偏移 %2%3 ms，可在「练琴设置 ▾」微调音量与偏移）")
                                     .arg(accompanimentName)
                                     .arg(accompanimentOffsetMs > 0 ? "+" : "")
                                     .arg(accompanimentOffsetMs));
            accClearBtn_->setVisible(true);
        }
    }
}

} // namespace piano::qtui
