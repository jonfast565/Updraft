#include "updraft/fleet_ui/RuleEditorDialog.h"
#include "updraft/fleet_ui/PushPlanner.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/fleet/ComplianceRule.h"
#include "updraft/fleet/RuleLanguage.h"
#include "updraft/fleet/ScriptLanguages.h"
#include "updraft/ui_style/InfoBubble.h"
#include "updraft/ui_style/Theme.h"

#include "updraft/fleet/RuleSchema.h"
#include "updraft/fleet_ui/PushPlanner.h"
#include <QRegularExpression>
#include <QStandardItemModel>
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
    {RuleOp::VersionGt, "is version >"}, {RuleOp::VersionLe, "is version ≤"}, {RuleOp::Contains, "contains"}, {RuleOp::StartsWith, "starts with"},
    {RuleOp::PackageGe, "is package version ≥"}, {RuleOp::PackageLt, "is package version <"}, {RuleOp::PackageGt, "is package version >"}, {RuleOp::PackageLe, "is package version ≤"},
    {RuleOp::Present, "is reported"}, {RuleOp::Absent, "is not reported"}};
QString opName(RuleOp op) { return QString::fromStdString(RuleParser::opName(op)); }
std::optional<fleet::ComplianceRule> parseRule(const QJsonObject &o, QString *why = nullptr)
{
    std::string reason;
    auto r = RuleParser::fromJson(QtJson::fromQt(o), &reason);
    if (!r && why) *why = QString::fromStdString(reason);
    return r;
}
bool takesValue(const QString &op) { return op != opName(RuleOp::Present) && op != opName(RuleOp::Absent); }
}

RuleEditorDialog::RuleEditorDialog(const QStringList &hostGroups, QWidget *parent)
    : QDialog(parent), m_factBox(new QComboBox), m_valueBox(new QComboBox), m_id(new QLineEdit), m_title(new QLineEdit), m_fact(KnownValues::edit(m_factBox, QStringLiteral("Fact to check"), QStringLiteral("Choose a fact"))), m_value(KnownValues::edit(m_valueBox, QStringLiteral("Value"))), m_op(new QComboBox),
      m_group(new QComboBox), m_problem(new QLabel), m_valueLabel(new QLabel(QStringLiteral("Value"))), m_tabs(new QTabWidget), m_text(new RuleTextEdit), m_textStatus(new QLabel),
      m_fix(new ScriptEdit), m_fixLanguage(new QComboBox), m_fixProblem(new QLabel), m_fixPackages(new PickList(QStringLiteral("Packages of the fix")))
{
    setWindowTitle(QStringLiteral("Compliance rule"));
    setModal(true);
    m_id->setPlaceholderText(QStringLiteral("disk-space"));
    m_title->setPlaceholderText(QStringLiteral("At least 10 GB free"));
    for (const auto &o : kOps) m_op->addItem(QString::fromUtf8(o.label), opName(o.op));
    m_group->addItem(QStringLiteral("Every machine"), QString());
    for (const QString &g : hostGroups) m_group->addItem(g, g);
    m_problem->setWordWrap(true);
    m_id->setAccessibleName(QStringLiteral("Rule id"));
    m_title->setAccessibleName(QStringLiteral("Rule name"));
    m_op->setAccessibleName(QStringLiteral("Operator"));
    m_group->setAccessibleName(QStringLiteral("Applies to"));
    auto *form = new QFormLayout;
    form->addRow(QStringLiteral("Name"), m_title);
    form->addRow(QStringLiteral("Id"), m_id);
    form->addRow(QStringLiteral("A machine passes when"), m_factBox);
    form->addRow(QString(), m_op);
    form->addRow(m_valueLabel, m_valueBox);
    form->addRow(QStringLiteral("Applies to"), m_group);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *formPage = new QWidget;
    auto *fl = new QVBoxLayout(formPage);
    fl->addLayout(form);
    fl->addWidget(m_problem);
    fl->addStretch(1);
    m_textStatus->setWordWrap(true);
    m_textStatus->setObjectName(QStringLiteral("callout"));   // the theme styles QFrame#callout; a label is a frame
    m_textStatus->setMargin(8);
    m_textStatus->setAccessibleName(QStringLiteral("Rule text problems"));
    auto *hint = new QLabel(QStringLiteral("Checked as you type. Ctrl+Space completes."));
    hint->setProperty("muted", true);
    hint->setWordWrap(true);
    auto *textPage = new QWidget;
    auto *tl = new QVBoxLayout(textPage);
    tl->addWidget(m_text, 1);
    tl->addWidget(m_textStatus);
    tl->addWidget(hint);
    m_tabs->addTab(formPage, QStringLiteral("Form"));
    m_tabs->addTab(textPage, QStringLiteral("Text"));
    m_tabs->addTab(buildFix(), QStringLiteral("Fix"));
    m_tabs->setAccessibleName(QStringLiteral("Rule editor mode"));
    auto *l = new QVBoxLayout(this);
    l->addWidget(m_tabs);
    l->addWidget(buttons);
    resize(560, 420);
    connect(m_tabs, &QTabWidget::currentChanged, this, &RuleEditorDialog::tabChanged);
    connect(m_text, &QPlainTextEdit::textChanged, this, &RuleEditorDialog::updateTextStatus);
    connect(m_op, &QComboBox::currentIndexChanged, this, &RuleEditorDialog::refresh);
    connect(m_factBox, &QComboBox::currentTextChanged, this, &RuleEditorDialog::factChanged);
    connect(m_id, &QLineEdit::textEdited, this, [this] { m_ownId = true; });
    connect(m_title, &QLineEdit::textEdited, this, [this](const QString &t) { if (!m_ownId && !m_id->isReadOnly()) m_id->setText(idFrom(t)); });
    setMachines({});
    refresh();
}

