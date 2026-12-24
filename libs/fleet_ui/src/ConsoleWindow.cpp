#include "updraft/qt_convert/QtJson.h"
#include "updraft/base/Fs.h"
#include "updraft/results/FleetCsv.h"
#include "updraft/fleet_ui/ConsoleWindow.h"
#include "updraft/sealed/SealedBox.h"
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

ConsoleWindow::ConsoleWindow(QtFleetClient *client, QWidget *parent)
    : QMainWindow(parent), m_client(client), m_sidebar(new QListWidget), m_pages(new QStackedWidget), m_overviewHost(new QStackedWidget),
      m_overview(new OverviewPage), m_machines(new MachinesPage), m_settings(new SettingsPage), m_software(new SoftwarePage), m_rollouts(new RolloutsPage), m_scripts(new ScriptsPage), m_trustPanel(new TrustPanel(client)), m_compliance(new CompliancePage), m_activity(new ActivityPage), m_packager(new packager_ui::PackagerView), m_session(new SessionController(client, this)), m_signingDesk(new SigningDesk(client, this)), m_certificates(new CertificateKeeper(client, m_signingDesk, this)), m_accounts(new AccountsPage(client, m_signingDesk)), m_joinDesk(new JoinDesk(client, this)), m_joining(new JoiningPanel(m_joinDesk)),
      m_machineSettings(new FleetSettingsPanel(new FleetSettings(client, this), [this](const QString &id) { return m_joinDesk->nameOf(id); })), m_signInAgain(new QPushButton(QStringLiteral("Sign in"))),
      m_notConnected(new EmptyState(Glyph::Computer, QStringLiteral("Connect to a fleet server"),
                                    QStringLiteral("Sign in to see your machines."), QStringLiteral("Sign in…"))),
      m_banner(new QLabel), m_pill(new QLabel), m_server(new QLabel), m_bannerFrame(new QFrame), m_pillFrame(new QFrame), m_refresh(new QToolButton)
{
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
    head->addWidget(m_session->button());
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
    m_pages->addWidget(m_packager);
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
    return new EmptyState(glyph, title, text);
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
    connect(m_client, &QtFleetClient::connectionChanged, this, [this](bool ok) { if (ok && m_session->gate()->may("operator")) m_joinDesk->load(); });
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
        machines << m.value(u"machine").toString();
        for (const QJsonValue &g : m.value(u"host_groups").toArray()) groups << g.toString();
    }
    for (const auto &m : m_joinDesk->machines()) machines << QString::fromStdString(m.machine);
    for (QStringList *l : {&groups, &machines}) { l->removeDuplicates(); l->sort(); }
    m_machineSettings->offer(groups, machines);
}

void ConsoleWindow::connectClient()
{
    using C = QtFleetClient;
    m_private = new PrivateScripts(m_client, this);
    connect(m_client, &C::keyWanted, this, &ConsoleWindow::askForKey);
    connect(m_client, &C::machinesChanged, this, [this] { m_gotMachines = true; m_machines->setMachines(m_client->machines()); m_scripts->setMachines(m_client->machines()); refreshOverview(); checkEvents(); findMachines(m_machines->condition()); });
    connect(m_client, &C::fleetChanged, this, [this] { refreshOverview(); });
    connect(m_client, &C::commandsChanged, this, [this] { m_gotCommands = true; refreshOverview(); checkEvents(); });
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
    m_jobsWatcher = new JobsWatcher(m_client, m_scripts->view(), &m_signedScripts, this);
    connect(m_scripts, &ScriptsPage::machineFilterChanged, m_jobsWatcher, &JobsWatcher::setMachine);
    connect(m_pages, &QStackedWidget::currentChanged, this, [this](int i) { m_jobsWatcher->setActive(i == ScriptsIdx); });
    auto *recordWatcher = new ServerRecordWatcher(m_client, m_activity->record(), this);
    connect(m_activity, &ActivityPage::recordShown, recordWatcher, &ServerRecordWatcher::setActive);
    connect(m_machines, &MachinesPage::scriptsRequested, this, [this](const QString &id) { showPage(ScriptsIdx); m_scripts->showMachine(id); });
    connect(m_machines, &MachinesPage::desktopRequested, this, &ConsoleWindow::openDesktop);
    connect(m_machines, &MachinesPage::terminalRequested, this, &ConsoleWindow::openTerminal);
    connect(m_client, &C::complianceChanged, this, [this] { m_gotCompliance = true; m_compliance->setData(m_client->compliance()); loadRules(); loadHistory({}); checkEvents(); });
    connect(m_compliance, &CompliancePage::historyRequested, this, &ConsoleWindow::loadHistory);
    connect(m_compliance, &CompliancePage::addRequested, this, [this] { editRule({}); });
    connect(m_compliance, &CompliancePage::editRequested, this, &ConsoleWindow::editRule);
    connect(m_compliance, &CompliancePage::deleteRequested, this, [this](const QString &id) {
        if (QMessageBox::question(this, QStringLiteral("Delete rule"), QStringLiteral("Delete the rule “%1”? Machines are no longer checked against it.").arg(id)) == QMessageBox::Yes)
            saveRules(CompliancePage::withoutRule(m_rules, id));
    });
    connect(m_compliance, &CompliancePage::copyRequested, this, [this] {
        QGuiApplication::clipboard()->setText(QString::fromUtf8(QJsonDocument(QJsonObject{{"rules", m_rules}}).toJson(QJsonDocument::Indented)));
        showNotice(QStringLiteral("Copied the rules as JSON."), Tone::Success);
    });
    connect(m_compliance, &CompliancePage::fixRequested, this, [this](const QStringList &ids) { openPush(fleet::CommandAction::Install, {}, ids); });
    connect(m_compliance, &CompliancePage::exceptRequested, this, &ConsoleWindow::except);
    connect(m_compliance, &CompliancePage::endExceptionRequested, this, &ConsoleWindow::endException);
    connect(m_compliance, &CompliancePage::runFixRequested, this, &ConsoleWindow::runFix);
    connect(m_machines, &MachinesPage::detailRequested, this, &ConsoleWindow::showDetail);
    connect(m_machines, &MachinesPage::conditionChanged, this, &ConsoleWindow::findMachines);
    connect(m_machines, &MachinesPage::exportRequested, this, [this] { askExport(QStringLiteral("machines.csv"), results::FleetCsv::machines(QtJson::fromQt(m_machines->shown()))); });
    connect(m_compliance, &CompliancePage::exportRequested, this, [this] { askExport(QStringLiteral("compliance.csv"), results::FleetCsv::compliance(QtJson::fromQt(m_client->compliance().value(u"rules")))); });
    connect(m_machines, &MachinesPage::forgetRequested, this, &ConsoleWindow::forget);
    connect(m_machines, &MachinesPage::wakeRequested, this, &ConsoleWindow::askHowToWake);
    connect(m_machines, &MachinesPage::aboutRequested, this, &ConsoleWindow::editAbout);
    connect(m_machines, &MachinesPage::pushRequested, this, [this](const QStringList &ids) { openPush(fleet::CommandAction::Install, {}, ids); });
    connect(m_scripts->view(), &JobsView::controlRequested, this, &ConsoleWindow::controlJobs);
    connect(m_machines, &MachinesPage::vmPictureRequested, this, &ConsoleWindow::requestPicture);
    connect(m_machines, &MachinesPage::vmOpRequested, this, [this](const QString &machine, fleet::VmEntry::Op op, const QStringList &vms, const QString &snapshot) {
        fleet::VmEntry e;
        e.op = op;
        e.name = vms.join(QStringLiteral("”, “")).toStdString();
        e.snapshot = snapshot.toStdString();
        QString summary = vmSummary(e, MachinesModel::displayName(machineById(machine)));
        if (vms.size() > 1) summary.replace(QStringLiteral("the VM “"), QStringLiteral("the VMs “"));
        requestControl(vmCommand(op, vms, machine, lastSerial(), snapshot), summary, QString::fromStdString(fleet::Vms::warning(e)));
    });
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
    connect(m_savedKeys, &SavedKeysPanel::changed, this, [this] { m_private->savedKeysChanged(); });
    m_publishing = new Publishing(this);
    m_publishingPanel = new PublishingPanel(m_publishing);
    m_settings->addSection(QStringLiteral("Publishing"), m_publishingPanel);
    connect(m_publishing, &Publishing::trustSeen, m_trustPanel, &TrustPanel::refresh);
    connect(m_signingDesk, &SigningDesk::trustTaken, m_trustPanel, &TrustPanel::refresh);
    connectCertificates();
    connectJoining();
    m_pendingWatcher = new PendingWatcher(m_client, m_rollouts->pending(), this);
    connect(m_pendingWatcher, &PendingWatcher::notice, this, &ConsoleWindow::showNotice);
    connect(m_trustPanel, &TrustPanel::changed, this, &ConsoleWindow::trustChanged);
    connect(m_trustPanel, &TrustPanel::keySwitched, this, [this] {
        m_savedKeys->refresh();
        m_private->savedKeysChanged();
        showNotice(QStringLiteral("Your new key has its certificate and signs from now on."), Tone::Success);
    });
    trustChanged();
}

