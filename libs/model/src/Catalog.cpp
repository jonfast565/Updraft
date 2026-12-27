#include "updraft/model/Catalog.h"

#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/model/ApproverLabel.h"

#include <algorithm>
#include <functional>
#include <set>

namespace updraft
{

using base::Json;
using base::Text;
using base::Time;

namespace
{

constexpr std::int64_t kMaxNumber = std::int64_t(1) << 53;

bool isDigit(char c)
{
    return c >= '0' && c <= '9';
}

bool isLower(char c)
{
    return c >= 'a' && c <= 'z';
}

bool isAlnum(char c)
{
    return isDigit(c) || isLower(c) || (c >= 'A' && c <= 'Z');
}

// A letter or digit, then those and `more`.
bool plain(std::string_view s, std::size_t max, std::string_view more)
{
    return !s.empty() && s.size() <= max && isAlnum(s[0]) &&
           std::all_of(s.begin(), s.end(),
                       [more](char c)
                       {
                           return isAlnum(c) || more.find(c) != std::string_view::npos;
                       });
}

bool validRepo(std::string_view s)
{
    const auto slash = s.find('/');
    return slash != std::string_view::npos && plain(s.substr(0, slash), 100, "._-") &&
           plain(s.substr(slash + 1), 100, "._-");
}

bool validPage(std::string_view s)
{
    const auto url = s.size() <= 500 ? base::Url::parse(s) : std::nullopt;
    return url && (url->scheme() == "https" || url->scheme() == "http") && !url->host().empty() &&
           url->userInfo().empty();
}

bool validPlatform(std::string_view s)
{
    return plain(s, 40, "-_.") && !isDigit(s[0]);
}

Json texts(const std::vector<std::string>& all)
{
    Json a = Json::Array{};

    for (const std::string& s : all)
    {
        a.push(s);
    }

    return a;
}

// Reads one document; the first thing that is wrong stops it and is what the caller hears.
class Reader
{
public:
    std::string bad;

    bool no(std::string text)
    {
        if (bad.empty())
        {
            bad = std::move(text);
        }

        return false;
    }

    bool only(const Json& o, const std::string& what, std::initializer_list<std::string_view> names)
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

    bool number(const Json& v, const std::string& what, std::int64_t* out)
    {
        const auto n = v.integer();

        if (!n || *n < 1 || *n > kMaxNumber)
        {
            return no(what + " is not valid");
        }

        *out = *n;
        return true;
    }

    bool time(const Json& v, const std::string& what, base::TimePoint* out)
    {
        const auto t = v.isString() ? Time::parseIso(v.asString()) : std::nullopt;

        if (!t || Time::toIso(*t) != v.asString())
        {
            return no(what + " is not a time like 2026-12-23T12:00:00Z");
        }

        *out = *t;
        return true;
    }

    // An optional list of different words.
    bool list(const Json& o, const char* key, const std::string& what, std::size_t max, bool (*valid)(std::string_view),
              std::vector<std::string>* out)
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
        for (const Json& v : o[key].array())
        {
            if (!v.isString() || !valid(v.asString()) || !seen.insert(v.asString()).second)
            {
                return wrong();
            }

            out->push_back(v.asString());
        }

        return true;
    }

    // An optional text of at most `max` UTF-16 units that shows all it holds.
    bool text(const Json& o, const char* key, const std::string& what, std::size_t max, bool lines, std::string* out)
    {
        if (!o.contains(key))
        {
            return true;
        }

        const std::string& s = o[key].asString();

        const bool ok = !s.empty() && Text::utf16Length(s) <= max && ApproverLabel::revealed(s) == s &&
                        (lines || s.find_first_of("\n\t") == std::string::npos);
        if (!ok)
        {
            return no(what + ": " + key + " must be " + (lines ? "text" : "one line") + " of at most " +
                      std::to_string(max) + " characters, with no control or invisible ones");
        }

        *out = s;
        return true;
    }

    bool flag(const Json& o, const char* key, const std::string& what, bool* out)
    {
        if (o.contains(key) && !o[key].isBool())
        {
            return no(what + ": " + key + " must be true or false");
        }

        *out = o[key].asBool(*out);
        return true;
    }

    bool name(const Json& o, const std::string& what, std::string* out)
    {
        *out = o["name"].asString();
        return ApproverLabel::valid(*out) ||
               no(what + ": name must be one line of 1 to 60 characters, with no control or invisible ones");
    }

    // ---- a grant ----

    bool grant(const Json& o, Grant* g)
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

