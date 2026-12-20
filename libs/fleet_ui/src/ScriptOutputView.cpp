#include "updraft/fleet_ui/ScriptOutputView.h"
#include "updraft/fleet_ui/InstallLogView.h"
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

namespace { enum Col { Machine, Result, Exit, Checks, Output, ColCount }; }

ScriptOutputView::ScriptOutputView(QWidget *parent)
    : QWidget(parent), m_results(new QTableWidget(0, ColCount)), m_output(new OutputPane(QStringLiteral("Script output"))), m_note(new QLabel)
{
    m_results->setHorizontalHeaderLabels({"Machine", "Result", "Exit code", "Checks", "Output"});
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
    l->addWidget(m_note);
    connect(m_results, &QTableWidget::itemSelectionChanged, this, [this] { emit machineSelected(selectedMachine()); });
}

QString ScriptOutputView::outcomeText(const QJsonObject &m)
{
    const QString outcome = m.value(u"outcome").toString(), code = m.value(u"code").toString(), install = m.value(u"install").toString();
    if (!install.isEmpty()) return InstallLogView::stateText(install);
    if (!m.value(u"final").toBool() && code == u"started") return QStringLiteral("Running");
    if (!m.value(u"final").toBool() && code == u"queued") return QStringLiteral("Queued");
    if (outcome == u"applied") return m.value(u"exit_code").isDouble() ? QStringLiteral("Passed") : QStringLiteral("Applied");   // a script's checks passed
    if (outcome == u"refused") return QStringLiteral("Refused (%1)").arg(code);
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
    m_results->setRowCount(0);
    for (const QJsonValue &v : machines) {
        const QJsonObject m = v.toObject();
        const int row = m_results->rowCount();
        m_results->insertRow(row);
        const auto set = [&](int col, const QString &text) { auto *it = new QTableWidgetItem(text); m_results->setItem(row, col, it); return it; };
        const QString id = m.value(u"machine").toString();
        set(Machine, id.left(12))->setData(Qt::UserRole, id);
        auto *result = set(Result, outcomeText(m));
        const bool final = m.value(u"final").toBool();
        const QString install = m.value(u"install").toString();
        const bool installEnded = install == u"succeeded" || install == u"failed" || install == u"rolledback";
        if (installEnded) result->setForeground(ui_style::toneColor(install == u"succeeded" ? ui_style::Tone::Success : ui_style::Tone::Danger, palette()));
        else if (!install.isEmpty()) {}
        else if (final) result->setForeground(ui_style::toneColor(m.value(u"outcome").toString() == u"applied" ? ui_style::Tone::Success : ui_style::Tone::Danger, palette()));
        set(Exit, final ? QString::number(m.value(u"exit_code").toInt()) + (m.value(u"timed_out").toBool() ? QStringLiteral(" (timed out)") : QString()) : QString());
        set(Checks, checksText(m));
        set(Output, QLocale().formattedDataSize(m.value(u"output_bytes").toInteger()));
        if (id == keep) m_results->selectRow(row);
    }
}

void ScriptOutputView::clearOutput()
{
    m_output->reset();
    m_note->clear();
}

void ScriptOutputView::appendChunks(const QJsonArray &chunks) { m_output->append(chunks); }

void ScriptOutputView::setState(bool running, bool final, bool truncated)
{
    QStringList parts;
    if (running && !final) parts << QStringLiteral("Running: new output appears every few seconds.");
    if (truncated) parts << QStringLiteral("Output was cut short at the agent's limit; the rest was not sent.");
    m_note->setText(parts.join(QLatin1Char(' ')));
}

QString ScriptOutputView::selectedMachine() const
{
    const auto sel = m_results->selectedItems();
    return sel.isEmpty() ? QString() : m_results->item(sel.first()->row(), Machine)->data(Qt::UserRole).toString();
}

ScriptOutputWatcher::ScriptOutputWatcher(QtFleetClient *client, ScriptOutputView *view, QObject *parent)
    : QObject(parent), m_client(client), m_view(view)
{
    m_timer.setInterval(kPollMs);
    connect(&m_timer, &QTimer::timeout, this, &ScriptOutputWatcher::poll);
    connect(view, &ScriptOutputView::machineSelected, this, &ScriptOutputWatcher::chooseMachine);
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
    if (m_command.isEmpty()) { m_timer.stop(); return; }
    m_timer.start();
    poll();
}

void ScriptOutputWatcher::chooseMachine(const QString &machine)
{
    if (machine == m_machine) return;
    ++m_generation;
    m_machine = machine;
    m_after = 0;
    m_final = false;
    m_inFlight = false;
    m_view->clearOutput();
    if (!machine.isEmpty()) fetchOutput();
}

void ScriptOutputWatcher::poll()
{
    fetchResults();
    if (!m_machine.isEmpty() && !m_final && !m_inFlight) fetchOutput();
}

void ScriptOutputWatcher::fetchResults()
{
    const int gen = m_generation;
    m_client->request("GET", QStringLiteral("/admin/commands/%1/machines").arg(m_command), {}, [this, gen](int status, const QJsonObject &body) {
        if (gen != m_generation || status != 200) return;
        const QJsonArray machines = body.value(u"machines").toArray();
        m_view->setResults(machines);
        if (m_machine.isEmpty() && !machines.isEmpty()) m_view->results()->selectRow(0);   // the first machine, so output shows at once
    });
}

void ScriptOutputWatcher::fetchOutput()
{
    const int gen = m_generation;
    m_inFlight = true;
    const QString path = QStringLiteral("/admin/commands/%1/output?machine=%2&after=%3").arg(m_command, m_machine).arg(m_after);
    m_client->request("GET", path, {}, [this, gen](int status, const QJsonObject &body) {
        if (gen != m_generation) return;
        m_inFlight = false;
        if (status != 200) return;
        m_view->appendChunks(body.value(u"chunks").toArray());
        m_after = body.value(u"next").toInteger(m_after);
        if (body.value(u"more").toBool()) { fetchOutput(); return; }
        m_final = body.value(u"final").toBool();
        m_view->setState(true, m_final, body.value(u"truncated").toBool());
    });
}

} // namespace updraft::fleet_ui
