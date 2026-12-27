// +--------------------------------------------------------------------------------------------------+
// | File:        CommandEnvelope.h                                                                   |
// | Description: How a signed command travels:                                                       |
// |              {"payload":"<base64>","signatures":[{"key":"<fingerprint>","signature":"<base64>"}, |
// |              ...]}.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/model/Signature.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// How a signed command travels: {"payload":"<base64>","signatures":[{"key":"<fingerprint>","signature":"<base64>"},
// ...]}. The payload is base64 so the signed bytes are never re-serialized. Whether two people have to sign it is
// inside those bytes ("v":2).
struct UPDRAFT_FLEET_EXPORT CommandEnvelope
{
    std::string payload;               // the signed bytes
    std::vector<Signature> signatures; // one to Signatures::kMax, each naming another key; nothing is verified here

    static std::optional<CommandEnvelope> parse(std::string_view json);
    std::string dump() const; // "" without a signature
};

} // namespace updraft::fleet
