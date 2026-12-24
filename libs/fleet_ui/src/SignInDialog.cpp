#include "updraft/fleet_ui/SignInDialog.h"
#include "updraft/fleet_ui/Choices.h"
#include "updraft/fleet_ui/DialogParts.h"
#include "updraft/ui_style/InfoBubble.h"
#include "updraft/ui_style/Theme.h"

#include <QFormLayout>
#include <QProgressBar>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

using P = DialogParts;

SignInDialog::SignInDialog(QtFleetClient *client, secret_store::SecretStore *store, std::function<bool(const QUrl &)> browser, QWidget *parent)
    : QDialog(parent), m_model(new SignInModel(client, store, std::move(browser), this)), m_steps(new QStackedWidget),
      m_servers(new QComboBox), m_server(KnownValues::edit(m_servers, QStringLiteral("Fleet server"), QStringLiteral("https://fleet.example.com"))), m_user(P::field(QStringLiteral("User name"))),
      m_password(P::field(QStringLiteral("Password"), QLineEdit::Password)), m_code(P::field(QStringLiteral("Code"))), m_token(P::field(QStringLiteral("Admin token"), QLineEdit::Password)),
      m_signIn(P::button(QStringLiteral("Sign in"), true)), m_codeOk(P::button(QStringLiteral("Continue"), true)), m_company(P::button(QString())), m_stopWaiting(P::button(QStringLiteral("Cancel"))), m_useToken(P::button(QStringLiteral("Use an admin token…"))), m_connect(P::button(QStringLiteral("Connect"), true)),
      m_reason(P::text()), m_problem(P::callout()), m_or(new QLabel(QStringLiteral("or with a password"))), m_waiting(P::text()), m_storeNote(P::text())
{
    setWindowTitle(QStringLiteral("Sign in"));
    m_problem->setAccessibleName(QStringLiteral("Problem"));
    setWindowModality(Qt::ApplicationModal);   // window-modal would be a sheet on the console on a Mac
    KnownValues::offer(m_servers, m_model->servers());
    m_servers->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_code->setPlaceholderText(QStringLiteral("123 456"));
    m_reason->hide();
    m_storeNote->setProperty("muted", true);
    m_storeNote->setText(QStringLiteral("This computer has no keyring to keep the sign-in in, so you will be asked again next time."));
    m_storeNote->setVisible(m_model->forgets());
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
    connect(m_model, &SignInModel::changed, this, &SignInDialog::describe);
    connect(m_model, &SignInModel::stepChanged, this, [this] { go(m_model->step()); });
    connect(m_model, &SignInModel::finished, this, &QDialog::accept);
    connect(m_model, &SignInModel::signedIn, this, &SignInDialog::signedIn);
    connect(m_model, &SignInModel::tokenAccepted, this, &SignInDialog::tokenAccepted);
    describe();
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
    connect(m_useToken, &QPushButton::clicked, this, [this] {
        if (m_server->text().trimmed().isEmpty()) m_server->setFocus();
        m_model->askForToken(m_server->text());
    });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_signIn, &QPushButton::clicked, this, [this] { m_model->withPassword(m_server->text(), m_user->text(), m_password->text()); });
    connect(m_company, &QPushButton::clicked, this, [this] { m_model->withCompany(m_server->text()); });
    connect(m_password, &QLineEdit::returnPressed, m_signIn, &QPushButton::click);
    connect(m_user, &QLineEdit::returnPressed, m_password, qOverload<>(&QWidget::setFocus));
    connect(m_server, &QLineEdit::returnPressed, m_user, qOverload<>(&QWidget::setFocus));
    connect(m_server, &QLineEdit::editingFinished, this, [this] { m_model->lookAt(m_server->text()); });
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
    connect(back, &QPushButton::clicked, m_model, &SignInModel::back);
    connect(m_codeOk, &QPushButton::clicked, this, [this] { m_model->withCode(m_code->text()); });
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
    connect(m_stopWaiting, &QPushButton::clicked, m_model, &SignInModel::back);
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
    connect(back, &QPushButton::clicked, this, [this] { m_token->clear(); m_model->back(); });
    connect(m_connect, &QPushButton::clicked, this, [this] { m_model->withToken(m_server->text(), m_token->text()); });
    connect(m_token, &QLineEdit::returnPressed, m_connect, &QPushButton::click);
    return w;
}

void SignInDialog::setServer(const QUrl &url)
{
    m_server->setText(url.toString());
    m_model->lookAt(m_server->text());
    (url.isEmpty() ? m_server : m_user->text().isEmpty() ? m_user : m_password)->setFocus();
}

void SignInDialog::setReason(const QString &text)
{
    m_reason->setText(text);
    m_reason->setVisible(!text.isEmpty());
}

// What the model says, on the controls.
void SignInDialog::describe()
{
    const QString company = m_model->company();
    m_company->setText(company.isEmpty() ? QString() : QStringLiteral("Sign in with %1").arg(QString(company).replace(u'&', QStringLiteral("&&"))));
    m_company->setAccessibleName(company.isEmpty() ? QStringLiteral("Company sign-in") : QStringLiteral("Sign in with %1").arg(company));
    m_company->setVisible(!company.isEmpty());
    m_or->setVisible(!company.isEmpty());
    m_or->setText(m_model->companyOnly() ? QStringLiteral("or, for local admins, with a password") : QStringLiteral("or with a password"));
    m_waiting->setText(QStringLiteral("Finish signing in with %1 in your browser. This window goes on by itself when you are done.").arg(company));
    for (QPushButton *b : {m_signIn, m_codeOk, m_company, m_useToken, m_connect}) b->setEnabled(!m_model->busy());
    m_signIn->setText(m_model->busy() ? QStringLiteral("Signing in…") : QStringLiteral("Sign in"));
    if (step() == Code && !m_model->problem().isEmpty()) m_code->selectAll();
    P::say(m_problem, m_model->problem());
}

void SignInDialog::go(int s)
{
    m_steps->setCurrentIndex(s);
    m_code->clear();
    if (s == Code) m_code->setFocus();
    if (s == Token) m_token->setFocus();
    if (s == Form) m_password->setFocus();
    if (s == Browser) m_stopWaiting->setFocus();
}

// Closed either way: nothing typed stays behind, and nobody waits for the browser any more.
void SignInDialog::done(int result)
{
    m_model->close();
    m_password->clear();
    m_code->clear();
    m_token->clear();
    QDialog::done(result);
}

} // namespace updraft::fleet_ui
