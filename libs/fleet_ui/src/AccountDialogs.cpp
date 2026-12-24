#include "updraft/fleet_ui/AccountDialogs.h"
#include <QFileDialog>
#include "updraft/keys/SigningKey.h"
#include "updraft/fleet/Signers.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/ui_style/InfoBubble.h"
#include "updraft/fleet_ui/DialogParts.h"
#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/fleet_ui/ServerReason.h"

#include <QClipboard>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHeaderView>
#include <QFontDatabase>
#include <QJsonDocument>
#include <QPointer>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

using P = DialogParts;
using ui_style::Tone;

namespace {
QByteArray json(const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }
QString message(const QJsonObject &body) { return body.value(u"message").toString(); }

QVBoxLayout *column(QDialog *d, const QString &title)
{
    d->setWindowTitle(title);
    d->setModal(true);
    auto *l = new QVBoxLayout(d);
    l->setSpacing(10);
    return l;
}
} // namespace

// ---- password ----

PasswordDialog::PasswordDialog(QtFleetClient *client, bool mustChange, QWidget *parent)
    : QDialog(parent), m_client(client), m_current(P::field(QStringLiteral("Current password"), QLineEdit::Password)), m_new(P::field(QStringLiteral("New password"), QLineEdit::Password)),
      m_again(P::field(QStringLiteral("New password again"), QLineEdit::Password)), m_ok(P::button(QStringLiteral("Change password"), true)), m_problem(P::callout())
{
    auto *l = column(this, mustChange ? QStringLiteral("Choose your password") : QStringLiteral("Change password"));
    l->addWidget(P::text(mustChange ? QStringLiteral("An admin set your password. Choose your own before you go on.") : QStringLiteral("Every other session of your account ends.")));
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->addRow(QStringLiteral("Current password"), m_current);
    form->addRow(QStringLiteral("New password"), m_new);
    form->addRow(QStringLiteral("Again"), m_again);
    l->addLayout(form);
    l->addWidget(P::text(QStringLiteral("At least 12 characters; a few words are fine. Common passwords are refused."), true));
    l->addWidget(m_problem);
    auto *cancel = P::button(mustChange ? QStringLiteral("Not now") : QStringLiteral("Cancel"));
    l->addLayout(P::right({cancel, m_ok}));
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_ok, &QPushButton::clicked, this, &PasswordDialog::change);
    connect(m_again, &QLineEdit::returnPressed, m_ok, &QPushButton::click);
    resize(420, 260);
}

void PasswordDialog::change()
{
    if (m_new->text() != m_again->text()) return P::say(m_problem, QStringLiteral("The two new passwords are not the same."));
    if (m_current->text().isEmpty() || m_new->text().isEmpty()) return P::say(m_problem, QStringLiteral("Enter your current password and a new one."));
    m_ok->setEnabled(false);
    const QJsonObject body{{"current", m_current->text()}, {"new", m_new->text()}};
    m_client->request("POST", QStringLiteral("/admin/session/password"), json(body), [this, self = QPointer(this)](int status, const QJsonObject &answer) {
        if (!self) return;
        m_ok->setEnabled(true);
        if (status != 200) return P::say(m_problem, ServerReason::text(status, message(answer)));
        for (QLineEdit *e : {m_current, m_new, m_again}) e->clear();
        accept();
        emit renewed(QtFleetClient::sessionOf(answer));
    });
}

// ---- second factor ----

