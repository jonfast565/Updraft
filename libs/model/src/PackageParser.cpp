#include "PackageParser.h"

#include "Parse.h"
#include "updraft/base/Json.h"
#include "updraft/model/PackagePolicy.h"

namespace updraft
{

std::optional<PackagePolicy> PackageParser::parse(const base::Json& po)
{
    if (!keys(po))
    {
        return std::nullopt;
    }

    PackagePolicy pp;

    if (!versions(po["channels"], "", &pp.channels) || !pins(po["pins"], &pp))
    {
        return std::nullopt;
    }

    for (const auto& [platform, chans] : po["platform_overrides"].object())
    {
        if (!versions(chans, "/" + platform, &pp.platformOverrides[platform]))
        {
            return std::nullopt;
        }
    }

    return pp;
}

bool PackageParser::keys(const base::Json& po)
{
    if (!po.isObject())
    {
        return refuse("", "must be an object");
    }

    for (const auto& [key, v] : po.object())
    {
        if (key != "channels" && key != "pins" && key != "platform_overrides")
        {
            return refuse(
                "",
                "'" + key +
                    "' is not read for a package product (only channels, pins and platform_overrides: no rollout, recall or schedule)");
        }
    }

    return true;
}

bool PackageParser::versions(const base::Json& o, const std::string& where, std::map<std::string, std::string>* out)
{
    if (!o.isNull() && !o.isObject())
    {
        return refuse(where, "must be an object");
    }

    for (const auto& [channel, v] : o.object())
    {
        if (!v.isString() || !PackagePolicy::validVersion(v.asString()))
        {
            return refuse(where + "/" + channel, "a package channel names one version string or \"latest\"");
        }

        out->emplace(channel, v.asString());
    }

    return true;
}

bool PackageParser::pins(const base::Json& o, PackagePolicy* pp)
{
    for (const auto& [name, v] : o.object())
    {
        if (!Parse::startsWith(name, "machine:") && !Parse::startsWith(name, "host-group:"))
        {
            return refuse("", "pin '" + name + "' must be machine:<id> or host-group:<name>");
        }

        if (!v.isString() || !PackagePolicy::validVersion(v.asString()) || v.asString() == "latest")
        {
            return refuse("", "invalid pin '" + name + "'");
        }

        pp->pins.emplace(name, v.asString());
    }

    return true;
}

} // namespace updraft
