// +--------------------------------------------------------------------------------------------------+
// | File:        ListCheck.h                                                                         |
// | Description: Whether the root chosen on this computer approved the list of approvers the server  |
// |              handed out.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/certs/Renewal.h"

#include <QString>

namespace updraft::fleet_ui
{

class ApprovalsDesk;

// Whether the root chosen on this computer approved the list of approvers the server handed out. Nothing it says about
// anybody counts before that.
class ListCheck
{
public:
    explicit ListCheck(const ApprovalsDesk& work)
        : m_work(work)
    {}

    void look();

    const QString& doubt() const { return m_doubt; } // why it can't be believed, "" when it can

    bool vouched() const { return m_doubt.isEmpty(); }

    // The proof counts only against a list that the chosen root vouched for: otherwise the server may have made up
    // both.
    static bool proven(certs::Renewal::State s);
    QString waitsAs(certs::Renewal::State s) const;

private:
    const ApprovalsDesk& m_work;
    QString m_doubt;
};

} // namespace updraft::fleet_ui
