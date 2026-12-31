// +--------------------------------------------------------------------------------------------------+
// | File:        SessionController.h                                                                 |
// | Description: Who is signed in to the console: asking for it, what is remembered, and what        |
// |              happens when a session ends (it asks again; the pages keep what they show, and      |
// |              nothing is sent twice by itself).                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_client/Session.h"
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/RoleGate.h"
#include "updraft/fleet_forms/SureQuestion.h"
#include "updraft/secret_store/MemoryStore.h"
#include "updraft/secret_store/SecretStore.h"

#include <QUrl>

#include <functional>
#include <memory>
#include <optional>

namespace updraft::fleet_ui
{

// Who is signed in to the console: asking for it, what is remembered, and
// what happens when a session ends (it asks again; the pages keep what they show, and nothing is sent twice by itself).
class UPDRAFT_FLEET_FORMS_EXPORT SessionController : public QObject
{
    Q_OBJECT
public:
    explicit SessionController(QtFleetClient* client, QObject* parent = nullptr);
    ~SessionController() override;

    // Where the token is kept; not owned. Until one is given it stays in memory.
    void setStore(secret_store::SecretStore* store);

    void setLastUser(const std::string& user) { m_lastUser = user; } // offered at the next sign-in; the name only

    const std::string& lastUser() const { return m_lastUser; }

    void setBrowser(std::function<bool(const QUrl&)> open) { m_browser = std::move(open); } // the suites open none

    // How the window asks somebody to sign in; it answers with signedIn().
    using Ask = std::function<void(const QUrl& server, const QString& reason)>;

    void setAsk(Ask ask) { m_ask = std::move(ask); }

    // The same for My account, and for what somebody owes before going on ("password", "two-factor").
    void setAskAccount(std::function<void()> show) { m_askAccount = std::move(show); }

    void setAskOwed(std::function<void(const std::string& owes)> ask) { m_askOwed = std::move(ask); }

    // How a person is asked whether to do now what the ended session refused. Without it nothing is sent.
    void setAskUnsent(SureQuestion::Ask ask) { m_askUnsent = std::move(ask); }

    // Whether something half filled in is open: then an ended session does not put its own question over it.
    void setBusy(std::function<bool()> busy) { m_busy = std::move(busy); }

    void identify(); // asks the server again who this is

    secret_store::SecretStore* store() const { return m_store; }

    const std::function<bool(const QUrl&)>& browser() const { return m_browser; }

    bool resume(const QUrl& server); // with what was kept; false when there is nothing
    void askToSignIn(const QUrl& server = {}, const QString& reason = {});
    void goTo(const QUrl& server);   // from the one in use to this one: with its kept sign-in, else it asks
    void forget(const QUrl& server); // its kept sign-in, on this computer
    void signedIn(const QUrl& server, const fleet_client::Session& session);
    void signOut();
    void showAccount();

    const std::optional<fleet_client::Session>& session() const { return m_session; } // nullopt: not known (yet)

    bool ended() const { return m_ended; } // a session was refused and nobody has signed in since

    RoleGate* gate() const { return m_gate; }

    bool person() const { return m_session.has_value(); } // it is known who is signed in

    QString label() const; // "alice · operator", "Not signed in"

    // Something the ended session refused. After the same person signs in again, they are asked whether to do it now.
    void rememberUnsent(const QString& what, std::function<void()> again);

signals:
    void changed();                        // who is signed in, or the role
    void serverChosen(const QUrl& server); // to remember the address; never carries a token
    void connected(const QUrl& server);    // start asking the server for its lists
    void forgotten();                      // signed out: nothing about it is to be kept anywhere

protected:
    bool eventFilter(QObject* o, QEvent* e) override; // the person's own input is what keeps a session alive

private:
    void leave(); // the server in use
    void settleWhatIsOwed();
    void setSession(const std::optional<fleet_client::Session>& session);
    void onEnded(const QString& why);
    void offerUnsent();
    static bool openInBrowser(const QUrl& url);

    struct Unsent
    {
        QString what;
        std::string user;
        std::function<void()> again;
    };

    QtFleetClient* m_client;
    secret_store::MemoryStore m_memory;
    secret_store::SecretStore* m_store = &m_memory;
    std::function<bool(const QUrl&)> m_browser;
    RoleGate* m_gate;
    Ask m_ask;
    std::function<void()> m_askAccount;
    SureQuestion::Ask m_askUnsent;
    std::function<bool()> m_busy;
    std::function<void(const std::string&)> m_askOwed;
    std::optional<fleet_client::Session> m_session;
    std::string m_lastUser;
    bool m_ended = false;
    bool m_askedOwed = false;
    std::optional<Unsent> m_unsent;
};

} // namespace updraft::fleet_ui
