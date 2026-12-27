#include "updraft/model/Grant.h"

#include "CatalogReader.h"
#include "CatalogText.h"

#include <algorithm>

namespace updraft
{

using base::Json;
using base::Time;

bool Grant::validId(std::string_view id)
{
    return CatalogReader::plain(id, 80, "._-") && id.back() != '.' && id.find("..") == std::string_view::npos;
}

bool Grant::validSystemName(std::string_view name)
{
    return CatalogReader::plain(name, 128, "+._-") && name.back() != '-';
}

bool Grant::validHost(std::string_view host)
{
    const auto matches = [](char c)
    {
        return c >= 'A' && c <= 'Z';
    };

    return CatalogReader::plain(host, 253, ".-") && std::none_of(host.begin(), host.end(), matches);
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

    CatalogText::put(&what, "repo", repo);

    if (vendor)
    {
        Json v = Json::Object{};
        CatalogText::put(&v, "hosts", vendor->hosts);
        CatalogText::put(&v, "licenses", vendor->licenses);
        what.set("vendor", std::move(v));
    }

    return o.set("release", std::move(what)).dump();
}

std::optional<Grant> Grant::parse(std::string_view json, std::string* why)
{
    Grant g;
    CatalogReader r;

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

} // namespace updraft
