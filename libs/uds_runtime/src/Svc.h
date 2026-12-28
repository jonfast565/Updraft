// +--------------------------------------------------------------------------------------------------+
// | File:        Svc.h                                                                               |
// | Description: Names, paths and command runs shared by the three families.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Platform.h"
#include "Reg.h"
#include "updraft/base/Text.h"
#include "updraft/uds/SystemRules.h"

#include <cmath>

namespace updraft::uds
{

// Names, paths and command runs shared by the three families.
class Svc
{
    using Commands = SystemRules::Commands;

public:
    struct Paths
    {
        std::string file;  // unit / plist ("" on Windows)
        std::string scope; // "user" | "system"
    };

    static Paths paths(const OpEnv& env, const std::string& name, bool user);

    // [A-Za-z0-9][A-Za-z0-9._@-]{0,127}
    static bool validName(const std::string& n);

    // Where firewall and task records live: <data>/Updraft/rules.
    static std::string rulesDir(const OpEnv& env)
    {
        return (env.sys.localAppData.empty() ? env.sys.home + "/.local/share" : env.sys.localAppData) +
               "/Updraft/rules";
    }

    // A record file as Qt's indented JSON wrote it.
    static std::string record(const base::Json& o) { return o.dump(4) + "\n"; }

    static base::Json parseObject(const std::string& text)
    {
        const auto doc = base::Json::parse(text);

        return doc && doc->isObject() ? *doc : base::Json(base::Json::Object{});
    }

    // Runs OS commands under a journal row whose undo is `undoCmds` (empty + !reversible = irreversible).
    static OpOutcome runNative(OpEnv& env, const std::string& op, const std::string& name, const Commands& cmds,
                               const Commands& undoCmds, bool reversible);

    // Sandboxes only describe the commands.
    static void describe(OpEnv& env, const Commands& cmds)
    {
        for (const SystemRules::Command& c : cmds)
        {
            env.note("(sandbox) would run: " + base::Text::join(c, " "));
        }
    }

    static OpOutcome removeFile(OpEnv& env, const std::string& op, const std::string& path);

    static bool liveSystem(const OpEnv& env)
    {
        return !Reg::sandboxed(env) && !(env.os == "windows" && !kWindowsNative);
    }
};

} // namespace updraft::uds
