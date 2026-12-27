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
    const std::string clean = base::Fs::cleanPath(p);

    if (clean.empty() || clean == "/" || clean == "." || clean == env.sys.home)
    {
        return true;
    }

    const std::u16string wide = base::Text::toUtf16(clean);

    if (wide.size() == 3 && wide[1] == wide ':' && wide[2] == wide '/')
    {
        return true; // drive root
    }

    if (wide.size() == 2 && wide[1] == wide ':')
    {
        return true;
    }

    // what a sandbox stands in for is judged by its place in it
    const std::string inside = !env.sys.sysRoot.empty() && clean.starts_with(env.sys.sysRoot + "/")
                                   ? clean.substr(env.sys.sysRoot.size())
                                   : clean;
    if (SystemFolders::isOne(inside))
    {
        return true;
    }

    return std::count(clean.begin(), clean.end(), '/') < 2 && clean.find(':') == std::string::npos; // "/usr", "/opt"
}

bool Paths::safeRelative(const std::string& rel)
{
    const std::u16string wide = base::Text::toUtf16(rel);
    if (rel.empty() || rel[0] == '/' || base::Text::contains(rel, "\\") || (wide.size() >= 2 && wide[1] == wide ':'))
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

    const double number = v.asNumber();

    if (number != std::trunc(number) || number < std::numeric_limits<int>::min() ||
        number > std::numeric_limits<int>::max())
    {
        return def;
    }

    return int(number);
}

} // namespace updraft::uds
