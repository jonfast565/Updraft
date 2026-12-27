#include "updraft/model/StepBack.h"

#include "updraft/base/Json.h"
#include "updraft/model/PackagePolicy.h"
#include "updraft/model/Signatures.h"

namespace updraft
{

using base::Json;
using base::Time;

namespace
{

std::optional<base::TimePoint> time(const Json& v)
{
    const auto t = v.isString() ? Time::parseIso(v.asString()) : std::nullopt;
    return t && Time::toIso(*t) == v.asString() ? t : std::nullopt;
}

}

bool StepBack::validVersion(const Json& v)
{
    return v.isString() && PackagePolicy::validVersion(v.asString()) && v.asString() != "latest";
}

std::string StepBack::dump() const
{
    return Json()
        .set("format", 1)
        .set("product", product)
        .set("from", from)
        .set("to", to)
        .set("issued", Time::toIso(issued))
        .set("until", Time::toIso(until))
        .dump();
}

std::optional<StepBack> StepBack::parse(std::string_view json, std::string* why)
{
    const auto fail = [why](const char* text)
    {
        if (why)
        {
            *why = std::string("step back: ") + text;
        }

        return std::nullopt;
    };

    const auto o = json.size() > kMaxBytes ? std::nullopt : Json::parse(json);

    if (!o || !o->isObject())
    {
        return fail("it is not a small JSON object");
    }

    if ((*o)["format"].integer() != 1 || o->size() != 6)
    {
        return fail("it is of a kind this version does not know");
    }

    StepBack s;
    s.product = (*o)["product"].asString();

    if (s.product.empty() || s.product.size() > 200)
    {
        return fail("product is not valid");
    }

    if (!validVersion((*o)["from"]) || !validVersion((*o)["to"]) || (*o)["from"].asString() == (*o)["to"].asString())
    {
        return fail("from and to must be two versions");
    }

    s.from = (*o)["from"].asString();
    s.to = (*o)["to"].asString();
    const auto issued = time((*o)["issued"]);
    const auto until = time((*o)["until"]);

    if (!issued || !until || *until <= *issued || *until > *issued + std::chrono::hours(24 * kMaxDays))
    {
        return fail("it must end within 90 days");
    }

    s.issued = *issued;
    s.until = *until;
    return s;
}

std::optional<CarriedStepBack> StepBack::sign(StepBack what, std::string_view secretKey, std::string* why)
{
    CarriedStepBack out
    {
        what.dump(),
        {}
    };

    if (!parse(out.document, why))
    {
        return std::nullopt;
    }

    out.signatures = Signatures::file(DocumentKind::StepBack, out.document, secretKey);

    if (!out.signatures.empty())
    {
        return out;
    }

    if (why)
    {
        *why = "that isn't an approval key";
    }

    return std::nullopt;
}

} // namespace updraft
