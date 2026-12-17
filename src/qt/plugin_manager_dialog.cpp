#include "plugin_manager_dialog.h"
#include "plugins/clap/clap_scanner.h"
#include "theme_manager.h"

#include <QDir>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace piano::qtui {

namespace {
void clearLayout(QLayout* lay) {
    if (!lay) return;
    while (QLayoutItem* item = lay->takeAt(0)) {
        if (QWidget* w = item->widget()) w->deleteLater();
        delete item;
    }
}
} // namespace

PluginManagerDialog::PluginManagerDialog(SynthRouter& router,
                                         const QStringList& customSearchDirs,
                                         UiTheme theme,
                                         QWidget* parent)
    : QDialog(parent), router_(router), customDirs_(customSearchDirs), theme_(theme) {
    setWindowTitle(QStringLiteral("专业音源插件管理（CLAP 钢琴音源）"));
    setMinimumSize(640, 560);
    resize(680, 600);
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this](UiTheme t, bool) { setTheme(t); });

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);

    // 1. Active Plugin Status Card
    auto* statusCard = new QFrame(this);
    statusCard->setProperty("card", true);
    auto* stLay = new QVBoxLayout(statusCard);
    stLay->setContentsMargins(14, 12, 14, 12);
    stLay->setSpacing(8);

    auto* stTop = new QHBoxLayout();
    activeStatusLbl_ = new QLabel(statusCard);
    activeStatusLbl_->setStyleSheet("font-size:14px; font-weight:700;");
    latencyStatusLbl_ = new QLabel(statusCard);
    latencyStatusLbl_->setProperty("muted", true);
    latencyStatusLbl_->setProperty("readout", true);
    stTop->addWidget(activeStatusLbl_, 1);
    stTop->addWidget(latencyStatusLbl_);
    stLay->addLayout(stTop);

    auto* stBtns = new QHBoxLayout();
    stBtns->setSpacing(8);
    openGuiBtn_ = new QPushButton(QStringLiteral("打开插件界面"), statusCard);
    openGuiBtn_->setProperty("accent", true);
    openGuiBtn_->setCursor(Qt::PointingHandCursor);
    connect(openGuiBtn_, &QPushButton::clicked, this, &PluginManagerDialog::openPluginEditorRequested);

    unloadBtn_ = new QPushButton(QStringLiteral("停用插件（切回内置 / .sf2 音源）"), statusCard);
    unloadBtn_->setCursor(Qt::PointingHandCursor);
    connect(unloadBtn_, &QPushButton::clicked, this, [this]() {
        emit pluginUnloadRequested();
        rebuildActiveStatusUi();
        rebuildParametersUi();
    });

    stBtns->addWidget(openGuiBtn_);
    stBtns->addWidget(unloadBtn_);
    stBtns->addStretch(1);
    stLay->addLayout(stBtns);
    root->addWidget(statusCard);

    // 2. Discovered CLAP Instruments Card
    auto* scanCard = new QFrame(this);
    scanCard->setProperty("card", true);
    auto* scLay = new QVBoxLayout(scanCard);
    scLay->setContentsMargins(14, 12, 14, 12);
    scLay->setSpacing(8);

    auto* scHdr = new QHBoxLayout();
    auto* scTitle = new QLabel(QStringLiteral("已发现的 CLAP 乐器插件（支持 Pianoteq 8+ 等专业音源）"), scanCard);
    scTitle->setStyleSheet("font-weight:700;");
    auto* addDirBtn = new QPushButton(QStringLiteral("+ 添加扫描目录"), scanCard);
    addDirBtn->setProperty("chip", true);
    addDirBtn->setCursor(Qt::PointingHandCursor);
    connect(addDirBtn, &QPushButton::clicked, this, &PluginManagerDialog::addCustomDirectory);

    auto* browseFileBtn = new QPushButton(QStringLiteral("选择 .clap 文件…"), scanCard);
    browseFileBtn->setProperty("chip", true);
    browseFileBtn->setCursor(Qt::PointingHandCursor);
    connect(browseFileBtn, &QPushButton::clicked, this, &PluginManagerDialog::browseSingleClapFile);

    auto* rescanBtn = new QPushButton(QStringLiteral("↻ 重新扫描"), scanCard);
    rescanBtn->setProperty("chip", true);
    rescanBtn->setCursor(Qt::PointingHandCursor);
    connect(rescanBtn, &QPushButton::clicked, this, &PluginManagerDialog::rescanPlugins);

    scHdr->addWidget(scTitle, 1);
    scHdr->addWidget(addDirBtn);
    scHdr->addWidget(browseFileBtn);
    scHdr->addWidget(rescanBtn);
    scLay->addLayout(scHdr);

    dirsSummaryLbl_ = new QLabel(scanCard);
    dirsSummaryLbl_->setProperty("muted", true);
    dirsSummaryLbl_->setWordWrap(true);
    dirsSummaryLbl_->setStyleSheet("font-size:11px;");
    scLay->addWidget(dirsSummaryLbl_);

    pluginList_ = new QListWidget(scanCard);
    pluginList_->setMinimumHeight(140);
    pluginList_->setAlternatingRowColors(false);
    connect(pluginList_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem*) {
        int row = pluginList_->currentRow();
        if (row >= 0 && row < static_cast<int>(discovered_.size())) {
            emit pluginLoadRequested(discovered_[row]);
            rebuildActiveStatusUi();
            rebuildParametersUi();
        }
    });
    scLay->addWidget(pluginList_, 1);

    auto* listFoot = new QHBoxLayout();
    loadBtn_ = new QPushButton(QStringLiteral("启用选中音源插件"), scanCard);
    loadBtn_->setProperty("accent", true);
    loadBtn_->setCursor(Qt::PointingHandCursor);
    connect(loadBtn_, &QPushButton::clicked, this, [this]() {
        int row = pluginList_->currentRow();
        if (row >= 0 && row < static_cast<int>(discovered_.size())) {
            emit pluginLoadRequested(discovered_[row]);
            rebuildActiveStatusUi();
            rebuildParametersUi();
        }
    });
    listFoot->addWidget(loadBtn_);
    listFoot->addStretch(1);
    scLay->addLayout(listFoot);
    root->addWidget(scanCard, 1);

    // 3. Quick Generic Parameters Card (usable even when plugin has no GUI or quick tweaks)
    auto* paramCard = new QFrame(this);
    paramCard->setProperty("card", true);
    auto* pcLay = new QVBoxLayout(paramCard);
    pcLay->setContentsMargins(14, 10, 14, 10);
    pcLay->setSpacing(6);

    auto* pTitle = new QLabel(QStringLiteral("常用插件参数快调"), paramCard);
    pTitle->setStyleSheet("font-weight:700;");
    pcLay->addWidget(pTitle);

    auto* pScroll = new QScrollArea(paramCard);
    pScroll->setWidgetResizable(true);
    pScroll->setFrameShape(QFrame::NoFrame);
    pScroll->setMaximumHeight(130);
    auto* pBody = new QWidget(pScroll);
    paramsLay_ = new QVBoxLayout(pBody);
    paramsLay_->setContentsMargins(0, 0, 0, 0);
    paramsLay_->setSpacing(6);
    pScroll->setWidget(pBody);
    pcLay->addWidget(pScroll);
    root->addWidget(paramCard);

    // Footer
    auto* foot = new QHBoxLayout();
    auto* hint = new QLabel(QStringLiteral("提示：若插件异常，系统将自动无缝降级回内置 / .sf2 钢琴音源，确保不断声。"), this);
    hint->setProperty("muted", true);
    hint->setStyleSheet("font-size:11px;");
    auto* okBtn = new QPushButton(QStringLiteral("完成"), this);
    okBtn->setFixedWidth(88);
    connect(okBtn, &QPushButton::clicked, this, &QDialog::accept);
    foot->addWidget(hint, 1);
    foot->addWidget(okBtn);
    root->addLayout(foot);

    rescanPlugins();
    rebuildActiveStatusUi();
    rebuildParametersUi();
}

