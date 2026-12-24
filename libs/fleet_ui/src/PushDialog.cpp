#include "updraft/fleet_ui/PushDialog.h"
#include "updraft/ui_style/InfoBubble.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet_ui/ScriptRun.h"
#include "updraft/keys/SigningKey.h"
#include "updraft/qt_convert/QtTime.h"
#include "updraft/sealed/SealedBox.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Url.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QLocale>
#include <QPointer>
#include <QApplication>
#include <QRegularExpressionValidator>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QVBoxLayout>
#include "updraft/qt_convert/QtVersion.h"

namespace updraft::fleet_ui {

using fleet::CommandAction;

namespace {
class GatedPage : public QWizardPage {
public:
    std::function<bool()> complete = [] { return true; };
    std::function<bool()> validate = [] { return true; };
    bool isComplete() const override { return complete(); }
    bool validatePage() override { return validate(); }
    void changed() { emit completeChanged(); }
};
QListWidgetItem *checkItem(QListWidget *l, const QString &text, const QString &data)
{
    auto *it = new QListWidgetItem(text, l);
    it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
    it->setCheckState(Qt::Unchecked);
    it->setData(Qt::UserRole, data);
    return it;
}
QStringList checked(const QListWidget *l)
{
    QStringList out;
    for (int i = 0; i < l->count(); ++i) if (l->item(i)->checkState() == Qt::Checked) out << l->item(i)->data(Qt::UserRole).toString();
    return out;
}
} // namespace

PushDialog::PushDialog(const QJsonArray &machines, qint64 lastSerial, QWidget *parent)
    : QWizard(parent), m_machines(machines), m_lastSerial(lastSerial), m_action(new QComboBox), m_product(new QComboBox), m_validFor(new QComboBox),
      m_versionBox(new QComboBox), m_licenseBox(new QComboBox), m_version(KnownValues::edit(m_versionBox, QStringLiteral("Version"), QStringLiteral("2.1.0"))), m_key(new QLineEdit), m_everyone(new QRadioButton(QStringLiteral("Every machine"))),
      m_groupsRadio(new QRadioButton(QStringLiteral("Host groups"))), m_pick(new QRadioButton(QStringLiteral("Chosen machines"))),
      m_groups(new QListWidget), m_machineList(new MachinePicker(QStringLiteral("Machines to send it to"), QStringLiteral("Search machines to send it to"))),
      m_for(new QLabel), m_others(new QPushButton(QStringLiteral("Change…"))), m_preview(new QLabel), m_review(new QLabel), m_problem(new QLabel),
      m_productLabel(new QLabel(QStringLiteral("Product"))), m_versionLabel(new QLabel(QStringLiteral("Version"))), m_override(new QCheckBox(QStringLiteral("Install even outside the maintenance window"))), m_license(KnownValues::edit(m_licenseBox, QStringLiteral("Licence you accept for a vendor installer"), QStringLiteral("None"))),
      m_cosign(new QCheckBox(QStringLiteral("Leave it waiting for a second person's signature"))), m_cosignNote(new QLabel)
{
    setWindowTitle(QStringLiteral("Push to machines"));
    m_action->setAccessibleName(QStringLiteral("Action"));
    m_product->setAccessibleName(QStringLiteral("Product"));
    m_validFor->setAccessibleName(QStringLiteral("Valid for"));
    setWizardStyle(QWizard::ClassicStyle);
    setOption(QWizard::NoBackButtonOnStartPage);
    setButtonText(QWizard::FinishButton, QStringLiteral("Sign and send"));
    resize(560, 460);

    // --- what
    auto *what = new GatedPage;
    what->setTitle(QStringLiteral("What should happen?"));
    m_action->addItem(QStringLiteral("Install a version"), int(CommandAction::Install));
    m_action->addItem(QStringLiteral("Roll back to the previous version"), int(CommandAction::Rollback));
    m_action->addItem(QStringLiteral("Check for updates now"), int(CommandAction::CheckNow));
    m_action->addItem(QStringLiteral("Pause updates"), int(CommandAction::Pause));
    m_action->addItem(QStringLiteral("Resume updates"), int(CommandAction::Resume));
    m_action->addItem(QStringLiteral("Run a script"), int(CommandAction::RunScript));
    m_action->addItem(QStringLiteral("Download a file"), int(CommandAction::Fetch));
    m_action->addItem(QStringLiteral("Network boot (install machines over PXE)"), int(CommandAction::Netboot));
    m_action->addItem(QStringLiteral("Software updates and packages"), int(CommandAction::Packages));
    m_action->addItem(QStringLiteral("Create virtual machines"), int(CommandAction::Vm));
    m_action->addItem(QStringLiteral("Collect files"), int(CommandAction::Collect));
    m_action->addItem(QStringLiteral("Restart the machine"), int(CommandAction::Restart));
    m_product->addItems(PushPlanner::products(machines));
    connect(m_product, &QComboBox::currentTextChanged, this, [this](const QString &p) { KnownValues::offer(m_versionBox, PushPlanner::versions(m_machines, p)); });
    KnownValues::offer(m_versionBox, PushPlanner::versions(machines, m_product->currentText()));
    KnownValues::offer(m_licenseBox, {"Apache-2.0", "BSD-3-Clause", "GPL-2.0-only", "GPL-3.0-only", "LGPL-3.0", "MIT", "MPL-2.0"});
    auto *form = new QFormLayout(what);
    m_for->setWordWrap(true);
    m_for->setTextFormat(Qt::PlainText);
    m_for->setAccessibleName(QStringLiteral("Machines it is for"));
    m_others->setAccessibleName(QStringLiteral("Change the machines it is for"));
    connect(m_others, &QPushButton::clicked, this, [this] { m_whoKnown = false; refresh(); });
    auto *known = m_knownRow = new QWidget;
    auto *kl = new QHBoxLayout(known);
    kl->setContentsMargins(0, 0, 0, 0);
    kl->addWidget(m_for, 1);
    kl->addWidget(m_others);
    form->addRow(known);
    form->addRow(QStringLiteral("Action"), m_action);
    form->addRow(m_productLabel, m_product);
    form->addRow(m_versionLabel, m_versionBox);
    form->addRow(scriptForm());
    form->addRow(fetchForm());
    form->addRow(netbootForm());
    form->addRow(packagesForm());
    form->addRow(vmsForm());
    form->addRow(collectForm());
    what->complete = [this] {
        const auto a = action();
        if (a == CommandAction::RunScript) return !m_scriptFile->text().trimmed().isEmpty();
        if (a == CommandAction::Fetch) return fetch().has_value();
        if (a == CommandAction::Netboot) return profiles(nullptr).has_value();
        if (a == CommandAction::Packages) return packages(nullptr).has_value();
        if (a == CommandAction::Vm) return vms(nullptr).has_value();
        if (a == CommandAction::Collect) return !collectNames().isEmpty() || !collectVms().isEmpty();
        return (!PushPlanner::needsProduct(a) || !m_product->currentText().isEmpty()) && (a != CommandAction::Install || QtVersion::parse(m_version->text().trimmed()).has_value());
    };
    addPage(what);

    // --- who
    auto *who = new GatedPage;
    m_whoPage = who;
    who->setTitle(QStringLiteral("Who should get it?"));
    m_everyone->setChecked(true);
    for (const QString &g : PushPlanner::groups(machines)) checkItem(m_groups, g, g);
    m_machineList->setMachines(machines);
    m_groups->setMaximumHeight(90);
    m_machineList->setMaximumHeight(170);
    m_preview->setWordWrap(true);
    m_preview->setAccessibleName(QStringLiteral("Who would receive this"));
    auto *wl = new QVBoxLayout(who);
    for (QWidget *w : std::initializer_list<QWidget *>{m_everyone, m_groupsRadio, m_groups, m_pick, m_machineList, m_preview}) wl->addWidget(w);
    who->complete = [this] { return !target().isEmpty(); };
    addPage(who);

    // --- review
    auto *rev = new GatedPage;
    rev->setTitle(QStringLiteral("Review and sign"));
    m_review->setWordWrap(true);
    m_validFor->addItem(QStringLiteral("1 hour"), 60);
    m_validFor->addItem(QStringLiteral("24 hours"), 24 * 60);
    m_validFor->addItem(QStringLiteral("7 days"), 7 * 24 * 60);
    m_validFor->setCurrentIndex(1);
    m_problem->setWordWrap(true);
    auto *rl = new QVBoxLayout(rev);
    m_reviewInfo = new ui_style::InfoBubble(QStringLiteral("this command"), {});
    rl->addLayout(ui_style::InfoBubble::beside(m_review, m_reviewInfo, true));
    m_confirm = new QCheckBox(QStringLiteral("I understand that this cannot be undone"));
    rl->addWidget(m_confirm);
    connect(m_vmsFile, &QLineEdit::textChanged, m_confirm, [this] {
        m_confirm->setChecked(false);
        if (!warnings().isEmpty()) m_validFor->setCurrentIndex(0);   // an hour: later, more would be lost than was agreed to
    });
    rl->addWidget(m_override);
    m_licenseLabel = new QLabel(QStringLiteral("Licence accepted"));
    m_licenseInfo = new ui_style::InfoBubble(QStringLiteral("the licence"), QStringLiteral("Only for a vendor's own installer whose release names a licence: you accept it for these machines."));
    auto *licenseRow = new QHBoxLayout;
    licenseRow->addWidget(m_licenseLabel);
    licenseRow->addWidget(m_licenseBox, 1);
    licenseRow->addWidget(m_licenseInfo);
    rl->addLayout(licenseRow);
    auto *rf = new QFormLayout;
    rf->addRow(QStringLiteral("Valid for"), m_validFor);
    rf->addRow(QStringLiteral("Signing key"), m_keyField = FileField::signingKey(m_key));
    rl->addLayout(rf);
    m_cosignNote->setWordWrap(true);
    m_cosignNote->setProperty("muted", true);
    m_cosignNote->setTextFormat(Qt::PlainText);
    m_cosignNote->setAccessibleName(QStringLiteral("About the second signature"));
    rl->addWidget(m_encrypt);
    rl->addWidget(m_cosign);
    rl->addWidget(m_cosignNote);
    m_showResults->setAccessibleName(QStringLiteral("Show the combined results after sending"));
    rl->addWidget(m_showResults);
    rl->addWidget(m_problem);
    rl->addStretch(1);
    rev->validate = [this] { return finish() && finishCosign(); };
    connect(m_action, &QComboBox::currentIndexChanged, this, [this] { m_cosign->setChecked(m_keys.needsCosign(action())); refreshCosign(); });
    connect(m_cosign, &QCheckBox::toggled, this, &PushDialog::refreshCosign);
    refreshCosign();
    addPage(rev);

    auto gate = [](QWizardPage *p) { return static_cast<GatedPage *>(p); };
    const auto changed = [this, what, who, gate] { refresh(); gate(what)->changed(); gate(who)->changed(); };
    connect(m_action, &QComboBox::currentIndexChanged, this, changed);
    connect(m_product, &QComboBox::currentIndexChanged, this, changed);
    connect(m_version, &QLineEdit::textChanged, this, changed);
    connect(m_scriptFile, &QLineEdit::textChanged, this, changed);
    connect(m_profilesFile, &QLineEdit::textChanged, this, changed);
    connect(m_vmsFile, &QLineEdit::textChanged, this, changed);
    for (PickList *l : {m_packageNames, m_collectNames, m_collectVms}) connect(l, &PickList::changed, this, changed);
    connect(m_until, &QDateEdit::dateChanged, this, changed);
    connect(m_packagesOp, &QComboBox::currentIndexChanged, this, changed);
    for (QLineEdit *e : {m_fetchUrl, m_fetchName, m_fetchSha, m_fetchSize}) connect(e, &QLineEdit::textChanged, this, changed);
    for (auto *r : {m_everyone, m_groupsRadio, m_pick}) connect(r, &QRadioButton::toggled, this, changed);
    connect(m_groups, &QListWidget::itemChanged, this, changed);
    connect(m_machineList, &MachinePicker::changed, this, changed);
    connect(this, &QWizard::currentIdChanged, this, [this](int) { refresh(); });
    refresh();
}

// The run-script fields: the script file, how to run it, and what must hold afterwards.
QWidget *PushDialog::scriptForm()
{
    m_scriptBox = new QWidget;
    m_scriptFile = new QLineEdit;
    m_interpreter = new QComboBox;
    for (const std::string &i : fleet::Script::interpreters()) m_interpreter->addItem(QString::fromStdString(i));
    m_interpreter->setAccessibleName(QStringLiteral("Interpreter"));
    ScriptFileLanguage::follow(m_scriptFile, m_interpreter);
    m_scriptArgs = new QLineEdit;
    m_scriptArgs->setPlaceholderText(QStringLiteral("--role web \"two words\""));
    m_scriptArgs->setAccessibleName(QStringLiteral("Script arguments"));
    m_timeout = new QSpinBox;
    m_timeout->setRange(1, fleet::Script::kMaxTimeoutSec / 60);
    m_timeout->setValue(fleet::Script::kDefaultTimeoutSec / 60);
    m_timeout->setSuffix(QStringLiteral(" min"));
    m_timeout->setAccessibleName(QStringLiteral("Time limit"));
    m_checks = new ChecksEdit;
    auto *f = new QFormLayout(m_scriptBox);
    f->setContentsMargins(0, 0, 0, 0);
    f->addRow(QStringLiteral("Script"), FileField::row(m_scriptFile, QStringLiteral("script"), QStringLiteral("Script file")));
    f->addRow(QStringLiteral("Interpreter"), m_interpreter);
    f->addRow(QStringLiteral("Arguments"), m_scriptArgs);
    f->addRow(QStringLiteral("Time limit"), m_timeout);
    f->addRow(QStringLiteral("Checks"), m_checks);
    return m_scriptBox;
}

PushDialog::~PushDialog()
{
    if (m_hasher.joinable()) m_hasher.join();
}

// "2 profile(s): lab01 (windows, arm64), web01 (debian, amd64)": what each machine gets, before it is signed.
QString PushDialog::profilesSummary(const fleet::Netboot &n)
{
    QStringList each;
    for (const auto &p : n.profiles)
        each << QStringLiteral("%1 (%2, %3)").arg(QString::fromStdString(p.hostname), QString::fromStdString(fleet::Netboot::kindName(p.kind)),
                                                  QString::fromStdString(fleet::Netboot::archName(p.arch)));
    return QStringLiteral("%1 profile(s): %2").arg(n.profiles.size()).arg(each.join(QStringLiteral(", ")));
}

// The netboot fields: a profiles file (written by hand, or started with "updraftctl fleet netboot example"); the
// boot server it goes to serves those profiles in place of whatever it served before.
QWidget *PushDialog::netbootForm()
{
    m_netbootBox = new QWidget;
    m_profilesFile = new QLineEdit;
    m_profilesNote = new QLabel;
    m_profilesNote->setProperty("muted", true);
    m_profilesNote->setWordWrap(true);
    m_profilesNote->setAccessibleName(QStringLiteral("Boot profiles note"));
    auto *row = FileField::row(m_profilesFile, QStringLiteral("boot-profiles"), QStringLiteral("Boot profiles file"), QStringLiteral("Boot profiles (*.json)"));
    row->addWidget(new ui_style::InfoBubble(QStringLiteral("boot profiles"),
        QStringLiteral("Send it to the boot server: a machine whose owner turned netboot on. Each listed machine installs once; an empty list clears them.")));
    auto *f = new QFormLayout(m_netbootBox);
    f->setContentsMargins(0, 0, 0, 0);
    f->addRow(QStringLiteral("Profiles"), row);
    f->addRow(m_profilesNote);
    return m_netbootBox;
}

std::optional<fleet::Netboot> PushDialog::profiles(QString *why) const
{
    const QString path = m_profilesFile->text().trimmed();
    fleet::Netboot n;
    std::string err;
    if (!path.isEmpty() && fleet::ProfilesFile::read(path.toStdString(), &n, &err)) return n;
    if (why) *why = path.isEmpty() ? QStringLiteral("Choose a boot profiles file.") : QString::fromStdString(err);
    return std::nullopt;
}

// The OS packages fields: what to do, the names machines report for it, and the day a hold ends. The machines' owners
// decide what may be touched; the command never widens that.
QWidget *PushDialog::packagesForm()
{
    using Op = fleet::Packages::Op;
    m_packagesBox = new QWidget;
    m_packagesOp = new QComboBox;
    for (const auto &[label, op] : {std::pair{"Install software", Op::Install}, {"Remove software", Op::Remove}, {"Update software", Op::Upgrade},
                                    {"Update the operating system", Op::SystemUpdate}, {"Hold back Windows updates", Op::HoldUpdates},
                                    {"Release Windows updates", Op::ReleaseUpdates}, {"Refresh the package lists", Op::Refresh}})
        m_packagesOp->addItem(QString::fromUtf8(label), int(op));
    m_packagesOp->setAccessibleName(QStringLiteral("Package operation"));
    m_packageNames = new PickList(QStringLiteral("Package names"));
    m_until = new QDateEdit(QDate::currentDate().addDays(14));
    m_until->setCalendarPopup(true);
    m_until->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));
    m_until->setMinimumDate(QDate::currentDate().addDays(1));
    m_until->setMaximumDate(QDate::currentDate().addDays(365));
    m_until->setAccessibleName(QStringLiteral("Hold until"));
    m_untilLabel = new QLabel(QStringLiteral("Until"));
    m_namesLabel = new QLabel(QStringLiteral("Names"));
    m_packagesInfo = new ui_style::InfoBubble(QStringLiteral("this operation"), {});
    auto *f = new QFormLayout(m_packagesBox);
    f->setContentsMargins(0, 0, 0, 0);
    f->addRow(QStringLiteral("Operation"), ui_style::InfoBubble::beside(m_packagesOp, m_packagesInfo, true));
    f->addRow(m_namesLabel, m_packageNames);
    f->addRow(m_untilLabel, m_until);
    connect(m_packagesOp, &QComboBox::currentIndexChanged, this, &PushDialog::packagesOpChanged);
    packagesOpChanged();
    return m_packagesBox;
}

