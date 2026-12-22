#include "updraft/fleet_ui/ScriptRun.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/ScriptLanguages.h"
#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/fleet_ui/ScriptText.h"
#include "updraft/ui_style/InfoBubble.h"
#include "updraft/ui_style/Theme.h"

#include <algorithm>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QLocale>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

using fleet::ScriptLanguages;

namespace {

QString q(const std::string &s) { return QString::fromStdString(s); }
QString machineCount(qsizetype n) { return QStringLiteral("%1 machine%2").arg(n).arg(n == 1 ? "" : "s"); }

QListWidgetItem *checkItem(QListWidget *l, const QString &text, const QString &data, bool on)
{
    auto *it = new QListWidgetItem(text, l);
    it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
    it->setCheckState(on ? Qt::Checked : Qt::Unchecked);
    it->setData(Qt::UserRole, data);
    return it;
}

QStringList checkedIn(const QListWidget *l)
{
    QStringList out;
    for (int i = 0; i < l->count(); ++i) if (l->item(i)->checkState() == Qt::Checked) out << l->item(i)->data(Qt::UserRole).toString();
    return out;
}

// The machines `target` names, as far as the console knows them.
QList<QJsonObject> matching(const QJsonArray &machines, const PushTarget &target)
{
    const PushPlan p = PushPlanner::plan(machines, fleet::CommandAction::RunScript, {}, {}, target);
    const QSet<QString> ids = QSet<QString>(p.receive.begin(), p.receive.end()) + QSet<QString>(p.waiting.begin(), p.waiting.end());
    QList<QJsonObject> out;
    for (const QJsonValue &v : machines) if (ids.contains(v.toObject().value(u"id").toString())) out << v.toObject();
    return out;
}

QString checkLine(const fleet::ScriptCheck &c)
{
    const auto word = [](const std::string &s) { return s.find(' ') == std::string::npos ? q(s) : u'"' + q(s) + u'"'; };
    QString line = q(c.name) + u' ' + q(fleet::Script::kindName(c.kind)) + u' ' + word(c.value);
    for (const std::string &a : c.args) line += u' ' + word(a);
    return line;
}

} // namespace

// ---- who it reaches ------------------------------------------------------------------------------------------------

ScriptReach ScriptReach::of(const QJsonArray &machines, const PushTarget &target, const QString &interpreter)
{
    ScriptReach r;
    const auto *language = ScriptLanguages::find(interpreter.toStdString());
    for (const QJsonObject &m : matching(machines, target)) {
        const QString platform = m.value(u"platform").toString(), presence = m.value(u"presence").toString();
        const bool known = !platform.isEmpty(), can = !known || (language && language->runsOn(platform.toStdString()));
        (!can ? r.cannot : presence == u"Offline" || presence == u"NeverSeen" ? r.offline : r.run) << MachinesModel::displayName(m);
    }
    return r;
}

QStringList ScriptReach::platforms(const QJsonArray &machines, const PushTarget &target)
{
    QStringList out;
    for (const QJsonObject &m : matching(machines, target)) if (const QString p = m.value(u"platform").toString(); !p.isEmpty() && !out.contains(p)) out << p;
    return out;
}

QString ScriptReach::text(const QString &language) const
{
    if (machines() == 0) return QStringLiteral("No machines this console knows.");
    QStringList parts{QStringLiteral("%1 will run it").arg(machineCount(run.size()))};
    if (!offline.isEmpty()) parts << QStringLiteral("%1 offline (only if back in time)").arg(offline.size());
    if (!cannot.isEmpty()) parts << QStringLiteral("%1 can't run %2 and will refuse").arg(cannot.size()).arg(language);
    return parts.join(QStringLiteral(" · "));
}

// ---- this session's runs --------------------------------------------------------------------------------------------

QString ScriptRuns::key(const ScriptRunRequest &r, const QString &machine)
{
    fleet::Command c;   // everything that decides what the script does, as it is signed; the rest of the command is left at its defaults
    c.action = fleet::CommandAction::RunScript;
    c.script = r.script;
    return machine + u'/' + ScriptText::fingerprint(QByteArray::fromStdString(fleet::CommandCodec::encode(c)));
}

void ScriptRuns::sent(const QString &command, const ScriptRunRequest &r) { m_sent.insert(command, r); }

