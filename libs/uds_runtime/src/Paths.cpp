#include "Paths.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/uds/OpEnv.h"
#include "updraft/uds/SystemFolders.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace updraft::uds
{

bool Paths::isDangerousRoot(const OpEnv& env, const std::string& p)
{
    const std::string c = base::Fs::cleanPath(p);

    if (c.empty() || c == "/" || c == "." || c == env.sys.home)
    {
        return true;
    }

    const std::u16string u = base::Text::toUtf16(c);

    if (u.size() == 3 && u[1] == u':' && u[2] == u'/')
    {
        return true; // drive root
    }

    if (u.size() == 2 && u[1] == u':')
    {
        return true;
    }

    // what a sandbox stands in for is judged by its place in it
    const std::string inside =
        !env.sys.sysRoot.empty() && c.starts_with(env.sys.sysRoot + "/") ? c.substr(env.sys.sysRoot.size()) : c;
    if (SystemFolders::isOne(inside))
    {
        return true;
    }

    return std::count(c.begin(), c.end(), '/') < 2 && c.find(':') == std::string::npos; // "/usr", "/opt"
}

bool Paths::safeRelative(const std::string& rel)
{
    const std::u16string u = base::Text::toUtf16(rel);
    if (rel.empty() || rel[0] == '/' || base::Text::contains(rel, "\\") || (u.size() >= 2 && u[1] == u':'))
    {
        return false;
    }

    for (const std::string& part : base::Text::split(rel, '/'))
    {
        if (part.empty() || part == "." || part == "..")
        {
            return false;
        }
    }

    return true;
}

int Paths::jsonInt(const base::Json& v, int def)
{
    if (!v.isNumber())
    {
        return def;
    }

    const double d = v.asNumber();

    if (d != std::trunc(d) || d < std::numeric_limits<int>::min() || d > std::numeric_limits<int>::max())
    {
        return def;
    }

    return int(d);
}

} // namespace updraft::uds