void PushDialog::packagesOpChanged()
{
    using Op = fleet::Packages::Op;
    static const QMap<Op, QString> about{
        {Op::Install, QStringLiteral("Ticked names are ones machines report. Add any other, or name=version for one version. Needs os_packages on the machine, with these names allowed.")},
        {Op::Remove, QStringLiteral("Needs os_packages on the machine, with these names and removing allowed.")},
        {Op::Upgrade, QStringLiteral("Updates the chosen packages where they are installed. With none chosen, installs every waiting update, which needs os_packages.upgrade.")},
        {Op::SystemUpdate, QStringLiteral("Uses Windows Update, macOS' softwareupdate or the Linux package manager. Needs os_updates on the machine, and never restarts it. "
                                          "Updates of macOS itself need somebody at the Mac.\n\nChosen KB numbers are installed now even while they are held back (Windows only).")},
        {Op::HoldUpdates, QStringLiteral("Windows only. With none chosen, everything is held for up to 35 days. Needs os_updates.hold on the machine.\n\nA hold ends by itself on its day.")},
        {Op::ReleaseUpdates, QStringLiteral("Windows only. With none chosen, everything this agent holds back is released. A pause somebody else set stays.")},
        {Op::Refresh, QStringLiteral("Fetches the package manager's lists again. Installs nothing.")},
    };
    const auto op = Op(m_packagesOp->currentData().toInt());
    m_packagesInfo->setExplanation(about.value(op));
    m_packageNames->setEnabled(fleet::Packages::takesNames(op));
    m_packageNames->setVisible(fleet::Packages::takesNames(op));
    m_namesLabel->setVisible(fleet::Packages::takesNames(op));
    m_namesLabel->setText(fleet::Packages::takesKbs(op) ? QStringLiteral("Updates") : QStringLiteral("Names"));
    m_packageNames->setHint(fleet::Packages::needsNames(op) ? QStringLiteral("Another name") : fleet::Packages::takesKbs(op) ? QStringLiteral("All, or a KB number") : QStringLiteral("All, or a name"));
    m_packageNames->offer(PushPlanner::packageChoices(m_machines, op));
    m_until->setVisible(op == Op::HoldUpdates);
    m_untilLabel->setVisible(op == Op::HoldUpdates);
}

