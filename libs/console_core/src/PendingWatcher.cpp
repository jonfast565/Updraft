#include "updraft/console_core/PendingWatcher.h"

#include "updraft/qt_convert/QtJson.h"

#include <algorithm>

namespace updraft::fleet_ui
{

using fleet::CommandReview;
using ui_style::Tone;

PendingWatcher::PendingWatcher(QtFleetClient* client, QObject* parent)
    : QObject(parent),
      m_client(client)
{
    connect(client, &QtFleetClient::commandsChanged, this, &PendingWatcher::refresh);
}

void PendingWatcher::setTrust(const Trust& trust)
{
    m_trust = trust;
    open();
}

void PendingWatcher::refresh()
{
    const auto done = [this](int status, const QJsonObject& body)
    {
        if (status != 200)
        {
            return;
        }

        m_answer = QtJson::fromQt(body);
        open();
    };

    m_client->poll(QStringLiteral("/admin/pending"), done);
}

void PendingWatcher::open()
{
    m_unreadable = 0;
    m_waiting = CommandReview::openAll(m_answer, m_trust, base::Time::now(), &m_unreadable);
    emit changed();
}

qint64 PendingWatcher::highestSerial(const std::string& account) const
{
    qint64 best = 0;

    for (const CommandReview& r : m_waiting)
    {
        if (r.command().account == account)
        {
            best = std::max<qint64>(best, r.command().serial);
        }
    }

    return best;
}

void PendingWatcher::review(const QString& id)
{
    const auto matches = [&](const CommandReview& r)
    {
        return r.command().id == id.toStdString();
    };

    const auto it = std::ranges::find_if(m_waiting, matches);

    if (it == m_waiting.end())
    {
        return;
    }

    const CommandReview chosen = *it; // a poll while it is read replaces the list, not what is being approved
    if (m_ask)
    {
        m_ask(chosen, chosen.overtakes(m_waiting));
    }
}

void PendingWatcher::decide(const QString& id, const Outcome& o)
{
    if (o.decision == Decision::None)
    {
        return;
    }

    const bool approve = o.decision == Decision::Approve;

    post(QStringLiteral("/admin/pending/%1/%2").arg(id, approve ? QStringLiteral("cosign") : QStringLiteral("decline")),
         approve ? o.approval : QByteArray("{}"),
         approve ? QStringLiteral("Approved by two people. Machines pick it up at their next report.")
                 : QStringLiteral("Denied. No machine will run it."));
}

void PendingWatcher::post(const QString& path, const QByteArray& body, const QString& done)
{
    auto onAnswer = [this, done](int status, const QJsonObject& answer)
    {
        m_client->refresh();

        if (status == 200)
        {
            emit notice(done, Tone::Success);
            return;
        }

        const QString why = answer.value(u"message").toString();

        emit notice(status == 0 ? QStringLiteral("Can't reach the fleet server.")
                                : QStringLiteral("The server refused it: %1").arg(why),
                    Tone::Danger);
    };

    m_client->request("POST", path, body, std::move(onAnswer));
}

} // namespace updraft::fleet_ui