void ScriptRuns::results(const QString &command, const QJsonArray &machines)
{
    const auto it = m_sent.constFind(command);
    if (it == m_sent.constEnd()) return;
    for (const QJsonValue &v : machines) {
        const QJsonObject m = v.toObject();
        const bool ran = m.value(u"code").toString() == u"started" || (m.value(u"exit_code").isDouble() && m.value(u"code").toString() != u"start");
        if (m.value(u"outcome").toString() != u"refused" && ran) m_ran.insert(key(*it, m.value(u"machine").toString()));
    }
}

bool ScriptRuns::mayRunAgain(const ScriptRunRequest &r) const
{
    if (r.target.all || !r.target.groups.empty() || r.target.machines.size() != 1) return false;
    return m_ran.contains(key(r, q(r.target.machines[0])));
}

// ---- choosing machines and limits ----------------------------------------------------------------------------------

ScriptTargetPanel::ScriptTargetPanel(QWidget *parent)
    : QWidget(parent), m_chosen(new QRadioButton(QStringLiteral("Chosen machines"))), m_byGroup(new QRadioButton(QStringLiteral("Host groups"))),
      m_everyone(new QRadioButton(QStringLiteral("Every machine"))), m_search(new QLineEdit), m_args(new QLineEdit), m_list(new QListWidget), m_groups(new QListWidget),
      m_selection(new QPushButton), m_reach(new QLabel), m_checks(new QPlainTextEdit), m_timeout(new QSpinBox), m_valid(new QComboBox)
{
    m_chosen->setChecked(true);
    m_search->setPlaceholderText(QStringLiteral("Search by name, group or platform"));
    m_search->setAccessibleName(QStringLiteral("Search machines to run on"));
    m_search->setClearButtonEnabled(true);
    m_list->setAccessibleName(QStringLiteral("Machines to run on"));
    m_groups->setAccessibleName(QStringLiteral("Host groups to run on"));
    m_selection->setAccessibleName(QStringLiteral("Use the machines selected on the Machines page"));
    m_reach->setWordWrap(true);
    m_reach->setTextFormat(Qt::PlainText);
    m_reach->setAccessibleName(QStringLiteral("Who would run it"));
    m_args->setPlaceholderText(QStringLiteral("Such as --role web \"two words\""));
    m_args->setAccessibleName(QStringLiteral("Script arguments"));
    m_timeout->setRange(1, fleet::Script::kMaxTimeoutSec / 60);
    m_timeout->setValue(fleet::Script::kDefaultTimeoutSec / 60);
    m_timeout->setSuffix(QStringLiteral(" min"));
    m_timeout->setAccessibleName(QStringLiteral("Time limit"));
    m_checks->setPlaceholderText(QStringLiteral("One per line:\nok exit-code 0\nup program /bin/true"));
    m_checks->setAccessibleName(QStringLiteral("Checks after the script"));
    m_checks->setTabChangesFocus(true);
    m_checks->setMaximumHeight(64);
    m_valid->setAccessibleName(QStringLiteral("How long machines may pick it up"));
    for (const auto &[text, minutes] : {std::pair{"15 minutes", 15}, {"1 hour", 60}, {"24 hours", 24 * 60}, {"7 days", 7 * 24 * 60}}) m_valid->addItem(QLatin1String(text), minutes);
    m_valid->setCurrentIndex(1);

    auto *title = new QLabel(QStringLiteral("Run on"));
    QFont f = title->font();
    f.setBold(true);
    title->setFont(f);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    for (QWidget *w : std::initializer_list<QWidget *>{title, m_chosen, m_search}) l->addWidget(w);
    l->addWidget(m_list, 3);
    l->addWidget(m_selection);
    l->addWidget(m_byGroup);
    l->addWidget(m_groups, 1);
    l->addWidget(m_everyone);
    l->addWidget(m_reach);
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->addRow(QStringLiteral("Arguments"), m_args);
    form->addRow(QStringLiteral("Checks"), m_checks);
    form->addRow(QStringLiteral("Time limit"), m_timeout);
    form->addRow(QStringLiteral("Pick up within"), m_valid);
    l->addLayout(form);

    for (QRadioButton *b : {m_chosen, m_byGroup, m_everyone}) connect(b, &QRadioButton::toggled, this, [this](bool on) { if (on) refresh(); });
    connect(m_search, &QLineEdit::textChanged, this, &ScriptTargetPanel::filter);
    for (QListWidget *w : {m_list, m_groups}) connect(w, &QListWidget::itemChanged, this, &ScriptTargetPanel::refresh);
    connect(m_selection, &QPushButton::clicked, this, [this] { choose(m_consoleSelection); });
    connect(m_args, &QLineEdit::textChanged, this, &ScriptTargetPanel::changed);
    connect(m_checks, &QPlainTextEdit::textChanged, this, &ScriptTargetPanel::changed);
    connect(m_timeout, &QSpinBox::valueChanged, this, &ScriptTargetPanel::changed);
    setConsoleSelection({});
    refresh();
}

