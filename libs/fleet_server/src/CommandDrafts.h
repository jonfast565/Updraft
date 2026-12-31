// +--------------------------------------------------------------------------------------------------+
// | File:        CommandDrafts.h                                                                     |
// | Description: Commands that an AI client proposed, for a person to sign.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"

#include <optional>
#include <string>

// Commands that an AI client proposed, for a person to sign. Nothing here ever reaches a machine: whoever signs makes a
// new command of one and sends that. Its script can be read here only as long as the draft waits.
//
//   GET  /admin/drafts                {"drafts":[{"id", "made", "until", "by", "reason", "payload"}]}   those that
//   wait, the oldest first POST /admin/drafts                {"command":{...}, "reason", "valid_minutes"} -> {"id"}
//   GET  /admin/drafts/<id>           {"state": "waiting", "sent", "declined" or "expired", "command": id of what was
//   sent}   for whoever made it POST /admin/drafts/<id>/decline
//   POST /admin/drafts/<id>/sent      {"command": "<id>"}   said by the console that signed it
class CommandDrafts
{
public:
    using Json = updraft::base::Json;
    using TimePoint = updraft::base::TimePoint;
    static constexpr int kMaxWaiting = 100;
    static constexpr int kDays = 7;
    static constexpr int kKeptDays = 30;
    static constexpr int kMaxReason = 1000;

    explicit CommandDrafts(updraft::db::Database& db)
        : m_db(db)
    {}

    bool createTables(std::string* err) const;
    std::string add(const Json& body, const std::string& by, TimePoint now, std::string* id) const; // "" or why not
    Json list(TimePoint now) const;
    std::optional<Json> state(const std::string& id, TimePoint now) const;

    bool deny(const std::string& id, TimePoint now) const
    {
        return decide(id, "declined", {}, now);
    } // false: it doesn't wait

    bool sent(const std::string& id, const std::string& command, TimePoint now) const
    {
        return decide(id, "sent", command, now);
    }

private:
    bool decide(const std::string& id, const char* state, const std::string& command, TimePoint now) const;
    void age(TimePoint now) const;

    updraft::db::Database& m_db;
};
