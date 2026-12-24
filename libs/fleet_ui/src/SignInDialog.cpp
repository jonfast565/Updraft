#include "updraft/fleet_ui/SignInDialog.h"
#include "updraft/fleet_ui/Choices.h"
#include "updraft/fleet_ui/DialogParts.h"
#include "updraft/ui_style/InfoBubble.h"
#include "updraft/ui_style/Theme.h"

#include <QFormLayout>
#include <QProgressBar>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

using fleet_client::SavedSession;
using fleet_client::SignIn;
using Kind = SignIn::Answer::Kind;

using P = DialogParts;

SignInDialog::SignInDialog(QtFleetClient *client, secret_store::SecretStore *store, std::function<bool(const QUrl &)> browser, QWidget *parent)
    : QDialog(parent), m_store(store), m_browser(std::move(browser)), m_signing(client->newSignIn()), m_steps(new QStackedWidget),
      m_servers(new QComboBox), m_server(KnownValues::edit(m_servers, QStringLiteral("Fleet server"), QStringLiteral("https://fleet.example.com"))), m_user(P::field(QStringLiteral("User name"))),
      m_password(P::field(QStringLiteral("Password"), QLineEdit::Password)), m_code(P::field(QStringLiteral("Code"))), m_token(P::field(QStringLiteral("Admin token"), QLineEdit::Password)),
      m_signIn(P::button(QStringLiteral("Sign in"), true)), m_codeOk(P::button(QStringLiteral("Continue"), true)), m_company(P::button(QString())), m_stopWaiting(P::button(QStringLiteral("Cancel"))), m_useToken(P::button(QStringLiteral("Use an admin token…"))), m_connect(P::button(QStringLiteral("Connect"), true)),
      m_reason(P::text()), m_problem(P::callout()), m_or(new QLabel(QStringLiteral("or with a password"))), m_waiting(P::text()), m_storeNote(P::text())
{
    setWindowTitle(QStringLiteral("Sign in"));
    m_problem->setAccessibleName(QStringLiteral("Problem"));
    setWindowModality(Qt::ApplicationModal);   // window-modal would be a sheet on the console on a Mac
    KnownValues::offer(m_servers, Recent::list(QStringLiteral("servers")));
    m_servers->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_code->setPlaceholderText(QStringLiteral("123 456"));
    m_reason->hide();
    m_storeNote->setProperty("muted", true);
    m_storeNote->setText(QStringLiteral("This computer has no keyring to keep the sign-in in, so you will be asked again next time."));
    m_storeNote->setVisible(!m_store->persistent());
    m_steps->addWidget(formStep());
    m_steps->addWidget(codeStep());
    m_steps->addWidget(browserStep());
    m_steps->addWidget(tokenStep());
    auto *l = new QVBoxLayout(this);
    l->setSpacing(10);
    l->addWidget(m_reason);
    l->addWidget(m_steps);
    l->addWidget(m_problem);
    l->addWidget(m_storeNote);
    l->addStretch(1);
    showOptions({});
}

// Only now does the style sheet count, which makes the fields taller.
void SignInDialog::showEvent(QShowEvent *e)
{
    QDialog::showEvent(e);
    for (QWidget *w : findChildren<QWidget *>()) w->ensurePolished();
    layout()->invalidate();
    resize(420, std::max(layout()->totalMinimumHeightForWidth(420), layout()->totalHeightForWidth(420)));
}

SignInDialog::~SignInDialog() = default;

QWidget *SignInDialog::formStep()
{
    auto *w = new QWidget;
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->addRow(QStringLiteral("Fleet server"), m_servers);
    auto *who = new QFormLayout;
    who->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    who->addRow(QStringLiteral("User name"), m_user);
    who->addRow(QStringLiteral("Password"), m_password);
    m_or->setProperty("muted", true);
    m_or->setAlignment(Qt::AlignHCenter);
    auto *cancel = P::button(QStringLiteral("Cancel"));
    auto *l = new QVBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->addLayout(form);
    l->addWidget(m_company);
    l->addWidget(m_or);
    l->addLayout(who);
    auto *buttons = P::right({cancel, m_signIn});
    buttons->insertWidget(0, m_useToken);
    l->addLayout(buttons);
    connect(m_useToken, &QPushButton::clicked, this, &SignInDialog::askForToken);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_signIn, &QPushButton::clicked, this, &SignInDialog::trySignIn);
    connect(m_company, &QPushButton::clicked, this, &SignInDialog::tryCompany);
    connect(m_password, &QLineEdit::returnPressed, m_signIn, &QPushButton::click);
    connect(m_user, &QLineEdit::returnPressed, m_password, qOverload<>(&QWidget::setFocus));
    connect(m_server, &QLineEdit::returnPressed, m_user, qOverload<>(&QWidget::setFocus));
    connect(m_server, &QLineEdit::editingFinished, this, &SignInDialog::lookAtServer);
    return w;
}

