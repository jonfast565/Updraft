#include "updraft/fleet_ui/WorkControls.h"
#include "updraft/fleet_ui/Choices.h"

#include "updraft/fleet_ui/ScriptOutputView.h"
#include "updraft/ui_style/InfoBubble.h"
#include "updraft/ui_style/Theme.h"

#include <QDateTime>
#include <QFileDialog>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QLocale>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace updraft::fleet_ui {

using Op = fleet::JobControl::Op;

// ---- which controls a job has ---------------------------------------------------------------------------------------

bool JobControls::ended(const QJsonObject &job)
{
    static const QStringList over{"succeeded", "failed", "rolledback", "held", "handed-off"};
    return job.value(u"final").toBool() || job.value(u"outcome").toString() == u"refused" || over.contains(job.value(u"install").toString());
}

bool JobControls::paused(const QJsonObject &job)
{
    return job.value(u"code").toString() == u"paused" || job.value(u"install").toString() == u"paused";
}

QString JobControls::opText(Op op)
{
    return op == Op::Stop ? QStringLiteral("Stop") : op == Op::Pause ? QStringLiteral("Pause") : QStringLiteral("Resume");
}

JobControls::Allowed JobControls::of(const QJsonObject &job)
{
    using Rule = std::function<Allowed(const QJsonObject &)>;
    const Rule all = [](const QJsonObject &j) { return Allowed{true, !paused(j), paused(j), {}}; };
    const Rule waiting = [all](const QJsonObject &j) {
        if (j.value(u"code").toString() == u"queued" || paused(j)) return all(j);
        return Allowed{false, false, false, QStringLiteral("A package manager is never cut off part-way, only while it waits.")};
    };
    static const QHash<QString, Rule> rules{
        {"run-script", all}, {"fetch", all}, {"install", all}, {"rollback", all}, {"uninstall", all}, {"packages", waiting},
        {"restart", [](const QJsonObject &) { return Allowed{true, false, false, {}}; }},
        {"collect", [](const QJsonObject &) { return Allowed{true, false, false, {}}; }},
        {"vm", [](const QJsonObject &) { return Allowed{false, false, false, QStringLiteral("A VM command is never cut off part-way; use the machine's VM controls.")}; }},
    };
    if (job.isEmpty()) return {};
    if (ended(job)) return {false, false, false, QStringList{QStringLiteral("It has ended."), ScriptOutputView::reasonText(job)}.join(u' ').trimmed()};
    const auto it = rules.constFind(job.value(u"action").toString());
    if (it == rules.constEnd()) return {false, false, false, QStringLiteral("This kind of job cannot be stopped or paused.")};
    return (*it)(job);
}

QList<QJsonObject> JobControls::fit(Op op, const QList<QJsonObject> &jobs)
{
    QList<QJsonObject> out;
    for (const QJsonObject &j : jobs) {
        const Allowed a = of(j);
        if (op == Op::Stop ? a.stop : op == Op::Pause ? a.pause : a.resume) out << j;
    }
    return out;
}

// ---- the VMs of a machine -------------------------------------------------------------------------------------------

