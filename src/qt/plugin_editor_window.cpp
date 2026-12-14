#include "plugin_editor_window.h"
#include "theme_manager.h"

#include <QCloseEvent>
#include <QEvent>
#include <QResizeEvent>
#include <QScreen>
#include <QVBoxLayout>
#include <QWindow>

#include <algorithm>
#include <cmath>

namespace piano::qtui {

PluginEditorWindow::PluginEditorWindow(UiTheme theme, QWidget* parent)
    : QWidget(parent, Qt::Window), theme_(theme) {
    setAttribute(Qt::WA_DeleteOnClose, false);
    setAutoFillBackground(true);
    setBackgroundRole(QPalette::Window);
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this,
            [this](UiTheme t, bool) { setTheme(t); });

    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    // Pure native Win32 child HWND canvas for CLAP plugin GUI embedding
    hostCanvas_ = new QWidget(this);
    hostCanvas_->setAttribute(Qt::WA_NativeWindow, true);
    hostCanvas_->setAttribute(Qt::WA_DontCreateNativeAncestors, true);
    hostCanvas_->setAttribute(Qt::WA_PaintOnScreen, true);
    hostCanvas_->setAttribute(Qt::WA_NoSystemBackground, true);
    lay->addWidget(hostCanvas_, 1);
}

void PluginEditorWindow::setTheme(UiTheme theme) {
    theme_ = theme;
    update();
}

PluginEditorWindow::~PluginEditorWindow() {
    closeEditor();
}

QSize PluginEditorWindow::physicalToLogical(uint32_t physW, uint32_t physH, double dpr) {
    double s = std::clamp(dpr, 0.5, 4.0);
    int lw = std::max(160, static_cast<int>(std::lround(static_cast<double>(physW) / s)));
    int lh = std::max(120, static_cast<int>(std::lround(static_cast<double>(physH) / s)));
    return QSize(lw, lh);
}

std::pair<uint32_t, uint32_t> PluginEditorWindow::logicalToPhysical(const QSize& logicalSize, double dpr) {
    double s = std::clamp(dpr, 0.5, 4.0);
    uint32_t pw = std::max<uint32_t>(160, static_cast<uint32_t>(std::lround(static_cast<double>(logicalSize.width()) * s)));
    uint32_t ph = std::max<uint32_t>(120, static_cast<uint32_t>(std::lround(static_cast<double>(logicalSize.height()) * s)));
    return { pw, ph };
}

double PluginEditorWindow::currentDpiScale() const {
    if (QWindow* wh = windowHandle()) {
        double d = wh->devicePixelRatio();
        if (d > 0.1) return std::clamp(d, 0.5, 4.0);
    }
    return std::clamp(static_cast<double>(devicePixelRatioF()), 0.5, 4.0);
}

bool PluginEditorWindow::openForPlugin(IInstrumentPlugin* plugin) {
    closeEditor();
    if (!plugin || !plugin->hasGui()) return false;

    setWindowTitle(QStringLiteral("音源插件界面 — %1").arg(QString::fromStdWString(plugin->descriptor().name)));

    // Ensure Win32 HWND is materialized before passing to clap_plugin_gui::set_parent()
    ensurePolished();
    (void)winId();
    WId childHwnd = hostCanvas_->winId();
    lastDpr_ = currentDpiScale();

    PluginGuiSize guiSize{};
    if (!plugin->openGui(reinterpret_cast<void*>(childHwnd), lastDpr_, guiSize)) {
        return false;
    }

    plugin_ = plugin;
    resizable_ = guiSize.resizable;
    isFloating_ = guiSize.isFloating;

    if (isFloating_) {
        hide();
        return true;
    }

    plugin_->setGuiResizeCallback([this](uint32_t physW, uint32_t physH) {
        applyPluginPhysicalSize(physW, physH);
    });

    applyPluginPhysicalSize(guiSize.physicalWidth, guiSize.physicalHeight);
    show();
    raise();
    activateWindow();
    return true;
}

void PluginEditorWindow::applyPluginPhysicalSize(uint32_t physW, uint32_t physH) {
    if (physW == 0 || physH == 0) return;
    double dpr = currentDpiScale();
    QSize logical = physicalToLogical(physW, physH, dpr);

    suppressResizeForward_ = true;
    if (!resizable_) {
        setFixedSize(logical);
    } else {
        setMinimumSize(240, 160);
        setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
        resize(logical);
    }
    hostCanvas_->resize(logical);
    suppressResizeForward_ = false;
}

void PluginEditorWindow::handleDpiChange() {
    if (!plugin_ || isFloating_) return;
    double newDpr = currentDpiScale();
    if (std::fabs(newDpr - lastDpr_) < 0.01) return;
    lastDpr_ = newDpr;

    plugin_->setGuiScale(newDpr);
    auto [physW, physH] = logicalToPhysical(hostCanvas_->size(), newDpr);
    if (resizable_) {
        plugin_->adjustGuiSize(physW, physH);
        plugin_->resizeGui(physW, physH);
    }
}

void PluginEditorWindow::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (suppressResizeForward_ || !plugin_ || isFloating_ || !resizable_) return;

    double dpr = currentDpiScale();
    auto [physW, physH] = logicalToPhysical(hostCanvas_->size(), dpr);
    plugin_->adjustGuiSize(physW, physH);
    plugin_->resizeGui(physW, physH);
}

bool PluginEditorWindow::event(QEvent* ev) {
    if (ev && ev->type() == QEvent::ScreenChangeInternal) {
        handleDpiChange();
    }
    return QWidget::event(ev);
}

void PluginEditorWindow::closeEditor() {
    if (!plugin_) return;
    IInstrumentPlugin* p = plugin_;
    plugin_ = nullptr;
    p->setGuiResizeCallback(nullptr);
    p->closeGui();
    hide();
}

void PluginEditorWindow::closeEvent(QCloseEvent* event) {
    closeEditor();
    emit editorClosed();
    event->accept();
}

} // namespace piano::qtui