void ScriptTargetPanel::setMachines(const QJsonArray &machines)
{
    const QStringList kept = checkedIn(m_list), keptGroups = checkedIn(m_groups);
    {
        const QSignalBlocker a(m_list), b(m_groups);
        m_machines = machines;
        m_list->clear();
        m_groups->clear();
        for (const QJsonValue &v : machines) {
            const QJsonObject m = v.toObject();
            const QString id = m.value(u"id").toString(), presence = m.value(u"presence").toString();
            const bool away = presence == u"Offline" || presence == u"NeverSeen";
            auto *it = checkItem(m_list, MachinesModel::displayName(m) + (away ? QStringLiteral(" (offline)") : QString()), id, kept.contains(id));
            QStringList words{it->text(), m.value(u"platform").toString(), id};
            for (const QJsonValue &g : m.value(u"host_groups").toArray()) words << g.toString();
            it->setData(Qt::UserRole + 1, words.join(u' '));
            it->setToolTip(m.value(u"platform").toString());
        }
        for (const QString &g : PushPlanner::groups(machines)) checkItem(m_groups, g, g, keptGroups.contains(g));
    }
    filter();
    refresh();
}

void ScriptTargetPanel::setInterpreter(const QString &interpreter)
{
    m_interpreter = interpreter;
    refresh();
}

void ScriptTargetPanel::choose(const QStringList &ids)
{
    {
        const QSignalBlocker block(m_list);
        for (int i = 0; i < m_list->count(); ++i) m_list->item(i)->setCheckState(ids.contains(m_list->item(i)->data(Qt::UserRole).toString()) ? Qt::Checked : Qt::Unchecked);
    }
    m_search->clear();
    m_chosen->setChecked(true);
    refresh();
}

void ScriptTargetPanel::setConsoleSelection(const QStringList &ids)
{
    m_consoleSelection = ids;
    m_selection->setEnabled(!ids.isEmpty());
    m_selection->setText(ids.isEmpty() ? QStringLiteral("Use the console's selection") : QStringLiteral("Use the console's selection (%1)").arg(ids.size()));
}

void ScriptTargetPanel::filter()
{
    const QStringList words = m_search->text().split(u' ', Qt::SkipEmptyParts);
    for (int i = 0; i < m_list->count(); ++i) {
        const QString all = m_list->item(i)->data(Qt::UserRole + 1).toString();
        const bool hit = std::all_of(words.begin(), words.end(), [&](const QString &w) { return all.contains(w, Qt::CaseInsensitive); });
        m_list->item(i)->setHidden(!hit);
    }
}

PushTarget ScriptTargetPanel::target() const
{
    PushTarget t;
    t.all = m_everyone->isChecked();
    if (m_byGroup->isChecked()) for (const QString &g : checkedIn(m_groups)) t.groups.push_back(g.toStdString());
    if (m_chosen->isChecked()) for (const QString &m : checkedIn(m_list)) t.machines.push_back(m.toStdString());
    return t;
}

void ScriptTargetPanel::refresh()
{
    m_list->setEnabled(m_chosen->isChecked());
    m_search->setEnabled(m_chosen->isChecked());
    m_groups->setEnabled(m_byGroup->isChecked());
    m_reach->setText(reach().text(q(ScriptLanguages::displayName(m_interpreter.toStdString()))));
    emit changed();
}

bool ScriptTargetPanel::limits(fleet::Script *s, QString *why) const
{
    const auto checks = PushPlanner::parseChecks(m_checks->toPlainText(), why);
    if (!checks) return false;
    s->checks = *checks;
    s->args = base::Process::splitCommand(m_args->text().toStdString());
    s->timeoutSec = m_timeout->value() * 60;
    return true;
}

