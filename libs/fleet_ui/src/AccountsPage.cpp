#include "updraft/fleet_ui/AccountsPage.h"
#include "updraft/ui_style/InfoBubble.h"
#include "updraft/fleet_ui/AccountDialogs.h"
#include "updraft/fleet_ui/DialogParts.h"
#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/fleet_ui/ServerReason.h"

#include <QFormLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonDocument>
#include <QMessageBox>
#include <QPointer>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

using P = DialogParts;
using ui_style::Tone;

namespace {
QByteArray json(const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }

void addRoles(QComboBox *box)
{
    box->addItem(QStringLiteral("Viewer: sees machines and compliance"), QStringLiteral("viewer"));
    box->addItem(QStringLiteral("Operator: also scripts, output, pushes, rules"), QStringLiteral("operator"));
    box->addItem(QStringLiteral("Admin: also accounts and settings"), QStringLiteral("admin"));
}
} // namespace

NewAccountDialog::NewAccountDialog(QtFleetClient *client, QWidget *parent)
    : QDialog(parent), m_client(client), m_user(P::field(QStringLiteral("User name"))), m_name(P::field(QStringLiteral("Display name"))), m_password(P::field(QStringLiteral("First password"))),
      m_role(new QComboBox), m_ok(P::button(QStringLiteral("Add account"), true)), m_problem(P::callout())
{
    setWindowTitle(QStringLiteral("New account"));
    addRoles(m_role);
    m_role->setAccessibleName(QStringLiteral("Role"));
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->addRow(QStringLiteral("User name"), m_user);
    form->addRow(QStringLiteral("Display name"), m_name);
    form->addRow(QStringLiteral("Role"), m_role);
    form->addRow(QStringLiteral("First password"), m_password);
    auto *cancel = P::button(QStringLiteral("Cancel"));
    auto *l = new QVBoxLayout(this);
    l->setSpacing(10);
    l->addLayout(form);
    l->addWidget(P::text(QStringLiteral("At least 12 characters. Hand it over in person; it has to be changed at the first sign-in."), true));
    l->addWidget(m_problem);
    l->addStretch(1);
    l->addLayout(P::right({cancel, m_ok}));
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_ok, &QPushButton::clicked, this, &NewAccountDialog::create);
    connect(m_password, &QLineEdit::returnPressed, m_ok, &QPushButton::click);
    resize(460, 280);
}

void NewAccountDialog::create()
{
    m_ok->setEnabled(false);
    const QJsonObject body{{"user", m_user->text().trimmed()}, {"display_name", m_name->text()}, {"role", m_role->currentData().toString()}, {"password", m_password->text()}};
    m_client->request("POST", QStringLiteral("/admin/accounts"), json(body), [this, self = QPointer(this)](int status, const QJsonObject &answer) {
        if (!self) return;
        m_ok->setEnabled(true);
        if (status != 200) return P::say(m_problem, ServerReason::text(status, answer.value(u"message").toString()));
        m_password->clear();
        accept();
    });
}

