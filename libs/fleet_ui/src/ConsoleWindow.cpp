#include "updraft/qt_convert/QtJson.h"
#include "updraft/base/Fs.h"
#include "updraft/results/FleetCsv.h"
#include "updraft/fleet_ui/ConsoleWindow.h"
#include "updraft/keys/SigningKey.h"
#include "updraft/fleet_ui/PushController.h"
#include "updraft/fleet_ui/WorkControls.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/base/Time.h"
#include "updraft/fleet_ui/RemovedText.h"
#include "updraft/ui_style/NotificationPrefs.h"
#include "updraft/ui_style/Theme.h"

#include "updraft/fleet_ui/DialogParts.h"
#include "updraft/fleet_ui/ExceptionDialog.h"
#include "updraft/fleet_ui/MachineAboutDialog.h"
#include "updraft/fleet_ui/RuleEditorDialog.h"

#include <QFileDialog>
#include <QAction>
#include <QClipboard>
#include <QEvent>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QMenu>
#include <QFileDialog>
#include <QMessageBox>
#include <QHBoxLayout>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

using ui_style::Glyph;
using ui_style::Tone;

ConsoleWindow::ConsoleWindow(QtFleetClient *client, QWidget *parent) : ConsoleWindow(new ConsoleCore(client), parent) { m_core->setParent(this); }

ConsoleWindow::ConsoleWindow(ConsoleCore *core, QWidget *parent)
    : QMainWindow(parent), m_core(core), m_client(core->client()), m_sidebar(new QListWidget), m_pages(new QStackedWidget), m_overviewHost(new QStackedWidget),
      m_overview(new OverviewPage), m_machines(new MachinesPage), m_settings(new SettingsPage), m_software(new SoftwarePage), m_rollouts(new RolloutsPage), m_scripts(new ScriptsPage), m_trustPanel(new TrustPanel(core->fleetTrust())), m_compliance(new CompliancePage), m_activity(new ActivityPage), m_packager(new packager_ui::PackagerView), m_session(core->session()), m_accountButton(new AccountButton(core->session(), core->client())), m_signingDesk(new SigningDesk(m_client, this)), m_certificates(new CertificateKeeper(m_client, m_signingDesk, this)), m_accounts(new AccountsPage(m_client, m_signingDesk)),
      m_joinDesk(core->joinDesk()), m_joining(new JoiningPanel(m_joinDesk)), m_machineSettings(new FleetSettingsPanel(new FleetSettings(m_client, this), [this](const QString &id) { return m_joinDesk->nameOf(id); })), m_signInAgain(new QPushButton(QStringLiteral("Sign in"))),
      m_notConnected(new ui_style::EmptyState(Glyph::Computer, QStringLiteral("Connect to a fleet server"),
                                    QStringLiteral("Sign in to see your machines."), QStringLiteral("Sign in…"))),
      m_banner(new QLabel), m_pill(new QLabel), m_server(new QLabel), m_bannerFrame(new QFrame), m_pillFrame(new QFrame), m_refresh(new QToolButton)
{
    m_core->host()->setWidget(this);
    setWindowTitle(QStringLiteral("Updraft Fleet"));
    resize(1240, 760);
    auto *central = new QWidget;
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(12);

    auto *mark = new QLabel;
    mark->setPixmap(ui_style::brandMark(32, devicePixelRatioF()));
    mark->setFixedSize(32, 32);
    auto *title = new QLabel(QStringLiteral("<b>Updraft Fleet</b>"));
    m_server->setProperty("muted", true);
    auto *titles = new QVBoxLayout;
    titles->setSpacing(0);
    titles->addWidget(title);
    titles->addWidget(m_server);
    m_refresh->setIcon(ui_style::icon(Glyph::Refresh));
    m_refresh->setToolTip(QStringLiteral("Refresh now"));
    m_refresh->setAccessibleName(QStringLiteral("Refresh"));
    m_pill->setAccessibleName(QStringLiteral("Connection status"));
    auto *head = new QHBoxLayout;
    head->setSpacing(10);
    head->addWidget(mark);
    head->addLayout(titles);
    head->addStretch(1);
    m_pillFrame->setObjectName(QStringLiteral("chip"));
    auto *pillLayout = new QHBoxLayout(m_pillFrame);
    pillLayout->setContentsMargins(10, 2, 10, 2);
    pillLayout->addWidget(m_pill);
    head->addWidget(m_accountButton);
    head->addWidget(m_pillFrame);
    head->addWidget(m_refresh);
    root->addLayout(head);

    m_bannerFrame->setObjectName(QStringLiteral("callout"));
    auto *bannerLayout = new QHBoxLayout(m_bannerFrame);
    bannerLayout->setContentsMargins(12, 8, 12, 8);
    m_banner->setWordWrap(true);
    bannerLayout->addWidget(m_banner, 1);
    bannerLayout->addWidget(m_signInAgain);
    m_signInAgain->hide();
    m_bannerFrame->hide();
    root->addWidget(m_bannerFrame);

    buildSidebar();
    m_overviewHost->addWidget(m_notConnected);
    m_overviewHost->addWidget(m_overview);
    m_pages->addWidget(m_overviewHost);
    m_machineTabs->addTab(m_machines, QStringLiteral("Machines"));
    m_machineTabs->addTab(m_joining, QStringLiteral("Joining"));
    m_machineTabs->addTab(m_machineSettings, QStringLiteral("Settings"));
    m_machineTabs->setDocumentMode(true);
    m_pages->addWidget(m_machineTabs);
    m_pages->addWidget(m_software);
    m_pages->addWidget(m_rollouts);
    m_pages->addWidget(m_scripts);
    m_pages->addWidget(m_compliance);
    m_pages->addWidget(m_activity);
    m_pages->addWidget(packagerPage());
    m_pages->addWidget(m_settings);
    m_pages->addWidget(m_accounts);
    auto *body = new QHBoxLayout;
    body->setSpacing(14);
    body->addWidget(m_sidebar);
    body->addWidget(m_pages, 1);
    root->addLayout(body, 1);
    setCentralWidget(central);

    // Keyboard: ⌘1…⌘9 and ⌘0 jump to a section, ⌘R refreshes, ⌘F searches machines.
    for (int i = 0; i < PageCount; ++i) {
        auto *a = new QAction(m_sidebar->item(i)->text(), this);
        a->setShortcut(QKeySequence(QStringLiteral("Ctrl+%1").arg((i + 1) % 10)));
        connect(a, &QAction::triggered, this, [this, i] { showPage(Page(i)); });
        addAction(a);
    }
    auto *refresh = new QAction(QStringLiteral("Refresh"), this);
    refresh->setShortcut(QKeySequence::Refresh);
    connect(refresh, &QAction::triggered, m_client, &QtFleetClient::refresh);
    addAction(refresh);
    auto *find = new QAction(QStringLiteral("Search machines"), this);
    find->setShortcut(QKeySequence::Find);
    connect(find, &QAction::triggered, this, [this] { showPage(MachinesIdx); m_machines->search()->setFocus(); m_machines->search()->selectAll(); });
    addAction(find);
    applyStyle();
    connectClient();
    connectSession();
    onConnection(false, {});
    m_overviewHost->setCurrentWidget(m_notConnected);
    showPage(m_client->configured() ? OverviewIdx : SettingsIdx);
}

