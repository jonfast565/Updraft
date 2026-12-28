#include "updraft/model/MachineKey.h"

#include "KeyText.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft
{

using base::Crypto;
using base::Json;

std::string_view MachineKey::publicHalf(std::string_view secretKey)
{
    return secretKey.substr(secretKey.size() - Crypto::kPublicKeyBytes);
}

std::string MachineKey::idFor(std::string_view rootKey, std::string_view machineId)
{
    return base::Crypto::sha256Hex(base::Crypto::toBase64(rootKey) + "|" + std::string(machineId)).substr(0, 32);
}

bool MachineKey::validId(std::string_view machine)
{
    return machine.size() >= 8 && machine.size() <= 64 && KeyText::hex(machine, machine.size());
}

std::string MachineKey::make(const std::string& machine, std::string_view newSecret, std::string_view before)
{
    if (newSecret.size() != Crypto::kSecretKeyBytes)
    {
        return {};
    }

    const std::string statement =
        Json().set("machine", machine).set("key", Crypto::toBase64(publicHalf(newSecret))).dump();
    Signatures signatures;

    for (const std::string_view key : { newSecret, before })
    {
        if (key.empty())
        {
            continue;
        }

        const auto one = Signature::make(DocumentKind::Machine, statement, key);

        if (!one)
        {
            return {};
        }

        signatures.list.push_back(*one);
    }

    return Json()
        .set("format", 1)
        .set("statement", Crypto::toBase64(statement))
        .set("signatures", signatures.toJson())
        .dump();
}

std::optional<MachineKey> MachineKey::parse(std::string_view text, std::string* why)
{
    const auto fail = [why](const char* reason)
    {
        if (why)
        {
            *why = reason;
        }

        return std::nullopt;
    };

    const auto o = text.size() <= kMaxBytes ? Json::parse(text) : std::nullopt;
    const auto statement = o && o->isObject() && o->size() == 3 && (*o)["format"].integer() == 1
                               ? Crypto::fromBase64Up((*o)["statement"].asString(), kMaxBytes)
                               : std::nullopt;
    const auto signatures = statement ? Signatures::read((*o)["signatures"], why) : std::nullopt;

    if (!signatures)
    {
        return fail("that is not a machine's statement of its key");
    }

    MachineKey machineKey;
    machineKey.m_statement = *statement;
    machineKey.m_signatures = *signatures;

    // Its own signature can only be checked with the key inside. Nothing in it counts before that.
    const auto inner = Json::parse(*statement);
    const auto key = inner && inner->isObject() && inner->size() == 2
                         ? Crypto::fromBase64((*inner)["key"].asString(), Crypto::kPublicKeyBytes)
                         : std::nullopt;

    if (!key || !validId((*inner)["machine"].asString()))
    {
        return fail("that is not a machine's statement of its key");
    }

    if (!machineKey.follows(*key))
    {
        return fail("the machine's statement is not signed with the key it names");
    }

    machineKey.m_machine = (*inner)["machine"].asString();
    machineKey.m_key = *key;
    return machineKey;
}

bool MachineKey::follows(std::string_view keyBefore) const
{
    const auto matches = [&](const Signature& s)
    {
        return s.verify(DocumentKind::Machine, m_statement, keyBefore);
    };

    return std::any_of(m_signatures.list.begin(), m_signatures.list.end(), matches);
}

std::vector<std::string> MachineKey::since(std::string known, const std::string& machine,
                                           const std::vector<MachineKey>& chain)
{
    std::vector<std::string> keys{ std::move(known) };

    for (const MachineKey& m : chain)
    {
        if (m.machine() == machine && m.key() != keys.back() && m.follows(keys.back()))
        {
            keys.push_back(m.key());
        }
    }

    return keys;
}

} // namespace updraft
