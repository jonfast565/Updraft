#include "PlaceNames.h"

#include "updraft/fleet_ui/ConsoleDesk.h"

#include <QHash>

namespace updraft::fleet_ui
{

// The page, or the view of it that is open. Nobody signed in: how to begin, wherever that is.
QString PlaceNames::helpPage(ConsoleDesk& desk)
{
    static const char* const places[ConsoleDesk::PlaceCount] =
    {
        "overview", "machines", "software", "rollouts", "scripts", "compliance", "activity", "settings", "accounts",
        "keys", "transfers"
    };

    static const char* const machines[] = { "machines", "joining", "machine-settings" };
    static const char* const software[] = { "software", "categories", "installed", "assigned" };
    static const char* const rollouts[] = { "rollouts", "commands", "schedules", "waiting" };
    QString page = QLatin1String(places[desk.place()]);

    if (desk.place() == ConsoleDesk::Settings)
    {
        page += u'.' + desk.settings()->chosen();
    }
    else if (desk.place() == ConsoleDesk::Keys)
    {
        static const char* const panes[] = { "main", "mine", "approving", "programs", "github", "machines", "lost" };

        page += u'.' + QLatin1String(panes[desk.keys()->pane()]);
    }
    else if (desk.adding())
    {
        page = QStringLiteral("package");
    }
    else if (!desk.configured())
    {
        page = QStringLiteral("begin");
    }
    else if (desk.place() == ConsoleDesk::Machines)
    {
        page = QLatin1String(machines[desk.machinesView()]);
    }
    else if (desk.place() == ConsoleDesk::Software)
    {
        page = QLatin1String(software[desk.software()->view()]);
    }
    else if (desk.place() == ConsoleDesk::Rollouts)
    {
        page = QLatin1String(rollouts[desk.rollouts()->view()]);
    }

    return QStringLiteral("console.") + page;
}

QString PlaceNames::signInWords(int place)
{
    switch (place)
    {
    case ConsoleDesk::Software:
        return ConsoleDesk::tr("Sign in to see your software.");
    case ConsoleDesk::Rollouts:
        return ConsoleDesk::tr("Sign in to see your rollouts.");
    case ConsoleDesk::Transfers:
        return ConsoleDesk::tr("Sign in to see your transfers.");
    case ConsoleDesk::Scripts:
        return ConsoleDesk::tr("Sign in to see your scripts.");
    case ConsoleDesk::Compliance:
        return ConsoleDesk::tr("Sign in to see your rules.");
    case ConsoleDesk::Machines:
        return ConsoleDesk::tr("Sign in to see your machines.");
    default:
        return ConsoleDesk::tr("Sign in to see your fleet.");
    }
}

int PlaceNames::ofAction(const QString& action)
{
    static const QHash<QString, int> places
    {
        {
            "page:overview",
            ConsoleDesk::Overview
        },
        {
            "page:machines",
            ConsoleDesk::Machines
        },
        {
            "page:software",
            ConsoleDesk::Software
        },
        {
            "page:rollouts",
            ConsoleDesk::Rollouts
        },
        {
            "page:scripts",
            ConsoleDesk::Scripts
        },
        {
            "page:compliance",
            ConsoleDesk::Compliance
        },
        {
            "page:activity",
            ConsoleDesk::Activity
        },
        {
            "page:settings",
            ConsoleDesk::Settings
        },
        {
            "page:accounts",
            ConsoleDesk::Accounts
        },
        {
            "page:keys",
            ConsoleDesk::Keys
        },
        {
            "page:transfers",
            ConsoleDesk::Transfers
        }
    };

    return places.value(action, -1);
}

} // namespace updraft::fleet_ui
