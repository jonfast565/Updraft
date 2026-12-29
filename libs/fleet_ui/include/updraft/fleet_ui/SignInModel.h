// +--------------------------------------------------------------------------------------------------+
// | File:        SignInModel.h                                                                       |
// | Description: Signing in, without a window: which step it is at, what the server offers, and what |
// |              went wrong.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_client/SignIn.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/secret_store/SecretStore.h"

#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <memory>

namespace updraft::fleet_ui
{

// Signing in, without a window: which step it is at, what the server offers, and what went wrong. Passwords, codes and
// tokens come in with the call that uses them and are not kept here.
class UPDRAFT_FLEET_UI_EXPORT SignInModel : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by the console")
    Q_PROPERTY(int step READ step NOTIFY changed FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)
    Q_PROPERTY(QString reason READ reason NOTIFY changed FINAL)        // why it asks: "Your session has ended. ..."
    Q_PROPERTY(QString company READ company NOTIFY changed FINAL)      // "" = no company sign-in
    Q_PROPERTY(bool companyOnly READ companyOnly NOTIFY changed FINAL) // a password is for local admins
    Q_PROPERTY(bool forgets READ forgets NOTIFY changed FINAL)         // no keyring to keep the sign-in in
    Q_PROPERTY(QStringList servers READ servers NOTIFY changed FINAL)  // used before
    Q_PROPERTY(QString server READ server NOTIFY changed FINAL)        // to start with
    Q_PROPERTY(QString user READ user NOTIFY changed FINAL)
    Q_PROPERTY(bool here READ here NOTIFY changed FINAL) // it goes to a server on this computer: no address asked
    Q_PROPERTY(bool hereRuns READ hereRuns NOTIFY changed FINAL) // there is one, so nobody needs to set one up
public:
    enum Step
    {
        Form,
        Code,
        Browser,
        Token
    };
    Q_ENUM(Step)
    using Open = std::function<bool(const QUrl&)>;
    using Find = std::function<QStringList()>;
    SignInModel(QtFleetClient* client, secret_store::SecretStore* store, Open browser, QObject* parent = nullptr);
    ~SignInModel() override;

    void begin(const QUrl& server, const QString& user, const QString& reason, secret_store::SecretStore* store,
               Open browser); // and asks for a window

    static void setFind(Find find); // the servers that run on this computer; none until it is set
    static void useSystem();        // finds the real ones: for main() only

    int step() const { return m_step; }

    bool busy() const { return m_busy; }

    QString problem() const { return m_problem; }

    QString reason() const { return m_reason; }

    QString company() const { return QString::fromStdString(m_options.ssoName); }

    bool companyOnly() const { return m_options.ssoOnly; }

    bool forgets() const { return !m_store->persistent(); }

    static QUrl address(const QString& typed);
    QStringList servers() const;

    QString server() const { return m_server; }

    QString user() const { return m_user; }

    bool here() const { return !m_elsewhere && isHere(m_server); }

    bool hereRuns() const { return !m_here.isEmpty(); }

    Q_INVOKABLE void useAnother(); // the person wants to give an address

    Q_INVOKABLE void lookAt(const QString& server); // which ways in it has
    Q_INVOKABLE void withPassword(const QString& server, const QString& user, const QString& password);
    Q_INVOKABLE void withCode(const QString& code);
    Q_INVOKABLE void withCompany(const QString& server);
    Q_INVOKABLE void askForToken(const QString& server);
    Q_INVOKABLE void withToken(const QString& server, const QString& token); // "" = the one last used with this server
    Q_INVOKABLE void back();  // to the form; stops waiting for the browser
    Q_INVOKABLE void close(); // nobody waits any more, and a late answer is nobody's

signals:
    void changed();
    void stepChanged();
    void serverChanged(); // another one to start with
    void wanted();        // begin() was called: show it
    void finished();      // signed in: put it away
    void signedIn(const QUrl& server, const updraft::fleet_client::Session& session);
    void tokenAccepted(const QUrl& server, const QByteArray& token);

private:
    using Answer = fleet_client::SignIn::Answer;
    bool use(const QString& server);
    bool isHere(const QString& server) const;
    void leaveOut(const QString& server); // it is not there after all
    void offer(const fleet_client::SignIn::Options& o);
    void answered(const Answer& a);
    void go(Step s);
    void say(const QString& problem);
    void setBusy(bool busy);
    std::function<void(const Answer&)> mine(void (SignInModel::*then)(const Answer&)); // dropped once closed
    void tokenAnswered(const Answer& a);

    QtFleetClient* m_client;
    secret_store::SecretStore* m_store;
    Open m_browser;
    std::unique_ptr<fleet_client::SignIn> m_approving;
    fleet_client::SignIn::Options m_options;
    Step m_step = Form;
    bool m_busy = false;
    int m_round = 0; // which opening of it an answer belongs to
    QString m_problem;
    QString m_reason;
    QString m_server;
    QStringList m_here; // servers that run on this computer
    bool m_elsewhere = false;
    static Find s_find;
    QString m_user;
    std::string m_challenge;
};

} // namespace updraft::fleet_ui