// "At least 10 GB free" -> at-least-10-gb-free
QString RuleEditorDialog::idFrom(const QString &title)
{
    static const QRegularExpression other(QStringLiteral("[^a-z0-9]+"));
    return title.toLower().replace(other, QStringLiteral(" ")).trimmed().replace(u' ', u'-').left(40);
}

// What machines report joins the schema's own facts: products, packages, and the values seen.
void RuleEditorDialog::setMachines(const QJsonArray &machines)
{
    m_machines = machines;
    QStringList facts;
    for (const auto &object : fleet::RuleSchema::objects())
        for (const auto &field : object.fields)
            if (!object.keyed) facts << QString::fromStdString(field.factKey);
    for (const QString &p : PushPlanner::products(machines)) facts << QStringLiteral("product.%1.installed").arg(p);
    for (const QString &p : PushPlanner::factKeys(machines, QStringLiteral("package."), {QStringLiteral(".version")})) facts << QStringLiteral("package.%1.version").arg(p);
    facts.sort();
    KnownValues::offer(m_factBox, facts);
    factChanged();
    fixKindChanged();
}

// Only the operators that fact takes, and its answers where they are known.
void RuleEditorDialog::factChanged()
{
    const QString fact = m_fact->text().trimmed();
    const auto field = fleet::RuleSchema::resolve(fleet::RuleSchema::pathFor(fact.toStdString()));
    const auto takes = [&](RuleOp op) { return !field || !fleet::RuleSchema::opText(field->field->type, op).empty(); };
    auto *ops = qobject_cast<QStandardItemModel *>(m_op->model());
    int row = 0, first = -1;
    for (const auto &o : kOps) {
        ops->item(row)->setEnabled(takes(o.op));
        if (first < 0 && takes(o.op)) first = row;
        ++row;
    }
    if (first >= 0 && !ops->item(qMax(0, m_op->currentIndex()))->isEnabled()) m_op->setCurrentIndex(first);
    const bool fixed = field && field->field->type == fleet::FieldType::Choice;
    QStringList values;
    for (const std::string &c : fixed ? field->field->choices : std::vector<std::string>{}) values << QString::fromStdString(c);
    for (const QJsonValue &m : m_machines) {
        const QJsonValue v = m[u"facts"][fact];
        const QString text = v.isDouble() ? QString::number(v.toDouble(), 'g', 12) : v.toString();
        if (!fixed && !text.isEmpty() && !values.contains(text) && values.size() < kMaxSeen) values << text;
    }
    KnownValues::offer(m_valueBox, values);
    m_value->setReadOnly(fixed);   // one of the answers there are
    if (fixed && !values.contains(m_value->text())) m_valueBox->setCurrentIndex(0);
    m_factBox->setToolTip(field ? QString::fromStdString(field->field->description) : QString());
}

