// updraft-ide: writes installer scripts and designs their pages.
#include "updraft/base/BuildVersion.h"
#include "updraft/ide_ui/IdeWindow.h"
#include "updraft/quick_style/Graphics.h"
#include "updraft/quick_style/Theme.h"
#include "updraft/ui_style/Icons.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QSettings>

using namespace updraft;

int main(int argc, char** argv)
{
    const quick_style::Graphics graphics(argc, argv); // before everything it would have to wait for
    QApplication app(argc, argv);
    QApplication::setApplicationName("Updraft IDE");
    QApplication::setApplicationVersion(base::BuildVersion::text());
    QGuiApplication::setDesktopFileName("updraft-ide"); // Linux: the entry with its name and icon
    QApplication::setOrganizationName("Updraft");
    QApplication::setWindowIcon(ui_style::ideIcon());
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument("script", "Scripts to open", "[script.uds...]");
    parser.process(app);

    quick_style::Theme::instance()->keepIn(quick_style::Theme::sharedSettings());
    QSettings settings;
    ide_ui::IdeWindow window(&settings);
    window.takeFiles();
    // Quitting is closing the window: unsaved changes are asked about.
    QObject::connect(&window, &ide_ui::IdeWindow::quitRequested, window.window(), &QWindow::close);
    window.show();

    for (const QString& file : parser.positionalArguments())
    {
        window.tabs()->open(QFileInfo(file).absoluteFilePath());
    }

    return app.exec();
}
