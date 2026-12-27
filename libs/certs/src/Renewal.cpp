#include "updraft/certs/Renewal.h"

#include "updraft/base/Json.h"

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
        const auto s = Signature::make(DocumentKind::Request, pem, presentSecret);

        if (!s)
        {
            return {};
        }

        signatures = Signatures{ { *s } }.toJson();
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

    const auto o = Json::parse(text);

    if (!o)
    {
        auto bare = Request::parse(text, why);
        return bare ? std::optional(Renewal(std::move(*bare))) : std::nullopt;
    }

    if (!o->isObject() || o->size() != 3 || (*o)["format"].integer() != 1 || !(*o)["request"].isString() ||
        !(*o)["signatures"].isArray())
    {
        return fail("it is not a request");
    }

    auto request = Request::parse((*o)["request"].asString(), why);

    if (!request)
    {
        return std::nullopt;
    }

    Renewal r(std::move(*request));
    r.m_pem = (*o)["request"].asString();

    if ((*o)["signatures"].size() == 0)
    {
        return r;
    }

    auto signatures = Signatures::read((*o)["signatures"], why);

    if (!signatures)
    {
        return std::nullopt;
    }

    r.m_signatures = std::move(signatures->list);
    return r;
}

std::string Renewal::fingerprint() const
{
    return KeyFingerprint::of(m_request.key());
}

const AccountCertificate* Renewal::provenBy(const TrustFile& file) const
{
    const Account* a = file.find(account());

    if (!a)
    {
        return nullptr;
    }

    for (const AccountCertificate& c : a->certificates)
    {
        for (const Signature& s : m_signatures)
        {
            if (s.verify(DocumentKind::Request, m_pem, c.key))
            {
                return &c;
            }
        }
    }

    return nullptr;
}

std::vector<Renewal::State> Renewal::states(const std::vector<Renewal>& waiting, const TrustFile& file)
{
    const auto state = [&](const Renewal& r)
    {
        const Account* a = file.find(r.account());

        const Account* holder = file.holder(r.fingerprint());
        if (holder)
        {
            return holder == a ? State::Granted : State::Rival;
        }

        const bool rival = std::any_of(waiting.begin(), waiting.end(),
                                       [&](const Renewal& o)
                                       {
                                           return o.account() == r.account() && o.fingerprint() != r.fingerprint() &&
                                                  !file.holder(o.fingerprint());
                                       });
        if (rival)
        {
            return State::Rival;
        }

        return !a                                     ? State::NewAccount
               : !r.provenBy(file)                    ? State::NoProof
               : a->kind == Account::Kind::Automation ? State::Alone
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