void ScriptTargetPanel::setLimits(const fleet::Script &s)
{
    QStringList args, checks;
    for (const std::string &a : s.args) args << (a.find(' ') == std::string::npos && !a.empty() ? q(a) : u'"' + q(a) + u'"');
    for (const fleet::ScriptCheck &c : s.checks) checks << checkLine(c);
    m_args->setText(args.join(u' '));
    m_checks->setPlainText(checks.join(u'\n'));
    m_timeout->setValue(qMax(1, s.timeoutSec / 60));
}

void ScriptFileLanguage::follow(QLineEdit *file, QComboBox *interpreter)
{
    QObject::connect(file, &QLineEdit::textChanged, interpreter, [interpreter](const QString &path) {
        const auto start = base::Fs::readPrefix(path.trimmed().toStdString(), 512);
        const auto d = start ? ScriptLanguages::detect(path.trimmed().toStdString(), *start) : ScriptLanguages::Detected();
        if (const int at = interpreter->findText(q(d.id)); !d.id.empty() && at >= 0) interpreter->setCurrentIndex(at);
    });
}

// ---- the confirmation ----------------------------------------------------------------------------------------------

QString ScriptRunDialog::describe(const ScriptRunRequest &r, const ScriptReach &reach, bool encrypted)
{
    const auto &s = r.script;
    const QString language = q(ScriptLanguages::displayName(s.interpreter));
    const auto *def = ScriptLanguages::find(s.interpreter);
    const qsizetype crlf = QByteArray::fromStdString(s.body).count("\r\n"), lines = std::count(s.body.begin(), s.body.end(), '\n') + (s.body.empty() || s.body.back() != '\n');
    QStringList out;
    out << QStringLiteral("Script: %1").arg(r.name.isEmpty() ? QStringLiteral("untitled") : r.name);
    out << QStringLiteral("Language: %1, run as %2").arg(language, def ? q(base::Text::join(def->before, " ").empty() ? def->program : def->program + " " + base::Text::join(def->before, " ")) : QString());
    out << QStringLiteral("Size: %1 bytes, %2 line%3, lines end in %4").arg(QLocale().toString(qulonglong(s.body.size()))).arg(lines).arg(lines == 1 ? "" : "s")
               .arg(ScriptText::eolName(crlf > 0 ? ScriptText::Eol::Crlf : ScriptText::Eol::Lf));
    if (def && def->utf8Bom) out << QStringLiteral("The agent adds the UTF-8 byte order mark PowerShell needs.");
    if (!s.args.empty()) {
        QStringList args;
        for (const std::string &a : s.args) args << u'[' + q(a) + u']';
        out << QStringLiteral("Arguments: %1").arg(args.join(u' '));
    }
    for (const fleet::ScriptCheck &c : s.checks) out << QStringLiteral("Check: %1").arg(checkLine(c));
    out << QStringLiteral("Time limit: %1 min. Machines may pick it up for %2.").arg(s.timeoutSec / 60).arg(r.validMinutes < 120 ? QStringLiteral("%1 min").arg(r.validMinutes) : QStringLiteral("%1 h").arg(r.validMinutes / 60));
    QStringList groups;
    for (const std::string &g : r.target.groups) groups << q(g);
    out << QString() << (r.target.all ? QStringLiteral("On: every machine") : groups.isEmpty() ? QStringLiteral("On: chosen machines") : QStringLiteral("On: host groups %1").arg(groups.join(QStringLiteral(", "))));
    out << reach.text(language);
    QStringList names = reach.run + reach.offline;
    const qsizetype more = names.size() - 8;
    if (more > 0) names = names.mid(0, 8) << QStringLiteral("and %1 more").arg(more);
    if (!names.isEmpty()) out << names.join(QStringLiteral(", "));
    if (!encrypted && (r.target.all || !groups.isEmpty())) out << QStringLiteral("Machines this console does not know yet are included if they match.");
    out << QStringLiteral("Only an agent knows whether its owner allows %1; one that does not refuses.").arg(language);
    return out.join(u'\n');
}

