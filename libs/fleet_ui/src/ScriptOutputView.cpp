#include "updraft/fleet_ui/ScriptOutputView.h"
#include "updraft/fleet/Collect.h"
#include "updraft/fleet_ui/PrivateScripts.h"
#include "updraft/fleet_ui/CollectedFiles.h"
#include "updraft/fleet/Vms.h"
#include "updraft/fleet_ui/InstallLogView.h"
#include "updraft/fleet_ui/RemovedText.h"
#include "updraft/fleet_ui/SecondSignature.h"
#include "updraft/ui_style/Theme.h"

#include <QEvent>
#include <QFontDatabase>
#include <QHeaderView>
#include <QJsonObject>
#include <QScrollBar>
#include <QSplitter>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

namespace { enum Col { Machine, Result, Exit, Checks, Output, SignedBy, ColCount }; }

ScriptOutputView::ScriptOutputView(QWidget *parent)
    : QWidget(parent), m_results(new QTableWidget(0, ColCount)), m_output(new OutputPane(QStringLiteral("Script output"))), m_note(new QLabel), m_saveFiles(new QPushButton(QStringLiteral("Save files…"))),
      m_openKey(new QPushButton(QStringLiteral("Open with key…")))
{
    m_results->setHorizontalHeaderLabels({"Machine", "Result", "Exit code", "Checks", "Output", "Signed by"});
    m_results->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_results->setSelectionMode(QAbstractItemView::SingleSelection);
    m_results->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_results->verticalHeader()->hide();
    m_results->setShowGrid(false);
    m_results->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_results->horizontalHeader()->setSectionResizeMode(Checks, QHeaderView::Stretch);
    m_results->setAccessibleName(QStringLiteral("Script results per machine"));
    m_output->setPlaceholderText(QStringLiteral("Choose a machine to see what the script printed."));
    m_note->setProperty("muted", true);
    m_note->setAccessibleName(QStringLiteral("Script output status"));
    auto *split = new QSplitter(Qt::Vertical);
    split->addWidget(m_results);
    split->addWidget(m_output);
    split->setStretchFactor(1, 2);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(split, 1);
    m_saveFiles->setAccessibleName(QStringLiteral("Save the files this machine sent"));
    m_saveFiles->hide();
    connect(m_saveFiles, &QPushButton::clicked, this, &ScriptOutputView::saveFilesRequested);
    m_openKey->setAccessibleName(QStringLiteral("Open the encrypted output with a signing key"));
    m_openKey->hide();
    connect(m_openKey, &QPushButton::clicked, this, &ScriptOutputView::keyRequested);
    auto *foot = new QHBoxLayout;
    foot->addWidget(m_note, 1);
    foot->addWidget(m_saveFiles);
    foot->addWidget(m_openKey);
    l->addLayout(foot);
    connect(m_results, &QTableWidget::itemSelectionChanged, this, [this] { emit machineSelected(selectedMachine()); });
}

QString ScriptOutputView::outcomeText(const QJsonObject &m)
{
    const QString outcome = m.value(u"outcome").toString(), code = m.value(u"code").toString(), install = m.value(u"install").toString();
    if (!install.isEmpty()) return InstallLogView::stateText(install);
    if (!m.value(u"final").toBool() && code == u"started") return QStringLiteral("Running");
    if (!m.value(u"final").toBool() && code == u"queued") return QStringLiteral("Queued");
    if (!m.value(u"final").toBool() && code == u"paused") return QStringLiteral("Paused");
    if (outcome == u"applied") return m.value(u"exit_code").isDouble() ? QStringLiteral("Passed") : QStringLiteral("Applied");   // a script's checks passed
    if (outcome == u"refused") return QStringLiteral("Refused (%1)").arg(SignerText::refusal(code));
    return code.isEmpty() ? QStringLiteral("Failed") : QStringLiteral("Failed (%1)").arg(code);
}

