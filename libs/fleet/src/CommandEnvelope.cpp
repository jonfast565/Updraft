#include "updraft/fleet/CommandEnvelope.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/model/Signatures.h"

namespace updraft::fleet
{

using base::Crypto;
using base::Json;

std::optional<CommandEnvelope> CommandEnvelope::parse(std::string_view json)
{
    if (json.size() > CommandCodec::kMaxSealedBytes * 2)
    {
        return std::nullopt;
    }

    const auto doc = Json::parse(json);

    if (!doc || !doc->isObject() || doc->size() != 2 || !(*doc)["payload"].isString())
    {
        return std::nullopt;
    }

    auto payload = Crypto::fromBase64Up((*doc)["payload"].asString(), CommandCodec::kMaxSealedBytes);
    auto signatures = Signatures::read((*doc)["signatures"], nullptr);

    if (!payload || !signatures)
    {
        return std::nullopt;
    }

    return CommandEnvelope{ std::move(*payload), std::move(signatures->list) };
}

std::string CommandEnvelope::dump() const
{
    if (signatures.empty())
    {
        return {};
    }

    return Json().set("payload", Crypto::toBase64(payload)).set("signatures", Signatures{ signatures }.toJson()).dump();
}

} // namespace updraft::fleet
