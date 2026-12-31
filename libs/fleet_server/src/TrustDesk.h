// +--------------------------------------------------------------------------------------------------+
// | File:        TrustDesk.h                                                                         |
// | Description: Requests for certificates on their way to whoever has the root, and the trust file  |
// |              on its way back.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AuditLog.h"
#include "AutomationApprover.h"
#include "FleetTrust.h"
#include "ServerApprover.h"
#include "updraft/certs/RenewalRound.h"
#include "updraft/db/Database.h"

#include <string>
#include <vector>

// Requests for certificates on their way to whoever has the root, and the trust file on its way back. This server
// grants nothing: it holds no root, and each request carries its own proof (certs::Renewal).
//
//   GET    /admin/requests                    -> a certs::RenewalRound: the trust file, the requests that wait, the
//   releases they concern POST   /admin/requests {"request"}        leaves one here -> {"fingerprint"}
//   DELETE /admin/requests/<fingerprint>
//   POST   /admin/trust {"base", "file", "signature", "roots"?}   base: Trust::seenAs of the files it was made from
//
// Used under the server's lock.
class TrustDesk
{
public:
    using Json = updraft::base::Json;
    using TimePoint = updraft::base::TimePoint;
    using Answer = ServerApprover::Answer;
    static constexpr std::int64_t kPerPerson = 10;
    static constexpr std::int64_t kInAll = 400;

    TrustDesk(updraft::db::Database& db, FleetTrust& trust, ServerApprover& approver, AutomationApprover& automation,
              AuditLog& audit, std::string updates)
        : m_db(db),
          m_trust(trust),
          m_approver(approver),
          m_automation(automation),
          m_audit(audit),
          m_updates(std::move(updates))
    {}

    bool createTables() const;

    Answer round() const;
    Answer ask(const Json& body, const std::string& who, TimePoint now);
    Answer withdraw(const std::string& fingerprint, TimePoint now);
    Answer publish(const Json& body, TimePoint now);

private:
    static TrustDesk::Answer no(int status, const std::string& why);

    std::vector<updraft::certs::Renewal> waiting(std::vector<std::string>* texts) const;
    updraft::publish::PolicyPublisher folder() const;

    updraft::db::Database& m_db;
    FleetTrust& m_trust;
    ServerApprover& m_approver;
    AutomationApprover& m_automation;
    AuditLog& m_audit;
    std::string m_updates;
};
