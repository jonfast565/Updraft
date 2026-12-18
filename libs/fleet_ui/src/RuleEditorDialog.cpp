#include "updraft/fleet_ui/RuleEditorDialog.h"
#include "updraft/fleet/ComplianceRule.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QPushButton>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

using fleet::RuleOp;
using fleet::RuleParser;

namespace {
const struct { RuleOp op; const char *label; } kOps[] = {
    {RuleOp::Eq, "is equal to"}, {RuleOp::Ne, "is not equal to"}, {RuleOp::Ge, "is at least"}, {RuleOp::Gt, "is greater than"},
    {RuleOp::Le, "is at most"}, {RuleOp::Lt, "is less than"}, {RuleOp::VersionGe, "is version ≥"}, {RuleOp::VersionLt, "is version <"},
    {RuleOp::Present, "is reported"}, {RuleOp::Absent, "is not reported"}};
bool takesValue(const QString &opName) { return opName != RuleParser::opName(RuleOp::Present) && opName != RuleParser::opName(RuleOp::Absent); }
}

RuleEditorDialog::RuleEditorDialog(const QStringList &hostGroups, QWidget *parent)
    : QDialog(parent), m_id(new QLineEdit), m_title(new QLineEdit), m_fact(new QLineEdit), m_value(new QLineEdit), m_op(new QComboBox),
      m_group(new QComboBox), m_problem(new QLabel), m_valueLabel(new QLabel(QStringLiteral("Value")))
{
    setWindowTitle(QStringLiteral("Compliance rule"));
    setModal(true);
    m_id->setPlaceholderText(QStringLiteral("disk-space"));
    m_title->setPlaceholderText(QStringLiteral("At least 10 GB free"));
    m_fact->setPlaceholderText(QStringLiteral("disk.free_gb"));
    for (const auto &o : kOps) m_op->addItem(QString::fromUtf8(o.label), RuleParser::opName(o.op));
    m_group->addItem(QStringLiteral("Every machine"), QString());
    for (const QString &g : hostGroups) m_group->addItem(g, g);
    m_problem->setWordWrap(true);
    m_id->setAccessibleName(QStringLiteral("Rule id"));
    m_title->setAccessibleName(QStringLiteral("Rule name"));
    m_fact->setAccessibleName(QStringLiteral("Fact to check"));
    m_op->setAccessibleName(QStringLiteral("Operator"));
    m_value->setAccessibleName(QStringLiteral("Value"));
    m_group->setAccessibleName(QStringLiteral("Applies to"));
    auto *form = new QFormLayout;
    form->addRow(QStringLiteral("Name"), m_title);
    form->addRow(QStringLiteral("Id"), m_id);
    form->addRow(QStringLiteral("A machine passes when"), m_fact);
    form->addRow(QString(), m_op);
    form->addRow(m_valueLabel, m_value);
    form->addRow(QStringLiteral("Applies to"), m_group);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *l = new QVBoxLayout(this);
    l->addLayout(form);
    l->addWidget(m_problem);
    l->addWidget(buttons);
    connect(m_op, &QComboBox::currentIndexChanged, this, &RuleEditorDialog::refresh);
    refresh();
}

void RuleEditorDialog::refresh()
{
    const bool v = takesValue(m_op->currentData().toString());
    m_value->setVisible(v);
    m_valueLabel->setVisible(v);
}

QJsonObject RuleEditorDialog::compose(const QString &id, const QString &title, const QString &fact, const QString &op, const QString &value, const QString &group)
{
    QJsonObject o{{"id", id.trimmed()}, {"title", title.trimmed()}, {"fact", fact.trimmed()}, {"op", op}};
    if (takesValue(op)) {
        const QString t = value.trimmed();
        bool num = false;
        const double d = t.toDouble(&num);
        const bool version = op == RuleParser::opName(RuleOp::VersionGe) || op == RuleParser::opName(RuleOp::VersionLt);
        if (!version && (t == u"true" || t == u"false")) o["value"] = t == u"true";
        else if (!version && num) o["value"] = d;
        else o["value"] = t;
    }
    if (!group.isEmpty()) o["host_group"] = group;
    return o;
}

void RuleEditorDialog::setRule(const QJsonObject &r)
{
    m_id->setText(r.value(u"id").toString());
    m_id->setReadOnly(true);   // the id names the rule everywhere else; renaming is delete + add
    m_title->setText(r.value(u"title").toString());
    m_fact->setText(r.value(u"fact").toString());
    m_op->setCurrentIndex(qMax(0, m_op->findData(r.value(u"op").toString())));
    const QJsonValue v = r.value(u"value");
    m_value->setText(v.isBool() ? (v.toBool() ? "true" : "false") : v.isDouble() ? QString::number(v.toDouble(), 'g', 12) : v.toString());
    const int g = m_group->findData(r.value(u"host_group").toString());
    if (g >= 0) m_group->setCurrentIndex(g);
    else { m_group->addItem(r.value(u"host_group").toString(), r.value(u"host_group").toString()); m_group->setCurrentIndex(m_group->count() - 1); }
}

void RuleEditorDialog::done(int r)
{
    if (r == QDialog::Accepted) {
        const QJsonObject o = compose(m_id->text(), m_title->text(), m_fact->text(), m_op->currentData().toString(), m_value->text(), m_group->currentData().toString());
        QString why;
        if (!RuleParser::fromJson(o, &why)) { m_problem->setText(why.isEmpty() ? QStringLiteral("That rule isn't valid.") : why); return; }
        m_rule = o;
    }
    QDialog::done(r);
}

} // namespace updraft::fleet_ui