    bool release(const Json& o, Grant* g)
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

        Grant::Vendor v;
        const auto licence = [](std::string_view s)
        {
            return !s.empty() && Text::utf16Length(s) <= 120 && ApproverLabel::revealed(s) == s &&
                   s.find_first_of("\n\t") == std::string_view::npos;
        };

        if (!only(o["vendor"], "vendor", { "hosts", "licenses" }) ||
            !list(o["vendor"], "hosts", "vendor", Grant::kMaxHosts, Grant::validHost, &v.hosts) ||
            !list(o["vendor"], "licenses", "vendor", Grant::kMaxLicenses, licence, &v.licenses))
        {
            return false;
        }

        g->vendor = std::move(v);
        return true;
    }

    bool system(const Json& o, Grant* g)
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

    // ---- the catalogue ----

    bool catalog(const Json& o, Catalog* c)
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
        return each(o, "categories", Catalog::kMaxCategories,
                    [&](const Json& v)
                    {
                        return category(v, c);
                    }) &&
               each(o, "packages", Catalog::kMaxPackages,
                    [&](const Json& v)
                    {
                        return package(v, c);
                    }) &&
               each(o, "collections", Catalog::kMaxCollections,
                    [&](const Json& v)
                    {
                        return collection(v, c);
                    }) &&
               together(*c);
    }

private:
    bool each(const Json& o, const char* key, std::size_t max, const std::function<bool(const Json&)>& read)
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

    bool category(const Json& o, Catalog* c)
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

    bool collection(const Json& o, Catalog* c)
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

    bool package(const Json& o, Catalog* c)
    {
        Catalog::Package p;
        p.id = o["id"].asString();

        if (!Grant::validId(p.id))
        {
            return no("a package's id is not valid");
        }

        const std::string& what = p.id;

        if (!only(o, what,
                  {
                      "id", "name", "summary", "description", "publisher", "homepage", "category", "tags", "icon",
                      "icon_plain", "platforms", "audience", "listed", "approval", "removable", "grant"
                  }))
        {
            return false;
        }

        if (!name(o, what, &p.name) || !text(o, "summary", what, 200, false, &p.summary) ||
            !text(o, "description", what, 8000, true, &p.description) ||
            !text(o, "publisher", what, 100, false, &p.publisher))
        {
            return false;
        }

        p.homepage = o["homepage"].asString();

        if (o.contains("homepage") && !validPage(p.homepage))
        {
            return no(what + ": homepage must be a web address");
        }

        p.category = o["category"].asString();
        p.icon = o["icon"].asString();
        p.iconPlain = o["icon_plain"].asString();

        if (o.contains("category") && !Catalog::validWord(p.category))
        {
            return no(what + ": category is not valid");
        }

        if (o.contains("icon") && !KeyFingerprint::valid(p.icon))
        {
            return no(what + ": icon must be a SHA-256");
        }

        if (o.contains("icon_plain") && (p.icon.empty() || !KeyFingerprint::valid(p.iconPlain)))
        {
            return no(what + ": icon_plain must be a SHA-256, beside icon");
        }

        if (!list(o, "tags", what, Catalog::kMaxTags, Catalog::validWord, &p.tags) ||
            !list(o, "platforms", what, 32, validPlatform, &p.platforms) ||
            !list(o, "audience", what, Catalog::kMaxAudience, Catalog::validWord, &p.audience))
        {
            return false;
        }

        if (!flag(o, "listed", what, &p.listed) || !flag(o, "approval", what, &p.approval) ||
            !flag(o, "removable", what, &p.removable) || !granted(o["grant"], &p))
        {
            return false;
        }

        c->packages.push_back(std::move(p));
        return true;
    }

    // Only that there is one for this package: whose signature counts is another question, with an answer for each machine.
    bool granted(const Json& o, Catalog::Package* p)
    {
        if (!only(o, p->id + ": grant", { "text", "signatures" }))
        {
            return false;
        }

        std::string why;
        const auto g = Grant::parse(o["text"].asString(), &why);
        const auto signatures = g ? Signatures::read(o["signatures"], &why) : std::nullopt;

        if (!signatures)
        {
            return no(p->id + ": its grant: " + why);
        }

        if (g->package != p->id)
        {
            return no(p->id + ": its grant is for " + g->package);
        }

        p->grant = o["text"].asString();
        p->grantSignatures = signatures->dump();
        return true;
    }

    template <class List>
    bool different(const List& all, const std::string& what)
    {
        std::set<std::string> ids;
        for (const auto& one : all)
        {
            if (!ids.insert(Text::lower(one.id)).second)
            {
                return no("there are two " + what + " " + one.id);
            }
        }

        return true;
    }

    // What can only be said about all of it together.
    bool together(const Catalog& c)
    {
        if (!different(c.packages, "packages") || !different(c.categories, "categories") ||
            !different(c.collections, "collections"))
        {
            return false;
        }

        std::set<std::string> top, categories, packages;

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

        for (const auto& p : c.packages)
        {
            if (!p.category.empty() && !categories.count(p.category))
            {
                return no(p.id + ": there is no category " + p.category);
            }

            packages.insert(p.id);
        }

        for (const auto& one : c.collections)
        {
            for (const std::string& id : one.packages)
            {
                if (!packages.count(id))
                {
                    return no("collection " + one.id + ": there is no package " + id);
                }
            }
        }

        return true;
    }
};

