#include "updraft/fleet_ui/PushDialog.h"
#include "updraft/core/QtText.h"
#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/core/Version.h"
#include "updraft/publish/SigningKey.h"

#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

using fleet::CommandAction;

namespace {
class GatedPage : public QWizardPage {
public:
    std::function<bool()> complete = [] { return true; };
    std::function<bool()> validate = [] { return true; };
    bool isComplete() const override { return complete(); }
    bool validatePage() override { return validate(); }
    void changed() { emit completeChanged(); }
};
QListWidgetItem *checkItem(QListWidget *l, const QString &text, const QString &data)
{
    auto *it = new QListWidgetItem(text, l);
    it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
    it->setCheckState(Qt::Unchecked);
    it->setData(Qt::UserRole, data);
    return it;
}
QStringList checked(const QListWidget *l)
{
    QStringList out;
    for (int i = 0; i < l->count(); ++i) if (l->item(i)->checkState() == Qt::Checked) out << l->item(i)->data(Qt::UserRole).toString();
    return out;
}
} // namespace

PushDialog::PushDialog(const QJsonArray &machines, qint64 lastSerial, QWidget *parent)
    : QWizard(parent), m_machines(machines), m_lastSerial(lastSerial), m_action(new QComboBox), m_product(new QComboBox), m_validFor(new QComboBox),
      m_version(new QLineEdit), m_key(new QLineEdit), m_everyone(new QRadioButton(QStringLiteral("Every machine"))),
      m_groupsRadio(new QRadioButton(QStringLiteral("Host groups"))), m_pick(new QRadioButton(QStringLiteral("Chosen machines"))),
      m_groups(new QListWidget), m_machineList(new QListWidget), m_preview(new QLabel), m_review(new QLabel), m_problem(new QLabel),
      m_productLabel(new QLabel(QStringLiteral("Product"))), m_versionLabel(new QLabel(QStringLiteral("Version"))), m_override(new QCheckBox(QStringLiteral("Install even outside the maintenance window"))), m_license(new QLineEdit)
{
    setWindowTitle(QStringLiteral("Push to machines"));
    m_action->setAccessibleName(QStringLiteral("Action"));
    m_product->setAccessibleName(QStringLiteral("Product"));
    m_version->setAccessibleName(QStringLiteral("Version"));
    m_key->setAccessibleName(QStringLiteral("Signing key file"));
    m_validFor->setAccessibleName(QStringLiteral("Valid for"));
    setWizardStyle(QWizard::ClassicStyle);
    setOption(QWizard::NoBackButtonOnStartPage);
    setButtonText(QWizard::FinishButton, QStringLiteral("Sign and send"));
    resize(560, 460);

    // --- what
    auto *what = new GatedPage;
    what->setTitle(QStringLiteral("What should happen?"));
    m_action->addItem(QStringLiteral("Install a version"), int(CommandAction::Install));
    m_action->addItem(QStringLiteral("Roll back to the previous version"), int(CommandAction::Rollback));
    m_action->addItem(QStringLiteral("Check for updates now"), int(CommandAction::CheckNow));
    m_action->addItem(QStringLiteral("Pause updates"), int(CommandAction::Pause));
    m_action->addItem(QStringLiteral("Resume updates"), int(CommandAction::Resume));
    m_product->addItems(PushPlanner::products(machines));
    m_version->setPlaceholderText(QStringLiteral("2.1.0"));
    auto *form = new QFormLayout(what);
    form->addRow(QStringLiteral("Action"), m_action);
    form->addRow(m_productLabel, m_product);
    form->addRow(m_versionLabel, m_version);
    what->complete = [this] {
        const auto a = action();
        return (!PushPlanner::needsProduct(a) || !m_product->currentText().isEmpty()) && (a != CommandAction::Install || Version::parse(m_version->text().trimmed()).has_value());
    };
    addPage(what);

    // --- who
    auto *who = new GatedPage;
    m_whoPage = who;
    who->setTitle(QStringLiteral("Who should get it?"));
    m_everyone->setChecked(true);
    for (const QString &g : PushPlanner::groups(machines)) checkItem(m_groups, g, g);
    for (const QJsonValue &v : machines) checkItem(m_machineList, MachinesModel::displayName(v.toObject()), v.toObject().value(u"id").toString());
    m_groups->setMaximumHeight(90);
    m_machineList->setMaximumHeight(110);
    m_preview->setWordWrap(true);
    m_preview->setAccessibleName(QStringLiteral("Who would receive this"));
    auto *wl = new QVBoxLayout(who);
    for (QWidget *w : std::initializer_list<QWidget *>{m_everyone, m_groupsRadio, m_groups, m_pick, m_machineList, m_preview}) wl->addWidget(w);
    who->complete = [this] { return !target().isEmpty(); };
    addPage(who);

    // --- review
    auto *rev = new GatedPage;
    rev->setTitle(QStringLiteral("Review and sign"));
    m_review->setWordWrap(true);
    m_key->setPlaceholderText(QStringLiteral("Signing key file (base64 Ed25519 secret key)"));
    auto *browse = new QPushButton(QStringLiteral("Choose…"));
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getOpenFileName(this, QStringLiteral("Signing key"));
        if (!f.isEmpty()) m_key->setText(f);
    });
    m_validFor->addItem(QStringLiteral("1 hour"), 60);
    m_validFor->addItem(QStringLiteral("24 hours"), 24 * 60);
    m_validFor->addItem(QStringLiteral("7 days"), 7 * 24 * 60);
    m_validFor->setCurrentIndex(1);
    m_problem->setWordWrap(true);
    auto *keyRow = new QHBoxLayout;
    keyRow->addWidget(m_key, 1);
    keyRow->addWidget(browse);
    auto *rl = new QVBoxLayout(rev);
    rl->addWidget(m_review);
    rl->addWidget(m_override);
    m_license->setPlaceholderText(QStringLiteral("Only if the release names one, e.g. LGPL-3.0"));
    m_license->setAccessibleName(QStringLiteral("Licence you accept for a vendor installer"));
    m_licenseLabel = new QLabel(QStringLiteral("Licence you accept on these machines' behalf (vendor installers)"));
    rl->addWidget(m_licenseLabel);
    rl->addWidget(m_license);
    auto *rf = new QFormLayout;
    rf->addRow(QStringLiteral("Valid for"), m_validFor);
    rf->addRow(QStringLiteral("Signing key"), keyRow);
    rl->addLayout(rf);
    rl->addWidget(m_problem);
    rl->addStretch(1);
    rev->validate = [this] { return finish(); };
    addPage(rev);

    auto gate = [](QWizardPage *p) { return static_cast<GatedPage *>(p); };
    const auto changed = [this, what, who, gate] { refresh(); gate(what)->changed(); gate(who)->changed(); };
    connect(m_action, &QComboBox::currentIndexChanged, this, changed);
    connect(m_product, &QComboBox::currentIndexChanged, this, changed);
    connect(m_version, &QLineEdit::textChanged, this, changed);
    for (auto *r : {m_everyone, m_groupsRadio, m_pick}) connect(r, &QRadioButton::toggled, this, changed);
    connect(m_groups, &QListWidget::itemChanged, this, changed);
    connect(m_machineList, &QListWidget::itemChanged, this, changed);
    connect(this, &QWizard::currentIdChanged, this, [this](int) { refresh(); });
    refresh();
}

