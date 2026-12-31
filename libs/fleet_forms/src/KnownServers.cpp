#include "updraft/fleet_forms/KnownServers.h"

#include "updraft/fleet_client/SavedSession.h"
#include "updraft/fleet_forms/Recent.h"

#include <QSettings>
#include <QVariantMap>

namespace updraft::fleet_ui
{

QList<KnownServers::Server> KnownServers::all()
{
    QList<Server> servers;

    if (!Recent::settings())
    {
        return servers;
    }

    for (const QVariant& one : Recent::settings()->value("servers").toList().mid(0, kMost))
    {
        const QVariantMap map = one.toMap();
        const QUrl url(map.value("url").toString());
        if (url.isValid() && !url.host().isEmpty())
        {
            servers << Server
            {
                url,
                map.value("name").toString().left(kLongestName)
            };
        }
    }

    return servers;
}

void KnownServers::keep(const QList<Server>& servers)
{
    if (!Recent::settings())
    {
        return;
    }

    QVariantList list;

    for (const Server& s : servers.mid(0, kMost))
    {
        list << QVariantMap
        {
            {
                "url",
                s.url.toString()
            },
            {
                "name",
                s.name
            }
        };
    }

    Recent::settings()->setValue("servers", list);
}

bool KnownServers::same(const QUrl& a, const QUrl& b)
{
    const auto origin = [](QUrl url)
    {
        if (url.host() == u"localhost")
        {
            url.setHost(QStringLiteral("127.0.0.1"));
        }

        return fleet_client::SavedSession::origin(url.toEncoded().toStdString());
    };

    const std::string one = origin(a);

    return !one.empty() && one == origin(b);
}

int KnownServers::find(const QList<Server>& servers, const QUrl& url)
{
    for (int i = 0; i < servers.size(); ++i)
    {
        if (same(servers[i].url, url))
        {
            return i;
        }
    }

    return -1;
}

void KnownServers::put(const Server& server, const QUrl& instead)
{
    QList<Server> servers = all();

    const int at = find(servers, instead.isEmpty() ? server.url : instead);
    if (at < 0)
    {
        servers << server;
    }
    else
    {
        servers[at] = server;
    }

    keep(servers);
}

void KnownServers::remove(const QUrl& url)
{
    QList<Server> servers = all();
    const int at = find(servers, url);
    if (at >= 0)
    {
        servers.removeAt(at);
        keep(servers);
    }
}

void KnownServers::used(const QUrl& url)
{
    if (find(all(), url) < 0)
    {
        put({ url, {} });
    }
}

QString KnownServers::nameOf(const QUrl& url)
{
    const QList<Server> servers = all();
    const int at = find(servers, url);

    return at < 0 || servers[at].name.isEmpty() ? url.host() : servers[at].name;
}

} // namespace updraft::fleet_ui
