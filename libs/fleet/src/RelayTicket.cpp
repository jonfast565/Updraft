#include "updraft/fleet/RelayTicket.h"

#include "updraft/base/Crypto.h"

namespace updraft::fleet
{

using base::Crypto;

// HMAC-SHA256 (RFC 2104) over the role and session, in hex.
std::string RelayTicket::make(std::string_view key, std::string_view role, std::string_view session)
{
    std::string block = key.size() > 64 ? Crypto::sha256(key) : std::string(key);

    block.resize(64, '\0');

    std::string inner = block;
    std::string outer = block;

    for (char& c : inner)
    {
        c = char(c ^ 0x36);
    }

    for (char& c : outer)
    {
        c = char(c ^ 0x5C);
    }

    inner.append("updraft-desk-ticket-v1:").append(role).append(":").append(session);
    return Crypto::toHex(Crypto::sha256(outer + Crypto::sha256(inner)));
}

} // namespace updraft::fleet
