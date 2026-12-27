#include "updraft/model/Signatures.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"

#include <algorithm>

namespace updraft
{

using base::Crypto;
using base::Json;

namespace
{

struct KindName
{
    DocumentKind kind;
    const char* name;
};

constexpr KindName kKinds[] =
{
    {
        DocumentKind::Trust,
        "trust"
    },
    {
        DocumentKind::Root,
        "root"
    },
    {
        DocumentKind::Policy,
        "policy"
    },
    {
        DocumentKind::Release,
        "release"
    },
    {
        DocumentKind::Command,
        "command"
    },
    {
        DocumentKind::Request,
        "request"
    },
    {
        DocumentKind::Machine,
        "machine"
    },
    {
        DocumentKind::Proof,
        "proof"
    },
    {
        DocumentKind::Vouch,
        "vouch"
    },
    {
        DocumentKind::Settings,
        "settings"
    },
    {
        DocumentKind::Session,
        "session"
    },
    {
        DocumentKind::Output,
        "output"
    },
    {
        DocumentKind::Nearby,
        "nearby"
    },
    {
        DocumentKind::Package,
        "package"
    },
    {
        DocumentKind::Activation,
        "activation"
    },
    {
        DocumentKind::Catalog,
        "catalog"
    },
    {
        DocumentKind::Grant,
        "grant"
    },
    {
        DocumentKind::StepBack,
        "step-back"
    }
};

std::string signedBytes(DocumentKind kind, std::string_view document)
{
    std::string text = "updraft-" + Signature::kindName(kind) + "-v1\n";
    text += document;
    return text;
}

} // namespace

std::string KeyFingerprint::of(std::string_view rawPublicKey)
{
    return Crypto::sha256Hex(rawPublicKey);
}

bool KeyFingerprint::valid(std::string_view f)
{
    return f.size() == kLength && std::all_of(f.begin(), f.end(),
                                              [](char c)
                                              {
                                                  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                                              });
}

std::string KeyFingerprint::shortForm(std::string_view f)
{
    return std::string(f.substr(0, 16));
}

std::string Signature::kindName(DocumentKind kind)
{
    const auto it = std::find_if(std::begin(kKinds), std::end(kKinds),
                                 [kind](const KindName& k)
                                 {
                                     return k.kind == kind;
                                 });
    return it == std::end(kKinds) ? std::string() : it->name;
}

std::optional<Signature> Signature::make(DocumentKind kind, std::string_view document, std::string_view secretKey)
{
    if (secretKey.size() != Crypto::kSecretKeyBytes)
    {
        return std::nullopt;
    }

    const std::string_view publicKey = secretKey.substr(secretKey.size() - Crypto::kPublicKeyBytes);
    const Signature s{ KeyFingerprint::of(publicKey), Crypto::sign(signedBytes(kind, document), secretKey) };
    // a damaged key can hold a public half that is not the secret half's: its signatures would name the wrong key
    return s.verify(kind, document, publicKey) ? std::optional(s) : std::nullopt;
}

bool Signature::verify(DocumentKind kind, std::string_view document, std::string_view publicKey) const
{
    return KeyFingerprint::of(publicKey) == key && Crypto::verify(signedBytes(kind, document), signature, publicKey);
}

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

        if (std::any_of(out.list.begin(), out.list.end(),
                        [&](const Signature& s)
                        {
                            return s.key == key;
                        }))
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
    const auto s = Signature::make(kind, document, secretKey);
    return s ? Signatures{ { *s } }.dump() : std::string();
}

} // namespace updraft
