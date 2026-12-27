// updraft-packager: makes packages and signed releases out of files of any kind.
#include "updraft/base/BuildVersion.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/packager_ui/PackagerWindow.h"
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
    QApplication::setApplicationName("Updraft Packager");
    QApplication::setApplicationVersion(base::BuildVersion::text());
    QGuiApplication::setDesktopFileName("updraft-packager"); // Linux: the entry with its name and icon
    QApplication::setOrganizationName("Updraft");
    QApplication::setWindowIcon(ui_style::packagerIcon());
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument("file", "File or folder to package", "[file]");
    parser.process(app);

    quick_style::Theme::instance()->keepIn(quick_style::Theme::sharedSettings());
    keys::KeyRing::useSystem();
    keys::KnownFleet::useSystem();
    QSettings settings;
    packager_ui::PackagerWindow window(&settings);
    QObject::connect(&window, &packager_ui::PackagerWindow::quitRequested, &app, &QApplication::quit);
    window.show();

    if (const QStringList files = parser.positionalArguments(); !files.isEmpty())
    {
        window.desk()->open(QFileInfo(files.first()).absoluteFilePath());
    }

    return app.exec();
}
