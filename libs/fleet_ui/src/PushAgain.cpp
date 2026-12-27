#include "updraft/fleet_ui/PushAgain.h"
#include "updraft/base/Time.h"
#include "updraft/base/Url.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/fleet_ui/SentCommand.h"
#include "updraft/fleet_ui/ServerReason.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/results/Report.h"

#include <QJsonDocument>

namespace updraft::fleet_ui
{

using fleet::CommandAction;
using fleet::CommandBuilder;
using ui_style::Tone;

PushAgain::PushAgain(QtFleetClient* client, Console console, QObject* parent)
    : QObject(parent),
      m_client(client),
      m_console(std::move(console))
{}

bool PushAgain::repeatable(const QJsonObject& command)
{
    const auto a = fleet::CommandCodec::actionFromName(command.value(u"action").toString().toStdString());
    return a && CommandBuilder::repeatable(*a);
}

void PushAgain::again(const QString& command)
{
    fetch(command,
          [](const fleet::Command& c)
          {
              return PushTarget{ c.allMachines, c.hostGroups, c.machines };
          });
}

void PushAgain::retryFailed(const QString& command)
{
    m_client->request("GET", QStringLiteral("/admin/commands/%1/machines").arg(command), {},
                      [this, command](int status, const QJsonObject& body)
                      {
                          if (status != 200)
                          {
                              return refused(status, body);
                          }

                          results::Sources s;
                          s.commands.push_back({ command.toStdString(), QtJson::fromQt(body) });
                          s.list = QtJson::fromQt(m_client->commands());
                          s.machines = QtJson::fromQt(m_client->machines());
                          PushTarget failed;

                          for (const results::Row& r : results::Report::read(s).rows)
                          {
                              if (r.state == results::Row::State::Failed)
                              {
                                  failed.machines.push_back(r.machine);
                              }
                          }

                          if (failed.isEmpty())
                          {
                              return m_console.notice(QStringLiteral("It failed nowhere."), Tone::Neutral);
                          }

                          fetch(command,
                                [failed](const fleet::Command& sent)
                                {
                                    return among(failed, sent);
                                });
                      });
}

// Where it failed is the server's word. A command that named its machines goes to none but those.
PushTarget PushAgain::among(PushTarget failed, const fleet::Command& sent)
{
    if (!sent.allMachines && sent.hostGroups.empty())
    {
        std::erase_if(failed.machines,
                      [&](const std::string& m)
                      {
                          return std::find(sent.machines.begin(), sent.machines.end(), m) == sent.machines.end();
                      });
    }

    return failed;
}

void PushAgain::fetch(const QString& command, std::function<PushTarget(const fleet::Command&)> target)
{
    m_client->request("GET", QStringLiteral("/admin/commands/%1/envelope").arg(command), {},
                      [this, command, target = std::move(target)](int status, const QJsonObject& body)
                      {
                          if (status != 200)
                          {
                              return refused(status, body);
                          }

                          if (body.value(u"envelope").toObject().isEmpty())
                          {
                              return m_console.notice(QStringLiteral("The server no longer has that command."),
                                                      Tone::Neutral);
                          }

                          std::string why;
                          const QByteArray envelope =
                              QJsonDocument(body.value(u"envelope").toObject()).toJson(QJsonDocument::Compact);
                          const auto sent = fleet::SentCommand::read(envelope.toStdString(), command.toStdString(),
                                                                     m_console.trust(), base::Time::now(), &why);

                          if (!sent)
                          {
                              return m_console.notice(
                                  QStringLiteral("Not sent again. %1").arg(QString::fromStdString(why)), Tone::Danger);
                          }

                          offer(*sent, target(*sent));
                      });
}

void PushAgain::draft(const fleet::Command& wanted, const QString& by)
{
    offer(wanted, { wanted.allMachines, wanted.hostGroups, wanted.machines }, by);
}

void PushAgain::offer(fleet::Command sent, const PushTarget& target, const QString& from)
{
    if (!sent.sealedScript.empty())
    { // it is encrypted anew for the machines it goes to now
        const auto script = m_console.open(sent);

        if (!script)
        {
            return m_console.notice(QStringLiteral("Only whoever approved the script can send it again."),
                                    Tone::Neutral);
        }

        sent.script = *script;
        sent.sealedScript.clear();
    }

    BuiltCommand built = CommandBuilder::again(sent, target, base::Time::now(), m_console.lastSerial());

    if (!built.command)
    {
        return m_console.notice(QString::fromStdString(built.error), Tone::Danger);
    }

    if (sent.action == CommandAction::RunScript)
    { // that confirmation asks for two signatures only when the trust file does
        if (sent.needsTwo && !m_console.needsTwo(sent.action))
        {
            return m_console.notice(
                QStringLiteral("Two people approved it. Choose the root certificate in Settings first."), Tone::Danger);
        }

        const int minutes = int(std::chrono::duration_cast<std::chrono::minutes>(sent.expires - sent.issued).count());
        const QString name = m_console.nameOf ? m_console.nameOf(QString::fromStdString(sent.id)) : QString();
        const QString which =
            !from.isEmpty()
                ? QStringLiteral("drafted by %1").arg(from)
                : QStringLiteral("as sent %1")
                      .arg(QLocale().toString(QtTime::fromStd(sent.issued).toLocalTime(), QLocale::ShortFormat));
        return m_console.script(
            { sent.script, target, minutes, name.isEmpty() ? which : name, !name.isEmpty(), sent.schedule });
    }

    QString summary = QStringLiteral("%1 on %2.").arg(describe(sent), whom(target, m_client->machines()));

    if (sent.overrideWindow)
    {
        summary += QStringLiteral(" Also outside the maintenance window.");
    }

    if (!sent.acceptLicense.empty())
    {
        summary += QStringLiteral(" Accepts the licence %1.").arg(QString::fromStdString(sent.acceptLicense));
    }

    if (!from.isEmpty())
    {
        summary += QStringLiteral(" Drafted by %1.").arg(from);
    }

    m_console.confirm(built, summary);
}

void PushAgain::refused(int status, const QJsonObject& body)
{
    m_console.notice(ServerReason::text(status, body.value(u"message").toString()), Tone::Danger);
}

QString PushAgain::describe(const fleet::Command& c)
{
    QStringList vms;

    for (const auto& e : c.vms.vms)
    {
        vms << QString::fromStdString(fleet::Vms::describe(e));
    }

    const auto url = base::Url::parse(c.fetch.url);
    const QString subject =
        c.action == CommandAction::Packages       ? QString::fromStdString(fleet::Packages::describe(c.packages))
        : c.action == CommandAction::Vm           ? vms.join(QStringLiteral(", "))
        : c.action == CommandAction::Message      ? QString::fromStdString(c.message.title)
        : c.action == CommandAction::LocalAccount ? QString::fromStdString(c.localAccount.describe())
                                                  : QString();
    return SentCommand::describe(
    {
        { "action", QString::fromStdString(fleet::CommandCodec::actionName(c.action)) },
        { "product", QString::fromStdString(c.product) },
        { "version", QString::fromStdString(c.version) },
        { "subject", subject },
        {
            "file", QStringLiteral("%1 from %2")
                        .arg(QString::fromStdString(c.fetch.name),
                             QString::fromStdString(url ? url->host() : std::string()))
        }
    });
}

QString PushAgain::whom(const PushTarget& t, const QJsonArray& machines)
{
    if (t.all)
    {
        return QStringLiteral("every machine");
    }

    QHash<QString, QString> names;

    for (const QJsonValue& v : machines)
    {
        names.insert(v.toObject().value(u"id").toString(), MachinesModel::displayName(v.toObject()));
    }

    QStringList out;

    for (const QString& id : QtText::fromStd(t.machines))
    {
        out << names.value(id, id);
    }

    if (!t.groups.empty())
    {
        out << QStringLiteral("the groups %1").arg(QtText::fromStd(t.groups).join(QStringLiteral(", ")));
    }

    return out.join(QStringLiteral(", "));
}

} // namespace updraft::fleet_ui