CommandAction PushDialog::action() const { return CommandAction(m_action->currentData().toInt()); }

PushTarget PushDialog::target() const
{
    PushTarget t;
    t.all = m_everyone->isChecked();
    if (m_groupsRadio->isChecked()) t.groups = QtText::toStd(checked(m_groups));
    if (m_pick->isChecked()) t.machines = QtText::toStd(checked(m_machineList));
    return t;
}

void PushDialog::preset(CommandAction a, const QString &product, const QString &version)
{
    m_action->setCurrentIndex(m_action->findData(int(a)));
    if (!product.isEmpty()) {
        if (m_product->findText(product) < 0) m_product->addItem(product);
        m_product->setCurrentText(product);
    }
    m_version->setText(version);
}

void PushDialog::presetMachines(const QStringList &ids)
{
    for (int i = 0; i < m_machineList->count(); ++i) m_machineList->item(i)->setCheckState(ids.contains(m_machineList->item(i)->data(Qt::UserRole).toString()) ? Qt::Checked : Qt::Unchecked);
    m_pick->setChecked(true);
}

void PushDialog::refresh()
{
    const CommandAction a = action();
    const bool needs = PushPlanner::needsProduct(a);
    m_product->setVisible(needs);
    m_productLabel->setVisible(needs);
    m_version->setVisible(a == CommandAction::Install);
    m_versionLabel->setVisible(a == CommandAction::Install);
    m_override->setVisible(a == CommandAction::Install);
    m_license->setVisible(a == CommandAction::Install);
    m_licenseLabel->setVisible(a == CommandAction::Install);
    m_groups->setEnabled(m_groupsRadio->isChecked());
    m_machineList->setEnabled(m_pick->isChecked());
    const PushTarget t = target();
    const PushPlan plan = PushPlanner::plan(m_machines, a, m_product->currentText(), m_version->text().trimmed(), t);
    const bool chosen = !t.isEmpty();
    QString text = chosen ? PushPlanner::summary(plan) : QStringLiteral("Choose who should receive it.");
    for (int i = 0; i < qMin<qsizetype>(plan.skipped.size(), 3); ++i) text += QStringLiteral("\n• %1: %2").arg(plan.skipped[i].name, plan.skipped[i].reason);
    if (plan.skipped.size() > 3) text += QStringLiteral("\n• and %1 more").arg(plan.skipped.size() - 3);
    m_preview->setText(text);
    QString what = m_action->currentText();
    if (a == CommandAction::Install) what = QStringLiteral("Install %1 %2").arg(m_product->currentText(), m_version->text().trimmed());
    else if (a == CommandAction::Rollback) what = QStringLiteral("Roll %1 back to its previous version").arg(m_product->currentText());
    m_review->setText(QStringLiteral("<b>%1</b><br>%2<br><br>The command is signed here with your key. The server only relays it; machines verify the signature "
                                     "before doing anything, and a health check failure still rolls an install back.")
                          .arg(what.toHtmlEscaped(), PushPlanner::summary(plan).toHtmlEscaped()));
}

bool PushDialog::finish()
{
    m_problem->clear();
    const auto key = publish::SigningKey::load(keyFile().toStdString());
    if (!key.ok()) { m_problem->setText(QString::fromStdString(key.error)); return false; }
    const auto built = PushPlanner::build(action(), m_product->currentText(), m_version->text(), target(), m_override->isChecked(), QDateTime::currentDateTimeUtc(),
                                          m_lastSerial, m_validFor->currentData().toInt(), m_license->text());
    if (!built.command) { m_problem->setText(QString::fromStdString(built.error)); return false; }
    m_command = built.command;
    return true;
}

} // namespace updraft::fleet_ui
