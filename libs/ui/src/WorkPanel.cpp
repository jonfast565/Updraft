#include "updraft/ui/WorkPanel.h"
#include "updraft/ui_style/Icons.h"
#include "updraft/ui_style/Theme.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QVBoxLayout>

#include <algorithm>
#include <map>

namespace updraft::ui {

using ui_style::Glyph;

WorkPanel::WorkPanel(QtAgentClient *agent, QWidget *parent) : QFrame(parent), m_agent(agent)
{
    setObjectName(QStringLiteral("card"));
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(14, 12, 14, 12);
    lay->setSpacing(8);
    auto *title = new QLabel(tr("Under way"));
    title->setObjectName(QStringLiteral("sectionTitle"));
    lay->addWidget(title);

    m_table = new QTableWidget(0, 3);
    m_table->setHorizontalHeaderLabels({tr("Work"), tr("State"), tr("From")});
    m_table->setAccessibleName(tr("Work under way"));
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_table->setColumnWidth(1, 170);
    m_table->setColumnWidth(2, 120);
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setDefaultSectionSize(34);
    m_table->setShowGrid(false);
    m_table->setFrameShape(QFrame::NoFrame);
    m_table->setItemDelegateForColumn(1, new ui_style::StatusBadgeDelegate(m_table));
    lay->addWidget(m_table);

    auto *row = new QHBoxLayout;
    row->setSpacing(8);
    m_stop = new QPushButton(ui_style::icon(Glyph::Cancel), tr("Stop"));
    m_pause = new QPushButton(ui_style::icon(Glyph::Pause), tr("Pause"));
    m_resume = new QPushButton(ui_style::icon(Glyph::Play), tr("Resume"));
    m_stop->setAccessibleName(tr("Stop the selected work"));
    m_pause->setAccessibleName(tr("Pause the selected work"));
    m_resume->setAccessibleName(tr("Resume the selected work"));
    m_stop->setToolTip(tr("Stop it; an install is rolled back"));
    m_pause->setToolTip(tr("Hold it at its next safe point"));
    m_resume->setToolTip(tr("Let it go on"));
    for (auto *b : {m_stop, m_pause, m_resume}) { b->setIconSize(QSize(14, 14)); row->addWidget(b); }
    row->addStretch(1);
    lay->addLayout(row);
    m_note = new QLabel;
    m_note->setWordWrap(true);
    m_note->setProperty("muted", true);
    m_note->setAccessibleName(tr("The agent's answer"));
    lay->addWidget(m_note);

    connect(m_stop, &QPushButton::clicked, this, [this] { request(QStringLiteral("stop"), selected()); });
    connect(m_pause, &QPushButton::clicked, this, [this] { request(QStringLiteral("pause"), selected()); });
    connect(m_resume, &QPushButton::clicked, this, [this] { request(QStringLiteral("resume"), selected()); });
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &WorkPanel::refreshButtons);
    connect(m_agent, &QtAgentClient::workChanged, this, &WorkPanel::refresh);
    connect(m_agent, &QtAgentClient::workAnswered, this, &WorkPanel::onAnswer);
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
    if (w.value(u"state").toString() == u"running" && !w.value(u"phase").toString().isEmpty()) text += QStringLiteral(" · ") + w.value(u"phase").toString();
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
    const QString text = answerText(op, error, pending);
    m_note->setText(text);
    emit answered(text, !error.isEmpty());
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

// Rebuilt from the agent's list; the selection stays on the same piece of work while it is there.
void WorkPanel::refresh()
{
    const QString was = selected().isEmpty() ? QString() : key(selected());
    m_work = m_agent->work();
    setVisible(!m_work.isEmpty());
    if (m_work.isEmpty()) m_note->clear();
    QSignalBlocker block(m_table);
    m_table->setRowCount(m_work.size());
    int keep = m_work.isEmpty() ? -1 : 0;
    for (int i = 0; i < m_work.size(); ++i) {
        const QJsonObject w = m_work[i].toObject();
        const QString from = w.value(u"command").toString().isEmpty() ? tr("This machine") : tr("The fleet");
        const QStringList cells{describe(w), stateText(w), from};
        for (int c = 0; c < cells.size(); ++c) m_table->setItem(i, c, new QTableWidgetItem(cells[c]));
        if (key(w) == was) keep = i;
        if (!m_waitingFor.isEmpty() && key(w) == m_waitingFor && held(w)) {   // "pausing" has become "paused"
            m_waitingFor.clear();
            onAnswer(QStringLiteral("pause"), {}, false);
        }
    }
    m_table->setFixedHeight(m_table->horizontalHeader()->sizeHint().height() + 34 * int(std::max<qsizetype>(1, m_work.size())) + 2);
    if (keep >= 0) m_table->selectRow(keep);
    refreshButtons();
}

void WorkPanel::refreshButtons()
{
    const QJsonObject w = selected();
    m_stop->setEnabled(allows(w, QStringLiteral("stop")));
    m_pause->setEnabled(allows(w, QStringLiteral("pause")));
    m_resume->setEnabled(allows(w, QStringLiteral("resume")));
}

} // namespace updraft::ui
