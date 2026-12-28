#include "BuiltinOps.h"
#include "Platform.h"
#include "PosixSnippetBackend.h"
#include "updraft/base/Text.h"
#include "updraft/uds/EnvSnippet.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/OpApi.h"
#include "updraft/uds/Strings.h"

#include <map>

namespace updraft::uds
{

// Persistent environment changes on macOS/Linux. Each product and scope owns one generated file:
//   user:   <home>/.config/updraft/profile.d/<id>.sh            (sourced from the user's profile)
//   system: <root>/etc/profile.d/updraft-<id>.sh   (Linux)     /   <root>/etc/paths.d/updraft-<id> (macOS, PATH only)
// The file is regenerated from a small model stored in its second line, so every change is idempotent
// and Updraft never has to parse hand-edited shell.

namespace
{

std::map<std::string, EnvBackendFactory>& factories()
{
    static std::map<std::string, EnvBackendFactory> f =
    {
        {
            "macos",
            []
            {
                return std::make_unique<PosixSnippetBackend>();
            }
        },
        {
            "linux",
            []
            {
                return std::make_unique<PosixSnippetBackend>();
            }
        },
        {
            "windows",
            makeWindowsEnvBackend
        },
    };

    return f;
}

OpOutcome translate(bool ok, const std::string& err, const OpEnv& env)
{
    if (ok)
    {
        return {};
    }

    if (env.crashed)
    {
        return env.abortOutcome();
    }

    return OpOutcome::fail(err);
}

OpOutcome pathOp(OpEnv& env, const OpArgs& a, const std::string& how)
{
    std::string err;
    const bool ok = envPathChange(env, how, a.a[0], a.a[1], &err);

    return translate(ok, err, env);
}

OpOutcome varOp(OpEnv& env, const OpArgs& a, bool set)
{
    std::string err;
    const bool ok = envVarChange(env, set, a.a[0], a.a[1], set ? a.a[2] : std::string(), &err);

    return translate(ok, err, env);
}

}

void registerEnvBackend(const std::string& os, EnvBackendFactory factory)
{
    factories()[os] = std::move(factory);
}

std::unique_ptr<EnvBackend> makeEnvBackend(const std::string& os)
{
    const auto it = factories().find(os);

    return it == factories().end() ? nullptr : it->second();
}

bool envPathChange(OpEnv& env, const std::string& how, const std::string& scope, const std::string& dir,
                   std::string* err)
{
    const auto backend = makeEnvBackend(env.os);

    if (!backend)
    {
        *err = "no environment backend for '" + env.os + "'";

        return false;
    }

    return backend->changePath(env, how, scope, dir, err);
}

bool envVarChange(OpEnv& env, bool set, const std::string& scope, const std::string& name, const std::string& value,
                  std::string* err)
{
    const auto backend = makeEnvBackend(env.os);

    if (!backend)
    {
        *err = "no environment backend for '" + env.os + "'";

        return false;
    }

    return backend->changeVar(env, set, scope, name, value, err);
}

void registerEnvOps(OpRegistry& m)
{
    const auto cap = [](OpEnv& env, const OpArgs& a)
    {
        return varOp(env, a, true);
    };

    m.add("envset", cap);

    const auto deleteVariable = [](OpEnv& env, const OpArgs& a)
    {
        return varOp(env, a, false);
    };

    m.add("envdelete", deleteVariable);

    const auto appendPath = [](OpEnv& env, const OpArgs& a)
    {
        return pathOp(env, a, "append");
    };

    m.add("envpathappend", appendPath);

    const auto prependPath = [](OpEnv& env, const OpArgs& a)
    {
        return pathOp(env, a, "prepend");
    };

    m.add("envpathprepend", prependPath);

    const auto removePath = [](OpEnv& env, const OpArgs& a)
    {
        return pathOp(env, a, "remove");
    };

    m.add("envpathremove", removePath);
}

} // namespace updraft::uds