std::optional<fleet::Packages> PushDialog::packages(QString *why) const
{
    fleet::Packages p;
    p.op = fleet::Packages::Op(m_packagesOp->currentData().toInt());
    if (fleet::Packages::takesNames(p.op)) p.packages = PushPlanner::packageRefs(fleet::Packages::takesKbs(p.op) ? m_packageNames->text().toUpper() : m_packageNames->text());
    if (p.op == fleet::Packages::Op::HoldUpdates) p.until = m_until->date().toString(Qt::ISODate).toStdString();
    std::string err;
    if (fleet::Packages::read(fleet::Packages::toJson(p), &p, &err)) return p;
    if (why) *why = QString::fromStdString(err);
    return std::nullopt;
}

// The names of the machines' own lists of files; which files those are, only their owners say.
QWidget *PushDialog::collectForm()
{
    m_collectBox = new QWidget;
    m_collectNames = new PickList(QStringLiteral("Names of the file lists"));
    m_collectNames->setHint(QStringLiteral("Another list"));
    m_collectNames->offer(PushPlanner::factWords(m_machines, QStringLiteral("collect.lists")));
    m_collectVms = new PickList(QStringLiteral("VMs to picture"));
    m_collectVms->setHint(QStringLiteral("Another VM"));
    m_collectVms->offer(PushPlanner::factKeys(m_machines, QStringLiteral("vm."), {QString()}));
    auto *f = new QFormLayout(m_collectBox);
    f->setContentsMargins(0, 0, 0, 0);
    f->addRow(QStringLiteral("File lists"), ui_style::InfoBubble::beside(m_collectNames, QStringLiteral("Collect files"),
        QStringLiteral("The lists owners named in collect.entries. An owner decides which files a list holds; the command cannot name a path. Long logs are cut to "
                       "their newest part."), true));
    f->addRow(QStringLiteral("VM pictures"), ui_style::InfoBubble::beside(m_collectVms, QStringLiteral("VM pictures"),
        QStringLiteral("What the screen of each VM shows now. Needs vms.pictures on the machine that runs them; VMware Fusion, libvirt and VirtualBox only."), true));
    return m_collectBox;
}