QString ScriptOutputView::checksText(const QJsonObject &m)
{
    const QJsonArray checks = m.value(u"checks").toArray();
    if (checks.isEmpty()) return m.value(u"final").toBool() ? QStringLiteral("none") : QString();
    QStringList failed;
    for (const QJsonValue &c : checks) if (!c.toObject().value(u"pass").toBool()) failed << c.toObject().value(u"name").toString();
    const QString count = QStringLiteral("%1 of %2 passed").arg(checks.size() - failed.size()).arg(checks.size());
    return failed.isEmpty() ? count : QStringLiteral("%1: %2 failed").arg(count, failed.join(QStringLiteral(", ")));
}

void ScriptOutputView::setResults(const QJsonArray &machines)
{
    const QString keep = selectedMachine();
    const QSignalBlocker block(m_results);
    m_machines = machines;
    m_results->setRowCount(0);
    for (const QJsonValue &v : machines) {
        const QJsonObject m = v.toObject();
        const int row = m_results->rowCount();
        m_results->insertRow(row);
        const auto set = [&](int col, const QString &text) { auto *it = new QTableWidgetItem(text); m_results->setItem(row, col, it); return it; };
        const QString id = m.value(u"machine").toString();
        set(Machine, m_names.value(id, id.left(12)))->setData(Qt::UserRole, id);
        auto *result = set(Result, outcomeText(m));
        result->setToolTip(reasonText(m));
        const bool final = m.value(u"final").toBool();
        const QString install = m.value(u"install").toString();
        const bool installEnded = install == u"succeeded" || install == u"failed" || install == u"rolledback";
        if (installEnded) result->setForeground(ui_style::toneColor(install == u"succeeded" ? ui_style::Tone::Success : ui_style::Tone::Danger, palette()));
        else if (!install.isEmpty()) {}
        else if (final) result->setForeground(ui_style::toneColor(m.value(u"outcome").toString() == u"applied" ? ui_style::Tone::Success : ui_style::Tone::Danger, palette()));
        set(Exit, final && m.value(u"exit_code").isDouble() ? QString::number(m.value(u"exit_code").toInt()) + (m.value(u"timed_out").toBool() ? QStringLiteral(" (timed out)") : QString()) : QString());
        set(Checks, checksText(m));
        set(Output, RemovedText::size(m));
        set(SignedBy, SignerText::of(m, m_trust));
        if (id == keep) m_results->selectRow(row);
    }
    emit resultsChanged();
}

QJsonObject ScriptOutputView::selectedResult() const
{
    const QString id = selectedMachine();
    for (const QJsonValue &v : m_machines) if (!id.isEmpty() && v.toObject().value(u"machine").toString() == id) return v.toObject();
    return {};
}

// The code of a refused or failed snapshot op in words; "" for anything else.
QString ScriptOutputView::reasonText(const QJsonObject &m)
{
    QString why = m.value(u"outcome").toString() == u"applied" ? QString() : QString::fromStdString(fleet::Vms::snapshotReason(m.value(u"code").toString().toStdString()));
    if (why.isEmpty()) return why;
    why[0] = why[0].toUpper();
    return why + u'.';
}

void ScriptOutputView::clearOutput()
{
    m_output->reset();
    m_files.clear();
    m_saveFiles->hide();
    m_note->clear();
    PrivateScripts::show({}, m_note, m_openKey);
}

void ScriptOutputView::appendChunks(const QJsonArray &chunks)
{
    for (const QJsonValue &v : chunks)
        if (v.toObject().value(u"stream").toString() == u"file") m_files += v.toObject().value(u"data").toString().toLatin1();
    m_output->append(chunks);
}

void ScriptOutputView::setState(bool running, bool final, bool truncated, const QString &removed, const QString &sealed)
{
    QStringList parts;
    if (!removed.isEmpty()) parts << removed;
    if (const QString note = PrivateScripts::noteText(sealed); !note.isEmpty()) parts << note;
    PrivateScripts::show(sealed, m_note, m_openKey);
    if (running && !final) parts << QStringLiteral("Running: new output appears every few seconds.");
    if (truncated) parts << QStringLiteral("Output was cut short at the agent's limit; the rest was not sent.");
    const auto sel = m_results->selectedItems();
    if (const QString why = sel.isEmpty() ? QString() : m_results->item(sel.first()->row(), Result)->toolTip(); !why.isEmpty()) parts << why;
    m_note->setText(parts.join(QLatin1Char(' ')));
    m_saveFiles->setVisible(final && !m_files.isEmpty());
}