VmPanel::VmPanel(QWidget *parent)
    : QWidget(parent), m_table(new QTableWidget(0, 2)), m_start(new QPushButton(QStringLiteral("Start"))), m_stop(new QPushButton(QStringLiteral("Stop"))),
      m_suspend(new QPushButton(QStringLiteral("Suspend"))), m_resume(new QPushButton(QStringLiteral("Resume"))), m_picture(new QPushButton(QStringLiteral("Picture"))), m_note(new QLabel), m_snapshotBox(new QWidget),
      m_snapshots(new QTableWidget(0, 1)), m_snapshotName(new QLineEdit), m_take(new QPushButton(QStringLiteral("Snapshot"))),
      m_revert(new QPushButton(QStringLiteral("Revert…"))), m_drop(new QPushButton(QStringLiteral("Delete snapshot…"))), m_snapshotNote(new QLabel)
{
    m_table->setHorizontalHeaderLabels({"VM", "Last action"});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->setShowGrid(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->setAccessibleName(QStringLiteral("Virtual machines this agent made"));
    m_table->setMaximumHeight(140);
    m_start->setAccessibleName(QStringLiteral("Start the selected VMs"));
    m_stop->setAccessibleName(QStringLiteral("Stop the selected VMs"));
    m_suspend->setAccessibleName(QStringLiteral("Suspend the selected VMs"));
    m_resume->setAccessibleName(QStringLiteral("Resume the selected VMs"));
    m_picture->setAccessibleName(QStringLiteral("Picture of the selected VM's screen"));
    m_picture->setToolTip(QStringLiteral("What its screen shows now. Needs vms.pictures."));
    connect(m_picture, &QPushButton::clicked, this, [this] { emit pictureRequested(selectedVm()); });
    m_note->setProperty("muted", true);
    m_note->setWordWrap(true);
    m_note->setAccessibleName(QStringLiteral("About the VM list"));
    m_note->setText(QStringLiteral("What the agent last did to each VM."));
    auto *title = new QLabel(QStringLiteral("Virtual machines"));
    QFont f = title->font();
    f.setBold(true);
    title->setFont(f);
    auto *buttons = new QGridLayout;   // two rows: the inspector can be too narrow for four in one
    int at = 0;
    struct Way { QPushButton *button; fleet::VmEntry::Op op; bool Allowed::*allowed; };
    for (const auto &[button, op, allowed] : {Way{m_start, fleet::VmEntry::Op::Start, &Allowed::start}, Way{m_stop, fleet::VmEntry::Op::Stop, &Allowed::stop},
                                              Way{m_suspend, fleet::VmEntry::Op::Suspend, &Allowed::suspend}, Way{m_resume, fleet::VmEntry::Op::Resume, &Allowed::resume}}) {
        buttons->addWidget(button, at / 2, at % 2);
        ++at;
        connect(button, &QPushButton::clicked, this, [this, op, allowed] { if (const auto vms = fit(allowed); !vms.isEmpty()) emit opRequested(op, vms, {}); });
    }
    buttons->addWidget(m_picture, 2, 0);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 6, 0, 0);
    l->addWidget(title);
    l->addWidget(m_table);
    l->addLayout(buttons);
    l->addLayout(ui_style::InfoBubble::beside(m_note, QStringLiteral("the VM list"), QStringLiteral("This is not each VM's state now: someone may have used the hypervisor since."), true));
    m_snapshotBox->setLayout(snapshotArea());
    l->addWidget(m_snapshotBox);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &VmPanel::showSnapshots);
    setVisible(false);
    showSnapshots();
}

// A name nobody has to think of: snap-20270131-0930.
QString VmPanel::suggestedSnapshot() { return QDateTime::currentDateTime().toString(QStringLiteral("'snap-'yyyyMMdd'-'HHmm")); }

