// +--------------------------------------------------------------------------------------------------+
// | File:        ServerAccount.h                                                                     |
// | Description: Whether the fleet server has an account of its own and may approve policies: then   |
// |              versions and rollouts go through it, and nobody's key is asked for.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"
#include "updraft/fleet_forms/FleetTrust.h"

namespace updraft::fleet_ui
{

// Whether the fleet server has an account of its own and may approve policies: then versions and rollouts go through
// it, and nobody's key is asked for.
class UPDRAFT_CONSOLE_CORE_EXPORT ServerAccount : public QObject
{
    Q_OBJECT
public:
    ServerAccount(QtFleetClient* client, const FleetTrust* trust, QObject* parent = nullptr);
    void set(const QString& account); // as the server says; "" when it approves nothing
    bool approves()
        const; // one whose certificate is on its way counts as well; one that was told to approve nothing does not

signals:
    void changed(); // or the trust file, which says what it may

private:
    void ask();
    QtFleetClient* m_client;
    const FleetTrust* m_trust;
    QString m_account;
};

} // namespace updraft::fleet_ui