void PluginManagerDialog::setTheme(UiTheme theme) {
    theme_ = theme;
    update();
}

void PluginManagerDialog::addCustomDirectory() {
    QString dir = QFileDialog::getExistingDirectory(this, QStringLiteral("选择 CLAP 插件所在文件夹"));
    if (dir.isEmpty()) return;
    QString norm = QDir::toNativeSeparators(dir);
    if (!customDirs_.contains(norm, Qt::CaseInsensitive)) {
        customDirs_.append(norm);
        emit customSearchDirsChanged(customDirs_);
    }
    rescanPlugins();
}

void PluginManagerDialog::browseSingleClapFile() {
    QString file = QFileDialog::getOpenFileName(
        this, QStringLiteral("选择 .clap 乐器插件文件"), QString(),
        QStringLiteral("CLAP 插件 (*.clap);;所有文件 (*.*)"));
    if (file.isEmpty()) return;

    std::wstring err;
    auto found = ClapScanner::scanFile(file.toStdWString(), &err);
    if (found.empty()) {
        activeStatusLbl_->setText(QStringLiteral("未在该文件中找到可用乐器插件：") + QString::fromStdWString(err));
        return;
    }

    QString parentDir = QDir::toNativeSeparators(QFileInfo(file).absolutePath());
    if (!customDirs_.contains(parentDir, Qt::CaseInsensitive)) {
        customDirs_.append(parentDir);
        emit customSearchDirsChanged(customDirs_);
    }
    emit pluginLoadRequested(found[0]);
    rescanPlugins();
    rebuildActiveStatusUi();
    rebuildParametersUi();
}