ScriptRunDialog::ScriptRunDialog(const ScriptRunRequest &r, const ScriptReach &reach, const std::vector<fleet::ScriptWarning> &warnings, const QString &keyFile,
                                 bool canStage, QWidget *parent)
    : QDialog(parent), m_counts(RunRules::needsNumber(r.target, reach.machines())), m_expected(reach.machines()), m_request(r), m_reach(reach), m_summary(new QLabel(describe(r, reach))),
      m_fingerprint(new QLabel(ScriptText::fingerprint(QByteArray::fromStdString(r.script.body)))), m_warnings(new QLabel), m_key(new QLineEdit(keyFile)),
      m_number(new QLineEdit), m_run(new QPushButton(QStringLiteral("Sign and run"))), m_stage(new QPushButton(QStringLiteral("Stage this instead…"))), m_encrypt(new EncryptChoice)
{
    setWindowTitle(QStringLiteral("Sign and run"));
    for (QLabel *l : {m_summary, m_fingerprint, m_warnings}) {   // names and paths in it come from elsewhere: never markup
        l->setTextFormat(Qt::PlainText);
        l->setWordWrap(true);
        l->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    }
    m_summary->setAccessibleName(QStringLiteral("What will run, and where"));
    m_fingerprint->setAccessibleName(QStringLiteral("Fingerprint of the script text"));
    m_fingerprint->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_fingerprint->setText(m_fingerprint->text().insert(32, u'\n'));
    QStringList notes;
    for (const fleet::ScriptWarning &w : warnings) notes << QStringLiteral("• ") + q(w.text);
    m_warnings->setText(notes.join(u'\n'));
    m_warnings->setAccessibleName(QStringLiteral("Warnings"));
    m_warnings->setVisible(!notes.isEmpty());
    m_warnings->setStyleSheet(QStringLiteral("color: %1;").arg(ui_style::toneColor(ui_style::Tone::Warning, palette()).name()));
    m_key->setPlaceholderText(QStringLiteral("Signing key file (base64 Ed25519 secret key)"));
    m_key->setAccessibleName(QStringLiteral("Signing key file"));
    auto *browse = new QPushButton(QStringLiteral("Choose…"));
    browse->setAccessibleName(QStringLiteral("Choose the signing key file"));
    browse->setAutoDefault(false);
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getOpenFileName(this, QStringLiteral("Signing key"));
        if (!f.isEmpty()) m_key->setText(f);
    });
    auto *keyRow = new QHBoxLayout;
    keyRow->addWidget(m_key, 1);
    keyRow->addWidget(browse);
    keyRow->addWidget(new ui_style::InfoBubble(QStringLiteral("signing"), QStringLiteral("The key is read only to sign, and to open the output when it is encrypted. It never leaves this computer.")));
    auto *number = new QLabel(QStringLiteral("This reaches %1. Type %2 to go on:").arg(machineCount(m_expected)).arg(m_expected));
    number->setWordWrap(true);
    m_number->setAccessibleName(QStringLiteral("Number of machines, to confirm"));
    number->setVisible(m_counts);
    m_number->setVisible(m_counts);
    m_encrypt->setTarget(r.target);
    connect(m_encrypt, &EncryptChoice::changed, this, &ScriptRunDialog::update);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    m_run->setObjectName(QStringLiteral("primary"));
    m_run->setAccessibleName(QStringLiteral("Sign and run the script"));
    m_stage->setAccessibleName(QStringLiteral("Stage this script in rings instead"));
    m_stage->setAutoDefault(false);
    m_stage->setVisible(canStage);
    buttons->addButton(m_stage, QDialogButtonBox::ActionRole);
    buttons->addButton(m_run, QDialogButtonBox::AcceptRole);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_stage, &QPushButton::clicked, this, [this] { done(kStage); });
    for (QLineEdit *e : {m_key, m_number}) connect(e, &QLineEdit::textChanged, this, &ScriptRunDialog::update);

    auto *l = new QVBoxLayout(this);
    l->addWidget(m_summary);
    l->addWidget(new QLabel(QStringLiteral("SHA-256 of the script text (Script history shows the same):")));
    for (QWidget *w : std::initializer_list<QWidget *>{m_fingerprint, m_warnings, number, m_number}) l->addWidget(w);
    l->addWidget(new QLabel(QStringLiteral("Signing key:")));
    l->addLayout(keyRow);
    l->addWidget(m_encrypt);
    l->addWidget(buttons);
    setMinimumWidth(560);
    update();
}

void ScriptRunDialog::update()
{
    m_summary->setText(describe(m_request, m_reach, m_encrypt->on()));
    const bool counted = !m_counts || m_number->text().trimmed() == QString::number(m_expected);
    m_run->setEnabled(counted && !keyFile().isEmpty() && !m_encrypt->blocked());
}

} // namespace updraft::fleet_ui
