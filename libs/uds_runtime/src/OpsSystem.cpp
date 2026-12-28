// System queries: RebootRequired, CheckDiskSpace, OSVersion, IsUserAdmin.
#include "BuiltinOps.h"

#include "updraft/base/Fs.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/SystemProbe.h"

#include <filesystem>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace updraft::uds
{

namespace
{

OpOutcome opRebootRequired(OpEnv& env, const OpArgs&)
{
    env.setVar("REBOOT_REQUIRED", "1");
    env.note("A restart is required to finish this installation");
    return {};
}

// Free MiB where the path is, or at its nearest existing ancestor.
OpOutcome opCheckDiskSpace(OpEnv& env, const OpArgs& a)
{
    const std::int64_t free = base::Fs::freeBytes(env.path(a.a[1]));

    if (free < 0)
    {
        return OpOutcome::fail("cannot determine free space for " + a.a[1]);
    }

    env.setVar(a.a[0], std::to_string(free / (1024 * 1024)));
    return {};
}

OpOutcome opOSVersion(OpEnv& env, const OpArgs& a)
{
    env.setVar(a.a[0], SystemProbe::productVersion());
    return {};
}

OpOutcome opIsUserAdmin(OpEnv& env, const OpArgs& a)
{
#ifndef _WIN32
    const bool admin = ::geteuid() == 0;
#else
    const bool admin = false; // elevation is checked by the setup front-end on Windows
#endif

    env.setVar(a.a[0], admin ? "1" : "0");
    return {};
}

} // namespace

void registerSystemOps(OpRegistry& m)
{
    m.add("rebootrequired", opRebootRequired);
    m.add("checkdiskspace", opCheckDiskSpace);
    m.add("osversion", opOSVersion);
    m.add("isuseradmin", opIsUserAdmin);
}

} // namespace updraft::uds
