#include "updraft/ui/HistoryView.h"

#include "updraft/base/Progress.h"
#include "updraft/ui/WorkPanel.h"
#include "updraft/ui_style/Metrics.h"
#include "updraft/ui_style/Parts.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLocale>
#include <QVBoxLayout>

#include <algorithm>
#include <map>

namespace updraft::ui {

using ui_style::EmptyState;
using ui_style::ListStates;
using ui_style::Metrics;
using ui_style::Tone;

HistoryView::HistoryView(QtAgentClient *agent, QWidget *parent)
    : QWidget(parent), m_agent(agent), m_table(new QTableWidget(0, 5)), m_filter(new QComboBox), m_details(new QLabel),
      m_count(ui_style::Labels::muted()), m_older(new QPushButton(tr("Show older")))
{
    ui_style::Tables::prepare(m_table, tr("History"));
    m_table->setHorizontalHeaderLabels({tr("Time"), tr("Result"), tr("Product"), tr("What"), tr("Took")});
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setWordWrap(false);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    for (const auto &[column, width] : {std::pair{0, 140}, {1, 130}, {2, 140}, {4, 70}}) m_table->setColumnWidth(column, width);
    m_table->setItemDelegateForColumn(1, new ui_style::StatusBadgeDelegate(m_table, [](const QModelIndex &i) { return Tone(i.data(Qt::UserRole).toInt()); }));
    m_states = new ListStates(m_table, new EmptyState(ui_style::Glyph::Clock, tr("Nothing has happened yet"), tr("Installs and what the agent notes show here.")));
    m_filter->addItems({tr("Installs"), tr("Problems"), tr("Everything")});   // in the order of Show
    m_filter->setAccessibleName(tr("Show"));
    m_details->setTextFormat(Qt::PlainText);
    m_details->setWordWrap(true);
    m_details->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    m_count->setWordWrap(false);

    auto *top = new QHBoxLayout;
    top->setSpacing(Metrics::Small);
    top->addWidget(new QLabel(tr("Show:")));
    top->addWidget(m_filter);
    top->addStretch(1);
    top->addWidget(m_count);
    top->addWidget(m_older);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(Metrics::Medium);
    l->addLayout(top);
    l->addWidget(m_states, 1);
    l->addWidget(m_details);

    connect(m_filter, &QComboBox::currentIndexChanged, this, &HistoryView::refresh);
    connect(m_states, &ListStates::clearFilters, this, [this] { m_filter->setCurrentIndex(int(Show::All)); });
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &HistoryView::refreshDetails);
    connect(m_older, &QPushButton::clicked, this, [this] { m_agent->loadHistory(kMost); m_agent->loadJobs(kMost); });
    connect(m_agent, &QtAgentClient::historyChanged, this, &HistoryView::refresh);
    connect(m_agent, &QtAgentClient::jobsChanged, this, &HistoryView::refresh);
    connect(m_agent, &QtAgentClient::workChanged, this, &HistoryView::refresh);   // a paused install says so here too
    refresh();
}

QDateTime HistoryView::time(const QString &iso)
{
    const QDateTime t = QDateTime::fromString(iso, Qt::ISODateWithMs);
    return (t.isValid() ? t : QDateTime::fromString(iso, Qt::ISODate)).toLocalTime();
}

QString HistoryView::when(const QDateTime &t)
{
    if (!t.isValid()) return tr("unknown");
    return t.date() == QDate::currentDate() ? tr("Today %1").arg(QLocale().toString(t.time(), QLocale::ShortFormat)) : QLocale().toString(t, QLocale::ShortFormat);
}