bool ScriptOutputView::hasPictures() const
{
    return m_output->toPlainText().contains(QLatin1String(fleet::Collect::kPictures) + u':');
}

QString ScriptOutputView::selectedMachine() const
{
    const auto sel = m_results->selectedItems();
    return sel.isEmpty() ? QString() : m_results->item(sel.first()->row(), Machine)->data(Qt::UserRole).toString();
}

ScriptOutputWatcher::ScriptOutputWatcher(QtFleetClient *client, ScriptOutputView *view, QObject *parent)
    : QObject(parent), m_client(client), m_view(view), m_timer(client)
{
    m_timer.setInterval(kPollMs);
    connect(&m_timer, &LiveTimer::timeout, this, &ScriptOutputWatcher::poll);
    connect(view, &ScriptOutputView::machineSelected, this, &ScriptOutputWatcher::chooseMachine);
    connect(view, &ScriptOutputView::keyRequested, client, &QtFleetClient::keyWanted);
    connect(client, &QtFleetClient::keysChanged, this, &ScriptOutputWatcher::again);
    connect(view, &ScriptOutputView::saveFilesRequested, this, [this] {
        CollectedFilesDialog d(m_command, m_machine, m_view->files(), nullptr, m_view->window());
        d.setMachineKeys(m_client->machineKeys(m_machine));
        if (m_view->hasPictures()) d.offerPictures();
        d.exec();
    });
}

void ScriptOutputWatcher::watch(const QString &commandId)
{
    if (commandId == m_command) return;
    ++m_generation;
    m_command = commandId;
    m_machine.clear();
    m_after = 0;
    m_final = false;
    m_inFlight = false;
    m_view->setResults({});
    m_view->clearOutput();
    m_timer.setTopics(m_command.isEmpty() ? QStringList() : QStringList{QStringLiteral("command:") + m_command});
    if (m_command.isEmpty()) { m_timer.stop(); return; }
    m_timer.start();
    poll();
}

void ScriptOutputWatcher::chooseMachine(const QString &machine)
{
    if (machine == m_machine) return;
    m_machine = machine;
    again();
}

void ScriptOutputWatcher::again()
{
    ++m_generation;
    m_after = 0;
    m_final = false;
    m_inFlight = false;
    m_view->clearOutput();
    if (!m_machine.isEmpty()) fetchOutput();
}

void ScriptOutputWatcher::poll()
{
    fetchResults();
    if (!m_machine.isEmpty() && !m_final && !m_inFlight) fetchOutput();
}

void ScriptOutputWatcher::fetchResults()
{
    const int gen = m_generation;
    m_client->poll(QStringLiteral("/admin/commands/%1/machines").arg(m_command), [this, gen](int status, const QJsonObject &body) {
        if (gen != m_generation || status != 200) return;
        const QJsonArray machines = body.value(u"machines").toArray();
        m_view->setResults(machines);
        if (body.contains(u"removed")) m_view->setState(false, true, false, RemovedText::note(body, QStringLiteral("The command")));   // while its row was still shown
        if (m_machine.isEmpty() && !machines.isEmpty()) m_view->results()->selectRow(0);   // the first machine, so output shows at once
    });
}

void ScriptOutputWatcher::fetchOutput()
{
    const int gen = m_generation;
    m_inFlight = true;
    const QString path = QStringLiteral("/admin/commands/%1/output?machine=%2&after=%3").arg(m_command, m_machine).arg(m_after);
    m_client->poll(path, [this, gen](int status, const QJsonObject &body) {
        if (gen != m_generation) return;
        m_inFlight = false;
        if (status == 403) { m_final = true; m_view->note()->setText(body.value(u"message").toString()); }   // the role may not read this
        if (status != 200) return;
        m_view->appendChunks(body.value(u"chunks").toArray());
        m_after = body.value(u"next").toInteger(m_after);
        if (body.value(u"more").toBool()) { fetchOutput(); return; }
        m_final = body.value(u"final").toBool();
        m_view->setState(true, m_final, body.value(u"truncated").toBool(), RemovedText::note(body, QStringLiteral("The output")), body.value(u"sealed").toString());
    });
}

} // namespace updraft::fleet_ui