QLayout *VmPanel::snapshotArea()
{
    m_snapshots->setHorizontalHeaderLabels({"Snapshots"});   // one column of two lines: the inspector is narrow
    m_snapshots->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_snapshots->setSelectionMode(QAbstractItemView::SingleSelection);
    m_snapshots->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_snapshots->verticalHeader()->hide();
    m_snapshots->setShowGrid(false);
    m_snapshots->horizontalHeader()->setStretchLastSection(true);
    m_snapshots->setMinimumHeight(130);
    m_snapshots->setMaximumHeight(170);
    m_snapshots->setAccessibleName(QStringLiteral("Snapshots of the selected VM"));
    m_snapshotName->setPlaceholderText(QStringLiteral("Name"));
    m_snapshotName->setText(suggestedSnapshot());
    m_snapshotName->setMaxLength(32);
    m_snapshotName->setAccessibleName(QStringLiteral("Name of the new snapshot"));
    m_snapshotName->setToolTip(QStringLiteral("Lower-case letters, digits and -, starting with a letter"));
    m_take->setAccessibleName(QStringLiteral("Take a snapshot of the selected VM"));
    m_revert->setAccessibleName(QStringLiteral("Revert the VM to the selected snapshot"));
    m_drop->setAccessibleName(QStringLiteral("Delete the selected snapshot"));
    m_snapshotNote->setProperty("muted", true);
    m_snapshotNote->setWordWrap(true);
    m_snapshotNote->setAccessibleName(QStringLiteral("About the snapshots"));
    using Op = fleet::VmEntry::Op;
    connect(m_take, &QPushButton::clicked, this, [this] { emit opRequested(Op::Snapshot, {selectedVm()}, m_snapshotName->text()); });
    connect(m_revert, &QPushButton::clicked, this, [this] { emit opRequested(Op::Revert, {selectedVm()}, selectedSnapshot()); });
    connect(m_drop, &QPushButton::clicked, this, [this] { emit opRequested(Op::DeleteSnapshot, {selectedVm()}, selectedSnapshot()); });
    connect(m_snapshots, &QTableWidget::itemSelectionChanged, this, &VmPanel::updateButtons);
    connect(m_snapshotName, &QLineEdit::textChanged, this, &VmPanel::updateButtons);
    auto *take = new QHBoxLayout;
    take->addWidget(m_snapshotName, 1);
    take->addWidget(m_take);
    auto *use = new QHBoxLayout;
    use->addWidget(m_revert);
    use->addWidget(m_drop);
    use->addStretch(1);
    auto *l = new QVBoxLayout;
    l->setContentsMargins(0, 0, 0, 0);
    l->addLayout(take);
    l->addWidget(m_snapshots);
    l->addLayout(use);
    l->addLayout(ui_style::InfoBubble::beside(m_snapshotNote, QStringLiteral("snapshots"),
                                             QStringLiteral("Sizes are from when the snapshots were taken; they grow as the VM changes. The agent looks when it does snapshot work."), true));
    return l;
}

// "<time> <bytes> <with|without>", each "?" when not known; anything else reads as not known.
QList<VmPanel::Snapshot> VmPanel::snapshotsOf(const QJsonObject &facts, const QString &vm)
{
    QList<Snapshot> out;
    const QString prefix = QStringLiteral("vmsnap.%1.").arg(vm);
    for (auto it = facts.constBegin(); !vm.isEmpty() && it != facts.constEnd(); ++it) {
        Snapshot s;
        s.name = it.key().mid(prefix.size());
        if (!it.key().startsWith(prefix) || !fleet::Vms::validSnapshotName(s.name.toStdString())) continue;
        const QStringList parts = it.value().toString().split(u' ');
        if (parts.size() == 3) {
            if (QDateTime::fromString(parts[0], Qt::ISODate).isValid()) s.time = parts[0];
            bool number = false;
            const qint64 bytes = parts[1].toLongLong(&number);
            if (number && bytes >= 0) s.bytes = bytes;
            if (parts[2] == u"with" || parts[2] == u"without") s.memory = parts[2];
        }
        out.push_back(s);
    }
    std::stable_sort(out.begin(), out.end(), [](const Snapshot &a, const Snapshot &b) { return a.time > b.time; });
    return out;
}

QString VmPanel::snapshotDetails(const Snapshot &s)
{
    const QString time = s.time.isEmpty() ? QStringLiteral("time not known") : QLocale().toString(QDateTime::fromString(s.time, Qt::ISODate).toLocalTime(), QLocale::ShortFormat);
    const QString size = s.bytes < 0 ? QStringLiteral("size not known") : QLocale().formattedDataSize(s.bytes, 1, QLocale::DataSizeTraditionalFormat);
    const QString memory = s.memory == u"with" ? QStringLiteral("with memory") : s.memory == u"without" ? QStringLiteral("disk only") : QStringLiteral("memory not known");
    return QStringList{time, size, memory}.join(QStringLiteral(" · "));
}