SecondFactorDialog::SecondFactorDialog(QtFleetClient *client, bool required, QWidget *parent)
    : QDialog(parent), m_client(client), m_steps(new QStackedWidget), m_password(P::field(QStringLiteral("Password"), QLineEdit::Password)), m_key(P::field(QStringLiteral("Key"))),
      m_code(P::field(QStringLiteral("Code"))), m_codes(new QPlainTextEdit), m_saved(new QCheckBox(QStringLiteral("I have kept these codes somewhere safe"))),
      m_next(P::button(QStringLiteral("Continue"), true)), m_cancel(P::button(required ? QStringLiteral("Not now") : QStringLiteral("Cancel"))), m_problem(P::callout())
{
    auto *l = column(this, QStringLiteral("Second factor"));
    auto *first = new QWidget, *second = new QWidget, *third = new QWidget;
    auto *a = new QVBoxLayout(first), *b = new QVBoxLayout(second), *c = new QVBoxLayout(third);
    for (QVBoxLayout *x : {a, b, c}) x->setContentsMargins(0, 0, 0, 0);
    a->addLayout(ui_style::InfoBubble::beside(P::text(required ? QStringLiteral("Your role needs a second factor. Enter your password to begin.") : QStringLiteral("Enter your password to begin.")),
        QStringLiteral("the second factor"), QStringLiteral("From then on, signing in takes your password and a code from an authenticator app, on your phone or in your password manager."), true));
    a->addWidget(m_password);
    a->addStretch(1);
    m_key->setReadOnly(true);
    m_key->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_code->setPlaceholderText(QStringLiteral("123 456"));
    auto *copyKey = P::button(QStringLiteral("Copy key")), *copyLink = P::button(QStringLiteral("Copy link"));
    copyLink->setToolTip(QStringLiteral("An otpauth:// link, which password managers take"));
    b->addWidget(P::text(QStringLiteral("Enter this key in your authenticator app. Anyone who has it can make your codes.")));
    b->addWidget(m_key);
    b->addLayout(P::right({copyKey, copyLink}));
    b->addWidget(P::text(QStringLiteral("Then enter the code the app shows.")));
    b->addWidget(m_code);
    b->addStretch(1);
    m_codes->setReadOnly(true);
    m_codes->setAccessibleName(QStringLiteral("Recovery codes"));
    m_codes->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    auto *copyCodes = P::button(QStringLiteral("Copy codes"));
    c->addWidget(P::text(QStringLiteral("Recovery codes: each works once. They are shown only now.")));
    c->addWidget(m_codes, 1);
    c->addLayout(P::right({copyCodes}));
    c->addWidget(m_saved);
    for (QWidget *w : {first, second, third}) m_steps->addWidget(w);
    l->addWidget(m_steps, 1);
    l->addWidget(m_problem);
    l->addLayout(P::right({m_cancel, m_next}));
    connect(copyKey, &QPushButton::clicked, this, [this] { QGuiApplication::clipboard()->setText(m_key->text()); });
    connect(copyLink, &QPushButton::clicked, this, [this] { QGuiApplication::clipboard()->setText(m_link); });
    connect(copyCodes, &QPushButton::clicked, this, [this] { QGuiApplication::clipboard()->setText(m_codes->toPlainText()); });
    connect(m_cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_next, &QPushButton::clicked, this, &SecondFactorDialog::next);
    connect(m_saved, &QCheckBox::toggled, m_next, &QWidget::setEnabled);
    connect(m_password, &QLineEdit::returnPressed, m_next, &QPushButton::click);
    connect(m_code, &QLineEdit::returnPressed, m_next, &QPushButton::click);
    resize(460, 380);
}

void SecondFactorDialog::go(Step s)
{
    m_steps->setCurrentIndex(s);
    P::say(m_problem, {});
    m_next->setText(s == Recovery ? QStringLiteral("Done") : s == Key ? QStringLiteral("Turn on") : QStringLiteral("Continue"));
    m_next->setEnabled(s != Recovery || m_saved->isChecked());
    m_cancel->setVisible(s != Recovery);
    if (s == Key) m_code->setFocus();
}

void SecondFactorDialog::next()
{
    if (step() == Password) return begin();
    if (step() == Key) return confirm();
    m_codes->clear();
    accept();
}

void SecondFactorDialog::refused(int status, const QJsonObject &body) { P::say(m_problem, ServerReason::text(status, message(body))); }

void SecondFactorDialog::begin()
{
    m_next->setEnabled(false);
    m_client->request("POST", QStringLiteral("/admin/session/two-factor"), json({{"password", m_password->text()}}), [this, self = QPointer(this)](int status, const QJsonObject &body) {
        if (!self) return;
        m_next->setEnabled(true);
        if (status != 200) return refused(status, body);
        m_password->clear();
        QString key = body.value(u"secret").toString();
        for (qsizetype i = 4; i < key.size(); i += 5) key.insert(i, u' ');
        m_key->setText(key);
        m_link = body.value(u"uri").toString();
        go(Key);
    });
}

