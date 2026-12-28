#include "updraft/certs/RenewalRound.h"

#include "updraft/model/Catalog.h"
#include "updraft/model/Grant.h"

#include <algorithm>

namespace updraft::certs
{

using base::Json;

std::optional<RenewalRound> RenewalRound::parse(const Json& o, std::string* why)
{
    const auto fail = [why](const char* text)
    {
        if (why)
        {
            *why = text;
        }

        return std::nullopt;
    };

    const Json& trust = o["trust"];
    const Json& requests = o["requests"];
    const Json& releases = o["releases"];

    if (!o.isObject() || o["format"].integer() != 1 || !trust.isObject() || !requests.isArray() || !releases.isArray())
    {
        return fail("it holds no requests for certificates");
    }

    if (requests.size() > kMaxRequests || releases.size() > kMaxReleases || o["grants"].size() > Catalog::kMaxPackages)
    {
        return fail("it holds too much");
    }

    RenewalRound round;
    round.json = trust["file"].asString();
    round.signature = trust["signature"].asString();
    round.roots = trust["roots"].asString();
    round.leftOut = o["left_out"].asInt();

    for (const Json& one : requests.array())
    {
        if (auto renewal = Renewal::parse(one.asString(), nullptr))
        {
            round.requests.push_back(std::move(*renewal));
            round.texts.push_back(one.asString());
        }
    }

    for (const Json& one : releases.array())
    {
        round.releases.push_back({ one["file"].asString(), one["signature"].asString() });
    }

    for (const Json& one : o["grants"].array())
    {
        round.releases.push_back({ one["file"].asString(), one["signature"].asString(), DocumentKind::Grant });
    }

    return round;
}

void RenewalRound::addGrants(std::string_view catalog)
{
    const auto parsedCatalog = Catalog::parse(catalog, nullptr);

    if (!parsedCatalog)
    {
        return;
    }

    for (const Catalog::Package& p : parsedCatalog->packages)
    {
        releases.push_back({ p.grant, p.grantSignatures, DocumentKind::Grant });
    }
}

Json RenewalRound::toJson() const
{
    Json trust = Json().set("file", json).set("signature", signature);
    Json asked = Json::Array{};
    Json approvedOnes = Json::Array{};
    Json grants = Json::Array{};

    if (!roots.empty())
    {
        trust.set("roots", roots);
    }

    for (const std::string& t : texts)
    {
        asked.push(t);
    }

    for (const TrustEditor::Manifest& m : releases)
    {
        (m.kind == DocumentKind::Grant ? grants : approvedOnes)
            .push(Json().set("file", m.json).set("signature", m.signature));
    }

    return Json()
        .set("format", 1)
        .set("trust", std::move(trust))
        .set("requests", std::move(asked))
        .set("releases", std::move(approvedOnes))
        .set("grants", std::move(grants))
        .set("left_out", leftOut);
}

std::optional<TrustEditor> RenewalRound::edit(Issuer root, const Trust& known, std::string* why) const
{
    const auto fail = [why](std::string text)
    {
        *why = std::move(text);

        return std::nullopt;
    };

    Trust now = known;

    if (json.empty() && now.file())
    {
        return fail("there is no trust file there, but this computer knows one");
    }

    if (!json.empty() && now.take(json, signature, why, roots) == Trust::Taken::Refused)
    {
        return std::nullopt;
    }

    if (!json.empty() && now.json() != json)
    {
        return fail("the trust file there is older than the one this computer knows (" + std::to_string(now.serial()) +
                    "). Find out why before you change it");
    }

    if (now.file() && now.root() != root.certificate().key())
    {
        return fail("that is not the fleet's present root");
    }

    return TrustEditor::open(std::move(root), json, signature, why);
}

RenewalRound::Done RenewalRound::renewAll(TrustEditor* editor, Issuer::Validity v) const
{
    Done done;

    const auto states = Renewal::states(requests, editor->file());
    for (std::size_t i = 0; i < requests.size(); ++i)
    {
        const Renewal& renewal = requests[i];

        if (states[i] != Renewal::State::Ready || editor->file().holder(renewal.fingerprint()))
        {
            continue;
        }

        TrustEditor next = *editor;
        const int kept = next.keepReleasesOf(renewal.account(), releases);
        const Account* account = editor->file().find(renewal.account());
        Issuer::Validity lasts = v;

        if (account && account->isShort())
        {
            lasts.until = std::min(v.until, v.from + Account::kShort);
        }

        if (std::string bad = next.renew(renewal, lasts); !bad.empty())
        {
            done.refused.push_back(renewal.account() + ": " + bad);
            continue;
        }

        *editor = std::move(next);

        done.renewed.push_back(renewal.account());
        done.kept += kept;
    }

    return done;
}

Json RenewalRound::answer(const TrustEditor::Signed& next, const std::string& rootsNow) const
{
    Json json = Json().set("base", seenAs()).set("file", next.json).set("signature", next.signature);

    return rootsNow.empty() ? json : json.set("roots", rootsNow);
}

} // namespace updraft::certs
