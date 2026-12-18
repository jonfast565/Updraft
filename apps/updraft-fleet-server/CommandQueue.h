#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"
#include "updraft/fleet/Command.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// The server's side of signed commands. It is a relay: it cannot sign, and it does not (cannot) check signatures,
// because it holds no publisher key. It only checks that an envelope is well formed, still valid and addressed to
// someone, so it can route it; agents verify the signature themselves.
//
//   POST /admin/commands   a CommandSigner envelope   -> {"ok":true,"id":...}
//   GET  /admin/commands                              -> {"commands":[{id, serial, action, product, version, expires,
//                                                         applied, refused, failed}]}
//   POST /v1/report  {"reports":[...], "machine":hex, "host_groups":[...], "after":N}
//                                                     -> {"commands":[envelope, ...]}  (serial > after, not expired, addressed to it)
//   a {"type":"command_result", machine, command, outcome: applied|refused|failed, code?} report entry feeds the counts.
class CommandQueue {
public:
    static constexpr int kMaxPerDelivery = 20;
    static constexpr int kMaxStored = 500;

    explicit CommandQueue(updraft::db::Database &db) : m_db(db) {}

    bool createTables(std::string *err) const;
    // Empty on success (and *id set), otherwise the reason.
    std::string enqueue(std::string_view envelope, updraft::base::TimePoint now, std::string *id) const;
    // A JSON array of the envelopes addressed to this machine.
    updraft::base::Json deliverable(const std::string &machine, const std::vector<std::string> &groups, std::int64_t after,
                                    updraft::base::TimePoint now) const;
    bool storeResult(const updraft::base::Json &entry, const std::string &now) const;
    updraft::base::Json list(updraft::base::TimePoint now) const;   // {"commands":[...]}

private:
    static std::optional<updraft::fleet::Command> open(std::string_view envelope, std::string *why);
    static bool validResult(const std::string &machine, const std::string &command, const std::string &outcome, const std::string &code);
    static bool allOf(const std::string &s, std::size_t min, std::size_t max, bool (*ok)(char));
    updraft::base::Json countsOf(const std::string &id) const;

    updraft::db::Database &m_db;
};
