#include "updraft/fleet_ui/DraftWatcher.h"

#include "updraft/fleet/CommandDraft.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet_ui/ServerReason.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QUrl>

namespace updraft::fleet_ui
{

using ui_style::Tone;

DraftWatcher::DraftWatcher(QtFleetClient* client, QObject* parent)
    : QObject(parent),
      m_client(client)
{
    connect(client, &QtFleetClient::commandsChanged, this, &DraftWatcher::refresh);
    m_watch = client->watch({ QStringLiteral("drafts") },
                            [this]
                            {
                                refresh();
                            });
}

DraftWatcher::~DraftWatcher()
{
    m_client->unwatch(m_watch);
}

DraftWatcher::Draft DraftWatcher::read(const QJsonObject& o)
{
    const auto shown = [&o](const char* name)
    {
        return QString::fromStdString(
            fleet::ApproverLabel::revealed(o.value(QLatin1String(name)).toString().toStdString()));
    };

    Draft d
    {
        o.value(u"id").toString(),
        shown("by"),
        shown("reason"),
        {},
        {}
    };

    std::string why;
    d.command = fleet::CommandDraft::open(o.value(u"payload").toString().toStdString(), &why);

    if (d.command)
    {
        return d;
    }

    d.problem = tr("It can't be approved: %1.").arg(QString::fromStdString(why));
    return d;
}

void DraftWatcher::refresh()
{
    m_client->poll(QStringLiteral("/admin/drafts"),
                   [this](int status, const QJsonObject& body)
                   {
                       if (status != 200)
                       {
                           return; // the role may not see them
                       }

                       m_waiting = taken(body.value(u"drafts").toArray());
                       emit changed();
                   });
}

// Nobody can change a draft on a server that does as it should: one that says something else now would be approved for what it said
// when somebody read it.
std::vector<DraftWatcher::Draft> DraftWatcher::taken(const QJsonArray& drafts)
{
    std::vector<Draft> out;

    for (const QJsonValue& v : drafts)
    {
        const QJsonObject o = v.toObject();
        Draft d = read(o);

        const QByteArray says =
            QCryptographicHash::hash(o.value(u"payload").toString().toUtf8(), QCryptographicHash::Sha256);
        if (m_first.try_emplace(d.id, says).first->second != says)
        {
            d.command.reset();
            d.problem = tr("It can't be approved: the server changed what it says since it was first shown here.");
        }

        out.push_back(std::move(d));
    }

    return out;
}

const DraftWatcher::Draft* DraftWatcher::find(const QString& id) const
{
    for (const Draft& d : m_waiting)
    {
        if (d.id == id)
        {
            return &d;
        }
    }

    return nullptr;
}

std::string DraftWatcher::asks(fleet::Command c)
{
    c.needsTwo = c.allMachines = false;
    c.id = c.account = {};
    c.serial = 0;
    c.issued = c.expires = {};
    c.machines.clear();
    c.hostGroups.clear();
    c.sealedScript.clear();
    c.schedule.reset(); // may be chosen anew when it is approved
    return fleet::CommandCodec::encode(c);
}

void DraftWatcher::approving(const QString& id)
{
    const Draft* d = find(id);
    m_approving = d && d->command ? id : QString();
    m_asks = m_approving.isEmpty() ? std::string() : asks(*d->command);
}

void DraftWatcher::sent(const fleet::Command& c)
{
    if (m_approving.isEmpty() || asks(c) != m_asks)
    {
        return;
    }

    settle(std::exchange(m_approving, {}), QStringLiteral("sent"), { { "command", QString::fromStdString(c.id) } }, {});
}

void DraftWatcher::deny(const QString& id)
{
    settle(id, QStringLiteral("decline"), {}, tr("Denied. No machine runs it."));
}

void DraftWatcher::settle(const QString& id, const QString& verb, const QJsonObject& body, const QString& done)
{
    const QString path =
        QStringLiteral("/admin/drafts/%1/%2").arg(QString::fromLatin1(QUrl::toPercentEncoding(id)), verb);
    m_client->request("POST", path, QJsonDocument(body).toJson(QJsonDocument::Compact),
                      [this, done](int status, const QJsonObject& answer)
                      {
                          refresh();

                          if (status == 200 && !done.isEmpty())
                          {
                              emit notice(done, Tone::Success);
                          }

                          if (status != 200)
                          {
                              emit notice(tr("The draft still waits. %1")
                                              .arg(ServerReason::text(status, answer.value(u"message").toString())),
                                          Tone::Danger);
                          }
                      });
}

} // namespace updraft::fleet_ui