QStringList PushDialog::collectNames() const
{
    QStringList names = m_collectNames->text().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    names.removeDuplicates();
    const bool fine = names.size() <= qsizetype(fleet::Collect::kMaxNames) && std::all_of(names.begin(), names.end(), [](const QString &n) { return fleet::Collect::validName(n.toStdString()); });
    return fine ? names : QStringList();
}

QStringList PushDialog::collectVms() const
{
    const QStringList names = m_collectVms->chosen();
    const bool fine = std::all_of(names.begin(), names.end(), [](const QString &n) { return fleet::Vms::validName(n.toStdString()); });
    return fine && names.size() <= qsizetype(fleet::Collect::kMaxNames) ? names : QStringList();
}

fleet::Collect PushDialog::collectChoice() const
{
    fleet::Collect c;
    for (const QString &n : collectNames()) c.names.push_back(n.toStdString());
    for (const QString &n : collectVms()) c.vms.push_back(n.toStdString());
    return c;
}

std::optional<fleet::Collect> PushDialog::collect(QString *why) const
{
    const auto key = keys::SigningKey::load(this->key());
    const auto sealTo = sealed::SealedBox::keysFor(key.key);
    if (!sealTo) { *why = QString::fromStdString(key.error); return std::nullopt; }
    fleet::Collect c;
    for (const QString &n : collectNames()) c.names.push_back(n.toStdString());
    for (const QString &n : collectVms()) c.vms.push_back(n.toStdString());
    c.sealTo = sealTo->publicKey;
    return c;
}

