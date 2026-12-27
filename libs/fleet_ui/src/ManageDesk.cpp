#include "updraft/fleet_ui/ManageDesk.h"

#include <QDateTime>

#include <algorithm>
#include <utility>

namespace updraft::fleet_ui
{

using manage::ServiceOp;
using What = manage::Messages::What;

ManageDesk::ManageDesk(ConsoleCore* core, const QString& machine, const QString& machineName, QSettings* settings,
                       QObject* parent)
    : SessionDesk(
          fleet::CommandAction::Manage, core, machine, machineName, settings,
          {
              tr("Its services, processes and log, live."),
              tr("The machine's owner must have allowed it. The machine gets a request approved with your key. Its history says who looked and what was started, stopped or ended, "
                 "not what was read."),
              tr("Connect"), tr("The machine's services and logs are no longer shown here.")
          },
          parent),
      m_settings(core->client())
{
    m_tick.setInterval(1000);
    connect(&m_settings, &FleetSettings::machineLoaded, this, &ManageDesk::showPeoples);
    connect(&m_settings, &FleetSettings::said, core, &ConsoleCore::showNotice);
    connect(&m_tick, &QTimer::timeout, this, &ManageDesk::showStats);
    const auto onEnough = [this](std::uint32_t id)
    {
        if (m_live)
        {
            m_session->finishLog(id);
        }
    };

    connect(&m_log, &ManageLog::enough, this, onEnough);
    const auto onWanted = [this]
    {
        if (m_live)
        {
            m_log.asked(m_session->readLog(m_log.filter()));
        }
    };

    connect(&m_log, &ManageLog::wanted, this, onWanted);
}

ManageDesk::~ManageDesk()
{
    newTurn();
}

void ManageDesk::setControl(bool on)
{
    m_askControl = on;
    emit changed();
}

void ManageDesk::setTab(Tab tab)
{
    if (std::exchange(m_tab, tab) == tab)
    {
        return;
    }

    if (tab != Log && m_live && m_log.follow())
    {
        m_log.setFollow(false); // nobody reads it
    }

    refresh();
    emit changed();
}

void ManageDesk::setWatched(bool on)
{
    if (std::exchange(m_watched, on) == on)
    {
        return;
    }

    if (on)
    {
        refresh();
    }

    emit changed();
}

fleet::BuiltCommand ManageDesk::command(const fleet::SessionGrant& common, std::int64_t lastSerial)
{
    fleet::ManageGrant grant;
    static_cast<fleet::SessionGrant&>(grant) = common;
    grant.control = m_askControl;
    return fleet::CommandBuilder::buildManage(grant, m_machine.toStdString(), base::Time::now(), lastSerial,
                                              waitMinutes());
}

manage::ViewerSession::Events ManageDesk::events()
{
    const int turn = this->turn();
    manage::ViewerSession::Events events;
    events.answered = [this, turn](const std::string& key, const std::string& code, bool known)
    {
        auto when = [this, key, code, known]
        {
            onAnswered(key, code, known);
        };

        later(turn, std::move(when));
    };

    events.welcome = [this, turn](const manage::Messages::Welcome& greeting)
    {
        auto when = [this, greeting]
        {
            onWelcome(greeting);
        };

        later(turn, std::move(when));
    };

    events.done = [this, turn](std::uint32_t id, const std::string& reason)
    {
        auto when = [this, id, reason]
        {
            onDone(id, reason);
        };

        later(turn, std::move(when));
    };

    events.ended = [this, turn](const std::string& reason)
    {
        auto when = [this, reason]
        {
            onEnded(QString::fromStdString(reason));
        };

        later(turn, std::move(when));
    };

    addListEvents(&events, turn);
    return events;
}

void ManageDesk::addListEvents(manage::ViewerSession::Events* events, int turn)
{
    events->services = [this, turn](std::vector<manage::Service> all, const std::string& reason)
    {
        auto when = [this, all = std::move(all), reason]
        {
            m_asked = false;
            m_services.put(all, reason);
        };

        later(turn, std::move(when));
    };

    events->processes = [this, turn](manage::ViewerSession::Processes all, const std::string& reason)
    {
        auto when = [this, all = std::move(all), reason]
        {
            m_asked = false;
            m_processes.put(all, reason);
        };

        later(turn, std::move(when));
    };

    events->sources = [this, turn](std::vector<std::string> all, const std::string&)
    {
        auto when = [this, all = std::move(all)]
        {
            m_log.setSources(all);
        };

        later(turn, std::move(when));
    };

    events->lines = [this, turn](manage::Messages::Lines lines, std::size_t bytes)
    {
        auto when = [this, lines = std::move(lines), bytes]
        {
            m_log.add(lines);
            m_session->consumed(bytes); // the machine sends no more than this window has taken
        };

        later(turn, std::move(when));
    };

    events->searched = [this, turn](const manage::Messages::Progress& progress)
    {
        auto when = [this, progress]
        {
            m_log.searched(progress);
        };

        later(turn, std::move(when));
    };
}

void ManageDesk::connectTo(std::unique_ptr<sealed::Link> link, const fleet::SessionGrant& g,
                           sealed::Handshake::KeyPair keys, const std::string& knownKey)
{
    manage::ViewerSession::Options options;
    options.session = g.session;
    options.machineId = m_machine.toStdString();
    options.keys = std::move(keys);
    options.expectedKey = knownKey;
    m_session = std::make_unique<manage::ViewerSession>(std::move(link), std::move(options), events());
    m_session->start();
    say(tr("Waiting for %1. %2").arg(m_name, whenTold()), 1);
    setHint(waitingHint());
}

void ManageDesk::requested()
{
    if (!verifying() && !m_live)
    {
        say(tr("%1 has the request and is connecting.").arg(m_name), 1);
    }
}

void ManageDesk::accepted()
{
    say(tr("Connecting to %1.").arg(m_name), 1);
    m_session->confirm();
}

void ManageDesk::onWelcome(const manage::Messages::Welcome& w)
{
    m_poll.stop();
    m_ends = QDateTime::currentMSecsSinceEpoch() + std::int64_t(w.seconds) * 1000;
    m_control = w.control;
    m_live = true;
    m_acting = 0;
    say({}, 1);
    showDoing();
    m_session->list(What::Sources);
    refresh();
    m_tick.start();
    showHint();
    showStats();
    emit changed();
}

void ManageDesk::refresh()
{
    if (!m_live)
    {
        return;
    }

    if (m_tab == Log)
    {
        if (m_log.state() == ManageList::NoMatch && !m_log.busy())
        {
            m_log.search(); // the first look; after that it is asked for
        }

        return;
    }

    if (m_asked)
    {
        return;
    }

    m_sinceList = 0;
    m_asked = m_session->list(m_tab == Services ? What::Services : What::Processes) != 0;

    if (m_tab == Services)
    {
        showPeoples();
        m_settings.loadMachine(m_machine, FleetSettings::By::Timer);
    }
}

void ManageDesk::showStats()
{
    if (!m_live)
    {
        return;
    }

    const auto left = std::max<std::int64_t>(0, m_ends - QDateTime::currentMSecsSinceEpoch()) / 1000;
    m_stats = tr("%1 · %2 ms")
                  .arg(left >= 120 ? tr("%1 minutes left").arg(left / 60) : tr("%1 seconds left").arg(left))
                  .arg(m_session->roundTripMs(), 0, 'f', 0);
    emit statsChanged();

    constexpr int kServicesEvery = 10;
    constexpr int kProcessesEvery = 3;
    if (m_watched && m_tab != Log && ++m_sinceList >= (m_tab == Services ? kServicesEvery : kProcessesEvery))
    {
        refresh();
    }
}

void ManageDesk::showDoing()
{
    const QString why = !m_control ? tr("This session is only to look.")
                        : m_acting ? tr("One thing at a time.")
                                   : QString();
    m_services.setDoing(why);
    m_processes.setDoing(why);
}

void ManageDesk::say(const QString& text, int tone)
{
    m_said = text;
    m_saidTone = tone;
    emit changed();
}

void ManageDesk::doIt(const QString& doing, const QString& done, const std::function<std::uint32_t()>& send)
{
    if (!m_live || m_acting)
    {
        return;
    }

    m_acting = send();
    m_doneText = done;

    if (m_acting)
    {
        say(doing, 2);
    }

    showDoing();
}

void ManageDesk::onDone(std::uint32_t id, const std::string& reason)
{
    if (id != m_acting)
    {
        return m_log.done(id, reason);
    }

    m_acting = 0;
    say(reason.empty() ? m_doneText : reasonText(QString::fromStdString(reason)), reason.empty() ? 3 : 5);
    showDoing();
    refresh();
}

// What the machine has now, from whichever place it comes; the change is made for this machine alone.
void ManageDesk::showPeoples()
{
    const QString path = QStringLiteral("self_service.services");
    const QString note = FleetSettings::noteFor(m_settings.machine(), path);
    const base::Json& value = m_settings.machine()["settings"][path.toStdString()]["value"];
    QStringList names;

    for (const base::Json& n : value.array())
    {
        names << QString::fromStdString(n.asString());
    }

    QString why = m_core->sorting()->whyNotApprove();

    if (why.isEmpty() && !m_settings.machine().isObject())
    {
        why = tr("The machine's settings are not known yet.");
    }

    if (why.isEmpty() && note == u"Locked there")
    {
        why = tr("The machine's owner has locked this setting.");
    }

    m_services.setPeoples(names, why);
}

void ManageDesk::letPeople(bool on)
{
    const auto one = m_services.one();

    if (!one || !m_services.peoplesAct()[QStringLiteral("why")].toString().isEmpty())
    {
        return;
    }

    const QString name = QString::fromStdString(fleet::ApproverLabel::revealed(one->name));
    const auto go = [this, on, id = QString::fromStdString(one->name)]
    {
        m_settings.freshOf(m_machine, QStringLiteral("self_service.services"),
                           [this, on, id = id.toStdString(), machine = m_machine](const base::Json& now)
                           {
                               base::Json value = base::Json::Array{};

                               for (const base::Json& n : now.array())
                               {
                                   if (n.asString() != id)
                                   {
                                       value.push(n);
                                   }
                               }

                               if (on)
                               {
                                   value.push(id);
                               }

                               emit m_core->settingWanted(machine, QStringLiteral("self_service.services"), value);
                           });
    };

    sure()->ask(
        {
            (on ? tr("Let people restart %1 on %2?") : tr("Don't let people restart %1 on %2?")).arg(name, m_name),
            on ? tr("Whoever sits there can then restart it in Updraft, without being an administrator. You approve this next.")
               : tr("You approve this next."),
            on ? tr("Let them") : tr("Don't let them")
        },
        go);
}

void ManageDesk::act(const QString& op)
{
    if (m_live && m_tab == Services && (op == u"let" || op == u"unlet"))
    {
        return letPeople(op == u"let");
    }

    if (!mayControl())
    {
        return;
    }

    if (m_tab == Services)
    {
        actOnService(op);
    }

    if (m_tab == Processes)
    {
        actOnProcess(op == u"kill");
    }
}

void ManageDesk::actOnService(const QString& op)
{
    const auto one = m_services.one();

    if (!one)
    {
        return;
    }

    const QString name = QString::fromStdString(fleet::ApproverLabel::revealed(one->name));

    struct Kind
    {
        ServiceOp op;
        QString doing;
        QString done;
        QString title;
        QString words;
        QString verb;
    };

    const QHash<QString, Kind> kinds
    {
        {
            "start",
            { ServiceOp::Start, tr("Starting %1…"), tr("%1 runs."), {}, {}, {} }
        },
        {
            "stop",
            {
                ServiceOp::Stop, tr("Stopping %1…"), tr("%1 has stopped."), tr("Stop %1 on %2?"),
                tr("Whatever uses it stops working until it is started again."), tr("Stop")
            }
        },
        {
            "restart",
            {
                ServiceOp::Restart, tr("Restarting %1…"), tr("%1 runs again."), tr("Restart %1 on %2?"),
                tr("Whatever uses it is interrupted."), tr("Restart")
            }
        },
        {
            "enable",
            { ServiceOp::Enable, tr("Changing %1…"), tr("%1 starts with the system."), {}, {}, {} }
        },
        {
            "disable",
            {
                ServiceOp::Disable, tr("Changing %1…"), tr("%1 no longer starts with the system."),
                tr("Don't start %1 with %2?"), tr("It goes on running now, and is missing after the next restart."),
                tr("Don't start")
            }
        }
    };

    const auto it = kinds.find(op);

    if (it == kinds.end())
    {
        return;
    }

    const Kind kind = *it;
    const auto go = [this, kind, name, id = one->name]
    {
        const auto send = [&]
        {
            return m_session->act(kind.op, id);
        };

        doIt(kind.doing.arg(name), kind.done.arg(name), send);
    };

    if (kind.title.isEmpty())
    {
        return go();
    }

    sure()->ask({ kind.title.arg(name, m_name), kind.words, kind.verb }, go);
}

void ManageDesk::actOnProcess(bool force)
{
    const auto one = m_processes.one();

    if (!one)
    {
        return;
    }

    const QString name =
        tr("%1 (%2)").arg(QString::fromStdString(fleet::ApproverLabel::revealed(one->name))).arg(one->pid);
    sure()->ask(
        {
            (force ? tr("Kill %1 on %2?") : tr("End %1 on %2?")).arg(name, m_name),
            force ? tr("It can't save anything first.") : tr("It is asked to end. On Windows it is ended at once."),
            force ? tr("Kill") : tr("End")
        },
        [this, force, name, pid = one->pid, started = one->started]
        {
            const auto send = [&]
            {
                return m_session->endProcess(pid, started, force);
            };

            doIt(tr("Ending %1…").arg(name), tr("%1 has ended.").arg(name), send);
        });
}

void ManageDesk::showLogOf()
{
    const auto one = m_services.one();

    if (!one)
    {
        return;
    }

    m_log.setSource(QString::fromStdString(one->name));
    m_tab = Log;
    m_log.search();
    emit changed();
}

void ManageDesk::drop()
{
    m_live = m_asked = false;
    m_acting = 0;
    m_tick.stop();
    m_session.reset();
    m_stats.clear();
    m_said.clear();
    m_services.clear();
    m_processes.clear();
    m_log.clear();
    emit statsChanged();
    emit changed();
}

QString ManageDesk::howToCompare(const QString&, const QString& print) const
{
    return tr("Run “updraftd fingerprint --config FILE” on the machine itself: it must print %1.\n"
              "Don't rely on the fleet server or anyone on this connection.")
        .arg(print);
}

QString ManageDesk::liveHint(bool) const
{
    return m_control ? tr("What you do here is in the machine's history.")
                     : tr("Only to look: nothing can be started or stopped.");
}

QString ManageDesk::reason(const QString& code) const
{
    if (code == u"busy")
    {
        return tr("Someone already has them open on this machine."); // of an action it means something else
    }

    if (code == u"unsupported")
    {
        return tr("This machine's agent can't show them.");
    }

    return code.isEmpty() ? tr("The session ended.") : reasonText(code);
}

QString ManageDesk::reasonText(const QString& code)
{
    static const QHash<QString, QString> words
    {
        {
            "manage-off",
            tr("The machine's owner has not allowed it (manage.enabled in its agent's settings).")
        },
        {
            "manage-control-off",
            tr("The machine's owner allows looking only (manage.control in its agent's settings).")
        },
        {
            "cosign",
            tr("The machine's owner wants two people to approve some commands, so one person may only look.")
        },
        {
            "relay-host",
            tr("The machine only uses a relay on its own fleet server's address.")
        },
        {
            "key",
            tr("The machine could not read the key it proves itself with.")
        },
        {
            "unsupported",
            tr("Not known on this system.")
        },
        {
            "permission",
            tr("The agent there has no right to that.")
        },
        {
            "own-service",
            tr("This is Updraft's own service.")
        },
        {
            "own-process",
            tr("This is Updraft's own process.")
        },
        {
            "system-service",
            tr("The system needs this one.")
        },
        {
            "system-process",
            tr("The system needs this one.")
        },
        {
            "no-service",
            tr("There is no such service any more.")
        },
        {
            "gone",
            tr("It has ended already.")
        },
        {
            "start-fixed",
            tr("The system decides whether it starts.")
        },
        {
            "comes-back",
            tr("It stopped, and the system started it again.")
        },
        {
            "did-not-stay",
            tr("It started, and ended again. Its log says why.")
        },
        {
            "not-changed",
            tr("The system did not change it.")
        },
        {
            "busy",
            tr("It is not done yet. Look again in a moment.")
        },
        {
            "timeout",
            tr("The machine stopped answering.")
        },
        {
            "failed",
            tr("The system refused it.")
        },
        {
            "log-ended",
            tr("The log stopped coming.")
        },
        {
            "view-only",
            tr("This session is only to look.")
        },
        {
            "ended-here",
            tr("The agent on the machine stopped.")
        },
        {
            "ended-by-viewer",
            tr("You ended the session.")
        },
        {
            "expired",
            tr("The time allowed is up.")
        },
        {
            "no-viewer",
            tr("The machine waited for this console, which did not join in time.")
        },
        {
            "not-compared",
            tr("The machine waited for you to compare its key, and gave up. Ask again.")
        },
        {
            "disconnected",
            tr("The connection was lost.")
        },
        {
            "unreachable",
            tr("The fleet server's relay cannot be reached.")
        },
        {
            "tls",
            tr("The certificate of the fleet server's relay is not trusted.")
        },
        {
            "refused",
            tr("The fleet server's relay does not know this session any more.")
        },
        {
            "taken",
            tr("Someone else is already in this session.")
        },
        {
            "tampered",
            tr("The connection was tampered with and closed.")
        },
        {
            "protocol",
            tr("The other side sent data this console can't read.")
        },
        {
            "not-the-machine",
            tr("What answered is not this machine: its signature is wrong. Nothing was sent to it.")
        },
        {
            "codes-differ",
            tr("The keys differ, so what answered was not this machine. Someone may be in between: check the fleet server.")
        }
    };

    return code.isEmpty() ? QString() : words.value(code, tr("It did not work (%1).").arg(code));
}

} // namespace updraft::fleet_ui
