#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/keys/KnownFleet.h"

#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QWidget>
#include <functional>

namespace updraft::fleet_ui {

// "Fleet" in Settings: the root certificate a person chose for this computer, and the accounts in the newest trust file it signed. The file may
// come from the fleet server, because only the root's signature counts; the root never does.
class UPDRAFT_FLEET_UI_EXPORT TrustPanel : public QWidget {
    Q_OBJECT
public:
    explicit TrustPanel(QtFleetClient *client, QWidget *parent = nullptr);
    const Trust &trust() const { return m_trust; }   // without a file in it until there is a root and the server has one
    void refresh();                                  // what is known on this computer may have changed

    static QString mayText(const Account &a);        // "policy, release, every command", "install, run-script"

    QTableWidget *table() const { return m_table; }
    QPushButton *chooseButton() const { return m_choose; }
    QLabel *status() const { return m_status; }
    QLabel *note() const { return m_note; }
    // Tests answer in place of the dialogs.
    std::function<QString()> chooseFile;
    std::function<bool(const QString &title, const QString &question, const QString &yes)> confirm;

signals:
    void changed();      // another root or trust file
    void keySwitched();  // this person's new key has its certificate and signs from now on

private:
    void ask();          // the server, for a newer trust file
    void choose();
    void show();
    void switchToNewKey();
    void fitTable();
    void say(const QString &problem);

    QtFleetClient *m_client;
    Trust m_trust;
    std::string m_seen;   // Trust::seenAs() of what the server sent last
    QTableWidget *m_table;
    QPushButton *m_choose;
    QLabel *m_status, *m_note;
};

} // namespace updraft::fleet_ui
