#include "updraft/fleet_ui/SigningDialogs.h"

#include "updraft/base/Secret.h"
#include "updraft/fleet/Signers.h"
#include "updraft/fleet_ui/Choices.h"
#include "updraft/fleet_ui/DialogParts.h"
#include "updraft/fleet_ui/SigningDesk.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/keys/SigningKey.h"
#include "updraft/ui_style/InfoBubble.h"

#include <QFontDatabase>
#include <QFormLayout>
#include <QVBoxLayout>

#include <algorithm>

namespace updraft::fleet_ui {

using keys::KeyRing;
using keys::KnownFleet;
using ui_style::InfoBubble;
using ui_style::Tone;
using P = DialogParts;

namespace {
QString q(const std::string &s) { return QString::fromStdString(s); }

std::string rootKeyId()
{
    const auto root = KnownFleet::shared().root();
    return root ? root->key() : std::string();
}
}

// ---- the root's key ----------------------------------------------------------------------------------------------------------

RootKeyDialog::RootKeyDialog(const Text &text, QWidget *parent)
    : QDialog(parent), m_key(new QLineEdit), m_chooser(new QWidget), m_keepRow(new QWidget), m_saved(P::text()), m_problem(P::callout()), m_keep(new QCheckBox(QStringLiteral("Keep it on this computer"))),
      m_ok(P::button(text.button, true)), m_forget(P::button(QStringLiteral("Forget")))
{
    setWindowTitle(text.title);
    setMinimumWidth(520);
    if (!parentWidget()) setStyleSheet(ui_style::styleSheet(palette()));   // else the window's
    auto *row = FileField::row(m_key, QStringLiteral("root-key"), QStringLiteral("Root key file"));
    row->setContentsMargins(0, 0, 0, 0);
    m_chooser->setLayout(row);
    m_forget->setAccessibleName(QStringLiteral("Forget the saved root key"));
    auto *keyRow = new QHBoxLayout;
    keyRow->addWidget(m_chooser, 1);
    keyRow->addWidget(m_saved, 1);
    keyRow->addWidget(m_forget);
    keyRow->addWidget(new InfoBubble(QStringLiteral("the root key"), QStringLiteral("It decides who may do what, so it belongs on a medium that is not connected all the time. It is not sent anywhere.")));
    auto *form = new QFormLayout;
    form->addRow(QStringLiteral("Root key"), keyRow);
    auto *keep = InfoBubble::beside(m_keep, QStringLiteral("keeping the root key"), QStringLiteral("Certificates are then renewed by themselves while this console is open. "
        "In return, whoever gets into this computer's key store decides everything in the fleet."), false);
    keep->setContentsMargins(0, 0, 0, 0);
    m_keepRow->setLayout(keep);
    form->addRow(QString(), m_keepRow);
    auto *cancel = P::button(QStringLiteral("Cancel"));
    auto *l = new QVBoxLayout(this);
    l->addWidget(P::text(text.summary));
    if (!text.warning.isEmpty()) {
        auto *warning = P::callout();
        P::say(warning, text.warning, Tone::Warning);
        l->addWidget(warning);
    }
    l->addLayout(form);
    l->addWidget(m_problem);
    l->addLayout(P::right({cancel, m_ok}));
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_ok, &QPushButton::clicked, this, &RootKeyDialog::take);
    connect(m_key, &QLineEdit::textChanged, this, &RootKeyDialog::refresh);
    connect(m_forget, &QPushButton::clicked, this, [this] {
        std::string why;
        if (!KeyRing::shared().removeRootKey(&why)) P::say(m_problem, q(why));
        refresh();
    });
    refresh();
}

RootKeyDialog::~RootKeyDialog() { base::Secret::wipe(m_secret); }

bool RootKeyDialog::saved() const { return KeyRing::shared().hasRootKey(rootKeyId()); }

