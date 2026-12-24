#include "updraft/fleet_ui/RolloutsPage.h"
#include "updraft/ui_style/EmptyState.h"
#include "updraft/fleet_ui/PushAgain.h"
#include "updraft/ui_style/Theme.h"

#include <QDateTime>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonObject>
#include <QStackedLayout>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

namespace { enum Col { When, Action, Target, Applied, Refused, Failed, Status, ColCount }; }

RolloutsPage::RolloutsPage(QWidget *parent)
    : QWidget(parent), m_table(new QTableWidget(0, ColCount)), m_push(new QPushButton(QStringLiteral("New push…"))),
      m_rollback(new QPushButton(QStringLiteral("Roll back…"))), m_results(new QPushButton(QStringLiteral("Results…"))), m_again(new QPushButton(QStringLiteral("Push again…"))), m_retry(new QPushButton(QStringLiteral("Retry failed…"))), m_guard(new QLabel), m_none(nullptr), m_kept(new QLabel), m_script(new ScriptOutputView), m_pending(new PendingPanel)
{
    m_push->setProperty("primary", true);
    m_rollback->setEnabled(false);
    m_results->setEnabled(false);
    m_results->setAccessibleName(QStringLiteral("Results of the selected command on all its machines"));
    m_guard->setWordWrap(true);
    m_guard->hide();
    m_table->setHorizontalHeaderLabels({"Sent", "Action", "Targets", "Applied", "Refused", "Failed", "Status"});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->setShowGrid(false);
    m_table->setAlternatingRowColors(true);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(Action, QHeaderView::Stretch);
    m_table->verticalHeader()->setDefaultSectionSize(34);
    m_table->setAccessibleName(QStringLiteral("Sent commands"));
    auto *bar = new QHBoxLayout;
    m_kept->setProperty("muted", true);
    m_kept->setAccessibleName(QStringLiteral("How long commands are listed"));
    bar->addWidget(m_kept);
    bar->addStretch(1);
    bar->addWidget(m_results);
    m_again->setAccessibleName(QStringLiteral("Push the selected command again"));
    m_retry->setAccessibleName(QStringLiteral("Push the selected command again where it failed"));
    for (QPushButton *b : {m_again, m_retry}) { b->setEnabled(false); bar->addWidget(b); }
    bar->addWidget(m_rollback);
    bar->addWidget(m_push);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addLayout(bar);
    l->addWidget(m_pending);
    l->addWidget(m_guard);
    l->addWidget(m_table, 1);
    m_script->hide();
    l->addWidget(m_script, 2);
    m_none = new QLabel(QStringLiteral("No commands sent yet"));
    m_none->setProperty("muted", true);
    m_none->setWordWrap(true);
    m_none->setAlignment(Qt::AlignCenter);
    l->addWidget(m_none, 1);
    connect(m_results, &QPushButton::clicked, this, [this] { if (!selectedCommand().isEmpty()) emit resultsRequested(selectedCommand()); });
    connect(m_push, &QPushButton::clicked, this, &RolloutsPage::pushRequested);
    connect(m_again, &QPushButton::clicked, this, [this] { emit againRequested(selectedCommand()); });
    connect(m_retry, &QPushButton::clicked, this, [this] { emit retryRequested(selectedCommand()); });
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &RolloutsPage::selectionChanged);
    connect(m_rollback, &QPushButton::clicked, this, [this] {
        const auto sel = m_table->selectedItems();
        if (!sel.isEmpty()) emit rollbackRequested(m_table->item(sel.first()->row(), Action)->data(Qt::UserRole).toString(), selectedCommand());
    });
}

double RolloutsPage::failureRate(const QJsonObject &c, int *answers)
{
    const int ok = c.value(u"applied").toInt(), bad = c.value(u"failed").toInt();
    if (answers) *answers = ok + bad;
    return ok + bad == 0 ? 0.0 : double(bad) / (ok + bad);
}

bool RolloutsPage::tripped(const QJsonObject &c)
{
    int n = 0;
    const double r = failureRate(c, &n);
    return n >= kMinAnswers && r >= kFailureThreshold;
}

QString RolloutsPage::describe(const QJsonObject &c)
{
    const QString action = c.value(u"action").toString(), product = c.value(u"product").toString();
    if (action == u"install") return QStringLiteral("Install %1 %2").arg(product, c.value(u"version").toString());
    if (action == u"rollback") return QStringLiteral("Roll back %1").arg(product);
    if (action == u"uninstall") return QStringLiteral("Remove %1").arg(product);
    if (action == u"check-now") return QStringLiteral("Check now");
    if (action == u"restart") return QStringLiteral("Restart the machine");
    if (action == u"wake") return QStringLiteral("Wake %1").arg(c.value(u"subject").toString());
    if (action == u"collect") return QStringLiteral("Collect files: %1").arg(c.value(u"subject").toString());
    if (action == u"run-script") return QStringLiteral("Run a script");
    if (action == u"fetch") return QStringLiteral("Download %1").arg(c.value(u"file").toString());
    if (action == u"netboot") {
        const QString hosts = c.value(u"hosts").toString();
        return hosts.isEmpty() ? QStringLiteral("Clear network boot") : QStringLiteral("Network boot %1").arg(hosts);
    }
    if (action == u"packages") return QStringLiteral("OS packages: %1").arg(c.value(u"subject").toString());
    if (action == u"vm") return QStringLiteral("VMs: %1").arg(c.value(u"subject").toString());
    if (action == u"desktop") return QStringLiteral("Screen sharing");
    if (action == u"terminal") return QStringLiteral("Terminal %1").arg(c.value(u"subject").toString()).trimmed();
    if (action == u"macro") return QStringLiteral("Macro %1").arg(c.value(u"subject").toString()).trimmed();
    if (action == u"job") return QStringLiteral("Job control: %1").arg(c.value(u"subject").toString());
    return action == u"pause" ? QStringLiteral("Pause") : QStringLiteral("Resume");
}

