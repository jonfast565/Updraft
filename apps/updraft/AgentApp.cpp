#include "AgentApp.h"

#include "AgentScreens.h"
#include "updraft/base/AppPaths.h"
#include "updraft/base/BuildVersion.h"
#include "updraft/help_ui/HelpViewer.h"
#include "updraft/quick_style/PaneSizes.h"
#include "updraft/quick_style/Theme.h"
#include "updraft/ui_style/Icons.h"

#include <QMessageBox>

using namespace updraft;

AgentApp::AgentApp(QApplication& app)
    : m_app(app)
{
    QApplication::setApplicationName("Updraft");
    QApplication::setApplicationVersion(base::BuildVersion::text());
    QGuiApplication::setDesktopFileName("updraft");     // Linux: the entry with its name and icon
    QApplication::setWindowIcon(ui_style::brandIcon()); // dialogs and the window fallback (Linux, Windows taskbar)
    QApplication::setQuitOnLastWindowClosed(false);     // lives in the tray
    m_instance = std::make_unique<ui::SingleInstance>();
}

int AgentApp::run()
{
    readOptions();

    if (!m_parser.isSet("socket") && !m_parser.isSet("embedded-agent") && !m_instance->claim())
    {
        return 0; // the running one shows itself
    }

    if (m_parser.isSet("embedded-agent") && !startEmbedded())
    {
        return 1;
    }

    quick_style::Theme::instance()->keepIn(quick_style::Theme::sharedSettings());
    quick_style::PaneSizes::instance()->keepIn(quick_style::Theme::sharedSettings());

    const auto places = quick_style::Theme::sharedSettings(); // where the help window was
    const help_ui::HelpViewer help(places.get());             // before the window, which offers it
    AgentScreens screens(m_app, *m_instance, agents(), m_embedded.get());

    screens.start(m_parser.isSet("show"));
    return QApplication::exec();
}

void AgentApp::readOptions()
{
    m_parser.addHelpOption();
    m_parser.addVersionOption();
    m_parser.addOptions(
    {
        { "embedded-agent", "Run the update agent inside this process (user scope)" },
        { "config", "Agent configuration for --embedded-agent", "file" },
        { "socket", "Connect to this IPC socket instead of the default agents", "name" },
        { "show", "Open the main window at startup" }
    });
    m_parser.process(m_app);
}

bool AgentApp::startEmbedded()
{
    m_embedded = std::make_unique<EmbeddedAgent>(m_reactor, m_parser.value("config").toStdString());

    std::string why;

    if (m_embedded->start(&why))
    {
        return true;
    }

    QMessageBox::critical(nullptr, "Updraft", QStringLiteral("Embedded agent: %1").arg(QString::fromStdString(why)));
    return false;
}

// The sockets of the agents this window shows
QStringList AgentApp::agents() const
{
    if (m_embedded)
    {
        return { QString::fromStdString(m_embedded->name()) };
    }

    if (m_parser.isSet("socket"))
    {
        return { m_parser.value("socket") };
    }

    return
    {
        QString::fromStdString(base::AppPaths::ipcSocketName(base::AppPaths::Scope::System)),
        QString::fromStdString(base::AppPaths::ipcSocketName(base::AppPaths::Scope::User))
    };
}
