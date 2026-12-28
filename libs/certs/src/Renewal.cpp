#include "updraft/certs/Renewal.h"

#include "updraft/base/Json.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/Signatures.h"

#include <algorithm>

namespace updraft::certs
{

using base::Json;

std::string Renewal::make(const std::string& id, std::string_view newSecret, std::string_view presentSecret)
{
    const std::string pem = Request::make(id, newSecret);

    if (pem.empty())
    {
        return {};
    }

    Json signatures = Json::Array{};

    if (!presentSecret.empty())
    {
        const auto signature = Signature::make(DocumentKind::Request, pem, presentSecret);

        if (!signature)
        {
            return {};
        }

        signatures = Signatures{ { *signature } }.toJson();
    }

    return Json().set("format", 1).set("request", pem).set("signatures", std::move(signatures)).dump(1) + "\n";
}

std::optional<Renewal> Renewal::parse(std::string_view text, std::string* why)
{
    const auto fail = [why](const char* about)
    {
        if (why)
        {
            *why = about;
        }

        return std::nullopt;
    };

    if (text.size() > kMaxBytes)
    {
        return fail("the request is too big");
    }

    const auto parsed = Json::parse(text);

    if (!parsed)
    {
        auto bare = Request::parse(text, why);

        return bare ? std::optional(Renewal(std::move(*bare))) : std::nullopt;
    }

    if (!parsed->isObject() || parsed->size() != 3 || (*parsed)["format"].integer() != 1 ||
        !(*parsed)["request"].isString() || !(*parsed)["signatures"].isArray())
    {
        return fail("it is not a request");
    }

    auto request = Request::parse((*parsed)["request"].asString(), why);

    if (!request)
    {
        return std::nullopt;
    }

    Renewal renewal(std::move(*request));
    renewal.m_pem = (*parsed)["request"].asString();

    if ((*parsed)["signatures"].size() == 0)
    {
        return renewal;
    }

    auto signatures = Signatures::read((*parsed)["signatures"], why);

    if (!signatures)
    {
        return std::nullopt;
    }

    renewal.m_signatures = std::move(signatures->list);
    return renewal;
}

std::string Renewal::fingerprint() const
{
    return KeyFingerprint::of(m_request.key());
}

const AccountCertificate* Renewal::provenBy(const TrustFile& file) const
{
    const Account* found = file.find(account());

    if (!found)
    {
        return nullptr;
    }

    for (const AccountCertificate& certificate : found->certificates)
    {
        const auto isBy = [&](const Signature& signature)
        {
            return signature.verify(DocumentKind::Request, m_pem, certificate.key);
        };

        if (std::ranges::any_of(m_signatures, isBy))
        {
            return &certificate;
        }
    }

    return nullptr;
}

std::vector<Renewal::State> Renewal::states(const std::vector<Renewal>& waiting, const TrustFile& file)
{
    const auto state = [&](const Renewal& r)
    {
        const Account* account = file.find(r.account());

        const Account* holder = file.holder(r.fingerprint());
        if (holder)
        {
            return holder == account ? State::Granted : State::Rival;
        }

        const auto matches = [&](const Renewal& o)
        {
            return o.account() == r.account() && o.fingerprint() != r.fingerprint() && !file.holder(o.fingerprint());
        };

        const bool rival = std::ranges::any_of(waiting, matches);
        if (rival)
        {
            return State::Rival;
        }

        return !account                                     ? State::NewAccount
               : !r.provenBy(file)                          ? State::NoProof
               : account->kind == Account::Kind::Automation ? State::Alone
                                                            : State::Ready;
    };

    std::vector<State> out;

    for (const Renewal& r : waiting)
    {
        out.push_back(state(r));
    }

    return out;
}

} // namespace updraft::certs