QString RolloutsPage::statusText(const QJsonObject &c)
{
    if (tripped(c)) return QStringLiteral("High failure rate");
    if (c.value(u"running").toInt() > 0) return QStringLiteral("Running on %1").arg(c.value(u"running").toInt());
    if (c.value(u"expired").toBool()) return QStringLiteral("Expired");
    return QStringLiteral("In progress");
}

void RolloutsPage::selectionChanged()
{
    const auto sel = m_table->selectedItems();
    m_results->setEnabled(!sel.isEmpty());
    const QTableWidgetItem *status = sel.isEmpty() ? nullptr : m_table->item(sel.first()->row(), Status);
    m_again->setEnabled(status && status->data(Qt::UserRole).toBool());
    m_retry->setEnabled(m_again->isEnabled() && m_table->item(sel.first()->row(), Failed)->text().toInt() > 0);
    m_rollback->setEnabled(!sel.isEmpty() && !m_table->item(sel.first()->row(), Action)->data(Qt::UserRole).toString().isEmpty());
    const bool script = !sel.isEmpty() && m_table->item(sel.first()->row(), When)->data(Qt::UserRole + 1).toBool();
    const QString id = script ? selectedCommand() : QString();
    m_script->setVisible(script);
    if (id == m_shownScript) return;
    m_shownScript = id;
    emit scriptSelected(id);
}

QString RolloutsPage::selectedCommand() const
{
    const auto sel = m_table->selectedItems();
    return sel.isEmpty() ? QString() : m_table->item(sel.first()->row(), When)->data(Qt::UserRole).toString();
}

void RolloutsPage::setKept(const QString &text) { m_kept->setText(text); }

void RolloutsPage::setCommands(const QJsonArray &commands)
{
    const QString keep = selectedCommand();   // a poll must not drop the row being watched
    const QSignalBlocker block(m_table);
    m_table->setRowCount(0);
    QStringList trips;
    for (const QJsonValue &v : commands) {
        const QJsonObject c = v.toObject();
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        const QString action = c.value(u"action").toString();
        const QString product = c.value(u"product").toString();
        const QString what = describe(c);
        const QJsonObject t = c.value(u"targets").toObject();
        QString who = t.value(u"all").toBool() ? QStringLiteral("Everyone")
                      : !t.value(u"host_groups").toArray().isEmpty() ? QStringLiteral("Groups: %1").arg([&] { QStringList g; for (const auto &x : t.value(u"host_groups").toArray()) g << x.toString(); return g.join(", "); }())
                      : QStringLiteral("%1 machine(s)").arg(t.value(u"machines").toArray().size());
        const auto set = [&](int col, const QString &text) { auto *it = new QTableWidgetItem(text); m_table->setItem(row, col, it); return it; };
        auto *when = set(When, QDateTime::fromString(c.value(u"received").toString(), Qt::ISODate).toLocalTime().toString(QStringLiteral("MMM d, HH:mm")));
        when->setData(Qt::UserRole, c.value(u"id").toString());
        // a script's output, or the install log of an install or rollback, shows under the table
        when->setData(Qt::UserRole + 1, action == u"run-script" || action == u"restart" || action == u"collect" || action == u"fetch" || action == u"netboot" || action == u"packages" || action == u"vm" ||
                                            action == u"install" || action == u"rollback" || action == u"uninstall");
        if (c.value(u"id").toString() == keep) m_table->selectRow(row);
        set(Action, what)->setData(Qt::UserRole, action == u"install" ? product : QString());
        set(Target, who);
        set(Applied, QString::number(c.value(u"applied").toInt()));
        set(Refused, QString::number(c.value(u"refused").toInt()));
        set(Failed, QString::number(c.value(u"failed").toInt()));
        auto *st = set(Status, statusText(c));
        st->setData(Qt::UserRole, PushAgain::repeatable(c));
        if (tripped(c)) {
            st->setForeground(ui_style::toneColor(ui_style::Tone::Danger, palette()));
            trips << what;
        }
    }
    if (commands.isEmpty()) m_table->setRowCount(0);
    m_none->setVisible(commands.isEmpty());
    m_table->setVisible(!commands.isEmpty());
    m_guard->setVisible(!trips.isEmpty());
    if (!trips.isEmpty()) {
        m_guard->setText(QStringLiteral("%1 is failing on at least %2% of the machines that answered.")
                             .arg(trips.first().toHtmlEscaped()).arg(int(kFailureThreshold * 100)));
        m_guard->setStyleSheet(QStringLiteral("QLabel{padding:8px 12px;border-radius:8px;background:%1;}")
                                   .arg(ui_style::css([&] { QColor c = ui_style::toneColor(ui_style::Tone::Danger, palette()); c.setAlphaF(0.16f); return c; }())));
    }
    selectionChanged();
}

} // namespace updraft::fleet_ui
