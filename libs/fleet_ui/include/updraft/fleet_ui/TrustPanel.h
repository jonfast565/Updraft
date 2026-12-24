#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/FleetTrust.h"

#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QWidget>
#include <functional>

namespace updraft::fleet_ui {

// "Fleet" in Settings: the root certificate a person chose for this computer, and the accounts in the newest trust file it signed.
class UPDRAFT_FLEET_UI_EXPORT TrustPanel : public QWidget {
    Q_OBJECT
public:
    explicit TrustPanel(FleetTrust *fleet, QWidget *parent = nullptr);
    static QString mayText(const Account &a);        // "policy, release, every command", "install, run-script"

    QTableWidget *table() const { return m_table; }
    QPushButton *chooseButton() const { return m_choose; }
    QLabel *status() const { return m_status; }
    QLabel *note() const { return m_note; }
    // Tests answer in place of the dialogs.
    std::function<QString()> chooseFile;
    std::function<bool(const QString &title, const QString &question, const QString &yes)> confirm;

private:
    void choose();
    void show();
    void fitTable();
    void say(const QString &problem);
    const Trust &trust() const { return m_fleet->trust(); }

    FleetTrust *m_fleet;
    QTableWidget *m_table;
    QPushButton *m_choose;
    QLabel *m_status, *m_note;
};

} // namespace updraft::fleet_ui