void PluginManagerDialog::rescanPlugins() {
    std::vector<std::wstring> searchDirs = ClapScanner::defaultSearchPaths();
    QStringList displayDirs;
    for (const auto& d : searchDirs) displayDirs << QString::fromStdWString(d);
    for (const QString& cd : customDirs_) {
        searchDirs.push_back(cd.toStdWString());
        displayDirs << cd;
    }
    dirsSummaryLbl_->setText(QStringLiteral("扫描目录：%1").arg(displayDirs.join(QStringLiteral("  |  "))));

    discovered_ = ClapScanner::scanDirectories(searchDirs);
    pluginList_->clear();
    if (discovered_.empty()) {
        auto* emptyItem = new QListWidgetItem(
            QStringLiteral("未在默认目录检测到 CLAP 乐器插件。可点击上方「+ 添加扫描目录」或「选择 .clap 文件…」导入。"));
        emptyItem->setFlags(Qt::NoItemFlags);
        pluginList_->addItem(emptyItem);
        loadBtn_->setEnabled(false);
    } else {
        for (const auto& d : discovered_) {
            QString line = QStringLiteral("%1  —  %2%3")
                               .arg(QString::fromStdWString(d.name))
                               .arg(QString::fromStdWString(d.vendor))
                               .arg(d.version.empty() ? QString() : QStringLiteral(" (v%1)").arg(QString::fromStdWString(d.version)));
            auto* item = new QListWidgetItem(line);
            item->setToolTip(QString::fromStdWString(d.binaryPath));
            pluginList_->addItem(item);
        }
        pluginList_->setCurrentRow(0);
        loadBtn_->setEnabled(true);
    }
}

void PluginManagerDialog::rebuildActiveStatusUi() {
    IInstrumentPlugin* p = router_.activePlugin();
    if (p && router_.hasActivePlugin()) {
        activeStatusLbl_->setText(QStringLiteral("当前音源：● CLAP 插件 — %1")
                                      .arg(QString::fromStdWString(p->descriptor().name)));
        uint32_t latSamples = p->latencySamples();
        double latMs = p->latencyMs();
        latencyStatusLbl_->setText(latSamples > 0
            ? QStringLiteral("插件上报延迟：%1 采样 (%2 ms，已自动补偿)").arg(latSamples).arg(latMs, 0, 'f', 1)
            : QStringLiteral("插件上报延迟：0 ms（零前瞻超低延迟）"));
        openGuiBtn_->setEnabled(p->hasGui());
        unloadBtn_->setEnabled(true);
    } else {
        activeStatusLbl_->setText(QStringLiteral("当前音源：内置 / .sf2 本地钢琴（未启用外接插件）"));
        latencyStatusLbl_->setText(QStringLiteral("插件上报延迟：—"));
        openGuiBtn_->setEnabled(false);
        unloadBtn_->setEnabled(false);
    }
}

void PluginManagerDialog::rebuildParametersUi() {
    clearLayout(paramsLay_);
    IInstrumentPlugin* p = router_.activePlugin();
    if (!p || !router_.hasActivePlugin()) {
        auto* lbl = new QLabel(QStringLiteral("启用 CLAP 插件后，可在此快速微调常用音色参数，或点击「打开插件界面」操作原厂 UI。"), this);
        lbl->setProperty("muted", true);
        paramsLay_->addWidget(lbl);
        return;
    }

    auto params = p->enumerateParameters();
    int shown = 0;
    for (const auto& info : params) {
        if (info.readOnly || info.maxValue <= info.minValue) continue;
        if (++shown > 12) break; // keep dialog crisp; full UI is in native editor

        double curVal = info.defaultValue;
        p->getParameterValue(info.id, curVal);

        auto* rowW = new QWidget(this);
        auto* rl = new QHBoxLayout(rowW);
        rl->setContentsMargins(0, 0, 0, 0);
        rl->setSpacing(8);

        auto* nameLbl = new QLabel(QString::fromStdWString(info.name), rowW);
        nameLbl->setFixedWidth(160);
        nameLbl->setProperty("muted", true);

        auto* slider = new QSlider(Qt::Horizontal, rowW);
        slider->setRange(0, 1000);
        double norm = (curVal - info.minValue) / std::max(1e-9, info.maxValue - info.minValue);
        slider->setValue(std::clamp(static_cast<int>(std::lround(norm * 1000.0)), 0, 1000));

        auto* valLbl = new QLabel(QString::number(curVal, 'f', 2), rowW);
        valLbl->setFixedWidth(54);
        valLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        valLbl->setProperty("readout", true);

        uint32_t pid = info.id;
        double minV = info.minValue;
        double maxV = info.maxValue;
        bool stepped = info.stepped;
        connect(slider, &QSlider::valueChanged, this, [this, pid, minV, maxV, stepped, valLbl](int sv) {
            double v = minV + (static_cast<double>(sv) / 1000.0) * (maxV - minV);
            if (stepped) v = std::round(v);
            valLbl->setText(QString::number(v, 'f', stepped ? 0 : 2));
            if (IInstrumentPlugin* active = router_.activePlugin()) {
                active->setParameterValue(pid, v);
            }
        });

        rl->addWidget(nameLbl);
        rl->addWidget(slider, 1);
        rl->addWidget(valLbl);
        paramsLay_->addWidget(rowW);
    }

    if (shown == 0) {
        auto* lbl = new QLabel(QStringLiteral("该插件未暴露通用滑块参数，请直接点击上方「打开插件界面」调节音色。"), this);
        lbl->setProperty("muted", true);
        paramsLay_->addWidget(lbl);
    }
}

} // namespace piano::qtui
