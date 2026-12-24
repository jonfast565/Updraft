#include "updraft/ui/WorkPanel.h"

#include "updraft/base/Progress.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/ui_style/FormDialog.h"
#include "updraft/ui_style/Metrics.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QVBoxLayout>

#include <algorithm>
#include <map>

namespace updraft::ui {

using ui_style::Metrics;

WorkPanel::WorkPanel(QtAgentClient *agent, QWidget *parent)
    : Card({}, parent), m_agent(agent), m_table(new QTableWidget(0, 3)), m_title(ui_style::Labels::section()), m_line(ui_style::Labels::muted()),
      m_bar(new QProgressBar), m_stop(new QPushButton(tr("Stop…"))), m_pause(new QPushButton(tr("Pause"))), m_resume(new QPushButton(tr("Resume")))
{
    confirm = [this](const QString &q, const QString &c, const QString &v) { return ui_style::Confirm::lossy(this, q, c, v); };
    ui_style::Tables::prepare(m_table, tr("Work under way"));
    m_table->setHorizontalHeaderLabels({tr("Work"), tr("State"), tr("From")});
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_table->setColumnWidth(1, 200);
    m_table->setColumnWidth(2, 120);
    m_table->setItemDelegateForColumn(1, new ui_style::StatusBadgeDelegate(m_table));
    m_bar->setRange(0, 1000);
    m_bar->setTextVisible(false);   // the line says it: macOS draws no text on bars
    m_bar->setAccessibleName(tr("Progress"));
    m_pause->setToolTip(tr("Hold it at its next safe point"));

    auto *words = new QVBoxLayout;
    words->setSpacing(Metrics::Tight);
    words->addWidget(m_title);
    words->addWidget(m_line);
    auto *top = new QHBoxLayout;
    top->setSpacing(Metrics::Small);
    top->addLayout(words, 1);
    for (QPushButton *b : {m_pause, m_resume, m_stop}) top->addWidget(b, 0, Qt::AlignVCenter);
    body()->addWidget(m_table);
    body()->addLayout(top);
    body()->addWidget(m_bar);

    connect(m_stop, &QPushButton::clicked, this, &WorkPanel::stop);
    connect(m_pause, &QPushButton::clicked, this, [this] { request(QStringLiteral("pause"), selected()); });
    connect(m_resume, &QPushButton::clicked, this, [this] { request(QStringLiteral("resume"), selected()); });
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &WorkPanel::refreshSelected);
    connect(m_agent, &QtAgentClient::workChanged, this, &WorkPanel::refresh);
    connect(m_agent, &QtAgentClient::progressChanged, this, &WorkPanel::refresh);
    connect(m_agent, &QtAgentClient::workAnswered, this, &WorkPanel::onAnswer);
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, &WorkPanel::refreshSelected);
    refresh();
}

void WorkPanel::request(const QString &op, const QJsonObject &work)
{
    if (work.isEmpty()) return;
    m_waitingFor = op == u"pause" ? key(work) : QString();
    const int job = work.value(u"job").toInt(-1);
    if (job > 0) m_agent->controlWork(op, job);   // an install the agent numbered: the job, whatever started it
    else m_agent->controlWork(op, -1, work.value(u"command").toString());
}

// The work is the one that was asked about, also when the list has moved on by the time of the answer.
void WorkPanel::stop()
{
    const QJsonObject work = selected();
    if (work.isEmpty() || !confirm(tr("Stop \"%1\"?").arg(describe(work)), stopConsequence(work), tr("Stop"))) return;
    request(QStringLiteral("stop"), work);
}

QString WorkPanel::stopConsequence(const QJsonObject &work)
{
    if (work.value(u"state").toString() == u"queued") return tr("It has not started yet.");
    const QString kind = work.value(u"kind").toString(), phase = work.value(u"phase").toString();
    if (kind == u"script") return tr("What the script has already done stays as it is.");
    if (kind == u"fetch" || phase == u"download" || phase == u"resolve") return tr("Nothing has been installed yet.");
    return tr("What it has changed so far is rolled back.");
}

