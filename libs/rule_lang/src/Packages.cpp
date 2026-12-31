#include "updraft/rule_lang/Packages.h"

#include "PackagesOpName.h"
#include "updraft/base/Time.h"
#include "updraft/model/Grant.h"
#include "updraft/rule_lang/PackageRef.h"

#include <algorithm>
#include <set>

namespace updraft::fleet
{

using base::Json;

namespace
{

const PackagesOpName kOps[] =
{
    {
        Packages::Op::Install,
        "install"
    },
    {
        Packages::Op::Remove,
        "remove"
    },
    {
        Packages::Op::Refresh,
        "refresh"
    },
    {
        Packages::Op::Upgrade,
        "upgrade"
    },
    {
        Packages::Op::SystemUpdate,
        "system-update"
    },
    {
        Packages::Op::HoldUpdates,
        "hold-updates"
    },
    {
        Packages::Op::ReleaseUpdates,
        "release-updates"
    }
};

}

bool Packages::refuse(std::string* why, const std::string& msg)
{
    if (why)
    {
        *why = msg;
    }

    return false;
}

bool Packages::alnum(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

bool Packages::wordOf(std::string_view s, std::size_t max, std::string_view extra)
{
    if (s.empty() || s.size() > max || !alnum(s.front()))
    {
        return false;
    }

    const auto matches = [&](char c)
    {
        return alnum(c) || extra.find(c) != std::string_view::npos;
    };

    return std::all_of(s.begin(), s.end(), matches);
}

// apt reads a trailing - in an install as "remove this", past the owner's remove setting: no name ends in one.
bool Packages::validName(std::string_view name)
{
    return Grant::validSystemName(name);
}

bool Packages::validVersion(std::string_view version)
{
    return wordOf(version, kMaxVersion, "+._-:~");
}

bool Packages::validKb(std::string_view name)
{
    const auto matches = [](char c)
    {
        return c >= '0' && c <= '9';
    };

    return name.size() >= 8 && name.size() <= 10 && name.starts_with("KB") &&
           std::all_of(name.begin() + 2, name.end(), matches);
}

bool Packages::validDay(std::string_view day)
{
    return day.size() == 10 && base::Time::parseIso(std::string(day) + "T00:00:00Z").has_value();
}

std::string Packages::opName(Op op)
{
    for (const auto& e : kOps)
    {
        if (e.op == op)
        {
            return e.name;
        }
    }

    return {};
}

std::optional<Packages::Op> Packages::opFromName(std::string_view name)
{
    for (const auto& e : kOps)
    {
        if (name == e.name)
        {
            return e.op;
        }
    }

    return std::nullopt;
}

std::string Packages::describe(const Packages& p)
{
    std::string names;

    for (const PackageRef& r : p.packages)
    {
        names += (names.empty() ? "" : ", ") + r.name + (r.version.empty() ? "" : " " + r.version);
    }

    switch (p.op)
    {
    case Op::Install:
        return "Install " + names;
    case Op::Remove:
        return "Remove " + names;
    case Op::Refresh:
        return "Refresh the package lists";
    case Op::Upgrade:
        return p.packages.empty() ? "Install every waiting software update" : "Update " + names;
    case Op::SystemUpdate:
        return names.empty() ? "Install the operating system's updates" : "Install now, held back or not: " + names;
    case Op::HoldUpdates:
        return "Hold back " + (names.empty() ? "all Windows updates" : names) + " until " + p.until;
    case Op::ReleaseUpdates:
        return "Release " + (names.empty() ? "every held Windows update" : names);
    }

    return {};
}

Json Packages::toJson(const Packages& p)
{
    Json list = Json::Array{};

    for (const PackageRef& r : p.packages)
    {
        Json json;

        json.set("name", r.name);

        if (!r.version.empty())
        {
            json.set("version", r.version);
        }

        list.push(std::move(json));
    }

    Json json;

    json.set("op", opName(p.op)).set("packages", list);
    return p.until.empty() ? json : json.set("until", p.until);
}

bool Packages::readPackage(const Json& o, Op op, PackageRef* out, std::string* why)
{
    PackageRef package{ o["name"].asString(), o["version"].asString() };

    if (!o.isObject() || !o["name"].isString() || !validName(package.name))
    {
        return refuse(why,
                      "a package name must be a letter or digit, then letters, digits and + . _ -, not ending in -");
    }

    if (takesKbs(op) && !validKb(package.name))
    {
        return refuse(why, package.name + ": " + opName(op) + " takes KB numbers such as KB5127648");
    }

    if (o.contains("version") && (!o["version"].isString() || !validVersion(package.version)))
    {
        return refuse(why, package.name + ": the version must be plain text (letters, digits, + . _ - : ~)");
    }

    if (op != Op::Install && !package.version.empty())
    {
        return refuse(why, package.name + ": " + opName(op) + " takes no version");
    }

    *out = std::move(package);

    return true;
}

bool Packages::read(const Json& o, Packages* out, std::string* why)
{
    if (!o.isObject())
    {
        return refuse(why, "packages must be an object");
    }

    const auto op = opFromName(o["op"].asString());

    if (!o["op"].isString() || !op)
    {
        return refuse(
            why,
            "packages.op must be install, remove, refresh, upgrade, system-update, hold-updates or release-updates");
    }

    const Json& list = o["packages"];

    if (!list.isArray() || list.size() > kMaxPackages)
    {
        return refuse(why, "packages.packages must list at most 64 packages");
    }

    if (needsNames(*op) && list.array().empty())
    {
        return refuse(why, "name the packages to " + opName(*op));
    }

    if (!takesNames(*op) && !list.array().empty())
    {
        return refuse(why, opName(*op) + " takes no packages");
    }

    Packages packages;
    packages.op = *op;
    packages.until = o["until"].asString();

    if (*op != Op::HoldUpdates && o.contains("until"))
    {
        return refuse(why, opName(*op) + " takes no end date");
    }

    if (*op == Op::HoldUpdates && (!o["until"].isString() || !validDay(packages.until)))
    {
        return refuse(why, "hold-updates needs the day it ends, YYYY-MM-DD");
    }

    std::set<std::string> seen;
    for (const Json& entry : list.array())
    {
        PackageRef package;

        if (!readPackage(entry, *op, &package, why))
        {
            return false;
        }

        if (!seen.insert(package.name).second)
        {
            return refuse(why, "packages names " + package.name + " twice");
        }

        packages.packages.push_back(std::move(package));
    }

    *out = std::move(packages);

    return true;
}

} // namespace updraft::fleet