// The VM fields: a VM list (written by hand, or started with "updraftctl fleet vm example"), sent to a VM host.
QWidget *PushDialog::vmsForm()
{
    m_vmsBox = new QWidget;
    m_vmsFile = new QLineEdit;
    m_vmsNote = new QLabel;
    m_vmsNote->setProperty("muted", true);
    m_vmsNote->setWordWrap(true);
    m_vmsNote->setAccessibleName(QStringLiteral("Virtual machines note"));
    auto *row = FileField::row(m_vmsFile, QStringLiteral("vms"), QStringLiteral("Virtual machines file"), QStringLiteral("Virtual machines (*.json)"));
    row->addWidget(new ui_style::InfoBubble(QStringLiteral("virtual machines"),
        QStringLiteral("Send it to a VM host: a machine whose owner turned vms on, with VMware Fusion, UTM, Tart, libvirt, Hyper-V or VirtualBox, or one that may use a Proxmox VE server. It touches only the VMs it created itself.")));
    auto *f = new QFormLayout(m_vmsBox);
    f->setContentsMargins(0, 0, 0, 0);
    f->addRow(QStringLiteral("VMs"), row);
    f->addRow(m_vmsNote);
    return m_vmsBox;
}

std::optional<fleet::Vms> PushDialog::vms(QString *why) const
{
    const QString path = m_vmsFile->text().trimmed();
    std::string err;
    const auto text = path.isEmpty() ? std::nullopt : base::Fs::readFile(path.toStdString(), 1 << 20, &err);
    const auto json = text ? base::Json::parse(*text, &err) : std::nullopt;
    fleet::Vms v;
    if (json && fleet::Vms::read(json->isObject() ? (*json)["vms"] : *json, &v, &err)) return v;
    if (why) *why = path.isEmpty() ? QStringLiteral("Choose a virtual machines file.") : QString::fromStdString(err);
    return std::nullopt;
}

// The fetch fields: where the file is and its identity (SHA-256 and size), typed in or taken from a local copy.
QWidget *PushDialog::fetchForm()
{
    m_fetchBox = new QWidget;
    m_fetchUrl = new QLineEdit;
    m_fetchUrl->setPlaceholderText(QStringLiteral("https://mirror.example.com/ubuntu-24.04-server-amd64.iso"));
    m_fetchUrl->setAccessibleName(QStringLiteral("Download address"));
    m_fetchName = new QLineEdit;
    m_fetchName->setPlaceholderText(QStringLiteral("From the address"));
    m_fetchName->setAccessibleName(QStringLiteral("File name"));
    m_fetchSha = new QLineEdit;
    m_fetchSha->setPlaceholderText(QStringLiteral("64 hexadecimal digits"));
    m_fetchSha->setAccessibleName(QStringLiteral("SHA-256"));
    m_fetchSha->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[0-9a-fA-F]{0,64}")), m_fetchSha));
    m_fetchSize = new QLineEdit;
    m_fetchSize->setPlaceholderText(QStringLiteral("Bytes"));
    m_fetchSize->setAccessibleName(QStringLiteral("Size in bytes"));
    m_fetchSize->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[0-9]{0,12}")), m_fetchSize));
    auto *local = new QPushButton(QStringLiteral("From a local copy…"));
    local->setAccessibleName(QStringLiteral("Take SHA-256 and size from a local copy"));
    connect(local, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getOpenFileName(this, QStringLiteral("Local copy of the file"));
        if (!f.isEmpty()) hashLocalCopy(f);
    });
    m_fetchNote = new QLabel;
    m_fetchNote->setProperty("muted", true);
    m_fetchNote->setWordWrap(true);
    m_fetchNote->setAccessibleName(QStringLiteral("Download note"));
    auto *shaRow = new QHBoxLayout;
    shaRow->addWidget(m_fetchSha, 1);
    shaRow->addWidget(local);
    auto *f = new QFormLayout(m_fetchBox);
    f->setContentsMargins(0, 0, 0, 0);
    f->addRow(QStringLiteral("Address"), m_fetchUrl);
    f->addRow(QStringLiteral("File name"), m_fetchName);
    f->addRow(QStringLiteral("SHA-256"), shaRow);
    f->addRow(QStringLiteral("Size"), m_fetchSize);
    f->addRow(m_fetchNote);
    return m_fetchBox;
}

