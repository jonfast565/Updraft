#include "PageLinks.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/Publishing.h"
#include "updraft/console_core/ResultsDesk.h"
#include "updraft/console_core/ServerCalls.h"
#include "updraft/fleet_forms/MessageForm.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/fleet_ui/ConsoleDesk.h"
#include "updraft/fleet_ui/LocalAccountForm.h"

#include <algorithm>

namespace updraft::fleet_ui
{

using ui_style::Tone;

PageLinks::PageLinks(ConsoleDesk& desk)
    : m_desk(desk),
      m_core(desk.core())
{}

void PageLinks::link()
{
    linkPackager();
    linkHelp();
    linkMachines();
    linkSoftware();
    linkKeys();
    linkClient();
    linkOutput();
}

void PageLinks::linkPackager()
{
    const auto console = [this]
    {
        const RoleGate* gate = m_core->session()->gate();
        const QString why = !m_desk.configured()    ? ConsoleDesk::tr("Sign in to the fleet server first.")
                            : gate->may("operator") ? QString()
                                                    : gate->why("operator");
        return packager_ui::OutputModel::Console
        {
            { m_core->client()->server().toString(QUrl::StripTrailingSlash).toStdString(), m_core->client()->token() },
            why
        };
    };

    m_desk.packager()->output()->setConsole(console);
    QObject::connect(m_core->session(), &SessionController::changed, m_desk.packager()->output(),
                     &packager_ui::OutputModel::refresh);
}

void PageLinks::linkHelp()
{
    QObject::connect(m_desk.help(), &HelpBoard::machineWanted, &m_desk, &ConsoleDesk::openMachine);

    const auto onAnswerWanted = [this](const QString& machine, const QString& title)
    {
        m_core->openPush(fleet::CommandAction::Message, {}, { machine });

        if (auto* form = qobject_cast<MessageForm*>(m_desk.sending()->form()); form && form->title().isEmpty())
        {
            form->setTitle(title);
        }
    };

    QObject::connect(m_desk.help(), &HelpBoard::answerWanted, &m_desk, onAnswerWanted);

    const auto onAdminWanted = [this](const QString& machine, const QString& account, int minutes)
    {
        m_core->openPush(fleet::CommandAction::LocalAccount, {}, { machine });

        auto* form = qobject_cast<LocalAccountForm*>(m_desk.sending()->form());
        if (form && m_desk.sending()->target()->target().machines == std::vector<std::string>{ machine.toStdString() })
        {
            form->use( // not one that was open for others
                { fleet::AccountChange::Op::Admin, account.toStdString(), minutes });
        }
    };

    QObject::connect(m_core, &ConsoleCore::adminWanted, &m_desk, onAdminWanted);
}

void PageLinks::linkMachines()
{
    QObject::connect(m_desk.newFleet(), &NewFleetDesk::machineWanted, &m_desk, &ConsoleDesk::addMachine);

    const auto onSettingWanted = [this](const QString& machine, const QString& path, const base::Json& value)
    {
        m_desk.setPlace(ConsoleDesk::Machines);
        m_desk.setMachinesView(ConsoleDesk::SettingsOfMachines);
        m_desk.machineSettings()->propose(machine, path, value);
        emit m_desk.windowWanted();
    };

    QObject::connect(m_core, &ConsoleCore::settingWanted, &m_desk, onSettingWanted);

    const auto onMachinesWanted = [this](const QString& category, const QString& tag)
    {
        m_desk.setMachinesView(ConsoleDesk::AllMachines);
        m_desk.machines()->clearFilters();
        m_desk.machines()->setValue(category, tag);
        m_desk.setPlace(ConsoleDesk::Machines);
    };

    QObject::connect(m_desk.software()->sorting(), &SortingDesk::machinesWanted, &m_desk, onMachinesWanted);

    const auto onSmartGroupWanted = [this](const QString& id)
    {
        m_desk.setMachinesView(ConsoleDesk::AllMachines);
        m_desk.machines()->clearFilters();
        m_desk.machines()->setSmartGroup(id);
        m_desk.setPlace(ConsoleDesk::Machines);
    };

    QObject::connect(m_desk.software()->sorting(), &SortingDesk::smartGroupWanted, &m_desk, onSmartGroupWanted);
}

void PageLinks::linkSoftware()
{
    const auto onPublishingWanted = [this]
    {
        m_desk.openSettings(QStringLiteral("publishing"));
    };

    QObject::connect(m_desk.software()->catalog(), &CatalogDesk::publishingWanted, &m_desk, onPublishingWanted);
    QObject::connect(m_desk.software()->assigned(), &AssignDesk::machineWanted, &m_desk, &ConsoleDesk::openMachine);
}

void PageLinks::linkKeys()
{
    const auto onJoiningWanted = [this]
    {
        m_desk.setMachinesView(ConsoleDesk::JoiningMachines);
        m_desk.setPlace(ConsoleDesk::Machines);
    };

    QObject::connect(m_desk.keys(), &KeysDesk::joiningWanted, &m_desk, onJoiningWanted);

    const auto onAccountsWanted = [this]
    {
        m_desk.setPlace(ConsoleDesk::Accounts);
    };

    QObject::connect(m_desk.keys(), &KeysDesk::accountsWanted, &m_desk, onAccountsWanted);
}

void PageLinks::linkClient()
{
    using C = QtFleetClient;
    C* client = m_core->client();

    const auto overview = [this, client]
    {
        const auto going = [desk = m_core->resultsDesk()](const QJsonValue& c)
        {
            return !c[u"expired"].toBool() && !ResultsDesk::looksComplete(c.toObject(), desk->targeted(c.toObject()));
        };

        const QJsonArray commands = client->commands();

        m_desk.overview()->put(client->machines(), client->fleet(), int(std::ranges::count_if(commands, going)));
        emit m_desk.changed();
    };

    for (const auto signal : { &C::machinesChanged, &C::fleetChanged, &C::commandsChanged })
    {
        QObject::connect(client, signal, &m_desk, overview);
    }

    const auto onComplianceChanged = [this]
    {
        auto done = [this, self = QPointer(&m_desk)](const QJsonArray& days)
        {
            if (self)
            {
                m_desk.overview()->putDays(days);
            }
        };

        m_core->calls()->loadComplianceHistory({}, std::move(done));
    };

    QObject::connect(client, &C::complianceChanged, &m_desk, onComplianceChanged);
    QObject::connect(client, &C::liveChanged, &m_desk, &ConsoleDesk::changed);
    QObject::connect(m_core, &ConsoleCore::connecting, &m_desk, &ConsoleDesk::changed);
}

void PageLinks::linkOutput()
{
    for (OutputFeed* feed :
    {
        m_desk.scripts()->feed(), m_desk.rollouts()->commands()->output()->feed(),
        m_desk.rollouts()->schedules()->feed()
    })
    {
        auto onFilesWanted = [this, feed]
        {
            m_desk.files()->askFor(*feed);
        };

        QObject::connect(feed, &OutputFeed::filesWanted, &m_desk, std::move(onFilesWanted));
    }

    auto onSaved = [this](const QString& path)
    {
        m_core->showNotice(ConsoleDesk::tr("Saved to %1, readable only by you.").arg(path), Tone::Success);
    };

    QObject::connect(m_desk.files(), &FilesDesk::saved, m_core, std::move(onSaved));
}

} // namespace updraft::fleet_ui
