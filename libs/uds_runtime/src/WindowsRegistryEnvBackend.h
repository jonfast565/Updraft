// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsRegistryEnvBackend.h                                                         |
// | Description: Changes PATH and environment variables where Windows keeps them, in the registry.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Platform.h"
#include "Reg.h"
#include "updraft/base/Fs.h"
#include "updraft/uds/Strings.h"
#include "WindowsShell.h"

#include <algorithm>

namespace updraft::uds
{

class WindowsRegistryEnvBackend : public EnvBackend
{
public:
    bool changePath(OpEnv& env, const std::string& how, const std::string& scope, const std::string& dirIn,
                    std::string* err) override;

    bool changeVar(OpEnv& env, bool set, const std::string& scope, const std::string& name, const std::string& value,
                   std::string* err) override;

private:
    // Windows spelling regardless of the host running the (sandboxed) script: backslashes, no trailing separator.
    static std::string winPath(const std::string& p)
    {
        std::string clean = base::Fs::cleanPath(Strings::normalizePath(p));

        std::replace(clean.begin(), clean.end(), '/', '\\');
        return clean;
    }

    // The non-empty ';'-separated entries of a Path value, read as valid UTF-8.
    static std::vector<std::string> entries(const std::string& data);

    static bool keyFor(const std::string& scope, std::string* key, std::string* err);

    static void changed(const OpEnv& env)
    {
        if (kWindowsNative && !Reg::sandboxed(env))
        {
            WindowsShell::broadcastEnvironmentChange();
        }
    }

    static bool write(OpEnv& env, Reg& c, const std::string& key, const std::string& name, const RegValue* old,
                      const RegValue& v, const std::string& op, std::string* err);
};

} // namespace updraft::uds