QWidget *ConsoleWindow::placeholder(Glyph glyph, const QString &title, const QString &text)
{
    return new ui_style::EmptyState(glyph, title, text);
}

void ConsoleWindow::buildSidebar()
{
    struct Item { const char *name; Glyph glyph; };
    static const Item items[] = {{"Overview", Glyph::Overview}, {"Machines", Glyph::Computer}, {"Software", Glyph::Package}, {"Rollouts", Glyph::Rollout}, {"Scripts", Glyph::Details},
                                 {"Compliance", Glyph::Shield}, {"Activity", Glyph::Activity}, {"Packager", Glyph::Folder}, {"Settings", Glyph::Settings}, {"Accounts", Glyph::Details}};
    for (const Item &i : items) m_sidebar->addItem(new QListWidgetItem(ui_style::icon(i.glyph), QString::fromLatin1(i.name)));
    m_sidebar->setFixedWidth(150);
    m_sidebar->setFrameShape(QFrame::NoFrame);
    m_sidebar->setIconSize(QSize(18, 18));
    m_sidebar->setAccessibleName(QStringLiteral("Sections"));
    m_sidebar->setFocusPolicy(Qt::StrongFocus);
    connect(m_sidebar, &QListWidget::currentRowChanged, m_pages, &QStackedWidget::setCurrentIndex);
}

void ConsoleWindow::restoreView(const QSettings &from)
{
    if (from.contains("window/geometry")) restoreGeometry(from.value("window/geometry").toByteArray());
    const int page = from.value("window/page", int(OverviewIdx)).toInt();
    m_startPage = page >= 0 && page < PageCount && page != AccountsIdx ? Page(page) : OverviewIdx;   // Accounts is there only for an admin who is signed in
    m_session->setLastUser(from.value("user").toString().toStdString());
    m_machines->restoreView(from);
}

void ConsoleWindow::saveView(QSettings &to) const
{
    to.setValue("window/geometry", saveGeometry());
    to.setValue("window/page", int(m_client->connected() ? currentPage() : m_startPage));   // not the Settings page one is sent to for want of a server
    to.setValue("user", QString::fromStdString(m_session->lastUser()));
    m_machines->saveView(to);
}

