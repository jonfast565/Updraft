// +--------------------------------------------------------------------------------------------------+
// | File:        ApproverRows.h                                                                      |
// | Description: The list of the page: the fleet, the requests that wait, and who may approve.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/TrustReach.h"
#include "updraft/model/Trust.h"

#include <QList>
#include <QVariantMap>

namespace updraft::fleet_ui
{

class ApprovalsDesk;
class ListCheck;

// The list of the page: the fleet, the requests that wait, and who may approve.
class ApproverRows
{
public:
    ApproverRows(const ApprovalsDesk& work, const ListCheck& check, const fleet::TrustReach& reach)
        : m_work(work),
          m_check(check),
          m_reach(reach)
    {}

    QList<QVariantMap> all() const;

private:
    QList<QVariantMap> fleetRows() const;
    QList<QVariantMap> requestRows() const;
    QList<QVariantMap> approverRows(Account::Kind kind) const;
    static QVariantMap approverRow(const Account& account);

    const ApprovalsDesk& m_work;
    const ListCheck& m_check;
    const fleet::TrustReach& m_reach;
};

} // namespace updraft::fleet_ui
