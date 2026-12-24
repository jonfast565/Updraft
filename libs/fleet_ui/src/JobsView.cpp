#include "updraft/fleet_ui/JobsView.h"
#include "updraft/fleet_ui/PrivateScripts.h"
#include "updraft/fleet_ui/InstallLogView.h"
#include "updraft/fleet_ui/RemovedText.h"
#include "updraft/fleet_ui/RolloutsPage.h"
#include "updraft/fleet_ui/ScriptOutputView.h"
#include "updraft/fleet_ui/SecondSignature.h"
#include "updraft/code_edit/ScriptText.h"
#include "updraft/fleet_ui/WorkControls.h"
#include "updraft/ui_style/Theme.h"

#include <QDateTime>
#include <QEvent>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLocale>
#include <QSet>
#include <QSplitter>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

using code_edit::ScriptText;

namespace { enum Col { When, Machine, Job, State, Exit, Checks, Output, ColCount }; }

std::optional<SignedScripts::Entry> SignedScripts::find(const QString &command) const
{
    const auto it = m_entries.constFind(command);
    return it == m_entries.constEnd() ? std::nullopt : std::optional<Entry>(*it);
}

// ---- the script text ------------------------------------------------------------------------------------------------

ScriptPane::ScriptPane(QWidget *parent) : QPlainTextEdit(parent), m_highlighter(new ScriptHighlighter(document()))
{
    setReadOnly(true);
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    setAccessibleName(QStringLiteral("Script text"));
    setPlaceholderText(QStringLiteral("Choose a job to see its script."));
}

void ScriptPane::setScript(const QString &interpreter, const QString &body)
{
    m_highlighter->setInterpreter(interpreter);
    setPlainText(body);
}

void ScriptPane::changeEvent(QEvent *e)
{
    QPlainTextEdit::changeEvent(e);
    if (e->type() == QEvent::PaletteChange) m_highlighter->rehighlight();
}

void ScriptPane::clearScript()
{
    m_highlighter->setInterpreter({});
    clear();
}

// ---- the view -------------------------------------------------------------------------------------------------------