void ConsoleWindow::showPage(Page page)
{
    if (page == MachinesIdx) m_machineTabs->setCurrentWidget(m_machines);
    m_sidebar->setCurrentRow(int(page));
}

// Which machines joined, and what the fleet sets on them: two more tabs beside the machines.
void ConsoleWindow::connectJoining()
{
    connect(m_joinDesk, &JoinDesk::changed, this, [this] {
        QHash<QString, QString> standings;
        for (const auto &m : m_joinDesk->machines()) standings.insert(QString::fromStdString(m.machine), JoinDesk::standing(m));
        m_machines->setStandings(std::move(standings));
        offerSettingsPlaces();
    });
    connect(m_client, &QtFleetClient::machinesChanged, this, &ConsoleWindow::offerSettingsPlaces);
    connect(m_machines, &MachinesPage::settingsRequested, this, [this](const QString &id) {
        m_machineTabs->setCurrentWidget(m_machineSettings);
        m_machineSettings->open({QStringLiteral("machine"), id});
    });
}

void ConsoleWindow::offerSettingsPlaces()
{
    QStringList groups, machines;
    for (const QJsonValue &v : m_client->machines()) {
        const QJsonObject m = v.toObject();
        machines << m.value(u"id").toString();
        for (const QJsonValue &g : m.value(u"host_groups").toArray()) groups << g.toString();
    }
    for (const auto &m : m_joinDesk->machines()) machines << QString::fromStdString(m.machine);
    for (QStringList *l : {&groups, &machines}) { l->removeDuplicates(); l->sort(); }
    m_machineSettings->offer(groups, machines);
}

