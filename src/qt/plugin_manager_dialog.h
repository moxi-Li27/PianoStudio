#pragma once

#include "plugins/instrument_plugin.h"
#include "plugins/synth_router.h"
#include "theme_tokens.h"

#include <QDialog>
#include <QStringList>
#include <vector>

class QLabel;
class QListWidget;
class QPushButton;
class QVBoxLayout;

namespace piano::qtui {

// Plain-Chinese professional external instrument plugin manager (CLAP now, VST3 boundary ready).
// Allows scanning system/custom CLAP folders, loading/unloading safely, opening the High-DPI
// native plugin editor window, viewing reported latency, and adjusting quick parameters.
class PluginManagerDialog : public QDialog {
    Q_OBJECT
public:
    explicit PluginManagerDialog(SynthRouter& router,
                                 const QStringList& customSearchDirs,
                                 UiTheme theme,
                                 QWidget* parent = nullptr);

    QStringList customSearchDirs() const { return customDirs_; }
    void setTheme(UiTheme theme);

signals:
    void customSearchDirsChanged(const QStringList& dirs);
    void pluginLoadRequested(const PluginDescriptor& desc);
    void pluginUnloadRequested();
    void openPluginEditorRequested();
    void pluginProgramChanged(int program);

private:
    void rescanPlugins();
    void rebuildActiveStatusUi();
    void rebuildParametersUi();
    void addCustomDirectory();
    void browseSingleClapFile();

    SynthRouter& router_;
    QStringList customDirs_;
    UiTheme theme_ = UiTheme::ConcertDark;
    std::vector<PluginDescriptor> discovered_;

    QLabel* activeStatusLbl_ = nullptr;
    QLabel* latencyStatusLbl_ = nullptr;
    QLabel* dirsSummaryLbl_ = nullptr;
    QListWidget* pluginList_ = nullptr;
    QPushButton* loadBtn_ = nullptr;
    QPushButton* unloadBtn_ = nullptr;
    QPushButton* openGuiBtn_ = nullptr;
    QVBoxLayout* paramsLay_ = nullptr;
};

} // namespace piano::qtui
