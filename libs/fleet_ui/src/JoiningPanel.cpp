#include "updraft/fleet_ui/JoiningPanel.h"

#include "updraft/base/Text.h"
#include "updraft/fleet_ui/DialogParts.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/model/Signatures.h"
#include "updraft/ui_style/InfoBubble.h"

#include <QClipboard>
#include <QDateTime>
#include <QFileDialog>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHeaderView>
#include <QInputDialog>
#include <QLocale>
#include <QMessageBox>
#include <QPointer>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>

namespace updraft::fleet_ui {

using certs::EnrolledMachine;
using keys::MachineDesk;
using ui_style::InfoBubble;
using ui_style::Tone;
using P = DialogParts;

namespace {
enum Col { Name, Key, State, Since, ColCount };
enum CodeCol { For, Used, Until, By, CodeCols };
constexpr int kId = Qt::UserRole, kTone = Qt::UserRole + 1;

QString q(const std::string &s) { return QString::fromStdString(s); }
QString day(const QString &iso) { return QLocale().toString(QDateTime::fromString(iso, Qt::ISODate).toLocalTime().date(), QLocale::ShortFormat); }

QTableWidget *table(const QString &name, const QStringList &columns, int stretch)
{
    auto *t = new QTableWidget(0, int(columns.size()));
    t->setAccessibleName(name);
    t->setHorizontalHeaderLabels(columns);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->verticalHeader()->hide();
    t->setShowGrid(false);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    t->horizontalHeader()->setSectionResizeMode(stretch, QHeaderView::Stretch);
    return t;
}
} // namespace

// ---- a new code ----------------------------------------------------------------------------------------------------------------

NewCodeDialog::NewCodeDialog(JoinDesk *desk, QWidget *parent)
    : QDialog(parent), m_desk(desk), m_name(P::field(QStringLiteral("Name"))), m_code(P::field(QStringLiteral("Code"))), m_command(P::field(QStringLiteral("Command"))), m_uses(new QSpinBox), m_days(new QSpinBox),
      m_old(new QCheckBox(QStringLiteral("Old system"))), m_make(P::button(QStringLiteral("Make code"), true)), m_save(P::button(QStringLiteral("Save settings file…"), true)), m_copy(P::button(QStringLiteral("Copy code"))),
      m_problem(P::callout()), m_ask(new QWidget), m_made(new QWidget)
{
    setWindowTitle(QStringLiteral("New code"));
    askFile = [this](const QString &suggestion) { return QFileDialog::getSaveFileName(this, QStringLiteral("Save settings file"), suggestion); };
    m_name->setPlaceholderText(QStringLiteral("Office laptops"));
    m_name->setMaxLength(60);
    m_uses->setRange(1, 10000);
    m_uses->setAccessibleName(QStringLiteral("For how many machines"));
    m_days->setRange(1, 365);
    m_days->setValue(7);
    m_days->setAccessibleName(QStringLiteral("For how many days"));
    m_old->setEnabled(desk->oldPort() > 0);
    if (!m_old->isEnabled()) m_old->setToolTip(QStringLiteral("This server has no way in for them (--old-clients-port)"));
    auto *form = new QFormLayout(m_ask);
    form->setContentsMargins(0, 0, 0, 0);
    form->addRow(QStringLiteral("Name"), m_name);
    form->addRow(QStringLiteral("Machines"), m_uses);
    form->addRow(QStringLiteral("Days"), m_days);
    form->addRow(QString(), InfoBubble::beside(m_old, QStringLiteral("old systems"), QStringLiteral("Windows 3.1 to 8.1, System 6 to Mac OS 9 and Mac OS X up to 10.15. Their key is made from the code, so each code is for one machine.")));
    form->addRow(P::right({m_make}));

    m_code->setReadOnly(true);
    m_command->setReadOnly(true);
    auto *made = new QVBoxLayout(m_made);
    made->setContentsMargins(0, 0, 0, 0);
    made->addWidget(P::text(QStringLiteral("Shown only once.")));
    made->addWidget(m_code);
    made->addWidget(m_command);
    made->addLayout(P::right({m_copy, m_save}));
    m_made->hide();

    auto *l = new QVBoxLayout(this);
    l->addWidget(m_ask);
    l->addWidget(m_problem);
    l->addWidget(m_made);
    setMinimumWidth(560);
    connect(m_old, &QCheckBox::toggled, this, [this](bool on) { if (on) m_uses->setValue(1); m_uses->setEnabled(!on); });
    connect(m_make, &QPushButton::clicked, this, &NewCodeDialog::make);
    connect(m_copy, &QPushButton::clicked, this, [this] { QGuiApplication::clipboard()->setText(m_code->text()); });
    connect(m_save, &QPushButton::clicked, this, &NewCodeDialog::save);
}

void NewCodeDialog::make()
{
    m_make->setEnabled(false);
    MachineDesk::CodeFor what;
    what.uses = m_uses->value();
    what.days = m_days->value();
    what.label = m_name->text().trimmed().toStdString();
    what.old = m_old->isChecked();
    m_desk->newCode(what, [self = QPointer(this)](const QString &code, const QString &why) {
        if (!self) return;
        self->m_make->setEnabled(true);
        P::say(self->m_problem, why);
        if (!code.isEmpty()) self->showCode(code);
    });
}

void NewCodeDialog::showCode(const QString &code)
{
    m_ask->hide();
    m_code->setText(code);
    m_code->setCursorPosition(0);
    m_command->setText(QStringLiteral("updraftd enrol --server %1 --root ROOT.pem --code %2").arg(m_desk->server().toString(QUrl::StripTrailingSlash), code));
    m_command->setCursorPosition(0);
    m_command->setVisible(!m_old->isChecked());
    m_save->setEnabled(keys::KnownFleet::shared().root().has_value());
    m_made->show();
}

QByteArray NewCodeDialog::settingsFile() const
{
    const auto root = keys::KnownFleet::shared().root();
    if (!root) return {};
    QUrl server = m_desk->server();
    if (m_old->isChecked()) {
        server.setScheme(QStringLiteral("http"));
        server.setPort(m_desk->oldPort());
    }
    return QByteArray::fromStdString(MachineDesk::settingsFile(*root, server.toString(QUrl::StripTrailingSlash | QUrl::RemovePath).toStdString(), m_code->text().toStdString(), m_old->isChecked()).dump(2) + "\n");
}

void NewCodeDialog::save()
{
    const QString path = askFile(m_old->isChecked() ? QStringLiteral("config.jsn") : QStringLiteral("agent.json"));
    if (path.isEmpty()) return;
    QSaveFile f(path);
    const QByteArray text = settingsFile();
    const bool ok = f.open(QIODevice::WriteOnly) && f.setPermissions(QFile::ReadOwner | QFile::WriteOwner) && f.write(text) == text.size() && f.commit();
    P::say(m_problem, ok ? QStringLiteral("Saved. Whoever has this file can join.") : f.errorString(), ok ? Tone::Success : Tone::Danger);
}

// ---- the page ------------------------------------------------------------------------------------------------------------------

JoiningPanel::JoiningPanel(JoinDesk *desk, QWidget *parent)
    : QWidget(parent), m_desk(desk), m_machines(table(QStringLiteral("Machines that joined"), {"Machine", "Key", "State", "Joined"}, State)), m_codes(table(QStringLiteral("Codes"), {"Name", "Used", "Until", "Made by"}, For)),
      m_new(P::button(QStringLiteral("New code…"), true)), m_vouchAll(P::button({})), m_vouch(P::button(QStringLiteral("Vouch…"))), m_shut(P::button(QStringLiteral("Shut out…"))), m_again(P::button(QStringLiteral("Let join again…"))),
      m_removeCode(P::button(QStringLiteral("Remove code"))), m_result(P::callout())
{
    askYes = [this](const QString &title, const QString &question, const QString &yes) {
        QMessageBox box(QMessageBox::Question, title, question, QMessageBox::Cancel, window());
        const QPushButton *go = box.addButton(yes, QMessageBox::AcceptRole);
        box.exec();
        return box.clickedButton() == go;
    };
    askText = [this](const QString &title, const QString &label) { return QInputDialog::getText(window(), title, label).trimmed(); };
    m_machines->setItemDelegateForColumn(State, new ui_style::StatusBadgeDelegate(this, [](const QModelIndex &i) { return Tone(i.data(kTone).toInt()); }));
    m_codes->setSelectionMode(QAbstractItemView::SingleSelection);
    m_result->setAccessibleName(QStringLiteral("What happened"));
    auto *top = new QHBoxLayout;
    top->addWidget(P::text(QStringLiteral("Machines")));
    top->addWidget(new InfoBubble(QStringLiteral("vouching"), QStringLiteral("Every machine has a key of its own and signs what it reports. Vouching means that a person is sure whose key it is: it joined with their code, or they compared its fingerprint (updraftd fingerprint). "
        "After that no server can put its own key in the machine's place, or give it another machine's name.")));
    top->addStretch(1);
    top->addWidget(m_vouchAll);
    auto *actions = new QHBoxLayout;
    for (QPushButton *b : {m_vouch, m_shut, m_again}) actions->addWidget(b);
    actions->addStretch(1);
    auto *codes = new QHBoxLayout;
    codes->addWidget(P::text(QStringLiteral("Codes")));
    codes->addStretch(1);
    codes->addWidget(m_removeCode);
    codes->addWidget(m_new);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 8, 0, 0);
    l->setSpacing(8);
    l->addWidget(m_result);
    l->addLayout(top);
    l->addWidget(m_machines, 3);
    l->addLayout(actions);
    l->addLayout(codes);
    l->addWidget(m_codes, 1);