QWidget *SignInDialog::codeStep()
{
    auto *w = new QWidget;
    auto *back = P::button(QStringLiteral("Back"));
    auto *l = new QVBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(P::text(QStringLiteral("Enter the code from your authenticator app, or a recovery code.")));
    l->addWidget(m_code);
    l->addLayout(P::right({back, m_codeOk}));
    l->addStretch(1);
    connect(back, &QPushButton::clicked, this, [this] { go(Form); });
    connect(m_codeOk, &QPushButton::clicked, this, &SignInDialog::tryCode);
    connect(m_code, &QLineEdit::returnPressed, m_codeOk, &QPushButton::click);
    return w;
}

QWidget *SignInDialog::browserStep()
{
    auto *w = new QWidget;
    auto *bar = new QProgressBar;
    bar->setRange(0, 0);
    bar->setTextVisible(false);
    bar->setAccessibleName(QStringLiteral("Waiting for the browser"));
    auto *l = new QVBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(m_waiting);
    l->addWidget(bar);
    l->addLayout(P::right({m_stopWaiting}));
    l->addStretch(1);
    connect(m_stopWaiting, &QPushButton::clicked, this, [this] {
        m_signing->cancel();
        go(Form);
    });
    return w;
}

QWidget *SignInDialog::tokenStep()
{
    auto *w = new QWidget;
    auto *back = P::button(QStringLiteral("Back"));
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->addRow(QStringLiteral("Admin token"), ui_style::InfoBubble::beside(m_token, QStringLiteral("the admin token"), QStringLiteral("Only for servers without accounts. Left empty, the one last used with this server."), true));
    auto *l = new QVBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    l->addLayout(form);
    l->addLayout(P::right({back, m_connect}));
    l->addStretch(1);
    connect(back, &QPushButton::clicked, this, [this] { m_token->clear(); go(Form); });
    connect(m_connect, &QPushButton::clicked, this, &SignInDialog::tryToken);
    connect(m_token, &QLineEdit::returnPressed, m_connect, &QPushButton::click);
    return w;
}

void SignInDialog::setServer(const QUrl &url)
{
    m_server->setText(url.toString());
    lookAtServer();
    (url.isEmpty() ? m_server : m_user->text().isEmpty() ? m_user : m_password)->setFocus();
}

void SignInDialog::setReason(const QString &text)
{
    m_reason->setText(text);
    m_reason->setVisible(!text.isEmpty());
}

bool SignInDialog::useServer()
{
    const QUrl url = QUrl::fromUserInput(m_server->text().trimmed());
    const std::string why = m_signing->setServer(url.toEncoded().toStdString());
    if (!why.empty()) showProblem(QString::fromStdString(why));
    return why.empty();
}

// Asks the server which ways in it has, so the company's button appears without anyone looking for it.
void SignInDialog::lookAtServer()
{
    if (m_server->text().trimmed().isEmpty() || !useServer()) return showOptions({});
    m_signing->options([this, asked = m_signing->server()](const SignIn::Options &o) {
        if (asked == m_signing->server()) showOptions(o);
    });
}

void SignInDialog::showOptions(const SignIn::Options &o)
{
    m_options = o;
    const bool company = !o.ssoName.empty();
    m_company->setText(company ? QStringLiteral("Sign in with %1").arg(QString::fromStdString(o.ssoName).replace(u'&', QStringLiteral("&&"))) : QString());
    m_company->setAccessibleName(company ? QStringLiteral("Sign in with %1").arg(QString::fromStdString(o.ssoName)) : QStringLiteral("Company sign-in"));
    m_company->setVisible(company);
    m_or->setVisible(company);
    m_or->setText(o.ssoOnly ? QStringLiteral("or, for local admins, with a password") : QStringLiteral("or with a password"));
    if (o.reached && !o.accounts) showProblem(QStringLiteral("This server has no accounts yet (it is older). Use its admin token."));
}