void ConsoleWindow::connectClient()
{
    using C = QtFleetClient;
    connect(m_client, &C::machinesChanged, this, [this] { m_machines->setMachines(m_client->machines()); m_scripts->setMachines(m_client->machines()); refreshOverview(); findMachines(m_machines->condition()); });
    connect(m_client, &C::fleetChanged, this, [this] { refreshOverview(); });
    connect(m_client, &C::commandsChanged, this, [this] { refreshOverview(); });
    connect(m_client, &C::connectionChanged, this, &ConsoleWindow::onConnection);
    connect(m_client, &C::liveChanged, this, &ConsoleWindow::describeLine);
    connect(m_refresh, &QToolButton::clicked, m_client, &C::refresh);
    connect(m_notConnected->button(), &QPushButton::clicked, this, [this] { m_session->askToSignIn(); });
    connect(m_software, &SoftwarePage::pushRequested, this, [this](const QString &p, const QString &version) { openPush(fleet::CommandAction::Install, p, {}, nullptr, version); });
    connect(m_rollouts, &RolloutsPage::pushRequested, this, [this] { openPush(fleet::CommandAction::Install, {}); });
    connect(m_rollouts, &RolloutsPage::rollbackRequested, this, [this](const QString &p, const QString &command) {
        const PushTarget t = targetOf(command);
        openPush(fleet::CommandAction::Rollback, p, {}, nullptr, {}, &t);
    });
    m_scriptWatcher = new ScriptOutputWatcher(m_client, m_rollouts->scriptView(), this);
    connect(m_rollouts, &RolloutsPage::scriptSelected, m_scriptWatcher, &ScriptOutputWatcher::watch);
    m_jobsWatcher = new JobsWatcher(m_client, m_scripts->view(), &m_core->signedScripts(), this);
    connect(m_scripts, &ScriptsPage::machineFilterChanged, m_jobsWatcher, &JobsWatcher::setMachine);
    connect(m_pages, &QStackedWidget::currentChanged, this, [this](int i) { m_jobsWatcher->setActive(i == ScriptsIdx); });
    auto *recordWatcher = new ServerRecordWatcher(m_client, m_activity->record(), this);
    connect(m_activity, &ActivityPage::recordShown, recordWatcher, &ServerRecordWatcher::setActive);
    connect(m_machines, &MachinesPage::scriptsRequested, this, [this](const QString &id) { showPage(ScriptsIdx); m_scripts->showMachine(id); });
    connect(m_machines, &MachinesPage::desktopRequested, this, &ConsoleWindow::openDesktop);
    connect(m_machines, &MachinesPage::terminalRequested, this, &ConsoleWindow::openTerminal);
    connect(m_client, &C::complianceChanged, this, [this] { m_compliance->setData(m_client->compliance()); loadHistory({}); });
    connect(m_core, &ConsoleCore::rulesChanged, this, [this] { m_compliance->setRules(m_core->rules()); });
    connect(m_core, &ConsoleCore::notice, this, &ConsoleWindow::showNotice);
    connect(m_core, &ConsoleCore::logged, this, [this](const QString &text, Tone tone) { m_activity->add(text, tone); });
    connect(m_core, &ConsoleCore::notificationRaised, this, &ConsoleWindow::notificationRaised);
    connect(m_core, &ConsoleCore::statusChanged, this, &ConsoleWindow::statusChanged);
    connect(m_core, &ConsoleCore::serverChosen, this, &ConsoleWindow::serverChosen);
    connect(m_core, &ConsoleCore::machinesTouched, this, [this] { if (const QString id = m_machines->currentId(); !id.isEmpty()) showDetail(id); });
    connect(m_compliance, &CompliancePage::historyRequested, this, &ConsoleWindow::loadHistory);
    connect(m_compliance, &CompliancePage::addRequested, this, [this] { editRule({}); });
    connect(m_compliance, &CompliancePage::editRequested, this, &ConsoleWindow::editRule);
    connect(m_compliance, &CompliancePage::deleteRequested, this, [this](const QString &id) {
        if (QMessageBox::question(this, QStringLiteral("Delete rule"), QStringLiteral("Delete the rule “%1”? Machines are no longer checked against it.").arg(id)) == QMessageBox::Yes)
            saveRules(CompliancePage::withoutRule(m_core->rules(), id));
    });
    connect(m_compliance, &CompliancePage::copyRequested, this, [this] {
        QGuiApplication::clipboard()->setText(QString::fromUtf8(QJsonDocument(QJsonObject{{"rules", m_core->rules()}}).toJson(QJsonDocument::Indented)));
        showNotice(QStringLiteral("Copied the rules as JSON."), Tone::Success);
    });
    connect(m_compliance, &CompliancePage::fixRequested, this, [this](const QStringList &ids) { openPush(fleet::CommandAction::Install, {}, ids); });
    connect(m_compliance, &CompliancePage::exceptRequested, this, &ConsoleWindow::except);
    connect(m_compliance, &CompliancePage::endExceptionRequested, this, &ConsoleWindow::endException);
    connect(m_compliance, &CompliancePage::runFixRequested, m_core, &ConsoleCore::runFix);
    connect(m_machines, &MachinesPage::detailRequested, this, &ConsoleWindow::showDetail);
    connect(m_machines, &MachinesPage::conditionChanged, this, &ConsoleWindow::findMachines);
    connect(m_machines, &MachinesPage::exportRequested, this, [this] { askExport(QStringLiteral("machines.csv"), results::FleetCsv::machines(QtJson::fromQt(m_machines->shown()))); });
    connect(m_compliance, &CompliancePage::exportRequested, this, [this] { askExport(QStringLiteral("compliance.csv"), results::FleetCsv::compliance(QtJson::fromQt(m_client->compliance().value(u"rules")))); });
    connect(m_machines, &MachinesPage::forgetRequested, this, &ConsoleWindow::forget);
    connect(m_machines, &MachinesPage::wakeRequested, m_core, &ConsoleCore::askHowToWake);
    connect(m_machines, &MachinesPage::aboutRequested, this, &ConsoleWindow::editAbout);
    connect(m_machines, &MachinesPage::pushRequested, this, [this](const QStringList &ids) { openPush(fleet::CommandAction::Install, {}, ids); });
    connect(m_scripts->view(), &JobsView::controlRequested, m_core, &ConsoleCore::controlJobs);
    connect(m_machines, &MachinesPage::vmPictureRequested, m_core, &ConsoleCore::requestPicture);
    connect(m_machines, &MachinesPage::vmOpRequested, m_core, &ConsoleCore::vmOp);
    connectKeys();
    m_installWatcher = new InstallLogWatcher(m_client, m_machines->installLogs(), this);
    connect(m_machines, &MachinesPage::detailRequested, m_installWatcher, &InstallLogWatcher::watch);
    connect(m_machines, &MachinesPage::selectionChanged, this, [this](const QStringList &ids) { if (ids.size() != 1) m_installWatcher->watch({}); });
    connectDesks();
    connect(m_overview, &OverviewPage::machineRequested, this, [this](const QString &id) { showPage(MachinesIdx); m_machines->selectMachine(id); });
}

void ConsoleWindow::connectKeys()
{
    m_savedKeys = new SavedKeysPanel;
    m_settings->addSection(QStringLiteral("Fleet"), m_trustPanel);
    m_settings->addSection(QStringLiteral("Your signing keys"), m_savedKeys);
    connect(m_savedKeys, &SavedKeysPanel::changed, this, [this] { m_core->privateScripts()->savedKeysChanged(); });
    m_publishing = new Publishing(this);
    m_publishingPanel = new PublishingPanel(m_publishing);
    m_settings->addSection(QStringLiteral("Publishing"), m_publishingPanel);
    connect(m_publishing, &Publishing::trustSeen, m_core->fleetTrust(), &FleetTrust::refresh);
    connect(m_signingDesk, &SigningDesk::trustTaken, m_core->fleetTrust(), &FleetTrust::refresh);
    connectCertificates();
    connectJoining();
    PendingWatcher *waiting = m_core->pending();
    connect(m_rollouts->pending(), &PendingPanel::reviewRequested, waiting, &PendingWatcher::review);
    connect(waiting, &PendingWatcher::changed, this, [this, waiting] { m_rollouts->pending()->setWaiting(waiting->waiting(), waiting->unreadable(), waiting->trust().file().has_value()); });
    connect(m_core->fleetTrust(), &FleetTrust::changed, this, &ConsoleWindow::trustChanged);
    connect(m_core->fleetTrust(), &FleetTrust::keySwitched, m_savedKeys, &SavedKeysPanel::refresh);
    trustChanged();
}