HistoryView::Entry HistoryView::install(const QJsonObject &j, const QJsonArray &work)
{
    static const std::map<QString, std::pair<const char *, Tone>> results{
        {QStringLiteral("succeeded"), {"Succeeded", Tone::Success}}, {QStringLiteral("failed"), {"Failed", Tone::Danger}},
        {QStringLiteral("rolledback"), {"Rolled back", Tone::Warning}}, {QStringLiteral("running"), {"Running", Tone::Accent}},
        {QStringLiteral("paused"), {"Paused", Tone::Warning}}};
    static const std::map<QString, const char *> verbs{{QStringLiteral("update"), "Update"}, {QStringLiteral("rollback"), "Roll back"}};
    Entry e;
    const QString state = j.value(u"state").toString(), from = j.value(u"from").toString(), error = j.value(u"error").toString();
    const auto r = results.find(state);
    const auto v = verbs.find(j.value(u"kind").toString());
    e.at = time(j.value(u"started").toString());
    e.result = r == results.end() ? state : tr(r->second.first);
    e.tone = r == results.end() ? Tone::Neutral : r->second.second;
    if (WorkPanel::held(WorkPanel::forJob(work, j.value(u"job").toInt(-1)))) { e.result = tr("Paused"); e.tone = Tone::Warning; }
    if (WorkPanel::stopped(j)) { e.result = tr("Stopped"); e.tone = Tone::Neutral; }
    e.product = j.value(u"product").toString();
    e.what = QStringLiteral("%1 %2").arg(v == verbs.end() ? tr("Install") : tr(v->second), (from.isEmpty() ? QString() : from + QStringLiteral(" → ")) + j.value(u"version").toString());
    if (const double s = j.value(u"seconds").toDouble(-1); s >= 0) e.took = QString::fromStdString(base::ProgressText::duration(s));
    e.install = true;
    e.problem = !WorkPanel::stopped(j) && (state == u"failed" || state == u"rolledback");
    e.more = e.problem ? tr("%1 of %2 did not work: %3").arg(e.what, e.product, error) : QStringLiteral("%1 · %2").arg(e.what, e.result);
    e.key = QStringLiteral("job:%1").arg(j.value(u"job").toInt());
    return e;
}

HistoryView::Entry HistoryView::note(const QJsonObject &o)
{
    Entry e;
    const QString level = o.value(u"level").toString().toLower();
    const bool error = level.startsWith(u"err"), warning = level.startsWith(u"warn");
    e.at = time(o.value(u"ts").toString());
    e.result = error ? tr("Error") : warning ? tr("Warning") : tr("Note");
    e.tone = error ? Tone::Danger : warning ? Tone::Warning : Tone::None;
    e.product = o.value(u"product").toString();
    e.what = e.more = o.value(u"message").toString();
    e.problem = error || warning;
    e.key = o.value(u"ts").toString() + e.what;
    return e;
}

QList<HistoryView::Entry> HistoryView::merged(const QJsonArray &jobs, const QJsonArray &events, const QJsonArray &work, Show show)
{
    QList<Entry> all;
    for (const QJsonValue &j : jobs) all << install(j.toObject(), work);
    if (show != Show::Installs) for (const QJsonValue &e : events) all << note(e.toObject());
    if (show == Show::Problems) all.removeIf([](const Entry &e) { return !e.problem; });
    std::stable_sort(all.begin(), all.end(), [](const Entry &a, const Entry &b) { return a.at > b.at; });
    return all;
}

void HistoryView::setRow(int row, const Entry &e)
{
    const QStringList cells{when(e.at), e.result, e.product, e.what, e.took};
    for (int c = 0; c < cells.size(); ++c) m_table->setItem(row, c, new QTableWidgetItem(cells[c]));
    m_table->item(row, 0)->setToolTip(QLocale().toString(e.at, QLocale::LongFormat));
    m_table->item(row, 1)->setData(Qt::UserRole, int(e.tone));
}

void HistoryView::refresh()
{
    const int row = m_table->currentRow();
    const QString keep = row >= 0 && row < m_entries.size() ? m_entries[row].key : QString();
    m_entries = merged(m_agent->jobs(), m_agent->history(), m_agent->work(), Show(m_filter->currentIndex()));
    {
        QSignalBlocker block(m_table);
        m_table->clearSelection();
        m_table->setCurrentCell(-1, -1);
        m_table->setRowCount(int(m_entries.size()));
        for (int i = 0; i < m_entries.size(); ++i) {
            setRow(i, m_entries[i]);
            if (!keep.isEmpty() && m_entries[i].key == keep) m_table->selectRow(i);
        }
    }
    const bool anything = !m_agent->jobs().isEmpty() || !m_agent->history().isEmpty();
    m_states->setState(!m_entries.isEmpty() ? ListStates::State::List : anything ? ListStates::State::NoMatch : ListStates::State::Empty);
    refreshDetails();
    refreshOlder();
}

void HistoryView::refreshDetails()
{
    const auto rows = m_table->selectionModel()->selectedRows();
    const int row = rows.isEmpty() ? -1 : rows.first().row();
    m_details->setText(row >= 0 && row < m_entries.size() ? m_entries[row].more : QString());
    m_details->setVisible(!m_details->text().isEmpty());
}

void HistoryView::refreshOlder()
{
    const auto full = [](const QJsonArray &a, int limit) { return a.size() >= limit && limit < kMost; };
    m_older->setVisible(full(m_agent->history(), m_agent->historyLimit()) || full(m_agent->jobs(), m_agent->jobsLimit()));
    m_count->setText(m_older->isHidden() ? QString() : tr("Showing the last %1").arg(m_entries.size()));
}

} // namespace updraft::ui
