#include "CatalogReader.h"

#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/model/ApproverLabel.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/Grant.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/Signatures.h"

#include <algorithm>
#include <functional>
#include <set>

namespace updraft
{

bool CatalogReader::only(const base::Json& o, const std::string& what, std::initializer_list<std::string_view> names)
{
    if (!o.isObject())
    {
        return no(what + " is not an object");
    }

    for (const auto& [name, value] : o.object())
    {
        if (std::find(names.begin(), names.end(), name) == names.end())
        {
            return no(what + " has an unknown member '" + ApproverLabel::revealed(name.substr(0, 40)) + "'");
        }
    }

    return true;
}

bool CatalogReader::number(const base::Json& v, const std::string& what, std::int64_t* out)
{
    const auto number = v.integer();

    if (!number || *number < 1 || *number > kMaxNumber)
    {
        return no(what + " is not valid");
    }

    *out = *number;

    return true;
}

bool CatalogReader::time(const base::Json& v, const std::string& what, base::TimePoint* out)
{
    const auto iso = v.isString() ? base::Time::parseIso(v.asString()) : std::nullopt;

    if (!iso || base::Time::toIso(*iso) != v.asString())
    {
        return no(what + " is not a time like 2026-12-23T12:00:00Z");
    }

    *out = *iso;

    return true;
}

bool CatalogReader::list(const base::Json& o, const char* key, const std::string& what, std::size_t max,
                         bool (*valid)(std::string_view), std::vector<std::string>* out)
{
    if (!o.contains(key))
    {
        return true;
    }

    const auto wrong = [&]
    {
        return no(what + ": " + key + " is not valid");
    };

    if (!o[key].isArray() || o[key].size() > max)
    {
        return wrong();
    }

    std::set<std::string> seen;
    for (const base::Json& v : o[key].array())
    {
        if (!v.isString() || !valid(v.asString()) || !seen.insert(v.asString()).second)
        {
            return wrong();
        }

        out->push_back(v.asString());
    }

    return true;
}

bool CatalogReader::text(const base::Json& o, const char* key, const std::string& what, std::size_t max, bool lines,
                         std::string* out)
{
    if (!o.contains(key))
    {
        return true;
    }

    const std::string& one = o[key].asString();

    const bool ok = !one.empty() && base::Text::utf16Length(one) <= max && ApproverLabel::revealed(one) == one &&
                    (lines || one.find_first_of("\n\t") == std::string::npos);
    if (!ok)
    {
        return no(what + ": " + key + " must be " + (lines ? "text" : "one line") + " of at most " +
                  std::to_string(max) + " characters, with no control or invisible ones");
    }

    *out = one;

    return true;
}

bool CatalogReader::flag(const base::Json& o, const char* key, const std::string& what, bool* out)
{
    if (o.contains(key) && !o[key].isBool())
    {
        return no(what + ": " + key + " must be true or false");
    }

    *out = o[key].asBool(*out);

    return true;
}

bool CatalogReader::grant(const base::Json& o, Grant* g)
{
    if (!only(o, "the grant", { "format", "package", "number", "issued", "release", "system", "withdrawn" }))
    {
        return false;
    }

    if (o["format"].integer() != 1)
    {
        return no("it is of a kind this version does not know");
    }

    g->package = o["package"].asString();

    if (!Grant::validId(g->package))
    {
        return no("package is not valid");
    }

    if (!number(o["number"], "number", &g->number) || !time(o["issued"], "issued", &g->issued))
    {
        return false;
    }

    const int kinds = int(o.contains("release")) + int(o.contains("system")) + int(o.contains("withdrawn"));
    if (kinds != 1)
    {
        return no("a grant is for a release or a system package, or withdraws one");
    }

    if (o.contains("withdrawn"))
    {
        return o["withdrawn"].asBool() || no("withdrawn is not valid");
    }

    return o.contains("system") ? system(o["system"], g) : release(o["release"], g);
}

bool CatalogReader::release(const base::Json& o, Grant* g)
{
    g->kind = Grant::Kind::Release;

    if (!only(o, "release", { "repo", "vendor" }))
    {
        return false;
    }

    g->repo = o["repo"].asString();

    if (o.contains("repo") && !validRepo(g->repo))
    {
        return no("repo must be owner/name");
    }

    if (!o.contains("vendor"))
    {
        return true;
    }

    Grant::Vendor vendor;

    const auto licence = [](std::string_view s)
    {
        return !s.empty() && base::Text::utf16Length(s) <= 120 && ApproverLabel::revealed(s) == s &&
               s.find_first_of("\n\t") == std::string_view::npos;
    };

    if (!only(o["vendor"], "vendor", { "hosts", "licenses" }) ||
        !list(o["vendor"], "hosts", "vendor", Grant::kMaxHosts, Grant::validHost, &vendor.hosts) ||
        !list(o["vendor"], "licenses", "vendor", Grant::kMaxLicenses, licence, &vendor.licenses))
    {
        return false;
    }

    g->vendor = std::move(vendor);
    return true;
}

bool CatalogReader::system(const base::Json& o, Grant* g)
{
    g->kind = Grant::Kind::System;

    if (!o.isObject() || o.size() == 0)
    {
        return no("system must name a package for a package manager");
    }

    for (const auto& [manager, name] : o.object())
    {
        const auto& known = Grant::managers();
        if (std::find(known.begin(), known.end(), manager) == known.end())
        {
            return no("system names an unknown package manager");
        }

        if (!name.isString() || !Grant::validSystemName(name.asString()))
        {
            return no("the package's name for " + manager + " is not valid");
        }

        g->names[manager] = name.asString();
    }

    return true;
}

bool CatalogReader::catalog(const base::Json& o, Catalog* c)
{
    if (!only(o, "it",
              { "format", "serial", "issued", "expires", "valid_days", "categories", "collections", "packages" }))
    {
        return false;
    }

    if (o["format"].integer() != 1)
    {
        return no("it is of a kind this version does not know");
    }

    if (!number(o["serial"], "serial", &c->serial) || !time(o["issued"], "issued", &c->issued))
    {
        return false;
    }

    if (o.contains("expires") && !time(o["expires"], "expires", &c->expires.emplace()))
    {
        return false;
    }

    const auto days = o["valid_days"].integer();

    if (o.contains("valid_days") && (!days || *days < 1 || *days > Catalog::kMaxValidDays))
    {
        return no("valid_days is not valid");
    }

    c->validDays = int(days.value_or(0));

    const auto read = [&](const base::Json& v)
    {
        return category(v, c);
    };

    const auto readPackage = [&](const base::Json& v)
    {
        return package(v, c);
    };

    const auto readCollection = [&](const base::Json& v)
    {
        return collection(v, c);
    };

    return each(o, "categories", Catalog::kMaxCategories, read) &&
           each(o, "packages", Catalog::kMaxPackages, readPackage) &&
           each(o, "collections", Catalog::kMaxCollections, readCollection) && together(*c);
}

bool CatalogReader::each(const base::Json& o, const char* key, std::size_t max,
                         const std::function<bool(const base::Json&)>& read)
{
    if (!o.contains(key))
    {
        return true;
    }

    if (!o[key].isArray() || o[key].size() > max)
    {
        return no(std::string(key) + " is not a list of at most " + std::to_string(max));
    }

    return std::all_of(o[key].array().begin(), o[key].array().end(), read);
}

bool CatalogReader::category(const base::Json& o, Catalog* c)
{
    Catalog::Category one;
    one.id = o["id"].asString();

    if (!only(o, "a category", { "id", "name", "parent" }) || !Catalog::validWord(one.id))
    {
        return no("a category's id is not valid");
    }

    if (!name(o, "category " + one.id, &one.name))
    {
        return false;
    }

    if (o.contains("parent") && !Catalog::validWord(one.parent = o["parent"].asString()))
    {
        return no("category " + one.id + ": parent is not valid");
    }

    c->categories.push_back(std::move(one));
    return true;
}

bool CatalogReader::collection(const base::Json& o, Catalog* c)
{
    Catalog::Collection one;
    one.id = o["id"].asString();

    if (!only(o, "a collection", { "id", "name", "summary", "packages" }) || !Catalog::validWord(one.id))
    {
        return no("a collection's id is not valid");
    }

    const std::string what = "collection " + one.id;
    if (!name(o, what, &one.name) || !text(o, "summary", what, 200, false, &one.summary) ||
        !list(o, "packages", what, Catalog::kMaxPackages, Grant::validId, &one.packages))
    {
        return false;
    }

    c->collections.push_back(std::move(one));
    return true;
}

bool CatalogReader::package(const base::Json& o, Catalog* c)
{
    Catalog::Package package;
    package.id = o["id"].asString();

    if (!Grant::validId(package.id))
    {
        return no("a package's id is not valid");
    }

    const std::string& what = package.id;

    if (!only(o, what,
              {
                  "id", "name", "summary", "description", "publisher", "homepage", "category", "tags", "icon",
                  "icon_plain", "platforms", "audience", "listed", "approval", "removable", "grant"
              }))
    {
        return false;
    }

    if (!name(o, what, &package.name) || !text(o, "summary", what, 200, false, &package.summary) ||
        !text(o, "description", what, 8000, true, &package.description) ||
        !text(o, "publisher", what, 100, false, &package.publisher))
    {
        return false;
    }

    package.homepage = o["homepage"].asString();

    if (o.contains("homepage") && !validPage(package.homepage))
    {
        return no(what + ": homepage must be a web address");
    }

    package.category = o["category"].asString();
    package.icon = o["icon"].asString();
    package.iconPlain = o["icon_plain"].asString();

    if (o.contains("category") && !Catalog::validWord(package.category))
    {
        return no(what + ": category is not valid");
    }

    if (o.contains("icon") && !KeyFingerprint::valid(package.icon))
    {
        return no(what + ": icon must be a SHA-256");
    }

    if (o.contains("icon_plain") && (package.icon.empty() || !KeyFingerprint::valid(package.iconPlain)))
    {
        return no(what + ": icon_plain must be a SHA-256, beside icon");
    }

    if (!list(o, "tags", what, Catalog::kMaxTags, Catalog::validWord, &package.tags) ||
        !list(o, "platforms", what, 32, validPlatform, &package.platforms) ||
        !list(o, "audience", what, Catalog::kMaxAudience, Catalog::validWord, &package.audience))
    {
        return false;
    }

    if (!flag(o, "listed", what, &package.listed) || !flag(o, "approval", what, &package.approval) ||
        !flag(o, "removable", what, &package.removable) || !granted(o["grant"], &package))
    {
        return false;
    }

    c->packages.push_back(std::move(package));
    return true;
}

bool CatalogReader::granted(const base::Json& o, Catalog::Package* p)
{
    if (!only(o, p->id + ": grant", { "text", "signatures" }))
    {
        return false;
    }

    std::string why;
    const auto grant = Grant::parse(o["text"].asString(), &why);
    const auto signatures = grant ? Signatures::read(o["signatures"], &why) : std::nullopt;

    if (!signatures)
    {
        return no(p->id + ": its grant: " + why);
    }

    if (grant->package != p->id)
    {
        return no(p->id + ": its grant is for " + grant->package);
    }

    p->grant = o["text"].asString();
    p->grantSignatures = signatures->dump();
    return true;
}

bool CatalogReader::hasAll(const Catalog::Collection& collection, const std::set<std::string>& packages)
{
    for (const std::string& id : collection.packages)
    {
        if (!packages.count(id))
        {
            return no("collection " + collection.id + ": there is no package " + id);
        }
    }

    return true;
}

bool CatalogReader::together(const Catalog& c)
{
    if (!different(c.packages, "packages") || !different(c.categories, "categories") ||
        !different(c.collections, "collections"))
    {
        return false;
    }

    std::set<std::string> top;
    std::set<std::string> categories;
    std::set<std::string> packages;

    for (const auto& one : c.categories)
    {
        (one.parent.empty() ? top : categories).insert(one.id);
    }

    for (const auto& one : c.categories)
    {
        if (!one.parent.empty() && !top.count(one.parent))
        {
            return no("category " + one.id + " belongs under one that is at the top");
        }
    }

    categories.insert(top.begin(), top.end());

    for (const auto& package : c.packages)
    {
        if (!package.category.empty() && !categories.count(package.category))
        {
            return no(package.id + ": there is no category " + package.category);
        }

        packages.insert(package.id);
    }

    for (const auto& one : c.collections)
    {
        if (!hasAll(one, packages))
        {
            return false;
        }
    }

    return true;
}

} // namespace updraft
