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
    Json json =
        Json().set("format", 1).set("package", package).set("number", number).set("issued", Time::toIso(issued));

    if (kind == Kind::Withdrawn)
    {
        return json.set("withdrawn", true).dump();
    }

    Json what = Json::Object{};

    if (kind == Kind::System)
    {
        for (const auto& [manager, name] : names)
        {
            what.set(manager, name);
        }

        return json.set("system", std::move(what)).dump();
    }

    CatalogText::put(&what, "repo", repo);

    if (vendor)
    {
        Json object = Json::Object{};

        CatalogText::put(&object, "hosts", vendor->hosts);
        CatalogText::put(&object, "licenses", vendor->licenses);
        what.set("vendor", std::move(object));
    }

    return json.set("release", std::move(what)).dump();
}

std::optional<Grant> Grant::parse(std::string_view json, std::string* why)
{
    Grant grant;
    CatalogReader reader;

    const auto o = json.size() <= kMaxBytes ? Json::parse(json, &reader.bad) : std::nullopt;
    if (o && reader.grant(*o, &grant))
    {
        return grant;
    }

    if (why)
    {
        *why = reader.bad.empty() ? "it is too large" : reader.bad;
    }

    return std::nullopt;
}

} // namespace updraft
