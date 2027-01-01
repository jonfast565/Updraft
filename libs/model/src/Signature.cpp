#include "updraft/model/Signature.h"

#include "KindName.h"
#include "updraft/base/Crypto.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/KeyFingerprint.h"

#include <algorithm>
#include <vector>

namespace updraft
{

using base::Crypto;

namespace
{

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
    },
    {
        DocumentKind::Address,
        "address"
    },
    {
        DocumentKind::Files,
        "files"
    }
};

}

std::string Signature::signedBytes(DocumentKind kind, std::string_view document)
{
    std::string text = "updraft-" + Signature::kindName(kind) + "-v1\n";
    text += document;

    return text;
}

std::string Signature::kindName(DocumentKind kind)
{
    auto hasKind = [kind](const KindName& k)
    {
        return k.kind == kind;
    };

    const auto it = std::find_if(std::begin(kKinds), std::end(kKinds), std::move(hasKind));

    return it == std::end(kKinds) ? std::string() : it->name;
}

std::optional<Signature> Signature::make(DocumentKind kind, std::string_view document, std::string_view secretKey)
{
    if (secretKey.size() != Crypto::kSecretKeyBytes)
    {
        return std::nullopt;
    }

    const std::string_view publicKey = secretKey.substr(secretKey.size() - Crypto::kPublicKeyBytes);
    const Signature signature{ KeyFingerprint::of(publicKey), Crypto::sign(signedBytes(kind, document), secretKey) };

    // a damaged key can hold a public half that is not the secret half's: its signatures would name the wrong key
    return signature.verify(kind, document, publicKey) ? std::optional(signature) : std::nullopt;
}

bool Signature::verify(DocumentKind kind, std::string_view document, std::string_view publicKey) const
{
    return KeyFingerprint::of(publicKey) == key && Crypto::verify(signedBytes(kind, document), signature, publicKey);
}

} // namespace updraft
