#include "updraft/model/MachineKey.h"

#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/TextCodec.h"

#include <algorithm>

namespace updraft
{

using base::Base64Url;
using base::Crypto;
using base::Json;
using base::Text;

namespace
{

constexpr std::string_view kScheme = "Updraft-Machine ";

bool hex(std::string_view s, std::size_t length)
{
    return s.size() == length && std::all_of(s.begin(), s.end(),
                                             [](char c)
                                             {
                                                 return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                                             });
}

std::string_view publicHalf(std::string_view secretKey)
{
    return secretKey.substr(secretKey.size() - Crypto::kPublicKeyBytes);
}

}

std::string MachineKey::idFor(std::string_view rootKey, std::string_view machineId)
{
    return base::Crypto::sha256Hex(base::Crypto::toBase64(rootKey) + "|" + std::string(machineId)).substr(0, 32);
}

bool MachineKey::validId(std::string_view machine)
{
    return machine.size() >= 8 && machine.size() <= 64 && hex(machine, machine.size());
}

std::string MachineKey::make(const std::string& machine, std::string_view newSecret, std::string_view before)
{
    if (newSecret.size() != Crypto::kSecretKeyBytes)
    {
        return {};
    }

    const std::string statement =
        Json().set("machine", machine).set("key", Crypto::toBase64(publicHalf(newSecret))).dump();
    Signatures s;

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

        s.list.push_back(*one);
    }

    return Json().set("format", 1).set("statement", Crypto::toBase64(statement)).set("signatures", s.toJson()).dump();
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

    MachineKey m;
    m.m_statement = *statement;
    m.m_signatures = *signatures;
    // Its own signature can only be checked with the key inside. Nothing in it counts before that.
    const auto inner = Json::parse(*statement);
    const auto key = inner && inner->isObject() && inner->size() == 2
                         ? Crypto::fromBase64((*inner)["key"].asString(), Crypto::kPublicKeyBytes)
                         : std::nullopt;

    if (!key || !validId((*inner)["machine"].asString()))
    {
        return fail("that is not a machine's statement of its key");
    }

    if (!m.follows(*key))
    {
        return fail("the machine's statement is not signed with the key it names");
    }

    m.m_machine = (*inner)["machine"].asString();
    m.m_key = *key;
    return m;
}

bool MachineKey::follows(std::string_view keyBefore) const
{
    return std::any_of(m_signatures.list.begin(), m_signatures.list.end(),
                       [&](const Signature& s)
                       {
                           return s.verify(DocumentKind::Machine, m_statement, keyBefore);
                       });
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

bool MachineProof::validRun(std::string_view run)
{
    return hex(run, 16);
}

// Nothing with a query is sent under /v1/, so the path is all there is.
static std::string_view shared(std::string_view path)
{
    const auto at = path.rfind("/v1/");
    return at == std::string_view::npos ? path : path.substr(at);
}

std::string MachineProof::signedText(const Request& r, std::string_view realm) const
{
    const std::vector<std::string> lines
    {
        std::string(realm), std::string(r.method), std::string(shared(r.path)), Crypto::sha256Hex(r.body), machine, run,
        std::to_string(counter)
    };

    return Text::join(lines, "\n");
}

std::string MachineProof::header(const Request& r, std::string_view realm, std::string_view secretKey) const
{
    const auto s = Signature::make(DocumentKind::Proof, signedText(r, realm), secretKey);
    return s ? std::string(kScheme) + machine + '.' + run + '.' + std::to_string(counter) + '.' +
                   Base64Url::encode(s->signature)
             : std::string();
}

std::optional<MachineProof> MachineProof::parse(std::string_view header)
{
    if (header.size() > 256 || !header.starts_with(kScheme))
    {
        return std::nullopt;
    }

    const std::vector<std::string> parts = Text::split(std::string(header.substr(kScheme.size())), '.');

    if (parts.size() != 4 || !MachineKey::validId(parts[0]) || !validRun(parts[1]))
    {
        return std::nullopt;
    }

    const std::string& n = parts[2];
    const bool number = !n.empty() && n.size() <= 15 && n[0] != '0' &&
                        std::all_of(n.begin(), n.end(),
                                    [](char c)
                                    {
                                        return c >= '0' && c <= '9';
                                    });
    const auto signature = Base64Url::decode(parts[3], Crypto::kSignatureBytes);

    if (!number || !signature || signature->size() != Crypto::kSignatureBytes)
    {
        return std::nullopt;
    }

    MachineProof p;
    p.machine = parts[0];
    p.run = parts[1];

    for (const char c : n)
    {
        p.counter = p.counter * 10 + (c - '0');
    }

    p.m_signature = *signature;
    return p;
}

bool MachineProof::by(std::string_view publicKey, const Request& r, std::string_view realm) const
{
    return Signature{ KeyFingerprint::of(publicKey), m_signature }.verify(DocumentKind::Proof, signedText(r, realm),
                                                                          publicKey);
}

} // namespace updraft
