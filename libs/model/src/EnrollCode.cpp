#include "updraft/model/EnrollCode.h"

#include "updraft/base/Base32.h"
#include "updraft/model/MachineKey.h"

namespace updraft
{

using base::Base32;
using base::Crypto;

namespace
{

constexpr std::size_t kSum = 3;
constexpr std::size_t kGroup = 5;

}

// The labels keep their first spelling, "enrol": they go into the checksums and keys of codes that were handed out.
std::string EnrollCode::labelled(std::string_view what, std::string_view data)
{
    return "updraft-" + std::string(what) + "-v1\n" + std::string(data);
}

std::string EnrollCode::sum(const std::string& halves)
{
    return Crypto::sha256(labelled("enrol-typed", halves)).substr(0, kSum);
}

std::string EnrollCode::about(std::string_view machine, std::string_view publicKey)
{
    return std::string(machine) + '\n' + std::string(publicKey);
}

std::string EnrollCode::hashOf(std::string_view open)
{
    return Crypto::sha256Hex(labelled("enrol-open", open));
}

std::string EnrollCode::secretFor(std::string_view hash, std::string_view makersKey)
{
    return makersKey.size() == Crypto::kSecretKeyBytes
               ? Crypto::hmacSha256(labelled("enrol-secret", hash), makersKey).substr(0, kHalf)
               : std::string();
}

std::optional<EnrollCode> EnrollCode::from(std::string open, std::string_view makersKey)
{
    std::string secret = secretFor(hashOf(open), makersKey);

    if (open.size() != kHalf || secret.empty())
    {
        return std::nullopt;
    }

    return EnrollCode(std::move(open), std::move(secret));
}

std::string EnrollCode::text() const
{
    const std::string halves = m_open + m_secret;
    const std::string letters = Base32::encode(halves + sum(halves));
    std::string out;

    for (std::size_t i = 0; i < letters.size(); i += kGroup)
    {
        out += (i ? "-" : "") + letters.substr(i, kGroup);
    }

    return out;
}

std::optional<EnrollCode> EnrollCode::parse(std::string_view text, std::string* why)
{
    const auto raw = text.size() <= 200 ? Base32::decode(text) : std::nullopt;
    const bool whole = raw && raw->size() == 2 * kHalf + kSum;

    if (whole && raw->substr(2 * kHalf) == sum(raw->substr(0, 2 * kHalf)))
    {
        return EnrollCode(raw->substr(0, kHalf), raw->substr(kHalf, kHalf));
    }

    if (why)
    {
        *why = whole ? "the enrollment code has a typing mistake" : "that is not an enrollment code";
    }

    return std::nullopt;
}

std::string EnrollCode::check(std::string_view secret, std::string_view machine, std::string_view publicKey)
{
    return Crypto::toHex(Crypto::hmacSha256(labelled("enrol-check", about(machine, publicKey)), secret));
}

bool EnrollCode::checks(std::string_view value, std::string_view secret, std::string_view machine,
                        std::string_view publicKey)
{
    // Compared through a hash of both: how long it takes says nothing about where they differ.
    return secret.size() == kHalf && Crypto::sha256(value) == Crypto::sha256(check(secret, machine, publicKey));
}

std::string EnrollCode::rootCheck(std::string_view secret, std::string_view root)
{
    return Crypto::toHex(Crypto::hmacSha256(labelled("enrol-root", root), secret));
}

bool EnrollCode::vouchesFor(std::string_view root, std::string_view check) const
{
    return Crypto::sha256(check) == Crypto::sha256(rootCheck(m_secret, root));
}

std::string EnrollCode::serverCheck(std::string_view secret, const VouchedServer& server)
{
    return Crypto::toHex(Crypto::hmacSha256(labelled("enrol-server", about(server.account, server.key)), secret));
}

bool EnrollCode::vouchesFor(const VouchedServer& server, std::string_view check) const
{
    return !server.account.empty() && server.key.size() == Crypto::kPublicKeyBytes &&
           Crypto::sha256(check) == Crypto::sha256(serverCheck(m_secret, server));
}

Crypto::KeyPair EnrollCode::keyFor(std::string_view machine) const
{
    return Crypto::keyPairFrom(Crypto::hmacSha256(labelled("enrol-key", machine), m_secret));
}

base::Json EnrollCode::request(const std::string& machine, std::string_view newSecret) const
{
    return base::Json()
        .set("code", Crypto::toBase64(m_open))
        .set("statement", MachineKey::make(machine, newSecret))
        .set("check", check(m_secret, machine, newSecret.substr(Crypto::kPublicKeyBytes)));
}

} // namespace updraft
