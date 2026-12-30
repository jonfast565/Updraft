#include "IdeApp.h"

#include "updraft/base/BuildVersion.h"
#include "updraft/help_ui/HelpViewer.h"
#include "updraft/ide_ui/IdeWindow.h"
#include "updraft/quick_style/PaneSizes.h"
#include "updraft/quick_style/Theme.h"
#include "updraft/ui_style/Icons.h"

#include <QCommandLineParser>
#include <QFileInfo>
#include <QSettings>

using namespace updraft;

IdeApp::IdeApp(QApplication& app)
    : m_app(app)
{
    QApplication::setApplicationName("Updraft IDE");
    QApplication::setApplicationVersion(base::BuildVersion::text());
    QGuiApplication::setDesktopFileName("updraft-ide"); // Linux: the entry with its name and icon
    QApplication::setOrganizationName("Updraft");
    QApplication::setWindowIcon(ui_style::ideIcon());
}

int IdeApp::run()
{
    QCommandLineParser parser;

    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument("script", "Scripts to open", "[script.uds...]");
    parser.process(m_app);

    quick_style::Theme::instance()->keepIn(quick_style::Theme::sharedSettings());
    quick_style::PaneSizes::instance()->keepIn(quick_style::Theme::sharedSettings());

    QSettings settings;
    const help_ui::HelpViewer help(&settings); // before the window, which offers it
    ide_ui::IdeWindow window(&settings);

    window.takeFiles();

    // Quitting is closing the window: unsaved changes are asked about.
    QObject::connect(&window, &ide_ui::IdeWindow::quitRequested, window.window(), &QWindow::close);
    window.show();

    for (const QString& file : parser.positionalArguments())
    {
        window.tabs()->open(QFileInfo(file).absoluteFilePath());
    }

    return QApplication::exec();
}