// Certificates that end, and whether this fleet server signs for people: then rollouts go through it.
void ConsoleWindow::connectCertificates()
{
    m_certificates->setAdmin([this] { return m_session->gate()->may("admin"); });
    m_certificates->setPolicy([this] { return m_publishing->workingCopy().toStdString(); });
    connect(m_certificates, &CertificateKeeper::notificationRaised, this, &ConsoleWindow::notificationRaised);
    connect(m_certificates, &CertificateKeeper::asked, this, [this] { if (m_session->gate()->may("admin")) m_signingDesk->load(); });
    connect(m_certificates, &CertificateKeeper::problem, this, [this](const QString &why) { showNotice(why, Tone::Danger); });
    connect(m_certificates, &CertificateKeeper::dueChanged, this, [this] {
        const auto now = base::Time::now();
        QStringList texts;
        for (const auto &d : m_certificates->due()) texts << d.text(now);
        m_overview->setWarnings(texts, !m_certificates->due().isEmpty() && m_certificates->due().first().urgent(now));
    });
    connect(m_client, &QtFleetClient::connectionChanged, this, [this](bool ok) { if (ok) askWhetherItSigns(); });
    connect(m_signingDesk, &SigningDesk::changed, this, [this] { m_serverAccount = m_signingDesk->signer().value(u"account").toString(); choosePlace(); });
}

void ConsoleWindow::askWhetherItSigns()
{
    m_client->request("GET", QStringLiteral("/admin/signer"), {}, [this, self = QPointer(this)](int status, const QJsonObject &body) {
        if (!self || status != 200) return;
        m_serverAccount = body.value(u"signer").toObject().value(u"account").toString();
        choosePlace();
    });
}

// One whose certificate is on its way counts as well; one that was told to sign nothing does not.
void ConsoleWindow::choosePlace()
{
    const auto &file = m_core->fleetTrust()->trust().file();
    const Account *a = file ? file->find(m_serverAccount.toStdString()) : nullptr;
    m_publishing->setServer(m_client->server().toString(), !m_serverAccount.isEmpty() && (!a || a->allows(Right::kPolicy)));
}

void ConsoleWindow::trustChanged()
{
    m_certificates->look(base::Time::now());
    choosePlace();
    const Trust &trust = m_core->fleetTrust()->trust();
    m_scripts->view()->setTrust(trust);
    m_rollouts->scriptView()->setTrust(trust);
    if (m_plans) m_plans->setTrust(trust);
}

// Who is signed in: the controls a role can't use, the Accounts page for admins, and signing in again when it ends.
void ConsoleWindow::connectSession()
{
    using S = SessionController;
    RoleGate *gate = m_session->gate();
    gate->cover(m_software, "operator");
    for (QPushButton *b : {m_joining->shutButton(), m_joining->againButton(), m_machineSettings->changeButton(), m_machineSettings->clearButton(), m_machineSettings->upButton(), m_machineSettings->downButton()}) gate->add(b, "admin");
    gate->cover(m_joining, "operator");
    gate->cover(m_machineSettings, "operator");
    gate->add(m_machines->settingsButton(), "operator");
    gate->cover(m_rollouts, "operator");
    gate->cover(m_compliance, "operator", {m_compliance->copyButton(), m_compliance->exportButton()});
    const auto refresh = [this] {
        const bool admin = m_session->session() && !m_session->session()->shared && m_session->session()->may("admin");
        m_sidebar->item(AccountsIdx)->setHidden(!admin);
        if (!admin && currentPage() == AccountsIdx) showPage(OverviewIdx);
        m_signInAgain->setVisible(m_session->ended());
    };
    connect(m_session, &S::changed, this, refresh);
    connect(m_session, &S::serverChosen, this, [this](const QUrl &url) { m_settings->setServer(url); });
    connect(m_core, &ConsoleCore::connecting, this, [this](const QUrl &url) { m_server->setText(url.host()); });
    connect(m_core, &ConsoleCore::opened, this, [this](bool ok, const QString &problem) {
        m_settings->showResult(ok ? QString() : problem);
        if (ok && currentPage() == SettingsIdx) showPage(std::exchange(m_startPage, OverviewIdx));
    });
    connect(m_signInAgain, &QPushButton::clicked, this, [this] { m_session->askToSignIn(); });
    connect(m_settings, &SettingsPage::signInRequested, this, [this] { m_session->askToSignIn(); });
    connect(m_session, &S::tokenAccepted, this, &ConsoleWindow::connectWithToken);
    connect(m_pages, &QStackedWidget::currentChanged, this, [this](int i) { m_accounts->setActive(i == AccountsIdx && !m_sidebar->item(AccountsIdx)->isHidden()); });
    refresh();
}

