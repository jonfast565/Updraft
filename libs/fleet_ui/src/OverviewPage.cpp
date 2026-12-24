#include "updraft/fleet_ui/OverviewPage.h"
#include "updraft/fleet_ui/CompliancePage.h"
#include "updraft/ui_style/Layouts.h"
#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/ui_style/Theme.h"

#include <QDateTime>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <algorithm>

namespace updraft::fleet_ui {

namespace {

QFrame *card(const QString &title, QVBoxLayout **body)
{
    auto *f = new QFrame;
    f->setObjectName(QStringLiteral("card"));
    auto *l = new QVBoxLayout(f);
    l->setContentsMargins(14, 12, 14, 12);
    auto *t = new QLabel(title);
    t->setProperty("muted", true);
    l->addWidget(t);
    *body = new QVBoxLayout;
    (*body)->setSpacing(10);
    l->addLayout(*body);
    l->addStretch(1);
    return f;
}
} // namespace

OverviewPage::OverviewPage(QWidget *parent) : QWidget(parent), m_warnings(new QLabel)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);
    m_warnings->setObjectName(QStringLiteral("callout"));
    m_warnings->setMargin(8);
    m_warnings->setWordWrap(true);
    m_warnings->setTextFormat(Qt::PlainText);
    m_warnings->setAccessibleName(QStringLiteral("Certificates that end"));
    m_warnings->hide();
    root->addWidget(m_warnings);
    auto *row = new QGridLayout;
    row->setSpacing(10);
    int col = 0;
    for (const char *title : {"Online", "Needs attention", "Compliant", "Pending commands"}) {
        auto *t = new StatTile(QString::fromLatin1(title));
        m_tiles << t;
        row->addWidget(t, 0, col++);
    }
    root->addLayout(row);
    auto *two = new QGridLayout;
    two->setSpacing(10);
    two->addWidget(card(QStringLiteral("Software versions"), &m_versions), 0, 0);
    two->addWidget(card(QStringLiteral("Needs attention"), &m_attention), 0, 1);
    QVBoxLayout *over = nullptr;
    m_historyCard = card(QStringLiteral("Checks passed, by day"), &over);
    m_history = CompliancePage::historyLine(QStringLiteral("Checks passed, by day"));
    over->addWidget(m_history);
    m_historyCard->hide();
    two->addWidget(m_historyCard, 1, 0, 1, 2);
    two->setRowStretch(0, 1);
    two->setColumnStretch(0, 11);
    two->setColumnStretch(1, 10);
    root->addLayout(two, 1);
}

void OverviewPage::setWarnings(const QStringList &texts, bool urgent)
{
    ui_style::Callout::apply(m_warnings, urgent ? ui_style::Tone::Danger : ui_style::Tone::Warning);
    m_warnings->setText(texts.join(u'\n'));
    m_warnings->setVisible(!texts.isEmpty());
}

int OverviewPage::compliantMachines(const QJsonArray &machines)
{
    int n = 0;
    for (const QJsonValue &v : machines) {
        const QJsonObject c = v.toObject().value(u"compliance").toObject();
        if (c.value(u"rate").toDouble(-1) >= 0 && c.value(u"fail").toInt() == 0 && c.value(u"unknown").toInt() == 0 && c.value(u"excepted").toInt() == 0) ++n;
    }
    return n;
}

QList<OverviewPage::Attention> OverviewPage::attention(const QJsonArray &machines, const QDateTime &now, int limit)
{
    QList<Attention> out;
    for (const QJsonValue &v : machines) {
        const QJsonObject m = v.toObject();
        const QString presence = m.value(u"presence").toString();
        const QJsonObject c = m.value(u"compliance").toObject();
        const QString since = MachinesModel::relativeTime(QDateTime::fromString(m.value(u"last_seen").toString(), Qt::ISODate), now);
        Attention a{m.value(u"id").toString(), MachinesModel::displayName(m), presence, {}, 0};
        if (presence == u"Offline") { a.severity = 4; a.reason = QStringLiteral("Offline, last seen %1").arg(since.toLower()); }
        else if (presence == u"Stale") { a.severity = 3; a.reason = QStringLiteral("No report since %1").arg(since.toLower()); }
        else if (c.value(u"fail").toInt() > 0) { a.severity = 2; a.reason = QStringLiteral("%1 compliance rule(s) failing").arg(c.value(u"fail").toInt()); }
        else if (c.value(u"unknown").toInt() > 0) { a.severity = 1; a.reason = QStringLiteral("%1 rule(s) can't be checked yet").arg(c.value(u"unknown").toInt()); }
        if (a.severity > 0) out << a;
    }
    std::stable_sort(out.begin(), out.end(), [](const Attention &a, const Attention &b) { return a.severity > b.severity; });
    if (out.size() > limit) out.resize(limit);
    return out;
}