void SecondFactorDialog::confirm()
{
    m_next->setEnabled(false);
    m_client->request("POST", QStringLiteral("/admin/session/two-factor/confirm"), json({{"code", m_code->text()}}), [this, self = QPointer(this)](int status, const QJsonObject &body) {
        if (!self) return;
        m_next->setEnabled(true);
        if (status != 200) return refused(status, body);
        m_key->clear();
        m_link.clear();
        showRecoveryCodes(body.value(u"recovery_codes").toArray());
        emit turnedOn();
    });
}

void SecondFactorDialog::showRecoveryCodes(const QJsonArray &codes)
{
    QStringList lines;
    for (const QJsonValue &c : codes) lines << c.toString();
    m_codes->setPlainText(lines.join(u'\n'));
    go(Recovery);
}

// ---- password again ----

ConfirmDialog::ConfirmDialog(const QString &title, const QString &text, const QString &action, bool withCode, QWidget *parent)
    : QDialog(parent), m_password(P::field(QStringLiteral("Password"), QLineEdit::Password)), m_code(P::field(QStringLiteral("Code"))), m_ok(P::button(action, true)), m_problem(P::callout())
{
    auto *l = column(this, title);
    l->addWidget(P::text(text));
    l->addWidget(m_password);
    l->addWidget(m_code);
    m_code->setPlaceholderText(QStringLiteral("Code from your app, or a recovery code"));
    m_code->setVisible(withCode);
    l->addWidget(m_problem);
    l->addStretch(1);
    auto *cancel = P::button(QStringLiteral("Cancel"));
    l->addLayout(P::right({cancel, m_ok}));
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_ok, &QPushButton::clicked, this, [this] { emit confirmed(m_password->text(), m_code->text()); });
    connect(withCode ? m_code : m_password, &QLineEdit::returnPressed, m_ok, &QPushButton::click);
    resize(420, 200);
}

void ConfirmDialog::showProblem(const QString &text) { P::say(m_problem, text); }

// ---- sessions ----

SessionsTable::SessionsTable(QtFleetClient *client, const QString &path, const QString &endPath, QWidget *parent)
    : QWidget(parent), m_client(client), m_path(path), m_endPath(endPath), m_table(new QTableWidget(0, 4)), m_end(P::button(QStringLiteral("End session")))
{
    m_table->setHorizontalHeaderLabels({QStringLiteral("Program"), QStringLiteral("From"), QStringLiteral("Last used"), QStringLiteral("Signed in")});
    m_table->setAccessibleName(QStringLiteral("Sessions"));
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_table->verticalHeader()->hide();
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_end->setEnabled(false);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(m_table, 1);
    l->addLayout(P::right({m_end}));
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] {
        const auto sel = m_table->selectedItems();
        m_end->setEnabled(!sel.isEmpty() && !m_table->item(sel.first()->row(), 0)->data(Qt::UserRole + 1).toBool());   // one's own: sign out instead
    });
    connect(m_end, &QPushButton::clicked, this, [this] {
        const QString id = m_table->item(m_table->currentRow(), 0)->data(Qt::UserRole).toString();
        m_client->request("DELETE", m_endPath + u'/' + id, {}, [this, self = QPointer(this)](int, const QJsonObject &) { if (self) reload(); });
    });
}

