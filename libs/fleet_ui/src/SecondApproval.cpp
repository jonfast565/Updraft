#include "updraft/fleet_ui/SecondApproval.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/results/RefusalWords.h"
#include "updraft/sealed_script/ScriptSealer.h"
#include "updraft/fleet_ui/SentCommand.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/qt_convert/QtJson.h"

#include <algorithm>

namespace updraft::fleet_ui
{

using fleet::CommandAction;
using fleet::CommandReview;
using ui_style::Tone;

// ---- words ----------------------------------------------------------------------------------------------------------

QString ApproverText::of(const QJsonObject& result, const Trust& trust)
{
    fleet::ApprovedBy by;

    for (const QJsonValue& v : result.value(u"signers").toArray())
    {
        const std::string fp = v.toString().toStdString();
        if (fleet::KeyFingerprint::valid(fp))
        {
            by.approvers.push_back(fleet::Approver::of(trust, fp));
        }
    }

    return by.approvers.empty() ? QString() : QString::fromStdString(by.describe());
}

QString ApproverText::refusal(const QString& code)
{
    return QString::fromStdString(results::RefusalWords::of(code.toStdString()));
}

QString ApproverText::describe(const fleet::Command& c)
{
    QStringList names;

    if (c.action == CommandAction::Packages)
    {
        names << QString::fromStdString(fleet::Packages::describe(c.packages));
    }

    if (c.action == CommandAction::Vm)
    {
        for (const auto& v : c.vms.vms)
        {
            names << QString::fromStdString(fleet::Vms::opName(v.op) + " " + v.name);
        }
    }

    if (c.action == CommandAction::Collect)
    {
        names << QString::fromStdString(c.collect.describe());
    }

    if (c.action == CommandAction::Wake)
    {
        for (const auto& mac : c.wake.macs)
        {
            names << QString::fromStdString(mac);
        }
    }

    if (c.action == CommandAction::Macro)
    {
        names << QString::fromStdString(c.macro.name);
    }

    if (c.action == CommandAction::Message)
    {
        names << QString::fromStdString(c.message.title);
    }

    if (c.action == CommandAction::LocalAccount)
    {
        names << QString::fromStdString(c.localAccount.describe());
    }

    if (c.schedule)
    {
        names << QString::fromStdString(c.schedule->name + ", " + c.schedule->describe());
    }

    if (c.action == CommandAction::Job)
    {
        names << QString::fromStdString(fleet::JobControl::opName(c.job.op) + " " + c.job.command);
    }

    QStringList hosts;

    for (const auto& p : c.netboot.profiles)
    {
        hosts << QString::fromStdString(p.hostname);
    }

    return SentCommand::describe(
    {
        { "action", QString::fromStdString(fleet::CommandCodec::actionName(c.action)) },
        { "product", QString::fromStdString(c.product) },
        { "version", QString::fromStdString(c.version) },
        { "file", QString::fromStdString(c.fetch.name) },
        { "hosts", hosts.join(QStringLiteral(", ")) },
        { "subject", names.join(QStringLiteral(", ")) }
    });
}

// Keys from before a renewal open it too.
QString ReviewKey::read(CommandReview* review, const keys::KeyRef& key)
{
    if (!review->scriptUnread())
    {
        return {};
    }

    if (key.none())
    {
        return QStringLiteral("Choose your key to read the script.");
    }

    std::string why;
    std::vector<std::string> mine;

    if (key.isSaved())
    {
        mine = keys::KeyRing::shared().openingKeys(&why);
    }
    else if (const auto one = keys::ApprovalKey::load(key); one.ok())
    {
        mine = { one.key };
    }
    else
    {
        why = one.error;
    }

    if (mine.empty())
    {
        return QString::fromStdString(why);
    }

    for (const std::string& secret : mine)
    {
        const auto script = sealed_script::ScriptSealer::open(review->command(), secret, &why);

        if (!script)
        {
            continue;
        }

        review->setScript(*script);
        return {};
    }

    return QStringLiteral("Your key can't open the script: %1.").arg(QString::fromStdString(why));
}

// ---- the server -----------------------------------------------------------------------------------------------------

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
    m_client->poll(QStringLiteral("/admin/pending"),
                   [this](int status, const QJsonObject& body)
                   {
                       if (status != 200)
                       {
                           return;
                       }

                       m_answer = QtJson::fromQt(body);
                       open();
                   });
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
    const auto it = std::find_if(m_waiting.begin(), m_waiting.end(),
                                 [&](const CommandReview& r)
                                 {
                                     return r.command().id == id.toStdString();
                                 });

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
    m_client->request("POST", path, body,
                      [this, done](int status, const QJsonObject& answer)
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
                      });
}

} // namespace updraft::fleet_ui