QJsonArray WorkPanel::pieces(const QJsonArray &work, const QJsonObject &progress)
{
    const int job = progress.value(u"job").toInt(-1);
    if (job <= 0 || !forJob(work, job).isEmpty()) return work;
    QJsonArray all = work;
    all.prepend(QJsonObject{{QStringLiteral("job"), job}, {QStringLiteral("kind"), QStringLiteral("install")}, {QStringLiteral("action"), progress.value(u"kind")},
                            {QStringLiteral("product"), progress.value(u"product")}, {QStringLiteral("version"), progress.value(u"version")},
                            {QStringLiteral("state"), QStringLiteral("running")}, {QStringLiteral("phase"), progress.value(u"phase")}});
    return all;
}

QString WorkPanel::phaseName(const QString &phase)
{
    static const std::map<QString, const char *> names{{QStringLiteral("resolve"), "Looking up the release"}, {QStringLiteral("download"), "Downloading"},
                                                       {QStringLiteral("preflight"), "Checking disk space"}, {QStringLiteral("install"), "Installing"},
                                                       {QStringLiteral("health"), "Checking that it works"}};
    const auto it = names.find(phase);
    return it == names.end() ? phase : tr(it->second);
}

QString WorkPanel::progressLine(const QJsonObject &p)
{
    const QString phase = p.value(u"phase").toString();
    QStringList parts{phaseName(phase)};
    if (phase == u"download" && p.contains(u"total"))
        parts << tr("%1 of %2").arg(QtText::bytesIec(p.value(u"bytes").toDouble()), QtText::bytesIec(p.value(u"total").toDouble()));
    if (phase == u"install" && p.contains(u"opCount"))
        parts << tr("step %1 of %2").arg(p.value(u"opIndex").toInt() + 1).arg(p.value(u"opCount").toInt());
    parts << QStringLiteral("%1%").arg(int(p.value(u"progress").toDouble() * 100));
    const double left = p.value(u"remaining").toDouble(-1);
    if (left >= 1) parts << tr("about %1 left").arg(QString::fromStdString(base::ProgressText::duration(left)));
    else if (p.contains(u"elapsed")) parts << tr("%1 so far").arg(QString::fromStdString(base::ProgressText::duration(p.value(u"elapsed").toDouble())));
    return parts.join(QStringLiteral(" · "));
}

bool WorkPanel::allows(const QJsonObject &work, const QString &op) { return work.value(u"can").toArray().contains(op); }

QJsonObject WorkPanel::forJob(const QJsonArray &work, int job)
{
    for (const auto &w : work)
        if (job > 0 && w.toObject().value(u"job").toInt(-1) == job) return w.toObject();
    return {};
}

QString WorkPanel::describe(const QJsonObject &w)
{
    const QString kind = w.value(u"kind").toString();
    if (kind == u"script") return tr("Script from the fleet");
    if (kind == u"fetch") return tr("Download from the fleet");
    static const std::map<QString, const char *> actions{{QStringLiteral("install"), "Install"}, {QStringLiteral("update"), "Update"}, {QStringLiteral("rollback"), "Roll back"}};
    const auto it = actions.find(w.value(u"action").toString());
    return QStringLiteral("%1 %2 %3").arg(it == actions.end() ? tr("Install") : tr(it->second), w.value(u"product").toString(), w.value(u"version").toString()).trimmed();
}

QString WorkPanel::stateText(const QJsonObject &w)
{
    static const std::map<QString, const char *> states{{QStringLiteral("running"), "Running"}, {QStringLiteral("paused"), "Paused"},
                                                        {QStringLiteral("pausing"), "Pausing at the next step"}, {QStringLiteral("queued"), "Waiting"}};
    const auto it = states.find(w.value(u"state").toString());
    QString text = it == states.end() ? w.value(u"state").toString() : tr(it->second);
    if (w.value(u"state").toString() == u"running" && !w.value(u"phase").toString().isEmpty()) text += QStringLiteral(" · ") + phaseName(w.value(u"phase").toString());
    return text;
}

bool WorkPanel::stopped(const QJsonObject &job)
{
    const QString error = job.value(u"error").toString();
    return error == u"cancelled" || error == u"download: cancelled" || error == u"resolve: cancelled";
}

