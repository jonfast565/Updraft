#include "updraft/fleet_ui/RolloutPlanDialog.h"
#include "updraft/fleet_ui/Choices.h"
#include "updraft/fleet_ui/ScriptRun.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Version.h"
#include "updraft/model/Policy.h"
#include "updraft/ui_style/InfoBubble.h"
#include "updraft/ui_style/Theme.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QPainter>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include <set>

namespace updraft::fleet_ui {

using rollout::Members;
using rollout::Plan;
using rollout::PlanCodec;

namespace {

QString q(const std::string &s) { return QString::fromStdString(s); }

// A ring's cell is chosen from a list. "Who" also takes several groups at once, so that one may be typed too.
class RingCell : public QStyledItemDelegate {
public:
    RingCell(QStringList choices, bool typed, QObject *parent) : QStyledItemDelegate(parent), m_choices(std::move(choices)), m_typed(typed) {}
    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &, const QModelIndex &index) const override
    {
        auto *box = new QComboBox(parent);
        box->addItems(m_choices);
        const QString now = index.data(Qt::EditRole).toString();
        if (box->findText(now) < 0) box->insertItem(0, now);
        box->setEditable(m_typed);
        box->setAccessibleName(index.model()->headerData(index.column(), Qt::Horizontal).toString());
        connect(box, &QComboBox::activated, this, [this, box] { auto *self = const_cast<RingCell *>(this); emit self->commitData(box); emit self->closeEditor(box); });
        return box;
    }
    void setEditorData(QWidget *editor, const QModelIndex &index) const override { static_cast<QComboBox *>(editor)->setCurrentText(index.data(Qt::EditRole).toString()); }
    void setModelData(QWidget *editor, QAbstractItemModel *model, const QModelIndex &index) const override { model->setData(index, static_cast<QComboBox *>(editor)->currentText()); }
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override   // an arrow says there is a list
    {
        QStyleOptionViewItem text(option);
        text.rect.setRight(option.rect.right() - 18);
        QStyledItemDelegate::paint(p, text, index);
        p->save();
        p->setPen(option.palette.color(QPalette::PlaceholderText));
        p->drawText(QRect(text.rect.right(), option.rect.top(), 18, option.rect.height()), Qt::AlignCenter, QStringLiteral("▾"));
        p->restore();
    }

private:
    QStringList m_choices;
    bool m_typed;
};

} // namespace

RolloutPlanDialog::RolloutPlanDialog(const rollout::Inventory &inv, const QString &server, QWidget *parent) : QDialog(parent), m_inventory(inv)
{
    m_plan.id = Plan::newId();
    m_plan.created = base::Time::now();
    m_plan.server = Plan::canonicalServer(server.toStdString());
    for (const char *r : {"5%", "25%", "everyone"}) m_plan.rings.push_back(*PlanCodec::ringFromText(r));
    build();
}

RolloutPlanDialog::RolloutPlanDialog(const rollout::Inventory &inv, const Plan &plan, QWidget *parent)
    : QDialog(parent), m_inventory(inv), m_plan(plan), m_fixedCommand(plan.command.has_value())
{
    build();
}