// Only what is not as it is by itself.
void put(Json* o, const char* key, const std::string& value)
{
    if (!value.empty())
    {
        o->set(key, value);
    }
}

void put(Json* o, const char* key, const std::vector<std::string>& value)
{
    if (!value.empty())
    {
        o->set(key, texts(value));
    }
}

} // namespace

// ---- Grant --------------------------------------------------------------------------------------------------------------------------

bool Grant::validId(std::string_view id)
{
    return plain(id, 80, "._-") && id.back() != '.' && id.find("..") == std::string_view::npos;
}

bool Grant::validSystemName(std::string_view name)
{
    return plain(name, 128, "+._-") && name.back() != '-';
}

bool Grant::validHost(std::string_view host)
{
    return plain(host, 253, ".-") && std::none_of(host.begin(), host.end(),
                                                  [](char c)
                                                  {
                                                      return c >= 'A' && c <= 'Z';
                                                  });
}

const std::vector<std::string>& Grant::managers()
{
    static const std::vector<std::string> all{ "apt", "dnf", "yum", "zypper", "brew", "winget", "pkgman" };
    return all;
}

std::string Grant::systemName(std::string_view manager) const
{
    const auto it = names.find(std::string(manager));
    return it == names.end() ? std::string() : it->second;
}

std::string Grant::dump() const
{
    Json o = Json().set("format", 1).set("package", package).set("number", number).set("issued", Time::toIso(issued));

    if (kind == Kind::Withdrawn)
    {
        return o.set("withdrawn", true).dump();
    }

    Json what = Json::Object{};

    if (kind == Kind::System)
    {
        for (const auto& [manager, name] : names)
        {
            what.set(manager, name);
        }

        return o.set("system", std::move(what)).dump();
    }

    put(&what, "repo", repo);

    if (vendor)
    {
        Json v = Json::Object{};
        put(&v, "hosts", vendor->hosts);
        put(&v, "licenses", vendor->licenses);
        what.set("vendor", std::move(v));
    }

    return o.set("release", std::move(what)).dump();
}

std::optional<Grant> Grant::parse(std::string_view json, std::string* why)
{
    Grant g;
    Reader r;

    const auto o = json.size() <= kMaxBytes ? Json::parse(json, &r.bad) : std::nullopt;
    if (o && r.grant(*o, &g))
    {
        return g;
    }

    if (why)
    {
        *why = r.bad.empty() ? "it is too large" : r.bad;
    }

    return std::nullopt;
}

// ---- Catalog ------------------------------------------------------------------------------------------------------------------------

bool Catalog::validWord(std::string_view word)
{
    return !word.empty() && word.size() <= 40 && isAlnum(word[0]) &&
           std::all_of(word.begin(), word.end(),
                       [](char c)
                       {
                           return isAlnum(c) || c == '.' || c == '_' || c == '-';
                       });
}

bool Catalog::Package::runsOn(std::string_view platform) const
{
    return platforms.empty() || std::find(platforms.begin(), platforms.end(), platform) != platforms.end();
}

bool Catalog::Package::isFor(const std::vector<std::string>& groups) const
{
    return audience.empty() || std::any_of(audience.begin(), audience.end(),
                                           [&](const std::string& a)
                                           {
                                               return std::find(groups.begin(), groups.end(), a) != groups.end();
                                           });
}

const Catalog::Package* Catalog::find(std::string_view id) const
{
    const auto it = std::find_if(packages.begin(), packages.end(),
                                 [&](const Package& p)
                                 {
                                     return p.id == id;
                                 });
    return it == packages.end() ? nullptr : &*it;
}

