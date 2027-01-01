#include "updraft/fleet_ui/ServersDesk.h"

#include "updraft/fleet_client/ApiCalls.h"
#include "updraft/fleet_client/ServerText.h"
#include "updraft/fleet_ui/SignInModel.h"
#include "updraft/ui_style/Theme.h"

#include <algorithm>

namespace updraft::fleet_ui
{

using fleet_client::ServerText;
using fleet_client::SignIn;
using ui_style::Tone;

ServersDesk::ServersDesk(QtFleetClient* client, QObject* parent)
    : QObject(parent),
      m_client(client),
      m_nearby(client),
      m_rows({ "name", "line", "reach", "tone" })
{
    constexpr int kAgainMs = 15000;

    m_again.setInterval(kAgainMs);
    connect(&m_again, &QTimer::timeout, this, &ServersDesk::askAll);
    connect(&m_nearby, &FoundServers::changed, this, &ServersDesk::askAll);
}

ServersDesk::~ServersDesk() = default;

ServersDesk::Said ServersDesk::words(Reach reach)
{
    switch (reach)
    {
    case Reach::Checking:
        return { tr("Checking"), int(Tone::Neutral) };
    case Reach::Reached:
        return { tr("Reachable"), int(Tone::Success) };
    case Reach::NoFleet:
        return { tr("Not a fleet server"), int(Tone::Warning) };
    case Reach::Silent:
        break;
    }

    return { tr("Not reachable"), int(Tone::Danger) };
}

QList<KnownServers::Server> ServersDesk::all() const
{
    QList<KnownServers::Server> servers = KnownServers::all();

    for (const QString& here : m_here)
    {
        const QUrl url(here);

        const auto isIt = [&url](const KnownServers::Server& s)
        {
            return KnownServers::same(s.url, url);
        };

        if (std::ranges::none_of(servers, isIt))
        {
            servers.prepend({ url, tr("This computer") });
        }
    }

    const auto& found = m_nearby.all();
    for (const FoundServers::Found& one : found)
    {
        const QUrl url(QString::fromStdString(one.url));

        const auto isIt = [&url](const KnownServers::Server& s)
        {
            return KnownServers::same(s.url, url);
        };

        if (std::ranges::none_of(servers, isIt))
        {
            servers << KnownServers::Server
            {
                url,
                QString::fromStdString(ServerText::line(one.name))
            };
        }
    }

    return servers;
}

const FoundServers::Found* ServersDesk::foundAt(const QUrl& url) const
{
    const auto isIt = [&url](const KnownServers::Server& s)
    {
        return KnownServers::same(s.url, url);
    };

    if (std::ranges::any_of(KnownServers::all(), isIt))
    {
        return nullptr;
    }

    const auto isThat = [&url](const FoundServers::Found& one)
    {
        return KnownServers::same(QUrl(QString::fromStdString(one.url)), url);
    };

    const auto it = std::ranges::find_if(m_nearby.all(), isThat);

    return it == m_nearby.all().end() ? nullptr : &*it;
}

bool ServersDesk::isCurrent(const QUrl& url) const
{
    return m_client->configured() && KnownServers::same(m_client->server(), url);
}

void ServersDesk::begin()
{
    m_here = SignInModel::found();
    m_probes.clear();
    form(false, {});
    m_chosen.clear();

    for (const KnownServers::Server& s : all())
    {
        if (m_chosen.isEmpty() || isCurrent(s.url))
        {
            m_chosen = s.url.toString();
        }
    }

    askAll();
    m_again.start();
    m_nearby.look();
    emit wanted();
}

void ServersDesk::close()
{
    m_again.stop();
    m_nearby.stop();
    m_probes.clear(); // a late answer is nobody's
}

void ServersDesk::askAll()
{
    for (const KnownServers::Server& s : all())
    {
        ask(s.url);
    }

    fill();
}

void ServersDesk::ask(const QUrl& url)
{
    const QString key = url.toString();
    Probe& probe = m_probes[key];

    if (probe.asked)
    {
        return;
    }

    if (!probe.line)
    {
        probe.line = m_client->newSignIn();
    }

    if (!probe.line->setServer(url.toEncoded().toStdString()).empty())
    {
        probe.reach = Reach::Silent;
        return;
    }

    const auto onOptions = [this, key, line = probe.line.get()](const SignIn::Options& o)
    {
        const auto it = m_probes.find(key);

        if (it == m_probes.end() || it->second.line.get() != line)
        {
            return;
        }

        it->second.asked = false;
        it->second.reach = !o.reached ? Reach::Silent : o.fleetServer ? Reach::Reached : Reach::NoFleet;
        fill();
    };

    probe.asked = true;
    probe.line->options(onOptions);
}

void ServersDesk::fill()
{
    QList<QVariantMap> rows;

    for (const KnownServers::Server& s : all())
    {
        const auto it = m_probes.find(s.url.toString());
        const Said said = words(it == m_probes.end() ? Reach::Checking : it->second.reach);
        const QString at = s.url.authority();
        const FoundServers::Found* found = foundAt(s.url);
        rows << QVariantMap
        {
            {
                "key",
                s.url.toString()
            },
            {
                "name",
                s.name.isEmpty() ? s.url.host() : s.name
            },
            {
                "line",
                isCurrent(s.url) ? tr("%1, in use").arg(at)
                : !found         ? at
                : found->proven  ? tr("Your fleet, nearby: %1").arg(at)
                                 : tr("Not proven, nearby: %1").arg(at)
            },
            {
                "reach",
                said.text
            },
            {
                "tone",
                said.tone
            }
        };
    }

    m_rows.put(rows);
    emit changed();
}

void ServersDesk::choose(const QString& key)
{
    if (key != m_chosen)
    {
        m_chosen = key;
        emit changed();
    }
}

QString ServersDesk::whyNotSignIn() const
{
    return m_rows.rowOf(m_chosen) < 0 ? tr("Choose a server.") : QString();
}

QString ServersDesk::whyNotRemove() const
{
    if (m_rows.rowOf(m_chosen) < 0)
    {
        return tr("Choose a server.");
    }

    const QUrl url(m_chosen);

    const auto isIt = [&url](const KnownServers::Server& s)
    {
        return KnownServers::same(s.url, url);
    };

    return isCurrent(url)                                    ? tr("It is in use.")
           : foundAt(url)                                    ? tr("It was found on this network.")
           : std::ranges::none_of(KnownServers::all(), isIt) ? tr("It runs on this computer.")
                                                             : QString();
}

void ServersDesk::signIn()
{
    if (!whyNotSignIn().isEmpty())
    {
        return;
    }

    const QUrl server(m_chosen);

    close();
    emit finished();
    emit picked(server);
}

void ServersDesk::form(bool on, const QUrl& was)
{
    m_editing = on;
    m_was = was;
    m_name.clear();
    m_address = was.toString();

    for (const KnownServers::Server& s : all())
    {
        if (!was.isEmpty() && KnownServers::same(s.url, was))
        {
            m_name = s.name;
        }
    }

    emit changed();
    emit editingChanged();
}

void ServersDesk::add()
{
    form(true, {});
}

void ServersDesk::edit()
{
    if (whyNotSignIn().isEmpty())
    {
        form(true, QUrl(m_chosen));
    }
}

void ServersDesk::back()
{
    form(false, {});
}

void ServersDesk::setName(const QString& name)
{
    m_name = name;
    emit changed();
}

void ServersDesk::setAddress(const QString& address)
{
    m_address = address;
    emit changed();
}

QString ServersDesk::nameProblem() const
{
    const QString name = m_name.trimmed();

    if (name.size() > KnownServers::kLongestName)
    {
        return tr("At most %1 characters.").arg(KnownServers::kLongestName);
    }

    const auto isTaken = [this, &name](const KnownServers::Server& s)
    {
        return !name.isEmpty() && !KnownServers::same(s.url, m_was) && s.name.compare(name, Qt::CaseInsensitive) == 0;
    };

    return std::ranges::any_of(all(), isTaken) ? tr("Another server has this name.") : QString();
}

QString ServersDesk::addressProblem() const
{
    if (m_address.trimmed().isEmpty())
    {
        return {};
    }

    const QUrl url = SignInModel::address(m_address);

    if (const std::string why = fleet_client::ApiCalls::checkServer(url.toEncoded().toStdString()); !why.empty())
    {
        return QString::fromStdString(why);
    }

    const auto isTaken = [this, &url](const KnownServers::Server& s)
    {
        return KnownServers::same(s.url, url) && !KnownServers::same(s.url, m_was);
    };

    return std::ranges::any_of(KnownServers::all(), isTaken) ? tr("It is on the list already.") : QString();
}

bool ServersDesk::canSave() const
{
    return !m_address.trimmed().isEmpty() && addressProblem().isEmpty() && nameProblem().isEmpty();
}

void ServersDesk::save()
{
    if (!m_editing || !canSave())
    {
        return;
    }

    const QUrl url = SignInModel::address(m_address);
    const QUrl was = m_was;

    KnownServers::put({ url, m_name.trimmed() }, was);

    if (!was.isEmpty() && !KnownServers::same(was, url) && !isCurrent(was))
    {
        emit removed(was);
    }

    m_chosen = url.toString();
    form(false, {});
    ask(url);
    fill();
}

void ServersDesk::remove()
{
    if (!whyNotRemove().isEmpty())
    {
        return;
    }

    const QUrl url(m_chosen);
    const int at = m_rows.rowOf(m_chosen);

    KnownServers::remove(url);
    m_probes.erase(m_chosen);
    emit removed(url);
    fill();

    const int next = std::min(at, m_rows.count() - 1);

    choose(next < 0 ? QString() : m_rows.rows()[next].value("key").toString());
}

} // namespace updraft::fleet_ui
