#include "updraft/fleet_ui/SessionController.h"

#include "updraft/fleet_ui/KnownServers.h"

#include "updraft/fleet_client/SavedSession.h"

#include <QApplication>
#include <QDesktopServices>
#include <QEvent>
#include <QPointer>
#include <QSettings>

namespace updraft::fleet_ui
{

using fleet_client::SavedSession;
using fleet_client::Session;

SessionController::SessionController(QtFleetClient* client, QObject* parent)
    : QObject(parent),
      m_client(client),
      m_browser(openInBrowser),
      m_gate(new RoleGate(this))
{
    connect(m_client, &QtFleetClient::sessionEnded, this, &SessionController::onEnded);
    qApp->installEventFilter(this);
    setSession(std::nullopt);
}

bool SessionController::eventFilter(QObject* o, QEvent* e)
{
    if (e->type() == QEvent::KeyPress || e->type() == QEvent::MouseButtonPress || e->type() == QEvent::Wheel)
    {
        m_client->noteActivity();
    }

    return QObject::eventFilter(o, e);
}

SessionController::~SessionController() = default;

void SessionController::setStore(secret_store::SecretStore* store)
{
    m_store = store ? store : &m_memory;
}

bool SessionController::openInBrowser(const QUrl& url)
{
    return QDesktopServices::openUrl(url);
}

void SessionController::moveOutOfSettings(QSettings& settings, secret_store::SecretStore& store)
{
    const std::string token = settings.value("token").toString().toStdString();
    const std::string server = settings.value("server").toString().toStdString();

    if (token.empty())
    {
        return settings.remove("token");
    }

    // without a lasting store it stays where it was: moving it to memory would lose it
    if (store.persistent() && SavedSession::keep(store, server, token))
    {
        settings.remove("token");
    }
}

QString SessionController::leftInSettings(const QSettings& settings, const QUrl& server)
{
    const std::string saved = SavedSession::origin(settings.value("server").toString().toStdString());

    return !saved.empty() && saved == SavedSession::origin(server.toEncoded().toStdString())
               ? settings.value("token").toString()
               : QString();
}

void SessionController::rememberServer(QSettings& settings, const QUrl& server, const std::string& tokenInUse)
{
    if (leftInSettings(settings, server).toStdString() != tokenInUse)
    {
        settings.remove("token");
    }

    settings.setValue("server", server.toString());
}

void SessionController::signedIn(const QUrl& server, const Session& session)
{
    const bool moves = m_client->configured() && !KnownServers::same(server, m_client->server());

    const QString why = m_client->setSession(server, session);
    if (!why.isEmpty())
    {
        return;
    }

    if (moves)
    {
        leave();
    }

    m_ended = false;
    m_askedOwed = false;
    SavedSession::keep(*m_store, server.toEncoded().toStdString(), session.token);
    setSession(session);
    emit serverChosen(server);
    emit connected(server);
    settleWhatIsOwed();
    offerUnsent();
}

bool SessionController::resume(const QUrl& server)
{
    const auto token = SavedSession::token(*m_store, server.toEncoded().toStdString());

    if (!token)
    {
        return false;
    }

    Session session;
    session.token = *token;

    if (!m_client->setSession(server, session).isEmpty())
    {
        return false;
    }

    emit connected(server);
    identify();
    return true;
}

void SessionController::useSharedToken(const QUrl& server, const QByteArray& token)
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

    auto done = [this, self = QPointer(this), token](int status, const QJsonObject& body)
    {
        if (!self || token != m_client->token())
        {
            return;
        }

        if (status != 200 && status != 404)
        {
            return;
        }

        Session session = QtFleetClient::sessionOf(body);
        session.token = token;

        if (status == 404)
        {
            session.shared = true;
            session.role = "admin";
        }

        if (session.shared)
        {
            m_client->setServer(m_client->server(),
                                QByteArray::fromStdString(token)); // a refusal is about the token then, not a session
            SavedSession::keepShared(*m_store, m_client->server().toEncoded().toStdString(), token);
        }
        else if (session.renewIn)
        {
            m_client->setSession(m_client->server(), session);
        }

        setSession(session);
        settleWhatIsOwed();
    };

    m_client->request("GET", QStringLiteral("/admin/session"), {}, std::move(done));
}