AccountsPage::AccountsPage(QtFleetClient *client, SigningDesk *desk, QWidget *parent)
    : QWidget(parent), m_client(client), m_desk(desk), m_tabs(new QTabWidget), m_signers(new SignersPanel(desk)), m_table(new QTableWidget(0, ColCount)), m_add(P::button(QStringLiteral("Add account…"), true)), m_enable(P::button(QStringLiteral("Disable"))),
      m_reset(P::button(QStringLiteral("Reset password…"))), m_resetFactor(P::button(QStringLiteral("Reset second factor"))), m_sessions(P::button(QStringLiteral("Sessions…"))),
      m_link(P::button(QStringLiteral("Link company sign-in…"))), m_role(new QComboBox), m_result(P::callout()), m_sso(P::text({}, true))
{
    m_table->setHorizontalHeaderLabels({QStringLiteral("User"), QStringLiteral("Name"), QStringLiteral("Role"), QStringLiteral("State"), QStringLiteral("Signs in with"), QStringLiteral("Last sign-in")});
    m_table->setAccessibleName(QStringLiteral("Accounts"));
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_table->verticalHeader()->hide();
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_role->setAccessibleName(QStringLiteral("Role of the selected account"));
    addRoles(m_role);
    auto *top = new QHBoxLayout;
    top->addLayout(ui_style::InfoBubble::beside(P::text(QStringLiteral("Who may use this fleet server"), true), QStringLiteral("accounts"),
        QStringLiteral("Signing in and signing are two things. An admin who signs in with a second factor can have the server sign rollouts, recalls and settings. "
        "Scripts, terminals and new software need a certificate as well: see Signing.")), 1);
    top->addWidget(m_add);
    auto *actions = new QHBoxLayout;
    actions->addWidget(m_role);
    for (QPushButton *b : {m_enable, m_reset, m_resetFactor, m_sessions, m_link}) actions->addWidget(b);
    actions->addStretch(1);
    auto *signIn = new QWidget;
    auto *l = new QVBoxLayout(signIn);
    l->setContentsMargins(0, 8, 0, 0);
    l->setSpacing(10);
    l->addLayout(top);
    l->addWidget(m_table, 1);
    l->addLayout(actions);
    l->addWidget(m_result);
    l->addWidget(signInCard());
    m_tabs->setAccessibleName(QStringLiteral("Accounts"));
    m_tabs->addTab(signIn, QStringLiteral("Signing in"));
    m_tabs->addTab(m_signers, QStringLiteral("Signing"));
    auto *all = new QVBoxLayout(this);
    all->setContentsMargins(0, 0, 0, 0);
    all->addWidget(m_tabs);
    connect(m_add, &QPushButton::clicked, this, [this] {
        auto *d = new NewAccountDialog(m_client, this);
        d->setAttribute(Qt::WA_DeleteOnClose);
        connect(d, &QDialog::accepted, this, &AccountsPage::reload);
        d->open();
    });
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &AccountsPage::selectionChanged);
    connect(m_role, &QComboBox::activated, this, [this] {
        const QJsonObject a = selected();
        const QString role = m_role->currentData().toString();
        if (a.value(u"role").toString() != role) change("PUT", QStringLiteral("/admin/accounts/%1").arg(a.value(u"id").toString()), {{"role", role}}, QStringLiteral("Role changed. Their sessions have ended."));
    });
    connect(m_enable, &QPushButton::clicked, this, [this] {
        const QJsonObject a = selected();
        const bool on = !a.value(u"enabled").toBool();
        change("PUT", QStringLiteral("/admin/accounts/%1").arg(a.value(u"id").toString()), {{"enabled", on}}, on ? QStringLiteral("Enabled.") : QStringLiteral("Disabled. Their sessions have ended."));
    });
    connect(m_reset, &QPushButton::clicked, this, &AccountsPage::resetPassword);
    connect(m_resetFactor, &QPushButton::clicked, this, [this] {
        const QJsonObject a = selected();
        askFirst(QStringLiteral("Reset second factor"), QStringLiteral("Turn off the second factor of “%1”? Until they set up a new one, their password alone signs them in: make sure it was them who asked.").arg(a.value(u"user").toString()),
                 [this, a] { change("POST", QStringLiteral("/admin/accounts/%1/reset-two-factor").arg(a.value(u"id").toString()), {}, QStringLiteral("The second factor is off.")); });
    });
    connect(m_sessions, &QPushButton::clicked, this, &AccountsPage::showSessions);
    connect(m_link, &QPushButton::clicked, this, &AccountsPage::link);
    selectionChanged();
}

QWidget *AccountsPage::signInCard()
{
    auto *card = new QFrame;
    card->setObjectName(QStringLiteral("card"));
    auto *l = new QVBoxLayout(card);
    l->setContentsMargins(16, 12, 16, 12);
    l->addWidget(new QLabel(QStringLiteral("<b>Signing in</b>")));
    l->addWidget(m_sso);
    const std::pair<const char *, const char *> boxes[] = {
        {"shared_token", "Accept the shared admin token (nobody can tell who used it)"},
        {"sso_only", "Company sign-in only, except admins with a password and a second factor"},
        {"require_2fa_viewer", "Viewers need a second factor"},
        {"require_2fa_operator", "Operators need a second factor"},
        {"require_2fa_admin", "Admins need a second factor"}};
    for (const auto &[name, text] : boxes) {
        auto *b = new QCheckBox(QString::fromLatin1(text));
        m_settings[QString::fromLatin1(name)] = b;
        l->addWidget(b);
        connect(b, &QCheckBox::clicked, this, [this, n = QString::fromLatin1(name)](bool on) { change("PUT", QStringLiteral("/admin/settings"), {{n, on}}, QStringLiteral("Saved.")); });
    }
    return card;
}

