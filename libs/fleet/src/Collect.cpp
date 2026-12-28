#include "updraft/fleet/Collect.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/Vms.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Json;

bool Collect::refuse(std::string* why, const char* text)
{
    if (why)
    {
        *why = text;
    }

    return false;
}

// It becomes a folder name in the archive: no dots at the front, and nothing a path is made of.
bool Collect::validName(std::string_view s)
{
    const auto plain = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
    };

    return !s.empty() && s.size() <= 40 && std::all_of(s.begin(), s.end(), plain);
}

// Each once, all of them valid; a missing list is an empty one.
bool Collect::readNames(const Json& list, bool (*valid)(std::string_view), std::vector<std::string>* out)
{
    if (!list.isNull() && !list.isArray())
    {
        return false;
    }

    for (const Json& n : list.array())
    {
        if (!n.isString() || !valid(n.asString()) || out->size() >= Collect::kMaxNames)
        {
            return false;
        }

        if (std::find(out->begin(), out->end(), n.asString()) != out->end())
        {
            return false;
        }

        out->push_back(n.asString());
    }

    return true;
}

std::string Collect::describe() const
{
    std::string out = base::Text::join(names, ", ");

    for (const std::string& vm : vms)
    {
        out += (out.empty() ? "" : ", ") + std::string("the screen of ") + vm;
    }

    return out;
}

bool Collect::read(const Json& o, Collect* out, std::string* why)
{
    if (!o.isObject())
    {
        return refuse(why, "collect must be an object");
    }

    for (const auto& [key, v] : o.object())
    {
        if (key != "names" && key != "vms")
        {
            return refuse(why, "collect: unknown field");
        }
    }

    Collect collect;

    if (!readNames(o["names"], &validName, &collect.names))
    {
        return refuse(why, "collect.names: at most 16, each once, of lower-case letters, digits, - and _");
    }

    if (!readNames(o["vms"], &Vms::validName, &collect.vms))
    {
        return refuse(why, "collect.vms: at most 16 names of VMs, each once");
    }

    if (collect.names.empty() && collect.vms.empty())
    {
        return refuse(why, "collect needs names or vms");
    }

    if (collect.names.size() + collect.vms.size() > kMaxNames)
    {
        return refuse(why, "collect: at most 16 names and vms together");
    }

    if (!collect.vms.empty() && std::find(collect.names.begin(), collect.names.end(), kPictures) != collect.names.end())
    {
        return refuse(why, "collect.names: vm-screens holds the pictures");
    }

    *out = std::move(collect);

    return true;
}

Json Collect::toJson(const Collect& c)
{
    Json names = Json::Array{};

    for (const std::string& n : c.names)
    {
        names.push(n);
    }

    Json vms = Json::Array{};

    for (const std::string& n : c.vms)
    {
        vms.push(n);
    }

    Json json;

    if (!c.names.empty())
    {
        json.set("names", std::move(names));
    }

    if (!c.vms.empty())
    {
        json.set("vms", std::move(vms)); // an agent that does not know it refuses the whole command
    }

    return json;
}

} // namespace updraft::fleet
