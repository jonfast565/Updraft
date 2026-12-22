#pragma once
#include "updraft/fleet_client/SignIn.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/QtFleetClient.h"

#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <functional>
#include <memory>

namespace updraft::fleet_ui {

// Signing in: the server, a user name and a password, then a code when the account has a second factor; or the company's
// page in the system browser, with a waiting state that can be cancelled. Never a web page inside this window.
class UPDRAFT_FLEET_UI_EXPORT SignInDialog : public QDialog {
    Q_OBJECT
public:
    enum Step { Form, Code, Browser };
    // `browser` opens an address; the suites pass their own.
    SignInDialog(QtFleetClient *client, secret_store::SecretStore *store, std::function<bool(const QUrl &)> browser, QWidget *parent = nullptr);
    ~SignInDialog() override;

    void setServer(const QUrl &url);
    void setReason(const QString &text);   // why it asks: "Your session has ended. ..."
    void setUser(const QString &user) { m_user->setText(user); }

    Step step() const { return Step(m_steps->currentIndex()); }
    QLineEdit *serverEdit() const { return m_server; }
    QLineEdit *userEdit() const { return m_user; }
    QLineEdit *passwordEdit() const { return m_password; }
    QLineEdit *codeEdit() const { return m_code; }
    QPushButton *signInButton() const { return m_signIn; }
    QPushButton *codeButton() const { return m_codeOk; }
    QPushButton *companyButton() const { return m_company; }
    QPushButton *cancelWaitButton() const { return m_stopWaiting; }
    QLabel *problem() const { return m_problem; }

signals:
    void signedIn(const QUrl &server, const updraft::fleet_client::Session &session);

protected:
    void done(int result) override;

private:
    QWidget *formStep();
    QWidget *codeStep();
    QWidget *browserStep();
    bool useServer();
    void lookAtServer();
    void showOptions(const fleet_client::SignIn::Options &o);
    void trySignIn();
    void tryCode();
    void tryCompany();
    void answered(const fleet_client::SignIn::Answer &a);
    void go(Step s);
    void showProblem(const QString &text);
    void setBusy(bool busy);

    secret_store::SecretStore *m_store;
    std::function<bool(const QUrl &)> m_browser;
    std::unique_ptr<fleet_client::SignIn> m_signing;
    fleet_client::SignIn::Options m_options;
    QStackedWidget *m_steps;
    QLineEdit *m_server, *m_user, *m_password, *m_code;
    QPushButton *m_signIn, *m_codeOk, *m_company, *m_stopWaiting;
    QLabel *m_reason, *m_problem, *m_or, *m_waiting, *m_storeNote;
    std::string m_challenge;
};

} // namespace updraft::fleet_ui