void RolloutPlanDialog::build()
{
    const bool editing = m_plan.revision > 0;
    setWindowTitle(editing ? QStringLiteral("Edit rollout") : QStringLiteral("New staged rollout"));
    if (!parentWidget()) setStyleSheet(ui_style::styleSheet(palette()));   // else the window's, which follows light and dark
    resize(620, 560);
    m_name = new QLineEdit(q(m_plan.name));
    m_name->setAccessibleName(QStringLiteral("Rollout name"));
    m_name->setPlaceholderText(QStringLiteral("Automatic"));
    m_what = new QComboBox;
    m_what->setAccessibleName(QStringLiteral("What to roll out"));
    m_what->addItem(QStringLiteral("A product version (signed policy)"));
    m_what->addItem(QStringLiteral("A script (signed commands)"));
    auto *form = new QFormLayout;
    form->addRow(QStringLiteral("Name"), m_name);
    m_versionBox = versionForm();
    m_scriptBox = scriptForm();
    if (m_fixedCommand) {
        form->addRow(QStringLiteral("What"), new QLabel(q(m_plan.change())));
        for (QWidget *w : std::initializer_list<QWidget *>{m_what, m_versionBox, m_scriptBox}) { w->setParent(this); w->hide(); }
    } else {
        form->addRow(QStringLiteral("What"), m_what);
        form->addRow(m_versionBox);
        form->addRow(m_scriptBox);
    }

    m_rings = new QTableWidget(0, RingColCount);
    m_rings->setAccessibleName(QStringLiteral("Rings to edit"));
    m_rings->setHorizontalHeaderLabels({"Who", "Healthy for", "Highest failure rate", "Fewest results"});
    m_rings->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_rings->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_rings->setSelectionMode(QAbstractItemView::SingleSelection);
    m_rings->setEditTriggers(QAbstractItemView::AllEditTriggers);
    m_rings->setTabKeyNavigation(false);
    m_rings->setMinimumHeight(130);
    m_rings->verticalHeader()->hide();
    QStringList who{"1%", "5%", "10%", "25%", "50%", "everyone"};
    std::set<std::string> groups;
    for (const auto &m : m_inventory.machines) groups.insert(m.groups.begin(), m.groups.end());
    for (const std::string &g : groups) who << QStringLiteral("group:") + q(g);
    const std::pair<int, QStringList> cells[] = {{Who, who}, {Soak, {"0m", "30m", "1h", "4h", "12h", "1d", "2d", "7d"}},
                                                 {MaxFailures, {"0%", "1%", "2%", "5%", "10%", "20%"}}, {MinResults, {"1", "2", "3", "5", "10", "20", "50"}}};
    for (const auto &[column, choices] : cells) m_rings->setItemDelegateForColumn(column, new RingCell(choices, column == Who, m_rings));
    for (int i = 0; i < int(m_plan.rings.size()); ++i) addRing(i, m_plan.rings[std::size_t(i)]);
    auto *hint = new QLabel(QStringLiteral("Later rings add to earlier ones."));
    hint->setWordWrap(true);
    hint->setProperty("muted", true);
    m_add = new QPushButton(QStringLiteral("Add ring"));
    m_remove = new QPushButton(QStringLiteral("Remove ring"));
    for (QPushButton *b : {m_add, m_remove}) b->setAutoDefault(false);
    auto *ringButtons = new QHBoxLayout;
    ringButtons->addWidget(m_add);
    ringButtons->addWidget(m_remove);
    ringButtons->addStretch(1);
    m_preview = new QLabel;
    m_preview->setWordWrap(true);
    m_preview->setTextFormat(Qt::PlainText);
    m_preview->setAccessibleName(QStringLiteral("What each ring adds"));

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    m_save = new QPushButton(QStringLiteral("Save plan"));
    m_save->setObjectName(QStringLiteral("primary"));
    m_save->setDefault(true);
    buttons->addButton(m_save, QDialogButtonBox::AcceptRole);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] { if (plan()) accept(); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *l = new QVBoxLayout(this);
    l->addLayout(form);
    l->addWidget(m_rings, 1);
    l->addLayout(ringButtons);
    l->addLayout(ui_style::InfoBubble::beside(hint, QStringLiteral("rings"),
                                             QStringLiteral("Who: a share of the machines, everyone, or a host group. For several groups, type group:lab+qa.\nHealthy for: counted once there are enough results.")));
    l->addWidget(m_preview);
    l->addWidget(buttons);

    for (QLineEdit *e : {m_name, m_version, m_channel, m_policy, m_script, m_args}) connect(e, &QLineEdit::textChanged, this, &RolloutPlanDialog::refresh);
    connect(m_product, &QComboBox::currentTextChanged, this, &RolloutPlanDialog::refresh);
    for (QComboBox *b : {m_what, m_interpreter}) connect(b, &QComboBox::currentIndexChanged, this, &RolloutPlanDialog::refresh);
    connect(m_rings, &QTableWidget::itemChanged, this, &RolloutPlanDialog::refresh);
    connect(m_rings, &QTableWidget::itemSelectionChanged, this, &RolloutPlanDialog::refresh);
    connect(m_add, &QPushButton::clicked, this, [this] {
        const int row = m_rings->currentRow() < 0 ? m_rings->rowCount() : m_rings->currentRow();
        addRing(row, *PlanCodec::ringFromText("10%"));
        m_rings->setCurrentCell(row, Who);
        m_rings->setFocus();
        refresh();
    });
    connect(m_remove, &QPushButton::clicked, this, [this] { m_rings->removeRow(m_rings->currentRow()); refresh(); });
    refresh();
}

