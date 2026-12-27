#include "updraft/model/RootChain.h"

#include "updraft/base/Crypto.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/Signatures.h"
#include "updraft/model/Trust.h"

#include <algorithm>

namespace updraft
{

using base::Crypto;
using base::Json;

bool RootChain::Step::approvedBy(std::string_view publicKey) const
{
    const auto matches = [&](const Signature& s)
    {
        return s.verify(DocumentKind::Root, signedBytes, publicKey);
    };

    return std::any_of(signatures.begin(), signatures.end(), matches);
}

std::optional<RootChain::Step> RootChain::read(const Json& j, std::string* why)
{
    const auto fail = [why](const char* text)
    {
        *why = text;
        return std::nullopt;
    };

    Step s;
    const auto bytes =
        j.isObject() && j.size() == 2 ? Crypto::fromBase64Up(j["step"].asString(), 2 * kMaxCertificate) : std::nullopt;
    auto signatures = bytes ? Signatures::read(j["signatures"], why) : std::nullopt;

    if (!signatures)
    {
        return fail("a step is not valid");
    }

    s.signedBytes = *bytes;
    s.signatures = std::move(signatures->list);
    const auto o = Json::parse(s.signedBytes);

    if (!o || !o->isObject() || o->size() != 3 || (*o)["format"].integer() != 1)
    {
        return fail("a step is not valid");
    }

    s.from = (*o)["from"].asString();
    s.certificate = Crypto::fromBase64Up((*o)["certificate"].asString(), kMaxCertificate).value_or(std::string());
    s.key = Trust::rootKeyIn(s.certificate);

    if (!KeyFingerprint::valid(s.from) || s.key.empty())
    {
        return fail("a step names no usable root");
    }

    if (!s.approvedBy(s.key))
    {
        return fail("a step is not approved by the new root");
    }

    return s;
}

// One line: each step starts where the one before ended, and no root comes twice.
std::string RootChain::problem() const
{
    if (m_steps.size() > kMaxSteps)
    {
        return "it has too many steps";
    }

    std::vector<std::string> seen;
    for (const Step& s : m_steps)
    {
        if (!seen.empty() && seen.back() != s.from)
        {
            return "its steps do not follow one another";
        }

        if (seen.empty())
        {
            seen.push_back(s.from);
        }

        const std::string to = KeyFingerprint::of(s.key);

        if (std::find(seen.begin(), seen.end(), to) != seen.end())
        {
            return "it returns to an earlier root";
        }

        seen.push_back(to);
    }

    return {};
}

std::optional<RootChain> RootChain::parse(std::string_view text, std::string* why)
{
    std::string reason;
    const auto fail = [&](const std::string& about)
    {
        if (why)
        {
            *why = "roots.json is not valid: " + about;
        }

        return std::nullopt;
    };

    RootChain c;

    if (text.empty())
    {
        return c;
    }

    const auto o = text.size() <= kMaxBytes ? Json::parse(text) : std::nullopt;

    if (!o || !o->isObject() || o->size() != 2 || (*o)["format"].integer() != 1 || !(*o)["steps"].isArray())
    {
        return fail("it has another form");
    }

    if ((*o)["steps"].size() > kMaxSteps)
    {
        return fail("it has too many steps");
    }

    for (const Json& j : (*o)["steps"].array())
    {
        auto s = read(j, &reason);

        if (!s)
        {
            return fail(reason);
        }

        c.m_steps.push_back(std::move(*s));
    }

    if (reason = c.problem(); !reason.empty())
    {
        return fail(reason);
    }

    return c;
}

std::string RootChain::dump() const
{
    Json steps = Json::Array{};

    for (const Step& s : m_steps)
    {
        steps.push(
            Json().set("step", Crypto::toBase64(s.signedBytes)).set("signatures", Signatures{ s.signatures }.toJson()));
    }

    return Json().set("format", 1).set("steps", std::move(steps)).dump(1) + "\n";
}

std::vector<const RootChain::Step*> RootChain::after(std::string_view rootKey) const
{
    std::vector<const Step*> out;

    std::string from(rootKey);
    for (const Step& s : m_steps)
    {
        if (s.from != KeyFingerprint::of(from))
        {
            if (out.empty())
            {
                continue;
            }

            break;
        }

        if (!s.approvedBy(from))
        {
            break;
        }

        out.push_back(&s);
        from = s.key;
    }

    return out;
}

std::string RootChain::add(std::string_view oldSecret, std::string_view newCertificate, std::string_view newSecret)
{
    if (oldSecret.size() != Crypto::kSecretKeyBytes || newSecret.size() != Crypto::kSecretKeyBytes)
    {
        return "a root's private key is not whole";
    }

    const std::string_view oldKey = oldSecret.substr(oldSecret.size() - Crypto::kPublicKeyBytes);
    const std::string_view newKey = newSecret.substr(newSecret.size() - Crypto::kPublicKeyBytes);
    Step s;
    s.from = KeyFingerprint::of(oldKey);
    s.certificate = newCertificate;
    s.key = Trust::rootKeyIn(newCertificate);

    if (s.key != newKey)
    {
        return "the new root's certificate and private key do not belong together";
    }

    s.signedBytes =
        Json().set("format", 1).set("from", s.from).set("certificate", Crypto::toBase64(newCertificate)).dump();

    for (const std::string_view secret : { oldSecret, newSecret })
    {
        const auto by = Signature::make(DocumentKind::Root, s.signedBytes, secret);

        if (!by)
        {
            return "a root's private key is damaged";
        }

        s.signatures.push_back(*by);
    }

    RootChain next = *this;
    next.m_steps.push_back(std::move(s));

    if (std::string bad = next.problem(); !bad.empty())
    {
        return bad;
    }

    *this = std::move(next);
    return {};
}

std::string RootChain::beside(const std::string& policyPath)
{
    const std::size_t slash = policyPath.rfind('/');
    return (slash == std::string::npos ? std::string() : policyPath.substr(0, slash + 1)) + kName;
}

} // namespace updraft
