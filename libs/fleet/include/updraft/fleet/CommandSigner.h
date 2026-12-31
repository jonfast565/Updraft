// +--------------------------------------------------------------------------------------------------+
// | File:        CommandSigner.h                                                                     |
// | Description: The operator's side: signs the exact payload bytes.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandEnvelope.h"
#include "updraft/fleet/Export.h"

namespace updraft::fleet
{

// The operator's side: signs the exact payload bytes. Everything returns empty on a bad key. The command names the
// account whose key it is.
class UPDRAFT_FLEET_EXPORT CommandSigner
{
public:
    // A command one account signs. Refuses one that needs two (c.needsTwo).
    static std::string sign(const Command& c, std::string_view secretKey);
    // The first signature of a command that needs two; the envelope is not complete until another account signs the
    // same bytes.
    static std::string approveFirst(Command c, std::string_view secretKey);
    static std::optional<Signature> signPayload(std::string_view payload, std::string_view secretKey);
    static std::string publicKeyOf(std::string_view secretKey); // 32 raw bytes

private:
    static std::string envelope(const Command& c, std::string_view secretKey);
};

} // namespace updraft::fleet