// Every place that opens the script editor or a results view.
void ConsoleWindow::connectDesks()
{
    m_core->setSelectedMachines([this] { return m_machines->selectedIds(); });
    m_core->setStage([this](const rollout::Plan &plan, std::function<void()> saved) { if (m_plans) m_plans->askCreateFrom(plan, std::move(saved)); });
    resultsDesk()->setPlans([this](const QString &id) -> std::optional<rollout::Plan> {
        const RolloutView *v = m_plans ? m_plans->view(id) : nullptr;
        return v ? std::optional(v->plan) : std::nullopt;
    });
    connect(m_rollouts, &RolloutsPage::againRequested, this, [this](const QString &command) { if (m_core->operatorOrSay()) m_core->pushAgain()->again(command); });
    connect(m_rollouts, &RolloutsPage::retryRequested, this, [this](const QString &command) { if (m_core->operatorOrSay()) m_core->pushAgain()->retryFailed(command); });
    const auto results = [this](const QString &command) { resultsDesk()->open({command}); };
    connect(m_rollouts, &RolloutsPage::resultsRequested, this, results);
    connect(m_scripts->view(), &JobsView::resultsRequested, this, results);
    // writing and running scripts, and reading what they printed, is an operator's work
    connect(m_scripts->view(), &JobsView::editRequested, this, [this] { if (m_core->operatorOrSay()) scriptDesk()->openFromHistory(m_scripts->view()); });
    connect(m_scripts, &ScriptsPage::editorRequested, this, [this] { if (m_core->operatorOrSay()) scriptDesk()->open(); });
    connect(m_machines, &MachinesPage::runScriptRequested, this, [this](const QStringList &ids) { if (m_core->operatorOrSay()) scriptDesk()->open(ids); });
    connect(m_machines, &MachinesPage::resultsRequested, this, &ConsoleWindow::chooseSharedResults);
}

void ConsoleWindow::chooseSharedResults(const QStringList &machines)
{
    const auto shared = ResultsDesk::shared(m_client->commands(), m_client->machines(), machines);
    if (shared.isEmpty()) { showNotice(QStringLiteral("No push the server still lists was for all of these machines."), Tone::Neutral); return; }
    QMenu menu(this);
    for (const auto &s : shared) menu.addAction(s.title)->setData(s.command);
    if (const QAction *a = menu.exec(m_machines->resultsButton()->mapToGlobal(QPoint(0, m_machines->resultsButton()->height())))) resultsDesk()->open({a->data().toString()}, machines);
}

QWidget *ConsoleWindow::packagerPage()
{
    m_ideButton = new QPushButton(QStringLiteral("Script IDE"));
    m_ideButton->setToolTip(QStringLiteral("Write an installer and design its pages"));
    connect(m_ideButton, &QPushButton::clicked, this, &ConsoleWindow::openIde);
    auto *page = new QWidget;
    auto *l = new QVBoxLayout(page);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(m_ideButton, 0, Qt::AlignRight);
    l->addWidget(m_packager, 1);
    return page;
}

ide_ui::IdeWindow *ConsoleWindow::openIde()
{
    if (!m_ide) {
        m_ide = std::make_unique<ide_ui::IdeWindow>(m_ideSettings);
        m_ide->setWindowIcon(ui_style::ideIcon());
    }
    m_ide->show();
    m_ide->raise();
    m_ide->activateWindow();
    return m_ide.get();
}

void ConsoleWindow::handleAction(const QString &action)
{
    if (action == u"open:ide") { openIde(); return; }
    if (action.startsWith(u"results:")) { resultsDesk()->open({action.mid(8)}); return; }
    static const QHash<QString, Page> pages{{"page:overview", OverviewIdx}, {"page:machines", MachinesIdx}, {"page:software", SoftwareIdx},
                                           {"page:rollouts", RolloutsIdx}, {"page:scripts", ScriptsIdx}, {"page:compliance", ComplianceIdx}, {"page:activity", ActivityIdx},
                                           {"page:packager", PackagerIdx}, {"page:settings", SettingsIdx}, {"page:accounts", AccountsIdx}};
    const auto it = pages.constFind(action == u"attention" ? QStringLiteral("page:overview") : action);
    if (it == pages.constEnd() && action != u"open") return;
    show();
    QMainWindow::raise();
    activateWindow();
    if (it != pages.constEnd()) showPage(*it);
}

