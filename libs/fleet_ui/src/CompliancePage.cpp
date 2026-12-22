#include "updraft/fleet_ui/CompliancePage.h"
#include "updraft/fleet_ui/EmptyState.h"
#include "updraft/ui_style/Theme.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QSplitter>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

namespace { enum { RuleCol, PassCol, FailCol, UnknownCol, RateCol, RuleCols }; }

CompliancePage::CompliancePage(QWidget *parent)
    : QWidget(parent), m_stack(new QStackedLayout), m_rules(new QTableWidget(0, RuleCols)), m_failing(new QTableWidget(0, 2)),
      m_add(new QPushButton(QStringLiteral("Add rule…"))), m_edit(new QPushButton(QStringLiteral("Edit…"))), m_delete(new QPushButton(QStringLiteral("Delete"))),
      m_copy(new QPushButton(QStringLiteral("Copy as JSON"))), m_fix(new QPushButton(QStringLiteral("Push to these machines…"))),
      m_runFix(new QPushButton(QStringLiteral("Run fix…"))), m_heading(new QLabel)
{
    m_add->setProperty("primary", true);
    for (auto *t : {m_rules, m_failing}) {
        t->setSelectionBehavior(QAbstractItemView::SelectRows);
        t->setEditTriggers(QAbstractItemView::NoEditTriggers);
        t->verticalHeader()->hide();
        t->setShowGrid(false);
        t->setAlternatingRowColors(true);
        t->verticalHeader()->setDefaultSectionSize(32);
    }
    m_rules->setHorizontalHeaderLabels({"Rule", "Pass", "Fail", "Can't tell", "Compliant"});
    m_rules->setSelectionMode(QAbstractItemView::SingleSelection);
    m_rules->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_rules->horizontalHeader()->setSectionResizeMode(RuleCol, QHeaderView::Stretch);
    m_rules->setAccessibleName(QStringLiteral("Compliance rules"));
    m_failing->setHorizontalHeaderLabels({"Machine", "Evidence"});
    m_failing->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_failing->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_failing->setSelectionMode(QAbstractItemView::NoSelection);
    m_failing->setAccessibleName(QStringLiteral("Machines failing the selected rule"));
    m_heading->setText(QStringLiteral("Select a rule"));
    m_heading->setProperty("muted", true);
    m_fix->setEnabled(false);
    m_runFix->setVisible(false);
    m_runFix->setAccessibleName(QStringLiteral("Run this rule's fix on the failing machines"));
    m_edit->setEnabled(false);
    m_delete->setEnabled(false);

    auto *empty = new EmptyState(ui_style::Glyph::Shield, QStringLiteral("No compliance rules yet"),
                                 QStringLiteral("A rule says what a healthy machine looks like, such as \"at least 10 GB free\"."), QStringLiteral("Add a rule…"));
    connect(empty->button(), &QPushButton::clicked, this, &CompliancePage::addRequested);

    auto *content = new QWidget;
    auto *bar = new QHBoxLayout;
    bar->addWidget(m_copy);
    bar->addStretch(1);
    bar->addWidget(m_delete);
    bar->addWidget(m_edit);
    bar->addWidget(m_add);
    auto *right = new QWidget;
    auto *rl = new QVBoxLayout(right);
    rl->setContentsMargins(0, 0, 0, 0);
    auto *rh = new QHBoxLayout;
    rh->addWidget(m_heading, 1);
    rh->addWidget(m_runFix);
    rh->addWidget(m_fix);
    rl->addLayout(rh);
    rl->addWidget(m_failing, 1);
    auto *split = new QSplitter;
    split->addWidget(m_rules);
    split->addWidget(right);
    split->setChildrenCollapsible(false);
    split->setSizes({620, 480});
    auto *cl = new QVBoxLayout(content);
    cl->setContentsMargins(0, 0, 0, 0);
    cl->addLayout(bar);
    cl->addWidget(split, 1);
    m_stack->addWidget(empty);
    m_stack->addWidget(content);
    setLayout(m_stack);

    connect(m_rules, &QTableWidget::itemSelectionChanged, this, &CompliancePage::showSelected);
    connect(m_add, &QPushButton::clicked, this, &CompliancePage::addRequested);
    connect(m_edit, &QPushButton::clicked, this, [this] { emit editRequested(selectedId()); });
    connect(m_delete, &QPushButton::clicked, this, [this] { emit deleteRequested(selectedId()); });
    connect(m_copy, &QPushButton::clicked, this, &CompliancePage::copyRequested);
    connect(m_fix, &QPushButton::clicked, this, [this] { emit fixRequested(failingIds()); });
    connect(m_runFix, &QPushButton::clicked, this, [this] { emit runFixRequested(selectedId(), failingIds()); });
}