void PushDialog::hashLocalCopy(const QString &path)
{
    if (m_hasher.joinable()) m_hasher.join();
    m_fetchNote->setText(QStringLiteral("Reading %1…").arg(QFileInfo(path).fileName()));
    QPointer<PushDialog> self(this);
    m_hasher = std::thread([self, path = path.toStdString()] {
        std::int64_t size = 0;
        const auto digest = base::Sha256::file(path, &size);
        const QString hex = digest ? QString::fromStdString(base::Crypto::toHex(*digest)) : QString();
        QMetaObject::invokeMethod(qApp, [self, hex, size] {
            if (!self) return;
            if (hex.isEmpty()) { self->m_fetchNote->setText(QStringLiteral("That file could not be read.")); return; }
            self->m_fetchSha->setText(hex);
            self->m_fetchSize->setText(QString::number(size));
            self->m_fetchNote->setText(QStringLiteral("SHA-256 and size taken from the local copy."));
        }, Qt::QueuedConnection);
    });
}

QString PushDialog::fetchName() const
{
    if (!m_fetchName->text().trimmed().isEmpty()) return m_fetchName->text().trimmed();
    const auto u = base::Url::parse(m_fetchUrl->text().trimmed().toStdString());
    const std::string path = u ? u->path() : std::string();
    return QString::fromStdString(base::Url::percentDecode(path.substr(path.find_last_of('/') + 1)));
}

std::optional<fleet::Fetch> PushDialog::fetch() const
{
    fleet::Fetch f;
    f.url = m_fetchUrl->text().trimmed().toStdString();
    f.name = fetchName().toStdString();
    f.sha256 = m_fetchSha->text().trimmed().toLower().toStdString();
    f.size = m_fetchSize->text().toLongLong();
    const bool ok = fleet::Fetch::validUrl(f.url) && fleet::Fetch::validName(f.name) && f.sha256.size() == 64 && f.size > 0 && f.size <= fleet::Fetch::kMaxSize;
    return ok ? std::optional(f) : std::nullopt;
}

std::optional<fleet::Script> PushDialog::script(QString *why) const
{
    std::string err;
    const auto body = base::Fs::readFile(m_scriptFile->text().trimmed().toStdString(), fleet::Script::kMaxBody + 1, &err);
    if (!body) { *why = QStringLiteral("Cannot read the script: %1").arg(QString::fromStdString(err)); return std::nullopt; }
    const auto checks = PushPlanner::parseChecks(m_checks->toPlainText(), why);
    if (!checks) return std::nullopt;
    fleet::Script s;
    s.body = *body;
    s.interpreter = m_interpreter->currentText().toStdString();
    s.args = base::Process::splitCommand(m_scriptArgs->text().toStdString());
    s.timeoutSec = m_timeout->value() * 60;
    s.checks = *checks;
    return s;
}

CommandAction PushDialog::action() const { return CommandAction(m_action->currentData().toInt()); }

PushTarget PushDialog::target() const
{
    PushTarget t;
    t.all = m_everyone->isChecked();
    if (m_groupsRadio->isChecked()) t.groups = QtText::toStd(checked(m_groups));
    if (m_pick->isChecked()) t.machines = QtText::toStd(m_machineList->chosen());
    return t;
}

void PushDialog::preset(CommandAction a, const QString &product, const QString &version)
{
    m_action->setCurrentIndex(m_action->findData(int(a)));
    if (!product.isEmpty()) {
        if (m_product->findText(product) < 0) m_product->addItem(product);
        m_product->setCurrentText(product);
    }
    m_version->setText(version);
}

void PushDialog::presetPackages(const fleet::Packages &p)
{
    m_packagesOp->setCurrentIndex(m_packagesOp->findData(int(p.op)));
    m_packageNames->setText(PushPlanner::packageNames(p));
    if (!p.until.empty()) m_until->setDate(QDate::fromString(QString::fromStdString(p.until), Qt::ISODate));
}

void PushDialog::presetMachines(const QStringList &ids)
{
    m_pick->setChecked(true);
    m_machineList->choose(ids);
    m_whoKnown = !m_machineList->chosen().isEmpty();
    refresh();
}

int PushDialog::nextId() const
{
    const QList<int> ids = pageIds();
    return m_whoKnown && currentId() == ids.first() ? ids.last() : QWizard::nextId();
}

// A group or machine that is no longer known is left out: never does the choice become wider than it was.
void PushDialog::presetTarget(const PushTarget &t)
{
    if (t.all) return m_everyone->setChecked(true);
    if (t.groups.empty()) return presetMachines(QtText::fromStd(t.machines));
    const QStringList groups = QtText::fromStd(t.groups);
    for (int i = 0; i < m_groups->count(); ++i) m_groups->item(i)->setCheckState(groups.contains(m_groups->item(i)->data(Qt::UserRole).toString()) ? Qt::Checked : Qt::Unchecked);
    m_groupsRadio->setChecked(true);
}

