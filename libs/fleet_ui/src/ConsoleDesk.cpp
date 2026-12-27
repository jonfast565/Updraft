#include "updraft/fleet_ui/ConsoleDesk.h"

#include "updraft/fleet_ui/LocalAccountForm.h"
#include "updraft/fleet_ui/MessageForm.h"
#include "updraft/fleet_ui/Publishing.h"
#include "updraft/fleet_ui/RolloutView.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"

#include <algorithm>

namespace updraft::fleet_ui
{

using ui_style::Tone;

ConsoleDesk::ConsoleDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_signIn(core->client(), core->session()->store(), core->session()->browser()),
      m_alerts(core),
      m_help(core),
      m_machines(core),
      m_joining(core),
      m_machineSettings(core),
      m_sending(core),
      m_rollouts(core),
      m_activity(core),
      m_software(core),
      m_compliance(core),
      m_scripts(core),
      m_accounts(core),
      m_me(core),
      m_accessKeys(core),
      m_newFleet(core, &m_me),
      m_certificates(core->client(), m_accounts.approvers()->work()),
      m_settings(core),
      m_confirm(core->client()),
      m_review(core),
      m_sessions(core)
{
    using C = QtFleetClient;
    using S = SessionController;
    C* client = core->client();
    const auto console = [this]
    {
        const RoleGate* gate = session()->gate();
        const QString why = !configured()           ? tr("Sign in to the fleet server first.")
                            : gate->may("operator") ? QString()
                                                    : gate->why("operator");
        return packager_ui::OutputModel::Console
        {
            { m_core->client()->server().toString(QUrl::StripTrailingSlash).toStdString(), m_core->client()->token() },
            why
        };
    };

    m_packager.output()->setConsole(console);
    connect(session(), &SessionController::changed, m_packager.output(), &packager_ui::OutputModel::refresh);
    const auto ask = [this](const QUrl& server, const QString& reason)
    {
        m_signIn.begin(server, QString::fromStdString(session()->lastUser()), reason, session()->store(),
                       session()->browser());
    };

    session()->setAsk(ask);
    const auto askToSend = [this](fleet::CommandAction action, const QString& product, const QString& version,
                                  const fleet::Packages* packages, const PushTarget& target)
    {
        m_sending.begin({ action, product, version, packages ? std::optional(*packages) : std::nullopt, target });
    };

    core->setAskToSend(askToSend);
    const auto askToApprove = [this](const ApprovalQuestion& question, ApprovalQuestion::Answer answer)
    {
        ApproveDesk* there =
            m_sessions.approving(); // asked from a session's window; the main one and the editor share theirs
        (there ? there : &m_approving)->ask(question, std::move(answer));
    };

    core->setAskToApprove(askToApprove);
    const auto open = [this](fleet::CommandAction kind, const QString& machine, const QString& name)
    {
        m_sessions.open(kind, machine, name);
    };

    core->setOpenSession(open);
    const auto askCompliance = [this](const SureQuestion& question, std::function<void()> yes)
    {
        m_sure.ask(question, std::move(yes));
    };

    m_compliance.setAsk(askCompliance);
    const auto askSavedRoot = [this](const SureQuestion& question, std::function<void()> yes)
    {
        m_sure.ask(question, std::move(yes));
    };

    m_savedRoot.setAsk(askSavedRoot);
    const auto askSettings = [this](const SureQuestion& question, std::function<void()> yes)
    {
        m_sure.ask(question, std::move(yes));
    };

    m_settings.setAsk(askSettings);
    const auto askSoftware = [this](const SureQuestion& question, std::function<void()> yes)
    {
        m_sure.ask(question, std::move(yes));
    };

    m_software.setAsk(askSoftware);
    const auto askAccounts = [this](const SureQuestion& question, std::function<void()> yes)
    {
        m_sure.ask(question, std::move(yes));
    };

    m_accounts.setAsk(askAccounts);
    const auto askCommands = [this](const SureQuestion& question, std::function<void()> yes)
    {
        m_sure.ask(question, std::move(yes));
    };

    m_rollouts.commands()->setAsk(askCommands);
    const auto askAccessKeys = [this](const SureQuestion& question, std::function<void()> yes)
    {
        m_sure.ask(question, std::move(yes));
    };

    m_accessKeys.setAsk(askAccessKeys);
    const auto askUnsent = [this](const SureQuestion& question, std::function<void()> yes)
    {
        m_sure.ask(question, std::move(yes));
    };

    session()->setAskUnsent(askUnsent);
    connect(&m_newFleet, &NewFleetDesk::machineWanted, this, &ConsoleDesk::addMachine);
    const auto show = [this]
    {
        m_me.begin();
    };

    session()->setAskAccount(show);
    const auto askOwed = [this](const std::string& owes)
    {
        m_me.settle(owes);
    };

    session()->setAskOwed(askOwed);
    const auto askJoining = [this](const SureQuestion& question, std::function<void()> yes)
    {
        m_sure.ask(question, std::move(yes));
    };

    m_joining.setAsk(askJoining);
    const auto askMachineSettings = [this](const SureQuestion& question, std::function<void()> yes)
    {
        m_sure.ask(question, std::move(yes));
    };

    m_machineSettings.setAsk(askMachineSettings);
    connect(&m_help, &HelpBoard::machineWanted, this, &ConsoleDesk::openMachine);
    const auto onAnswerWanted = [this](const QString& machine, const QString& title)
    {
        m_core->openPush(fleet::CommandAction::Message, {}, { machine });

        if (auto* form = qobject_cast<MessageForm*>(m_sending.form()); form && form->title().isEmpty())
        {
            form->setTitle(title);
        }
    };

    connect(&m_help, &HelpBoard::answerWanted, this, onAnswerWanted);
    const auto onAdminWanted = [this](const QString& machine, const QString& account, int minutes)
    {
        m_core->openPush(fleet::CommandAction::LocalAccount, {}, { machine });

        auto* form = qobject_cast<LocalAccountForm*>(m_sending.form());
        if (form && m_sending.target()->target().machines == std::vector<std::string>{ machine.toStdString() })
        {
            form->use( // not one that was open for others
                { fleet::AccountChange::Op::Admin, account.toStdString(), minutes });
        }
    };

    connect(core, &ConsoleCore::adminWanted, this, onAdminWanted);
    const auto onSettingWanted = [this](const QString& machine, const QString& path, const base::Json& value)
    {
        setPlace(Machines);
        setMachinesView(SettingsOfMachines);
        m_machineSettings.propose(machine, path, value);
        emit windowWanted();
    };

    connect(core, &ConsoleCore::settingWanted, this, onSettingWanted);
    const auto onMachinesWanted = [this](const QString& category, const QString& tag)
    {
        setMachinesView(AllMachines);
        m_machines.clearFilters();
        m_machines.setValue(category, tag);
        setPlace(Machines);
    };

    connect(m_software.sorting(), &SortingDesk::machinesWanted, this, onMachinesWanted);
    const auto onSmartGroupWanted = [this](const QString& id)
    {
        setMachinesView(AllMachines);
        m_machines.clearFilters();
        m_machines.setSmartGroup(id);
        setPlace(Machines);
    };

    connect(m_software.sorting(), &SortingDesk::smartGroupWanted, this, onSmartGroupWanted);
    const auto onPublishingWanted = [this]
    {
        m_settings.choose(QStringLiteral("publishing"));
        setPlace(Settings);
    };

    connect(m_software.catalog(), &CatalogDesk::publishingWanted, this, onPublishingWanted);
    connect(m_software.assigned(), &AssignDesk::machineWanted, this, &ConsoleDesk::openMachine);
    const auto askRun = [this](const ScriptDesk::Question& question, RunReview::Answer answer)
    {
        m_review.ask(question, std::move(answer));
    };

    core->scriptDesk()->setAskRun(askRun);
    connect(session(), &S::forgotten, &m_review, &RunReview::cancel);
    connect(&m_signIn, &SignInModel::signedIn, session(), &S::signedIn);
    const auto onTokenAccepted = [this](const QUrl& server, const QByteArray& token)
    {
        if (const QString why = m_core->connectWithToken(server, token); !why.isEmpty())
        {
            say({ why, Tone::Danger, About::Work });
        }
    };

    connect(&m_signIn, &SignInModel::tokenAccepted, this, onTokenAccepted);
    connect(session(), &S::changed, this, &ConsoleDesk::onSession);
    const auto onForgotten = [this]
    {
        m_machines.empty();
        m_joining.empty();
        m_machineSettings.empty();
        m_overview.put({}, {}, 0);
        m_overview.putDays({});
        m_alerts.empty();
        m_help.empty();
        m_activity.empty();
        m_software.empty();
        m_compliance.empty();
        m_scripts.empty();
        m_rollouts.schedules()->empty();
        m_accounts.empty();
        m_accessKeys.empty();
        m_confirm.close();
        say({});
    };

    connect(session(), &S::forgotten, this, onForgotten);
    const auto overview = [this, client]
    {
        const auto going = [desk = m_core->resultsDesk()](const QJsonValue& c)
        {
            return !c[u"expired"].toBool() && !ResultsDesk::looksComplete(c.toObject(), desk->targeted(c.toObject()));
        };

        const QJsonArray commands = client->commands();
        m_overview.put(client->machines(), client->fleet(), int(std::ranges::count_if(commands, going)));
        emit changed();
    };

    for (const auto signal : { &C::machinesChanged, &C::fleetChanged, &C::commandsChanged })
    {
        connect(client, signal, this, overview);
    }

    const auto onComplianceChanged = [this]
    {
        auto done = [this, self = QPointer(this)](const QJsonArray& days)
        {
            if (self)
            {
                m_overview.putDays(days);
            }
        };

        m_core->loadComplianceHistory({}, std::move(done));
    };

    connect(client, &C::complianceChanged, this, onComplianceChanged);
    connect(client, &C::connectionChanged, this, &ConsoleDesk::onConnection);
    connect(client, &C::liveChanged, this, &ConsoleDesk::changed);
    connect(core, &ConsoleCore::connecting, this, &ConsoleDesk::changed);
    const auto onNotice = [this](const QString& text, Tone tone)
    {
        say({ text, tone, About::Work });
    };

    connect(core, &ConsoleCore::notice, this, onNotice);
    connect(core, &ConsoleCore::answersExpected, this, &ConsoleDesk::offerResults);
    connect(m_machines.detail(), &MachineDetail::ruleWanted, this, &ConsoleDesk::openRule);
    connect(&m_compliance, &ComplianceDesk::machineWanted, this, &ConsoleDesk::openMachine);
    connect(m_accounts.approvers(), &ApproversDesk::machineWanted, this, &ConsoleDesk::openMachine);

    for (OutputFeed* feed :
         { m_scripts.feed(), m_rollouts.commands()->output()->feed(), m_rollouts.schedules()->feed() })
    {
        auto onFilesWanted = [this, feed]
        {
            m_files.askFor(*feed);
        };

        connect(feed, &OutputFeed::filesWanted, this, std::move(onFilesWanted));
    }

    auto onSaved = [core](const QString& path)
    {
        core->showNotice(tr("Saved to %1, readable only by you.").arg(path), Tone::Success);
    };

    connect(&m_files, &FilesDesk::saved, core, std::move(onSaved));
    connectCertificates();
    m_goodNews.setObjectName(QStringLiteral("goodNews"));
    m_goodNews.setSingleShot(true);
    m_goodNews.setInterval(15000);
    connect(&m_goodNews, &QTimer::timeout, this, &ConsoleDesk::dismiss);
    m_clock.setInterval(10000); // "Updated 2 min ago" ages by itself
    connect(&m_clock, &QTimer::timeout, this, &ConsoleDesk::changed);
    m_clock.start();
}

// Certificates that end: asked for again, named on the overview, and renewed by themselves only where a person keeps
// the root's key.
void ConsoleDesk::connectCertificates()
{
    ApprovalsDesk* approving = m_accounts.approvers()->work();
    const auto admin = [this]
    {
        return session()->gate()->may("admin");
    };

    m_certificates.setAdmin(admin);
    const auto file = [this]
    {
        return m_publishing ? m_publishing->workingCopy().toStdString() : std::string();
    };

    m_certificates.setPolicy(file);
    connect(&m_certificates, &CertificateKeeper::notificationRaised, m_core, &ConsoleCore::notificationRaised);
    auto onAsked = [this, approving]
    {
        if (session()->gate()->may("admin"))
        {
            approving->load();
        }
    };

    connect(&m_certificates, &CertificateKeeper::asked, this, std::move(onAsked));
    const auto onProblem = [this](const QString& why)
    {
        m_core->showNotice(why, Tone::Danger);
    };

    connect(&m_certificates, &CertificateKeeper::problem, this, onProblem);
    connect(&m_certificates, &CertificateKeeper::dueChanged, this, &ConsoleDesk::showEnding);
    connect(&m_newFleet, &NewFleetDesk::changed, &m_savedRoot, &SavedRoot::look);
    connect(&m_certificates, &CertificateKeeper::looked, &m_savedRoot, &SavedRoot::look);
    connect(m_accounts.approvers()->root(), &RootKeyForm::ringChanged, &m_savedRoot, &SavedRoot::look);
    auto onChanged = [this, approving]
    {
        m_core->serverAccount()->set(approving->approver().value(u"account").toString());
    };

    connect(approving, &ApprovalsDesk::changed, this, std::move(onChanged));
    const auto goOn = [this]
    {
        m_certificates.look(base::Time::now());
    };

    connect(m_core->fleetTrust(), &FleetTrust::changed, this, goOn);
    m_certificates.look(base::Time::now());
}

// Only while somebody is signed in: which fleet it is about is not known before.
void ConsoleDesk::showEnding()
{
    const auto now = base::Time::now();
    const auto& due = m_certificates.due();
    QStringList texts;

    if (session()->session())
    {
        for (const auto& d : due)
        {
            texts << d.text(now);
        }
    }

    m_overview.putWarnings(texts, !due.isEmpty() && due.first().urgent(now));
}

bool ConsoleDesk::admin() const
{
    return person() && !session()->ended() && session()->session()->may("admin");
}

QVariantList ConsoleDesk::firstSteps() const
{
    if (!configured() || m_overview.total() > 0 || !m_joining.whyNotCode().isEmpty())
    {
        return {};
    }

    const auto step = [](const char* key, const QString& text, bool done)
    {
        return QVariantMap
        {
            { QStringLiteral("key"), QLatin1String(key) },
            { QStringLiteral("text"), text },
            { QStringLiteral("done"), done }
        };
    };

    return
    {
        step("fleet", tr("Choose the fleet's root certificate"), keys::KnownFleet::shared().root().has_value()),
        step("keys", tr("Choose your approval key"), keys::KeyRing::shared().approver().has_value()),
        step("machine", tr("Add a machine"), false)
    };
}

void ConsoleDesk::takeStep(const QString& key)
{
    key == u"machine" ? addMachine() : openSettings(key);
}

void ConsoleDesk::openSettings(const QString& section)
{
    m_settings.choose(section);
    setPlace(Settings);
}

void ConsoleDesk::addMachine()
{
    setPlace(Machines);
    setMachinesView(JoiningMachines);
    m_joining.newCode();
}

void ConsoleDesk::setPlace(int place)
{
    if (place == m_place || place < 0 || place >= PlaceCount || (place == Accounts && !admin()))
    {
        return;
    }

    m_place = place;
    m_activity.setShown(place == Activity);
    m_scripts.setShown(place == Scripts);
    m_rollouts.setShown(place == Rollouts);
    m_accounts.setShown(place == Accounts);
    m_settings.setShown(place == Settings);
    tellShown();
    emit placeChanged();
    emit changed();
}

// Both are kept up to date on the whole page: the switch says how much waits there.
void ConsoleDesk::tellShown()
{
    m_joining.setShown(m_place == Machines);
    m_machineSettings.setShown(m_place == Machines);
}

void ConsoleDesk::setMachinesView(int view)
{
    if (view == m_machinesView || view < AllMachines || view > SettingsOfMachines)
    {
        return;
    }

    m_machinesView = view;
    emit placeChanged();
}

void ConsoleDesk::openMachineSettings()
{
    const QStringList chosen = m_machines.list()->chosen();

    if (chosen.size() != 1)
    {
        return;
    }

    m_machineSettings.open({ QStringLiteral("machine"), chosen.first() });
    setMachinesView(SettingsOfMachines);
    setPlace(Machines);
}

// Goes to the Software page to open it; closing it stays there. What was filled in is kept.
void ConsoleDesk::setAdding(bool on)
{
    if (on == adding())
    {
        return;
    }

    m_adding = on;

    if (on && m_place != Software)
    {
        return setPlace(Software);
    }

    emit placeChanged();
}

void ConsoleDesk::say(const Message& m)
{
    // What was still on its way when the session ended fails as well: that must not take the button to sign in away.
    if (session()->ended() && m_message.about == About::Session && m.about != About::Session && !m.text.isEmpty())
    {
        return;
    }

    m_message = m.text.isEmpty() ? Message() : m;

    if (m_message.tone == Tone::Success)
    {
        m_goodNews.start();
    }
    else
    {
        m_goodNews.stop();
    }

    emit messageChanged();
}

// Added to the notice that it was sent, if that is still what stands there.
void ConsoleDesk::offerResults(const QString& command)
{
    if (m_message.about != About::Work || m_message.tone != Tone::Success)
    {
        return;
    }

    m_message.command = command;
    emit messageChanged();
}

void ConsoleDesk::actOnMessage()
{
    if (m_message.about == About::Session)
    {
        return askToSignIn();
    }

    if (m_message.command.isEmpty())
    {
        return;
    }

    m_core->resultsDesk()->open({ m_message.command });
    dismiss();
}

std::pair<QString, Tone> ConsoleDesk::status() const
{
    const QtFleetClient* client = m_core->client();

    if (!configured())
    {
        return { tr("Not connected"), Tone::Neutral };
    }

    if (client->connected())
    {
        return { tr("Connected"), Tone::Success };
    }

    return client->problem().isEmpty() ? std::pair(tr("Connecting"), Tone::Neutral)
                                       : std::pair(tr("Offline"), Tone::Danger);
}

QString ConsoleDesk::line() const
{
    static const QHash<QString, QString> how
    {
        {
            "websocket",
            tr("a WebSocket")
        },
        {
            "sse",
            tr("server-sent events")
        },
        {
            "poll",
            tr("long polling")
        }
    };

    if (!m_core->client()->connected())
    {
        return m_core->client()->problem();
    }

    const QString by = how.value(m_core->client()->transport());
    return by.isEmpty() ? tr("Asks the server for changes every 15 seconds.")
                        : tr("The server says at once what changed, over %1.").arg(by);
}

QString ConsoleDesk::updated() const
{
    const QDateTime when = m_core->client()->updated();
    return configured() && when.isValid()
               ? tr("Updated %1").arg(MachinesModel::relativeTime(when, QDateTime::currentDateTimeUtc()).toLower())
               : QString();
}

// A lost connection stands until it is back; what else was said meanwhile is not taken away.
void ConsoleDesk::onConnection(bool ok, const QString& problem)
{
    if (ok && m_message.about == About::Connection)
    {
        say({});
    }

    if (!ok && configured() && !problem.isEmpty())
    {
        say({ problem, Tone::Danger, About::Connection });
    }

    emit changed();
}

void ConsoleDesk::onSession()
{
    const bool ended = session()->ended();
    const bool back = m_wasEnded && !ended;
    m_wasEnded = ended;

    if (ended)
    {
        say({ tr("Your session has ended. Sign in again to go on."), Tone::Warning, About::Session });
    }
    else if (back || m_message.about == About::Session)
    {
        say({}); // also what failed for want of a session
    }

    if (m_place == Accounts && !admin())
    {
        setPlace(Overview);
    }

    showEnding();
    emit changed();
}

void ConsoleDesk::setPublishing(Publishing* publishing)
{
    m_publishing = publishing;
    CatalogStore* store = m_software.catalog()->store();
    const auto news = [this, store]
    {
        m_overview.putConsole(store->approvedVersionOf("updraft-fleet"));
    }; // agent::OwnParts::kConsole

    connect(store, &CatalogStore::changed, this, news);
    store->setPublishing(publishing);
    m_settings.setPublishing(publishing);
}

void ConsoleDesk::setRolloutPlans(RolloutPlans* plans)
{
    const auto askPlan = [this](const rollout::Inventory& inv, const rollout::Plan& draft, PlanForm::Save save)
    {
        m_plan.ask(inv, draft, std::move(save));
    };

    const auto askApproval = [this](const ApprovalQuestion& question, ApprovalQuestion::Answer answer)
    {
        m_approving.ask(question, std::move(answer));
    };

    const auto askSure = [this](const SureQuestion& question, std::function<void()> yes)
    {
        m_sure.ask(question, std::move(yes));
    };

    plans->setAsk({ askPlan, askApproval, askSure });
    connect(plans, &RolloutPlans::notice, m_core, &ConsoleCore::showNotice);
    connect(plans, &RolloutPlans::notificationRaised, m_core, &ConsoleCore::notificationRaised);
    auto stage = [plans = QPointer(plans)](const rollout::Plan& plan, std::function<void()> saved)
    {
        if (plans)
        {
            plans->askCreateFrom(plan, std::move(saved));
        }
    };

    m_core->setStage(std::move(stage));
    auto planOf = [plans = QPointer(plans)](const QString& id) -> std::optional<rollout::Plan>
    {
        const RolloutView* view = plans ? plans->view(id) : nullptr;
        return view ? std::optional(view->plan) : std::nullopt;
    };

    m_core->resultsDesk()->setPlans(std::move(planOf));
    m_rollouts.staged()->setPlans(plans);
    m_packager.offerRollouts();
    auto onRolloutRequested = [this, plans](const QString& product, const QString& version)
    {
        if (!m_core->operatorOrSay())
        {
            return;
        }

        m_rollouts.setView(RolloutsDesk::Staged);
        setPlace(Rollouts);
        plans->askCreateFor(product, version);
    };

    connect(&m_packager, &packager_ui::PackagerDesk::rolloutRequested, plans, std::move(onRolloutRequested));
}

void ConsoleDesk::setInEditor(bool on)
{
    if (on == m_inEditor)
    {
        return;
    }

    m_inEditor = on;
    emit inEditorChanged();
}

void ConsoleDesk::newRollout()
{
    m_rollouts.setView(RolloutsDesk::Staged);
    setPlace(Rollouts);
    m_rollouts.staged()->create();
}

QVariantList ConsoleDesk::sharedResults()
{
    constexpr qsizetype kMost = 12; // a menu, not a history
    QVariantList out;

    for (const ResultsDesk::Shared& s : m_core->resultsDesk()->shared(m_machines.list()->chosen()))
    {
        if (out.size() < kMost)
        {
            out << QVariantMap
            {
                {
                    "command",
                    s.command
                },
                {
                    "title",
                    s.title
                }
            };
        }
    }

    return out;
}

void ConsoleDesk::showShared(const QString& command)
{
    m_core->resultsDesk()->open({ command }, m_machines.list()->chosen());
}

void ConsoleDesk::showPastScripts()
{
    const QStringList chosen = m_machines.list()->chosen();

    if (chosen.size() != 1)
    {
        return;
    }

    m_scripts.showMachine(chosen.first());
    setPlace(Scripts);
}

void ConsoleDesk::openMachine(const QString& id)
{
    setMachinesView(AllMachines);
    m_machines.open(id);
    setPlace(Machines);
}

void ConsoleDesk::openRule(const QString& id)
{
    m_compliance.setSearch({});
    m_compliance.choose(id);
    setPlace(Compliance);
}

void ConsoleDesk::showCommands()
{
    m_rollouts.setView(RolloutsDesk::Commands);
    setPlace(Rollouts);
}

void ConsoleDesk::showMachines(const QString& status)
{
    setMachinesView(AllMachines);
    m_machines.showOnly(status);
    setPlace(Machines);
}

QString ConsoleDesk::signInWords() const
{
    switch (m_place)
    {
    case Software:
        return tr("Sign in to see your software.");
    case Rollouts:
        return tr("Sign in to see your rollouts.");
    case Scripts:
        return tr("Sign in to see your scripts.");
    case Compliance:
        return tr("Sign in to see your rules.");
    case Machines:
        return tr("Sign in to see your machines.");
    default:
        return tr("Sign in to see your fleet.");
    }
}

void ConsoleDesk::handleAction(const QString& action)
{
    static const QHash<QString, int> places
    {
        {
            "page:overview",
            Overview
        },
        {
            "page:machines",
            Machines
        },
        {
            "page:software",
            Software
        },
        {
            "page:rollouts",
            Rollouts
        },
        {
            "page:scripts",
            Scripts
        },
        {
            "page:compliance",
            Compliance
        },
        {
            "page:activity",
            Activity
        },
        {
            "page:settings",
            Settings
        },
        {
            "page:accounts",
            Accounts
        }
    };

    if (action.startsWith(u"results:"))
    {
        m_core->resultsDesk()->open({ action.mid(8) });
    }
    else if (action == u"attention")
    {
        showMachines(QLatin1String(MachinesDesk::kAttention));
    }
    else if (places.contains(action))
    {
        setPlace(places.value(action));
    }
}

void ConsoleDesk::saveView(QSettings& to) const
{
    to.setValue("console/place", m_place);
    to.setValue("machines/view", m_machinesView);
    to.setValue("user", QString::fromStdString(session()->lastUser()));
    m_machines.saveView(to);
    m_software.saveView(to);
    m_sending.saveView(to);
    to.setValue("rollouts/view", m_rollouts.view());
    to.setValue("scripts/kind", m_scripts.kind());
    to.setValue("compliance/view", m_compliance.view());
    to.setValue("activity/view", m_activity.view());
}

void ConsoleDesk::restoreView(const QSettings& from)
{
    session()->setLastUser(from.value("user").toString().toStdString());
    m_machines.restoreView(from);
    setMachinesView(from.value("machines/view").toInt());
    m_software.restoreView(from);
    m_sending.restoreView(from);
    m_rollouts.setView(from.value("rollouts/view", m_rollouts.view()).toInt());
    m_scripts.setKind(from.value("scripts/kind", m_scripts.kind()).toInt());
    m_compliance.setView(from.value("compliance/view", m_compliance.view()).toInt());
    m_activity.setView(from.value("activity/view", m_activity.view()).toInt());
    setPlace(from.value("console/place").toInt()); // not Accounts: nobody is signed in yet
}

} // namespace updraft::fleet_ui
