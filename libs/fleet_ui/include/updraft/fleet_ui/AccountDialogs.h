#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/QtFleetClient.h"

#include <QCheckBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QTableWidget>

namespace updraft::fleet_ui {

// A new password for one's own account. It ends every session; the server's answer holds the new one.
class UPDRAFT_FLEET_UI_EXPORT PasswordDialog : public QDialog {
    Q_OBJECT
public:
    // `mustChange`: an admin chose the current one, and nothing else works until it is changed.
    PasswordDialog(QtFleetClient *client, bool mustChange, QWidget *parent = nullptr);
    QLineEdit *currentEdit() const { return m_current; }
    QLineEdit *newEdit() const { return m_new; }
    QLineEdit *againEdit() const { return m_again; }
    QPushButton *okButton() const { return m_ok; }
    QLabel *problem() const { return m_problem; }

signals:
    void renewed(const updraft::fleet_client::Session &session);

private:
    void change();
    QtFleetClient *m_client;
    QLineEdit *m_current, *m_new, *m_again;
    QPushButton *m_ok;
    QLabel *m_problem;
};

// Setting up the second factor: the password again, the key to type into an authenticator app (or a link to copy), a first
// code, then the recovery codes, shown this once.
class UPDRAFT_FLEET_UI_EXPORT SecondFactorDialog : public QDialog {
    Q_OBJECT
public:
    enum Step { Password, Key, Recovery };
    SecondFactorDialog(QtFleetClient *client, bool required, QWidget *parent = nullptr);
    Step step() const { return Step(m_steps->currentIndex()); }
    void showRecoveryCodes(const QJsonArray &codes);   // also for a fresh set later
    QLineEdit *passwordEdit() const { return m_password; }
    QLineEdit *keyEdit() const { return m_key; }
    QLineEdit *codeEdit() const { return m_code; }
    QPushButton *nextButton() const { return m_next; }
    QPlainTextEdit *codes() const { return m_codes; }
    QCheckBox *savedBox() const { return m_saved; }
    QLabel *problem() const { return m_problem; }

signals:
    void turnedOn();

private:
    void next();
    void begin();
    void confirm();
    void go(Step s);
    void refused(int status, const QJsonObject &body);
    QtFleetClient *m_client;
    QStackedWidget *m_steps;
    QLineEdit *m_password, *m_key, *m_code;
    QPlainTextEdit *m_codes;
    QCheckBox *m_saved;
    QPushButton *m_next, *m_cancel;
    QLabel *m_problem;
    QString m_link;
};

// Asks for the password, and a code when `withCode`, before a change to one's own account.
class UPDRAFT_FLEET_UI_EXPORT ConfirmDialog : public QDialog {
    Q_OBJECT
public:
    ConfirmDialog(const QString &title, const QString &text, const QString &action, bool withCode, QWidget *parent = nullptr);
    QLineEdit *passwordEdit() const { return m_password; }
    QLineEdit *codeEdit() const { return m_code; }
    QPushButton *okButton() const { return m_ok; }
    void showProblem(const QString &text);

signals:
    void confirmed(const QString &password, const QString &code);

private:
    QLineEdit *m_password, *m_code;
    QPushButton *m_ok;
    QLabel *m_problem;
};

// The sessions of an account, each of which can be ended.
class UPDRAFT_FLEET_UI_EXPORT SessionsTable : public QWidget {
    Q_OBJECT
public:
    SessionsTable(QtFleetClient *client, const QString &path, const QString &endPath, QWidget *parent = nullptr);   // the list; where to DELETE <id>
    void reload();
    QTableWidget *table() const { return m_table; }
    QPushButton *endButton() const { return m_end; }

private:
    QtFleetClient *m_client;
    QString m_path, m_endPath;
    QTableWidget *m_table;
    QPushButton *m_end;
};

// "My account": who is signed in and how, the password, the second factor, the sessions, the key fingerprint.
class UPDRAFT_FLEET_UI_EXPORT AccountDialog : public QDialog {
    Q_OBJECT
public:
    AccountDialog(QtFleetClient *client, const fleet_client::Session &session, QWidget *parent = nullptr);
    void setSession(const fleet_client::Session &session);
    QLabel *who() const { return m_who; }
    QPushButton *passwordButton() const { return m_password; }
    QPushButton *factorButton() const { return m_factor; }
    QPushButton *codesButton() const { return m_codes; }
    QLineEdit *keyEdit() const { return m_key; }
    SessionsTable *sessions() const { return m_sessions; }

signals:
    void sessionReplaced(const updraft::fleet_client::Session &session);   // a change that ended the old one
    void accountChanged();                                                  // ask the server again who this is

private:
    void changePassword();
    void changeFactor();
    void newCodes();
    void saveKey();
    void fingerprintFromFile();
    void say(const QString &text, bool good);
    QtFleetClient *m_client;
    fleet_client::Session m_session;
    QLabel *m_who, *m_result;
    QPushButton *m_password, *m_factor, *m_codes, *m_saveKey;
    QLineEdit *m_key;
    SessionsTable *m_sessions;
};

} // namespace updraft::fleet_ui