void SessionsTable::reload()
{
    m_client->request("GET", m_path, {}, [this, self = QPointer(this)](int status, const QJsonObject &body) {
        if (!self || status != 200) return;
        const QDateTime now = QDateTime::currentDateTimeUtc();
        const auto ago = [&](const QJsonValue &v) { return MachinesModel::relativeTime(QDateTime::fromString(v.toString(), Qt::ISODate), now); };
        const QJsonArray list = body.value(u"sessions").toArray();
        m_table->setRowCount(int(list.size()));
        for (int i = 0; i < list.size(); ++i) {
            const QJsonObject s = list[i].toObject();
            const bool mine = s.value(u"current").toBool();
            const QString client = s.value(u"client").toString();
            auto *name = new QTableWidgetItem((client.isEmpty() ? QStringLiteral("Unknown program") : client) + (mine ? QStringLiteral(" (this one)") : QString()));
            name->setData(Qt::UserRole, s.value(u"id").toString());
            name->setData(Qt::UserRole + 1, mine);
            const QString how = s.value(u"method").toString() == u"sso" ? QStringLiteral(", company sign-in") : QString();
            m_table->setItem(i, 0, name);
            m_table->setItem(i, 1, new QTableWidgetItem(s.value(u"address").toString()));
            m_table->setItem(i, 2, new QTableWidgetItem(ago(s.value(u"last_used"))));
            m_table->setItem(i, 3, new QTableWidgetItem(ago(s.value(u"created")) + how));
        }
    });
}

// ---- my account ----

AccountDialog::AccountDialog(QtFleetClient *client, const fleet_client::Session &session, QWidget *parent)
    : QDialog(parent), m_client(client), m_who(P::text()), m_result(P::callout()), m_password(P::button(QStringLiteral("Change password…"))), m_factor(P::button(QString())),
      m_codes(P::button(QStringLiteral("New recovery codes…"))), m_saveKey(P::button(QStringLiteral("Save"))), m_key(P::field(QStringLiteral("Signing key fingerprint"))),
      m_sessions(new SessionsTable(client, QStringLiteral("/admin/session/all"), QStringLiteral("/admin/session/all")))
{
    auto *l = column(this, QStringLiteral("My account"));
    setModal(false);
    l->addWidget(m_who);
    auto *buttons = new QHBoxLayout;
    for (QPushButton *b : {m_password, m_factor, m_codes}) buttons->addWidget(b);
    buttons->addStretch(1);
    l->addLayout(buttons);
    l->addWidget(m_result);
    l->addWidget(new QLabel(QStringLiteral("<b>Sessions</b>")));
    l->addWidget(m_sessions, 1);
    l->addLayout(ui_style::InfoBubble::beside(new QLabel(QStringLiteral("<b>Signing key fingerprint</b>")), QStringLiteral("the fingerprint"),
        QStringLiteral("The SHA-256 of the key you sign commands with, so colleagues can recognise it. For information only: machines trust the keys their owners set.")));
    auto *key = new QHBoxLayout;
    m_key->setPlaceholderText(QStringLiteral("64 hex digits, or empty"));
    key->addWidget(m_key, 1);
    auto *fromFile = P::button(QStringLiteral("From key file…"));
    connect(fromFile, &QPushButton::clicked, this, &AccountDialog::fingerprintFromFile);
    key->addWidget(fromFile);
    key->addWidget(m_saveKey);
    l->addLayout(key);
    auto *close = P::button(QStringLiteral("Close"));
    l->addLayout(P::right({close}));
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_password, &QPushButton::clicked, this, &AccountDialog::changePassword);
    connect(m_factor, &QPushButton::clicked, this, &AccountDialog::changeFactor);
    connect(m_codes, &QPushButton::clicked, this, &AccountDialog::newCodes);
    connect(m_saveKey, &QPushButton::clicked, this, &AccountDialog::saveKey);
    resize(620, 520);
    setSession(session);
    m_sessions->reload();
}

void AccountDialog::setSession(const fleet_client::Session &s)
{
    m_session = s;
    QString how = s.method == "sso" ? QStringLiteral("Signed in through your company.") : s.secondFactor ? QStringLiteral("Signed in with a password and a second factor.") : QStringLiteral("Signed in with a password only.");
    if (s.secondFactor) how += QStringLiteral(" %1 recovery codes left.").arg(s.recoveryCodesLeft);
    m_who->setText(QStringLiteral("%1\nRole: %2. %3").arg(QString::fromStdString(s.label()), QString::fromStdString(s.role), how));
    m_factor->setText(s.secondFactor ? QStringLiteral("Turn off second factor…") : QStringLiteral("Set up second factor…"));
    m_codes->setVisible(s.secondFactor);
    for (QPushButton *b : {m_password, m_factor}) {
        b->setEnabled(s.hasPassword);
        b->setToolTip(s.hasPassword ? QString() : QStringLiteral("Your company looks after your password and second factor."));
    }
    m_key->setText(QString::fromStdString(s.operatorKey));
}

