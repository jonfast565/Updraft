#include "Check.h"

#include "updraft/base/Url.h"
#include "updraft/model/InstallerSpec.h"

#include <algorithm>

namespace updraft
{

bool Check::pinnedUrl(std::string_view s)
{
    const auto u = base::Url::parse(s);

    if (!u || s.size() > 2048)
    {
        return false;
    }

    const bool loopback = u->scheme() == "http" && (u->host() == "127.0.0.1" || u->host() == "localhost" ||
                                                    u->host() == "[::1]"); // a local mirror, as with report.url
    return (u->scheme() == "https" || loopback) && !u->host().empty() && u->userInfo().empty() && !u->hasFragment();
}

bool Check::placeholdersKnown(std::string_view arg)
{
    for (std::size_t open = arg.find('{'); open != std::string_view::npos; open = arg.find('{', open + 1))
    {
        const std::size_t close = arg.find('}', open);

        if (close == std::string_view::npos)
        {
            return true;
        }

        const std::string_view name = arg.substr(open + 1, close - open - 1);
        if (name != "file" && name != "root")
        {
            return false;
        }
    }

    return true;
}

bool Check::readCodes(const base::Json& o, std::string_view key, std::vector<int>* out)
{
    if (!o.contains(key))
    {
        return true;
    }

    const base::Json& v = o[key];

    if (!v.isArray() || v.size() > 16)
    {
        return false;
    }

    out->clear();

    for (const base::Json& c : v.array())
    {
        const auto code = c.integer();

        if (!code || *code < 0 || *code > 65535 || std::find(out->begin(), out->end(), int(*code)) != out->end())
        {
            return false;
        }

        out->push_back(int(*code));
    }

    return true;
}

bool Check::readArgs(const base::Json& v, std::vector<std::string>* out)
{
    for (const base::Json& a : v.array())
    {
        const std::string& arg = a.asString();

        if (!a.isString() || len(arg) > InstallerSpec::kMaxArgLength || hasNul(arg) || !placeholdersKnown(arg))
        {
            return false;
        }

        out->push_back(arg);
    }

    return true;
}

base::Json Check::strings(const std::vector<std::string>& l)
{
    base::Json a = base::Json::Array{};

    for (const std::string& s : l)
    {
        a.push(s);
    }

    return a;
}

} // namespace updraft
