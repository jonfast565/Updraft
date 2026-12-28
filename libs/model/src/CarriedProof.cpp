#include "updraft/model/CarriedProof.h"

#include "updraft/base/Json.h"
#include "updraft/model/RootChain.h"
#include "updraft/model/Signatures.h"
#include "updraft/model/Trust.h"

#include <algorithm>

namespace updraft
{

using base::Json;
using base::Time;

std::string CarriedProof::signedText(std::string_view at, std::string_view text)
{
    return std::string(at) + "\n" + std::string(text);
}

std::optional<CarriedProof> CarriedProof::no(std::string* why, std::string reason)
{
    *why = std::move(reason);

    return std::nullopt;
}

std::string CarriedProof::make(DocumentKind kind, std::string_view text, std::string_view secretKey, const Files& files,
                               base::TimePoint now)
{
    const std::string at = Time::toIso(now);
    const auto signature = Signature::make(kind, signedText(at, text), secretKey);

    if (!signature)
    {
        return {};
    }

    Json json = Json()
                    .set("format", 1)
                    .set("signed", at)
                    .set("text", std::string(text))
                    .set("signatures", Signatures{ { *signature } }.toJson());

    json.set("trust", files.trust).set("trust_signature", files.signature);

    if (!files.roots.empty())
    {
        json.set("roots", files.roots);
    }

    return json.dump() + "\n";
}

std::optional<CarriedProof> CarriedProof::check(DocumentKind kind, std::string_view right, std::string_view proof,
                                                std::string_view rootKey, std::string* why)
{
    const auto o = proof.size() <= kMaxBytes ? Json::parse(proof) : std::nullopt;

    if (!o || !o->isObject() || (*o)["format"].integer() != 1 || !(*o)["text"].isString() || !(*o)["trust"].isString())
    {
        return no(why, "it is not approved");
    }

    const std::string approvedAt = (*o)["signed"].asString();
    const auto at = Time::parseIso(approvedAt);
    std::string bad;
    const auto signatures = Signatures::read((*o)["signatures"], &bad);

    if (!at || !signatures)
    {
        return no(why, at ? bad : "it does not say when it was approved");
    }

    Trust trust
    {
        std::string(rootKey)
    };

    if (trust.take((*o)["trust"].asString(), (*o)["trust_signature"].asString(), &bad, (*o)["roots"].asString()) !=
        Trust::Taken::Changed)
    {
        return no(why, "its trust file is refused: " + bad);
    }

    const std::string text = (*o)["text"].asString();
    const Trust::Verdict verdict = trust.approversOf(kind, signedText(approvedAt, text), signatures->list, *at);

    if (!verdict.ok())
    {
        return no(why, verdict.error);
    }

    const auto matches = [&](const Account* a)
    {
        return a->allMachines && a->allows(right);
    };

    const auto may = std::find_if(verdict.approvers.begin(), verdict.approvers.end(), matches);

    if (may == verdict.approvers.end())
    {
        return no(why, verdict.approvers.front()->name() + " may not approve this for every machine");
    }

    CarriedProof out;
    out.text = text;
    out.signer = (*may)->id;
    out.at = *at;

    return out;
}

std::string CarriedProof::textOf(std::string_view proof)
{
    const auto o = proof.size() <= kMaxBytes ? Json::parse(proof) : std::nullopt;

    return o && (*o)["text"].isString() && (*o)["trust"].isString() ? (*o)["text"].asString() : std::string(proof);
}

} // namespace updraft
