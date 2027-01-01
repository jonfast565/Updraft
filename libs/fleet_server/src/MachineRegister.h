// +--------------------------------------------------------------------------------------------------+
// | File:        MachineRegister.h                                                                   |
// | Description: The machines of this fleet server: who may join, and which key each one has.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AuditLog.h"
#include "ProofLedger.h"
#include "ServerApprover.h"
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"
#include "updraft/httpserver/Request.h"
#include "updraft/model/MachineKey.h"
#include "updraft/model/MachineProof.h"

#include <optional>
#include <string>

// The machines of this fleet server: who may join, and which key each one has. A machine signs every request
// (MachineProof), so it can only speak for itself. Whether a key really is that machine's is not this server's word:
// the console that made the code checks and vouches.
//
//   POST /v1/enroll {"code", "statement", "check"}   -> {"realm", "certificate"?}      code: the open half, base64
//   (EnrollCode) POST /v1/renew {"statement"}                     -> {"certificate"?}              the next key, signed
//   with the present one GET  /admin/enrollment                            -> {"codes": [...], "machines": [...]}
//   POST /admin/enrollment/codes {"hash", "label", "uses", "until", "machine"?, "old"?, "root"?, "server"?}
//   DELETE /admin/enrollment/codes/<hash>
//   POST /admin/machines/<id>/vouch {"vouch"}        signed by a person; kept for the other consoles, which check it
//   POST /admin/machines/<id>/access {"access": "open" | "shut" | "again"}            again: it may join anew with a
//   code
//
// Used under the server's lock.
class MachineRegister
{
public:
    using Json = updraft::base::Json;
    using TimePoint = updraft::base::TimePoint;
    using Answer = ServerApprover::Answer;
    static constexpr int kMostUses = 10000;
    static constexpr int kMostCodes = 500;
    static constexpr std::chrono::hours kLongestCode{ 366 * 24 };
    static constexpr std::chrono::hours kLasts{ 90 * 24 };

    MachineRegister(updraft::db::Database& db, ServerApprover& approver, AuditLog& audit)
        : m_db(db),
          m_approver(approver),
          m_audit(audit)
    {}

    static bool createTables(updraft::db::Database& db);
    bool open(std::string* err); // makes the tables too

    // Who sent this. `machine` is empty when it may not go on; then `answer` says why.
    struct Admission
    {
        std::string machine;
        Answer answer;
    };

    Admission admit(const updraft::http::Request& r, TimePoint now);
    bool isOpen(const std::string& machine) const; // still in, for a line that stays open
    // With the answer to an old client's request that was let in: what it calls its next one (ProofLedger). "" = it
    // could not be noted.
    std::string offerRun(const std::string& machine);

    const std::string& realm() const
    {
        return m_realm;
    } // a name for this server's database, which every proof is made for

    Answer enroll(const Json& body, TimePoint now);
    Answer renew(const std::string& machine, const Json& body, TimePoint now);
    // Its certificate when a better one is due than the one it was given last; "" = keep it.
    std::string freshCertificate(const std::string& machine, TimePoint now);

    Answer list(TimePoint now) const;
    std::optional<Json> entry(const std::string& machine) const; // one of its machines (certs::EnrolledMachine)
    Answer addCode(const Json& body, const std::string& who, TimePoint now);
    std::vector<std::string> openCodes(TimePoint now) const; // the hashes of those that have not ended

    // For a machine with such a code that knows no root yet: what the code's maker said of the fleet's root
    // (EnrollCode::rootCheck) and of this server (EnrollCode::serverCheck). "" = nothing; nullopt = there is no such
    // code.
    struct Vouched
    {
        std::string root;
        std::string account;
        std::string server;
    };

    std::optional<Vouched> vouchedBy(const std::string& hash, TimePoint now) const;
    Answer removeCode(const std::string& hash, TimePoint now);
    Answer vouch(const std::string& machine, const Json& body, TimePoint now);
    Answer access(const std::string& machine, const Json& body, TimePoint now);
    void forget(const std::string& machine) const;

private:
    struct Row
    {
        // raw keys; before: the last one, until the present one was used
        std::string machine;
        std::string key;
        std::string before;
        std::string access;
        std::string code;
        std::string check;
        std::string chain;
        std::string vouch;
        std::string certificate;
        std::string enrolled;
        std::string asked;
        ProofLedger ledger;
    };

    static MachineRegister::Json note(const std::string& why, const std::string& code = {});

    static Json shown(const updraft::db::Row& q);
    std::optional<Row> row(const std::string& machine) const;
    bool save(const Row& r) const;
    bool use(const std::string& hash, TimePoint now) const;
    std::string certify(Row* r, TimePoint now);
    Answer notLetIn(int status, const char* code, const std::string& why, TimePoint now); // enroll() says no
    // The last step of enroll(), after its checks: uses up the code and saves the machine. `body`: as it was sent.
    Answer join(const updraft::MachineKey& statement, const std::string& code, const Json& body, TimePoint now);

    updraft::db::Database& m_db;
    ServerApprover& m_approver;
    AuditLog& m_audit;
    std::string m_realm;
};
