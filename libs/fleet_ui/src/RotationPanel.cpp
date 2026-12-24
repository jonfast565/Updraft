#include "updraft/fleet_ui/RotationPanel.h"

#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/CommandKeys.h"
#include "updraft/fleet_ui/DialogParts.h"
#include "updraft/github/Release.h"
#include "updraft/keys/KeyBackup.h"
#include "updraft/ui_style/InfoBubble.h"

#include <QClipboard>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHeaderView>
#include <QInputDialog>
#include <QMessageBox>
#include <QPointer>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

using keys::KeyRing;
using keys::RecoveryCode;
using keys::Role;
using rotation::Holdup;
using rotation::RotationRecord;
using rotation::Stage;
using rotation::Status;
using ui_style::InfoBubble;
using ui_style::Tone;

namespace {
constexpr int kId = Qt::UserRole, kMachine = Qt::UserRole + 1;
QString q(const std::string &s) { return QString::fromStdString(s); }
QString shortOf(const std::string &key) { return q(fleet::KeyFingerprint::shortForm(fleet::KeyFingerprint::of(key))); }
}

// ---- setting it up -------------------------------------------------------------------------------------------------------

RotationSetupDialog::RotationSetupDialog(const RotationRecord &before, const QString &server, const publish::Destination &to, QWidget *parent)
    : QDialog(parent), m_server(server.toStdString()), m_before(before.recovery), m_to(to), m_code(new QLineEdit(q(RecoveryCode::make()))), m_typed(DialogParts::field(QStringLiteral("The recovery code again"))),
      m_repos(new QLineEdit), m_keep(new QCheckBox(QStringLiteral("Keep the recovery code I have"))), m_backup(new packager_ui::PathEdit(packager_ui::PathEdit::For::Folder, QStringLiteral("Folder for the backup"))),
      m_silent(new QComboBox), m_problem(DialogParts::callout()), m_ok(DialogParts::button(QStringLiteral("Set up"), true))
{
    setWindowTitle(QStringLiteral("Change the signing key every %1 days").arg(rotation::KeyRotation::kDays));
    setMinimumWidth(620);
    m_code->setReadOnly(true);
    m_code->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_typed->setFont(m_code->font());
    m_code->setAccessibleName(QStringLiteral("Recovery code"));
    m_repos->setAccessibleName(QStringLiteral("Repositories with releases"));
    m_repos->setPlaceholderText(QStringLiteral("acme/app, acme/tools"));
    m_repos->setText(q(base::Text::join(before.repos, ", ")));
    m_silent->setAccessibleName(QStringLiteral("Machines that never report"));
    m_silent->addItem(QStringLiteral("Choose…"), -1);
    m_silent->addItem(QStringLiteral("There are none"), 0);
    m_silent->addItem(QStringLiteral("There are some"), 1);
    if (before.on) m_silent->setCurrentIndex(before.silent ? 2 : 1);
    if (!before.backup.empty()) m_backup->setPath(QFileInfo(q(before.backup)).path());
    m_keep->setChecked(!m_before.empty());
    m_keep->setVisible(!m_before.empty());
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->addRow(QString(), m_keep);
    form->addRow(QStringLiteral("Write this down"), InfoBubble::beside(m_code, QStringLiteral("the recovery code"), QStringLiteral("Only this code opens the backup of your keys. It is not saved anywhere and not shown again. Keep it on paper, away from this computer."), true));
    form->addRow(QStringLiteral("Type it again"), m_typed);
    form->addRow(QStringLiteral("Backup folder"), InfoBubble::beside(m_backup, QStringLiteral("the backup"), QStringLiteral("An encrypted file with all your signing keys, written again before each new key is used. A synced folder or another disk is best."), true));
    form->addRow(QStringLiteral("Releases on GitHub"), InfoBubble::beside(m_repos, QStringLiteral("releases"), QStringLiteral("The repositories your products are released in. Old releases stay installable after the change only if they are found. Those in the update folder are found without this."), true));
    form->addRow(QStringLiteral("Machines that never report"), InfoBubble::beside(m_silent, QStringLiteral("machines that never report"), QStringLiteral("Clients for Windows 95 to 7 and old Macs, and agents with reporting switched off. Nobody can see whether they know the new key, so the old one is then retired only when you say so."), false));
    auto *cancel = DialogParts::button(QStringLiteral("Cancel"));
    auto *l = new QVBoxLayout(this);
    l->addLayout(form);
    l->addWidget(m_problem);
    l->addLayout(DialogParts::right({cancel, m_ok}));
    const auto code = [this, form] { for (int row : {1, 2}) form->setRowVisible(row, !m_keep->isChecked()); };
    connect(m_keep, &QCheckBox::toggled, this, code);
    code();
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_ok, &QPushButton::clicked, this, &RotationSetupDialog::check);
}

