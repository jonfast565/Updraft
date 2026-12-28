#include "WindowsRegistryEnvBackend.h"

#include "Reg.h"
#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::uds
{

bool WindowsRegistryEnvBackend::changePath(OpEnv& env, const std::string& how, const std::string& scope,
                                           const std::string& dirIn, std::string* err)
{
    std::string key;

    if (!keyFor(scope, &key, err))
    {
        return false;
    }

    const std::string dir = winPath(dirIn);

    if (dir.empty() || base::Text::contains(dir, ";") || base::Text::contains(dir, "\n"))
    {
        *err = "invalid PATH entry '" + dirIn + "'";

        return false;
    }

    Reg reg;

    if (!reg.open(env, err))
    {
        return false;
    }

    RegValue current;
    const bool had = reg.get(key, "Path", &current);
    std::vector<std::string> parts = had ? entries(current.data) : std::vector<std::string>();

    const auto same = [&](const std::string& p)
    {
        return base::Text::equalsIgnoreCase(winPath(p), dir);
    };

    const bool present = std::any_of(parts.begin(), parts.end(), same);
    const bool removing = how == "remove";

    if (removing && !present)
    {
        return true;
    }

    if (!removing && present)
    {
        if (env.insideInstDir(dir))
        {
            env.logInstall("envpath", dir, scope);
        }

        return true;
    }

    if (removing)
    {
        std::erase_if(parts, same);
    }
    else
    {
        parts.insert(how == "prepend" ? parts.begin() : parts.end(), dir);
    }

    const RegValue value
    {
        had ? current.type : std::string("expand"),
        base::Text::join(parts, ";")
    };

    if (!write(env, reg, key, "Path", had ? &current : nullptr, value, "EnvPath" + how, err))
    {
        return false;
    }

    if (!removing)
    {
        env.logInstall("envpath", dir, scope);
    }

    return true;
}

bool WindowsRegistryEnvBackend::changeVar(OpEnv& env, bool set, const std::string& scope, const std::string& name,
                                          const std::string& value, std::string* err)
{
    if (!validVarName(name) || base::Text::equalsIgnoreCase(name, "PATH"))
    {
        *err = "invalid variable name '" + name + "' (use EnvPath* for PATH)";

        return false;
    }

    std::string key;

    if (!keyFor(scope, &key, err))
    {
        return false;
    }

    Reg reg;

    if (!reg.open(env, err))
    {
        return false;
    }

    RegValue cur;
    const bool had = reg.get(key, name, &cur);

    if (set)
    {
        if (!write(env, reg, key, name, had ? &cur : nullptr, { "sz", value }, "EnvSet", err))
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

    if (!env.record("EnvDelete", { scope, name }, reg.valueUndo(key, name, &cur, true)))
    {
        *err = env.abortOutcome().error;

        return false;
    }

    if (!reg.removeValue(key, name, err))
    {
        return false;
    }

    env.done();
    changed(env);
    return true;
}

std::vector<std::string> WindowsRegistryEnvBackend::entries(const std::string& data)
{
    std::vector<std::string> parts = base::Text::split(base::Text::readUtf8(data), ';');

    const auto matches = [](const std::string& p)
    {
        return p.empty();
    };

    std::erase_if(parts, matches);
    return parts;
}

bool WindowsRegistryEnvBackend::keyFor(const std::string& scope, std::string* key, std::string* err)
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

bool WindowsRegistryEnvBackend::write(OpEnv& env, Reg& c, const std::string& key, const std::string& name,
                                      const RegValue* old, const RegValue& v, const std::string& op, std::string* err)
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

} // namespace updraft::uds
