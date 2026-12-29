#include "PackagerApp.h"

#include "updraft/base/BuildVersion.h"
#include "updraft/help_ui/HelpViewer.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/packager_ui/PackagerWindow.h"
#include "updraft/quick_style/Theme.h"
#include "updraft/ui_style/Icons.h"

#include <QCommandLineParser>
#include <QFileInfo>
#include <QSettings>

using namespace updraft;

PackagerApp::PackagerApp(QApplication& app)
    : m_app(app)
{
    QApplication::setApplicationName("Updraft Packager");
    QApplication::setApplicationVersion(base::BuildVersion::text());
    QGuiApplication::setDesktopFileName("updraft-packager"); // Linux: the entry with its name and icon
    QApplication::setOrganizationName("Updraft");
    QApplication::setWindowIcon(ui_style::packagerIcon());
}

int PackagerApp::run()
{
    QCommandLineParser parser;

    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument("file", "File or folder to package", "[file]");
    parser.process(m_app);

    quick_style::Theme::instance()->keepIn(quick_style::Theme::sharedSettings());
    keys::KeyRing::useSystem();
    keys::KnownFleet::useSystem();

    QSettings settings;
    const help_ui::HelpViewer help(&settings); // before the window, which offers it
    packager_ui::PackagerWindow window(&settings);

    QObject::connect(&window, &packager_ui::PackagerWindow::quitRequested, &m_app, &QApplication::quit);
    window.show();

    if (const QStringList files = parser.positionalArguments(); !files.isEmpty())
    {
        window.desk()->open(QFileInfo(files.first()).absoluteFilePath());
    }

    return QApplication::exec();
}
