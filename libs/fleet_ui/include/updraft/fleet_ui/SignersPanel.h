#pragma once
#include "updraft/fleet_ui/SigningDesk.h"
#include "updraft/fleet_ui/SigningDialogs.h"

#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QWidget>

#include <functional>
#include <optional>

namespace updraft::fleet_ui {

// "Signing" on the Accounts page: the people and services that may sign, how long their certificates last, and the requests that wait. Every
// change is a new trust file, so each one asks for the root's key.
class UPDRAFT_FLEET_UI_EXPORT SignersPanel : public QWidget {
    Q_OBJECT
public:
    explicit SignersPanel(SigningDesk *desk, QWidget *parent = nullptr);

    QTableWidget *people() const { return m_people; }
    QTableWidget *services() const { return m_services; }
    QTableWidget *waiting() const { return m_waiting; }
    QPushButton *renewButton() const { return m_renew; }
    QPushButton *grantButton() const { return m_grant; }
    QPushButton *removeButton() const { return m_remove; }
    QPushButton *rightsButton() const { return m_rights; }
    QPushButton *dropButton() const { return m_drop; }
    QPushButton *revokeButton() const { return m_revoke; }
    QPushButton *replaceServerButton() const { return m_replaceServer; }
    QComboBox *modeBox() const { return m_mode; }
    QLabel *result() const { return m_result; }
    QLabel *serverLabel() const { return m_server; }
    void say(const QString &text, ui_style::Tone tone);

    void grant(const certs::Renewal &request, const AccountRightsDialog &as);   // after a person compared the fingerprint
    static QString stateOf(const Account &a, base::TimePoint now);              // "", "Ends in 12 days", "Ended", "Two certificates"

    // Tests answer in place of the dialogs: the root's key, or "" when it was called off.
    std::function<std::string(const RootKeyDialog::Text &)> askRoot;
    std::function<QString(const QString &title, const QString &label, const QString &suggestion)> askText;
    std::function<QString(bool save)> askFile;

private:
    using Row = QTableWidget;
    Row *table(const QString &name, const QStringList &columns, int stretch);
    void show();
    void fill(Row *t, Account::Kind kind);
    void fillWaiting();
    void fillMode();
    void showServer();
    void selectionChanged(Row *from);
    std::optional<Account> selected() const;
    std::optional<certs::Renewal> request() const;
    void change(const RootKeyDialog::Text &text, SigningDesk::Edit edit, const QString &done);
    void renewAll();
    void askGrant();
    void askRights();
    void askDrop();
    void askRevoke();
    void askMode();
    void askReplaceServer();
    void saveRound();
    void openAnswer();

    SigningDesk *m_desk;
    Row *m_waiting, *m_people, *m_services;
    QLabel *m_waitingTitle, *m_server, *m_result;
    QPushButton *m_renew, *m_grant, *m_remove, *m_rights, *m_drop, *m_revoke, *m_replaceServer, *m_more;
    QComboBox *m_mode;
};

} // namespace updraft::fleet_ui