void PushDialog::refresh()
{
    const CommandAction a = action();
    const bool needs = PushPlanner::needsProduct(a);
    m_product->setVisible(needs);
    m_productLabel->setVisible(needs);
    m_versionBox->setVisible(a == CommandAction::Install);
    m_versionLabel->setVisible(a == CommandAction::Install);
    m_override->setVisible(a == CommandAction::Install);
    m_licenseBox->setVisible(a == CommandAction::Install);
    m_licenseInfo->setVisible(a == CommandAction::Install);
    m_licenseLabel->setVisible(a == CommandAction::Install);
    m_scriptBox->setVisible(a == CommandAction::RunScript);
    m_fetchBox->setVisible(a == CommandAction::Fetch);
    m_netbootBox->setVisible(a == CommandAction::Netboot);
    m_packagesBox->setVisible(a == CommandAction::Packages);
    m_vmsBox->setVisible(a == CommandAction::Vm);
    m_collectBox->setVisible(a == CommandAction::Collect);
    const QStringList lost = warnings();
    m_confirm->setVisible(!lost.isEmpty());
    m_groups->setEnabled(m_groupsRadio->isChecked());
    m_machineList->setEnabled(m_pick->isChecked());
    m_knownRow->setVisible(m_whoKnown);
    const QStringList names = m_machineList->names();
    m_for->setText(QStringLiteral("For: %1").arg(names.size() > 6 ? QStringLiteral("%1 and %2 more").arg(names.mid(0, 6).join(QStringLiteral(", "))).arg(names.size() - 6) : names.join(QStringLiteral(", "))));
    m_for->setToolTip(names.join(u'\n').toHtmlEscaped());
    const PushTarget t = target();
    const PushPlan plan = PushPlanner::plan(m_machines, a, m_product->currentText(), m_version->text().trimmed(), t);
    const bool chosen = !t.isEmpty();
    QString text = chosen ? PushPlanner::summary(plan) : QStringLiteral("Choose who should receive it.");
    for (int i = 0; i < qMin<qsizetype>(plan.skipped.size(), 3); ++i) text += QStringLiteral("\n• %1: %2").arg(plan.skipped[i].name, plan.skipped[i].reason);
    if (plan.skipped.size() > 3) text += QStringLiteral("\n• and %1 more").arg(plan.skipped.size() - 3);
    m_preview->setText(text);
    QString what = m_action->currentText();
    if (a == CommandAction::Install) what = QStringLiteral("Install %1 %2").arg(m_product->currentText(), m_version->text().trimmed());
    else if (a == CommandAction::Rollback) what = QStringLiteral("Roll %1 back to its previous version").arg(m_product->currentText());
    else if (a == CommandAction::RunScript)
        what = QStringLiteral("Run %1 with %2 (at most %3 min)")
                   .arg(QFileInfo(m_scriptFile->text().trimmed()).fileName(), m_interpreter->currentText()).arg(m_timeout->value());
    else if (a == CommandAction::Fetch) {
        const auto u = base::Url::parse(m_fetchUrl->text().trimmed().toStdString());
        what = QStringLiteral("Download %1 (%2) from %3 into each machine's downloads folder")
                   .arg(fetchName(), QLocale().formattedDataSize(m_fetchSize->text().toLongLong(), 1, QLocale::DataSizeTraditionalFormat),
                        QString::fromStdString(u ? u->host() : std::string()));
    }
    else if (a == CommandAction::Netboot) {
        QString why;
        const auto n = profiles(&why);
        QStringList hosts;
        for (const auto &p : n ? n->profiles : std::vector<fleet::BootProfile>{}) hosts << QString::fromStdString(p.hostname);
        what = !n ? why
             : hosts.isEmpty() ? QStringLiteral("Clear the boot server's profiles: every machine boots its own disk.")
             : QStringLiteral("Network boot %1 machine(s): %2")
                   .arg(hosts.size()).arg(hosts.join(QStringLiteral(", ")));
        if (n) m_profilesNote->setText(hosts.isEmpty() ? QStringLiteral("No profiles: this clears them.") : profilesSummary(*n));
    }
    else if (a == CommandAction::Packages || a == CommandAction::Vm) what = describeSpecial(a);
    else if (a == CommandAction::Collect) what = QStringLiteral("Collect: %1").arg(QString::fromStdString(collectChoice().describe()));
    else if (a == CommandAction::Restart) what = QStringLiteral("Restart the machine. Unsaved work there can be lost.");
    m_encrypt->setVisible(a == CommandAction::RunScript);
    m_encrypt->setTarget(target());
    m_reviewInfo->setExplanation(takenBy(a) + QStringLiteral("The command is signed here with your key. The server only relays it; machines verify the signature first."));
    m_review->setText(QStringLiteral("<b>%1</b><br>%2")
                          .arg(what.toHtmlEscaped(), PushPlanner::summary(plan).toHtmlEscaped()) +
                      (m_pick->isChecked() ? QStringLiteral("<br>") + m_for->text().toHtmlEscaped() : QString()) +
                      (lost.isEmpty() ? QString() : QStringLiteral("<br><br><b>%1</b>").arg(lost.join(QStringLiteral("\n")).toHtmlEscaped().replace(u'\n', QStringLiteral("<br>")))));
}

std::optional<BuiltCommand> PushDialog::buildSpecial() const
{
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const int minutes = m_validFor->currentData().toInt();
    QString why;
    const auto failed = [&why] { return BuiltCommand{std::nullopt, why.toStdString()}; };
    switch (action()) {
    case CommandAction::Netboot: {
        const auto n = profiles(&why);
        return n ? PushPlanner::buildNetboot(*n, target(), now, m_lastSerial, minutes) : failed();
    }
    case CommandAction::Fetch: {
        const auto f = fetch();
        why = QStringLiteral("Give the address, the SHA-256 and the size of the file.");
        return f ? PushPlanner::buildFetch(*f, target(), now, m_lastSerial, minutes) : failed();
    }
    case CommandAction::Packages: {
        const auto p = packages(&why);
        return p ? PushPlanner::buildPackages(*p, target(), now, m_lastSerial, minutes) : failed();
    }
    case CommandAction::Vm: {
        const auto v = vms(&why);
        return v ? PushPlanner::buildVms(*v, target(), now, m_lastSerial, minutes) : failed();
    }
    case CommandAction::Collect: {
        const auto c = collect(&why);
        return c ? fleet::CommandBuilder::buildCollect(*c, target(), QtTime::toStd(now), m_lastSerial, minutes) : failed();
    }
    default: return std::nullopt;
    }
}

QStringList PushDialog::warnings() const
{
    QStringList out;
    const auto v = action() == CommandAction::Vm ? vms(nullptr) : std::nullopt;
    for (const auto &e : v ? v->vms : std::vector<fleet::VmEntry>{})
        if (const std::string w = fleet::Vms::warning(e); !w.empty()) out << QString::fromStdString(w);
    return out;
}

