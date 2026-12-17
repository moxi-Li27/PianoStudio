#include "practice_stats_dialog.h"
#include "music_theory.h"
#include "theme_chrome.h"
#include "theme_manager.h"

#include <QFrame>
#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace piano::qtui {

// ============================================================================
// 7-Day Practice Minutes Bar Chart
// ============================================================================
class DailyBarChartWidget : public QWidget {
public:
    DailyBarChartWidget(const std::vector<std::pair<QString, double>>& days,
                        UiTheme theme,
                        QWidget* parent = nullptr)
        : QWidget(parent), days_(days), theme_(theme) {
        setMinimumHeight(168);
    }

    void setTheme(UiTheme theme) {
        theme_ = theme;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);

        const auto& pal = themeSpec(theme_);
        const float W = static_cast<float>(width());
        const float H = static_cast<float>(height());
        const float padL = 32.0f, padR = 14.0f, padT = 22.0f, padB = 26.0f;
        const float plotW = std::max(40.0f, W - padL - padR);
        const float plotH = std::max(40.0f, H - padT - padB);

        double maxMin = 20.0;
        for (const auto& d : days_) maxMin = std::max(maxMin, d.second * 1.18);
        maxMin = std::ceil(maxMin / 5.0) * 5.0;

        // Horizontal gridlines
        QFont axisFont = chrome::readoutFont(pal, 11, QFont::Normal);
        p.setFont(axisFont);
        for (int i = 0; i <= 4; ++i) {
            float frac = static_cast<float>(i) / 4.0f;
            float y = padT + plotH * (1.0f - frac);
            QColor gc = pal.borderHairline;
            gc.setAlphaF(i == 0 ? 0.9f : 0.45f);
            p.setPen(QPen(gc, 1.0));
            p.drawLine(QPointF(padL, y), QPointF(W - padR, y));

            int val = static_cast<int>(std::round(maxMin * frac));
            p.setPen(pal.textMuted);
            p.drawText(QRectF(0, y - 8, padL - 5, 16), Qt::AlignRight | Qt::AlignVCenter, QString::number(val));
        }

        // Dashed 15-min daily goal line (label placed cleanly in top-right legend, never crosses bars!)
        if (maxMin >= 15.0) {
            float goalY = padT + plotH * (1.0f - static_cast<float>(15.0 / maxMin));
            QColor gcol = pal.accentBg;
            gcol.setAlphaF(0.45);
            p.setPen(QPen(gcol, 1.0, Qt::DashLine));
            p.drawLine(QPointF(padL, goalY), QPointF(W - padR, goalY));
            p.setPen(pal.accentBg);
            p.drawText(QRectF(W - padR - 86, 2, 84, 15), Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("┄ 15m 目标"));
        }

        if (days_.empty()) return;
        int n = static_cast<int>(days_.size());
        float colW = plotW / static_cast<float>(n);
        float barW = std::clamp(colW * 0.46f, 14.0f, 34.0f);

        for (int i = 0; i < n; ++i) {
            float cx = padL + (i + 0.5f) * colW;
            double mins = std::max(0.0, days_[i].second);
            float frac = static_cast<float>(std::clamp(mins / maxMin, 0.0, 1.0));
            float bh = std::max(mins > 0.05 ? 4.0f : 0.0f, plotH * frac);
            bool isToday = (i == n - 1);

            QRectF trackR(cx - barW * 0.5f, padT, barW, plotH);
            QColor trBg = pal.bgControl;
            trBg.setAlphaF(0.35);
            p.setPen(Qt::NoPen);
            p.setBrush(trBg);
            p.drawRoundedRect(trackR, 5.0, 5.0);

            if (bh > 0.5f) {
                QRectF barR(cx - barW * 0.5f, padT + plotH - bh, barW, bh);
                p.setBrush(isToday ? pal.accentBg : pal.handLeft);
                p.drawRoundedRect(barR, 5.0, 5.0);

                p.setFont(chrome::readoutFont(pal, 11, QFont::DemiBold));
                p.setPen(isToday ? pal.accentBg : pal.textSecondary);
                QString vStr = (mins >= 1.0) ? QString("%1m").arg(static_cast<int>(std::round(mins)))
                                             : QString("<1m");
                p.drawText(QRectF(cx - 22, barR.top() - 16, 44, 15), Qt::AlignCenter, vStr);
            }

            p.setFont(axisFont);
            p.setPen(isToday ? pal.accentBg : pal.textMuted);
            p.drawText(QRectF(cx - colW * 0.5f, padT + plotH + 5, colW, 18),
                       Qt::AlignCenter, isToday ? QStringLiteral("今天") : days_[i].first);
        }
    }