void SessionController::askToSignIn(const QUrl& server, const QString& reason)
{
    if (m_ask)
    {
        m_ask(server.isEmpty() ? m_client->server() : server, reason);
    }
}

void SessionController::goTo(const QUrl& server)
{
    const bool kept = SavedSession::token(*m_store, server.toEncoded().toStdString()).has_value();
    if (!kept || (m_session && !m_ended && KnownServers::same(server, m_client->server())))
    {
        return askToSignIn(server);
    }

    leave();

    if (resume(server))
    {
        emit serverChosen(server);
    }
}

// Nothing of the other fleet may stay on the pages, and nothing that was meant for it is sent.
void SessionController::leave()
{
    emit forgotten();
    m_client->stopPolling();
    m_unsent.reset();
    m_ended = false;
    m_askedOwed = false;
    setSession(std::nullopt);
}

void SessionController::forget(const QUrl& server)
{
    SavedSession::forget(*m_store, server.toEncoded().toStdString());
}

void SessionController::signOut()
{
    const QUrl server = m_client->server();
    const bool person = m_session && !m_session->shared;

    const auto finish = [this, server, person](const QUrl& also)
    {
        SavedSession::forget(*m_store, server.toEncoded().toStdString());

        if (!person)
        {
            SavedSession::forgetShared(
                *m_store, server.toEncoded().toStdString()); // "Forget the token"; a person signing out leaves it
        }

        emit forgotten();
        m_client->stopPolling();
        m_client->setServer(server, {});
        m_unsent.reset();
        m_ended = false;
        setSession(std::nullopt);

        if (fleet_client::SignIn::safeToOpen(also.toEncoded().toStdString(), server.toEncoded().toStdString()))
        {
            m_browser(also); // the company's own sign-out page
        }

        askToSignIn(server);
    };

    if (!person)
    {
        return finish({});
    }

    auto done = [self = QPointer(this), finish](int, const QJsonObject& body)
    {
        if (self)
        {
            finish(QUrl(body.value(u"sign_out_url").toString()));
        }
    };

    m_client->request("DELETE", QStringLiteral("/admin/session"), {}, std::move(done));
}

void SessionController::setSession(const std::optional<Session>& session)
{
    m_session = session;

    if (session && !session->shared)
    {
        m_lastUser = session->user;
    }

    m_gate->setSession(session);
    emit changed();
}

QString SessionController::label() const
{
    if (m_ended || !m_session)
    {
        return QStringLiteral("Not signed in");
    }

    return person() ? QStringLiteral("%1 · %2").arg(QString::fromStdString(m_session->user),
                                                    QString::fromStdString(m_session->role))
                    : QString::fromStdString(m_session->label());
}

void SessionController::showAccount()
{
    if (!m_session || m_session->shared)
    {
        return askToSignIn();
    }

    if (m_askAccount)
    {
        m_askAccount();
    }
}

// A password an admin chose, or a second factor the owner requires: the server refuses everything else until it is
// done.
void SessionController::settleWhatIsOwed()
{
    if (!m_session || m_session->owes.empty() || m_askedOwed)
    {
        return;
    }

    m_askedOwed = true; // once per sign-in: "Not now" is an answer

    if (m_askOwed)
    {
        m_askOwed(m_session->owes);
    }
}

void SessionController::onEnded(const QString& why)
{
    m_ended = true;
    SavedSession::forget(*m_store, m_client->server().toEncoded().toStdString());
    emit changed();

    if (!QApplication::activeModalWidget() && !(m_busy && m_busy()))
    {
        askToSignIn({}, why); // never over something half filled in: the banner stays
    }
}

void SessionController::rememberUnsent(const QString& what, std::function<void()> again)
{
    m_unsent = Unsent
    {
        what,
        m_lastUser,
        std::move(again)
    };
}

void SessionController::offerUnsent()
{
    if (!m_unsent || !m_session || !m_session->owes.empty())
    {
        return;
    }

    const Unsent unsent = *std::exchange(m_unsent, std::nullopt);

    if (unsent.user != m_session->user)
    {
        return; // someone else signed in: it was not theirs
    }

    if (!m_askUnsent)
    {
        return;
    }

    m_askUnsent(
    {
        QStringLiteral("Not done yet"),
        QStringLiteral("%1 was not sent, because your session had ended. Send it now?").arg(unsent.what),
        QStringLiteral("Send")
    },
                unsent.again);
}

} // namespace updraft::fleet_ui