void ConsoleWindow::setNotifier(notify::Notifier *notifier)
{
    m_settings->addSection(QStringLiteral("Notifications"), new ui_style::NotificationPrefs(notifier));
}

void ConsoleWindow::setRolloutPlans(const QString &dir)
{
    m_plans = new RolloutPlans(m_client, dir, this);
    m_plans->setPrivate(m_core->privateScripts());
    m_plans->setTrust(m_core->fleetTrust()->trust());
    m_plans->setPublishing(m_publishing);
    m_packager->offerRollouts();
    connect(m_packager, &packager_ui::PackagerView::rolloutRequested, this, [this](const QString &product, const QString &version) {
        showPage(RolloutsIdx);
        m_plans->askCreateFor(product, version);
    });
    static_cast<QVBoxLayout *>(m_rollouts->layout())->insertWidget(0, m_plans->panel());
    connect(m_plans->panel(), &RolloutPlansPanel::resultsRequested, this, [this](const QString &id) { resultsDesk()->openRollout(id); });
    connect(m_plans, &RolloutPlans::notice, this, &ConsoleWindow::showNotice);
    connect(m_plans, &RolloutPlans::notificationRaised, this, &ConsoleWindow::notificationRaised);
    connect(m_plans, &RolloutPlans::rollbackRequested, this, [this](const QString &p) { openPush(fleet::CommandAction::Rollback, p); });
}

void ConsoleWindow::refreshOverview()
{
    m_software->setMachines(m_client->machines());
    m_session->gate()->cover(m_software, "operator");   // its buttons are new each time
    m_rollouts->setCommands(m_client->commands());
    m_rollouts->setKept(RemovedText::kept(m_client->commandsAnswer(), QStringLiteral("Finished commands")));
    m_overview->setData(m_client->machines(), m_client->fleet(), m_client->commands());
    m_overviewHost->setCurrentWidget(m_overview);
}

void ConsoleWindow::editRule(const QString &id)
{
    QStringList groups = PushPlanner::groups(m_client->machines());
    RuleEditorDialog dlg(groups, this);
    dlg.setMachines(m_client->machines());
    if (!id.isEmpty()) {
        bool found = false;
        for (const QJsonValue &v : m_core->rules()) if (v.toObject().value(u"id").toString() == id) { dlg.setRule(v.toObject()); found = true; }
        if (!found) { showNotice(QStringLiteral("That rule no longer exists."), Tone::Danger); return; }
    }
    if (dlg.exec() != QDialog::Accepted) return;
    QString why;
    const QJsonArray next = CompliancePage::withRule(m_core->rules(), dlg.rule(), !id.isEmpty(), &why);
    if (next.isEmpty() && !why.isEmpty()) { showNotice(why, Tone::Danger); return; }
    saveRules(next);
}

void ConsoleWindow::showNotice(const QString &text, Tone tone)
{
    m_bannerTone = tone;
    m_bannerIsConnection = false;
    m_banner->setText(text);
    ui_style::Callout::apply(m_bannerFrame, tone);
    m_bannerFrame->setVisible(!text.isEmpty());
    if (!text.isEmpty()) m_activity->add(text, tone);
}

void ConsoleWindow::findMachines(const QString &where)
{
    if (where.isEmpty()) return;
    m_core->findMachines(where, [this, where](const QString &problem, const QStringList &ids, int undetermined) {
        if (m_machines->condition() != where) return;   // another one was typed meanwhile
        if (problem.isEmpty()) m_machines->setMatches(ids, undetermined);
        else m_machines->setSearchProblem(problem);
    });
}

void ConsoleWindow::editAbout(const QStringList &ids)
{
    if (!m_core->operatorOrSay()) return;
    QJsonArray machines;
    for (const QString &id : ids) machines << m_core->machineById(id);
    MachineAboutDialog dlg(machines, MachineAboutDialog::tagsOf(m_client->machines()), this);
    if (dlg.exec() == QDialog::Accepted) m_core->send(dlg.method(), dlg.path(), dlg.body(), QStringLiteral("Saved."));
}

void ConsoleWindow::loadHistory(const QString &rule)
{
    m_core->loadComplianceHistory(rule, [this, rule](const QJsonArray &days) {
        if (rule.isEmpty()) m_overview->setHistory(days);
        else m_compliance->setHistory(rule, days);
    });
}