private:
    std::vector<std::pair<QString, double>> days_;
    UiTheme theme_;
};

// ============================================================================
// Compact 88-Key Weak-Note Mistake Heatmap
// ============================================================================
class HeatmapKeyboardWidget : public QWidget {
public:
    HeatmapKeyboardWidget(const std::array<int, 128>& errors,
                          UiTheme theme,
                          QWidget* parent = nullptr)
        : QWidget(parent), errors_(errors), theme_(theme) {
        setFixedHeight(86);
        maxErr_ = 0;
        for (int m = 21; m <= 108; ++m) maxErr_ = std::max(maxErr_, errors_[m]);
    }

    void setTheme(UiTheme theme) {
        theme_ = theme;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const auto& pal = themeSpec(theme_);
        const float W = static_cast<float>(width());
        const float H = static_cast<float>(height());
        constexpr int kWhiteCount = 52;
        const float padX = 6.0f;
        const float whiteW = (W - padX * 2.0f) / static_cast<float>(kWhiteCount);
        const float blackW = whiteW * 0.62f;
        const float keyTop = 6.0f;
        const float keyH = H - 22.0f;
        const float blackH = keyH * 0.60f;

        auto heatColor = [&](int err, bool isBlack) -> QColor {
            if (err <= 0 || maxErr_ <= 0) {
                return isBlack ? pal.keyBlackTop : pal.keyWhiteTop;
            }
            float t = std::clamp(static_cast<float>(err) / static_cast<float>(maxErr_), 0.25f, 1.0f);
            // handRight (low) -> danger (high)
            const QColor low = pal.handRight;
            const QColor high = pal.danger;
            return QColor::fromRgbF(low.redF() + (high.redF() - low.redF()) * t,
                                    low.greenF() + (high.greenF() - low.greenF()) * t,
                                    low.blueF() + (high.blueF() - low.blueF()) * t);
        };

        std::array<float, 128> whiteX{};
        int wi = 0;
        for (int m = 21; m <= 108; ++m) {
            if (!MusicTheory::isBlackKey(m)) {
                whiteX[m] = padX + wi * whiteW;
                QRectF kr(whiteX[m] + 0.4f, keyTop, whiteW - 0.8f, keyH);
                p.setPen(QPen(pal.keyWhiteBorder, 0.6));
                p.setBrush(heatColor(errors_[m], false));
                p.drawRoundedRect(kr, 2.0, 2.0);

                if (m % 12 == 0) {
                    p.setFont(chrome::readoutFont(pal, 9, m == 60 ? QFont::Bold : QFont::Normal));
                    p.setPen(m == 60 ? pal.accentBg : pal.textMuted);
                    p.drawText(QRectF(whiteX[m] - 4, keyTop + keyH + 2, whiteW + 8, 14),
                               Qt::AlignCenter, QString("C%1").arg((m / 12) - 1));
                }
                wi++;
            }
        }
        for (int m = 21; m <= 108; ++m) {
            if (MusicTheory::isBlackKey(m)) {
                float cx = whiteX[m - 1] + whiteW;
                QRectF kr(cx - blackW * 0.5f, keyTop, blackW, blackH);
                p.setPen(QPen(pal.borderStrong, 0.6));
                p.setBrush(heatColor(errors_[m], true));
                p.drawRoundedRect(kr, 1.8, 1.8);
            }
        }
    }

private:
    std::array<int, 128> errors_{};
    int maxErr_ = 0;
    UiTheme theme_;
};

