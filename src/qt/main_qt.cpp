#include "main_window.h"
#include "music_font.h"

#include "ElaApplication.h"

#include <QApplication>
#include <QFont>
#include <QIcon>

int main(int argc, char* argv[]) {
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
        Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);

    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("PianoStudio"));
    app.setWindowIcon(QIcon(QStringLiteral(":/icons/pianostudio.png")));
    app.setFont(QFont("Microsoft YaHei UI", 10));

    piano::qtui::MusicFont::init();
    eApp->init();

    piano::qtui::PianoMainWindow win;
    win.show();
    return app.exec();
}
