#include "updraft/model/Signatures.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/Signature.h"

#include <algorithm>

namespace updraft
{

using base::Crypto;
using base::Json;

std::optional<Signatures> Signatures::read(const Json& all, std::string* why)
{
    const auto fail = [why](const char* text)
    {
        if (why)
        {
            *why = text;
        }

        return std::nullopt;
    };

    if (!all.isArray() || all.size() == 0 || all.size() > kMax)
    {
        return fail("a document has one to four signatures");
    }

    Signatures out;

    for (const Json& j : all.array())
    {
        const auto raw = j.size() == 2 && j["signature"].isString()
                             ? Crypto::fromBase64(j["signature"].asString(), Crypto::kSignatureBytes)
                             : std::nullopt;
        const std::string& key = j["key"].asString();

        if (!raw || !KeyFingerprint::valid(key))
        {
            return fail("malformed signature");
        }

        const auto hasKey = [&](const Signature& s)
        {
            return s.key == key;
        };

        if (std::any_of(out.list.begin(), out.list.end(), hasKey))
        {
            return fail("one key signed twice");
        }

        out.list.push_back({ key, *raw });
    }

    return out;
}

Json Signatures::toJson() const
{
    Json all = Json::Array{};

    for (const Signature& s : list)
    {
        all.push(Json().set("key", s.key).set("signature", Crypto::toBase64(s.signature)));
    }

    return all;
}

std::optional<Signatures> Signatures::parse(std::string_view sigFile, std::string* why)
{
    const auto o = sigFile.size() <= kMaxBytes ? Json::parse(sigFile) : std::nullopt;
    if (o && o->isObject() && o->size() == 2 && (*o)["format"].integer() == 1)
    {
        return read((*o)["signatures"], why);
    }

    if (why)
    {
        *why = "malformed signature file";
    }

    return std::nullopt;
}

std::string Signatures::dump() const
{
    return Json().set("format", 1).set("signatures", toJson()).dump() + '\n';
}

std::string Signatures::file(DocumentKind kind, std::string_view document, std::string_view secretKey)
{
    const auto signature = Signature::make(kind, document, secretKey);

    return signature ? Signatures{ { *signature } }.dump() : std::string();
}

} // namespace updraft