JobsView::JobsView(QWidget *parent)
    : QWidget(parent), m_table(new QTableWidget(0, ColCount)), m_script(new ScriptPane), m_output(new OutputPane(QStringLiteral("Job output"))), m_signers(new QLabel),
      m_title(new QLabel), m_sourceLabel(new QLabel), m_meta(new QLabel), m_note(new QLabel), m_controlNote(new QLabel),
      m_stop(new QPushButton(QStringLiteral("Stop"))), m_pause(new QPushButton(QStringLiteral("Pause"))), m_resume(new QPushButton(QStringLiteral("Resume"))),
      m_edit(new QPushButton(QStringLiteral("Open in editor"))), m_results(new QPushButton(QStringLiteral("All machines’ results…")))
{
    m_table->setHorizontalHeaderLabels({"When", "Machine", "Job", "State", "Exit code", "Checks", "Output"});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->setShowGrid(false);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(Checks, QHeaderView::Stretch);
    m_table->setAccessibleName(QStringLiteral("Job history"));
    QFont f = m_title->font();
    f.setBold(true);
    m_title->setFont(f);
    m_title->setAccessibleName(QStringLiteral("Selected job"));
    m_sourceLabel->setWordWrap(true);
    m_sourceLabel->setAccessibleName(QStringLiteral("Where the script text came from"));
    m_signers->setTextFormat(Qt::PlainText);
    m_signers->setWordWrap(true);
    m_signers->setAccessibleName(QStringLiteral("Who signed the selected job"));
    m_signers->hide();
    m_meta->setProperty("muted", true);
    m_meta->setWordWrap(true);
    m_meta->setAccessibleName(QStringLiteral("Script settings"));
    m_note->setProperty("muted", true);
    m_note->setAccessibleName(QStringLiteral("Job output status"));
    m_openKey = new QPushButton(QStringLiteral("Open with key…"));
    m_openKey->setAccessibleName(QStringLiteral("Open the encrypted output with a signing key"));
    m_openKey->hide();
    connect(m_openKey, &QPushButton::clicked, this, &JobsView::keyRequested);
    m_stop->setAccessibleName(QStringLiteral("Stop the selected job"));
    m_pause->setAccessibleName(QStringLiteral("Pause the selected job"));
    m_resume->setAccessibleName(QStringLiteral("Resume the selected job"));
    m_controlNote->setProperty("muted", true);
    m_controlNote->setWordWrap(true);
    m_controlNote->setAccessibleName(QStringLiteral("Why a job control is not offered"));
    auto *controls = new QHBoxLayout;
    controls->setContentsMargins(0, 0, 0, 0);
    using Op = fleet::JobControl::Op;
    for (const auto &[button, op] : {std::pair{m_stop, Op::Stop}, std::pair{m_pause, Op::Pause}, std::pair{m_resume, Op::Resume}}) {
        controls->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, op] {
            if (const auto jobs = JobControls::fit(op, selectedJobs()); !jobs.isEmpty()) emit controlRequested(op, jobs);
        });
    }
    controls->addWidget(m_controlNote, 1);
    m_edit->setAccessibleName(QStringLiteral("Open this script in the editor"));
    m_results->setAccessibleName(QStringLiteral("Results of this push on all its machines"));
    controls->addWidget(m_edit);
    controls->addWidget(m_results);
    connect(m_edit, &QPushButton::clicked, this, &JobsView::editRequested);
    connect(m_results, &QPushButton::clicked, this, [this] { if (!selectedCommand().isEmpty()) emit resultsRequested(selectedCommand()); });

    auto *code = new QSplitter(Qt::Horizontal);
    code->addWidget(m_script);
    code->addWidget(m_output);
    code->setChildrenCollapsible(false);
    auto *detail = new QWidget;
    auto *dl = new QVBoxLayout(detail);
    dl->setContentsMargins(0, 6, 0, 0);
    dl->addWidget(m_title);
    dl->addWidget(m_signers);
    dl->addLayout(controls);
    for (QWidget *w : {static_cast<QWidget *>(m_sourceLabel), static_cast<QWidget *>(m_meta)}) dl->addWidget(w);
    dl->addWidget(code, 1);
    auto *foot = new QHBoxLayout;
    foot->addWidget(m_note, 1);
    foot->addWidget(m_openKey);
    dl->addLayout(foot);
    auto *split = new QSplitter(Qt::Vertical);
    split->addWidget(m_table);
    split->addWidget(detail);
    split->setStretchFactor(0, 2);
    split->setStretchFactor(1, 3);
    split->setChildrenCollapsible(false);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(split);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] { emit jobSelected(selectedCommand(), selectedMachine()); updateControls(); });
    clearDetail();
}

QString JobsView::describe(const QJsonObject &job)
{
    const QString action = job.value(u"action").toString(), subject = job.value(u"subject").toString();
    if (action == u"run-script") {
        const QString interpreter = job.value(u"interpreter").toString();
        if (job.value(u"sealed").toBool()) return QStringLiteral("Script (encrypted)");
        return interpreter.isEmpty() ? QStringLiteral("Script") : QStringLiteral("Script (%1)").arg(interpreter);
    }
    QJsonObject c = job;   // the rollouts list names the subject by action
    c.insert(QStringLiteral("file"), subject);
    c.insert(QStringLiteral("hosts"), subject);
    c.insert(QStringLiteral("product"), action == u"install" || action == u"rollback" ? subject : QString());
    return RolloutsPage::describe(c);
}

QString JobsView::machineText(const QString &id) const
{
    const QString name = m_names.value(id);
    return name.isEmpty() ? id.left(12) : name;
}