// Certificates that end, and whether this fleet server signs for people: then rollouts go through it.
void ConsoleWindow::connectCertificates()
{
    m_certificates->setAdmin([this] { return m_session->gate()->may("admin"); });
    m_certificates->setPolicy([this] { return m_publishing->workingCopy().toStdString(); });
    connect(m_certificates, &CertificateKeeper::notificationRaised, this, &ConsoleWindow::raise);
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
    const auto &file = m_trustPanel->trust().file();
    const Account *a = file ? file->find(m_serverAccount.toStdString()) : nullptr;
    m_publishing->setServer(m_client->server().toString(), !m_serverAccount.isEmpty() && (!a || a->allows(Right::kPolicy)));
}

void ConsoleWindow::trustChanged()
{
    m_certificates->look(base::Time::now());
    choosePlace();
    const Trust &trust = m_trustPanel->trust();
    m_pendingWatcher->setTrust(trust);
    m_private->setNeedsCosign(needsTwo(fleet::CommandAction::RunScript));
    m_scripts->view()->setTrust(trust);
    m_rollouts->scriptView()->setTrust(trust);
    if (m_plans) m_plans->setTrust(trust);
}

// The account that is likely to sign next: of the key used last, else of the saved one. "" when it is not known.
std::string ConsoleWindow::account() const
{
    const auto last = m_lastKey.none() || m_lastKey.isSaved() ? keys::SigningKey() : keys::SigningKey::load(m_lastKey);
    const auto saved = keys::KeyRing::shared().signer();
    const std::string key = last.ok() ? keys::SigningKey::publicKeyOf(last.key) : saved ? saved->publicKey : std::string();
    const auto who = key.empty() ? std::nullopt : keys::KnownFleet::shared().holder(key);
    return who ? who->id : std::string();
}

qint64 ConsoleWindow::lastSerial() const
{
    const std::string me = account();
    return std::max({PushPlanner::highestSerial(m_client->commands(), me), m_pendingWatcher->highestSerial(me), m_lastSent});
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
    connect(m_session, &S::serverChosen, this, [this](const QUrl &url) { m_settings->setServer(url); emit serverChosen(url); });
    connect(m_session, &S::connected, this, [this](const QUrl &url) { m_pendingConnect = true; m_server->setText(url.host()); m_client->startPolling(); });
    connect(m_signInAgain, &QPushButton::clicked, this, [this] { m_session->askToSignIn(); });
    connect(m_settings, &SettingsPage::signInRequested, this, [this] { m_session->askToSignIn(); });
    connect(m_session, &S::tokenAccepted, this, &ConsoleWindow::connectWithToken);
    connect(m_pages, &QStackedWidget::currentChanged, this, [this](int i) { m_accounts->setActive(i == AccountsIdx && !m_sidebar->item(AccountsIdx)->isHidden()); });
    refresh();
}