QWidget *RolloutPlanDialog::versionForm()
{
    const rollout::VersionChange v = m_plan.version.value_or(rollout::VersionChange{});
    m_product = new QComboBox;
    m_product->setEditable(true);
    m_product->setAccessibleName(QStringLiteral("Product"));
    m_product->lineEdit()->setAccessibleName(QStringLiteral("Product"));
    std::set<std::string> names;
    for (const auto &m : m_inventory.machines) for (const auto &[name, p] : m.products) names.insert(name);
    for (const std::string &n : names) m_product->addItem(q(n));
    if (!v.product.empty()) m_product->setCurrentText(q(v.product));
    auto *versions = new QComboBox, *channels = new QComboBox;
    m_version = KnownValues::edit(versions, QStringLiteral("Version"), QStringLiteral("2.1.0"));
    m_channel = KnownValues::edit(channels, QStringLiteral("Channel"), QStringLiteral("Any"));
    m_policy = new QLineEdit(q(v.policyFile));
    connect(m_policy, &QLineEdit::textChanged, this, [this, versions, channels] { offerFromPolicy(versions, channels); });
    connect(m_product, &QComboBox::currentTextChanged, this, [this, versions, channels] { offerFromPolicy(versions, channels); });
    offerFromPolicy(versions, channels);
    m_version->setText(q(v.version));
    m_channel->setText(q(v.channel));
    auto *box = new QWidget;
    auto *f = new QFormLayout(box);
    f->setContentsMargins(0, 0, 0, 0);
    auto *policy = FileField::row(m_policy, QStringLiteral("policy"), QStringLiteral("Policy file"), QStringLiteral("Policies (*.json)"));
    policy->addWidget(new ui_style::InfoBubble(QStringLiteral("the policy file"), QStringLiteral("Your own channels.json, with its .sig next to it. Its versions and channels are offered below.")));
    f->addRow(QStringLiteral("Policy file"), policy);
    f->addRow(QStringLiteral("Product"), m_product);
    f->addRow(QStringLiteral("Version"), versions);
    f->addRow(QStringLiteral("Channel"), channels);
    return box;
}

// What the chosen policy file holds for the product; a file that cannot be read offers nothing here and is refused later.
void RolloutPlanDialog::offerFromPolicy(QComboBox *versions, QComboBox *channels)
{
    QStringList known, names;
    const auto text = m_policy->text().isEmpty() ? std::nullopt : base::Fs::readFile(m_policy->text().toStdString(), 4 << 20);
    const auto policy = text ? Policy::fromJson(std::string_view(*text)) : std::nullopt;
    const auto it = policy ? policy->products.find(m_product->currentText().toStdString()) : decltype(policy->products.end()){};
    if (policy && it != policy->products.end())
        for (const auto &[channel, target] : it->second.channels) {
            names << q(channel);
            known << q(target.version.toString());
            if (target.next) known << q(target.next->toString());
        }
    known.removeDuplicates();
    KnownValues::offer(versions, known);
    KnownValues::offer(channels, names);
}

QWidget *RolloutPlanDialog::scriptForm()
{
    m_script = new QLineEdit;
    m_interpreter = new QComboBox;
    m_interpreter->setAccessibleName(QStringLiteral("Interpreter"));
    for (const std::string &i : fleet::Script::interpreters()) m_interpreter->addItem(q(i));
    ScriptFileLanguage::follow(m_script, m_interpreter);
    m_args = new QLineEdit;
    m_args->setAccessibleName(QStringLiteral("Script arguments"));
    auto *box = new QWidget;
    auto *f = new QFormLayout(box);
    f->setContentsMargins(0, 0, 0, 0);
    f->addRow(QStringLiteral("Script"), FileField::row(m_script, QStringLiteral("script"), QStringLiteral("Script file")));
    f->addRow(QStringLiteral("Interpreter"), m_interpreter);
    f->addRow(QStringLiteral("Arguments"), m_args);
    return box;
}