QWidget *RuleEditorDialog::buildFix()
{
    for (const auto &d : fleet::ScriptLanguages::all()) m_fixLanguage->addItem(QString::fromStdString(d.name), QString::fromStdString(d.id));
    using Op = fleet::Packages::Op;
    const std::pair<const char *, Op> packageFixes[] = {{"Install packages", Op::Install}, {"Update software", Op::Upgrade}, {"Remove packages", Op::Remove},
                                                        {"Update the operating system", Op::SystemUpdate}};
    m_fixLanguage->insertSeparator(m_fixLanguage->count());
    for (const auto &[label, op] : packageFixes) m_fixLanguage->addItem(QString::fromUtf8(label), int(op));   // a number: not a language
    m_fixLanguage->setAccessibleName(QStringLiteral("Kind of fix"));
    m_fix->setAccessibleName(QStringLiteral("Fix script"));
    m_fix->setPlaceholderText(QStringLiteral("Optional script"));
    m_fixProblem->setWordWrap(true);
    m_fixProblem->setAccessibleName(QStringLiteral("Fix problems"));
    connect(m_fixLanguage, &QComboBox::currentIndexChanged, this, &RuleEditorDialog::fixKindChanged);
    fixKindChanged();
    auto *page = new QWidget;
    auto *l = new QVBoxLayout(page);
    auto *top = new QHBoxLayout;
    top->addWidget(m_fixLanguage);
    top->addWidget(new ui_style::InfoBubble(QStringLiteral("the fix"), QStringLiteral("Run fix… on the Compliance page opens this for the machines that fail the rule: a script, or an operation on their "
        "packages, which need a grant in the catalogue (system updates: os_updates). It never runs by itself: you read it and sign it each time. The server stores it "
        "as plain text, so keep passwords out of it.")));
    top->addStretch(1);
    l->addLayout(top);
    l->addWidget(m_fixPackages);
    l->addWidget(m_fix, 1);
    l->addWidget(m_fixProblem);
    l->addStretch(0);
    return page;
}

// A script's editor, or the names an operation on packages takes.
void RuleEditorDialog::fixKindChanged()
{
    const auto op = fixOp();
    m_fix->setVisible(!op);
    m_fixPackages->setVisible(op && fleet::Packages::takesNames(*op));
    if (op && fleet::Packages::takesNames(*op)) {
        m_fixPackages->setHint(fleet::Packages::needsNames(*op) ? QStringLiteral("Another name") : QStringLiteral("All, or a name"));
        m_fixPackages->offer(PushPlanner::packageChoices(m_machines, *op));
    }
    if (!op) m_fix->setInterpreter(m_fixLanguage->currentData().toString());
}

std::optional<fleet::Packages::Op> RuleEditorDialog::fixOp() const
{
    const QVariant v = m_fixLanguage->currentData();
    if (v.typeId() != QMetaType::Int) return std::nullopt;
    return fleet::Packages::Op(v.toInt());
}

// False when this editor has no entry for it (a viewer's copy has no names, a newer console's operation is unknown).
bool RuleEditorDialog::setPackagesFix(const QJsonObject &fix)
{
    const auto parsed = RuleParser::fixFromJson(QtJson::fromQt(fix), nullptr);
    const int at = parsed && parsed->packages ? m_fixLanguage->findData(int(parsed->packages->op)) : -1;
    if (at < 0) return false;
    m_fixLanguage->setCurrentIndex(at);
    m_fixPackages->setText(PushPlanner::packageNames(*parsed->packages));
    return true;
}