// The script editor and the results views, and every place that opens one.
void ConsoleWindow::connectDesks()
{
    ScriptDesk::Console c;
    c.send = [this](const fleet::Command &command, const keys::KeyRef &key, bool encrypt, PushController::Done done) {
        const bool cosign = needsTwo(command.action);
        const BuiltCommand ready = cosign ? fleet::CommandBuilder::cosigned({command, {}}) : BuiltCommand{command, {}};
        if (!ready.command) return done(false, QString::fromStdString(ready.error));
        sendCommand(*ready.command, key, std::move(done), encrypt);
    };
    c.privately = m_private;
    c.lastSerial = [this] { return lastSerial(); };
    c.control = [this](const BuiltCommand &built, const QString &summary) { requestControl(built, summary); };
    c.lastKey = [this] { return m_lastKey; };
    c.rememberKey = [this](const keys::KeyRef &key) { m_lastKey = key; };
    c.stage = [this](const rollout::Plan &plan) { return m_plans ? m_plans->askCreateFrom(plan) : false; };
    c.notice = [this](const QString &text, Tone tone) { showNotice(text, tone); };
    c.selectedMachines = [this] { return m_machines->selectedIds(); };
    m_desk = new ScriptDesk(m_client, std::move(c), {}, this);
    m_resultsDesk = new ResultsDesk(m_client, this, this);
    m_resultsDesk->setPlans([this](const QString &id) -> std::optional<rollout::Plan> {
        const RolloutView *v = m_plans ? m_plans->view(id) : nullptr;
        return v ? std::optional(v->plan) : std::nullopt;
    });
    PushAgain::Console a;
    a.confirm = [this](const BuiltCommand &built, const QString &summary) { requestControl(built, summary, {}, {}, true); };
    a.script = [this](const ScriptRunRequest &r) { m_desk->offer(r); };
    a.needsTwo = [this](fleet::CommandAction action) { return needsTwo(action); };
    a.lastSerial = [this] { return lastSerial(); };
    a.notice = [this](const QString &text, Tone tone) { showNotice(text, tone); };
    a.trust = [this] { return m_trustPanel->trust(); };
    m_pushAgain = new PushAgain(m_client, std::move(a), this);
    const auto operators = [this](void (PushAgain::*what)(const QString &)) {
        return [this, what](const QString &command) {
            if (m_session->gate()->may("operator")) (m_pushAgain->*what)(command);
            else showNotice(m_session->gate()->why("operator"), Tone::Neutral);
        };
    };
    connect(m_rollouts, &RolloutsPage::againRequested, this, operators(&PushAgain::again));
    connect(m_rollouts, &RolloutsPage::retryRequested, this, operators(&PushAgain::retryFailed));
    const auto results = [this](const QString &command) { m_resultsDesk->open({command}); };
    connect(m_resultsDesk, &ResultsDesk::notificationRaised, this, &ConsoleWindow::raise);
    connect(m_rollouts, &RolloutsPage::resultsRequested, this, results);
    connect(m_scripts->view(), &JobsView::resultsRequested, this, results);
    // writing and running scripts, and reading what they printed, is an operator's work
    const auto edit = [this](const std::function<void()> &open) {
        if (m_session->gate()->may("operator")) open();
        else showNotice(m_session->gate()->why("operator"), Tone::Neutral);
    };
    connect(m_scripts->view(), &JobsView::editRequested, this, [this, edit] { edit([this] { m_desk->openFromHistory(m_scripts->view()); }); });
    connect(m_scripts, &ScriptsPage::editorRequested, this, [this, edit] { edit([this] { m_desk->open(); }); });
    connect(m_machines, &MachinesPage::runScriptRequested, this, [this, edit](const QStringList &ids) { edit([&] { m_desk->open(ids); }); });
    connect(m_machines, &MachinesPage::resultsRequested, this, &ConsoleWindow::chooseSharedResults);
}

void ConsoleWindow::chooseSharedResults(const QStringList &machines)
{
    const auto shared = ResultsDesk::shared(m_client->commands(), m_client->machines(), machines);
    if (shared.isEmpty()) { showNotice(QStringLiteral("No push the server still lists was for all of these machines."), Tone::Neutral); return; }
    QMenu menu(this);
    for (const auto &s : shared) menu.addAction(s.title)->setData(s.command);
    if (const QAction *a = menu.exec(m_machines->resultsButton()->mapToGlobal(QPoint(0, m_machines->resultsButton()->height())))) m_resultsDesk->open({a->data().toString()}, machines);
}

int ConsoleWindow::needsAttention() const
{
    return int(OverviewPage::attention(m_client->machines(), QDateTime::currentDateTimeUtc(), 100000).size());
}

void ConsoleWindow::raise(const notify::Notification &n) { emit notificationRaised(n); }

// The first complete poll is the baseline; every later poll is compared with the one before it.
void ConsoleWindow::checkEvents()
{
    emit statusChanged(m_client->configured(), m_client->connected(), needsAttention());
    if (!m_gotMachines || !m_gotCompliance || !m_gotCommands) return;
    const FleetSnapshot now = FleetEvents::snapshot(m_client->machines(), m_client->compliance(), m_client->commands());
    if (m_haveBaseline) for (const notify::Notification &n : FleetEvents::diff(m_baseline, now)) raise(n);
    m_baseline = now;
    m_haveBaseline = true;
}

void ConsoleWindow::handleAction(const QString &action)
{
    if (action.startsWith(u"results:")) { m_resultsDesk->open({action.mid(8)}); return; }
    static const QHash<QString, Page> pages{{"page:overview", OverviewIdx}, {"page:machines", MachinesIdx}, {"page:software", SoftwareIdx},
                                           {"page:rollouts", RolloutsIdx}, {"page:scripts", ScriptsIdx}, {"page:compliance", ComplianceIdx}, {"page:activity", ActivityIdx},
                                           {"page:packager", PackagerIdx}, {"page:settings", SettingsIdx}, {"page:accounts", AccountsIdx}};
    const auto it = pages.constFind(action);
    if (it == pages.constEnd()) return;
    show();
    QMainWindow::raise();
    activateWindow();
    showPage(*it);
}

void ConsoleWindow::setNotifier(notify::Notifier *notifier)
{
    m_settings->addSection(QStringLiteral("Notifications"), new ui_style::NotificationPrefs(notifier));
}

