#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/QtFleetClient.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QWidget>
#include <map>

namespace updraft::fleet_ui {

// A new account: the admin chooses a first password and hands it over; it must be changed at the first sign-in.
class UPDRAFT_FLEET_UI_EXPORT NewAccountDialog : public QDialog {
    Q_OBJECT
public:
    explicit NewAccountDialog(QtFleetClient *client, QWidget *parent = nullptr);
    QLineEdit *userEdit() const { return m_user; }
    QLineEdit *nameEdit() const { return m_name; }
    QLineEdit *passwordEdit() const { return m_password; }
    QComboBox *roleBox() const { return m_role; }
    QPushButton *okButton() const { return m_ok; }
    QLabel *problem() const { return m_problem; }

private:
    void create();
    QtFleetClient *m_client;
    QLineEdit *m_user, *m_name, *m_password;
    QComboBox *m_role;
    QPushButton *m_ok;
    QLabel *m_problem;
};

// Accounts and how people may sign in, for admins. It asks the server itself, when shown and after every change.
class UPDRAFT_FLEET_UI_EXPORT AccountsPage : public QWidget {
    Q_OBJECT
public:
    explicit AccountsPage(QtFleetClient *client, QWidget *parent = nullptr);
    void setActive(bool on);   // an admin is looking at it
    void reload();

    QTableWidget *table() const { return m_table; }
    QPushButton *addButton() const { return m_add; }
    QPushButton *enableButton() const { return m_enable; }
    QComboBox *roleBox() const { return m_role; }
    QLabel *result() const { return m_result; }
    QCheckBox *setting(const QString &name) const { return m_settings.at(name); }

private:
    enum Col { User, Name, Role, State, Factor, LastSignIn, ColCount };
    QWidget *signInCard();
    void showAccounts(const QJsonArray &accounts);
    void showSettings(const QJsonObject &s);
    void selectionChanged();
    QJsonObject selected() const;
    void change(const QByteArray &method, const QString &path, const QJsonObject &body, const QString &done);
    void resetPassword();
    void showSessions();
    void link();
    void askFirst(const QString &title, const QString &question, std::function<void()> yes);

    QtFleetClient *m_client;
    QTableWidget *m_table;
    QPushButton *m_add, *m_enable, *m_reset, *m_resetFactor, *m_sessions, *m_link;
    QComboBox *m_role;
    QLabel *m_result, *m_sso;
    QJsonArray m_accounts;
    std::map<QString, QCheckBox *> m_settings;
    QString m_keepSelected;
};

} // namespace updraft::fleet_ui
