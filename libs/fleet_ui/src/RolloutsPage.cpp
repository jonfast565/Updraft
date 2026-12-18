#include "updraft/fleet_ui/RolloutsPage.h"
#include "updraft/fleet_ui/EmptyState.h"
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
      m_rollback(new QPushButton(QStringLiteral("Roll back…"))), m_guard(new QLabel), m_none(nullptr)
{
    m_push->setProperty("primary", true);
    m_rollback->setEnabled(false);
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
    bar->addStretch(1);
    bar->addWidget(m_rollback);
    bar->addWidget(m_push);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addLayout(bar);
    l->addWidget(m_guard);
    l->addWidget(m_table, 1);
    m_none = new QLabel(QStringLiteral("No commands sent yet. Use “New push…” to install a version, check for updates, pause or roll back."));
    m_none->setProperty("muted", true);
    m_none->setWordWrap(true);
    m_none->setAlignment(Qt::AlignCenter);
    l->addWidget(m_none, 1);
    connect(m_push, &QPushButton::clicked, this, &RolloutsPage::pushRequested);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &RolloutsPage::selectionChanged);
    connect(m_rollback, &QPushButton::clicked, this, [this] {
        const auto sel = m_table->selectedItems();
        if (!sel.isEmpty()) emit rollbackRequested(m_table->item(sel.first()->row(), Action)->data(Qt::UserRole).toString());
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
    if (action == u"check-now") return QStringLiteral("Check now");
    return action == u"pause" ? QStringLiteral("Pause") : QStringLiteral("Resume");
}

QString RolloutsPage::statusText(const QJsonObject &c)
{
    if (tripped(c)) return QStringLiteral("High failure rate");
    if (c.value(u"expired").toBool()) return QStringLiteral("Expired");
    return QStringLiteral("In progress");
}

void RolloutsPage::selectionChanged()
{
    const auto sel = m_table->selectedItems();
    m_rollback->setEnabled(!sel.isEmpty() && !m_table->item(sel.first()->row(), Action)->data(Qt::UserRole).toString().isEmpty());
}

void RolloutsPage::setCommands(const QJsonArray &commands)
{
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
        set(When, QDateTime::fromString(c.value(u"received").toString(), Qt::ISODate).toLocalTime().toString(QStringLiteral("MMM d, HH:mm")));
        set(Action, what)->setData(Qt::UserRole, action == u"install" ? product : QString());
        set(Target, who);
        set(Applied, QString::number(c.value(u"applied").toInt()));
        set(Refused, QString::number(c.value(u"refused").toInt()));
        set(Failed, QString::number(c.value(u"failed").toInt()));
        auto *st = set(Status, statusText(c));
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
        m_guard->setText(QStringLiteral("%1 is failing on at least %2% of the machines that answered. Pause further pushes and consider rolling back.")
                             .arg(trips.first().toHtmlEscaped()).arg(int(kFailureThreshold * 100)));
        m_guard->setStyleSheet(QStringLiteral("QLabel{padding:8px 12px;border-radius:8px;background:%1;}")
                                   .arg(ui_style::css([&] { QColor c = ui_style::toneColor(ui_style::Tone::Danger, palette()); c.setAlphaF(0.16f); return c; }())));
    }
    selectionChanged();
}

} // namespace updraft::fleet_ui
