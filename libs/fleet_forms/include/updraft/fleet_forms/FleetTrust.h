// +--------------------------------------------------------------------------------------------------+
// | File:        FleetTrust.h                                                                        |
// | Description: Whose signatures count for this console: the root certificate a person chose for    |
// |              this computer (keys::KnownFleet) and the newest trust file it approved.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/keys/KnownFleet.h"

#include <QObject>

namespace updraft::fleet_ui
{

// Whose signatures count for this console: the root certificate a person chose for this computer (keys::KnownFleet) and
// the newest trust file it approved. The file may come from the fleet server, because only the root's signature counts;
// the root never does.
class UPDRAFT_FLEET_FORMS_EXPORT FleetTrust : public QObject
{
    Q_OBJECT
public:
    explicit FleetTrust(QtFleetClient* client, QObject* parent = nullptr);

    const Trust& trust() const { return m_trust; } // without a file in it until there is a root and the server has one

    const QString& problem() const { return m_problem; }

    void refresh();                               // what is known on this computer may have changed
    void ask();                                   // the server, for a newer trust file
    bool setRoot(const certs::Certificate& root); // false: problem() says why
    static QString mayText(const Account& a);     // "policy, release, every command", "install, run-script"

signals:
    void changed(); // another root or trust file
    void problemChanged();
    void keySwitched(); // this person's new key has its certificate and approves from now on

private:
    void switchToNewKey();
    void say(const QString& problem);

    QtFleetClient* m_client;
    Trust m_trust;
    std::string m_seen; // Trust::seenAs() of what the server sent last
    QString m_problem;
};

} // namespace updraft::fleet_ui