void OverviewPage::setData(const QJsonArray &machines, const QJsonObject &fleet, const QJsonArray &commands)
{
    int online = 0;
    for (const QJsonValue &v : machines) online += v.toObject().value(u"presence").toString() == u"Online";
    const int total = int(machines.size());
    const int needs = int(attention(machines, QDateTime::currentDateTimeUtc(), 1000).size());
    const int compliant = compliantMachines(machines);
    int pending = 0;
    for (const QJsonValue &v : commands) pending += !v.toObject().value(u"expired").toBool();
    m_tiles[0]->setValue(QString::number(online), QStringLiteral("of %1 machines").arg(total));
    m_tiles[1]->setValue(QString::number(needs), needs == 0 ? QStringLiteral("Nothing to do") : QStringLiteral("Offline, stale or non-compliant"));
    m_tiles[2]->setValue(total == 0 ? QStringLiteral("–") : QStringLiteral("%1%").arg(qRound(100.0 * compliant / total)), QStringLiteral("%1 of %2 machines").arg(compliant).arg(total));
    m_tiles[3]->setValue(QString::number(pending), pending == 0 ? QStringLiteral("None waiting") : QStringLiteral("Not yet expired"));
    rebuildVersions(fleet);
    rebuildAttention(machines);
}

void OverviewPage::setHistory(const QJsonArray &days)
{
    m_history->setSamples(CompliancePage::historySamples(days));
    m_historyCard->setVisible(m_history->samples().size() > 1);
}

void OverviewPage::rebuildVersions(const QJsonObject &fleet)
{
    ui_style::Layouts::clear(m_versions);
    m_bars.clear();
    for (const QJsonValue &pv : fleet.value(u"products").toArray()) {
        const QJsonObject p = pv.toObject();
        auto *name = new QLabel(QStringLiteral("%1 · %2 machines").arg(p.value(u"product").toString()).arg(p.value(u"machines").toInt()));
        auto *bar = new VersionBar;
        QList<VersionBar::Segment> segs;
        for (const QJsonValue &v : p.value(u"versions").toArray()) segs << VersionBar::Segment{v.toObject().value(u"version").toString(), v.toObject().value(u"machines").toInt()};
        bar->setSegments(segs);
        m_versions->addWidget(name);
        m_versions->addWidget(bar);
        m_bars << bar;
    }
    if (m_bars.isEmpty()) {
        auto *none = new QLabel(QStringLiteral("No software reported yet."));
        none->setProperty("muted", true);
        m_versions->addWidget(none);
    }
}

void OverviewPage::rebuildAttention(const QJsonArray &machines)
{
    ui_style::Layouts::clear(m_attention);
    const auto rows = attention(machines, QDateTime::currentDateTimeUtc());
    m_attentionRows = int(rows.size());
    for (const Attention &a : rows) {
        auto *line = new QWidget;
        auto *l = new QHBoxLayout(line);
        l->setContentsMargins(0, 0, 0, 0);
        auto *text = new QLabel(QStringLiteral("<b>%1</b><br><span style='color:%2'>%3</span>")
                                    .arg(a.name.toHtmlEscaped(), ui_style::css(ui_style::mutedText(palette())), a.reason.toHtmlEscaped()));
        auto *view = new QPushButton(QStringLiteral("View"));
        view->setAccessibleName(QStringLiteral("View %1").arg(a.name));
        connect(view, &QPushButton::clicked, this, [this, id = a.id] { emit machineRequested(id); });
        l->addWidget(text, 1);
        l->addWidget(view);
        m_attention->addWidget(line);
    }
    if (rows.isEmpty()) {
        auto *none = new QLabel(QStringLiteral("Nothing needs attention."));
        none->setProperty("muted", true);
        m_attention->addWidget(none);
    }
}

} // namespace updraft::fleet_ui
