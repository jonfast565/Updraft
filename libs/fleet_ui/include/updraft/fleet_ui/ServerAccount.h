#pragma once
#include "updraft/fleet_ui/FleetTrust.h"

namespace updraft::fleet_ui {

// Whether the fleet server has an account of its own and may sign policies: then versions and rollouts go through it, and nobody's key is asked for.
class UPDRAFT_FLEET_UI_EXPORT ServerAccount : public QObject {
    Q_OBJECT
public:
    ServerAccount(QtFleetClient *client, const FleetTrust *trust, QObject *parent = nullptr);
    void set(const QString &account);      // as the server says; "" when it signs nothing
    bool signs() const;                    // one whose certificate is on its way counts as well; one that was told to sign nothing does not

signals:
    void changed();                        // or the trust file, which says what it may

private:
    void ask();
    QtFleetClient *m_client;
    const FleetTrust *m_trust;
    QString m_account;
};

} // namespace updraft::fleet_ui
