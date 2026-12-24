#pragma once
#include "updraft/fleet_client/Session.h"
#include "updraft/fleet_ui/AccountDialogs.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/fleet_ui/RoleGate.h"
#include "updraft/fleet_ui/SignInDialog.h"
#include "updraft/secret_store/SecretStore.h"

#include <QPointer>
#include <QToolButton>
#include <QUrl>
#include <functional>
#include <memory>
#include <optional>

class QSettings;

namespace updraft::fleet_ui {

// Who is signed in to the console: the sign-in dialog, the button in the header with its menu, what is remembered, and
// what happens when a session ends (it asks again; the pages keep what they show, and nothing is sent twice by itself).
class UPDRAFT_FLEET_UI_EXPORT SessionController : public QObject {
    Q_OBJECT
public:
    SessionController(QtFleetClient *client, QWidget *window);
    ~SessionController() override;

    // Where the token is kept; not owned. Until one is given it stays in memory.
    void setStore(secret_store::SecretStore *store);
    void setLastUser(const std::string &user) { m_lastUser = user; }   // offered at the next sign-in; the name only
    const std::string &lastUser() const { return m_lastUser; }
    void setBrowser(std::function<bool(const QUrl &)> open) { m_browser = std::move(open); }   // the suites open none

    bool resume(const QUrl &server);                  // with what was kept; false when there is nothing
    void useSharedToken(const QUrl &server, const QByteArray &token);   // connected with it
    void askToSignIn(const QUrl &server = {}, const QString &reason = {});
    void signOut();
    void showAccount();

    const std::optional<fleet_client::Session> &session() const { return m_session; }   // nullopt: not known (yet)
    bool ended() const { return m_ended; }            // a session was refused and nobody has signed in since
    RoleGate *gate() const { return m_gate; }
    QToolButton *button() const { return m_button; }  // for the header
    SignInDialog *dialog() const { return m_dialog; }
    AccountDialog *accountDialog() const { return m_account; }

    // Something the ended session refused. After the same person signs in again, they are asked whether to do it now.
    void rememberUnsent(const QString &what, std::function<void()> again);

    // The console used to keep the shared token in its settings file: into the store, and out of the file once it is there.
    // Without a lasting store it stays there, for the server it belongs to and no other.
    static void moveOutOfSettings(QSettings &settings, secret_store::SecretStore &store);
    static QString leftInSettings(const QSettings &settings, const QUrl &server);   // that token, "" for any other server
    // The address to start with next time. A token left in the file goes unless it is the one in use, on the same server.
    static void rememberServer(QSettings &settings, const QUrl &server, const std::string &tokenInUse);

signals:
    void changed();                                   // who is signed in, or the role
    void serverChosen(const QUrl &server);            // to remember the address; never carries a token
    void tokenAccepted(const QUrl &server, const QByteArray &token);   // the shared one, typed in and tried
    void connected(const QUrl &server);               // start asking the server for its lists
    void forgotten();                                 // signed out: nothing about it is to be kept anywhere

protected:
    bool eventFilter(QObject *o, QEvent *e) override;   // the person's own input is what keeps a session alive

private:
    void adopt(const QUrl &server, const fleet_client::Session &session);
    void identify();
    void settleWhatIsOwed();
    void setSession(const std::optional<fleet_client::Session> &session);
    void onEnded(const QString &why);
    void offerUnsent();
    void buildMenu();
    static void popUp(QDialog *d);                    // in a window of its own
    static bool openInBrowser(const QUrl &url);

    struct Unsent { QString what; std::string user; std::function<void()> again; };
    QtFleetClient *m_client;
    QWidget *m_window;
    secret_store::MemoryStore m_memory;
    secret_store::SecretStore *m_store = &m_memory;
    std::function<bool(const QUrl &)> m_browser;
    RoleGate *m_gate;
    QToolButton *m_button;
    QPointer<SignInDialog> m_dialog;
    QPointer<AccountDialog> m_account;
    std::optional<fleet_client::Session> m_session;
    std::string m_lastUser;
    bool m_ended = false, m_askedOwed = false;
    std::optional<Unsent> m_unsent;
};

} // namespace updraft::fleet_ui
