#include "updraft/setup/Elevation.h"

#include "updraft/base/Elevated.h"
#include "updraft/base/Process.h"

#include <algorithm>

namespace updraft::setup
{

bool Elevation::isElevated()
{
#if defined(_WIN32) && !defined(UPDRAFT_WINDOWS_SUPPORT)
    return false;
#else
    return base::Elevated::isElevated();
#endif
}

std::vector<std::string> Elevation::childArguments(const std::vector<std::string>& args,
                                                   const std::string& packageSha256)
{
    std::vector<std::string> full{ "--elevated" };

    // the child re-checks its own copy against what the parent saw; an explicit --sha256 is kept as given
    const bool given = std::find(args.begin(), args.end(), "--sha256") != args.end();
    if (!packageSha256.empty() && !given)
    {
        full.insert(full.end(), { "--sha256", packageSha256 });
    }

    for (const std::string& a : args)
    {
        if (a != "--elevated")
        {
            full.push_back(a);
        }
    }

    return full;
}

bool Elevation::relaunch(const std::vector<std::string>& args, int* exitCode, std::string* err)
{
#if defined(_WIN32) && !defined(UPDRAFT_WINDOWS_SUPPORT)
    (void)args;
    (void)exitCode;

    if (err)
    {
        *err = "elevation is not available in this build (configure with -DUPDRAFT_WINDOWS_SUPPORT=ON)";
    }

    return false;
#else
    const base::Elevated::Result r = base::Elevated::run(base::Process::executablePath(), args, true);
    *exitCode = r.exitCode;

    if (!r.ran && err)
    {
        *err = r.why;
    }

    return r.ran;
#endif
}

} // namespace updraft::setup
