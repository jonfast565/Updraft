#include "updraft/fleet_ui/CommandsDesk.h"

#include "updraft/console_core/ConsoleCore.h"

#include "updraft/console_core/DraftWatcher.h"
#include "updraft/console_core/JoinDesk.h"
#include "updraft/console_core/PendingWatcher.h"
#include "updraft/console_core/PushAgain.h"
#include "updraft/console_core/ResultsDesk.h"
#include "updraft/fleet_forms/ApproverText.h"
#include "updraft/fleet_forms/FleetTrust.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/RemovedText.h"
#include "updraft/fleet_forms/SentCommand.h"
#include "updraft/fleet_forms/ServerReason.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/fleet_ui/ReviewDesk.h"
#include "updraft/fleet_ui/SearchWords.h"
#include "updraft/model/ApproverLabel.h"

#include <QPointer>

namespace updraft::fleet_ui
{

using ui_style::Tone;

CommandsDesk::CommandsDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_list({ "text", "line", "tone", "when" }),
      m_facts({ "name", "value" }),
      m_waiting({ "text", "line", "tone" }),
      m_waitingFacts({ "name", "value" }),
      m_output(core),
      m_transfers(core)
{
    for (const auto signal : { &QtFleetClient::commandsChanged, &QtFleetClient::machinesChanged })
    {
        connect(core->client(), signal, this, &CommandsDesk::refresh);
    }

    connect(core->pending(), &PendingWatcher::changed, this, &CommandsDesk::refreshWaiting);
    connect(core->drafts(), &DraftWatcher::changed, this, &CommandsDesk::refreshWaiting);
    connect(core->joinDesk(), &JoinDesk::changed, this, &CommandsDesk::changed); // whose names are vouched for
    connect(core->session(), &SessionController::changed, this, &CommandsDesk::changed);
    connect(core->client(), &QtFleetClient::connectionChanged, this, &CommandsDesk::changed);
    refresh();
    refreshWaiting();
}

CommandsDesk::State CommandsDesk::stateOf(const QJsonObject& c, int targeted)
{
    if (SentCommand::tripped(c))
    {
        return { tr("High failure rate"), Tone::Danger };
    }

    if (c.value(u"active").toBool())
    {
        return { tr("Scheduled"), Tone::Accent }; // answered, or past the time it could be taken, and it goes on
    }

    if (const int n = c.value(u"running").toInt(); n > 0)
    {
        return { tr("Running on %1").arg(n), Tone::Accent };
    }

    if (targeted > 0 && ResultsDesk::looksComplete(c, targeted) && !c.value(u"expired").toBool())
    {
        const int failed = c.value(u"failed").toInt() + c.value(u"refused").toInt();

        return failed ? State{ tr("Done, %1 did not do it").arg(failed), Tone::Warning }
                      : State{ tr("Done"), Tone::Success };
    }

    return c.value(u"expired").toBool() ? State{ tr("Expired"), Tone::Neutral }
                                        : State{ tr("In progress"), Tone::Accent };
}

QString CommandsDesk::progress(const QJsonObject& c, int targeted)
{
    const int done = c.value(u"applied").toInt() + c.value(u"failed").toInt() + c.value(u"refused").toInt();

    return done < targeted ? tr("%1 of %2 finished").arg(done).arg(targeted) : QString();
}

QString CommandsDesk::whom(const QJsonObject& c, const QJsonArray& machines)
{
    const QJsonObject object = c.value(u"targets").toObject();

    PushTarget to
    {
        object.value(u"all").toBool(),
        {},
        {}
    };

    for (const QJsonValue& g : object.value(u"host_groups").toArray())
    {
        to.groups.push_back(g.toString().toStdString());
    }

    for (const QJsonValue& m : object.value(u"machines").toArray())
    {
        to.machines.push_back(m.toString().toStdString());
    }

    const QString who = PushAgain::whom(to, machines);

    return who.isEmpty() ? who : who.at(0).toUpper() + who.mid(1);
}

QJsonObject CommandsDesk::command() const
{
    for (const QJsonValue& v : m_core->client()->commands())
    {
        if (v[u"id"].toString() == m_chosen)
        {
            return v.toObject();
        }
    }

    return {};
}

CommandsDesk::State CommandsDesk::state(const QJsonObject& c) const
{
    return stateOf(c, m_core->resultsDesk()->targeted(c));
}

void CommandsDesk::refresh()
{
    const SearchWords words(m_search);
    QList<QVariantMap> rows;

    for (const QJsonValue& v : m_core->client()->commands())
    {
        const QJsonObject object = v.toObject();
        const State currentState = state(object);
        const QDateTime sent = QDateTime::fromString(object.value(u"received").toString(), Qt::ISODate).toLocalTime();
        const QString text = m_core->scriptNames().describe(object);
        const QString far = progress(object, m_core->resultsDesk()->targeted(object));

        if (!words.in(text + u' ' + currentState.text))
        {
            continue;
        }

        rows << QVariantMap
        {
            {
                "key",
                object.value(u"id").toString()
            },
            {
                "text",
                text
            },
            {
                "line",
                (object.value(u"automatic").isObject() ? tr("Automatic · ") : QString()) +
                    (far.isEmpty() ? currentState.text : tr("%1, %2").arg(currentState.text, far))
            },
            {
                "tone",
                int(currentState.tone)
            },
            {
                "when",
                QLocale().toString(sent, tr("MMM d, HH:mm"))
            }
        };
    }

    m_list.put(rows);

    if (m_list.rowOf(m_chosen) < 0)
    {
        m_chosen = rows.isEmpty() ? QString() : rows.first().value(QStringLiteral("key")).toString();
    }

    putFacts(command());
    m_output.watch(m_shown && hasOutput() ? m_chosen : QString(), hasSchedule());
    m_transfers.setShown(m_shown && hasTransfers());

    if (hasTransfers())
    {
        m_transfers.onlyCommand(command());
    }

    emit changed();
}

void CommandsDesk::putFacts(const QJsonObject& c)
{
    QList<QVariantMap> facts;

    const auto fact = [&facts](const char* key, const QString& name, const QString& value)
    {
        if (value.isEmpty())
        {
            return;
        }

        facts << QVariantMap
        {
            {
                "key",
                QLatin1String(key)
            },
            {
                "name",
                name
            },
            {
                "value",
                value
            }
        };
    };

    if (!c.isEmpty())
    {
        fact("for", tr("For"), whom(c, m_core->client()->machines()));

        const auto& trust = m_core->fleetTrust()->trust().file();
        const Account* by = trust ? trust->find(c.value(u"account").toString().toStdString()) : nullptr;

        fact("by", tr("Sent by"), by ? QString::fromStdString(by->name()) : QString());

        if (const QJsonValue value = c.value(u"automatic"); value.isObject())
        {
            const auto shown = [&value](const char* name)
            {
                return QString::fromStdString(
                    ApproverLabel::revealed(value[QLatin1String(name)].toString().toStdString()));
            };

            fact("asked", tr("Asked by"), shown("by"));
            fact("why", tr("Reason"), shown("reason"));
        }

        fact("applied", tr("Applied"), QString::number(c.value(u"applied").toInt()));
        fact("failed", tr("Failed"), QString::number(c.value(u"failed").toInt()));
        fact("refused", tr("Refused"), QString::number(c.value(u"refused").toInt()));

        const int answered = c.value(u"applied").toInt() + c.value(u"failed").toInt() + c.value(u"refused").toInt() +
                             c.value(u"running").toInt();
        if (const int n = m_core->resultsDesk()->targeted(c) - answered; n > 0)
        {
            fact("silent", tr("No answer"), QString::number(n));
        }

        fact("sent", tr("Sent"), m_list.rows()[m_list.rowOf(m_chosen)].value(QStringLiteral("when")).toString());

        const QDateTime until = QDateTime::fromString(c.value(u"expires").toString(), Qt::ISODate).toLocalTime();

        fact("until", c.value(u"expired").toBool() ? tr("Expired") : tr("Valid until"),
             until.isValid() ? QLocale().toString(until, tr("MMM d, HH:mm")) : QString());
    }

    m_facts.put(facts);
}

int CommandsDesk::state() const
{
    const QtFleetClient* client = m_core->client();

    if (m_list.count() > 0)
    {
        return Shown;
    }

    if (!client->commands().isEmpty())
    {
        return NoMatch;
    }

    if (!client->commandsAnswer().isEmpty())
    {
        return Empty;
    }

    return client->problem().isEmpty() ? Loading : Failed;
}

QString CommandsDesk::emptyTitle() const
{
    static const QHash<int, QString> titles
    {
        {
            Loading,
            tr("Loading")
        },
        {
            Empty,
            tr("No commands sent yet")
        },
        {
            NoMatch,
            tr("Nothing fits")
        },
        {
            Failed,
            tr("The commands can't be loaded")
        }
    };

    return titles.value(state());
}

QString CommandsDesk::emptyWords() const
{
    return state() == Failed ? m_core->client()->problem() : QString();
}

void CommandsDesk::setSearch(const QString& s)
{
    if (s == m_search)
    {
        return;
    }

    m_search = s;
    refresh();
}

void CommandsDesk::setShown(bool on)
{
    if (on == m_shown)
    {
        return;
    }

    m_shown = on;
    refresh();
}

void CommandsDesk::choose(const QString& id)
{
    if (id == m_chosen)
    {
        return;
    }

    m_chosen = id;
    refresh();
}

QString CommandsDesk::title() const
{
    return m_chosen.isEmpty() ? QString() : m_core->scriptNames().describe(command());
}

QString CommandsDesk::status() const
{
    return m_chosen.isEmpty() ? QString() : state(command()).text;
}

int CommandsDesk::tone() const
{
    return m_chosen.isEmpty() ? int(Tone::Neutral) : int(state(command()).tone);
}

QString CommandsDesk::kept() const
{
    return RemovedText::kept(m_core->client()->commandsAnswer(), tr("Finished commands"));
}

QString CommandsDesk::whyNot() const
{
    return m_core->session()->gate()->may("operator") ? QString() : m_core->session()->gate()->why("operator");
}

bool CommandsDesk::mayRepeat() const
{
    return PushAgain::repeatable(command());
}

bool CommandsDesk::mayRetry() const
{
    return mayRepeat() && command().value(u"failed").toInt() > 0;
}

bool CommandsDesk::mayRollBack() const
{
    return command().value(u"action").toString() == u"install";
}

QString CommandsDesk::caution() const
{
    return SentCommand::tripped(command()) ? tr("It fails on at least %1% of the machines that answered.")
                                                 .arg(int(SentCommand::kFailureThreshold * 100))
                                           : QString();
}

void CommandsDesk::showResults()
{
    if (!m_chosen.isEmpty())
    {
        m_core->resultsDesk()->open({ m_chosen });
    }
}

void CommandsDesk::sendAgain()
{
    if (mayRepeat() && m_core->operatorOrSay())
    {
        m_core->pushAgain()->again(m_chosen);
    }
}

void CommandsDesk::retryFailed()
{
    if (mayRetry() && m_core->operatorOrSay())
    {
        m_core->pushAgain()->retryFailed(m_chosen);
    }
}

// At once, without a question: it loses nothing, and whoever presses it is in a hurry.
void CommandsDesk::stopAutomation()
{
    if (!m_core->operatorOrSay())
    {
        return;
    }

    auto done = [this, self = QPointer(this)](int status, const QJsonObject& answer)
    {
        if (!self)
        {
            return;
        }

        m_core->showNotice(status == 200
                               ? tr("Automation is stopped. An admin turns it on again under Keys, Everyday work.")
                               : ServerReason::text(status, answer.value(u"message").toString()),
                           status == 200 ? Tone::Success : Tone::Danger);
        m_core->client()->refresh();
    };

    m_core->client()->request("POST", QStringLiteral("/admin/automation/stop"), QByteArrayLiteral("{}"),
                              std::move(done));
}

void CommandsDesk::askToRollBack()
{
    if (!mayRollBack())
    {
        return;
    }

    const PushTarget target = m_core->targetOf(m_chosen);

    m_core->openPush(fleet::CommandAction::Rollback, command().value(u"product").toString(), {}, nullptr, {}, &target);
}

const fleet::CommandReview* CommandsDesk::pendingOne() const
{
    for (const fleet::CommandReview& r : m_core->pending()->waiting())
    {
        if (r.command().id == m_chosenWaiting.toStdString())
        {
            return &r;
        }
    }

    return nullptr;
}

void CommandsDesk::refreshWaiting()
{
    const base::TimePoint now = base::Time::now();
    QList<QVariantMap> rows;

    for (const fleet::CommandReview& r : m_core->pending()->waiting())
    {
        rows << reviewRow(r, now);
    }

    for (const DraftWatcher::Draft& d : m_core->drafts()->waiting())
    {
        rows << QVariantMap
        {
            {
                "key",
                d.id
            },
            {
                "text",
                d.command ? ApproverText::describe(*d.command) : tr("A draft")
            },
            {
                "line",
                d.command ? tr("Drafted by %1").arg(d.by) : d.problem
            },
            {
                "tone",
                int(d.command ? Tone::Accent : Tone::Danger)
            }
        };
    }

    m_waiting.put(rows);

    if (m_waiting.rowOf(m_chosenWaiting) < 0)
    {
        m_chosenWaiting = rows.isEmpty() ? QString() : rows.first().value(QStringLiteral("key")).toString();
    }

    if (const auto* currentDraft = draft())
    {
        putDraftFacts(*currentDraft);
    }
    else if (const auto* one = pendingOne())
    {
        ReviewDesk::facts(*one, &m_waitingFacts, false);
    }
    else
    {
        m_waitingFacts.put({});
    }

    emit changed();
}

QVariantMap CommandsDesk::reviewRow(const fleet::CommandReview& r, base::TimePoint now)
{
    const std::string why = r.problem(now);
    return
    {
        { "key", QString::fromStdString(r.command().id) },
        { "text", ApproverText::describe(r.command()) },
        {
            "line", why.empty() ? tr("Approved first by %1").arg(QString::fromStdString(r.firstText()))
                                : QString::fromStdString(why)
        },
        { "tone", int(why.empty() ? Tone::Neutral : Tone::Danger) }
    };
}

void CommandsDesk::chooseWaiting(const QString& id)
{
    m_chosenWaiting = id;
    refreshWaiting();
}

QString CommandsDesk::waitingTitle() const
{
    if (const auto* currentDraft = draft())
    {
        return currentDraft->command ? ApproverText::describe(*currentDraft->command) : tr("A draft");
    }

    const auto* currentPendingOne = pendingOne();

    return currentPendingOne ? ApproverText::describe(currentPendingOne->command()) : QString();
}

QString CommandsDesk::waitingLine() const
{
    const int row = m_waiting.rowOf(m_chosenWaiting);

    return row < 0 ? QString() : m_waiting.rows()[row].value(QStringLiteral("line")).toString();
}

int CommandsDesk::waitingTone() const
{
    const int row = m_waiting.rowOf(m_chosenWaiting);

    return row < 0 ? int(Tone::Neutral) : m_waiting.rows()[row].value(QStringLiteral("tone")).toInt();
}

QString CommandsDesk::waitingNote() const
{
    QStringList out;

    if (!m_core->pending()->waiting().empty() && !m_core->pending()->trust().file())
    {
        out << tr("The fleet's root certificate is needed to see who approved first.");
    }

    if (const int n = m_core->pending()->unreadable())
    {
        out << tr("%1 more can't be read by this version.").arg(n);
    }

    return out.join(u' ');
}

// drafts of AI clients: a person reads one, and approves a command of their own that does the same

void CommandsDesk::putDraftFacts(const DraftWatcher::Draft& draft)
{
    if (!draft.command)
    {
        m_waitingFacts.put({});
        return;
    }

    const fleet::Command& command = *draft.command;
    QList<QVariantMap> rows;

    const auto fact = [&rows](const QString& name, const QString& value)
    {
        rows << QVariantMap
        {
            {
                "key",
                QString::number(rows.size())
            },
            {
                "name",
                name
            },
            {
                "value",
                value
            }
        };
    };

    fact(tr("For"),
         PushAgain::whom({ command.allMachines, command.hostGroups, command.machines }, m_core->client()->machines()));

    QStringList apart{ QStringLiteral("Valid until") }; // counted anew when it is approved

    if (command.machines.empty())
    {
        apart << QStringLiteral("Targets"); // "For" says the same; the ids of named machines are shown too
    }

    for (const auto& text : fleet::CommandReview::textsOf(command))
    {
        apart << QString::fromStdString(text.name); // stand above, in full
    }

    for (const auto& known : fleet::CommandReview::factsOf(command))
    {
        if (!apart.contains(QString::fromStdString(known.name)))
        {
            fact(QString::fromStdString(known.name), QString::fromStdString(known.value));
        }
    }

    const int minutes = int(std::chrono::duration_cast<std::chrono::minutes>(command.expires - command.issued).count());

    fact(tr("Valid for"), minutes % 60 ? tr("%1 min").arg(minutes) : tr("%1 h").arg(minutes / 60));
    m_waitingFacts.put(rows);
}

QString CommandsDesk::draftReason() const
{
    const auto* currentDraft = draft();

    return currentDraft ? currentDraft->reason : QString();
}

// It names machines by their ids; which one that is, is the server's word until somebody vouched for it.
QString CommandsDesk::draftCaution() const
{
    const auto* currentDraft = draft();

    if (!currentDraft || !currentDraft->command)
    {
        return {};
    }

    return m_core->joinDesk()->doubts(currentDraft->command->machines);
}

QVariantList CommandsDesk::draftTexts() const
{
    QVariantList out;
    const auto* currentDraft = draft();

    if (!currentDraft || !currentDraft->command)
    {
        return out;
    }

    for (const auto& t : fleet::CommandReview::textsOf(*currentDraft->command))
    {
        out << QVariantMap
        {
            {
                "name",
                t.name == "script.body" ? tr("Script") : QString::fromStdString(t.name)
            },
            {
                "text",
                QString::fromStdString(t.value)
            }
        };
    }

    return out;
}

QString CommandsDesk::whyNotApprove() const
{
    const auto* currentDraft = draft();

    return currentDraft && !currentDraft->command ? currentDraft->problem : whyNot();
}

void CommandsDesk::approveDraft()
{
    const auto* currentDraft = draft();

    if (!currentDraft || !whyNotApprove().isEmpty() || !m_core->operatorOrSay())
    {
        return;
    }

    const DraftWatcher::Draft one = *currentDraft; // what was read, whatever the server lists meanwhile

    m_core->drafts()->approving(one.id);
    m_core->pushAgain()->draft(*one.command, one.by); // which says what is not sure about the machines
}

void CommandsDesk::denyDraft()
{
    if (!drafted() || !whyNot().isEmpty() || !m_ask)
    {
        return;
    }

    auto denyDraft = [this, id = m_chosenWaiting]
    {
        m_core->drafts()->deny(id);
    };

    m_ask({ tr("Deny this draft?"), tr("It is taken off the server and no machine runs it."), tr("Deny") },
          std::move(denyDraft));
}

void CommandsDesk::review()
{
    if (!m_chosenWaiting.isEmpty() && !drafted())
    {
        m_core->pending()->review(m_chosenWaiting);
    }
}

void CommandsDesk::retry()
{
    m_core->client()->refresh();
}

const DraftWatcher::Draft* CommandsDesk::draft() const
{
    return m_core->drafts()->find(m_chosenWaiting);
}

} // namespace updraft::fleet_ui
