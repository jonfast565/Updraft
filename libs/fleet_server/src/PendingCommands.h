// +--------------------------------------------------------------------------------------------------+
// | File:        PendingCommands.h                                                                   |
// | Description: Commands made for two signatures that have one so far.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CommandQueue.h"
#include "FleetTrust.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"

#include <string>
#include <string_view>

// Commands made for two signatures that have one so far. The server is where the second person finds them. It checks
// each signature against its own copy of the trust file, so junk never takes the second person's place; agents check
// again. They are kept apart from the queue: an agent is never sent one, and nothing here can put a signature on
// anything.
//
//   GET  /admin/pending                 -> {"pending":[{"id", "received", "envelope":{payload, signatures}}]}   oldest
//   first POST /admin/pending                 {"envelope":{...one signature...}}  -> {"ok":true,"id":...}
//   POST /admin/pending/<id>/cosign     {"key": "<fingerprint>", "signature"}  -> {"ok":true,"id":...}, and it is
//                                       in the queue; both signatures are over the stored payload, which nobody can
//                                       replace
//   POST /admin/pending/<id>/decline    -> {"ok":true}, and it is gone
class PendingCommands
{
public:
    static constexpr int kMaxWaiting = 100;

    PendingCommands(updraft::db::Database& db, CommandQueue& queue, FleetTrust& trust)
        : m_db(db),
          m_queue(queue),
          m_trust(trust)
    {}

    bool createTables(std::string* err) const;
    // Empty on success (and *id set), otherwise the reason.
    std::string add(const updraft::base::Json& body, updraft::base::TimePoint now, std::string* id) const;
    std::string approve(const std::string& id, const updraft::base::Json& body, updraft::base::TimePoint now) const;
    bool deny(const std::string& id) const;            // false when it is not waiting
    std::string envelope(const std::string& id) const; // as stored, for the server's record; "" when it is not waiting
    updraft::base::Json list(updraft::base::TimePoint now) const;

private:
    std::string refusal(const updraft::fleet::CommandEnvelope& e, const updraft::fleet::Command& c,
                        updraft::base::TimePoint now) const;
    void dropExpired(updraft::base::TimePoint now) const;

    updraft::db::Database& m_db;
    CommandQueue& m_queue;
    FleetTrust& m_trust;
};
