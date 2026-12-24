#include "updraft/fleet_ui/SessionController.h"
#include "updraft/fleet_ui/AccountDialogs.h"
#include "updraft/fleet_ui/SignInDialog.h"

#include <QApplication>
#include <QDesktopServices>
#include <QEvent>
#include <QMenu>
#include <QMessageBox>
#include <QSettings>

namespace updraft::fleet_ui {

using fleet_client::SavedSession;
using fleet_client::Session;

SessionController::SessionController(QtFleetClient *client, const DialogHost *host, QObject *parent)
    : QObject(parent), m_client(client), m_host(host), m_browser(openInBrowser), m_gate(new RoleGate(this))
{
    connect(m_client, &QtFleetClient::sessionEnded, this, &SessionController::onEnded);
    qApp->installEventFilter(this);
    setSession(std::nullopt);
}

bool SessionController::eventFilter(QObject *o, QEvent *e)
{
    if (e->type() == QEvent::KeyPress || e->type() == QEvent::MouseButtonPress || e->type() == QEvent::Wheel) m_client->noteActivity();
    return QObject::eventFilter(o, e);
}

SessionController::~SessionController() = default;

void SessionController::setStore(secret_store::SecretStore *store) { m_store = store ? store : &m_memory; }

bool SessionController::openInBrowser(const QUrl &url) { return QDesktopServices::openUrl(url); }

void SessionController::moveOutOfSettings(QSettings &settings, secret_store::SecretStore &store)
{
    const std::string token = settings.value("token").toString().toStdString(), server = settings.value("server").toString().toStdString();
    if (token.empty()) return settings.remove("token");
    // without a lasting store it stays where it was: moving it to memory would lose it
    if (store.persistent() && SavedSession::keep(store, server, token)) settings.remove("token");
}

QString SessionController::leftInSettings(const QSettings &settings, const QUrl &server)
{
    const std::string saved = SavedSession::origin(settings.value("server").toString().toStdString());
    return !saved.empty() && saved == SavedSession::origin(server.toEncoded().toStdString()) ? settings.value("token").toString() : QString();
}

void SessionController::rememberServer(QSettings &settings, const QUrl &server, const std::string &tokenInUse)
{
    if (leftInSettings(settings, server).toStdString() != tokenInUse) settings.remove("token");
    settings.setValue("server", server.toString());
}

// ---- signing in and out ----

void SessionController::signedIn(const QUrl &server, const Session &session)
{
    const QString why = m_client->setSession(server, session);
    if (!why.isEmpty()) return;
    m_ended = false;
    m_askedOwed = false;
    SavedSession::keep(*m_store, server.toEncoded().toStdString(), session.token);
    setSession(session);
    emit serverChosen(server);
    emit connected(server);
    settleWhatIsOwed();
    offerUnsent();
}

bool SessionController::resume(const QUrl &server)
{
    const auto token = SavedSession::token(*m_store, server.toEncoded().toStdString());
    if (!token) return false;
    Session s;
    s.token = *token;
    if (!m_client->setSession(server, s).isEmpty()) return false;
    emit connected(server);
    identify();
    return true;
}

void SessionController::useSharedToken(const QUrl &server, const QByteArray &token)
{
    m_ended = false;
    SavedSession::keep(*m_store, server.toEncoded().toStdString(), token.toStdString());
    setSession(std::nullopt);
    emit serverChosen(server);
    identify();
}

// Asks the server who the token belongs to. An older server does not know: then it is the shared token.
void SessionController::identify()
{
    const std::string token = m_client->token();
    m_client->request("GET", QStringLiteral("/admin/session"), {}, [this, self = QPointer(this), token](int status, const QJsonObject &body) {
        if (!self || token != m_client->token()) return;
        if (status != 200 && status != 404) return;
        Session s = QtFleetClient::sessionOf(body);
        s.token = token;
        if (status == 404) {
            s.shared = true;
            s.role = "admin";
        }
        if (s.shared) {
            m_client->setServer(m_client->server(), QByteArray::fromStdString(token));   // a refusal is about the token then, not a session
            SavedSession::keepShared(*m_store, m_client->server().toEncoded().toStdString(), token);
        }
        else if (s.renewIn) m_client->setSession(m_client->server(), s);
        setSession(s);
        settleWhatIsOwed();
    });
}

// Window-modal would make it a sheet on the console on a Mac.
void SessionController::popUp(QDialog *d) const
{
    if (!d->isVisible()) m_host->place(d);
    if (!d->isVisible()) d->setWindowModality(Qt::ApplicationModal);
    d->show();
    d->raise();
    d->activateWindow();
}

void SessionController::askToSignIn(const QUrl &server, const QString &reason)
{
    if (m_ask) return m_ask(server.isEmpty() ? m_client->server() : server, reason);
    if (m_dialog) return popUp(m_dialog);
    m_dialog = new SignInDialog(m_client, m_store, m_browser, m_host->parent());
    m_dialog->setAttribute(Qt::WA_DeleteOnClose);
    m_dialog->setReason(reason);
    if (!m_lastUser.empty()) m_dialog->setUser(QString::fromStdString(m_lastUser));
    m_dialog->setServer(server.isEmpty() ? m_client->server() : server);
    connect(m_dialog, &SignInDialog::signedIn, this, &SessionController::signedIn);
    connect(m_dialog, &SignInDialog::tokenAccepted, this, &SessionController::tokenAccepted);
    popUp(m_dialog);
}

void SessionController::signOut()
{
    const QUrl server = m_client->server();
    const bool person = m_session && !m_session->shared;
    const auto finish = [this, server, person](const QUrl &also) {
        SavedSession::forget(*m_store, server.toEncoded().toStdString());
        if (!person) SavedSession::forgetShared(*m_store, server.toEncoded().toStdString());   // "Forget the token"; a person signing out leaves it
        emit forgotten();
        m_client->stopPolling();
        m_client->setServer(server, {});
        m_unsent.reset();
        m_ended = false;
        if (m_account) m_account->close();
        setSession(std::nullopt);
        if (fleet_client::SignIn::safeToOpen(also.toEncoded().toStdString(), server.toEncoded().toStdString())) m_browser(also);   // the company's own sign-out page
        askToSignIn(server);
    };
    if (!person) return finish({});
    m_client->request("DELETE", QStringLiteral("/admin/session"), {}, [self = QPointer(this), finish](int, const QJsonObject &body) {
        if (self) finish(QUrl(body.value(u"sign_out_url").toString()));
    });
}

// ---- who it is, and what that allows ----

void SessionController::setSession(const std::optional<Session> &session)
{
    m_session = session;
    if (session && !session->shared) m_lastUser = session->user;
    m_gate->setSession(session);
    emit changed();
}

QString SessionController::label() const
{
    if (m_ended || !m_session) return QStringLiteral("Not signed in");
    return person() ? QStringLiteral("%1 · %2").arg(QString::fromStdString(m_session->user), QString::fromStdString(m_session->role)) : QString::fromStdString(m_session->label());
}

AccountButton::AccountButton(SessionController *session, QtFleetClient *client, QWidget *parent) : QToolButton(parent), m_session(session), m_client(client)
{
    setPopupMode(QToolButton::InstantPopup);
    setToolButtonStyle(Qt::ToolButtonTextOnly);
    setFocusPolicy(Qt::StrongFocus);
    setStyleSheet(QStringLiteral("QToolButton { padding: 3px 18px 3px 8px; }"));   // room for the menu's arrow
    setMenu(new QMenu(this));
    connect(session, &SessionController::changed, this, &AccountButton::build);
    build();
}

void AccountButton::build()
{
    const auto &who = m_session->session();
    const bool person = m_session->person(), ended = m_session->ended();
    menu()->clear();
    setText(m_session->label());
    setAccessibleName(who && !ended ? QStringLiteral("Signed in: %1").arg(text()) : QStringLiteral("Account: not signed in"));
    setToolTip(who ? QString::fromStdString(who->label()) : QString());
    if (person && !ended) menu()->addAction(QStringLiteral("My account…"), m_session, &SessionController::showAccount);
    if (!person || ended) menu()->addAction(QStringLiteral("Sign in…"), m_session, [s = m_session] { s->askToSignIn(); });
    if (who || m_client->configured()) menu()->addAction(person ? QStringLiteral("Sign out") : QStringLiteral("Forget the token"), m_session, &SessionController::signOut);
}

void SessionController::showAccount()
{
    if (!m_session || m_session->shared) return askToSignIn();
    if (m_askAccount) return m_askAccount();
    if (m_account) return m_account->raise();
    m_account = new AccountDialog(m_client, *m_session, m_host->parent());
    m_account->setAttribute(Qt::WA_DeleteOnClose);
    connect(m_account, &AccountDialog::sessionReplaced, this, [this](const Session &s) { signedIn(m_client->server(), s); });
    connect(m_account, &AccountDialog::accountChanged, this, &SessionController::identify);
    connect(this, &SessionController::changed, m_account, [this] { if (m_session && !m_session->shared) m_account->setSession(*m_session); });
    m_host->place(m_account);
    m_account->show();
}

// A password an admin chose, or a second factor the owner requires: the server refuses everything else until it is done.
void SessionController::settleWhatIsOwed()
{
    if (!m_session || m_session->owes.empty() || m_askedOwed) return;
    m_askedOwed = true;   // once per sign-in: "Not now" is an answer
    if (m_askOwed) return m_askOwed(m_session->owes);
    if (m_session->owes == "password") {
        auto *d = new PasswordDialog(m_client, true, m_host->parent());
        d->setAttribute(Qt::WA_DeleteOnClose);
        connect(d, &PasswordDialog::renewed, this, [this](const Session &s) { signedIn(m_client->server(), s); });
        return popUp(d);
    }
    auto *d = new SecondFactorDialog(m_client, true, m_host->parent());
    d->setAttribute(Qt::WA_DeleteOnClose);
    connect(d, &SecondFactorDialog::turnedOn, this, [this] {
        identify();
        m_client->startPolling();
    });
    popUp(d);
}

// ---- when it ends ----

void SessionController::onEnded(const QString &why)
{
    m_ended = true;
    SavedSession::forget(*m_store, m_client->server().toEncoded().toStdString());
    emit changed();
    if (!QApplication::activeModalWidget() && !(m_busy && m_busy())) askToSignIn({}, why);   // never over something half filled in: the banner stays
}

void SessionController::rememberUnsent(const QString &what, std::function<void()> again) { m_unsent = Unsent{what, m_lastUser, std::move(again)}; }

void SessionController::offerUnsent()
{
    if (!m_unsent || !m_session || !m_session->owes.empty()) return;
    const Unsent u = *std::exchange(m_unsent, std::nullopt);
    if (u.user != m_session->user) return;   // someone else signed in: it was not theirs
    if (m_askUnsent) return m_askUnsent({QStringLiteral("Not done yet"), QStringLiteral("%1 was not sent, because your session had ended. Send it now?").arg(u.what), QStringLiteral("Send")}, u.again);
    auto *box = new QMessageBox(QMessageBox::Question, QStringLiteral("Not done yet"), QStringLiteral("%1 was not sent, because your session had ended. Send it now?").arg(u.what),
                                QMessageBox::Yes | QMessageBox::No, m_host->parent());
    box->setAttribute(Qt::WA_DeleteOnClose);
    connect(box, &QMessageBox::finished, this, [again = u.again](int r) { if (r == QMessageBox::Yes) again(); });
    m_host->place(box);
    box->open();
}

} // namespace updraft::fleet_ui
