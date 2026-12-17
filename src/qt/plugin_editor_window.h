#pragma once

#include "plugins/instrument_plugin.h"
#include "theme_tokens.h"

#include <QSize>
#include <QWidget>
#include <utility>

namespace piano::qtui {

// Native Win32 HWND container for hosted CLAP plugin editors with explicit
// Qt logical px <-> Win32 physical px conversion across 100%/125%/150%/200% DPI.
class PluginEditorWindow : public QWidget {
    Q_OBJECT
public:
    explicit PluginEditorWindow(UiTheme theme, QWidget* parent = nullptr);
    ~PluginEditorWindow() override;

    bool openForPlugin(IInstrumentPlugin* plugin);
    void closeEditor();
    bool isEditorOpen() const { return plugin_ != nullptr; }
    void setTheme(UiTheme theme);

    static QSize physicalToLogical(uint32_t physW, uint32_t physH, double dpr);
    static std::pair<uint32_t, uint32_t> logicalToPhysical(const QSize& logicalSize, double dpr);

signals:
    void editorClosed();

protected:
    void resizeEvent(QResizeEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    bool event(QEvent* event) override;

private:
    double currentDpiScale() const;
    void applyPluginPhysicalSize(uint32_t physW, uint32_t physH);
    void handleDpiChange();

    UiTheme theme_ = UiTheme::ConcertDark;
    IInstrumentPlugin* plugin_ = nullptr;
    QWidget* hostCanvas_ = nullptr;
    bool resizable_ = false;
    bool isFloating_ = false;
    bool suppressResizeForward_ = false;
    double lastDpr_ = 1.0;
};

} // namespace piano::qtui