void RuleEditorDialog::setFix(const QJsonObject &fix)
{
    if (setPackagesFix(fix)) return;
    const auto loaded = ScriptText::load(fix.value(u"script").toString().toUtf8(), ScriptText::Eol::Lf);
    m_fixLanguage->setCurrentIndex(qMax(0, m_fixLanguage->findData(fix.value(u"interpreter").toString())));
    m_fixEol = loaded.eol;
    m_fix->setPlainText(loaded.text);
    if (loaded.error.isEmpty() && fix.value(u"script").isString()) return;
    m_keptFix = fix;
    m_fix->setReadOnly(true);
    m_fixLanguage->setEnabled(false);
    m_fixProblem->setText(QStringLiteral("This fix can't be edited here. %1").arg(loaded.error).trimmed());
}

bool RuleEditorDialog::addFix(QJsonObject *rule, QString *why) const
{
    if (!m_keptFix.isEmpty()) {
        rule->insert(u"fix", m_keptFix);
        return parseRule(*rule, why).has_value();
    }
    if (const auto op = fixOp()) {
        fleet::Packages p{*op, {}};
        if (fleet::Packages::takesNames(*op)) p.packages = PushPlanner::packageRefs(m_fixPackages->text());
        rule->insert(u"fix", QJsonObject{{"packages", QtJson::toQt(fleet::Packages::toJson(p))}});
        return parseRule(*rule, why).has_value();
    }
    const QByteArray script = ScriptText::bytes(*m_fix->document(), m_fixEol);
    if (script.trimmed().isEmpty()) return true;
    rule->insert(u"fix", QJsonObject{{"interpreter", m_fixLanguage->currentData().toString()}, {"script", QString::fromUtf8(script)}});
    return parseRule(*rule, why).has_value();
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
        const bool version = op.startsWith(u"version_") || op.startsWith(u"package_");
        if (!version && (t == u"true" || t == u"false")) o["value"] = t == u"true";
        else if (!version && num) o["value"] = d;
        else o["value"] = t;
    }
    if (!group.isEmpty()) o["host_group"] = group;
    return o;
}

QJsonObject RuleEditorDialog::formRule() const
{
    return compose(m_id->text(), m_title->text(), m_fact->text(), m_op->currentData().toString(), m_value->text(), m_group->currentData().toString());
}

void RuleEditorDialog::fillForm(const QJsonObject &r)
{
    m_id->setText(r.value(u"id").toString());
    m_title->setText(r.value(u"title").toString());
    m_fact->setText(r.value(u"fact").toString());
    m_op->setCurrentIndex(qMax(0, m_op->findData(r.value(u"op").toString())));
    const QJsonValue v = r.value(u"value");
    m_value->setText(v.isBool() ? (v.toBool() ? "true" : "false") : v.isDouble() ? QString::number(v.toDouble(), 'g', 12) : v.toString());
    const QString group = r.value(u"host_group").toString();
    const int g = m_group->findData(group);
    if (g >= 0) m_group->setCurrentIndex(g);
    else if (!group.isEmpty()) { m_group->addItem(group, group); m_group->setCurrentIndex(m_group->count() - 1); }
    else m_group->setCurrentIndex(0);
}

void RuleEditorDialog::setRule(const QJsonObject &r)
{
    m_lockedId = r.value(u"id").toString();
    fillForm(r);
    if (r.contains(u"fix")) setFix(r.value(u"fix").toObject());
    m_id->setReadOnly(true);   // the id names the rule everywhere else; renaming is delete + add
    if (r.contains(u"expr")) {  // several conditions: only the text can show it
        const auto parsed = parseRule(r);
        const auto text = parsed ? fleet::RuleLanguage::printRule(*parsed) : std::nullopt;
        m_tabs->setTabEnabled(0, false);
        m_tabs->setTabToolTip(0, QStringLiteral("This rule combines several conditions; edit it as text."));
        m_tabs->setCurrentIndex(1);
        m_text->setPlainText(text ? QString::fromStdString(*text) : QString());
        if (!text) m_textStatus->setText(QStringLiteral("This rule uses facts the rule language has no name for."));
    }
}