const Catalog::Category* Catalog::category(std::string_view id) const
{
    const auto it = std::find_if(categories.begin(), categories.end(),
                                 [&](const Category& c)
                                 {
                                     return c.id == id;
                                 });
    return it == categories.end() ? nullptr : &*it;
}

std::string Catalog::beside(const std::string& policyPath)
{
    const auto slash = policyPath.rfind('/');
    return slash == std::string::npos ? kName : policyPath.substr(0, slash + 1) + kName;
}

std::optional<Catalog> Catalog::parse(std::string_view json, std::string* why)
{
    Catalog c;
    Reader r;

    const auto o = json.size() <= kMaxBytes ? Json::parse(json, &r.bad) : std::nullopt;
    if (o && r.catalog(*o, &c))
    {
        return c;
    }

    if (why)
    {
        *why = r.bad.empty() ? "it is too large" : r.bad;
    }

    return std::nullopt;
}

std::string Catalog::problem() const
{
    std::string why;
    return parse(dump(), &why) ? std::string() : why;
}

std::string Catalog::dump() const
{
    Json o = Json().set("format", 1).set("serial", serial).set("issued", Time::toIso(issued));

    if (expires)
    {
        o.set("expires", Time::toIso(*expires));
    }

    if (validDays > 0)
    {
        o.set("valid_days", validDays);
    }

    Json all = Json::Array{};

    for (const Category& c : categories)
    {
        Json one = Json().set("id", c.id).set("name", c.name);
        put(&one, "parent", c.parent);
        all.push(std::move(one));
    }

    if (all.size() > 0)
    {
        o.set("categories", std::exchange(all, Json::Array{}));
    }

    for (const Collection& c : collections)
    {
        Json one = Json().set("id", c.id).set("name", c.name);
        put(&one, "summary", c.summary);
        put(&one, "packages", c.packages);
        all.push(std::move(one));
    }

    if (all.size() > 0)
    {
        o.set("collections", std::exchange(all, Json::Array{}));
    }

    for (const Package& p : packages)
    {
        Json one = Json().set("id", p.id).set("name", p.name);

        for (const auto& [key, value] :
        {
            std::pair{ "summary", &p.summary },
            { "description", &p.description },
            { "publisher", &p.publisher },
            { "homepage", &p.homepage },
            { "category", &p.category },
            { "icon", &p.icon },
            { "icon_plain", &p.iconPlain }
        })
        {
            put(&one, key, *value);
        }

        for (const auto& [key, value] :
             { std::pair{ "tags", &p.tags }, { "platforms", &p.platforms }, { "audience", &p.audience } })
        {
            put(&one, key, *value);
        }

        if (!p.listed)
        {
            one.set("listed", false);
        }

        if (p.approval)
        {
            one.set("approval", true);
        }

        if (!p.removable)
        {
            one.set("removable", false);
        }

        const auto signatures = Signatures::parse(p.grantSignatures, nullptr);
        one.set("grant",
                Json().set("text", p.grant).set("signatures", signatures ? signatures->toJson() : Json(Json::Array{})));
        all.push(std::move(one));
    }

    return o.set("packages", std::move(all)).dump(1) + "\n";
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
    auto g = Grant::parse(p.grant, why);

    if (g && g->package != p.id)
    {
        if (why)
        {
            *why = "its grant is for " + g->package;
        }

        return std::nullopt;
    }

    return g;
}

// ---- GrantNumbers -------------------------------------------------------------------------------------------------------------------

bool GrantNumbers::restore(std::string_view saved)
{
    if (saved.empty())
    {
        m_seen.clear();
        return true;
    }

    const auto o = Json::parse(saved);

    if (!o || !o->isObject())
    {
        return false;
    }

    std::map<std::string, std::int64_t> seen;

    for (const auto& [package, number] : o->object())
    {
        if (!Grant::validId(package) || !number.integer() || *number.integer() < 1)
        {
            return false;
        }

        seen[package] = *number.integer();
    }

    m_seen = std::move(seen);
    return true;
}

std::string GrantNumbers::toJson() const
{
    Json o = Json::Object{};

    for (const auto& [package, number] : m_seen)
    {
        o.set(package, number);
    }

    return m_seen.empty() ? std::string() : o.dump();
}

bool GrantNumbers::take(const Grant& g, bool* news)
{
    std::int64_t& seen = m_seen[g.package];

    if (g.number < seen)
    {
        return false;
    }

    if (g.number > seen && news)
    {
        *news = true;
    }

    seen = g.number;
    return true;
}

} // namespace updraft
