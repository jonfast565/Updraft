#include "updraft/fleet_ui/InstallLogView.h"
#include "updraft/fleet_ui/RemovedText.h"
#include "updraft/ui_style/Theme.h"

#include <QDateTime>
#include <QHeaderView>
#include <QJsonObject>
#include <QLocale>
#include <QSplitter>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

namespace { enum Col { Started, State, Product, Version, Kind, Size, ColCount }; }   // State early: the inspector is narrow

InstallLogView::InstallLogView(QWidget *parent)
    : QWidget(parent), m_installs(new QTableWidget(0, ColCount)), m_log(new OutputPane(QStringLiteral("Install log"))), m_note(new QLabel)
{
    m_installs->setHorizontalHeaderLabels({"Started", "State", "Product", "Version", "Kind", "Log"});
    m_installs->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_installs->setSelectionMode(QAbstractItemView::SingleSelection);
    m_installs->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_installs->verticalHeader()->hide();
    m_installs->setShowGrid(false);
    m_installs->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_installs->horizontalHeader()->setStretchLastSection(true);
    m_installs->setAccessibleName(QStringLiteral("Recent installs"));
    m_log->setPlaceholderText(QStringLiteral("Install logs show here for agents that send them (report.install_logs)."));
    m_note->setProperty("muted", true);
    m_note->setAccessibleName(QStringLiteral("Install log status"));
    auto *split = new QSplitter(Qt::Vertical);
    split->addWidget(m_installs);
    split->addWidget(m_log);
    split->setStretchFactor(1, 2);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(split, 1);
    l->addWidget(m_note);
    connect(m_installs, &QTableWidget::itemSelectionChanged, this, [this] { emit logSelected(selectedLog()); });
}

QString InstallLogView::stateText(const QString &state)
{
    if (state == u"running") return QStringLiteral("Installing");
    if (state == u"paused") return QStringLiteral("Paused");
    if (state == u"succeeded") return QStringLiteral("Installed");
    if (state == u"rolledback") return QStringLiteral("Rolled back");
    if (state == u"held") return QStringLiteral("Downloaded, waiting");
    if (state == u"handed-off") return QStringLiteral("Restarting to finish");
    return QStringLiteral("Failed");
}

void InstallLogView::setInstalls(const QJsonArray &installs)
{
    const QString keep = selectedLog();
    const QSignalBlocker block(m_installs);
    m_installs->setRowCount(0);
    for (const QJsonValue &v : installs) {
        const QJsonObject o = v.toObject();
        const int row = m_installs->rowCount();
        m_installs->insertRow(row);
        const auto set = [&](int col, const QString &text) { auto *it = new QTableWidgetItem(text); m_installs->setItem(row, col, it); return it; };
        set(Started, QDateTime::fromString(o.value(u"started").toString(), Qt::ISODate).toLocalTime().toString(QStringLiteral("MMM d, HH:mm")))
            ->setData(Qt::UserRole, o.value(u"log").toString());
        set(Product, o.value(u"product").toString());
        set(Version, o.value(u"version").toString());
        set(Kind, o.value(u"kind").toString() + (o.value(u"command").toBool() ? QStringLiteral(" (pushed)") : QString()));
        const QString state = o.value(u"state").toString();
        auto *st = set(State, stateText(state));
        if (state != u"running" && state != u"paused" && state != u"held" && state != u"handed-off") st->setForeground(ui_style::toneColor(state == u"succeeded" ? ui_style::Tone::Success : ui_style::Tone::Danger, palette()));
        set(Size, RemovedText::size(o));
        if (o.value(u"log").toString() == keep) m_installs->selectRow(row);
    }
}

void InstallLogView::clearLog()
{
    m_log->reset();
    m_note->clear();
}

void InstallLogView::appendChunks(const QJsonArray &chunks) { m_log->append(chunks); }