void AccountsPage::setActive(bool on)
{
    if (on) reload();
}

void AccountsPage::reload()
{
    m_client->request("GET", QStringLiteral("/admin/accounts"), {}, [this, self = QPointer(this)](int status, const QJsonObject &body) {
        if (!self) return;
        if (status == 200) showAccounts(body.value(u"accounts").toArray());
        else P::say(m_result, ServerReason::text(status, body.value(u"message").toString()));
    });
    m_client->request("GET", QStringLiteral("/admin/settings"), {}, [this, self = QPointer(this)](int status, const QJsonObject &body) { if (self && status == 200) showSettings(body); });
    m_desk->load();
}

void AccountsPage::showAccounts(const QJsonArray &accounts)
{
    m_keepSelected = selected().value(u"id").toString();
    m_accounts = accounts;
    m_table->setRowCount(int(accounts.size()));
    const QDateTime now = QDateTime::currentDateTimeUtc();
    for (int i = 0; i < accounts.size(); ++i) {
        const QJsonObject a = accounts[i].toObject();
        QStringList ways;
        if (a.value(u"has_password").toBool()) ways << (a.value(u"two_factor").toBool() ? QStringLiteral("password and code") : QStringLiteral("password"));
        if (!a.value(u"issuer").toString().isEmpty()) ways << QStringLiteral("company");
        const QString last = a.value(u"last_sign_in").toString();
        const QString state = !a.value(u"enabled").toBool() ? QStringLiteral("Disabled") : a.value(u"must_change").toBool() ? QStringLiteral("Waiting for first sign-in") : QStringLiteral("Active");
        const QString cells[ColCount] = {a.value(u"user").toString(), a.value(u"display_name").toString(), a.value(u"role").toString(), state, ways.join(QStringLiteral(", ")),
                                         last.isEmpty() ? QStringLiteral("Never") : MachinesModel::relativeTime(QDateTime::fromString(last, Qt::ISODate), now)};
        for (int c = 0; c < ColCount; ++c) m_table->setItem(i, c, new QTableWidgetItem(cells[c]));
        const QString key = a.value(u"operator_key").toString();
        if (!key.isEmpty()) m_table->item(i, User)->setToolTip(QStringLiteral("Says their signing key is %1").arg(key));
        if (a.value(u"id").toString() == m_keepSelected) m_table->selectRow(i);
    }
    selectionChanged();
}

void AccountsPage::showSettings(const QJsonObject &s)
{
    for (const auto &[name, box] : m_settings) box->setChecked(s.value(name).toBool());
    const bool token = s.value(u"shared_token_configured").toBool(), company = s.value(u"sso").isObject();
    m_settings.at(QStringLiteral("shared_token"))->setEnabled(token);
    m_settings.at(QStringLiteral("shared_token"))->setToolTip(token ? QString() : QStringLiteral("The server was started without one."));
    m_settings.at(QStringLiteral("sso_only"))->setEnabled(company);
    m_settings.at(QStringLiteral("sso_only"))->setToolTip(company ? QString() : QStringLiteral("Company sign-in is set up in the server's config file."));
    const QJsonObject o = s.value(u"sso").toObject();
    m_sso->setText(company ? QStringLiteral("Company sign-in: %1 (%2)\nAccounts disabled there end here within %3 minutes.\nAddress: %4\nRedirect address: %5")
                                 .arg(o.value(u"name").toString(), o.value(u"issuer").toString()).arg(o.value(u"session_minutes").toInt()).arg(o.value(u"public_url").toString(), o.value(u"redirect_uri").toString())
                           : QStringLiteral("Company sign-in is not set up."));
}

QJsonObject AccountsPage::selected() const
{
    const auto sel = m_table->selectedItems();
    return sel.isEmpty() || sel.first()->row() >= m_accounts.size() ? QJsonObject() : m_accounts[sel.first()->row()].toObject();
}

