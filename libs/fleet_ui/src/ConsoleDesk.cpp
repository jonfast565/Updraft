#include "updraft/fleet_ui/ConsoleDesk.h"

#include "updraft/console_core/ConsoleCore.h"

#include "updraft/console_core/CommandSender.h"
#include "updraft/console_core/Publishing.h"
#include "updraft/console_core/ResultsDesk.h"
#include "updraft/console_core/RolloutView.h"
#include "updraft/console_core/ScriptDesk.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/SessionController.h"

#include "console/CertificateLinks.h"
#include "console/NoticeLine.h"
#include "console/PageLinks.h"
#include "console/PageQuestions.h"
#include "console/PlaceNames.h"
#include "console/ServerStanding.h"
#include "console/SetupGuide.h"

namespace updraft::fleet_ui
{

using ui_style::Tone;

ConsoleDesk::ConsoleDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_notice(std::make_unique<NoticeLine>(*this)),
      m_guide(std::make_unique<SetupGuide>(*this)),
      m_questions(std::make_unique<PageQuestions>(*this)),
      m_links(std::make_unique<PageLinks>(*this)),
      m_ending(std::make_unique<CertificateLinks>(*this)),
      m_signIn(core->client(), core->session()->store(), core->session()->browser()),
      m_servers(core->client()),
      m_alerts(core),
      m_help(core),
      m_machines(core),
      m_joining(core),
      m_machineSettings(core),
      m_sending(core),
      m_rollouts(core),
      m_transfers(core),
      m_activity(core),
      m_software(core),
      m_compliance(core),
      m_scripts(core),
      m_accounts(core),
      m_me(core),
      m_accessKeys(core),
      m_keys(core, &m_savedRoot, &m_accessKeys, &m_joining),
      m_newFleet(core, &m_me),
      m_certificates(core->client(), m_keys.approvers()->work()),
      m_settings(core),
      m_confirm(core->client()),
      m_review(core),
      m_sessions(core)
{
    m_questions->link();
    m_links->link();
    connectSession();
    connectNotices();
    m_ending->link();

    const auto lookAtSteps = [this]
    {
        m_guide->look();
    };

    const auto askForSteps = [this]
    {
        m_guide->ask();
    };

    connect(this, &ConsoleDesk::changed, this, lookAtSteps);
    connect(m_keys.approvers()->work(), &ApprovalsDesk::changed, this, lookAtSteps);
    connect(m_core->client(), &QtFleetClient::connectionChanged, this, askForSteps);
    connect(m_software.catalog()->store(), &CatalogStore::changed, this, lookAtSteps);
    m_clock.setInterval(10000); // "Updated 2 min ago" ages by itself
    connect(&m_clock, &QTimer::timeout, this, &ConsoleDesk::changed);
    m_clock.start();
}

void ConsoleDesk::setRolloutPlans(RolloutPlans* plans)
{
    m_questions->link(plans);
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

void ConsoleDesk::handleAction(const QString& action)
{
    if (action.startsWith(u"results:"))
    {
        m_core->resultsDesk()->open({ action.mid(8) });
    }
    else if (action == u"attention")
    {
        showMachines(QLatin1String(MachinesDesk::kAttention));
    }
    else if (const int place = PlaceNames::ofAction(action); place >= 0)
    {
        setPlace(place);
    }
}

void ConsoleDesk::connectSession()
{
    const auto askRun = [this](const ScriptDesk::Question& question, RunReview::Answer answer)
    {
        m_review.ask(question, std::move(answer));
    };

    m_core->scriptDesk()->setAskRun(askRun);
    connect(session(), &SessionController::forgotten, &m_review, &RunReview::cancel);
    connect(&m_signIn, &SignInModel::signedIn, session(), &SessionController::signedIn);

    const auto onRemoved = [this](const QUrl& server)
    {
        session()->forget(server);
    };

    connect(&m_servers, &ServersDesk::picked, session(), &SessionController::goTo);

    FoundServers* nearby = m_servers.nearby();

    const auto onMoved = [this]
    {
        m_core->client()->refresh();
        m_signIn.lookAgain();
    };

    connect(nearby, &FoundServers::moved, this, onMoved);
    connect(&m_signIn, &SignInModel::silent, nearby, &FoundServers::seek);
    connect(&m_servers, &ServersDesk::removed, this, onRemoved);
    connect(&m_servers, &ServersDesk::changed, this, &ConsoleDesk::changed); // a name of the one in use
    connect(session(), &SessionController::changed, this, &ConsoleDesk::onSession);
    connect(session(), &SessionController::forgotten, this, &ConsoleDesk::onForgotten);
}

void ConsoleDesk::onForgotten()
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
    m_transfers.empty();
    m_accounts.empty();
    m_accessKeys.empty();
    m_keys.empty();
    m_confirm.close();
    m_notice->say({});
}

void ConsoleDesk::connectNotices()
{
    const auto onNotice = [this](const QString& text, Tone tone)
    {
        m_notice->say({ text, tone, NoticeLine::About::Work });
    };

    connect(m_core, &ConsoleCore::notice, this, onNotice);

    const auto onAnswersExpected = [this](const QString& command)
    {
        m_notice->offerResults(command);
    };

    connect(m_core->sender(), &CommandSender::answersExpected, this, onAnswersExpected);

    const auto onConnection = [this](bool ok, const QString& problem)
    {
        m_notice->connection(ok, problem);
    };

    connect(m_core->client(), &QtFleetClient::connectionChanged, this, onConnection);
    connect(m_machines.detail(), &MachineDetail::ruleWanted, this, &ConsoleDesk::openRule);
    connect(&m_compliance, &ComplianceDesk::machineWanted, this, &ConsoleDesk::openMachine);
    connect(m_keys.approvers(), &ApproversDesk::machineWanted, this, &ConsoleDesk::openMachine);
}

bool ConsoleDesk::admin() const
{
    return person() && !session()->ended() && session()->session()->may("admin");
}

void ConsoleDesk::takeStep(const QString& key)
{
    const QString step = m_steps.first(key);
    if (step == u"machine")
    {
        addMachine();
    }
    else if (step == u"factor")
    {
        showAccount();
    }
    else if (step == u"server")
    {
        openKey(QStringLiteral("fleet"));
    }
    else if (step == u"package")
    {
        m_software.setView(SoftwareDesk::Catalogue);
        setPlace(Software);
    }
    else
    {
        openKey(step == u"fleet" ? QStringLiteral("main") : QStringLiteral("mine"));
    }
}

void ConsoleDesk::openSettings(const QString& section)
{
    m_settings.choose(section);
    setPlace(Settings);
}

void ConsoleDesk::openKey(const QString& key)
{
    m_keys.choose(key);
    setPlace(Keys);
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
    m_transfers.setShown(place == Transfers);
    m_accounts.setShown(place == Accounts);
    m_settings.setShown(place == Settings);
    m_keys.setShown(place == Keys);
    tellShown();
    m_guide->ask();
    emit placeChanged();
    emit changed();
}

// Both are kept up to date on the whole page: the switch says how much waits there, and so does the page Keys.
void ConsoleDesk::tellShown()
{
    m_joining.setShown(m_place == Machines || m_place == Keys);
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

void ConsoleDesk::onSession()
{
    const bool ended = session()->ended();
    const bool back = m_wasEnded && !ended;

    m_wasEnded = ended;

    if (ended)
    {
        m_notice->say(
            { tr("Your session has ended. Sign in again to go on."), Tone::Warning, NoticeLine::About::Session });
    }
    else if (back || m_notice->message().about == NoticeLine::About::Session)
    {
        m_notice->say({}); // also what failed for want of a session
    }

    if (m_place == Accounts && !admin())
    {
        setPlace(Overview);
    }

    m_ending->showEnding();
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

    const auto inLibrary = [this](const QString& product)
    {
        return m_software.catalog()->library()->versions(product);
    };

    m_plan.setLibrary(inLibrary);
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
    to.setValue("console/steps-hidden", m_guide->hidden());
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
    m_guide->setHidden(from.value("console/steps-hidden").toStringList());
    setPlace(from.value("console/place").toInt()); // not Accounts: nobody is signed in yet
}

bool ConsoleDesk::configured() const
{
    return m_core->client()->configured() && !session()->ended();
}

QString ConsoleDesk::server() const
{
    return KnownServers::nameOf(m_core->client()->server());
}

void ConsoleDesk::refresh()
{
    m_core->client()->refresh();
}

void ConsoleDesk::send()
{
    m_core->openPush(fleet::CommandAction::Install, {});
}

SessionController* ConsoleDesk::session() const
{
    return m_core->session();
}

ConsoleDesk::~ConsoleDesk() = default;

Publishing* ConsoleDesk::publishing() const
{
    return m_publishing;
}

QString ConsoleDesk::connection() const
{
    return ServerStanding(*this).status().first;
}

int ConsoleDesk::connectionTone() const
{
    return int(ServerStanding(*this).status().second);
}

QString ConsoleDesk::line() const
{
    return ServerStanding(*this).line();
}

QString ConsoleDesk::updated() const
{
    return ServerStanding(*this).updated();
}

QString ConsoleDesk::message() const
{
    return m_notice->message().text;
}

int ConsoleDesk::messageTone() const
{
    return int(m_notice->message().tone);
}

QString ConsoleDesk::messageAction() const
{
    return m_notice->action();
}

void ConsoleDesk::dismiss()
{
    m_notice->say({});
}

void ConsoleDesk::actOnMessage()
{
    m_notice->act();
}

void ConsoleDesk::hideSteps(bool on)
{
    m_guide->hide(on);
}

QString ConsoleDesk::helpPage()
{
    return PlaceNames::helpPage(*this);
}

QString ConsoleDesk::signInWords() const
{
    return PlaceNames::signInWords(m_place);
}

} // namespace updraft::fleet_ui