void InstallLogView::setKept(const QString &text)
{
    const QString hint = QStringLiteral("Install logs show here for agents that send them (report.install_logs).");
    m_log->setPlaceholderText(text.isEmpty() ? hint : hint + QLatin1Char(' ') + text);
}

void InstallLogView::setState(bool final, bool truncated, const QString &removed)
{
    QStringList parts;
    if (!removed.isEmpty()) parts << removed;
    if (!final) parts << QStringLiteral("Installing: new lines appear every few seconds.");
    if (truncated) parts << QStringLiteral("The log was cut short at the agent's limit; the rest was not sent.");
    m_note->setText(parts.join(QLatin1Char(' ')));
}

QString InstallLogView::selectedLog() const
{
    const auto sel = m_installs->selectedItems();
    return sel.isEmpty() ? QString() : m_installs->item(sel.first()->row(), Started)->data(Qt::UserRole).toString();
}

InstallLogWatcher::InstallLogWatcher(QtFleetClient *client, InstallLogView *view, QObject *parent)
    : QObject(parent), m_client(client), m_view(view), m_timer(client)
{
    m_timer.setInterval(kPollMs);
    connect(&m_timer, &LiveTimer::timeout, this, &InstallLogWatcher::poll);
    connect(view, &InstallLogView::logSelected, this, &InstallLogWatcher::chooseLog);
}

void InstallLogWatcher::watch(const QString &machine)
{
    if (machine == m_machine) return;
    ++m_generation;
    m_machine = machine;
    m_log.clear();
    m_after = 0;
    m_final = false;
    m_inFlight = false;
    m_view->setInstalls({});
    m_view->clearLog();
    m_timer.setTopics(m_machine.isEmpty() ? QStringList() : QStringList{QStringLiteral("installs:") + m_machine});
    if (m_machine.isEmpty()) { m_timer.stop(); return; }
    m_timer.start();
    poll();
}

void InstallLogWatcher::chooseLog(const QString &log)
{
    if (log == m_log) return;
    ++m_generation;
    m_log = log;
    m_after = 0;
    m_final = false;
    m_inFlight = false;
    m_view->clearLog();
    if (!log.isEmpty()) fetchLog();
}

void InstallLogWatcher::poll()
{
    fetchInstalls();
    if (!m_log.isEmpty() && !m_final && !m_inFlight) fetchLog();
}

void InstallLogWatcher::fetchInstalls()
{
    const int gen = m_generation;
    m_client->poll(QStringLiteral("/admin/machines/%1/installs").arg(m_machine), [this, gen](int status, const QJsonObject &body) {
        if (gen != m_generation || status != 200) return;
        const QJsonArray installs = body.value(u"installs").toArray();
        m_view->setInstalls(installs);
        m_view->setKept(RemovedText::kept(body, QStringLiteral("Entries")));
        if (m_log.isEmpty() && !installs.isEmpty()) m_view->installs()->selectRow(0);   // the newest, so its log shows at once
    });
}

void InstallLogWatcher::fetchLog()
{
    const int gen = m_generation;
    m_inFlight = true;
    const QString path = QStringLiteral("/admin/machines/%1/installs/%2/output?after=%3").arg(m_machine, m_log).arg(m_after);
    m_client->poll(path, [this, gen](int status, const QJsonObject &body) {
        if (gen != m_generation) return;
        m_inFlight = false;
        if (status == 403) { m_final = true; m_view->note()->setText(body.value(u"message").toString()); }   // the role may not read this
        if (status != 200) return;
        m_view->appendChunks(body.value(u"chunks").toArray());
        m_after = body.value(u"next").toInteger(m_after);
        if (body.value(u"more").toBool()) { fetchLog(); return; }
        m_final = body.value(u"final").toBool();
        m_view->setState(m_final, body.value(u"truncated").toBool(), RemovedText::note(body, QStringLiteral("The log")));
    });
}

} // namespace updraft::fleet_ui