QString VmPanel::snapshotNote(const QString &state, int listed)
{
    static const QHash<QString, QString> why{{"unsupported", QStringLiteral("No snapshots: %1.").arg(QString::fromStdString(fleet::Vms::snapshotReason("snapshots-unsupported")))},
                                             {"off", QStringLiteral("No snapshots: %1.").arg(QString::fromStdString(fleet::Vms::snapshotReason("snapshots-off")))}};
    if (why.contains(state)) return why.value(state);
    bool number = false;
    const int total = state.toInt(&number);
    if (!number) return QStringLiteral("Its snapshots are not known: the agent looks when it does snapshot work.");
    if (total == 0) return QStringLiteral("No snapshots when the agent last looked.");
    const QString more = total > listed ? QStringLiteral(" %1 more are not listed here (made by hand, or older).").arg(total - listed) : QString();
    return QStringLiteral("%1 when the agent last looked.%2").arg(total == 1 ? QStringLiteral("1 snapshot") : QStringLiteral("%1 snapshots").arg(total), more);
}

void VmPanel::showSnapshots()
{
    const QString vm = selectedVm(), keep = selectedSnapshot(), state = m_facts.value(QStringLiteral("vmsnaps.") + vm).toString();
    const QSignalBlocker block(m_snapshots);
    m_listed = snapshotsOf(m_facts, vm);
    m_snapshots->setRowCount(0);
    for (const Snapshot &s : m_listed) {
        const int row = m_snapshots->rowCount();
        m_snapshots->insertRow(row);
        m_snapshots->setItem(row, 0, new QTableWidgetItem(s.name + u'\n' + snapshotDetails(s)));
        if (s.name == keep) m_snapshots->selectRow(row);
    }
    m_snapshots->resizeRowsToContents();
    m_snapshotNote->setText(snapshotNote(state, int(m_listed.size())));
    m_snapshotBox->setVisible(!vm.isEmpty());
    m_snapshots->setVisible(!m_listed.isEmpty());
    updateButtons();
}

QString VmPanel::selectedSnapshot() const
{
    const auto sel = m_snapshots->selectedItems();
    return sel.isEmpty() ? QString() : m_listed.value(sel.first()->row()).name;
}

QList<VmPanel::Vm> VmPanel::vmsOf(const QJsonObject &facts)
{
    QList<Vm> vms;
    for (auto it = facts.constBegin(); it != facts.constEnd(); ++it)
        if (it.key().startsWith(u"vm.") && it.value().isString()) vms.push_back({it.key().mid(3), it.value().toString()});
    return vms;
}

// What can follow the last thing the agent did; when that is not known, anything may (the hypervisor answers).
VmPanel::Allowed VmPanel::allowed(const QString &lastOp)
{
    static const QHash<QString, Allowed> after{
        {"created", {false, true, true, false}}, {"started", {false, true, true, false}}, {"resumed", {false, true, true, false}},
        {"stopped", {true, false, false, false}}, {"suspended", {true, false, false, true}},   // "reverted": whatever it was then
    };
    return after.value(lastOp, Allowed{true, true, true, true});
}

QString VmPanel::lastOpText(const QString &lastOp)
{
    static const QHash<QString, QString> text{{"created", "Created and started"}, {"started", "Started"}, {"resumed", "Resumed"},
                                              {"stopped", "Stopped"}, {"suspended", "Suspended"}, {"reverted", "Reverted to a snapshot"}};
    return text.value(lastOp, QStringLiteral("Not known"));
}

