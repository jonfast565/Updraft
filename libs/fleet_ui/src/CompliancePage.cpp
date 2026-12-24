#include "updraft/fleet_ui/CompliancePage.h"
#include "updraft/ui_style/EmptyState.h"
#include "updraft/ui_style/Theme.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QSignalBlocker>
#include <QTimeZone>
#include <QSplitter>
#include <QVBoxLayout>

#include <cmath>
#include <utility>

namespace updraft::fleet_ui {

namespace { enum { RuleCol, PassCol, FailCol, UnknownCol, ExceptedCol, RateCol, RuleCols }; }

CompliancePage::CompliancePage(QWidget *parent)
    : QWidget(parent), m_stack(new QStackedLayout), m_rules(new QTableWidget(0, RuleCols)), m_failing(new QTableWidget(0, 2)),
      m_add(new QPushButton(QStringLiteral("Add rule…"))), m_edit(new QPushButton(QStringLiteral("Edit…"))), m_delete(new QPushButton(QStringLiteral("Delete"))),
      m_copy(new QPushButton(QStringLiteral("Copy as JSON"))), m_fix(new QPushButton(QStringLiteral("Push to these machines…"))),
      m_runFix(new QPushButton(QStringLiteral("Run fix…"))), m_heading(new QLabel)
{
    m_add->setProperty("primary", true);
    for (auto *t : {m_rules, m_failing, m_excepted}) {
        t->setSelectionBehavior(QAbstractItemView::SelectRows);
        t->setEditTriggers(QAbstractItemView::NoEditTriggers);
        t->verticalHeader()->hide();
        t->setShowGrid(false);
        t->setAlternatingRowColors(true);
        t->verticalHeader()->setDefaultSectionSize(32);
    }
    m_rules->setHorizontalHeaderLabels({"Rule", "Pass", "Fail", "Can't tell", "Excepted", "Compliant"});
    m_rules->setSelectionMode(QAbstractItemView::SingleSelection);
    m_rules->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_rules->horizontalHeader()->setSectionResizeMode(RuleCol, QHeaderView::Stretch);
    m_rules->setAccessibleName(QStringLiteral("Compliance rules"));
    m_failing->setHorizontalHeaderLabels({"Machine", "Evidence"});
    m_failing->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_failing->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_failing->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_failing->setAccessibleName(QStringLiteral("Machines failing the selected rule"));
    m_heading->setText(QStringLiteral("Select a rule"));
    m_heading->setProperty("muted", true);
    m_fix->setEnabled(false);
    m_runFix->setVisible(false);
    m_runFix->setAccessibleName(QStringLiteral("Run this rule's fix on the failing machines"));
    m_edit->setEnabled(false);
    m_delete->setEnabled(false);

    auto *empty = new ui_style::EmptyState(ui_style::Glyph::Shield, QStringLiteral("No compliance rules yet"),
                                 QStringLiteral("Such as \"at least 10 GB free\"."), QStringLiteral("Add a rule…"));
    connect(empty->button(), &QPushButton::clicked, this, &CompliancePage::addRequested);

    auto *content = new QWidget;
    auto *bar = new QHBoxLayout;
    bar->addWidget(m_copy);
    m_export->setAccessibleName(QStringLiteral("Export compliance as CSV"));
    connect(m_export, &QPushButton::clicked, this, &CompliancePage::exportRequested);
    bar->addWidget(m_export);
    bar->addStretch(1);
    bar->addWidget(m_delete);
    bar->addWidget(m_edit);
    bar->addWidget(m_add);
    auto *right = new QWidget;
    auto *rl = new QVBoxLayout(right);
    rl->setContentsMargins(0, 0, 0, 0);
    auto *rh = new QHBoxLayout;
    rh->addWidget(m_heading, 1);
    rh->addWidget(m_except);
    rh->addWidget(m_runFix);
    rh->addWidget(m_fix);
    rl->addLayout(rh);
    rl->addWidget(m_history);
    m_history->hide();
    rl->addWidget(m_failing, 2);
    buildExceptions(rl);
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
    connect(m_fix, &QPushButton::clicked, this, [this] { emit fixRequested(failingOrChosen()); });
    connect(m_except, &QPushButton::clicked, this, [this] { emit exceptRequested(selectedId(), chosenIn(m_failing)); });
    connect(m_end, &QPushButton::clicked, this, [this] { emit endExceptionRequested(selectedId(), chosenIn(m_excepted)); });
    connect(m_failing, &QTableWidget::itemSelectionChanged, this, &CompliancePage::enableActions);
    connect(m_excepted, &QTableWidget::itemSelectionChanged, this, &CompliancePage::enableActions);
    connect(m_runFix, &QPushButton::clicked, this, [this] { emit runFixRequested(selectedId(), failingOrChosen()); });
}

void CompliancePage::buildExceptions(QVBoxLayout *into)
{
    m_excepted->setHorizontalHeaderLabels({"Machine", "Until", "Reason"});
    m_excepted->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_excepted->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_excepted->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_excepted->setAccessibleName(QStringLiteral("Machines excepted from the selected rule"));
    m_except->setAccessibleName(QStringLiteral("Allow the selected machines to fail this rule for a while"));
    m_end->setAccessibleName(QStringLiteral("End the exception of the selected machines"));
    auto *l = new QVBoxLayout(m_exceptions);
    l->setContentsMargins(0, 0, 0, 0);
    auto *head = new QHBoxLayout;
    head->addWidget(new QLabel(QStringLiteral("Excepted")), 1);
    head->addWidget(m_end);
    l->addLayout(head);
    l->addWidget(m_excepted, 1);
    into->addWidget(m_exceptions, 1);
    m_exceptions->hide();
}

void CompliancePage::addRow(QTableWidget *t, const QJsonObject &o, const QStringList &texts)
{
    const int row = t->rowCount();
    t->insertRow(row);
    const QString id = o.value(u"machine").toString(), label = o.value(u"label").toString();
    auto *name = new QTableWidgetItem(label.isEmpty() ? QStringLiteral("Machine %1").arg(id.left(8)) : label);
    name->setData(Qt::UserRole, id);
    t->setItem(row, 0, name);
    for (int i = 0; i < texts.size(); ++i) {
        auto *it = new QTableWidgetItem(texts[i]);
        it->setToolTip(texts[i].toHtmlEscaped());
        t->setItem(row, i + 1, it);
    }
}

QStringList CompliancePage::chosenIn(const QTableWidget *t)
{
    QStringList ids;
    for (const QModelIndex &i : t->selectionModel()->selectedRows()) ids << t->item(i.row(), 0)->data(Qt::UserRole).toString();
    return ids;
}

void CompliancePage::choose(QTableWidget *t, const QStringList &ids)
{
    for (int row = 0; row < t->rowCount(); ++row)
        if (ids.contains(t->item(row, 0)->data(Qt::UserRole).toString()))
            t->selectionModel()->select(t->model()->index(row, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
}

void CompliancePage::enableActions()
{
    m_except->setEnabled(!chosenIn(m_failing).isEmpty());
    m_end->setEnabled(!chosenIn(m_excepted).isEmpty());
}

void CompliancePage::showExcepted(const QJsonArray &machines)
{
    m_excepted->setRowCount(0);
    m_exceptions->setVisible(!machines.isEmpty());
    for (const QJsonValue &v : machines) {
        const QJsonObject o = v.toObject();
        addRow(m_excepted, o, {o.value(u"until").toString(), o.value(u"reason").toString()});
        m_excepted->item(m_excepted->rowCount() - 1, 2)->setToolTip(QStringLiteral("%1\n%2\nAllowed by %3").arg(o.value(u"reason").toString(), o.value(u"evidence").toString(), o.value(u"by").toString()).toHtmlEscaped());
    }
}

QVector<Sparkline::Sample> CompliancePage::historySamples(const QJsonArray &days)
{
    QVector<Sparkline::Sample> out;
    for (const QJsonValue &v : days) {
        const double rate = passRate(v.toObject());
        const QDate day = QDate::fromString(v.toObject().value(u"day").toString(), Qt::ISODate);
        if (rate >= 0 && day.isValid()) out.append({day.startOfDay(QTimeZone::UTC), std::round(rate * 1000) / 10});
    }
    return out;
}

Sparkline *CompliancePage::historyLine(const QString &name)
{
    auto *line = new Sparkline(name, QStringLiteral("%"));
    line->setRange(0, 100);
    line->setLongestGap(36 * 3600);
    line->setFixedHeight(52);
    return line;
}

void CompliancePage::setHistory(const QString &rule, const QJsonArray &days)
{
    if (rule != selectedId()) return;
    m_history->setSamples(historySamples(days));
    m_history->setVisible(m_history->samples().size() > 1);
}

QStringList CompliancePage::failingOrChosen() const
{
    const QStringList chosen = chosenIn(m_failing);
    return chosen.isEmpty() ? failingIds() : chosen;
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
    const int pass = r.value(u"pass").toInt(), total = pass + r.value(u"fail").toInt() + r.value(u"unknown").toInt() + r.value(u"excepted").toInt();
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
    const QSignalBlocker quiet(m_rules);   // refilled in between: showSelected() below is for the result
    m_data = c.value(u"rules").toArray();
    m_stack->setCurrentIndex(m_data.isEmpty() ? 0 : 1);
    m_rules->setColumnHidden(ExceptedCol, std::none_of(m_data.begin(), m_data.end(), [](const QJsonValue &r) { return r.toObject().value(u"excepted").toInt() > 0; }));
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
        set(ExceptedCol, QString::number(r.value(u"excepted").toInt()));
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
    const bool same = std::exchange(m_shown, id) == id;   // a refresh keeps what is selected
    const QStringList failed = same ? chosenIn(m_failing) : QStringList(), allowed = same ? chosenIn(m_excepted) : QStringList();
    if (!same) m_history->hide();
    if (!id.isEmpty()) emit historyRequested(id);
    m_failing->setRowCount(0);
    showExcepted({});
    enableActions();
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
            addRow(m_failing, o, {o.value(u"evidence").toString()});
        }
        showExcepted(r.value(u"excepted_machines").toArray());
        choose(m_failing, failed);
        choose(m_excepted, allowed);
        m_fix->setEnabled(!failing.isEmpty());
        m_runFix->setEnabled(!failing.isEmpty());
    }
}

} // namespace updraft::fleet_ui
