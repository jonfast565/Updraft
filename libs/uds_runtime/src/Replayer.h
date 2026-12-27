// +--------------------------------------------------------------------------------------------------+
// | File:        Replayer.h                                                                          |
// | Description: Undoes the entries of an install log at uninstall, with a handler for each kind.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/InstallLogEntry.h"
#include "updraft/uds/OpApi.h"

#include <map>

namespace updraft::uds
{

struct Replayer
{
    using Warnings = std::vector<std::string>;
    static std::map<std::string, Replayer>& replayers();

    static void replayFile(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool& crash);

    // Leftovers of locked files that were moved aside: delete now, else at the next restart.
    static void replayPendingDelete(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool&);

    static void replayDir(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool& crash);

    static void replayEnvPath(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool& crash)
    {
        std::string err;
        if (!envPathChange(env, "remove", e.meta, e.target, &err) && !(crash = env.crashed))
        {
            warnings.push_back("could not undo PATH entry " + e.target + ": " + err);
        }
    }

    static void replayEnvVar(OpEnv& env, const InstallLogEntry& e, Warnings& warnings, bool& crash)
    {
        std::string err;
        if (!envVarChange(env, false, e.meta, e.target, {}, &err) && !(crash = env.crashed))
        {
            warnings.push_back("could not remove variable " + e.target + ": " + err);
        }
    }

    LogReplayFn fn;
    bool deferred = false;
};

} // namespace updraft::uds