void VmPanel::setFacts(const QJsonObject &facts)
{
    const QStringList keep = selectedVms();
    const QSignalBlocker block(m_table);
    m_facts = facts;
    m_vms = vmsOf(facts);
    m_table->setRowCount(0);
    for (const Vm &vm : m_vms) {
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        m_table->setItem(row, 0, new QTableWidgetItem(vm.name));
        m_table->setItem(row, 1, new QTableWidgetItem(lastOpText(vm.lastOp)));
        if (keep.contains(vm.name)) m_table->selectionModel()->select(m_table->model()->index(row, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
    }
    const int total = facts.value(u"vms.count").toInt(int(m_vms.size()));
    m_table->setAccessibleDescription(total > m_vms.size() ? QStringLiteral("%1 of %2 VMs").arg(m_vms.size()).arg(total) : QStringLiteral("%1 VMs").arg(m_vms.size()));
    setVisible(total > 0);
    showSnapshots();
}

QString VmPanel::selectedVm() const
{
    const QStringList vms = selectedVms();
    return vms.size() == 1 ? vms.first() : QString();
}

QStringList VmPanel::selectedVms() const
{
    QStringList out;
    for (const QModelIndex &i : m_table->selectionModel()->selectedRows()) out << m_vms.value(i.row()).name;
    return out;
}

QStringList VmPanel::fit(bool Allowed::*what) const
{
    QStringList out;
    const QStringList chosen = selectedVms();
    for (const Vm &vm : m_vms) if (chosen.contains(vm.name) && allowed(vm.lastOp).*what) out << vm.name;
    return out;
}

void VmPanel::updateButtons()
{
    const QString name = selectedVm();
    m_start->setEnabled(!fit(&Allowed::start).isEmpty());
    m_stop->setEnabled(!fit(&Allowed::stop).isEmpty());
    m_suspend->setEnabled(!fit(&Allowed::suspend).isEmpty());
    m_resume->setEnabled(!fit(&Allowed::resume).isEmpty());
    m_picture->setEnabled(!name.isEmpty() && m_stop->isEnabled());   // it may be running
    const QString state = m_facts.value(QStringLiteral("vmsnaps.") + name).toString(), fresh = m_snapshotName->text();
    const bool can = !name.isEmpty() && state != u"unsupported" && state != u"off";
    const bool taken = std::any_of(m_listed.begin(), m_listed.end(), [&](const Snapshot &s) { return s.name == fresh; });
    m_snapshotName->setEnabled(can);
    m_take->setEnabled(can && !taken && fleet::Vms::validSnapshotName(fresh.toStdString()));
    m_revert->setEnabled(can && !selectedSnapshot().isEmpty());
    m_drop->setEnabled(can && !selectedSnapshot().isEmpty());
}

// ---- signing one command --------------------------------------------------------------------------------------------

SignDialog::SignDialog(const QString &summary, const QString &keyFile, QWidget *parent, const QString &warning)
    : QDialog(parent), m_summary(new QLabel(summary)), m_key(new QLineEdit(keyFile)), m_sign(new QPushButton(QStringLiteral("Sign and send")))
{
    setWindowTitle(QStringLiteral("Sign and send"));
    m_summary->setWordWrap(true);
    m_summary->setAccessibleName(QStringLiteral("What the command does"));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    buttons->addButton(m_sign, QDialogButtonBox::AcceptRole);
    m_sign->setAccessibleName(QStringLiteral("Sign and send the command"));
    buttons->button(QDialogButtonBox::Cancel)->setAccessibleName(QStringLiteral("Cancel"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    m_keyField = FileField::signingKey(m_key);
    const auto update = [this] { m_sign->setEnabled(!key().none() && (!m_confirm || m_confirm->isChecked())); };
    connect(m_keyField, &packager_ui::KeyField::changed, this, update);
    auto *caution = new QFrame;
    if (!warning.isEmpty()) {
        caution->setObjectName(QStringLiteral("callout"));
        auto *text = new QLabel(warning);
        text->setWordWrap(true);
        text->setAccessibleName(QStringLiteral("What is lost"));
        m_confirm = new QCheckBox(QStringLiteral("I understand that this cannot be undone"));
        connect(m_confirm, &QCheckBox::toggled, this, update);
        auto *cl = new QVBoxLayout(caution);
        cl->addWidget(text);
        cl->addWidget(m_confirm);
        ui_style::Callout::apply(caution, ui_style::Tone::Danger);
    }
    update();
    auto *note = new QLabel(QStringLiteral("The key never leaves this computer."));
    note->setWordWrap(true);
    note->setProperty("muted", true);
    note->setAccessibleName(QStringLiteral("About signing"));
    auto *l = new QVBoxLayout(this);
    l->addWidget(m_summary);
    l->addWidget(caution);
    caution->setVisible(!warning.isEmpty());
    l->addWidget(m_keyField);
    l->addLayout(ui_style::InfoBubble::beside(note, QStringLiteral("signing"), QStringLiteral("The key is read only to sign. The agent checks the signature and may still refuse, with a reason.")));
    l->addWidget(buttons);
    resize(460, sizeHint().height());
}

} // namespace updraft::fleet_ui
