#include "updraft/fleet_ui/ServerRecordView.h"
#include "updraft/fleet/Removed.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/ui_style/InfoBubble.h"
#include "updraft/ui_style/Theme.h"

#include <QDateTime>
#include <QEvent>
#include <QHeaderView>
#include <QLocale>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

namespace {
enum Col { When, Event, Result, Details, ColCount };

QString resultText(const std::string &outcome)
{
    return outcome == "ok" ? QStringLiteral("Done") : outcome == "refused" ? QStringLiteral("Refused") : QStringLiteral("Failed");
}
} // namespace

ServerRecordView::ServerRecordView(QWidget *parent)
    : QWidget(parent), m_source(new QLabel(QStringLiteral("The server's own record, which this console cannot verify."))),
      m_note(new QLabel), m_table(new QTableWidget(0, ColCount)), m_empty(new ui_style::EmptyState(ui_style::Glyph::Activity, {}, {})), m_stack(new QStackedLayout)
{
    m_source->setWordWrap(true);
    m_source->setAccessibleName(QStringLiteral("Where this record comes from"));
    m_note->setProperty("muted", true);
    m_note->setWordWrap(true);
    m_note->setAccessibleName(QStringLiteral("Server record status"));
    m_table->setHorizontalHeaderLabels({"When", "Event", "Result", "Details"});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->setShowGrid(false);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(Details, QHeaderView::Stretch);
    m_table->setAccessibleName(QStringLiteral("Server record"));
    auto *host = new QWidget;
    host->setLayout(m_stack);
    m_stack->addWidget(m_empty);
    m_stack->addWidget(m_table);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 8, 0, 0);
    l->addLayout(ui_style::InfoBubble::beside(m_source, QStringLiteral("this record"), QStringLiteral("Whoever runs the server can change it, so entries can be wrong or missing.")));
    l->addWidget(host, 1);
    l->addWidget(m_note);
    reset();
}

void ServerRecordView::reset()
{
    m_table->setRowCount(0);
    m_note->clear();
    showProblem(QStringLiteral("Nothing to show yet"), QStringLiteral("What people do on this server is listed here."));
}

void ServerRecordView::showProblem(const QString &title, const QString &text)
{
    m_problem = title;
    m_empty->setTexts(title, text);
    m_stack->setCurrentWidget(m_empty);
}

void ServerRecordView::addRow(const fleet::AuditEntry &e)
{
    m_table->insertRow(0);
    const auto set = [&](int col, const QString &text) { auto *it = new QTableWidgetItem(text); m_table->setItem(0, col, it); return it; };
    const QDateTime when = QDateTime::fromString(QString::fromStdString(e.ts), Qt::ISODate).toLocalTime();
    set(When, when.toString(QStringLiteral("MMM d, HH:mm:ss")))->setToolTip(QStringLiteral("Entry %1").arg(e.id));
    set(Event, QString::fromStdString(e.title()));
    set(Result, resultText(e.outcome))->setData(Qt::UserRole, e.outcome != "ok");
    const QString details = QString::fromStdString(e.details()), subject = QString::fromStdString(e.subject);
    QStringList parts{details, subject};
    parts.removeAll(QString());
    const QString text = parts.join(QStringLiteral(" · "));
    set(Details, text)->setToolTip(text.toHtmlEscaped());   // a tooltip would read markup
}

void ServerRecordView::add(const fleet::AuditPage &page)
{
    for (const fleet::AuditEntry &e : page.entries) addRow(e);
    m_table->setRowCount(std::min(m_table->rowCount(), kMaxRows));
    if (m_table->rowCount() == 0) return;
    m_problem.clear();
    m_stack->setCurrentWidget(m_table);
    colour();
    QStringList parts{m_table->rowCount() == 1 ? QStringLiteral("1 entry") : QStringLiteral("%1 entries, newest first").arg(m_table->rowCount())};
    if (m_table->rowCount() == kMaxRows) parts << QStringLiteral("older ones: updraftctl fleet audit --after N");
    if (page.keptDays > 0) parts << QStringLiteral("removed after %1").arg(QString::fromStdString(fleet::Removed::days(page.keptDays)));
    m_note->setText(parts.join(QStringLiteral(" · ")));
}

void ServerRecordView::colour()
{
    m_source->setStyleSheet(QStringLiteral("color: %1;").arg(ui_style::toneColor(ui_style::Tone::Warning, palette()).name()));
    const QColor danger = ui_style::toneColor(ui_style::Tone::Danger, palette());
    for (int r = 0; r < m_table->rowCount(); ++r)
        if (auto *it = m_table->item(r, Result); it->data(Qt::UserRole).toBool()) it->setForeground(danger);
}

void ServerRecordView::changeEvent(QEvent *e)
{
    QWidget::changeEvent(e);
    if (e->type() == QEvent::PaletteChange) colour();
}

// ---- the watcher ----------------------------------------------------------------------------------------------------

ServerRecordWatcher::ServerRecordWatcher(QtFleetClient *client, ServerRecordView *view, QObject *parent) : QObject(parent), m_client(client), m_view(view), m_timer(client)
{
    m_timer.setInterval(kPollMs);
    m_timer.setTopics({QStringLiteral("record")});
    connect(&m_timer, &LiveTimer::timeout, this, &ServerRecordWatcher::fetch);
}

void ServerRecordWatcher::setActive(bool active)
{
    if (active == m_active) return;
    m_active = active;
    if (!active) { m_timer.stop(); return; }
    m_timer.start();
    fetch();
}

void ServerRecordWatcher::fetch()
{
    if (m_client->server() != m_server) {
        m_server = m_client->server();
        m_after = -1;
        m_inFlight = false;
        ++m_generation;
        m_view->reset();
    }
    if (!m_client->configured() || m_inFlight) return;
    m_inFlight = true;
    const QString path = m_after < 0 ? QStringLiteral("/admin/audit?limit=%1").arg(ServerRecordView::kMaxRows)
                                     : QStringLiteral("/admin/audit?after=%1&limit=%2").arg(m_after).arg(ServerRecordView::kMaxRows);
    m_client->poll(path, [this, gen = m_generation](int status, const QJsonObject &body) {
        if (gen != m_generation) return;
        m_inFlight = false;
        show(status, body);
    });
}

void ServerRecordWatcher::show(int status, const QJsonObject &body)
{
    if (status == 404) return m_view->showProblem(QStringLiteral("This server keeps no record"), QStringLiteral("It is an older updraft-fleet-server. Update it to see what admins did."));
    if (status != 200) return;   // the window's banner says what is wrong with the connection
    std::string why;
    const auto page = fleet::AuditPage::fromJson(QtJson::fromQt(body), &why);
    if (!page) return m_view->showProblem(QStringLiteral("The server's record can't be read"), QStringLiteral("Its answer is malformed: %1.").arg(QString::fromStdString(why)));
    m_view->add(*page);
    m_after = page->next;
    if (page->more) fetch();
}

} // namespace updraft::fleet_ui
