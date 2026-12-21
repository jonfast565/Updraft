#pragma once
#include "CommandQueue.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"

#include <string>
#include <string_view>

// Commands made for two signatures that have one so far. The server is only where the second person finds them: it
// cannot tell whose keys an agent lists, so a command that is "ready" here may still be refused there. It does check
// that each signature is genuine for the public key sent beside it, so junk never takes the second person's place.
// They are kept apart from the queue: an agent is never sent one, and nothing here can put a signature on anything.
//
//   GET  /admin/pending                 -> {"pending":[{"id", "received", "envelope":{payload, signatures}}]}   oldest first
//   POST /admin/pending                 {"envelope":{...one signature...}, "public_key": "<base64>"}  -> {"ok":true,"id":...}
//   POST /admin/pending/<id>/cosign     {"key": "<fingerprint>", "public_key", "signature"}  -> {"ok":true,"id":...}, and it is
//                                       in the queue; both signatures are over the stored payload, which nobody can replace
//   POST /admin/pending/<id>/decline    -> {"ok":true}, and it is gone
class PendingCommands {
public:
    static constexpr int kMaxWaiting = 100;

    PendingCommands(updraft::db::Database &db, CommandQueue &queue) : m_db(db), m_queue(queue) {}

    bool createTables(std::string *err) const;
    // Empty on success (and *id set), otherwise the reason.
    std::string add(const updraft::base::Json &body, updraft::base::TimePoint now, std::string *id) const;
    std::string cosign(const std::string &id, const updraft::base::Json &body, updraft::base::TimePoint now) const;
    bool decline(const std::string &id) const;   // false when it is not waiting
    std::string envelope(const std::string &id) const;   // as stored, for the server's record; "" when it is not waiting
    updraft::base::Json list(updraft::base::TimePoint now) const;

private:
    static bool genuine(const std::string &payload, const updraft::fleet::CommandSignature &s, const std::string &publicKeyBase64);
    void dropExpired(updraft::base::TimePoint now) const;

    updraft::db::Database &m_db;
    CommandQueue &m_queue;
};
