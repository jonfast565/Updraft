#include "Fields.h"

#include "updraft/live/Hello.h"
#include "updraft/live/Transport.h"
#include "updraft/live/Transports.h"

#include <algorithm>

namespace updraft::live
{

bool Fields::topics(const base::Json& v, Topics* out)
{
    if (v.isNull())
    {
        return true;
    }

    if (!v.isObject() || v.object().size() > Hello::kMaxTopics)
    {
        return false;
    }

    for (const auto& [name, version] : v.object())
    {
        if (!plain(name, 1, 100) || !version.isString() || !plain(version.asString(), 0, 80))
        {
            return false;
        }

        out->emplace(name, version.asString());
    }

    return true;
}

bool Fields::transports(const base::Json& v, std::vector<Transport>* out)
{
    if (v.isNull())
    {
        return true;
    }

    if (!v.isArray() || v.size() > 10)
    {
        return false;
    }

    for (const base::Json& n : v.array())
    {
        if (!n.isString())
        {
            return false;
        }

        if (const auto t = Transports::fromName(n.asString());
            t && std::find(out->begin(), out->end(), *t) == out->end())
        {
            out->push_back(*t);
        }
    }

    return true;
}

base::Json Fields::of(const Topics& t)
{
    base::Json o = base::Json::Object{};

    for (const auto& [name, version] : t)
    {
        o.set(name, version);
    }

    return o;
}

base::Json Fields::of(const std::vector<Transport>& t)
{
    base::Json a = base::Json::Array{};

    for (const Transport one : t)
    {
        a.push(Transports::name(one));
    }

    return a;
}

bool Fields::plain(std::string_view s, std::size_t min, std::size_t max)
{
    const auto matches = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
               std::string_view("-_.:").find(c) != std::string_view::npos;
    };

    return s.size() >= min && s.size() <= max && std::all_of(s.begin(), s.end(), matches);
}

} // namespace updraft::live
