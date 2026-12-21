#pragma once
#include "updraft/fleet/Export.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet {

struct CommandSignature {
    std::string key;         // KeyFingerprint of the key it names; a hint for looking the key up, proven by verifying
    std::string signature;   // 64 raw bytes
};

// How a signed command travels. The payload is base64 so the signed bytes are never re-serialized. Two forms, never mixed:
//   {"payload": "...", "signature": "..."}                                     one signature; what every agent has always read
//   {"payload": "...", "signatures": [{"key": "<fingerprint>", "signature": "..."}, ...]}   a command two people sign
// The payload of the second form says "v":2, so the need for two signatures is inside the signed bytes: rewriting the
// envelope as the first form gives something every agent refuses.
struct UPDRAFT_FLEET_EXPORT CommandEnvelope {
    static constexpr std::size_t kMaxSignatures = 4;

    std::string payload;                        // the signed bytes
    bool cosigned = false;                      // the second form
    std::vector<CommandSignature> signatures;   // the first form: one, with no key named

    static std::optional<CommandEnvelope> parse(std::string_view json);
    std::string dump() const;
    std::size_t distinctKeys() const;           // how many different keys the signatures name (nothing is verified)
};

} // namespace updraft::fleet