std::vector<std::string> RotationSetupDialog::repos() const
{
    std::vector<std::string> out;
    for (const QString &r : m_repos->text().split(u',', Qt::SkipEmptyParts)) if (!r.trimmed().isEmpty()) out.push_back(r.trimmed().toStdString());
    return out;
}

std::string RotationSetupDialog::recoveryKey() const { return m_keep->isChecked() ? m_before : RecoveryCode::publicKey(m_code->text().toStdString()); }

void RotationSetupDialog::check()
{
    const auto no = [this](const char *why) { DialogParts::say(m_problem, QString::fromLatin1(why)); };
    if (!m_keep->isChecked() && RecoveryCode::read(m_typed->text().toStdString()) != m_code->text().toStdString()) return no("That is not the code above.");
    if (!QFileInfo(m_backup->path()).isDir()) return no("Choose a folder for the backup.");
    for (const std::string &r : repos()) if (!RepoRef::parse(r).isValid()) return no("Write repositories as owner/name.");
    if (m_silent->currentData().toInt() < 0) return no("Say whether there are machines that never report.");
    accept();
}

std::optional<rotation::KeyRotation::Setup> RotationSetupDialog::setup() const
{
    if (result() != QDialog::Accepted) return std::nullopt;
    return rotation::KeyRotation::Setup{m_server, m_to, recoveryKey(), QDir(m_backup->path()).filePath(QStringLiteral("updraft-signing-keys.backup")).toStdString(), repos(), m_silent->currentData().toInt() == 1};
}

// ---- the panel -------------------------------------------------------------------------------------------------------------

