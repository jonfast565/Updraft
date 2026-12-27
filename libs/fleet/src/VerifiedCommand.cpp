#include "updraft/fleet/VerifiedCommand.h"

#include "updraft/base/Crypto.h"
#include "updraft/fleet/CommandEnvelope.h"

namespace updraft::fleet
{

using base::Crypto;

base::Json VerifiedCommand::refusal(const std::string& machine, std::string_view envelope) const
{
    if (command || code.empty())
    {
        return {};
    }

    base::Json r;
    r.set("type", "command_result")
        .set("machine", machine)
        .set("outcome", "refused")
        .set("code", code)
        .set("final", true);

    // An id is believed only from a payload an account vouches for; otherwise the server can match the bytes itself.
    const auto env = CommandEnvelope::parse(envelope);
    if (!refusedId.empty())
    {
        r.set("command", refusedId);
    }
    else if (env)
    {
        r.set("payload_sha256", Crypto::sha256Hex(env->payload));
    }

    base::Json keys = base::Json::Array{};

    for (const Approver& s : refusedKeys)
    {
        keys.push(s.fingerprint);
    }

    if (keys.size() > 0)
    {
        r.set("signers", std::move(keys));
    }

    return r;
}

} // namespace updraft::fleet