// Works the fingerprint out from the signing key itself; the key is read here and goes nowhere.
void AccountDialog::fingerprintFromFile()
{
    const QString f = QFileDialog::getOpenFileName(this, QStringLiteral("Signing key file"));
    if (f.isEmpty()) return;
    const auto key = keys::SigningKey::load(keys::KeyRef::file(f.toStdString()));
    if (!key.error.empty()) return say(QString::fromStdString(key.error), false);
    m_key->setText(QString::fromStdString(fleet::KeyFingerprint::of(fleet::CommandSigner::publicKeyOf(key.key))));
}

void AccountDialog::say(const QString &text, bool good) { P::say(m_result, text, good ? Tone::Success : Tone::Danger); }

void AccountDialog::changePassword()
{
    auto *d = new PasswordDialog(m_client, false, this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    connect(d, &PasswordDialog::renewed, this, [this](const fleet_client::Session &s) {
        emit sessionReplaced(s);
        setSession(s);
        m_sessions->reload();
        say(QStringLiteral("Password changed. Your other sessions have ended."), true);
    });
    d->open();
}

void AccountDialog::changeFactor()
{
    if (!m_session.secondFactor) {
        auto *d = new SecondFactorDialog(m_client, false, this);
        d->setAttribute(Qt::WA_DeleteOnClose);
        connect(d, &SecondFactorDialog::turnedOn, this, [this] { m_sessions->reload(); emit accountChanged(); });
        return d->open();
    }
    auto *d = new ConfirmDialog(QStringLiteral("Turn off second factor"), QStringLiteral("After this your password alone signs you in. Your other sessions end."), QStringLiteral("Turn off"), true, this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    connect(d, &ConfirmDialog::confirmed, this, [this, d = QPointer(d)](const QString &password, const QString &code) {
        m_client->request("POST", QStringLiteral("/admin/session/two-factor/remove"), json({{"password", password}, {"code", code}}), [this, self = QPointer(this), d](int status, const QJsonObject &body) {
            if (!self || !d) return;
            if (status != 200) return d->showProblem(ServerReason::text(status, message(body)));
            d->accept();
            const auto s = QtFleetClient::sessionOf(body);
            emit sessionReplaced(s);
            setSession(s);
            m_sessions->reload();
            say(QStringLiteral("The second factor is off."), true);
        });
    });
    d->open();
}

void AccountDialog::newCodes()
{
    auto *d = new ConfirmDialog(QStringLiteral("New recovery codes"), QStringLiteral("The old recovery codes stop working."), QStringLiteral("Make new codes"), false, this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    connect(d, &ConfirmDialog::confirmed, this, [this, d = QPointer(d)](const QString &password, const QString &) {
        m_client->request("POST", QStringLiteral("/admin/session/two-factor/recovery-codes"), json({{"password", password}}), [this, self = QPointer(this), d](int status, const QJsonObject &body) {
            if (!self || !d) return;
            if (status != 200) return d->showProblem(ServerReason::text(status, message(body)));
            d->accept();
            auto *shown = new SecondFactorDialog(m_client, false, this);
            shown->setAttribute(Qt::WA_DeleteOnClose);
            shown->showRecoveryCodes(body.value(u"recovery_codes").toArray());
            shown->open();
            emit accountChanged();
        });
    });
    d->open();
}

void AccountDialog::saveKey()
{
    const QString key = m_key->text().trimmed().toLower();
    m_client->request("PUT", QStringLiteral("/admin/session/operator-key"), json({{"operator_key", key}}), [this, self = QPointer(this)](int status, const QJsonObject &body) {
        if (!self) return;
        say(status == 200 ? QStringLiteral("Saved.") : ServerReason::text(status, message(body)), status == 200);
        if (status == 200) emit accountChanged();
    });
}

} // namespace updraft::fleet_ui