RotationPanel::RotationPanel(RotationController *controller, QWidget *parent)
    : QWidget(parent), m_controller(controller), m_status(DialogParts::text()), m_result(DialogParts::callout()), m_table(new QTableWidget(0, 2)), m_setup(DialogParts::button({})), m_start(DialogParts::button(QStringLiteral("Change now…"))),
      m_forget(DialogParts::button(QStringLiteral("Forget machine…"))), m_goOn(DialogParts::button(QStringLiteral("Go on without them…"))), m_restore(DialogParts::button(QStringLiteral("Restore a backup…"))), m_copy(DialogParts::button(QStringLiteral("Copy the public key")))
{
    confirm = [this](const QString &title, const QString &question, const QString &yes) {
        QMessageBox box(QMessageBox::Warning, title, question, QMessageBox::Cancel, window());
        box.setTextFormat(Qt::PlainText);
        const auto *agree = box.addButton(yes, QMessageBox::DestructiveRole);
        box.setDefaultButton(QMessageBox::Cancel);
        box.exec();
        return box.clickedButton() == agree;
    };
    chooseBackup = [this] { return QFileDialog::getOpenFileName(this, QStringLiteral("Backup of signing keys")); };
    askCode = [this] { return QInputDialog::getText(this, QStringLiteral("Restore a backup"), QStringLiteral("Recovery code")); };
    m_status->setAccessibleName(QStringLiteral("Where the change of the signing key stands"));
    m_result->setAccessibleName(QStringLiteral("What came of it"));
    m_table->setAccessibleName(QStringLiteral("What the change waits for"));
    m_table->setHorizontalHeaderLabels({"Waits for", "Why"});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->setShowGrid(false);
    m_table->setMinimumHeight(140);
    m_table->setMaximumHeight(240);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    auto *decide = new QHBoxLayout, *row = new QHBoxLayout;
    for (QWidget *w : {m_forget, m_goOn}) decide->addWidget(w);
    decide->addStretch(1);
    for (QWidget *w : {m_setup, m_start, m_restore, m_copy}) row->addWidget(w);
    row->addWidget(new InfoBubble(QStringLiteral("changing the key"), QStringLiteral("Machines first learn the new key while the old one still signs. When every machine knows it, the new one signs. When every machine took something it signed, the old one is retired. "
        "Only one computer may do this. It is no help against a stolen key.")));
    row->addStretch(1);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(m_status);
    l->addWidget(m_table);
    l->addLayout(decide);
    l->addLayout(row);
    l->addWidget(m_result);
    connect(m_controller, &RotationController::changed, this, &RotationPanel::show);
    connect(m_controller->publishing(), &Publishing::changed, this, &RotationPanel::show);
    connect(m_setup, &QPushButton::clicked, this, &RotationPanel::askSetup);
    connect(m_start, &QPushButton::clicked, this, &RotationPanel::askStart);
    connect(m_goOn, &QPushButton::clicked, this, &RotationPanel::askGoOn);
    connect(m_restore, &QPushButton::clicked, this, &RotationPanel::restore);
    connect(m_copy, &QPushButton::clicked, this, [this] { QGuiApplication::clipboard()->setText(q(m_controller->record().current)); say(QStringLiteral("Copied."), true); });
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] {
        const QList<int> picked = rows();
        m_forget->setEnabled(!picked.isEmpty() && std::all_of(picked.begin(), picked.end(), [this](int r) { return m_table->item(r, 0)->data(kMachine).toBool(); }));
        m_goOn->setText(picked.isEmpty() ? QStringLiteral("Go on without them…") : QStringLiteral("Go on without the selected…"));
    });
    connect(m_forget, &QPushButton::clicked, this, [this] {
        QStringList ids;
        for (int r : rows()) ids << m_table->item(r, 0)->data(kId).toString();
        emit forgetRequested(ids);
    });
    show();
}

QList<int> RotationPanel::rows() const
{
    QList<int> out;
    for (const QModelIndex &i : m_table->selectionModel()->selectedRows()) out << i.row();
    return out;
}

void RotationPanel::say(const QString &text, bool ok) { DialogParts::say(m_result, text, ok ? Tone::Success : Tone::Danger); }

QString RotationPanel::words() const
{
    const Status &s = m_controller->status();
    const RotationRecord &r = m_controller->record();
    if (!r.on) return QStringLiteral("Off. The same key is used until you change it yourself.");
    if (s.stage == Stage::Off) return QStringLiteral("On. Not looked at yet.");
    if (!s.problem.empty()) return q(s.problem);
    if (s.stage == Stage::Introducing) return QStringLiteral("Step 1 of 2: machines learn the new key %1. The old one still signs.").arg(shortOf(s.newKey));
    if (s.stage == Stage::Confirming) return QStringLiteral("Step 2 of 2: the new key %1 signs. The old one is retired when every machine has switched.").arg(shortOf(s.newKey));
    QString next = QStringLiteral("One key is in use. The next change is due in %1 days.").arg(s.daysLeft);
    const auto commands = KeyRing::shared().signer(Role::Commands), releases = KeyRing::shared().signer(Role::Releases);
    const auto since = commands ? base::Time::parseIso(commands->added) : std::nullopt;   // whoever lists it in command_keys decides about that one
    if (releases && since && commands->publicKey != releases->publicKey && base::Time::now() - *since >= std::chrono::days(rotation::KeyRotation::kDays))
        next += QStringLiteral("\nYour own key for commands is old too. It is not changed here.");
    return r.current.empty() ? next : next + QStringLiteral("\nNew installers, agent.json and netboot files should carry the new public key.");
}

