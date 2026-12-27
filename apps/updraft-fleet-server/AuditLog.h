// +--------------------------------------------------------------------------------------------------+
// | File:        AuditLog.h                                                                          |
// | Description: The server's own record of what admins asked it and what it did: commands and rules |
// |              taken or refused, script texts and output read, requests turned away, sweeps.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FleetTrust.h"
#include "updraft/accounts/AccountEvent.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"
#include "updraft/fleet/AuditEntry.h"
#include "updraft/fleet/AuditPage.h"
#include "updraft/fleet/AuditQuery.h"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The server's own record of what admins asked it and what it did: commands and rules taken or refused, script texts
// and output read, requests turned away, sweeps. It only ever adds entries; the sweep removes old ones
// (--keep-audit-days). Who acted is a user name, or "shared admin token". No tokens, script text or output go in, and
// no addresses.
//
//   GET /admin/audit?after=N&limit=M   -> {"entries":[{id, ts, event, outcome, subject, detail}], "next", "first",
//   "more",
//                                          "source":"server", "verified":false, "kept_days"?}   (AuditQuery, AuditPage)
class AuditLog
{
public:
    using Json = updraft::base::Json;
    using TimePoint = updraft::base::TimePoint;
    using Sink = std::function<void(const updraft::fleet::AuditEntry&)>;
    // What a refusal is about. Each group has its own limit, so strangers and misconfigured agents cannot crowd out
    // what happens to a real admin.
    enum class Refusal
    {
        Machine,
        AdminToken,
        Admin,
        SignIn
    };
    static constexpr int kRefusalsPerWindow = 10; // listed one by one, per group; the rest are counted
    static constexpr std::chrono::seconds kRefusalWindow{ 60 };
    static constexpr std::chrono::minutes kReadWindow{ 10 }; // the console polls output: one entry per window
    static constexpr std::size_t kMaxReadsRemembered = 1000;
    static constexpr std::size_t kMaxNames = 20; // machines, groups or rules named in one entry

    // `trust`: to say whether a command's signatures were checked here.
    AuditLog(updraft::db::Database& db, FleetTrust& trust)
        : m_db(db),
          m_trust(trust)
    {}

    bool createTables(std::string* err) const;

    void setSink(Sink sink) { m_sink = std::move(sink); } // called with every entry but export failures

    void setActor(std::string who) { m_actor = std::move(who); } // whose request is being handled; "" = nobody's

    void account(const updraft::accounts::AccountEvent& e); // sign-ins, their failures, and changes to accounts

    void commandPushed(std::string_view envelope, TimePoint now) { command("command-pushed", envelope, {}, now); }

    // command-waiting, command-cosigned or command-declined; `secondKey` is the fingerprint the envelope does not hold
    // yet.
    void command(const std::string& event, std::string_view envelope, const std::string& secondKey, TimePoint now);
    void commandRefused(const std::string& reason, TimePoint now);
    void rulesChanged(const Json& before, const Json& after, TimePoint now); // two {"rules":[...]}

    // One thing an admin changed: `detail` holds plain text only, and not what a person wrote freely.
    void changed(const std::string& event, const std::string& subject, Json detail, TimePoint now)
    {
        add(event, "ok", subject, byWhom(std::move(detail)), now);
    }

    void approvalRefused(const std::string& reason, TimePoint now);
    void rulesRefused(const std::string& reason, TimePoint now);
    void read(const std::string& event, const std::string& subject, const std::string& machine, TimePoint now);
    void requestRefused(Refusal group, const std::string& path, const std::string& reason, TimePoint now);
    void swept(const Json& counts, const std::string& error, TimePoint now);
    void exportFailed(std::int64_t dropped, const std::string& reason, TimePoint now);
    void flush(TimePoint now, bool closing = false); // writes the count of refusals the finished windows did not list

    std::optional<updraft::fleet::AuditPage> page(const updraft::fleet::AuditQuery& q) const;

    // The part of a path that names what was asked: never the ids or anything else a stranger put there.
    static std::string routeOf(const std::string& path);

private:
    void add(const std::string& event, const std::string& outcome, const std::string& subject, Json detail,
             TimePoint now);

    struct Window
    {
        TimePoint start{};
        int listed = 0;
        std::int64_t unlisted = 0;
    };

    void refused(Refusal group, const std::string& event, Json detail, TimePoint now);
    void close(Refusal group, TimePoint now);
    Json byWhom(Json detail) const;
    static Json reasonOf(const std::string& reason);
    static Json shortList(const std::vector<std::string>& names);

    updraft::db::Database& m_db;
    FleetTrust& m_trust;
    Sink m_sink;
    std::string m_actor;
    std::map<std::string, TimePoint> m_reads; // what was read -> when its entry was written
    std::map<Refusal, Window> m_windows;
};
