#include "updraft/fleet_ui/RolloutPlanDialog.h"
#include "updraft/fleet_ui/ScriptRun.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Version.h"
#include "updraft/ui_style/InfoBubble.h"
#include "updraft/ui_style/Theme.h"

#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <set>

namespace updraft::fleet_ui {

using rollout::Members;
using rollout::Plan;
using rollout::PlanCodec;

namespace {

QString q(const std::string &s) { return QString::fromStdString(s); }

QHBoxLayout *fileRow(QWidget *owner, QLineEdit *edit, const QString &title)
{
    auto *browse = new QPushButton(QStringLiteral("Choose…"));
    browse->setAccessibleName(QStringLiteral("Choose %1").arg(title.toLower()));
    browse->setAutoDefault(false);
    QObject::connect(browse, &QPushButton::clicked, owner, [owner, edit, title] {
        const QString f = QFileDialog::getOpenFileName(owner, title);
        if (!f.isEmpty()) edit->setText(f);
    });
    edit->setAccessibleName(title);
    auto *row = new QHBoxLayout;
    row->addWidget(edit, 1);
    row->addWidget(browse);
    return row;
}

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
    m_name->setPlaceholderText(QStringLiteral("Named after what it changes"));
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
                                             QStringLiteral("Who: 5%, everyone, or group:lab+qa.\nHealthy for: 30m, 4h or 2d, counted once there are enough results.")));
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
    m_version = new QLineEdit(q(v.version));
    m_version->setAccessibleName(QStringLiteral("Version"));
    m_version->setPlaceholderText(QStringLiteral("2.1.0"));
    m_channel = new QLineEdit(q(v.channel));
    m_channel->setAccessibleName(QStringLiteral("Channel"));
    m_policy = new QLineEdit(q(v.policyFile));
    m_policy->setPlaceholderText(QStringLiteral("Your local channels.json, with its .sig next to it"));
    auto *box = new QWidget;
    auto *f = new QFormLayout(box);
    f->setContentsMargins(0, 0, 0, 0);
    f->addRow(QStringLiteral("Product"), m_product);
    f->addRow(QStringLiteral("Version"), m_version);
    f->addRow(QStringLiteral("Channel"), m_channel);
    f->addRow(QStringLiteral("Policy file"), fileRow(this, m_policy, QStringLiteral("Policy file")));
    return box;
}

QWidget *RolloutPlanDialog::scriptForm()
{
    m_script = new QLineEdit;
    m_script->setPlaceholderText(QStringLiteral("The script to run (at most 48 KiB); the plan keeps a copy"));
    m_interpreter = new QComboBox;
    m_interpreter->setAccessibleName(QStringLiteral("Interpreter"));
    for (const std::string &i : fleet::Script::interpreters()) m_interpreter->addItem(q(i));
    ScriptFileLanguage::follow(m_script, m_interpreter);
    m_args = new QLineEdit;
    m_args->setAccessibleName(QStringLiteral("Script arguments"));
    auto *box = new QWidget;
    auto *f = new QFormLayout(box);
    f->setContentsMargins(0, 0, 0, 0);
    f->addRow(QStringLiteral("Script"), fileRow(this, m_script, QStringLiteral("Script file")));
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
        if (!r) { *why = QStringLiteral("Ring %1: write who as 5%, everyone or group:lab+qa, the time as 4h, the rate as 10% and the results as 3.").arg(row + 1); return false; }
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
