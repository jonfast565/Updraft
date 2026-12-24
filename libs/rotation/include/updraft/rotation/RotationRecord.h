#pragma once
#include "updraft/publish/PolicyPublisher.h"
#include "updraft/rotation/Export.h"

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::rotation {

// What a rotation can't see from the saved keys and from what is published. In a file of its own; nothing secret is in it.
struct UPDRAFT_ROTATION_EXPORT RotationRecord {
    static constexpr std::size_t kMaxBytes = 2 * 1024 * 1024;
    bool on = false;                      // this computer changes the keys; only one may
    std::string server;                   // the fleet server that these machines report to: no other one's list counts
    std::string recovery, backup;         // what the backup is sealed to (RecoveryCode::publicKey), and its file
    publish::Destination destination;     // where policy and keys.json are
    std::vector<std::string> repos;       // "owner/name" on GitHub: where releases are, besides the destination
    bool silent = false;                  // there are machines that never report

    bool startNow = false;                // asked for before it is due
    std::set<std::string> excused;        // hold-ups (Holdup::id) that a person decided not to wait for, in this step only
    std::string chain;                    // a keys.json with our chain, saved before it is published: it is never told in two ways
    std::string introduced, switched;     // when, ISO 8601; "" = not yet
    std::int64_t serial = 0;              // of the first policy signed with the new key
    std::string finished, current;        // the last rotation that ended, and the key it left (base64)

    std::string dump() const;
    static std::optional<RotationRecord> parse(std::string_view text, std::string *why);
    static std::optional<RotationRecord> read(const std::string &file, std::string *why);   // no file: one that is off
    bool write(const std::string &file, std::string *why) const;
    static std::string systemFile();
};

} // namespace updraft::rotation
