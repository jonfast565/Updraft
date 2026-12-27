#include "Replayer.h"

#include "updraft/uds/Files.h"
#include "updraft/uds/InstallLogEntry.h"
#include "updraft/uds/OpApi.h"
#include "updraft/uds/OpEnv.h"

#include <map>

namespace updraft::uds
{

std::map<std::string, Replayer>& Replayer::replayers()
{
    static std::map<std::string, Replayer> r =
    {
        {
            "file",
            { replayFile, false }
        },
        {
            "symlink",
            { replayFile, false }
        },
        {
            "pending_delete",
            { replayPendingDelete, false }
        },
        {
            "dir",
            { replayDir, true }
        },
        {
            "envpath",
            { replayEnvPath, false }
        },
        {
            "envvar",
            { replayEnvVar, false }
        },
    };

    return r;
}

void Replayer::replayFile(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool& crash)
{
    OpOutcome out;
    std::string err;

    if (removePathJournaled(env, "Uninstall", e.target, &err, &out))
    {
        return;
    }

    if (out.crash)
    {
        crash = true;
    }
    else
    {
        warnings.push_back("could not remove " + e.target + ": " + err);
    }
}

void Replayer::replayPendingDelete(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool&)
{
    if (!Files::existsAny(e.target))
    {
        return;
    }

    if (!env.isBusy(e.target) && Files::removeFileOrLink(e.target))
    {
        return;
    }

    Files::deleteAtReboot(e.target);
    env.setVar("REBOOT_REQUIRED", "1");
    warnings.push_back(e.target + " is still in use; it will be removed after a restart");
}

void Replayer::replayDir(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool& crash)
{
    bool nonEmpty = false;
    OpOutcome out;
    std::string err;
    if (!removeEmptyDirJournaled(env, e.target, &nonEmpty, &err, &out))
    {
        if (out.crash)
        {
            crash = true;
        }
        else
        {
            warnings.push_back("could not remove directory " + e.target + ": " + err);
        }
    }
    else if (nonEmpty && Files::onlyParkedFiles(e.target))
    {
        Files::deleteAtReboot(e.target); // after the files in it, which were listed before it
        warnings.push_back(e.target + " holds only files still in use; it will be removed after a restart");
    }
    else if (nonEmpty)
    {
        warnings.push_back("left " + e.target +
                           " in place (it contains files that were not installed by this package)");
    }
}

} // namespace updraft::uds
