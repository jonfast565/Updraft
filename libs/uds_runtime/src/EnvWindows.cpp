// Persistent environment changes for Windows-targeted scripts: PATH entries and variables live in HKCU\Environment
// (user) or the Session Manager\Environment key (system), as the shell expects. Every write is journaled like any
// other registry change, so rollback and uninstall are exact. Runs against the sandbox registry store, or the real
// registry in UPDRAFT_WINDOWS_SUPPORT builds (unverified).
#include "Platform.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Strings.h"

#include <algorithm>

namespace updraft::uds
{

using base::Text;

namespace
{

class WindowsRegistryEnvBackend : public EnvBackend
{
public:
    bool changePath(OpEnv& env, const std::string& how, const std::string& scope, const std::string& dirIn,
                    std::string* err) override
    {
        std::string key;

        if (!keyFor(scope, &key, err))
        {
            return false;
        }

        const std::string dir = winPath(dirIn);

        if (dir.empty() || Text::contains(dir, ";") || Text::contains(dir, "\n"))
        {
            *err = "invalid PATH entry '" + dirIn + "'";
            return false;
        }

        Reg c;

        if (!c.open(env, err))
        {
            return false;
        }

        RegValue cur;
        const bool had = c.get(key, "Path", &cur);
        std::vector<std::string> parts = had ? entries(cur.data) : std::vector<std::string>();
        const auto same = [&](const std::string& p)
        {
            return Text::equalsIgnoreCase(winPath(p), dir);
        };

        const bool present = std::any_of(parts.begin(), parts.end(), same);
        if (how == "remove")
        {
            if (!present)
            {
                return true;
            }

            std::erase_if(parts, same);
        }
        else
        {
            if (present)
            {
                if (env.insideInstDir(dir))
                {
                    env.logInstall("envpath", dir, scope);
                }

                return true;
            }

            parts.insert(how == "prepend" ? parts.begin() : parts.end(), dir);
        }

        const RegValue v
        {
            had ? cur.type : std::string("expand"),
            Text::join(parts, ";")
        };

        if (!write(env, c, key, "Path", had ? &cur : nullptr, v, "EnvPath" + how, err))
        {
            return false;
        }

        if (how != "remove")
        {
            env.logInstall("envpath", dir, scope);
        }

        return true;
    }

    bool changeVar(OpEnv& env, bool set, const std::string& scope, const std::string& name, const std::string& value,
                   std::string* err) override
    {
        if (!validVarName(name) || Text::equalsIgnoreCase(name, "PATH"))
        {
            *err = "invalid variable name '" + name + "' (use EnvPath* for PATH)";
            return false;
        }

        std::string key;

        if (!keyFor(scope, &key, err))
        {
            return false;
        }

        Reg c;

        if (!c.open(env, err))
        {
            return false;
        }

        RegValue cur;
        const bool had = c.get(key, name, &cur);

        if (set)
        {
            if (!write(env, c, key, name, had ? &cur : nullptr, { "sz", value }, "EnvSet", err))
            {
                return false;
            }

            env.logInstall("envvar", name, scope);
            return true;
        }

        if (!had)
        {
            return true;
        }

        if (!env.record("EnvDelete", { scope, name }, c.valueUndo(key, name, &cur, true)))
        {
            *err = env.abortOutcome().error;
            return false;
        }

        if (!c.removeValue(key, name, err))
        {
            return false;
        }

        env.done();
        changed(env);
        return true;
    }

private:
    // Windows spelling regardless of the host running the (sandboxed) script: backslashes, no trailing separator.
    static std::string winPath(const std::string& p)
    {
        std::string s = base::Fs::cleanPath(Strings::normalizePath(p));
        std::replace(s.begin(), s.end(), '/', '\\');
        return s;
    }

    // The non-empty ';'-separated entries of a Path value, read as valid UTF-8.
    static std::vector<std::string> entries(const std::string& data)
    {
        std::vector<std::string> parts = Text::split(Text::readUtf8(data), ';');
        std::erase_if(parts,
                      [](const std::string& p)
                      {
                          return p.empty();
                      });
        return parts;
    }

    static bool keyFor(const std::string& scope, std::string* key, std::string* err)
    {
        if (scope == "user")
        {
            *key = "HKCU\\Environment";
        }
        else if (scope == "system")
        {
            *key = "HKLM\\SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment";
        }
        else
        {
            *err = "scope must be 'user' or 'system', not '" + scope + "'";
            return false;
        }

        return true;
    }

    static void changed(const OpEnv& env)
    {
        if (kWindowsNative && !Reg::sandboxed(env))
        {
            WindowsShell::broadcastEnvironmentChange();
        }
    }

    static bool write(OpEnv& env, Reg& c, const std::string& key, const std::string& name, const RegValue* old,
                      const RegValue& v, const std::string& op, std::string* err)
    {
        const bool keyExisted = c.keyExists(key);
        if (!env.record(op, { key, name }, c.valueUndo(key, name, old, keyExisted)))
        {
            *err = env.abortOutcome().error;
            return false;
        }

        if (!c.set(key, name, v, err))
        {
            return false;
        }

        env.done();
        changed(env);
        return true;
    }
};

} // namespace

std::unique_ptr<EnvBackend> makeWindowsEnvBackend()
{
    return std::make_unique<WindowsRegistryEnvBackend>();
}

} // namespace updraft::uds