PracticeStatsDialog::PracticeStatsDialog(const PracticeStatsSnapshot& snap,
                                         const SongLibrary& library,
                                         UiTheme theme,
                                         QWidget* parent)
    : QDialog(parent), theme_(theme) {
    setWindowTitle(QStringLiteral("练琴成长报告与薄弱音区分析"));
    resize(780, 580);
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this](UiTheme t, bool) { setTheme(t); });

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 18, 20, 16);
    root->setSpacing(12);

    // Header
    auto* titleLbl = new QLabel(QStringLiteral("练琴成长报告"), this);
    titleLbl->setStyleSheet("font-size:17px; font-weight:700;");
    auto* subLbl = new QLabel(QStringLiteral("自动追踪你的每日有效弹奏时长、课程通关星级与识谱/跟弹薄弱音区"), this);
    subLbl->setProperty("muted", true);
    root->addWidget(titleLbl);
    root->addWidget(subLbl);

    // Compute curriculum mastery stats
    int totalBuiltIn = 0, completedBuiltIn = 0, totalStars = 0, maxStars = 0;
    struct BookStat { QString name; int total = 0, done = 0, stars = 0, maxStars = 0, accSum = 0, accCount = 0; };
    BookStat books[3] = {
        { QStringLiteral("第一册 · 零基础入门") },
        { QStringLiteral("第二册 · 双手协调进阶") },
        { QStringLiteral("第三册 · 流畅名曲与经典") }
    };
    for (const auto& s : library.songs()) {
        if (s.bookIndex < 0 || s.bookIndex > 2) continue;
        auto prog = library.getProgress(s.id);
        totalBuiltIn++;
        maxStars += 3;
        totalStars += prog.stars;
        if (prog.stars > 0) completedBuiltIn++;

        auto& b = books[s.bookIndex];
        b.total++;
        b.maxStars += 3;
        b.stars += prog.stars;
        if (prog.stars > 0) b.done++;
        if (prog.bestAccuracy > 0) { b.accSum += prog.bestAccuracy; b.accCount++; }
    }

    // Row 1: 4 KPI Cards
    auto* kpiRow = new QHBoxLayout();
    kpiRow->setSpacing(10);
    auto makeKpi = [&](const QString& label, const QString& value) {
        auto* c = new QFrame(this);
        c->setProperty("card", true);
        auto* cl = new QVBoxLayout(c);
        cl->setContentsMargins(14, 10, 14, 10);
        cl->setSpacing(3);
        auto* l1 = new QLabel(label, c);
        l1->setProperty("muted", true);
        auto* l2 = new QLabel(value, c);
        l2->setProperty("tone", QStringLiteral("ok"));
        l2->setProperty("readout", true);
        l2->setStyleSheet("font-size:20px; font-weight:700;");
        cl->addWidget(l1);
        cl->addWidget(l2);
        kpiRow->addWidget(c, 1);
    };

    int todayMins = static_cast<int>(std::round(snap.todaySec / 60.0));
    makeKpi(QStringLiteral("今日有效练琴"), QString("%1 分钟").arg(todayMins));
    makeKpi(QStringLiteral("连续打卡"), QString("%1 天").arg(snap.streakDays));
    makeKpi(QStringLiteral("累计弹奏"), QString("%1 音").arg(snap.totalNotes));
    makeKpi(QStringLiteral("课程星级"), QString("%1 / %2 ★").arg(totalStars).arg(maxStars));
    root->addLayout(kpiRow);

    // Row 2: 7-Day Bar Chart (Left 54%) + 3-Book Mastery (Right 46%)
    auto* midRow = new QHBoxLayout();
    midRow->setSpacing(12);

    auto* chartCard = new QFrame(this);
    chartCard->setProperty("card", true);
    auto* chartLay = new QVBoxLayout(chartCard);
    chartLay->setContentsMargins(14, 12, 14, 10);
    chartLay->setSpacing(6);
    auto* chartHdr = new QLabel(QStringLiteral("最近 7 天每日练琴时长（分钟）"), chartCard);
    chartHdr->setProperty("sectionTitle", true);
    chartLay->addWidget(chartHdr);
    chartWidget_ = new DailyBarChartWidget(snap.last7Days, theme_, chartCard);
    chartLay->addWidget(chartWidget_, 1);
    midRow->addWidget(chartCard, 54);

    auto* bookCard = new QFrame(this);
    bookCard->setProperty("card", true);
    auto* bookLay = new QVBoxLayout(bookCard);
    bookLay->setContentsMargins(14, 12, 14, 12);
    bookLay->setSpacing(10);
    auto* bookHdr = new QLabel(QStringLiteral("三册课程通关进度（已通关 %1 / %2 课）")
                                   .arg(completedBuiltIn).arg(totalBuiltIn), bookCard);
    bookHdr->setProperty("sectionTitle", true);
    bookLay->addWidget(bookHdr);

    for (const auto& b : books) {
        auto* rowTop = new QHBoxLayout();
        auto* bn = new QLabel(b.name, bookCard);
        bn->setStyleSheet("font-size:12px; font-weight:600;");
        QString statStr = QString("%1/%2 课 · %3/%4 ★").arg(b.done).arg(b.total).arg(b.stars).arg(b.maxStars);
        if (b.accCount > 0) statStr += QString(" · 均准 %1%").arg(b.accSum / b.accCount);
        auto* bs = new QLabel(statStr, bookCard);
        bs->setProperty("muted", true);
        bs->setProperty("readout", true);
        bs->setStyleSheet("font-size:11px;");
        rowTop->addWidget(bn);
        rowTop->addStretch();
        rowTop->addWidget(bs);
        bookLay->addLayout(rowTop);

        auto* bar = new QProgressBar(bookCard);
        bar->setRange(0, std::max(1, b.maxStars));
        bar->setValue(b.stars);
        bar->setTextVisible(false);
        bar->setFixedHeight(8);
        bookLay->addWidget(bar);
    }
    bookLay->addStretch();
    midRow->addWidget(bookCard, 46);
    root->addLayout(midRow, 1);

    // Row 3: 88-Key Weak-Note Heatmap Card
    auto* heatCard = new QFrame(this);
    heatCard->setProperty("card", true);
    auto* heatLay = new QVBoxLayout(heatCard);
    heatLay->setContentsMargins(14, 12, 14, 10);
    heatLay->setSpacing(6);

    auto* heatTop = new QHBoxLayout();
    auto* heatHdr = new QLabel(QStringLiteral("88 键薄弱音区热力图（识谱与练曲错音累计）"), heatCard);
    heatHdr->setProperty("sectionTitle", true);
    auto* legend = new QLabel(QStringLiteral("颜色越深红 = 越容易按错"), heatCard);
    legend->setProperty("muted", true);
    legend->setStyleSheet("font-size:11px;");
    heatTop->addWidget(heatHdr);
    heatTop->addStretch();
    heatTop->addWidget(legend);
    heatLay->addLayout(heatTop);

    heatWidget_ = new HeatmapKeyboardWidget(snap.noteErrors, theme_, heatCard);
    heatLay->addWidget(heatWidget_);

    // Top 5 weakest notes summary
    std::vector<std::pair<int, int>> ranked;
    for (int m = 21; m <= 108; ++m) {
        if (snap.noteErrors[m] > 0) ranked.push_back({ snap.noteErrors[m], m });
    }
    std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first > b.first; });

    QString weakText;
    if (ranked.empty()) {
        weakText = QStringLiteral("暂无错音记录 — 在「识谱练耳」或「课程练曲」中弹奏后，这里会自动标出你的高频易错音区。");
    } else {
        weakText = QStringLiteral("重点强化音符 Top 5：");
        int showN = std::min<int>(5, static_cast<int>(ranked.size()));
        for (int i = 0; i < showN; ++i) {
            NoteInfo ni = MusicTheory::getNoteInfo(ranked[i].second, false);
            if (i > 0) weakText += QStringLiteral("  ·  ");
            weakText += QString("%1 (%2) ×%3")
                            .arg(QString::fromStdWString(ni.nameSharp))
                            .arg(QString::fromStdWString(ni.solfege))
                            .arg(ranked[i].first);
        }
    }
    auto* weakLbl = new QLabel(weakText, heatCard);
    weakLbl->setWordWrap(true);
    if (ranked.empty()) {
        weakLbl->setProperty("muted", true);
        weakLbl->setStyleSheet("font-size:11px;");
    } else {
        weakLbl->setProperty("tone", QStringLiteral("ok"));
        weakLbl->setStyleSheet("font-size:12px; font-weight:600;");
    }
    heatLay->addWidget(weakLbl);
    root->addWidget(heatCard);

    // Footer buttons
    auto* foot = new QHBoxLayout();
    auto* resetBtn = new QPushButton(QStringLiteral("清空错音热力图"), this);
    resetBtn->setFixedWidth(130);
    resetBtn->setEnabled(!ranked.empty());
    connect(resetBtn, &QPushButton::clicked, this, [this]() {
        emit resetMistakesRequested();
        accept();
    });
    auto* closeBtn = new QPushButton(QStringLiteral("完成"), this);
    closeBtn->setProperty("accent", true);
    closeBtn->setFixedWidth(96);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    foot->addWidget(resetBtn);
    foot->addStretch();
    foot->addWidget(closeBtn);
    root->addLayout(foot);
    setTheme(theme_);
}

void PracticeStatsDialog::setTheme(UiTheme theme) {
    theme_ = theme;
    if (chartWidget_) chartWidget_->setTheme(theme);
    if (heatWidget_) heatWidget_->setTheme(theme);
}

} // namespace piano::qtui