void RotationPanel::show()
{
    const Status &s = m_controller->status();
    const RotationRecord &r = m_controller->record();
    const bool two = s.stage == Stage::Introducing || s.stage == Stage::Confirming;
    m_status->setText(words());
    m_table->setRowCount(int(s.holdups.size()));
    for (int i = 0; i < int(s.holdups.size()); ++i) {
        const Holdup &h = s.holdups[std::size_t(i)];
        auto *name = new QTableWidgetItem(q(h.name));
        name->setData(kId, q(h.id));
        name->setData(kMachine, h.machine);
        m_table->setItem(i, 0, name);
        m_table->setItem(i, 1, new QTableWidgetItem(q(h.why)));
    }
    m_table->clearSelection();
    for (QWidget *w : std::initializer_list<QWidget *>{m_table, m_goOn, m_forget}) w->setVisible(!s.holdups.empty());
    m_forget->setEnabled(false);
    m_setup->setText(r.on ? QStringLiteral("Edit setup…") : QStringLiteral("Set up…"));
    m_setup->setEnabled(m_controller->publishing()->on());
    m_setup->setToolTip(m_setup->isEnabled() ? QString() : QStringLiteral("Set up Publishing first"));
    m_start->setVisible(r.on && !two);
    m_start->setEnabled(!r.startNow && s.stage == Stage::Idle);
    m_copy->setVisible(!two && !r.current.empty());
}

void RotationPanel::askSetup()
{
    RotationSetupDialog d(m_controller->record(), m_controller->client()->server().toString(), m_controller->publishing()->destination(), window());
    d.exec();
    const auto s = d.setup();
    if (!s) return;
    m_controller->setUp(*s, [this, self = QPointer(this)](const QString &why) { if (self) say(why.isEmpty() ? QStringLiteral("Set up. The backup is written.") : why, why.isEmpty()); });
}

void RotationPanel::askStart()
{
    if (!confirm(QStringLiteral("Change the key now?"), QStringLiteral("A new key is made and backed up, and your machines are told about it. Agents too old to follow a change of keys will hold it up: update them first."), QStringLiteral("Change"))) return;
    m_controller->startNow([this, self = QPointer(this)](const QString &why) { if (self) say(why, why.isEmpty()); });
}

void RotationPanel::askGoOn()
{
    std::vector<std::string> ids;
    QStringList names;
    const QList<int> picked = rows();
    for (int r = 0; r < m_table->rowCount(); ++r) {
        if (!picked.isEmpty() && !picked.contains(r)) continue;
        ids.push_back(m_table->item(r, 0)->data(kId).toString().toStdString());
        names << m_table->item(r, 0)->text();
    }
    const bool last = m_controller->status().stage == Stage::Confirming;
    const qsizetype more = names.size() - 10;
    if (more > 0) names = names.mid(0, 10) << QStringLiteral("and %1 more").arg(more);
    const QString what = last ? QStringLiteral("The old key is retired once nothing else holds it up. That can't be undone.") : QStringLiteral("The new key signs from then on.");
    if (!confirm(QStringLiteral("Go on without them?"), QStringLiteral("%1 Machines that never learn the new key take no more updates or commands until they are installed again.\n\n%2").arg(what, names.join(u'\n')), QStringLiteral("Go on"))) return;
    m_controller->excuse(ids, [this, self = QPointer(this)](const QString &why) { if (self) say(why, why.isEmpty()); });
}

void RotationPanel::restore()
{
    const QString file = chooseBackup();
    const QString code = file.isEmpty() ? QString() : askCode();
    if (code.isEmpty()) return;
    std::string why;
    const auto entries = keys::KeyBackup::open(file.toStdString(), code.toStdString(), &why);
    const auto added = entries ? KeyRing::shared().restore(*entries, &why) : std::nullopt;
    if (!added) return say(q(why), false);
    say(*added == 0 ? QStringLiteral("All of its keys are here already.") : *added == 1 ? QStringLiteral("Restored 1 key.") : QStringLiteral("Restored %1 keys.").arg(*added), true);
    emit restored();
}

} // namespace updraft::fleet_ui