void AccountsPage::selectionChanged()
{
    const QJsonObject a = selected();
    const bool any = !a.isEmpty(), password = a.value(u"has_password").toBool(), company = !a.value(u"issuer").toString().isEmpty();
    for (QWidget *w : std::initializer_list<QWidget *>{m_role, m_enable, m_sessions}) w->setEnabled(any);
    m_reset->setEnabled(any);
    m_resetFactor->setEnabled(any && a.value(u"two_factor").toBool());
    m_link->setEnabled(any && password && !company);
    m_enable->setText(any && !a.value(u"enabled").toBool() ? QStringLiteral("Enable") : QStringLiteral("Disable"));
    if (any) m_role->setCurrentIndex(m_role->findData(a.value(u"role").toString()));
}

// The list is read again either way: a refused change must not stay on screen.
void AccountsPage::change(const QByteArray &method, const QString &path, const QJsonObject &body, const QString &done)
{
    m_client->request(method, path, json(body), [this, self = QPointer(this), done](int status, const QJsonObject &answer) {
        if (!self) return;
        P::say(m_result, status == 200 ? done : ServerReason::text(status, answer.value(u"message").toString()), status == 200 ? Tone::Success : Tone::Danger);
        reload();
    });
}

void AccountsPage::askFirst(const QString &title, const QString &question, std::function<void()> yes)
{
    auto *box = new QMessageBox(QMessageBox::Question, title, question, QMessageBox::Yes | QMessageBox::Cancel, this);
    box->setTextFormat(Qt::PlainText);
    box->setAttribute(Qt::WA_DeleteOnClose);
    connect(box, &QMessageBox::finished, this, [yes = std::move(yes)](int r) { if (r == QMessageBox::Yes) yes(); });
    box->open();
}

void AccountsPage::resetPassword()
{
    const QJsonObject a = selected();
    auto *d = new QInputDialog(this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle(QStringLiteral("Reset password"));
    d->setLabelText(QStringLiteral("First password for %1 (at least 12 characters)").arg(a.value(u"user").toString()));
    connect(d, &QInputDialog::textValueSelected, this, [this, a](const QString &p) {
        change("POST", QStringLiteral("/admin/accounts/%1/password").arg(a.value(u"id").toString()), {{"password", p}}, QStringLiteral("Password reset. Their sessions have ended."));
    });
    d->open();
}

void AccountsPage::showSessions()
{
    const QJsonObject a = selected();
    const QString path = QStringLiteral("/admin/accounts/%1/sessions").arg(a.value(u"id").toString());
    auto *d = new QDialog(this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle(QStringLiteral("Sessions of %1").arg(a.value(u"user").toString()));
    auto *t = new SessionsTable(m_client, path, path);
    (new QVBoxLayout(d))->addWidget(t);
    d->resize(560, 300);
    t->reload();
    d->open();
}

// Company identities that have an account of their own; the chosen one moves to the selected account.
void AccountsPage::link()
{
    const QJsonObject a = selected();
    QStringList names;
    QHash<QString, QString> ids;
    for (const QJsonValue &v : m_accounts) {
        const QJsonObject o = v.toObject();
        if (o.value(u"issuer").toString().isEmpty()) continue;
        const QString n = QStringLiteral("%1 (%2)").arg(o.value(u"user").toString(), o.value(u"display_name").toString());
        names << n;
        ids[n] = o.value(u"id").toString();
    }
    if (names.isEmpty()) return P::say(m_result, QStringLiteral("Nobody has signed in through the company yet. Ask them to do it once first."), Tone::Neutral);
    auto *d = new QInputDialog(this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle(QStringLiteral("Link company sign-in"));
    d->setLabelText(QStringLiteral("Which company sign-in is %1? That account is disabled and its sign-in opens this one, with this one's role.").arg(a.value(u"user").toString()));
    d->setComboBoxItems(names);
    connect(d, &QInputDialog::textValueSelected, this, [this, a, ids](const QString &n) {
        change("POST", QStringLiteral("/admin/accounts/%1/link").arg(a.value(u"id").toString()), {{"from", ids.value(n)}}, QStringLiteral("Linked."));
    });
    d->open();
}

} // namespace updraft::fleet_ui
