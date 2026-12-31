#include "updraft/fleet_ui/HelpBoard.h"

#include "updraft/console_core/ConsoleCore.h"

#include "updraft/session_ui/MachineLimits.h"

#include "updraft/console_core/ServerCalls.h"
#include "updraft/fleet/AccountChange.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/ServerReason.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/model/ApproverLabel.h"
#include "updraft/model/HelpRequest.h"
#include "updraft/qt_convert/QtJson.h"

#include <QCoreApplication>
#include <QHash>
#include <QJsonDocument>
#include <QLocale>

namespace updraft::fleet_ui
{

using base::Json;
using ui_style::Tone;

QString HelpBoard::q(const std::string& s)
{
    return QString::fromStdString(s);
}

QString HelpBoard::moment(const Json& iso)
{
    const QDateTime at = QDateTime::fromString(q(iso.asString()), Qt::ISODate);

    return at.isValid() ? QLocale().toString(at.toLocalTime(), QLocale::ShortFormat) : QString();
}

HelpBoard::HelpBoard(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_rows({ "text", "line", "tone", "fresh" }),
      m_settings(core->client()),
      m_timer(core->client())
{
    m_timer.setInterval(15000);
    m_timer.setTopics({ QStringLiteral("help") });
    connect(&m_timer, &LiveTimer::timeout, this, &HelpBoard::fetch);

    const auto onConnectionChanged = [this](bool on)
    {
        if (on)
        {
            fetch();
        }
    };

    connect(core->client(), &QtFleetClient::connectionChanged, this, onConnectionChanged);
    connect(core->session(), &SessionController::changed, this, &HelpBoard::changed);
    connect(&m_settings, &FleetSettings::machineLoaded, this, &HelpBoard::changed);
    m_timer.start();
}

void HelpBoard::empty()
{
    m_problem.clear();
    put({});
}

void HelpBoard::fetch()
{
    if (!m_core->client()->configured() || !m_core->client()->connected())
    {
        return;
    }

    auto done = [this, self = QPointer(this)](int status, const QJsonObject& answer)
    {
        if (!self || !m_core->client()->configured())
        {
            return;
        }

        m_problem = status == 200 ? QString()
                                  : tr("Requests for help can't be read: %1")
                                        .arg(ServerReason::text(status, answer[u"message"].toString()));

        if (status == 200)
        {
            put(QtJson::fromQt(answer));
        }
        else
        {
            emit changed();
        }
    };

    m_core->client()->poll(QStringLiteral("/admin/help"), std::move(done));
}

QString HelpBoard::nameOf(const std::string& machine) const
{
    const QJsonObject object = m_core->calls()->machineById(q(machine));
    const QString label = object[u"label"].toString();
    const QString host = object[u"hostname"].toString();

    return !label.isEmpty() ? label : !host.isEmpty() ? host : q(machine).left(12);
}

QString HelpBoard::subjectOf(const Json& request)
{
    const std::string text = HelpRequest::subjectText(request["subject"].asString());

    const Json& rights = request["rights"];
    if (rights.isObject())
    {
        return tr("%1 wants to be administrator for %2")
            .arg(q(ApproverLabel::revealed(rights["account"].asString())),
                 q(fleet::AccountChange::howLong(int(rights["minutes"].asInt()))));
    }

    return QCoreApplication::translate("HelpBoard", text.c_str());
}

void HelpBoard::put(const Json& answer)
{
    m_all = answer["requests"];

    QList<QVariantMap> rows;

    for (const Json& r : m_all.array())
    {
        const bool fresh = r["state"].asString() == "sent";

        const QString by = q(r["by"].asString());
        const QString note = q(ApproverLabel::revealed(r["request"]["note"].asString())).simplified();
        QStringList line
        {
            fresh ? tr("Since %1").arg(moment(r["received"])) : tr("Taken by %1").arg(by),
            note.size() > 120 ? note.left(119) + QStringLiteral("…") : note
        };

        line.removeAll(QString());

        rows << QVariantMap
        {
            {
                "key",
                QString::number(r["number"].asInt())
            },
            {
                "text",
                tr("%1: %2").arg(nameOf(r["machine"].asString()), subjectOf(r["request"]))
            },
            {
                "line",
                line.join(QStringLiteral(" · "))
            },
            {
                "tone",
                int(fresh ? Tone::Warning : Tone::Neutral)
            },
            {
                "fresh",
                fresh
            }
        };
    }

    m_rows.put(rows);

    if (!m_open.isEmpty() && m_rows.rowOf(m_open) < 0)
    {
        m_open.clear();
        emit gone();
    }

    emit changed();
}

const Json& HelpBoard::one() const
{
    static const Json none;

    for (const Json& r : m_all.array())
    {
        if (QString::number(r["number"].asInt()) == m_open)
        {
            return r;
        }
    }

    return none;
}

QString HelpBoard::whyNot() const
{
    return m_core->session()->gate()->may("operator") ? QString() : m_core->session()->gate()->why("operator");
}

QString HelpBoard::heading() const
{
    return m_open.isEmpty() ? QString()
                            : tr("%1: %2").arg(nameOf(one()["machine"].asString()), subjectOf(one()["request"]));
}

QString HelpBoard::since() const
{
    if (m_open.isEmpty())
    {
        return {};
    }

    const QString asked = tr("Asked %1").arg(moment(one()["request"]["at"]));

    return fresh() ? asked
                   : asked + QStringLiteral(" · ") +
                         tr("Taken by %1, %2").arg(q(one()["by"].asString()), moment(one()["changed"]));
}

QString HelpBoard::words() const
{
    const std::string& note = one()["request"]["note"].asString();
    QStringList lines;

    for (const QString& l : q(note).split(u'\n'))
    {
        lines << q(ApproverLabel::revealed(l.toStdString()));
    }

    return note.empty() ? tr("No note.") : lines.join(u'\n');
}

QStringList HelpBoard::problems() const
{
    QStringList out;

    for (const Json& p : one()["request"]["problems"].array())
    {
        out << moment(p["at"]) + QStringLiteral("  ") + q(ApproverLabel::revealed(p["text"].asString()));
    }

    return out;
}

QString HelpBoard::whyNotAnswer() const
{
    return whyNotThere(fleet::CommandAction::Message, { "report.commands", "messages.enabled" });
}

QString HelpBoard::whyNotAllow() const
{
    return whyNotThere(fleet::CommandAction::LocalAccount, { "report.commands", "accounts.enabled" });
}

QString HelpBoard::whyNotThere(fleet::CommandAction action, std::initializer_list<const char*> settings) const
{
    if (!whyNot().isEmpty())
    {
        return whyNot();
    }

    const QJsonObject machine = m_core->client()->machine(q(one()["machine"].asString()));
    if (const QString why = MachineLimits::why(machine, action); !why.isEmpty())
    {
        return why;
    }

    const Json& all = m_settings.machine();

    if (q(one()["machine"].asString()) != m_settings.machineId() || !all.isObject())
    {
        return {}; // not known: the machine says so itself
    }

    static const QHash<QLatin1StringView, std::pair<QString, QString>> words
    {
        {
            QLatin1StringView("report.commands"),
            { tr("This machine takes no commands."), tr("This machine takes no commands.") }
        },
        {
            QLatin1StringView("messages.enabled"),
            { tr("This machine can't show messages."), tr("Messages are switched off on this machine.") }
        },
        {
            QLatin1StringView("accounts.enabled"),
            { tr("Not possible there."), tr("Changing accounts is switched off on this machine.") }
        }
    };

    for (const char* path : settings)
    {
        const auto& said = words[QLatin1StringView(path)];

        if (FleetSettings::noteFor(all, QString::fromLatin1(path)) == u"Not possible there")
        {
            return said.first;
        }

        if (const Json& value = all["settings"][path]["value"]; value.isBool() && !value.asBool())
        {
            return said.second;
        }
    }

    return {};
}

void HelpBoard::open(const QString& key)
{
    if (m_rows.rowOf(key) < 0)
    {
        return;
    }

    m_open = key;

    if (whyNot().isEmpty())
    {
        m_settings.loadMachine(q(one()["machine"].asString()));
    }

    emit changed();
    emit opened();
}

void HelpBoard::send(const QString& key, const char* state)
{
    if (key.isEmpty() || !m_core->operatorOrSay())
    {
        return;
    }

    auto done = [this, self = QPointer(this)](int status, const QJsonObject& answer)
    {
        if (!self)
        {
            return;
        }

        if (status != 200 && status != 409)
        {
            m_core->showNotice(ServerReason::text(status, answer[u"message"].toString()), Tone::Danger);
        }

        fetch();
    };

    m_core->client()->request(
        "POST", QStringLiteral("/admin/help/") + key,
        QJsonDocument(QJsonObject{ { "state", QLatin1String(state) } }).toJson(QJsonDocument::Compact),
        std::move(done));
}

void HelpBoard::take(const QString& key)
{
    send(key.isEmpty() ? m_open : key, "taken");
}

void HelpBoard::close()
{
    send(m_open, "closed");
}

void HelpBoard::answer()
{
    if (m_open.isEmpty() || !whyNotAnswer().isEmpty())
    {
        return;
    }

    if (fresh())
    {
        take({});
    }

    emit answerWanted(q(one()["machine"].asString()), tr("Your request for help"));
}

void HelpBoard::allow()
{
    if (!forRights() || !whyNotAllow().isEmpty())
    {
        return;
    }

    const Json request = one()["request"];
    const QString machine = q(one()["machine"].asString());

    if (fresh())
    {
        take({});
    }

    emit allowed();
    emit m_core->adminWanted(machine, q(request["rights"]["account"].asString()),
                             int(request["rights"]["minutes"].asInt()));
}

void HelpBoard::showMachine()
{
    if (!m_open.isEmpty())
    {
        emit machineWanted(q(one()["machine"].asString()));
    }
}

} // namespace updraft::fleet_ui
