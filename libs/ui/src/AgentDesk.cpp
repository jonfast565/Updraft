#include "updraft/ui/AgentDesk.h"

#include "updraft/quick_style/Theme.h"
#include "updraft/ui/Moments.h"
#include "updraft/ui/WorkWords.h"
#include "updraft/ui_style/ComputerWords.h"

#include <QLocale>

#include <map>

namespace updraft::ui
{

using client::TrayState;
using ui_style::Tone;

AgentDesk::AgentDesk(QtAgentClient* agent, notify::Notifier* notifier, QObject* parent)
    : QObject(parent),
      m_agent(agent),
      m_notifier(notifier),
      m_updates(agent),
      m_page(agent, &m_updates),
      m_history(agent),
      m_software(agent->candidates()),
      m_health(&m_software.link()),
      m_programs(&m_software.link()),
      m_files(agent),
      m_help(&m_software.link()),
      m_rights(&m_software.link(), notifier),
      m_scripts(agent),
      m_settings(agent->candidates())
{
    connect(&m_software, &SoftwareDesk::changed, this, &AgentDesk::changed);

    const auto onSaid = [this](const QString& text, bool bad)
    {
        say({ QStringLiteral("software"), text, bad ? Tone::Danger : Tone::Success });
    };

    connect(&m_software, &SoftwareDesk::said, this, onSaid);
    connect(&m_programs, &ProgramsDesk::changed, this, &AgentDesk::changed);
    connect(&m_updates, &UpdatesModel::refreshed, this, &AgentDesk::refresh);
    connect(agent, &QtAgentClient::computerChanged, this, &AgentDesk::changed);
    connect(agent, &QtAgentClient::workAnswered, this, &AgentDesk::answered);

    const auto onRequestFailed = [this](const QString& method, const QString& error)
    {
        say({ QStringLiteral("request"), failureText(method, error), Tone::Danger });
    };

    connect(agent, &QtAgentClient::requestFailed, this, onRequestFailed);

    const auto onSetupFailed = [this](const QString& product)
    {
        say({ QStringLiteral("request"), tr("The setup of %1 did not open.").arg(product), Tone::Danger });
    };

    connect(&m_page, &ProductPage::setupFailed, this, onSetupFailed);
    connect(notifier, &notify::Notifier::changed, this, &AgentDesk::notificationsChanged);

    const auto isManagedOrOn = [this]
    {
        return online() || m_software.online();
    };

    m_keepUpdated.setAnswers(isManagedOrOn);

    const auto onTurnedOn = [this]
    {
        say({ QStringLiteral("keepUpdated"), tr("Updraft keeps itself up to date."), Tone::Success });
    };

    connect(&m_keepUpdated, &KeepUpdatedDesk::turnedOn, this, onTurnedOn);
    refresh();
}

QString AgentDesk::helpPage() const
{
    static const char* const places[] =
    {
        "updates", "history", "computer", "software", "programs", "files", "settings"
    };

    return QStringLiteral("agent.") + QLatin1String(places[m_place]);
}

void AgentDesk::setPlace(int place)
{
    if (place == m_place || place < Updates || place > Settings)
    {
        return;
    }

    m_place = place;
    emit placeChanged();
}

void AgentDesk::check()
{
    if (managed())
    {
        return m_software.check();
    }

    if (canCheck())
    {
        m_agent->checkNow();
    }
}

QString AgentDesk::offTitle() const
{
    if (managed())
    {
        return tr("An administrator manages the updates");
    }

    return online() ? tr("No managed software yet") : tr("The updater is not running");
}

QString AgentDesk::offText() const
{
    if (managed())
    {
        return tr("They install by themselves.");
    }

    return m_agent->status().value(u"nothingPublished").toBool() ? tr("Your fleet has published no updates yet.")
           : online() ? tr("Products show here once the update policy was read.")
                      : tr("Start the Updraft service (updraftd). This window connects by itself.");
}

QString AgentDesk::off() const
{
    if (managed())
    {
        return tr("Only an administrator can.");
    }

    return online() ? QString() : tr("The updater is not running.");
}

// The agent runs, and the line for whoever sits here is closed: the settings say so.
QString AgentDesk::softwareOff() const
{
    return online() && !m_software.online() ? tr("An administrator has not switched this on.") : m_software.failure();
}

QString AgentDesk::programsOff() const
{
    if (m_programs.offered())
    {
        return {};
    }

    return online() || m_software.online() ? tr("An administrator has not switched this on.")
                                           : tr("The updater is not running.");
}

void AgentDesk::refresh()
{
    const QString checkError = m_agent->status().value(u"lastCheckError").toString();

    tell(
    {
        QStringLiteral("check"), checkError.isEmpty() ? QString() : tr("The last check failed: %1").arg(checkError),
        Tone::Warning
    });

    const QJsonArray work = m_agent->work();
    bool held = false;

    for (const QJsonValue& w : work)
    {
        held |= WorkWords::held(w.toObject());
    }

    if (work.isEmpty() || held)
    {
        clear(QStringLiteral("work")); // it ended or holds: its row says so
    }

    emit changed();
}

void AgentDesk::answered(const QString& op, const QString& error, bool pending)
{
    if (error.isEmpty() && !pending)
    {
        return clear(QStringLiteral("work")); // done: the work itself says so
    }

    say(
    {
        error.isEmpty() ? QStringLiteral("work") : QStringLiteral("refused"), WorkWords::answerText(op, error, pending),
        error.isEmpty() ? Tone::Neutral : Tone::Warning
    });
}

void AgentDesk::say(const Message& m)
{
    m_message = m;
    emit messageChanged();
}

void AgentDesk::tell(const Message& m)
{
    if (m_told.value(m.key) == m.text)
    {
        return;
    }

    m_told.insert(m.key, m.text);

    if (m.text.isEmpty())
    {
        clear(m.key);
    }
    else
    {
        say(m);
    }
}

void AgentDesk::clear(const QString& key)
{
    if (m_message.key == key)
    {
        say({});
    }
}

std::pair<QString, Tone> AgentDesk::summary() const
{
    if (managed())
    {
        return { tr("Managed updates"), Tone::Success };
    }

    if (!online())
    {
        return { tr("Updater not running"), Tone::Danger };
    }

    if (paused())
    {
        return { tr("Updates paused"), Tone::Warning };
    }

    if (WorkWords::held(WorkWords::forJob(m_agent->work(), m_agent->progress().value(u"job").toInt(-1))))
    {
        return { tr("Install paused"), Tone::Warning };
    }

    switch (m_agent->trayState())
    {
    case TrayState::Working:
        return { tr("Installing"), Tone::Accent };
    case TrayState::Checking:
        return { tr("Checking"), Tone::Accent };
    case TrayState::Error:
        return { tr("Check failed"), Tone::Warning };
    default:
        break;
    }

    if (m_updates.ready() > 0)
    {
        return { tr("Updates ready"), Tone::Accent };
    }

    if (!m_agent->status().contains(u"lastCheck"))
    {
        return { tr("Not checked yet"), Tone::Neutral };
    }

    if (m_agent->status().value(u"nothingPublished").toBool())
    {
        return { tr("Nothing published yet"), Tone::Neutral };
    }

    return { tr("Nothing to install"), Tone::Success };
}

QString AgentDesk::lastCheck() const
{
    const QJsonObject status = m_agent->status();

    if (!online())
    {
        return {};
    }

    if (checking())
    {
        return tr("Checking now");
    }

    return status.contains(u"lastCheck")
               ? tr("Checked: %1").arg(Moments::past(Moments::parse(status.value(u"lastCheck").toString())))
               : QString();
}

QVariantList AgentDesk::facts() const
{
    const QJsonObject status = m_agent->status();

    if (!online() || status.isEmpty())
    {
        return {};
    }

    const auto text = [&status](QStringView key)
    {
        return status.value(key).toString();
    };

    const QString number = status.contains(u"policySerial")
                               ? QString::number(qint64(status.value(u"policySerial").toDouble()))
                               : tr("None yet");
    const QDateTime until = Moments::parse(text(u"policyExpires"));

    const auto fact = [](const QString& label, const QString& value)
    {
        return QVariantMap{ { QStringLiteral("label"), label }, { QStringLiteral("value"), value } };
    };

    QVariantList all;

    for (const QVariantMap& row : ui_style::ComputerWords::rows(m_agent->computer()))
    {
        all << fact(row[QStringLiteral("name")].toString(), row[QStringLiteral("value")].toString());
    }

    return all << QVariantList
    {
        fact(tr("Machine ID"), text(u"machineId")),
        fact(tr("Platform"), text(u"platform")),
        fact(tr("Updraft"), quick_style::Theme::version()),
        fact(tr("Update policy"),
             until.isValid() ? tr("%1, valid until %2").arg(number, QLocale().toString(until, QLocale::ShortFormat))
                             : number),
        fact(tr("Last check"),
             status.contains(u"lastCheck") ? Moments::past(Moments::parse(text(u"lastCheck"))) : tr("Never")),
        fact(tr("Updates"), paused()                       ? tr("Paused")
                            : status.contains(u"deferred") ? tr("Put off: %1").arg(text(u"deferred"))
                                                           : tr("On"))
    };
}

QVariantList AgentDesk::notifications() const
{
    QVariantList all;

    for (const notify::NotificationCategory& c : m_notifier->categories())
    {
        all << QVariantMap
        {
            {
                QStringLiteral("id"),
                c.id
            },
            {
                QStringLiteral("title"),
                c.title
            },
            {
                QStringLiteral("hint"),
                c.description
            },
            {
                QStringLiteral("on"),
                m_notifier->enabled(c.id)
            }
        };
    }

    return all;
}

QString AgentDesk::failureText(const QString& method, const QString& error)
{
    static const std::map<QString, const char*> what
    {
        {
            QStringLiteral("checkNow"),
            "The check did not start"
        },
        {
            QStringLiteral("install"),
            "The install did not start"
        },
        {
            QStringLiteral("rollback"),
            "It was not rolled back"
        },
        {
            QStringLiteral("approve"),
            "The update was not accepted"
        },
        {
            QStringLiteral("skip"),
            "The version was not skipped"
        },
        {
            QStringLiteral("setChannel"),
            "The channel was not changed"
        },
        {
            QStringLiteral("pause"),
            "Updates were not paused"
        },
        {
            QStringLiteral("resume"),
            "Updates were not resumed"
        },
        {
            QStringLiteral("launchInstaller"),
            "The installer did not start"
        }
    };

    const auto it = what.find(method);

    return tr("%1: %2").arg(it == what.end() ? tr("The agent refused") : tr(it->second), error);
}

} // namespace updraft::ui