void ConsoleWindow::setRolloutPlans(const QString &dir)
{
    m_plans = new RolloutPlans(m_client, dir, this);
    m_plans->setTrust(m_trustPanel->trust());
    m_plans->setPublishing(m_publishing);
    m_packager->offerRollouts();
    connect(m_packager, &packager_ui::PackagerView::rolloutRequested, this, [this](const QString &product, const QString &version) {
        showPage(RolloutsIdx);
        m_plans->askCreateFor(product, version);
    });
    static_cast<QVBoxLayout *>(m_rollouts->layout())->insertWidget(0, m_plans->panel());
    connect(m_plans->panel(), &RolloutPlansPanel::resultsRequested, this, [this](const QString &id) { m_resultsDesk->openRollout(id); });
    connect(m_plans, &RolloutPlans::notice, this, &ConsoleWindow::showNotice);
    connect(m_plans, &RolloutPlans::notificationRaised, this, &ConsoleWindow::raise);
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

void ConsoleWindow::loadRules()
{
    m_client->poll(QStringLiteral("/admin/rules"), [this](int status, const QJsonObject &body) {
        if (status == 200) setRules(body.value(u"rules").toArray());
    });
}

void ConsoleWindow::setRules(const QJsonArray &rules)
{
    m_rules = rules;
    m_compliance->setRules(rules);
}

void ConsoleWindow::runFix(const QString &rule, const QStringList &machines)
{
    if (!m_session->gate()->may("operator")) return showNotice(m_session->gate()->why("operator"), Tone::Neutral);
    for (const QJsonValue &v : m_rules) {
        const QJsonObject r = v.toObject();
        if (r.value(u"id").toString() != rule) continue;
        std::string why;
        const auto fix = fleet::RuleParser::fixFromJson(QtJson::fromQt(r.value(u"fix")), &why);
        if (!fix) return showNotice(QStringLiteral("That fix can't be used: %1.").arg(QString::fromStdString(why)), Tone::Danger);
        if (fix->packages) return openPush(fleet::CommandAction::Packages, {}, machines, &*fix->packages);
        return m_desk->openFix(r.value(u"title").toString(), *fix, machines);
    }
    showNotice(QStringLiteral("That rule no longer exists."), Tone::Danger);
}

void ConsoleWindow::saveRules(const QJsonArray &rules)
{
    m_client->request("PUT", QStringLiteral("/admin/rules"), QJsonDocument(QJsonObject{{"rules", rules}}).toJson(QJsonDocument::Compact), [this, rules](int status, const QJsonObject &body) {
        if (status == 401 && m_session->ended()) m_session->rememberUnsent(QStringLiteral("Your change to the rules"), [this, rules] { saveRules(rules); });
        if (status == 200) { setRules(body.value(u"rules").toArray()); m_client->refresh(); showNotice(QStringLiteral("Rules saved."), Tone::Success); return; }
        const QString why = body.value(u"message").toString();
        showNotice(status == 0 ? QStringLiteral("Can't reach the fleet server.") : QStringLiteral("The server refused the rules: %1").arg(why), Tone::Danger);
    });
}

void ConsoleWindow::editRule(const QString &id)
{
    QStringList groups = PushPlanner::groups(m_client->machines());
    RuleEditorDialog dlg(groups, this);
    dlg.setMachines(m_client->machines());
    if (!id.isEmpty()) {
        bool found = false;
        for (const QJsonValue &v : m_rules) if (v.toObject().value(u"id").toString() == id) { dlg.setRule(v.toObject()); found = true; }
        if (!found) { showNotice(QStringLiteral("That rule no longer exists."), Tone::Danger); return; }
    }
    if (dlg.exec() != QDialog::Accepted) return;
    QString why;
    const QJsonArray next = CompliancePage::withRule(m_rules, dlg.rule(), !id.isEmpty(), &why);
    if (next.isEmpty() && !why.isEmpty()) { showNotice(why, Tone::Danger); return; }
    saveRules(next);
}

// Who a sent command was for; nobody when it is not listed any more, so that a person has to choose.
PushTarget ConsoleWindow::targetOf(const QString &command) const
{
    PushTarget t;
    for (const QJsonValue &v : m_client->commands()) {
        if (v[u"id"].toString() != command) continue;
        const QJsonObject to = v[u"targets"].toObject();
        t.all = to.value(u"all").toBool();
        for (const QJsonValue &g : to.value(u"host_groups").toArray()) t.groups.push_back(g.toString().toStdString());
        for (const QJsonValue &m : to.value(u"machines").toArray()) t.machines.push_back(m.toString().toStdString());
    }
    return t;
}

void ConsoleWindow::openPush(fleet::CommandAction action, const QString &product, const QStringList &machines, const fleet::Packages *packages, const QString &version, const PushTarget *target)
{
    if (!m_session->gate()->may("operator")) return showNotice(m_session->gate()->why("operator"), Tone::Neutral);
    PushDialog dlg(m_client->machines(), lastSerial(), this);
    dlg.setTrust(m_trustPanel->trust());
    dlg.setPrivate(m_private);
    dlg.preset(action, product, version);
    if (packages) dlg.presetPackages(*packages);
    if (!machines.isEmpty()) dlg.presetMachines(machines);
    if (target) dlg.presetTarget(*target);
    if (dlg.exec() == QDialog::Accepted && dlg.command()) sendCommand(*dlg.command(), dlg.key(), [this, show = dlg.showResultsBox()->isChecked(), id = QString::fromStdString(dlg.command()->id)](bool ok, const QString &) { if (ok && show) m_resultsDesk->open({id}); }, dlg.encrypted());
}

BuiltCommand ConsoleWindow::jobCommand(fleet::JobControl::Op op, const QString &command, const QStringList &machines, qint64 lastSerial)
{
    fleet::CommandTarget t;
    t.machines = QtText::toStd(machines);
    // a pause lasts as long as its command is valid (at most a day); stop and resume make sense only soon
    const int minutes = op == fleet::JobControl::Op::Pause ? 24 * 60 : 60;
    return fleet::CommandBuilder::buildJob({op, command.toStdString()}, t, base::Time::now(), lastSerial, minutes);
}

BuiltCommand ConsoleWindow::vmCommand(fleet::VmEntry::Op op, const QStringList &vms, const QString &machine, qint64 lastSerial, const QString &snapshot)
{
    fleet::CommandTarget t;
    t.machines = {machine.toStdString()};
    return fleet::CommandBuilder::buildVmOp(op, QtText::toStd(vms), t, base::Time::now(), lastSerial, 60, snapshot.toStdString());
}

QString ConsoleWindow::vmSummary(const fleet::VmEntry &e, const QString &machineName)
{
    using Op = fleet::VmEntry::Op;
    const QString vm = QString::fromStdString(e.name), snapshot = QString::fromStdString(e.snapshot);
    if (e.op == Op::Snapshot)
        return QStringLiteral("Take the snapshot “%1” of the VM “%2” on %3. A running VM may stand still while its memory is saved.").arg(snapshot, vm, machineName);
    if (e.op == Op::Revert) return QStringLiteral("Revert the VM “%1” on %2 to the snapshot “%3”.").arg(vm, machineName, snapshot);
    if (e.op == Op::DeleteSnapshot)
        return QStringLiteral("Delete the snapshot “%1” of the VM “%2” on %3. The VM must be stopped or suspended; its other snapshots stay.").arg(snapshot, vm, machineName);
    QString verb = QString::fromStdString(fleet::Vms::opName(e.op));
    verb[0] = verb[0].toUpper();
    return QStringLiteral("%1 the VM “%2” on %3.").arg(verb, vm, machineName);
}

QJsonObject ConsoleWindow::machineById(const QString &id) const
{
    for (const QJsonValue &v : m_client->machines())
        if (v.toObject().value(u"id").toString() == id) return v.toObject();
    return QJsonObject{{"id", id}};
}

keys::KeyRef ConsoleWindow::askWhichKey(fleet::CommandAction action, const QString &summary, const QString &warning)
{
    const QString text = needsTwo(action) ? summary + QStringLiteral(" Needs two signatures: it waits for another person.") : summary;
    const QString last = QString::fromStdString(m_lastKey.path());
    const keys::KeyRef key = m_keyPrompt ? keys::KeyRef::file(m_keyPrompt(warning.isEmpty() ? text : text + QStringLiteral("\n\n") + warning, last).toStdString()) : [&] {
        SignDialog dlg(text, last, this, warning);
        return dlg.exec() == QDialog::Accepted ? dlg.key() : keys::KeyRef();
    }();
    if (!key.none()) m_lastKey = key;
    return key;
}

bool ConsoleWindow::harmless(const fleet::Command &c)
{
    using VmOp = fleet::VmEntry::Op;
    if (c.allMachines || !c.hostGroups.empty() || c.machines.size() != 1) return false;
    if (c.action == fleet::CommandAction::Wake) return true;
    if (c.action == fleet::CommandAction::Job) return c.job.op == fleet::JobControl::Op::Pause || c.job.op == fleet::JobControl::Op::Resume;
    if (c.action == fleet::CommandAction::Collect) return c.collect.names.empty() && c.collect.vms.size() == 1;
    if (c.action != fleet::CommandAction::Vm || c.vms.vms.size() != 1) return false;
    const VmOp op = c.vms.vms.front().op;
    return op == VmOp::Start || op == VmOp::Resume || op == VmOp::Suspend || op == VmOp::Snapshot;
}

bool ConsoleWindow::sendsAtOnce(const fleet::Command &c)
{
    auto &ring = keys::KeyRing::shared();
    return harmless(c) && !needsTwo(c.action) && ring.signer() && ring.signingKey().ok();
}

// The picture is sealed to the key that signs, so that comes first.
void ConsoleWindow::requestPicture(const QString &machine, const QString &vm)
{
    if (!m_session->gate()->may("operator")) return showNotice(m_session->gate()->why("operator"), Tone::Neutral);
    const QString summary = QStringLiteral("Picture the screen of the VM “%1”.").arg(vm);
    const auto build = [&](const std::string &sealTo) {
        fleet::CommandTarget t;
        t.machines = {machine.toStdString()};
        return fleet::CommandBuilder::buildCollect({{}, sealTo, {vm.toStdString()}}, t, base::Time::now(), lastSerial(), 60);
    };
    const BuiltCommand trial = build(std::string(base::Crypto::kPublicKeyBytes, 'x'));
    if (!trial.command) return showNotice(QString::fromStdString(trial.error), Tone::Danger);
    const bool atOnce = sendsAtOnce(*trial.command);
    const keys::KeyRef which = atOnce ? keys::KeyRef::saved() : askWhichKey(fleet::CommandAction::Collect, summary);
    if (which.none()) return;
    const auto key = keys::SigningKey::load(which);
    const auto sealTo = key.ok() ? sealed::SealedBox::keysFor(key.key) : std::nullopt;
    if (!sealTo) return showNotice(QString::fromStdString(key.ok() ? "That key cannot be used to seal the picture." : key.error), Tone::Danger);
    const BuiltCommand built = build(sealTo->publicKey);
    if (atOnce && built.command) return sendAtOnce(*built.command, summary, {});
    const bool cosign = needsTwo(fleet::CommandAction::Collect);
    const BuiltCommand ready = cosign && built.command ? fleet::CommandBuilder::cosigned(built) : built;
    if (ready.command) sendCommand(*ready.command, which);
    else showNotice(QString::fromStdString(ready.error), Tone::Danger);
}

void ConsoleWindow::requestControl(const BuiltCommand &built, const QString &summary, const QString &warning, PushController::Done done, bool ask)
{
    if (!m_session->gate()->may("operator")) return showNotice(m_session->gate()->why("operator"), Tone::Neutral);
    if (!built.command) { showNotice(QString::fromStdString(built.error), Tone::Danger); return; }
    if (!ask && warning.isEmpty() && sendsAtOnce(*built.command)) return sendAtOnce(*built.command, summary, std::move(done));
    const keys::KeyRef key = askWhichKey(built.command->action, summary, warning);
    if (key.none()) return;
    const bool cosign = needsTwo(built.command->action);
    const BuiltCommand ready = cosign ? fleet::CommandBuilder::cosigned(built) : built;
    if (ready.command) sendCommand(*ready.command, key, std::move(done));
    else showNotice(QString::fromStdString(ready.error), Tone::Danger);
}

void ConsoleWindow::controlJobs(fleet::JobControl::Op op, const QList<QJsonObject> &jobs)
{
    using Op = fleet::JobControl::Op;
    if (jobs.isEmpty()) return;
    const QString later = op == Op::Pause ? QStringLiteral(" It goes on by itself after 24 hours, or when you resume it.") : QString();
    std::map<QString, QStringList> machines;   // one command controls one command's work, on any of its machines
    QStringList lines;
    for (const QJsonObject &j : jobs) {
        const QString command = j.value(u"command").toString(), machine = j.value(u"machine").toString();
        machines[command] << machine;
        lines << QStringLiteral("%1 (%2) on %3").arg(JobsView::describe(j), command, MachinesModel::displayName(machineById(machine)));
    }
    if (jobs.size() == 1) {
        const auto &[command, on] = *machines.begin();
        return requestControl(jobCommand(op, command, on, lastSerial()),
                              QStringLiteral("%1 “%2” (%3) on %4.%5").arg(JobControls::opText(op), JobsView::describe(jobs.first()), command, MachinesModel::displayName(machineById(on.first())), later));
    }
    if (!m_session->gate()->may("operator")) return showNotice(m_session->gate()->why("operator"), Tone::Neutral);
    std::vector<fleet::Command> commands;
    qint64 last = lastSerial();
    for (const auto &[command, on] : machines) {
        BuiltCommand built = jobCommand(op, command, on, last);
        if (needsTwo(fleet::CommandAction::Job)) built = fleet::CommandBuilder::cosigned(built);
        if (!built.command) return showNotice(QString::fromStdString(built.error), Tone::Danger);
        last = built.command->serial;
        commands.push_back(*built.command);
    }
    const keys::KeyRef key = askWhichKey(fleet::CommandAction::Job, QStringLiteral("%1 %2 jobs:\n%3%4").arg(JobControls::opText(op)).arg(jobs.size()).arg(lines.join(u'\n'), later.isEmpty() ? later : u'\n' + later.trimmed()));
    if (!key.none()) sendInTurn(std::move(commands), key);
}

void ConsoleWindow::sendInTurn(std::vector<fleet::Command> commands, const keys::KeyRef &key)
{
    if (commands.empty()) return;
    const fleet::Command first = commands.front();
    commands.erase(commands.begin());
    m_lastSent = std::max<qint64>(m_lastSent, commands.empty() ? 0 : commands.back().serial);   // theirs are taken
    sendCommand(first, key, [this, rest = std::move(commands), key](bool ok, const QString &message) {
        if (ok) return sendInTurn(rest, key);
        if (!rest.empty()) showNotice(QStringLiteral("%1 %2 more were not sent.").arg(message).arg(rest.size()), Tone::Danger);
    });
}

void ConsoleWindow::sendAtOnce(const fleet::Command &command, const QString &summary, PushController::Done done)
{
    if (m_onTheWay.contains(summary)) return;
    m_onTheWay.insert(summary);
    sendCommand(command, keys::KeyRef::saved(), [this, summary, done = std::move(done)](bool ok, const QString &message) {
        m_onTheWay.remove(summary);
        if (done) return done(ok, message);
        if (ok) showNotice(summary + u' ' + message, Tone::Success);   // nothing was asked, so this says what was done
    });
}

template <class W> W *ConsoleWindow::openSession(QHash<QString, QPointer<W>> &windows, const QString &machine, const QString &name)
{
    if (!m_session->gate()->may("operator")) return showNotice(m_session->gate()->why("operator"), Tone::Neutral), nullptr;
    QPointer<W> &w = windows[machine];
    if (!w) {
        w = new W(m_client, machine, name, nullptr, this);
        w->setAttribute(Qt::WA_DeleteOnClose);
        const auto &who = m_session->session();
        if (who && !who->shared) w->operatorEdit()->setText(QString::fromStdString(who->displayName.empty() ? who->user : who->displayName));
    }
    w->setTrust(m_trustPanel->trust());
    w->show();
    w->raise();
    w->activateWindow();
    return w;
}

DesktopWindow *ConsoleWindow::openDesktop(const QString &machine, const QString &name) { return openSession(m_desktops, machine, name); }
TerminalWindow *ConsoleWindow::openTerminal(const QString &machine, const QString &name) { return openSession(m_terminals, machine, name); }

void ConsoleWindow::askForKey()
{
    keys::KeyRing::shared().askAgain();
    const std::size_t before = m_private->keys();
    QString why;
    if (!keys::KeyRing::shared().all().empty()) m_private->openWithSaved(&why);
    if (m_private->keys() > before) return;
    if (!why.isEmpty()) showNotice(why, Tone::Danger);
    const QString file = QFileDialog::getOpenFileName(this, QStringLiteral("The key that signed the script"), QString::fromStdString(m_lastKey.path()));
    if (file.isEmpty()) return;
    why = m_private->openWith(keys::KeyRef::file(file.toStdString()));
    if (!why.isEmpty()) showNotice(why, Tone::Danger);
}

void ConsoleWindow::sendCommand(const fleet::Command &given, const keys::KeyRef &key, PushController::Done done, bool encrypt)
{
    const auto signer = keys::SigningKey::load(key);
    std::string why;
    const auto stamped = signer.ok() ? PushController::stamp(m_client, given, keys::SigningKey::publicKeyOf(signer.key), &why) : std::nullopt;
    if (!stamped) {
        const QString text = QString::fromStdString(signer.ok() ? why : signer.error);
        showNotice(text, Tone::Danger);
        if (done) done(false, text);
        return;
    }
    const fleet::Command command = *stamped;
    m_lastSent = std::max<qint64>(m_lastSent, command.serial);
    const bool script = command.action == fleet::CommandAction::RunScript;
    const BuiltCommand out = encrypt ? m_private->seal(command, key) : BuiltCommand{command, {}};
    if (!out.command) {   // never in clear instead
        const QString why = QStringLiteral("Not sent. %1").arg(QString::fromStdString(out.error));
        showNotice(why, Tone::Danger);
        if (done) done(false, why);
        return;
    }
    PushController::send(m_client, *out.command, key, [this, script, id = QString::fromStdString(command.id), command, key, encrypt, done = std::move(done)](bool ok, const QString &message) {
        if (!ok && m_session->ended()) m_session->rememberUnsent(QStringLiteral("Your push"), [this, command, key, done, encrypt] { sendCommand(command, key, done, encrypt); });
        if (ok && script) m_signedScripts.remember(id, command.script);
        const QString unsaved = ok && encrypt ? m_private->sent(id) : QString();
        showNotice(unsaved.isEmpty() ? message : message + u' ' + unsaved, !ok ? Tone::Danger : unsaved.isEmpty() ? Tone::Success : Tone::Warning);
        if (done) done(ok, message);
    });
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

// An older server ignores the condition and answers with every machine: an answer that does not repeat it is not used.
void ConsoleWindow::findMachines(const QString &where)
{
    if (where.isEmpty()) return;
    m_client->poll(QStringLiteral("/admin/machines?where=") + QString::fromLatin1(QUrl::toPercentEncoding(where)), [this, where](int status, const QJsonObject &body) {
        if (m_machines->condition() != where) return;   // another one was typed meanwhile
        if (status != 200) return m_machines->setSearchProblem(status == 0 ? QStringLiteral("Can't reach the fleet server.") : body.value(u"message").toString());
        if (body.value(u"where").toString() != where) return m_machines->setSearchProblem(QStringLiteral("This server is too old to search by a condition."));
        QStringList ids;
        for (const QJsonValue &m : body.value(u"machines").toArray()) ids << m.toObject().value(u"id").toString();
        m_machines->setMatches(ids, body.value(u"undetermined").toInt());
    });
}

void ConsoleWindow::editAbout(const QStringList &ids)
{
    if (!m_session->gate()->may("operator")) return showNotice(m_session->gate()->why("operator"), Tone::Neutral);
    QJsonArray machines;
    for (const QString &id : ids) machines << machineById(id);
    MachineAboutDialog dlg(machines, MachineAboutDialog::tagsOf(m_client->machines()), this);
    if (dlg.exec() == QDialog::Accepted) send(dlg.method(), dlg.path(), dlg.body(), QStringLiteral("Saved."));
}

// An older server has no such address: then there is no line, and nothing to say about it.
void ConsoleWindow::loadHistory(const QString &rule)
{
    m_client->poll(QStringLiteral("/admin/compliance/history") + (rule.isEmpty() ? QString() : QStringLiteral("?rule=") + rule), [this, rule](int status, const QJsonObject &body) {
        if (status != 200) return;
        const QJsonArray days = body.value(u"days").toArray();
        if (rule.isEmpty()) m_overview->setHistory(days);
        else m_compliance->setHistory(rule, days);
    });
}

void ConsoleWindow::except(const QString &rule, const QStringList &machines)
{
    if (!m_session->gate()->may("operator")) return showNotice(m_session->gate()->why("operator"), Tone::Neutral);
    QStringList names;
    for (const QString &id : machines) names << MachinesModel::displayName(machineById(id));
    ExceptionDialog dlg(rule, names, this);
    if (dlg.exec() != QDialog::Accepted) return;
    sendEach("PUT", QStringLiteral("/admin/exceptions/%1/").arg(rule), machines, dlg.body(), QStringLiteral("Excepted"), QStringLiteral(" until ") + dlg.until()->text());
}

void ConsoleWindow::endException(const QString &rule, const QStringList &machines)
{
    if (!m_session->gate()->may("operator")) return showNotice(m_session->gate()->why("operator"), Tone::Neutral);
    sendEach("DELETE", QStringLiteral("/admin/exceptions/%1/").arg(rule), machines, {}, QStringLiteral("Ended the exception of"));
}

void ConsoleWindow::askExport(const QString &name, const std::string &csv)
{
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export (readable only by you)"), name, QStringLiteral("CSV (*.csv)"));
    if (!path.isEmpty()) saveCsv(path, csv);
}

void ConsoleWindow::saveCsv(const QString &path, const std::string &csv)
{
    std::string why;
    const bool ok = base::Fs::writeFileAtomic(path.toStdString(), csv, base::Fs::Access::Private, &why);
    showNotice(ok ? QStringLiteral("Saved to %1, readable only by you.").arg(path) : QStringLiteral("Couldn't save it: %1.").arg(QString::fromStdString(why)), ok ? Tone::Success : Tone::Danger);
}

// Like accounts, for a person who is an admin: the server refuses the shared token.
void ConsoleWindow::forget(const QStringList &machines)
{
    const auto &who = m_session->session();
    if (!who || who->shared || !who->may("admin")) return showNotice(QStringLiteral("Sign in as an admin for that. The shared token can't."), Tone::Neutral);
    QStringList names;
    for (const QString &id : machines) names << MachinesModel::displayName(machineById(id));
    const QString what = names.size() == 1 ? names.first() : QStringLiteral("%1 machines").arg(names.size());
    QMessageBox box(QMessageBox::Warning, QStringLiteral("Forget %1").arg(what),
                    QStringLiteral("Forget %1? What it reported about itself, its tags, note and exceptions are deleted for good. Results, script output and install logs stay.\n\nTo come back it has to join the fleet again.").arg(what), QMessageBox::Cancel, this);
    box.setTextFormat(Qt::PlainText);
    box.setDetailedText(names.size() > 1 ? names.join(u'\n') : QString());
    const auto *yes = box.addButton(QStringLiteral("Forget"), QMessageBox::DestructiveRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() != yes) return;
    sendEach("DELETE", QStringLiteral("/admin/machines/"), machines, {}, QStringLiteral("Forgot"));
}

void ConsoleWindow::askHowToWake(const QStringList &ids)
{
    if (!m_session->gate()->may("operator")) return showNotice(m_session->gate()->why("operator"), Tone::Neutral);
    m_client->request("GET", QStringLiteral("/admin/wake?machines=") + ids.join(u','), {}, [this](int status, const QJsonObject &body) {
        const QString message = body.value(u"message").toString();
        if (status == 404 && message == u"not found") return showNotice(QStringLiteral("This server is too old for that."), Tone::Danger);
        if (status != 200) return showNotice(DialogParts::reason(status, message), Tone::Danger);
        fleet::WakePlan plan;
        const auto answer = base::Json::parse(QJsonDocument(body).toJson(QJsonDocument::Compact).toStdString());
        if (!answer || !fleet::WakePlan::read(*answer, &plan)) return showNotice(QStringLiteral("The server's answer makes no sense."), Tone::Danger);
        wake(plan);
    });
}

// One signed command for each network. Nothing answers a wake packet, so what follows is waiting for the machine to report.
void ConsoleWindow::wake(const fleet::WakePlan &plan)
{
    QStringList missing;
    for (const auto &m : plan.missing) missing << QString::fromStdString(m.name + " " + m.why + ".");
    if (plan.sends.empty()) return showNotice(missing.join(u' '), Tone::Warning);
    qint64 last = lastSerial();
    std::size_t woken = 0;   // a wake command names the machine that sends, not those it wakes
    for (const auto &s : plan.sends) woken += s.machines.size();
    for (const auto &s : plan.sends) {
        QStringList names;
        for (const std::string &id : s.machines) names << MachinesModel::displayName(machineById(QString::fromStdString(id)));
        fleet::CommandTarget t;
        t.machines = {s.sender};
        const BuiltCommand built = fleet::CommandBuilder::buildWake(s.wake, t, base::Time::now(), last);
        if (built.command) last = built.command->serial;
        requestControl(built, (QStringList{QStringLiteral("Wake %1 through %2.").arg(names.join(QStringLiteral(", ")), QString::fromStdString(s.senderName))} + missing).join(u' '), {},
                       [this, names](bool ok, const QString &message) { if (ok) showNotice(QStringLiteral("%1 Waiting for %2 to report.").arg(message, names.join(QStringLiteral(", "))), Tone::Success); }, woken > 1);
    }
}

void ConsoleWindow::send(const QByteArray &method, const QString &path, const QJsonObject &body, const QString &done)
{
    m_client->request(method, path, body.isEmpty() ? QByteArray() : QJsonDocument(body).toJson(QJsonDocument::Compact), [this, done, id = m_machines->currentId()](int status, const QJsonObject &answer) {
        if (status != 200) return showNotice(refusal(status, answer), Tone::Danger);
        showNotice(done, Tone::Success);
        m_client->refresh();
        if (!id.isEmpty()) showDetail(id);
    });
}

QString ConsoleWindow::refusal(int status, const QJsonObject &answer)
{
    const QString message = answer.value(u"message").toString();
    // a server from before this console knows no such address
    if ((status == 404 && message == u"not found") || status == 405) return QStringLiteral("This server is too old for that.");
    return DialogParts::reason(status, message);
}

void ConsoleWindow::sendEach(const QByteArray &method, const QString &path, const QStringList &machines, const QJsonObject &body, const QString &verb, const QString &after)
{
    struct Tally { qsizetype waiting; QStringList done, refused; };
    const auto tally = std::make_shared<Tally>(Tally{machines.size(), {}, {}});
    const auto finish = [this, tally, all = machines.size(), verb, after] {
        const qsizetype n = tally->done.size();
        const QString what = all == 1 ? tally->done.value(0) : n == all ? QStringLiteral("%1 machines").arg(n) : QStringLiteral("%1 of %2").arg(n).arg(all);
        QStringList text = n > 0 ? QStringList{verb + u' ' + what + after + u'.'} : QStringList();
        text += tally->refused.mid(0, 3);
        if (tally->refused.size() > 3) text << QStringLiteral("And %1 more.").arg(tally->refused.size() - 3);
        showNotice(text.join(u' '), tally->refused.isEmpty() ? Tone::Success : Tone::Danger);
        m_client->refresh();
        if (const QString id = m_machines->currentId(); !id.isEmpty()) showDetail(id);
    };
    for (const QString &id : machines)
        m_client->request(method, path + id, body.isEmpty() ? QByteArray() : QJsonDocument(body).toJson(QJsonDocument::Compact),
                          [tally, finish, name = MachinesModel::displayName(machineById(id))](int status, const QJsonObject &answer) {
                              if (status == 200) tally->done << name;
                              else tally->refused << name + QStringLiteral(": ") + refusal(status, answer);
                              if (--tally->waiting == 0) finish();
                          });
}

void ConsoleWindow::showDetail(const QString &id)
{
    m_client->poll(QStringLiteral("/admin/machines/%1").arg(id), [this](int status, const QJsonObject &body) {
        if (status == 200) m_machines->showDetail(body);
    });
    for (const QString &metric : TelemetryPanel::historyMetrics())
        m_client->poll(QStringLiteral("/admin/machines/%1?history=%2").arg(id, metric), [this, id, metric](int status, const QJsonObject &body) {
            if (status == 200) m_machines->showHistory(id, metric, body.value(u"points").toArray());
        });
}

void ConsoleWindow::connectWithToken(const QUrl &url, const QByteArray &token)
{
    const QString why = m_client->setServer(url, token);
    if (!why.isEmpty()) { m_settings->showResult(why); return; }
    m_pendingConnect = true;
    m_server->setText(url.host());
    m_session->useSharedToken(url, token);
    m_client->startPolling();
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
    const int now = ok ? 1 : 0;
    if (configured && now != m_lastConnected) {
        if (ok || m_lastConnected != -1) m_activity->add(ok ? QStringLiteral("Connected to %1").arg(m_client->server().host()) : problem, ok ? Tone::Success : Tone::Danger);
        if (m_lastConnected == 1 && !ok) raise(FleetEvents::connectionLost(problem));
        if (m_lastConnected == 0 && ok && m_haveBaseline) raise(FleetEvents::connectionRestored());
        m_lastConnected = now;
    }
    describeLine();
    emit statusChanged(configured, ok, needsAttention());
    if (ok) { if (m_bannerIsConnection) { m_bannerIsConnection = false; m_bannerFrame->hide(); } }
    else { m_bannerTone = Tone::Danger; m_bannerIsConnection = true; m_banner->setText(configured ? problem : QString()); ui_style::Callout::apply(m_bannerFrame, Tone::Danger); m_bannerFrame->setVisible(configured && !problem.isEmpty()); }
    if (m_pendingConnect) { m_pendingConnect = false; m_settings->showResult(ok ? QString() : problem); if (ok) Recent::add(QStringLiteral("servers"), m_client->server().toString()); if (ok && currentPage() == SettingsIdx) showPage(std::exchange(m_startPage, OverviewIdx)); }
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