void RootKeyDialog::refresh()
{
    const bool have = saved();
    m_saved->setText(QStringLiteral("Saved on this computer"));
    m_saved->setVisible(have);
    m_forget->setVisible(have);
    m_chooser->setVisible(!have);
    m_keepRow->setVisible(!have && KeyRing::shared().lasting());
    m_ok->setEnabled(have || !m_key->text().isEmpty());
}

void RootKeyDialog::take()
{
    KeyRing &ring = KeyRing::shared();
    std::string key, why;
    if (saved()) {
        const auto l = ring.rootKey(rootKeyId());
        if (!l.ok()) return P::say(m_problem, q(l.error));
        key = l.key;
    } else {
        const auto l = keys::SigningKey::load(keys::KeyRef::file(m_key->text().toStdString()));
        if (!l.ok()) return P::say(m_problem, q(l.error));
        key = l.key;
    }
    if (why = SigningDesk::rootProblem(key); !why.empty()) return P::say(m_problem, q(why));
    if (!saved() && m_keep->isChecked() && !ring.saveRootKey(key, &why)) return P::say(m_problem, q(why));
    m_secret = key;
    accept();
}

// ---- rights --------------------------------------------------------------------------------------------------------------------

AccountRightsDialog::AccountRightsDialog(const certs::Renewal &request, const TrustFile &file, QWidget *parent)
    : QDialog(parent), m_kind(new QComboBox), m_for(new QComboBox), m_label(P::field(QStringLiteral("Shown name"))), m_rights(new QListWidget),
      m_compared(new QCheckBox(QStringLiteral("I compared this fingerprint with whoever asked"))), m_ok(P::button({}, true))
{
    setWindowTitle(QStringLiteral("Grant %1").arg(q(request.account())));
    m_for->addItem(QStringLiteral("A new account"), QString());
    for (const Account &a : file.accounts) m_for->addItem(QStringLiteral("In place of %1, which is revoked").arg(q(a.name())), q(a.id));
    m_for->setAccessibleName(QStringLiteral("What the certificate is for"));
    // All of it, in groups and on two lines: it is read out and compared.
    const QString whole = q(request.fingerprint());
    QStringList lines;
    for (qsizetype at = 0; at < whole.size(); at += 32) {
        QStringList groups;
        for (qsizetype g = at; g < std::min(at + 32, whole.size()); g += 8) groups << whole.mid(g, 8);
        lines << groups.join(u' ');
    }
    auto *fingerprint = P::text(lines.join(u'\n'));
    fingerprint->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    fingerprint->setWordWrap(false);
    fingerprint->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    fingerprint->setAccessibleName(QStringLiteral("Fingerprint"));
    auto *form = new QFormLayout(this);
    form->addRow(QStringLiteral("Account"), P::text(q(request.account())));
    form->addRow(QStringLiteral("Fingerprint"), InfoBubble::beside(fingerprint, QStringLiteral("the fingerprint"), QStringLiteral("Ask on another way than this server, by phone for example. Otherwise the server could slip in a key of its own.")));
    form->addRow(QString(), m_compared);
    form->addRow(QStringLiteral("For"), m_for);
    build(QStringLiteral("Grant…"));
    connect(m_compared, &QCheckBox::toggled, this, &AccountRightsDialog::refresh);
    connect(m_for, &QComboBox::currentIndexChanged, this, &AccountRightsDialog::refresh);
    refresh();
}

AccountRightsDialog::AccountRightsDialog(const Account &account, QWidget *parent)
    : QDialog(parent), m_kind(new QComboBox), m_label(P::field(QStringLiteral("Shown name"))), m_rights(new QListWidget), m_ok(P::button({}, true))
{
    setWindowTitle(QStringLiteral("Rights of %1").arg(q(account.name())));
    new QFormLayout(this);
    build(QStringLiteral("Change…"));
    m_kind->setCurrentIndex(m_kind->findData(int(account.kind)));
    static_cast<QFormLayout *>(layout())->setRowVisible(m_kind, false);
    static_cast<QFormLayout *>(layout())->setRowVisible(m_label, false);
    choose(account.may);
    refresh();
}