void ConsoleWindow::except(const QString &rule, const QStringList &machines)
{
    if (!m_core->operatorOrSay()) return;
    QStringList names;
    for (const QString &id : machines) names << MachinesModel::displayName(m_core->machineById(id));
    ExceptionDialog dlg(rule, names, this);
    if (dlg.exec() != QDialog::Accepted) return;
    m_core->sendEach("PUT", QStringLiteral("/admin/exceptions/%1/").arg(rule), machines, dlg.body(), QStringLiteral("Excepted"), QStringLiteral(" until ") + dlg.until()->text());
}

void ConsoleWindow::endException(const QString &rule, const QStringList &machines)
{
    if (!m_core->operatorOrSay()) return;
    m_core->sendEach("DELETE", QStringLiteral("/admin/exceptions/%1/").arg(rule), machines, {}, QStringLiteral("Ended the exception of"));
}

void ConsoleWindow::askExport(const QString &name, const std::string &csv)
{
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export (readable only by you)"), name, QStringLiteral("CSV (*.csv)"));
    if (!path.isEmpty()) saveCsv(path, csv);
}

void ConsoleWindow::forget(const QStringList &machines)
{
    if (const QString why = m_core->whyNotForget(); !why.isEmpty()) return showNotice(why, Tone::Neutral);
    QStringList names;
    for (const QString &id : machines) names << MachinesModel::displayName(m_core->machineById(id));
    const QString what = names.size() == 1 ? names.first() : QStringLiteral("%1 machines").arg(names.size());
    QMessageBox box(QMessageBox::Warning, QStringLiteral("Forget %1").arg(what),
                    ConsoleCore::forgetQuestion(names), QMessageBox::Cancel, this);
    box.setTextFormat(Qt::PlainText);
    box.setDetailedText(names.size() > 1 ? names.join(u'\n') : QString());
    const auto *yes = box.addButton(QStringLiteral("Forget"), QMessageBox::DestructiveRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() != yes) return;
    m_core->forget(machines);
}

void ConsoleWindow::showDetail(const QString &id)
{
    m_core->loadMachine(id, [this](const QJsonObject &body) { m_machines->showDetail(body); },
                        [this, id](const QString &metric, const QJsonArray &points) { m_machines->showHistory(id, metric, points); });
}

void ConsoleWindow::connectWithToken(const QUrl &url, const QByteArray &token)
{
    if (const QString why = m_core->connectWithToken(url, token); !why.isEmpty()) m_settings->showResult(why);
}

void ConsoleWindow::onConnection(bool ok, const QString &problem)
{
    const bool configured = m_client->configured();
    m_pill->setText(ok ? QStringLiteral("Connected") : configured ? QStringLiteral("Offline") : QStringLiteral("Not connected"));
    const Tone tone = ok ? Tone::Success : configured ? Tone::Danger : Tone::Neutral;
    const QColor c = ui_style::toneColor(tone, palette());
    QColor bg = c;
    bg.setAlphaF(ui_style::isDark(palette()) ? 0.18f : 0.12f);
    m_pillFrame->setStyleSheet(QStringLiteral("QFrame#chip { background: %2; border: 1px solid %3; border-radius: 10px; }"
                                              "QFrame#chip QLabel { color: %1; background: transparent; font-weight: 600; }")
                                   .arg(ui_style::css(c), ui_style::css(bg), ui_style::css(QColor(c.red(), c.green(), c.blue(), 70))));
    describeLine();
    if (ok) { if (m_bannerIsConnection) { m_bannerIsConnection = false; m_bannerFrame->hide(); } }
    else { m_bannerTone = Tone::Danger; m_bannerIsConnection = true; m_banner->setText(configured ? problem : QString()); ui_style::Callout::apply(m_bannerFrame, Tone::Danger); m_bannerFrame->setVisible(configured && !problem.isEmpty()); }
}

// How changes reach this window, on the connection's pill.
void ConsoleWindow::describeLine()
{
    static const QHash<QString, QString> how{{"websocket", QStringLiteral("a WebSocket")}, {"sse", QStringLiteral("server-sent events")}, {"poll", QStringLiteral("long polling")}};
    const QString by = how.value(m_client->transport());
    m_pill->setToolTip(!m_client->connected() ? QString() : by.isEmpty() ? QStringLiteral("Asks the server for changes every 15 seconds.") : QStringLiteral("The server says at once what changed, over %1.").arg(by));
    m_pill->setAccessibleDescription(m_pill->toolTip());
}

void ConsoleWindow::applyStyle() { setStyleSheet(ui_style::styleSheet(palette())); }

void ConsoleWindow::changeEvent(QEvent *e)
{
    QMainWindow::changeEvent(e);
    if (e->type() == QEvent::PaletteChange || e->type() == QEvent::ApplicationPaletteChange) {
        applyStyle();
        m_bannerFrame->setStyleSheet(ui_style::calloutStyle(m_bannerTone, palette()));
        onConnection(m_client->connected(), m_client->problem());
    }
}

} // namespace updraft::fleet_ui
