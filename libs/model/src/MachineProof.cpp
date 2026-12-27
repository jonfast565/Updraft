#include "updraft/model/MachineProof.h"

#include "KeyText.h"
#include "updraft/base/Base64Url.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/MachineKey.h"

#include <algorithm>

namespace updraft
{

using base::Base64Url;
using base::Crypto;
using base::Text;

namespace
{

constexpr std::string_view kScheme = "Updraft-Machine ";

}

bool MachineProof::validRun(std::string_view run)
{
    return KeyText::hex(run, 16);
}

// Nothing with a query is sent under /v1/, so the path is all there is.
std::string_view MachineProof::shared(std::string_view path)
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
    const auto matches = [](char c)
    {
        return c >= '0' && c <= '9';
    };

    const bool number = !n.empty() && n.size() <= 15 && n[0] != '0' && std::all_of(n.begin(), n.end(), matches);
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