void AccountRightsDialog::build(const QString &button)
{
    setMinimumWidth(460);
    auto *form = static_cast<QFormLayout *>(layout());
    m_kind->addItem(QStringLiteral("Person"), int(Account::Kind::Person));
    m_kind->addItem(QStringLiteral("Service"), int(Account::Kind::Service));
    m_kind->setAccessibleName(QStringLiteral("Kind of account"));
    m_rights->setAccessibleName(QStringLiteral("What it may do"));
    m_rights->setMinimumHeight(220);
    m_ok->setText(button);
    form->addRow(QStringLiteral("Kind"), m_kind);
    form->addRow(QStringLiteral("Shown name"), m_label);
    form->addRow(QStringLiteral("May"), InfoBubble::beside(m_rights, QStringLiteral("rights"), QStringLiteral("release and grant let new software in. policy decides who gets which version. The others are commands to machines. "
        "A fleet server can hold policy, settings and software only.")));
    auto *cancel = P::button(QStringLiteral("Cancel"));
    form->addRow(P::right({cancel, m_ok}));
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_ok, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_kind, &QComboBox::currentIndexChanged, this, [this] { fillRights(); refresh(); });
    connect(m_rights, &QListWidget::itemChanged, this, &AccountRightsDialog::refresh);
    fillRights();
}

Account::Kind AccountRightsDialog::kind() const { return Account::Kind(m_kind->currentData().toInt()); }

// Only what an account of that kind can hold; the first suggestion for a service is a fleet server.
void AccountRightsDialog::fillRights()
{
    const bool service = kind() == Account::Kind::Service;
    std::vector<std::string> can{Right::kPolicy, Right::kSoftware, Right::kSettings, Right::kRelease};
    if (service) can.emplace_back(Right::kActivation);
    else for (const char *r : {Right::kGrant, Right::kEnrol, Right::kProtectedSettings}) can.emplace_back(r);
    for (const fleet::Rights::Entry &e : fleet::Rights::table()) if (!service && e.person) can.push_back(fleet::Rights::of(e.action));
    const QSignalBlocker quiet(m_rights);
    m_rights->clear();
    for (const std::string &r : can) {
        auto *item = new QListWidgetItem(q(r.starts_with("command:") ? r.substr(8) : r), m_rights);
        item->setData(Qt::UserRole, q(r));
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        const bool everyday = r == Right::kPolicy || r == Right::kSoftware || r == Right::kSettings;
        item->setCheckState(service && everyday ? Qt::Checked : Qt::Unchecked);
    }
}

void AccountRightsDialog::choose(const std::vector<std::string> &rights)
{
    for (int i = 0; i < m_rights->count(); ++i) {
        QListWidgetItem *item = m_rights->item(i);
        const bool on = std::find(rights.begin(), rights.end(), item->data(Qt::UserRole).toString().toStdString()) != rights.end();
        item->setCheckState(on ? Qt::Checked : Qt::Unchecked);
    }
}

std::vector<std::string> AccountRightsDialog::may() const
{
    std::vector<std::string> out;
    for (int i = 0; i < m_rights->count(); ++i) if (m_rights->item(i)->checkState() == Qt::Checked) out.push_back(m_rights->item(i)->data(Qt::UserRole).toString().toStdString());
    std::sort(out.begin(), out.end());
    return out;
}

// One that takes another's place gets that one's rights, kind and name.
void AccountRightsDialog::refresh()
{
    const bool takesOver = !inPlaceOf().empty();
    auto *form = static_cast<QFormLayout *>(layout());
    if (m_for) for (QWidget *w : std::initializer_list<QWidget *>{m_kind, m_label}) form->setRowVisible(w, !takesOver);
    m_rights->setEnabled(!takesOver);
    m_ok->setEnabled((!m_compared || m_compared->isChecked()) && (takesOver || !may().empty() || !m_for));
}

} // namespace updraft::fleet_ui
