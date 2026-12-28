#include "Check.h"

#include "updraft/base/Url.h"
#include "updraft/model/InstallerSpec.h"

#include <algorithm>

namespace updraft
{

bool Check::pinnedUrl(std::string_view s)
{
    const auto url = base::Url::parse(s);

    if (!url || s.size() > 2048)
    {
        return false;
    }

    const bool loopback = url->scheme() == "http" && (url->host() == "127.0.0.1" || url->host() == "localhost" ||
                                                      url->host() == "[::1]"); // a local mirror, as with report.url

    return (url->scheme() == "https" || loopback) && !url->host().empty() && url->userInfo().empty() &&
           !url->hasFragment();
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

    const base::Json& one = o[key];

    if (!one.isArray() || one.size() > 16)
    {
        return false;
    }

    out->clear();

    for (const base::Json& c : one.array())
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
    base::Json array = base::Json::Array{};

    for (const std::string& s : l)
    {
        array.push(s);
    }

    return array;
}

} // namespace updraft
