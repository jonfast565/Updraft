#include "updraft/model/Catalog.h"

#include "CatalogReader.h"
#include "CatalogText.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/model/ApproverLabel.h"
#include "updraft/model/Grant.h"
#include "updraft/model/Signatures.h"

#include <algorithm>

namespace updraft
{

using base::Json;
using base::Time;

bool Catalog::validWord(std::string_view word)
{
    const auto matches = [](char c)
    {
        return CatalogReader::isAlnum(c) || c == '.' || c == '_' || c == '-';
    };

    return !word.empty() && word.size() <= 40 && CatalogReader::isAlnum(word[0]) &&
           std::all_of(word.begin(), word.end(), matches);
}

bool Catalog::Package::runsOn(std::string_view platform) const
{
    return platforms.empty() || std::find(platforms.begin(), platforms.end(), platform) != platforms.end();
}

bool Catalog::Package::isFor(const std::vector<std::string>& groups) const
{
    const auto matches = [&](const std::string& a)
    {
        return std::find(groups.begin(), groups.end(), a) != groups.end();
    };

    return audience.empty() || std::any_of(audience.begin(), audience.end(), matches);
}

const Catalog::Package* Catalog::find(std::string_view id) const
{
    const auto hasId = [&](const Package& p)
    {
        return p.id == id;
    };

    const auto it = std::find_if(packages.begin(), packages.end(), hasId);

    return it == packages.end() ? nullptr : &*it;
}

const Catalog::Category* Catalog::category(std::string_view id) const
{
    const auto hasId = [&](const Category& c)
    {
        return c.id == id;
    };

    const auto it = std::find_if(categories.begin(), categories.end(), hasId);

    return it == categories.end() ? nullptr : &*it;
}

std::string Catalog::beside(const std::string& policyPath)
{
    const auto slash = policyPath.rfind('/');

    return slash == std::string::npos ? kName : policyPath.substr(0, slash + 1) + kName;
}

std::optional<Catalog> Catalog::parse(std::string_view json, std::string* why)
{
    Catalog catalog;
    CatalogReader reader;

    const auto o = json.size() <= kMaxBytes ? Json::parse(json, &reader.bad) : std::nullopt;
    if (o && reader.catalog(*o, &catalog))
    {
        return catalog;
    }

    if (why)
    {
        *why = reader.bad.empty() ? "it is too large" : reader.bad;
    }

    return std::nullopt;
}

std::string Catalog::problem() const
{
    std::string why;

    return parse(dump(), &why) ? std::string() : why;
}

Json Catalog::packageJson(const Package& package)
{
    Json one = Json().set("id", package.id).set("name", package.name);

    for (const auto& [key, value] :
    {
        std::pair{ "summary", &package.summary },
        { "description", &package.description },
        { "publisher", &package.publisher },
        { "homepage", &package.homepage },
        { "category", &package.category },
        { "icon", &package.icon },
        { "icon_plain", &package.iconPlain }
    })
    {
        CatalogText::put(&one, key, *value);
    }

    for (const auto& [key, value] :
         { std::pair{ "tags", &package.tags }, { "platforms", &package.platforms }, { "audience", &package.audience } })
    {
        CatalogText::put(&one, key, *value);
    }

    if (!package.listed)
    {
        one.set("listed", false);
    }

    if (package.approval)
    {
        one.set("approval", true);
    }

    if (!package.removable)
    {
        one.set("removable", false);
    }

    const auto signatures = Signatures::parse(package.grantSignatures, nullptr);

    one.set(
        "grant",
        Json().set("text", package.grant).set("signatures", signatures ? signatures->toJson() : Json(Json::Array{})));
    return one;
}

std::string Catalog::dump() const
{
    Json json = Json().set("format", 1).set("serial", serial).set("issued", Time::toIso(issued));

    if (expires)
    {
        json.set("expires", Time::toIso(*expires));
    }

    if (validDays > 0)
    {
        json.set("valid_days", validDays);
    }

    Json all = Json::Array{};

    for (const Category& c : categories)
    {
        Json one = Json().set("id", c.id).set("name", c.name);

        CatalogText::put(&one, "parent", c.parent);
        all.push(std::move(one));
    }

    if (all.size() > 0)
    {
        json.set("categories", std::exchange(all, Json::Array{}));
    }

    for (const Collection& c : collections)
    {
        Json one = Json().set("id", c.id).set("name", c.name);

        CatalogText::put(&one, "summary", c.summary);
        CatalogText::put(&one, "packages", c.packages);
        all.push(std::move(one));
    }

    if (all.size() > 0)
    {
        json.set("collections", std::exchange(all, Json::Array{}));
    }

    for (const Package& package : packages)
    {
        all.push(packageJson(package));
    }

    return json.set("packages", std::move(all)).dump(1) + "\n";
}

std::optional<Grant> Catalog::grantOf(const Package& p, const Trust& trust, std::string_view machineId,
                                      base::TimePoint now, std::string* why)
{
    const std::string bad =
        machineId.empty()
            ? trust.vouched(DocumentKind::Grant, Right::kGrant, p.grant, p.grantSignatures, now)
            : trust.verify(DocumentKind::Grant, Right::kGrant, p.grant, p.grantSignatures, machineId, now);
    if (!bad.empty())
    {
        if (why)
        {
            *why = bad;
        }

        return std::nullopt;
    }

    return grantIn(p, why);
}

std::optional<Grant> Catalog::grantIn(const Package& p, std::string* why)
{
    auto grant = Grant::parse(p.grant, why);

    if (grant && grant->package != p.id)
    {
        if (why)
        {
            *why = "its grant is for " + grant->package;
        }

        return std::nullopt;
    }

    return grant;
}

} // namespace updraft
