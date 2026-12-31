#include "updraft/console_core/ServerCalls.h"

#include "updraft/console_core/MachineMetrics.h"
#include "updraft/fleet_forms/MachinesModel.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/ServerReason.h"
#include "updraft/fleet_forms/SessionController.h"

#include <QJsonDocument>
#include <QUrl>

#include <memory>

namespace updraft::fleet_ui
{

using ui_style::Tone;

ServerCalls::ServerCalls(QtFleetClient* client, SessionController* session, QObject* parent)
    : QObject(parent),
      m_client(client),
      m_session(session)
{}

// An answer that does not repeat the condition may be about every machine: it is not used.
void ServerCalls::findMachines(const QString& where, Found done)
{
    auto onAnswer = [where, done = std::move(done)](int status, const QJsonObject& body)
    {
        const QString said =
            body.value(u"message").toString(); // a proxy in between says nothing: that is still no answer
        if (status != 200)
        {
            return done(status == 0      ? QStringLiteral("Can't reach the fleet server.")
                        : said.isEmpty() ? QStringLiteral("The server answered %1.").arg(status)
                                         : said,
                        {}, 0);
        }

        if (body.value(u"where").toString() != where)
        {
            return done(QStringLiteral("The server's answer is for another condition."), {}, 0);
        }

        QStringList ids;

        for (const QJsonValue& m : body.value(u"machines").toArray())
        {
            ids << m.toObject().value(u"id").toString();
        }

        done({}, ids, body.value(u"undetermined").toInt());
    };

    m_client->poll(QStringLiteral("/admin/machines?where=") + QString::fromLatin1(QUrl::toPercentEncoding(where)),
                   std::move(onAnswer));
}

void ServerCalls::loadMachine(const QString& id, std::function<void(const QJsonObject&)> detail,
                              std::function<void(const QString&, const QJsonArray&)> history,
                              std::function<void()> failed)
{
    auto done = [detail = std::move(detail), failed = std::move(failed)](int status, const QJsonObject& body)
    {
        status == 200 ? detail(body) : failed();
    };

    m_client->poll(QStringLiteral("/admin/machines/%1").arg(id), std::move(done));

    for (const QString& metric : MachineMetrics::all())
    {
        auto onHistory = [history, metric](int status, const QJsonObject& body)
        {
            if (status == 200)
            {
                history(metric, body.value(u"points").toArray());
            }
        };

        m_client->poll(QStringLiteral("/admin/machines/%1?history=%2").arg(id, metric), std::move(onHistory));
    }
}

void ServerCalls::loadFacts(std::function<void(const QJsonArray&)> done)
{
    auto onMachines = [done = std::move(done)](int status, const QJsonObject& body)
    {
        if (status == 200)
        {
            done(body.value(u"machines").toArray());
        }
    };

    m_client->poll(QStringLiteral("/admin/machines?facts=1"), std::move(onMachines));
}

// Without an answer there is no line, and nothing to say about it.
void ServerCalls::loadComplianceHistory(const QString& rule, std::function<void(const QJsonArray&)> done)
{
    auto giveDays = [done = std::move(done)](int status, const QJsonObject& body)
    {
        if (status == 200)
        {
            done(body.value(u"days").toArray());
        }
    };

    m_client->poll(QStringLiteral("/admin/compliance/history") +
                       (rule.isEmpty() ? QString() : QStringLiteral("?rule=") + rule),
                   std::move(giveDays));
}

// Like accounts, for an admin.
QString ServerCalls::whyNotForget() const
{
    const auto& who = m_session->session();

    return !who || !who->may("admin") ? QStringLiteral("Sign in as an admin for that.") : QString();
}

QString ServerCalls::forgetQuestion(const QStringList& names)
{
    return QStringLiteral(
               "Forget %1? What it reported about itself, its tags, note and exceptions are deleted for good. Results, script output and install logs stay.\n\nTo come back it has to join the fleet again.")
        .arg(names.size() == 1 ? names.first() : QStringLiteral("%1 machines").arg(names.size()));
}

void ServerCalls::forget(const QStringList& machines)
{
    if (const QString why = whyNotForget(); !why.isEmpty())
    {
        return notice(why, Tone::Neutral);
    }

    sendEach("DELETE", QStringLiteral("/admin/machines/"), machines, {}, QStringLiteral("Forgot"));
}

void ServerCalls::send(const QByteArray& method, const QString& path, const QJsonObject& body, const QString& done)
{
    auto onAnswerNow = [this, done](int status, const QJsonObject& answer)
    {
        if (status != 200)
        {
            return notice(refusal(status, answer), Tone::Danger);
        }

        emit notice(done, Tone::Success);
        m_client->refresh();
        emit touched();
    };

    m_client->request(method, path, body.isEmpty() ? QByteArray() : QJsonDocument(body).toJson(QJsonDocument::Compact),
                      std::move(onAnswerNow));
}

void ServerCalls::sendEach(const QByteArray& method, const QString& path, const QStringList& machines,
                           const QJsonObject& body, const QString& verb, const QString& after)
{
    struct Tally
    {
        qsizetype waiting;
        QStringList done;
        QStringList refused;
    };

    const auto tally = std::make_shared<Tally>(Tally
    {
        machines.size(),
        {},
        {}
    });

    const auto finish = [this, tally, all = machines.size(), verb, after]
    {
        const qsizetype n = tally->done.size();
        const QString what = all == 1   ? tally->done.value(0)
                             : n == all ? QStringLiteral("%1 machines").arg(n)
                                        : QStringLiteral("%1 of %2").arg(n).arg(all);
        QStringList text = n > 0 ? QStringList{ verb + u' ' + what + after + u'.' } : QStringList();
        text += tally->refused.mid(0, 3);

        if (tally->refused.size() > 3)
        {
            text << QStringLiteral("And %1 more.").arg(tally->refused.size() - 3);
        }

        emit notice(text.join(u' '), tally->refused.isEmpty() ? Tone::Success : Tone::Danger);
        m_client->refresh();
        emit touched();
    };

    for (const QString& id : machines)
    {
        const auto countAnswer =
            [tally, finish, name = MachinesModel::displayName(machineById(id))](int status, const QJsonObject& answer)
        {
            if (status == 200)
            {
                tally->done << name;
            }
            else
            {
                tally->refused << name + QStringLiteral(": ") + refusal(status, answer);
            }

            if (--tally->waiting == 0)
            {
                finish();
            }
        };

        m_client->request(method, path + id,
                          body.isEmpty() ? QByteArray() : QJsonDocument(body).toJson(QJsonDocument::Compact),
                          countAnswer);
    }
}

QString ServerCalls::refusal(int status, const QJsonObject& answer)
{
    return ServerReason::text(status, answer.value(u"message").toString());
}

QJsonObject ServerCalls::machineById(const QString& id) const
{
    const QJsonObject machine = m_client->machine(id);

    return machine.isEmpty() ? QJsonObject{ { "id", id } } : machine;
}

} // namespace updraft::fleet_ui
