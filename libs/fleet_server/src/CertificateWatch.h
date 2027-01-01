// +--------------------------------------------------------------------------------------------------+
// | File:        CertificateWatch.h                                                                  |
// | Description: Notices that this server's own certificate is about to end: then it approves        |
// |              nothing any more, and no client of an old system tells it anything.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AlertEvent.h"
#include "ServerApprover.h"

#include "updraft/base/Time.h"

#include <vector>

// Notices that this server's own certificate is about to end: then it approves nothing any more, and no client of an
// old system tells it anything. Its new key has waited for a person by then. Called with the server's lock held.
class CertificateWatch
{
public:
    static constexpr std::chrono::hours kBefore{ 21 * 24 };

    explicit CertificateWatch(const ServerApprover& approver)
        : m_approver(approver)
    {}

    std::vector<AlertEvent> events(updraft::base::TimePoint now) const;

private:
    const ServerApprover& m_approver;
};
