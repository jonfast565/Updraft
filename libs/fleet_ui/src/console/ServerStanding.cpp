#include "ServerStanding.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_ui/ConsoleDesk.h"

namespace updraft::fleet_ui
{

using ui_style::Tone;

ServerStanding::ServerStanding(const ConsoleDesk& desk)
    : m_desk(desk),
      m_core(desk.core())
{}

std::pair<QString, Tone> ServerStanding::status() const
{
    const QtFleetClient* client = m_core->client();

    if (!m_desk.configured())
    {
        return { ConsoleDesk::tr("Not connected"), Tone::Neutral };
    }

    if (client->connected())
    {
        return { ConsoleDesk::tr("Connected"), Tone::Success };
    }

    return client->problem().isEmpty() ? std::pair(ConsoleDesk::tr("Connecting"), Tone::Neutral)
                                       : std::pair(ConsoleDesk::tr("Offline"), Tone::Danger);
}

QString ServerStanding::line() const
{
    static const QHash<QString, QString> how
    {
        {
            "websocket",
            ConsoleDesk::tr("a WebSocket")
        },
        {
            "sse",
            ConsoleDesk::tr("server-sent events")
        },
        {
            "poll",
            ConsoleDesk::tr("long polling")
        }
    };

    if (!m_core->client()->connected())
    {
        return m_core->client()->problem();
    }

    const QString by = how.value(m_core->client()->transport());

    return by.isEmpty() ? ConsoleDesk::tr("Asks the server for changes every 15 seconds.")
                        : ConsoleDesk::tr("The server says at once what changed, over %1.").arg(by);
}

QString ServerStanding::updated() const
{
    const QDateTime when = m_core->client()->updated();

    return m_desk.configured() && when.isValid()
               ? ConsoleDesk::tr("Updated %1")
                     .arg(MachinesModel::relativeTime(when, QDateTime::currentDateTimeUtc()).toLower())
               : QString();
}

} // namespace updraft::fleet_ui