void RolloutPlanDialog::addRing(int row, const rollout::Ring &r)
{
    const QSignalBlocker block(m_rings);
    m_rings->insertRow(row);
    const QStringList parts = q(PlanCodec::ringToText(r)).split(u',');
    for (int c = 0; c < RingColCount; ++c) m_rings->setItem(row, c, new QTableWidgetItem(c == Who ? parts[c] : parts[c].section(u'=', 1)));
}

bool RolloutPlanDialog::readChange(Plan *p, QString *why) const
{
    if (m_fixedCommand) return true;
    p->version.reset();
    p->command.reset();
    if (m_what->currentIndex() == 0) {
        const auto version = base::Version::parse(m_version->text().trimmed().toStdString());
        if (!version) { *why = QStringLiteral("Enter a version such as 2.1.0."); return false; }
        if (m_policy->text().trimmed().isEmpty()) { *why = QStringLiteral("Choose the policy file to edit."); return false; }
        p->version = rollout::VersionChange{m_product->currentText().trimmed().toStdString(), version->toString(), m_channel->text().trimmed().toStdString(),
                                            base::Fs::absolutePath(m_policy->text().trimmed().toStdString())};
        return true;
    }
    const std::string file = m_script->text().trimmed().toStdString();
    const auto body = file.empty() ? std::nullopt : base::Fs::readFile(file, fleet::Script::kMaxBody);
    if (!body) { *why = file.empty() ? QStringLiteral("Choose the script to run.") : QStringLiteral("Can't read that script (at most 48 KiB)."); return false; }
    rollout::CommandChange c;
    c.command.action = fleet::CommandAction::RunScript;
    c.command.script.body = *body;
    c.command.script.interpreter = m_interpreter->currentText().toStdString();
    c.command.script.args = base::Process::splitCommand(m_args->text().toStdString());
    p->command = std::move(c);
    return true;
}

bool RolloutPlanDialog::readRings(Plan *p, QString *why) const
{
    p->rings.clear();
    for (int row = 0; row < m_rings->rowCount(); ++row) {
        const auto cell = [&](int c) { return m_rings->item(row, c) ? m_rings->item(row, c)->text().simplified().remove(u' ').toStdString() : std::string(); };
        const auto r = PlanCodec::ringFromText(cell(Who) + ",soak=" + cell(Soak) + ",max-failures=" + cell(MaxFailures) + ",min-results=" + cell(MinResults));
        if (!r) { *why = QStringLiteral("Ring %1: choose who as 5%, everyone or group:lab+qa.").arg(row + 1); return false; }
        p->rings.push_back(*r);
    }
    return true;
}

std::optional<Plan> RolloutPlanDialog::plan(QString *why) const
{
    Plan p = m_plan;
    QString bad;
    bool ok = readChange(&p, &bad) && readRings(&p, &bad);
    if (ok) {
        p.name = m_name->text().trimmed().toStdString();
        if (p.name.empty()) p.name = p.change();
        std::string reason = p.problem();
        if (reason.empty()) PlanCodec::decode(PlanCodec::encode(p), &reason);   // the script too, by the agents' own rules
        ok = reason.empty();
        bad = q(reason);
    }
    if (ok) return p;
    if (why) *why = bad;
    return std::nullopt;
}

void RolloutPlanDialog::refresh()
{
    m_versionBox->setVisible(!m_fixedCommand && m_what->currentIndex() == 0);
    m_scriptBox->setVisible(!m_fixedCommand && m_what->currentIndex() == 1);
    m_remove->setEnabled(m_rings->rowCount() > 1 && m_rings->currentRow() >= 0);
    m_add->setEnabled(m_rings->rowCount() < Plan::kMaxRings);
    QString why;
    const auto p = plan(&why);
    m_save->setEnabled(p.has_value());
    if (!p) { m_preview->setText(why); return; }
    QStringList lines;
    for (int i = 0; i < int(p->rings.size()); ++i) lines << QStringLiteral("%1 adds %2").arg(q(p->ringName(i)), q(Members::reachOf(*p, i, m_inventory).text()));
    QString text = lines.join(QStringLiteral(" · ")) + QStringLiteral(" machines.");
    for (const std::string &w : Members::warnings(*p, m_inventory)) text += QStringLiteral("\n") + q(w) + u'.';
    m_preview->setText(text);
}

} // namespace updraft::fleet_ui