void JobsView::setMachineNames(const QHash<QString, QString> &names)
{
    m_names = names;
    for (int r = 0; r < m_table->rowCount(); ++r)
        m_table->item(r, Machine)->setText(machineText(m_jobs.at(r).toObject().value(u"machine").toString()));
}

void JobsView::setJobs(const QJsonArray &jobs)
{
    QSet<std::pair<QString, QString>> keep;
    for (const QJsonObject &j : selectedJobs()) keep.insert({j.value(u"command").toString(), j.value(u"machine").toString()});
    const QSignalBlocker block(m_table);
    m_jobs = jobs;
    m_table->setRowCount(0);
    for (const QJsonValue &v : jobs) {
        const QJsonObject j = v.toObject();
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        const auto set = [&](int col, const QString &text) { auto *it = new QTableWidgetItem(text); m_table->setItem(row, col, it); return it; };
        const QDateTime updated = QDateTime::fromString(j.value(u"updated").toString(), Qt::ISODate);
        set(When, QLocale().toString(updated.toLocalTime(), QLocale::ShortFormat));
        set(Machine, machineText(j.value(u"machine").toString()));
        set(Job, describe(j));
        auto *state = set(State, ScriptOutputView::outcomeText(j));
        const QString install = j.value(u"install").toString();
        const bool ended = j.value(u"final").toBool() || install == u"succeeded" || install == u"failed" || install == u"rolledback";
        if (ended) state->setForeground(ui_style::toneColor(j.value(u"outcome").toString() == u"applied" && install != u"failed" ? ui_style::Tone::Success : ui_style::Tone::Danger, palette()));
        const bool hasExit = j.value(u"exit_code").isDouble();
        set(Exit, hasExit && j.value(u"final").toBool() ? QString::number(j.value(u"exit_code").toInt()) + (j.value(u"timed_out").toBool() ? QStringLiteral(" (timed out)") : QString()) : QString());
        set(Checks, ScriptOutputView::checksText(j));
        set(Output, RemovedText::size(j));
        if (keep.contains({j.value(u"command").toString(), j.value(u"machine").toString()}))
            m_table->selectionModel()->select(m_table->model()->index(row, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
    }
    m_table->setAccessibleDescription(QStringLiteral("%1 jobs").arg(jobs.size()));
    updateControls();
}

// Offered only where they can apply to what the machine last reported; the agent still has the last word.
void JobsView::updateControls()
{
    using Op = fleet::JobControl::Op;
    const auto jobs = selectedJobs();
    QStringList note;
    for (const auto &[button, op] : {std::pair{m_stop, Op::Stop}, std::pair{m_pause, Op::Pause}, std::pair{m_resume, Op::Resume}}) {
        const auto fit = JobControls::fit(op, jobs).size();
        button->setEnabled(fit > 0);
        if (jobs.size() > 1 && fit > 0) note << QStringLiteral("%1: %2 of %3").arg(JobControls::opText(op)).arg(fit).arg(jobs.size());
    }
    m_controlNote->setText(jobs.size() > 1 ? note.isEmpty() ? QStringLiteral("None of these can be stopped or paused.") : note.join(QStringLiteral(" · ")) : JobControls::of(selectedJob()).note);
    if (jobs.size() > 1) m_title->setText(QStringLiteral("%1 jobs").arg(jobs.size()));
    updateSigners();
    m_results->setEnabled(!selectedCommand().isEmpty());
}

void JobsView::setKeys(const fleet::CommandKeys &keys)
{
    m_keys = keys;
    updateSigners();
}

// What the machine reported after checking the signatures; the names are from this console's own keys file.
void JobsView::updateSigners()
{
    const QJsonObject job = selectedJob();
    const QString who = SignerText::of(job, m_keys);
    m_signers->setVisible(!who.isEmpty());
    m_signers->setText(job.value(u"outcome").toString() == u"refused" ? QStringLiteral("Refused. The command names: %1").arg(who) : QStringLiteral("Signed by %1, as the machine reported").arg(who));
}

QJsonObject JobsView::selectedJob() const
{
    const auto jobs = selectedJobs();
    return jobs.size() == 1 ? jobs.first() : QJsonObject();
}

QList<QJsonObject> JobsView::selectedJobs() const
{
    QList<QJsonObject> out;
    for (const QModelIndex &i : m_table->selectionModel()->selectedRows()) out << m_jobs.at(i.row()).toObject();
    return out;
}

// What a reader may believe about the text: the server's copy is only a copy; the console vouches for what it signed itself.
JobsView::Source JobsView::sourceOf(const QJsonObject &answer, const std::optional<SignedScripts::Entry> &signedHere)
{
    const QJsonObject script = answer.value(u"script").toObject();
    if (!signedHere) return script.isEmpty() ? Source::None : Source::Server;
    if (script.isEmpty()) return Source::Console;
    if (script.value(u"body").toString() != signedHere->body) return Source::Mismatch;
    if (!signedHere->whole) return Source::Console;
    const auto wire = [](const fleet::Script &s) { fleet::Command c; c.action = fleet::CommandAction::RunScript; c.script = s; return fleet::CommandCodec::encode(c); };
    return wire(scriptOf(script)) == wire(*signedHere->whole) ? Source::Console : Source::Mismatch;   // the arguments and checks as well
}

fleet::Script JobsView::scriptOf(const QJsonObject &o)
{
    fleet::Script s;
    s.interpreter = o.value(u"interpreter").toString().toStdString();
    s.body = o.value(u"body").toString().toStdString();
    s.timeoutSec = o.value(u"timeout_sec").toInt(fleet::Script::kDefaultTimeoutSec);
    for (const QJsonValue &a : o.value(u"args").toArray()) s.args.push_back(a.toString().toStdString());
    for (const QJsonValue &v : o.value(u"checks").toArray()) {
        const QJsonObject c = v.toObject();
        const auto kind = fleet::Script::kindFromName(c.value(u"kind").toString().toStdString());
        if (!kind) continue;
        fleet::ScriptCheck check{c.value(u"name").toString().toStdString(), *kind, c.value(u"value").toString().toStdString(), {}};
        for (const QJsonValue &a : c.value(u"args").toArray()) check.args.push_back(a.toString().toStdString());
        s.checks.push_back(std::move(check));
    }
    return s;
}

QString JobsView::sourceText(Source s)
{
    switch (s) {
    case Source::Console: return QStringLiteral("Signed by this console: this is the text it signed.");
    case Source::Mismatch: return QStringLiteral("The server's copy differs. This is what this console signed.");
    case Source::Server: return QStringLiteral("The server's copy, which this console cannot verify.");
    case Source::None: break;
    }
    return {};
}

QString JobsView::metaText(const QJsonObject &s)
{
    QStringList parts{s.value(u"interpreter").toString()};
    const int args = int(s.value(u"args").toArray().size());
    if (args > 0) parts << QStringLiteral("%1 argument%2").arg(args).arg(args == 1 ? QString() : QStringLiteral("s"));
    if (s.value(u"timeout_sec").isDouble()) parts << QStringLiteral("timeout %1 min").arg(s.value(u"timeout_sec").toInt() / 60);
    QStringList checks;
    for (const QJsonValue &c : s.value(u"checks").toArray()) checks << c.toObject().value(u"name").toString();
    if (!checks.isEmpty()) parts << QStringLiteral("checks: %1").arg(checks.join(QStringLiteral(", ")));
    parts.removeAll(QString());
    return parts.join(QStringLiteral(" · "));
}

void JobsView::clearDetail()
{
    m_source = Source::None;
    m_title->setText(QStringLiteral("Select a job"));
    m_sourceLabel->clear();
    m_sourceLabel->hide();
    m_meta->clear();
    m_script->clearScript();
    m_output->reset();
    m_output->setPlaceholderText(QStringLiteral("What the job printed shows here."));
    m_note->clear();
    PrivateScripts::show({}, m_note, m_openKey);
    m_edit->setEnabled(false);
    m_body.clear();
    m_shown = {};
}

void JobsView::showScript(const QJsonObject &answer, const std::optional<SignedScripts::Entry> &signedHere)
{
    const QJsonObject script = answer.value(u"script").toObject();
    m_source = sourceOf(answer, signedHere);
    const QString interpreter = signedHere ? signedHere->interpreter : script.value(u"interpreter").toString();
    const QString body = signedHere ? signedHere->body : script.value(u"body").toString();
    m_title->setText(describe(selectedJob()));
    m_sourceLabel->setVisible(m_source != Source::None);
    m_sourceLabel->setText(sourceText(m_source));
    colourSource();
    m_interpreter = interpreter;
    m_body = body.toUtf8();
    m_shown = signedHere && signedHere->whole ? *signedHere->whole : signedHere ? fleet::Script() : scriptOf(script);
    m_edit->setEnabled(m_source != Source::None);
    QStringList meta;
    if (!script.isEmpty()) meta << metaText(script);
    if (!m_body.isEmpty()) meta << QStringLiteral("SHA-256 %1").arg(ScriptText::fingerprint(m_body));
    m_meta->setText(meta.join(u'\n'));
    m_meta->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    if (m_source == Source::None) {
        const QString removed = RemovedText::note(answer, QStringLiteral("The command")), sealed = answer.contains(u"sealed") ? PrivateScripts::noteText(QStringLiteral("no-key")) : QString();
        m_script->clearScript();
        m_script->setPlaceholderText(!sealed.isEmpty() ? sealed : removed.isEmpty() ? QStringLiteral("This job has no script text: it is not a script.") : removed);
        return;
    }
    m_script->setScript(interpreter, body);
}

void JobsView::colourSource()
{
    const ui_style::Tone tone = m_source == Source::Console ? ui_style::Tone::Success : m_source == Source::Mismatch ? ui_style::Tone::Danger : ui_style::Tone::Warning;
    m_sourceLabel->setStyleSheet(QStringLiteral("color: %1;").arg(ui_style::toneColor(tone, palette()).name()));
}

void JobsView::changeEvent(QEvent *e)
{
    QWidget::changeEvent(e);
    if (e->type() != QEvent::PaletteChange) return;
    colourSource();
    if (!m_jobs.isEmpty()) setJobs(m_jobs);
}

void JobsView::setKept(const QString &text)
{
    if (text == m_kept) return;
    m_kept = text;
    emit keptChanged();
}

void JobsView::setOutputState(bool final, bool truncated, const QString &removed, const QString &sealed)
{
    QStringList parts;
    if (!removed.isEmpty()) parts << removed;
    if (const QString note = PrivateScripts::noteText(sealed); !note.isEmpty()) parts << note;
    PrivateScripts::show(sealed, m_note, m_openKey);
    m_output->setPlaceholderText(removed.isEmpty() ? QStringLiteral("What the job printed shows here.") : removed);
    if (!final) parts << (JobControls::paused(selectedJob()) ? QStringLiteral("Paused: output goes on when the job is resumed.") : QStringLiteral("Running: new output appears every few seconds."));
    if (truncated) parts << QStringLiteral("Output was cut short at the agent's limit; the rest was not sent.");
    m_note->setText(parts.join(QLatin1Char(' ')));
}

// ---- the watcher ----------------------------------------------------------------------------------------------------

JobsWatcher::JobsWatcher(QtFleetClient *client, JobsView *view, const SignedScripts *signedHere, QObject *parent)
    : QObject(parent), m_client(client), m_view(view), m_signed(signedHere), m_timer(client)
{
    m_timer.setInterval(kPollMs);
    m_timer.setTopics({QStringLiteral("commands")});
    connect(&m_timer, &LiveTimer::timeout, this, [this] { fetchJobs(); if (!m_command.isEmpty() && !m_final && !m_inFlight) fetchOutput(); });
    connect(view, &JobsView::jobSelected, this, &JobsWatcher::choose);
    connect(view, &JobsView::keyRequested, client, &QtFleetClient::keyWanted);
    connect(client, &QtFleetClient::keysChanged, this, &JobsWatcher::again);
}

void JobsWatcher::setActive(bool active)
{
    if (active == m_active) return;
    m_active = active;
    if (!active) { m_timer.stop(); return; }
    m_timer.start();
    fetchJobs();
}

void JobsWatcher::setMachine(const QString &machine)
{
    if (machine == m_machine) return;
    m_machine = machine;
    ++m_jobsGeneration;
    ++m_generation;
    m_command.clear();
    m_view->setJobs({});
    m_view->clearDetail();
    if (m_active) fetchJobs();
}

void JobsWatcher::refresh() { if (m_active) fetchJobs(); }

void JobsWatcher::fetchJobs()
{
    const int gen = m_jobsGeneration;
    const QString path = m_machine.isEmpty() ? QStringLiteral("/admin/jobs") : QStringLiteral("/admin/jobs?machine=%1").arg(m_machine);
    m_client->poll(path, [this, gen](int status, const QJsonObject &body) {
        if (gen != m_jobsGeneration || status != 200) return;
        m_view->setKept(RemovedText::kept(body, QStringLiteral("Finished jobs")));
        m_view->setJobs(body.value(u"jobs").toArray());
        if (m_command.isEmpty() && m_view->table()->rowCount() > 0) m_view->table()->selectRow(0);   // the newest, so a page opens with something to read
    });
}

void JobsWatcher::choose(const QString &command, const QString &machine)
{
    if (command == m_command && machine == m_jobMachine) return;
    m_command = command;
    m_jobMachine = machine;
    m_timer.setTopics(command.isEmpty() ? QStringList{QStringLiteral("commands")} : QStringList{QStringLiteral("commands"), QStringLiteral("command:") + command});
    again();
}

void JobsWatcher::again()
{
    ++m_generation;
    m_after = 0;
    m_final = false;
    m_inFlight = false;
    m_view->clearDetail();
    if (m_command.isEmpty()) return;
    fetchScript();
    fetchOutput();
}

void JobsWatcher::fetchScript()
{
    const int gen = m_generation;
    const QString command = m_command;
    m_client->poll(QStringLiteral("/admin/commands/%1/script").arg(command), [this, gen, command](int status, const QJsonObject &body) {
        if (gen != m_generation || status != 200) return;
        m_view->showScript(body, m_signed ? m_signed->find(command) : std::nullopt);
    });
}

void JobsWatcher::fetchOutput()
{
    const int gen = m_generation;
    m_inFlight = true;
    const QString path = QStringLiteral("/admin/commands/%1/output?machine=%2&after=%3").arg(m_command, m_jobMachine).arg(m_after);
    m_client->poll(path, [this, gen](int status, const QJsonObject &body) {
        if (gen != m_generation) return;
        m_inFlight = false;
        if (status == 403) { m_final = true; m_view->note()->setText(body.value(u"message").toString()); }   // the role may not read this
        if (status != 200) return;
        m_view->appendOutput(body.value(u"chunks").toArray());
        m_after = body.value(u"next").toInteger(m_after);
        if (body.value(u"more").toBool()) { fetchOutput(); return; }
        m_final = body.value(u"final").toBool();
        m_view->setOutputState(m_final, body.value(u"truncated").toBool(), RemovedText::note(body, QStringLiteral("The output")), body.value(u"sealed").toString());
    });
}

} // namespace updraft::fleet_ui