void RuleEditorDialog::updateTextStatus()
{
    const QString problem = m_text->problemSummary();
    const bool empty = m_text->toPlainText().trimmed().isEmpty();
    const auto tone = problem.isEmpty() ? ui_style::Tone::Success : ui_style::Tone::Danger;
    ui_style::Callout::apply(m_textStatus, empty ? ui_style::Tone::None : tone);
    m_textStatus->setText(empty ? QString() : problem.isEmpty() ? QStringLiteral("Valid.") : problem);
}

std::optional<QJsonObject> RuleEditorDialog::textRule(QString *why) const
{
    const auto r = fleet::RuleLanguage::parse(m_text->toPlainText().toStdString());
    if (!r.ok()) { *why = QStringLiteral("Line %1, column %2: %3").arg(r.errors.front().line).arg(r.errors.front().column).arg(QString::fromStdString(r.errors.front().message)); return std::nullopt; }
    if (r.rules.size() != 1) { *why = r.rules.empty() ? QStringLiteral("Write one rule: rule <id> \"name\": <condition>") : QStringLiteral("This editor takes one rule; found %1.").arg(r.rules.size()); return std::nullopt; }
    if (!m_lockedId.isEmpty() && QString::fromStdString(r.rules.front().id) != m_lockedId) { *why = QStringLiteral("The id of an existing rule can't change (it is '%1').").arg(m_lockedId); return std::nullopt; }
    return QtJson::toQt(RuleParser::toJson(r.rules.front())).toObject();
}

void RuleEditorDialog::tabChanged(int index)
{
    if (index == FixTab) return;
    const int from = m_lastTab;
    if (index == from) return;
    m_lastTab = index;
    if (index == 1 && from == 0) {              // form -> text
        QString why;
        const auto rule = parseRule(formRule(), &why);
        const auto text = rule ? fleet::RuleLanguage::printRule(*rule) : std::nullopt;
        if (text) m_text->setPlainText(QString::fromStdString(*text));
        else if (m_text->toPlainText().trimmed().isEmpty()) {
            m_text->clear();
            m_textStatus->setStyleSheet(QString());
            m_textStatus->setText(rule ? QStringLiteral("That fact has no name in the rule language; use the form for it.") : QString());
        }
        return;
    }
    if (index == 0 && from == 1) {              // text -> form
        if (m_text->toPlainText().trimmed().isEmpty()) return;
        QString why;
        const auto rule = textRule(&why);
        if (!rule) { m_lastTab = 1; QSignalBlocker b(m_tabs); m_tabs->setCurrentIndex(1); updateTextStatus(); return; }
        if (rule->contains(u"expr")) {
            m_lastTab = 1;
            QSignalBlocker b(m_tabs);
            m_tabs->setCurrentIndex(1);
            ui_style::Callout::apply(m_textStatus, ui_style::Tone::Warning);
            m_textStatus->setText(QStringLiteral("This rule combines several conditions; the form can only show one."));
            return;
        }
        fillForm(*rule);
    }
}

void RuleEditorDialog::done(int r)
{
    if (r == QDialog::Accepted) {
        QJsonObject o;
        QString why;
        if (m_lastTab == TextTab) {
            const auto t = textRule(&why);
            if (!t) { m_tabs->setCurrentIndex(TextTab); updateTextStatus(); m_textStatus->setText(why); return; }
            o = *t;
        } else {
            o = formRule();
            if (!parseRule(o, &why)) { m_tabs->setCurrentIndex(FormTab); m_problem->setText(why.isEmpty() ? QStringLiteral("That rule isn't valid.") : why); return; }
        }
        if (!addFix(&o, &why)) { m_tabs->setCurrentIndex(FixTab); m_fixProblem->setText(why); return; }
        m_rule = o;
    }
    QDialog::done(r);
}

} // namespace updraft::fleet_ui
