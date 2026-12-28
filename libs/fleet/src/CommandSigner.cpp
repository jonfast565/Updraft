#include "updraft/fleet/CommandSigner.h"

#include "updraft/base/Crypto.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/model/Account.h"

namespace updraft::fleet
{

using base::Crypto;

std::string CommandSigner::publicKeyOf(std::string_view secretKey)
{
    if (secretKey.size() != Crypto::kSecretKeyBytes)
    {
        return {};
    }

    return std::string(secretKey.substr(secretKey.size() - Crypto::kPublicKeyBytes));
}

std::optional<Signature> CommandSigner::signPayload(std::string_view payload, std::string_view secretKey)
{
    return Signature::make(DocumentKind::Command, payload, secretKey);
}

std::string CommandSigner::envelope(const Command& c, std::string_view secretKey)
{
    if (!Account::validId(c.account))
    {
        return {};
    }

    const std::string payload = CommandCodec::encode(c);
    const auto signature = signPayload(payload, secretKey);

    return signature ? CommandEnvelope{ payload, { *signature } }.dump() : std::string();
}

std::string CommandSigner::sign(const Command& c, std::string_view secretKey)
{
    return c.needsTwo ? std::string() : envelope(c, secretKey);
}

std::string CommandSigner::approveFirst(Command c, std::string_view secretKey)
{
    c.needsTwo = true;
    return envelope(c, secretKey);
}

} // namespace updraft::fleet
