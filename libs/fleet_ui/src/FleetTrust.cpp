#include "updraft/fleet_ui/FleetTrust.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/Approvers.h"
#include "updraft/keys/KeyRing.h"

#include <algorithm>

namespace updraft::fleet_ui
{

using keys::KeyRing;
using keys::KnownFleet;

FleetTrust::FleetTrust(QtFleetClient* client, QObject* parent)
    : QObject(parent),
      m_client(client),
      m_trust(KnownFleet::shared().trust()),
      m_problem(QString::fromStdString(KnownFleet::shared().problem()))
{
    connect(client, &QtFleetClient::commandsChanged, this, &FleetTrust::ask);
}

void FleetTrust::say(const QString& problem)
{
    m_problem = problem;
    emit problemChanged();
}

void FleetTrust::refresh()
{
    const Trust now = KnownFleet::shared().trust();
    const bool same = now.root() == m_trust.root() && now.json() == m_trust.json();
    m_trust = now;

    if (same)
    {
        return;
    }

    switchToNewKey();
    emit changed();
}

void FleetTrust::ask()
{
    if (!KnownFleet::shared().root())
    {
        return;
    }

    const std::string seen = !m_seen.empty()  ? m_seen
                             : m_trust.file() ? Trust::seenAs(m_trust.json(), m_trust.signature(), {})
                                              : std::string();
    m_client->poll(
        QStringLiteral("/admin/trust?seen=%1").arg(QString::fromStdString(seen)),
        [this](int status, const QJsonObject& body)
        {
            const QJsonObject t = body.value(u"trust").toObject();

            if (status != 200 || t.isEmpty())
            {
                return;
            }

            std::string why;
            const std::string file = t.value(u"file").toString().toStdString(),
                              sig = t.value(u"signature").toString().toStdString(),
                              roots = t.value(u"roots").toString().toStdString();
            const auto taken = KnownFleet::shared().take(file, sig, &why, roots);
            m_seen = Trust::seenAs(file, sig, roots);
            say(taken == Trust::Taken::Refused
                    ? QStringLiteral("The server's trust file is refused: %1.").arg(QString::fromStdString(why))
                    : QString());
            refresh();
        });
}

bool FleetTrust::setRoot(const certs::Certificate& root)
{
    std::string why;
    if (!KnownFleet::shared().setRoot(root, &why))
    {
        return say(QString::fromStdString(why)), false;
    }

    say({});
    m_seen.clear();
    refresh();
    ask();
    return true;
}

void FleetTrust::switchToNewKey()
{
    std::string why;
    if (KnownFleet::shared().switchToNewKey(KeyRing::shared(), &why))
    {
        emit keySwitched();
    }
    else if (!why.empty())
    {
        say(QString::fromStdString(why));
    }
}

QString FleetTrust::mayText(const Account& a)
{
    static const std::string kCommand = "command:";
    const auto& table = fleet::Rights::table();
    const bool every = std::all_of(table.begin(), table.end(),
                                   [&](const fleet::Rights::Entry& e)
                                   {
                                       return !e.person || a.allows(fleet::Rights::of(e.action));
                                   });
    std::vector<std::string> plain, commands;

    for (const std::string& right : a.may)
    {
        right.starts_with(kCommand) ? commands.push_back(right.substr(kCommand.size())) : plain.push_back(right);
    }

    if (every)
    {
        commands = { "every command" };
    }

    plain.insert(plain.end(), commands.begin(), commands.end());
    return QString::fromStdString(base::Text::join(plain, ", "));
}

} // namespace updraft::fleet_ui