QString PushDialog::describeSpecial(CommandAction a)
{
    QString why;
    if (a == CommandAction::Packages) {
        const auto p = packages(&why);
        if (!p) return why;
        const QString what = QString::fromStdString(fleet::Packages::describe(*p));
        const bool updates = p->op == fleet::Packages::Op::Upgrade || p->op == fleet::Packages::Op::SystemUpdate;
        if (p->op == fleet::Packages::Op::HoldUpdates) return what + QStringLiteral(". Security fixes wait too.");
        return updates ? what + QStringLiteral(". Services may restart.") : what;
    }
    const auto v = vms(&why);
    if (!v) return why;
    QStringList lines;
    for (const auto &e : v->vms) lines << QString::fromStdString(fleet::Vms::describe(e) + (e.hypervisor.empty() ? "" : " on " + e.hypervisor));
    m_vmsNote->setText(QStringLiteral("%1 virtual machine(s): %2").arg(lines.size()).arg(lines.join(QStringLiteral(", "))));
    return lines.join(QStringLiteral("; "));
}

// Which machines act on such a command, and what comes back.
QString PushDialog::takenBy(CommandAction a)
{
    static const QMap<CommandAction, QString> words{
        {CommandAction::Install, QStringLiteral("An install whose health check fails is rolled back.")},
        {CommandAction::RunScript, QStringLiteral("Only machines whose owner turned scripts on run it. The output comes back here.")},
        {CommandAction::Fetch, QStringLiteral("Only machines whose owner turned downloads on and listed that host take it. The file is checked against its SHA-256; progress comes back here.")},
        {CommandAction::Netboot, QStringLiteral("Only a boot server whose owner turned netboot on takes it. Each machine installs once, then boots its local disk; the command is applied when every installer has called back.")},
        {CommandAction::Packages, QStringLiteral("Only machines whose owner allows this take it (os_packages, or os_updates for the operating system). The result says what is installed, or still waiting, afterwards.")},
        {CommandAction::Vm, QStringLiteral("Only a VM host whose owner turned vms on takes it. It touches only the VMs it created itself.")},
        {CommandAction::Collect, QStringLiteral("Only machines whose owner turned collect on and listed these names take it. The files are sealed to your signing key: the fleet "
                                                "server cannot read them, and you need that key to save them.")},
        {CommandAction::Restart, QStringLiteral("Only machines whose owner turned restart on take it. The owner's settings say when it may happen and how long the person at the "
                                                "machine can put it off; they are warned first. The command is applied once the machine has started again.")},
    };
    const QString w = words.value(a);
    return w.isEmpty() ? w : w + QStringLiteral("\n\n");
}

void PushDialog::setKeys(const fleet::CommandKeys &keys)
{
    m_keys = keys;
    m_cosign->setChecked(m_keys.needsCosign(action()));
    refreshCosign();
}

void PushDialog::refreshCosign()
{
    m_encrypt->setCosigned(m_cosign->isChecked());
    const bool needed = m_keys.needsCosign(action());
    m_cosignNote->setText(needed && !m_cosign->isChecked() ? QStringLiteral("Needs two signatures: machines with your list of keys will refuse it.")
                          : needed ? QStringLiteral("Needs two signatures: it waits for another person.")
                          : m_cosign->isChecked() ? QStringLiteral("Waits for another person. Only machines with a list of operators' keys take it.")
                                                  : QString());
    m_cosignNote->setVisible(!m_cosignNote->text().isEmpty());
    setButtonText(QWizard::FinishButton, m_cosign->isChecked() ? QStringLiteral("Sign first") : QStringLiteral("Sign and send"));
}

bool PushDialog::finishCosign()
{
    if (!m_cosign->isChecked()) return true;
    const auto key = keys::SigningKey::load(this->key());
    const std::string why = m_keys.empty() ? std::string()
                                           : m_keys.signingProblem(m_command->action, fleet::KeyFingerprint::of(fleet::CommandSigner::publicKeyOf(key.key)), true);
    const auto built = why.empty() ? fleet::CommandBuilder::cosigned({m_command, {}}) : BuiltCommand{std::nullopt, why};
    m_command = built.command;
    m_problem->setText(QString::fromStdString(built.error));
    return m_command.has_value();
}

bool PushDialog::finish()
{
    m_problem->clear();
    if (!warnings().isEmpty() && !m_confirm->isChecked()) {
        m_problem->setText(QStringLiteral("Tick the box to say you understand what is lost."));
        return false;
    }
    if (encrypted() && m_encrypt->blocked()) { m_problem->setText(QStringLiteral("It can't be encrypted for these machines.")); return false; }
    const auto key = keys::SigningKey::load(this->key());
    if (!key.ok()) { m_problem->setText(QString::fromStdString(key.error)); return false; }
    QString why;
    std::optional<fleet::Script> s;
    if (action() == CommandAction::RunScript && !(s = script(&why))) { m_problem->setText(why); return false; }
    if (const auto special = buildSpecial()) {
        if (!special->command) { m_problem->setText(QString::fromStdString(special->error)); return false; }
        m_command = special->command;
        return true;
    }
    const auto built = s ? PushPlanner::buildScript(*s, target(), QDateTime::currentDateTimeUtc(), m_lastSerial, m_validFor->currentData().toInt())
                         : PushPlanner::build(action(), m_product->currentText(), m_version->text(), target(), m_override->isChecked(), QDateTime::currentDateTimeUtc(),
                                              m_lastSerial, m_validFor->currentData().toInt(), m_license->text());
    if (!built.command) { m_problem->setText(QString::fromStdString(built.error)); return false; }
    m_command = built.command;
    return true;
}

} // namespace updraft::fleet_ui