    connect(m_desk, &JoinDesk::changed, this, &JoiningPanel::refresh);
    connect(m_desk, &JoinDesk::said, this, [this](const QString &text, Tone tone) { P::say(m_result, text, tone); });
    connect(m_machines, &QTableWidget::itemSelectionChanged, this, &JoiningPanel::selectionChanged);
    connect(m_codes, &QTableWidget::itemSelectionChanged, this, &JoiningPanel::selectionChanged);
    connect(m_vouchAll, &QPushButton::clicked, this, [this] { m_desk->vouch(m_desk->fitting()); });
    connect(m_vouch, &QPushButton::clicked, this, &JoiningPanel::vouch);
    connect(m_shut, &QPushButton::clicked, this, &JoiningPanel::shut);
    connect(m_again, &QPushButton::clicked, this, &JoiningPanel::again);
    connect(m_removeCode, &QPushButton::clicked, this, [this] { if (const auto items = m_codes->selectedItems(); !items.isEmpty()) m_desk->removeCode(m_codes->item(items.first()->row(), For)->data(kId).toString()); });
    connect(m_new, &QPushButton::clicked, this, [this] { NewCodeDialog(m_desk, window()).exec(); });
    refresh();
}

void JoiningPanel::showEvent(QShowEvent *e)
{
    QWidget::showEvent(e);
    m_desk->load();
}

