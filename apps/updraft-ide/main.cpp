// updraft-ide: writes installer scripts and designs their pages.
#include "updraft/ide_ui/IdeWindow.h"
#include "updraft/quick_style/Graphics.h"
#include "updraft/quick_style/Theme.h"
#include "updraft/ui_style/Icons.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QSettings>

using namespace updraft;

int main(int argc, char **argv)
{
    const quick_style::Graphics graphics(argc, argv);   // before everything it would have to wait for
    QApplication app(argc, argv);
    QApplication::setApplicationName("Updraft IDE");
    QApplication::setOrganizationName("Updraft");
    QApplication::setWindowIcon(ui_style::ideIcon());
    QCommandLineParser p;
    p.addHelpOption();
    p.addPositionalArgument("script", "Script to open", "[script.uds]");
    p.process(app);

    quick_style::Theme::instance()->keepIn(quick_style::Theme::sharedSettings());
    QSettings settings;
    ide_ui::IdeWindow window(&settings);
    window.takeFiles();
    // Quitting is closing the window: unsaved changes are asked about.
    QObject::connect(&window, &ide_ui::IdeWindow::quitRequested, window.window(), &QWindow::close);
    window.show();
    if (const QStringList files = p.positionalArguments(); !files.isEmpty()) window.desk()->open(QFileInfo(files.first()).absoluteFilePath());
    return app.exec();
}