QString WorkPanel::answerText(const QString &op, const QString &error, bool pending)
{
    static const std::map<QString, const char *> refusals{
        {QStringLiteral("not-stoppable"), "it is at a step that cannot be cut short safely (a health check, or a vendor installer that has started)"},
        {QStringLiteral("not-pausable"), "it cannot hold at this step"},
        {QStringLiteral("cannot-pause"), "this system cannot pause it"},
        {QStringLiteral("already-paused"), "it is already paused"},
        {QStringLiteral("not-paused"), "it is not paused"},
        {QStringLiteral("no-job"), "it has already ended"}};
    static const std::map<QString, std::pair<const char *, const char *>> verbs{
        {QStringLiteral("stop"), {"Stopping: it stops at its next safe point and what it changed is rolled back.", "Stopped."}},
        {QStringLiteral("pause"), {"Pausing: it holds at its next safe point.", "Paused."}},
        {QStringLiteral("resume"), {"Resumed.", "Resumed."}}};
    if (!error.isEmpty()) {
        const auto r = refusals.find(error);
        return tr("The agent did not %1 it: %2.").arg(op, r == refusals.end() ? error : tr(r->second));
    }
    const auto v = verbs.find(op);
    if (v == verbs.end()) return {};
    return tr(pending ? v->second.first : v->second.second);
}

void WorkPanel::onAnswer(const QString &op, const QString &error, bool pending)
{
    if (!error.isEmpty() || !pending) m_waitingFor.clear();
    emit answered(answerText(op, error, pending), !error.isEmpty(), pending);
}

QString WorkPanel::key(const QJsonObject &w)
{
    return w.value(u"job").toInt(-1) > 0 ? QStringLiteral("job:%1").arg(w.value(u"job").toInt()) : w.value(u"command").toString();
}

QJsonObject WorkPanel::selected() const
{
    const auto rows = m_table->selectionModel()->selectedRows();
    if (rows.isEmpty() || rows.first().row() >= m_work.size()) return {};
    return m_work[rows.first().row()].toObject();
}

void WorkPanel::refresh()
{
    const bool was = !m_work.isEmpty();
    const QString selectedKey = selected().isEmpty() ? QString() : key(selected());
    m_work = pieces(m_agent->work(), m_agent->progress());
    setVisible(!m_work.isEmpty());
    refreshTable(selectedKey);
    refreshSelected();
    if (m_work.isEmpty()) {
        m_tick.stop();
        m_waitingFor.clear();
        if (was) emit idle();
    } else if (!m_tick.isActive()) m_tick.start();
}

// Rebuilt from the agent's list; the selection stays on the same piece of work while it is there.
void WorkPanel::refreshTable(const QString &selectedKey)
{
    QSignalBlocker block(m_table);
    m_table->setRowCount(int(m_work.size()));
    int keep = m_work.isEmpty() ? -1 : 0;
    bool holds = false;
    for (int i = 0; i < m_work.size(); ++i) {
        const QJsonObject w = m_work[i].toObject();
        const QStringList cells{describe(w), stateText(w), w.value(u"command").toString().isEmpty() ? tr("This computer") : tr("The fleet")};
        for (int c = 0; c < cells.size(); ++c) m_table->setItem(i, c, new QTableWidgetItem(cells[c]));
        if (key(w) == selectedKey) keep = i;
        holds |= !m_waitingFor.isEmpty() && key(w) == m_waitingFor && held(w);
    }
    m_table->setFixedHeight(m_table->horizontalHeader()->sizeHint().height() + Metrics::rowHeight(m_table) * int(std::clamp<qsizetype>(m_work.size(), 1, 5)) + 2);
    m_table->setVisible(m_work.size() > 1);
    if (keep >= 0) m_table->selectRow(keep);
    if (holds) onAnswer(QStringLiteral("pause"), {}, false);   // "pausing" has become "paused"
}

void WorkPanel::refreshSelected()
{
    const QJsonObject w = selected(), p = m_agent->progressNow();
    const bool live = !p.isEmpty() && w.value(u"job").toInt(-1) == p.value(u"job").toInt(-2);
    const QString state = w.value(u"state").toString();
    const bool holding = state == u"paused" || state == u"pausing";
    m_title->setText(describe(w));
    m_line->setText(!live ? stateText(w) : holding ? stateText(w) + QStringLiteral(" · ") + progressLine(p) : progressLine(p));
    m_bar->setVisible(live);
    if (live) m_bar->setValue(int(p.value(u"progress").toDouble() * 1000));
    m_pause->setVisible(!holding);
    m_resume->setVisible(holding);
    m_pause->setEnabled(allows(w, QStringLiteral("pause")));
    m_resume->setEnabled(allows(w, QStringLiteral("resume")));
    m_stop->setEnabled(allows(w, QStringLiteral("stop")));   // not in a health check or a vendor installer
}

} // namespace updraft::ui