QStringList JoiningPanel::selected() const
{
    QStringList ids;
    for (const QModelIndex &i : m_machines->selectionModel()->selectedRows(Name)) ids << i.data(kId).toString();
    return ids;
}

void JoiningPanel::refresh()
{
    const QStringList kept = selected();
    {
        const QSignalBlocker quiet(m_machines);
        m_machines->setRowCount(int(m_desk->machines().size()));
        int r = 0;
        for (const EnrolledMachine &m : m_desk->machines()) {
            const QString id = q(m.machine), print = q(KeyFingerprint::of(m.key));
            const QString cells[ColCount] = {m_desk->nameOf(id), q(KeyFingerprint::shortForm(KeyFingerprint::of(m.key))), m_desk->standing(m), day(q(m.enrolled))};
            for (int c = 0; c < ColCount; ++c) m_machines->setItem(r, c, new QTableWidgetItem(cells[c]));
            m_machines->item(r, Name)->setData(kId, id);
            m_machines->item(r, Name)->setToolTip(id);
            m_machines->item(r, Key)->setToolTip(print);
            m_machines->item(r, State)->setData(kTone, int(m_desk->tone(m)));
            QStringList more;
            if (!m.note.empty()) more << q(m.note);
            if (!m.asked.empty()) more << QStringLiteral("Another key asked to join as this machine on %1").arg(day(q(m.asked)));
            m_machines->item(r, State)->setToolTip(more.join(u'\n'));
            if (kept.contains(id)) m_machines->selectionModel()->select(m_machines->model()->index(r, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
            ++r;
        }
    }
    const auto fits = m_desk->fitting().size();
    m_vouchAll->setVisible(fits > 0);
    m_vouchAll->setText(QStringLiteral("Vouch for %1 that joined with your codes").arg(fits));
    showCodes();
    selectionChanged();
}

void JoiningPanel::showCodes()
{
    const QSignalBlocker quiet(m_codes);
    m_codes->setRowCount(0);
    for (const QJsonValue &v : m_desk->codes()) {
        const QJsonObject c = v.toObject();
        if (c.value(u"ended").toBool()) continue;
        const int r = m_codes->rowCount();
        m_codes->insertRow(r);
        const QString label = c.value(u"label").toString();
        const QString cells[CodeCols] = {(label.isEmpty() ? c.value(u"hash").toString().left(12) : label) + (c.value(u"old").toBool() ? QStringLiteral(" (old system)") : QString()),
                                         QStringLiteral("%1 of %2").arg(c.value(u"used").toInt()).arg(c.value(u"uses").toInt()), day(c.value(u"until").toString()), c.value(u"who").toString()};
        for (int i = 0; i < CodeCols; ++i) m_codes->setItem(r, i, new QTableWidgetItem(cells[i]));
        m_codes->item(r, For)->setData(kId, c.value(u"hash").toString());
    }
}

void JoiningPanel::selectionChanged()
{
    const QStringList ids = selected();
    const EnrolledMachine *one = ids.size() == 1 ? m_desk->find(ids[0]) : nullptr;
    const auto renamed = [this](const QString &id) { const EnrolledMachine *m = m_desk->find(id); return m && m->access == "open" && m_desk->renamed(*m); };
    m_vouch->setEnabled((one && one->access == "open" && one->standing != EnrolledMachine::Standing::Vouched) || (!ids.isEmpty() && std::all_of(ids.begin(), ids.end(), renamed)));
    m_shut->setEnabled(one && one->access != "copied");
    m_shut->setText(one && one->access != "open" && one->access != "copied" ? QStringLiteral("Let in") : QStringLiteral("Shut out…"));
    m_again->setEnabled(one && one->access != "again");
    m_removeCode->setEnabled(!m_codes->selectedItems().isEmpty());
}

// A machine that joined with this person's code is surely the one they meant. Any other key is compared first.
void JoiningPanel::vouch()
{
    const QStringList ids = selected();
    const EnrolledMachine *m = ids.isEmpty() ? nullptr : m_desk->find(ids[0]);
    if (!m) return;
    if (m->standing == EnrolledMachine::Standing::Vouched) {
        if (askYes(ids.size() == 1 ? QStringLiteral("Vouch for this name?") : QStringLiteral("Vouch for %1 names?").arg(ids.size()), names(ids), QStringLiteral("Vouch"))) m_desk->vouch(ids);
        return;
    }
    if (m->standing != EnrolledMachine::Standing::Fits) {
        const QString given = askText(QStringLiteral("Vouch for %1").arg(m_desk->nameOf(ids[0])), QStringLiteral("Its fingerprint, as the machine shows it (updraftd fingerprint):"));
        if (given.isEmpty()) return;
        m = m_desk->find(ids[0]);
        if (!m || given.toStdString() != KeyFingerprint::of(m->key)) return P::say(m_result, QStringLiteral("That is not the fingerprint of the key the server has. Somebody else may be in its place."), Tone::Danger);
    }
    m_desk->vouch(ids);
}

// The names come from the fleet server: whoever vouches has to know that they are right.
QString JoiningPanel::names(const QStringList &ids) const
{
    constexpr qsizetype kShown = 10;
    QStringList lines;
    for (const QString &id : ids.first(std::min(ids.size(), kShown))) {
        const EnrolledMachine *m = m_desk->find(id);
        lines << (m && !m->name.empty() ? QStringLiteral("“%1”, until now “%2”").arg(m_desk->nameOf(id), q(m->name)) : QStringLiteral("“%1”").arg(m_desk->nameOf(id)));
    }
    if (ids.size() > kShown) lines << QStringLiteral("and %1 more").arg(ids.size() - kShown);
    return lines.join(u'\n') + QStringLiteral("\n\nOnly if you know that these names are right. A fleet server somebody broke into could have swapped them.");
}

void JoiningPanel::shut()
{
    const QStringList ids = selected();
    const EnrolledMachine *m = ids.isEmpty() ? nullptr : m_desk->find(ids[0]);
    if (!m) return;
    if (m->access != "open") return m_desk->setAccess(ids, QStringLiteral("open"));
    if (askYes(QStringLiteral("Shut out %1?").arg(m_desk->nameOf(ids[0])), QStringLiteral("It can't report or get anything from the fleet server until you let it in. What is installed there stays."), QStringLiteral("Shut out"))) m_desk->setAccess(ids, QStringLiteral("shut"));
}

void JoiningPanel::again()
{
    const QStringList ids = selected();
    if (!ids.isEmpty() && askYes(QStringLiteral("Let %1 join again?").arg(m_desk->nameOf(ids[0])), QStringLiteral("Its key stops counting now. It needs a new code, and has to be vouched for again."), QStringLiteral("Let join again"))) m_desk->setAccess(ids, QStringLiteral("again"));
}

} // namespace updraft::fleet_ui