void SignInDialog::trySignIn()
{
    if (!useServer()) return;
    if (m_user->text().trimmed().isEmpty() || m_password->text().isEmpty()) return showProblem(QStringLiteral("Enter your user name and password."));
    setBusy(true);
    const std::string user = m_user->text().trimmed().toStdString();
    m_signing->password(user, m_password->text().toStdString(), SavedSession::device(*m_store, m_signing->server(), user), [this](const SignIn::Answer &a) { answered(a); });
}

void SignInDialog::tryCode()
{
    if (m_code->text().trimmed().isEmpty()) return showProblem(QStringLiteral("Enter a code."));
    setBusy(true);
    m_signing->code(m_challenge, m_code->text().trimmed().toStdString(), [this](const SignIn::Answer &a) { answered(a); });
}

void SignInDialog::tryCompany()
{
    if (!useServer()) return;
    m_waiting->setText(QStringLiteral("Finish signing in with %1 in your browser. This window goes on by itself when you are done.").arg(QString::fromStdString(m_options.ssoName)));
    go(Browser);
    m_signing->sso(m_options, [this](const std::string &url) { return m_browser(QUrl::fromEncoded(QByteArray::fromStdString(url), QUrl::StrictMode)); },
                   [this](const SignIn::Answer &a) { answered(a); });
}

void SignInDialog::askForToken()
{
    if (m_server->text().trimmed().isEmpty()) { m_server->setFocus(); return showProblem(QStringLiteral("Enter the server's address.")); }
    if (useServer()) go(Token);
}

void SignInDialog::tryToken()
{
    if (!useServer()) return;
    const std::string typed = m_token->text().trimmed().toStdString();
    const std::string token = typed.empty() ? SavedSession::sharedToken(*m_store, m_signing->server()).value_or(std::string()) : typed;
    if (token.empty()) return showProblem(QStringLiteral("Enter the admin token."));
    setBusy(true);
    m_signing->sharedToken(token, [this](const SignIn::Answer &a) {
        setBusy(false);
        if (a.kind != Kind::SignedIn) return showProblem(QString::fromStdString(a.message));
        const QUrl server(QString::fromStdString(m_signing->server()));
        const QByteArray token = QByteArray::fromStdString(a.session.token);
        accept();
        emit tokenAccepted(server, token);
    });
}

void SignInDialog::answered(const SignIn::Answer &a)
{
    setBusy(false);
    if (a.kind == Kind::CodeNeeded) {
        m_challenge = a.challenge;
        return go(Code);
    }
    if (a.kind == Kind::Failed) {
        if (step() == Browser || a.restart) go(Form);
        if (step() == Code) m_code->selectAll();
        return showProblem(QString::fromStdString(a.message));
    }
    SavedSession::keepDevice(*m_store, m_signing->server(), a.session.user, a.device);
    const QUrl server(QString::fromStdString(m_signing->server()));
    const fleet_client::Session session = a.session;
    accept();
    emit signedIn(server, session);
}

void SignInDialog::go(Step s)
{
    m_steps->setCurrentIndex(s);
    showProblem({});
    m_code->clear();
    if (s == Code) m_code->setFocus();
    if (s == Token) m_token->setFocus();
    if (s == Form) m_password->setFocus();
    if (s == Browser) m_stopWaiting->setFocus();
}

void SignInDialog::showProblem(const QString &text)
{
    P::say(m_problem, text);
}

void SignInDialog::setBusy(bool busy)
{
    for (QPushButton *b : {m_signIn, m_codeOk, m_company, m_useToken, m_connect}) b->setEnabled(!busy);
    m_signIn->setText(busy ? QStringLiteral("Signing in…") : QStringLiteral("Sign in"));
    if (busy) showProblem({});
}

// Closed either way: nothing typed stays behind, and nobody waits for the browser any more.
void SignInDialog::done(int result)
{
    m_signing->cancel();
    m_password->clear();
    m_code->clear();
    m_token->clear();
    m_challenge.clear();
    QDialog::done(result);
}

} // namespace updraft::fleet_ui
