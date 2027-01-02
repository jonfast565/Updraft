#include "updraft/build_pool/PoolSettings.h"

#include "Number.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace updraft::build_pool
{

using base::Json;

bool PoolSettings::plain(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

bool PoolSettings::onlyKnown(const Json& json, const std::set<std::string>& names, std::string* why)
{
    for (const auto& [name, value] : json.object())
    {
        if (!names.contains(name))
        {
            *why = "has an unknown field \"" + name + "\"";

            return false;
        }
    }

    return true;
}

bool PoolSettings::validName(std::string_view name)
{
    const auto good = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
    };

    return !name.empty() && name.size() <= 16 && name.front() >= 'a' && name.front() <= 'z' && name.back() != '-' &&
           std::ranges::all_of(name, good);
}

// It becomes a part of an address.
bool PoolSettings::validOrganization(std::string_view name)
{
    const auto good = [](char c)
    {
        return plain(c) || c == '-';
    };

    return !name.empty() && name.size() <= 39 && plain(name.front()) && std::ranges::all_of(name, good);
}

bool PoolSettings::validGroup(std::string_view name)
{
    const auto good = [](char c)
    {
        return static_cast<unsigned char>(c) >= 0x20 && c != 0x7f;
    };

    return !name.empty() && name.size() <= 64 && std::ranges::all_of(name, good);
}

bool PoolSettings::validLabel(std::string_view label)
{
    const auto good = [](char c)
    {
        return plain(c) || c == '-' || c == '_' || c == '.';
    };

    return !label.empty() && label.size() <= 64 && std::ranges::all_of(label, good);
}

std::string PoolSettings::readGitHub(const Json& json)
{
    std::string why;
    if (!json.isObject() || !onlyKnown(json, { "organization", "runner_group", "labels" }, &why))
    {
        return why.empty() ? "needs \"github\" with an organization" : "github " + why;
    }

    organization = json["organization"].asString();

    if (!validOrganization(organization))
    {
        return "github.organization must be the name of a GitHub organization";
    }

    if (json.contains("runner_group"))
    {
        runnerGroup = json["runner_group"].asString();
    }

    if (!validGroup(runnerGroup))
    {
        return "github.runner_group must be the name of a runner group";
    }

    for (const Json& label : json["labels"].array())
    {
        if (!label.isString() || !validLabel(label.asString()) || labels.size() >= 10)
        {
            return "github.labels must be at most 10 words of letters, digits, - _ and .";
        }

        labels.push_back(label.asString());
    }

    return labels.empty() ? "github.labels needs at least one label, which a workflow names in runs-on" : std::string();
}

std::optional<PoolSettings> PoolSettings::read(const Json& json, std::string* why)
{
    static const std::vector<Number> kNumbers
    {
        {
            "waiting",
            &PoolSettings::waiting,
            0,
            kMaxAtOnce
        },
        {
            "at_once",
            &PoolSettings::atOnce,
            1,
            kMaxAtOnce
        },
        {
            "cpus",
            &PoolSettings::cpus,
            1,
            64
        },
        {
            "memory_mib",
            &PoolSettings::memoryMib,
            512,
            262144
        },
        {
            "max_minutes",
            &PoolSettings::maxMinutes,
            5,
            24 * 60
        }
    };

    if (!json.isObject())
    {
        *why = "must be an object";

        return std::nullopt;
    }

    if (!onlyKnown(json,
                   {
                       "hypervisor", "template", "network", "waiting", "at_once", "cpus", "memory_mib", "max_minutes",
                       "github"
                   },
                   why))
    {
        return std::nullopt;
    }

    PoolSettings out;

    if (json.contains("hypervisor"))
    {
        out.hypervisor = json["hypervisor"].asString();
    }

    if (out.hypervisor != "proxmox")
    {
        *why = "hypervisor must be proxmox";

        return std::nullopt;
    }

    out.templateName = json["template"].asString();
    out.network = json["network"].asString();

    if (out.templateName.empty() || out.network.empty())
    {
        *why = "needs the names of a template and a network";

        return std::nullopt;
    }

    for (const Number& n : kNumbers)
    {
        if (!json.contains(n.name))
        {
            continue;
        }

        const double value = json[n.name].isNumber() ? json[n.name].asNumber() : -1;

        if (value != std::floor(value) || value < n.least || value > n.most)
        {
            *why = std::string(n.name) + " must be a whole number from " + std::to_string(n.least) + " to " +
                   std::to_string(n.most);

            return std::nullopt;
        }

        out.*n.to = int(value);
    }

    if (out.waiting > out.atOnce)
    {
        *why = "waiting must not be more than at_once";

        return std::nullopt;
    }

    *why = out.readGitHub(json["github"]);

    return why->empty() ? std::optional(std::move(out)) : std::nullopt;
}

std::optional<std::map<std::string, PoolSettings>> PoolSettings::readAll(const Json& json, std::string* why)
{
    std::map<std::string, PoolSettings> out;

    if (json.isNull())
    {
        return out;
    }

    if (!json.isObject() || json.object().size() > kMaxPools)
    {
        *why = "must name at most " + std::to_string(kMaxPools) + " pools";

        return std::nullopt;
    }

    for (const auto& [name, value] : json.object())
    {
        if (!validName(name))
        {
            *why = "\"" + name + "\": a pool's name is at most 16 lower-case letters, digits and dashes";

            return std::nullopt;
        }

        auto pool = read(value, why);

        if (!pool)
        {
            *why = name + ": " + *why;

            return std::nullopt;
        }

        out.emplace(name, std::move(*pool));
    }

    return out;
}

Json PoolSettings::toJson() const
{
    Json names = Json::Array{};

    for (const std::string& label : labels)
    {
        names.push(label);
    }

    Json github;

    github.set("organization", organization).set("runner_group", runnerGroup).set("labels", std::move(names));

    Json out;

    out.set("hypervisor", hypervisor).set("template", templateName).set("network", network);
    out.set("waiting", double(waiting)).set("at_once", double(atOnce)).set("cpus", double(cpus));
    out.set("memory_mib", double(memoryMib)).set("max_minutes", double(maxMinutes)).set("github", std::move(github));

    return out;
}

} // namespace updraft::build_pool