QStringList CompliancePage::failingIds() const
{
    QStringList ids;
    for (const QJsonValue &r : m_data) if (r.toObject().value(u"id").toString() == selectedId())
        for (const QJsonValue &f : r.toObject().value(u"failing").toArray()) ids << f.toObject().value(u"machine").toString();
    return ids;
}

void CompliancePage::setRules(const QJsonArray &rules)
{
    m_fixable.clear();
    for (const QJsonValue &r : rules) if (r.toObject().contains(u"fix")) m_fixable << r.toObject().value(u"id").toString();
    m_runFix->setVisible(m_fixable.contains(selectedId()));
}

double CompliancePage::passRate(const QJsonObject &r)
{
    const int pass = r.value(u"pass").toInt(), total = pass + r.value(u"fail").toInt() + r.value(u"unknown").toInt();
    return total == 0 ? -1.0 : double(pass) / total;
}

QString CompliancePage::rateText(const QJsonObject &r)
{
    const double p = passRate(r);
    return p < 0 ? QStringLiteral("No data") : QStringLiteral("%1%").arg(qRound(p * 100));
}

QJsonArray CompliancePage::withRule(const QJsonArray &rules, const QJsonObject &rule, bool replace, QString *why)
{
    QJsonArray out;
    bool found = false;
    for (const QJsonValue &v : rules) {
        if (v.toObject().value(u"id") == rule.value(u"id")) { found = true; out.append(replace ? QJsonValue(rule) : v); }
        else out.append(v);
    }
    if (found && !replace) { if (why) *why = QStringLiteral("There is already a rule with that id."); return {}; }
    if (!found && replace) { if (why) *why = QStringLiteral("That rule no longer exists."); return {}; }
    if (!found) out.append(rule);
    return out;
}

QJsonArray CompliancePage::withoutRule(const QJsonArray &rules, const QString &id)
{
    QJsonArray out;
    for (const QJsonValue &v : rules) if (v.toObject().value(u"id").toString() != id) out.append(v);
    return out;
}

QString CompliancePage::selectedId() const
{
    const auto sel = m_rules->selectedItems();
    return sel.isEmpty() ? QString() : m_rules->item(sel.first()->row(), RuleCol)->data(Qt::UserRole).toString();
}

void CompliancePage::setData(const QJsonObject &c)
{
    const QString keep = selectedId();
    m_data = c.value(u"rules").toArray();
    m_stack->setCurrentIndex(m_data.isEmpty() ? 0 : 1);
    m_rules->setRowCount(0);
    for (const QJsonValue &v : m_data) {
        const QJsonObject r = v.toObject();
        const int row = m_rules->rowCount();
        m_rules->insertRow(row);
        const auto set = [&](int col, const QString &t) { auto *it = new QTableWidgetItem(t); m_rules->setItem(row, col, it); return it; };
        set(RuleCol, r.value(u"title").toString())->setData(Qt::UserRole, r.value(u"id").toString());
        set(PassCol, QString::number(r.value(u"pass").toInt()));
        auto *fail = set(FailCol, QString::number(r.value(u"fail").toInt()));
        if (r.value(u"fail").toInt() > 0) fail->setForeground(ui_style::toneColor(ui_style::Tone::Danger, palette()));
        set(UnknownCol, QString::number(r.value(u"unknown").toInt()));
        set(RateCol, rateText(r));
        if (r.value(u"id").toString() == keep) m_rules->selectRow(row);
    }
    showSelected();
}

void CompliancePage::showSelected()
{
    const QString id = selectedId();
    m_edit->setEnabled(!id.isEmpty());
    m_delete->setEnabled(!id.isEmpty());
    m_failing->setRowCount(0);
    m_runFix->setVisible(m_fixable.contains(id));
    if (id.isEmpty()) { m_heading->setText(QStringLiteral("Select a rule")); m_fix->setEnabled(false); return; }
    for (const QJsonValue &v : m_data) {
        const QJsonObject r = v.toObject();
        if (r.value(u"id").toString() != id) continue;
        const QJsonArray failing = r.value(u"failing").toArray();
        m_heading->setText(failing.isEmpty() ? QStringLiteral("No machines are failing “%1”.").arg(r.value(u"title").toString())
                                             : QStringLiteral("%1 machine(s) failing “%2”").arg(failing.size()).arg(r.value(u"title").toString()));
        for (const QJsonValue &f : failing) {
            const QJsonObject o = f.toObject();
            const int row = m_failing->rowCount();
            m_failing->insertRow(row);
            const QString label = o.value(u"label").toString();
            m_failing->setItem(row, 0, new QTableWidgetItem(label.isEmpty() ? QStringLiteral("Machine %1").arg(o.value(u"machine").toString().left(8)) : label));
            m_failing->setItem(row, 1, new QTableWidgetItem(o.value(u"evidence").toString()));
        }
        m_fix->setEnabled(!failing.isEmpty());
        m_runFix->setEnabled(!failing.isEmpty());
    }
}

} // namespace updraft::fleet_ui
