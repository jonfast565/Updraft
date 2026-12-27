#include "PosixSnippetBackend.h"

#include "Backend.h"
#include "Snippets.h"
#include "updraft/base/Fs.h"
#include "updraft/uds/EnvSnippet.h"
#include "updraft/uds/OpEnv.h"
#include "updraft/uds/Strings.h"

namespace updraft::uds
{

bool PosixSnippetBackend::changePath(OpEnv& env, const std::string& how, const std::string& scope,
                                     const std::string& dirIn, std::string* err)
{
    Backend b;

    if (!Snippets::backendFor(env, scope, true, &b, err))
    {
        return false;
    }

    const std::string dir = base::Fs::cleanPath(Strings::normalizePath(dirIn));

    if (dir.empty() || dir.find('\n') != std::string::npos)
    {
        *err = "invalid PATH entry '" + dirIn + "'";
        return false;
    }

    EnvSnippet m = Snippets::load(b);

    if (how == "remove")
    {
        m.removePath(dir);
    }
    else
    {
        if (m.hasPath(dir))
        {
            if (env.insideInstDir(dir))
            {
                env.logInstall("envpath", dir, scope);
            }

            return true;
        }

        (how == "prepend" ? m.prepend : m.append).push_back(dir);
    }

    if (!Snippets::commit(env, "EnvPath" + how, { scope, dir }, b, m, err))
    {
        return false;
    }

    if (how != "remove")
    {
        env.logInstall("envpath", dir, scope);
    }

    return true;
}

bool PosixSnippetBackend::changeVar(OpEnv& env, bool set, const std::string& scope, const std::string& name,
                                    const std::string& value, std::string* err)
{
    if (!validVarName(name) || name == "PATH")
    {
        *err = "invalid variable name '" + name + "' (use EnvPath* for PATH)";
        return false;
    }

    Backend b;

    if (!Snippets::backendFor(env, scope, false, &b, err))
    {
        return false;
    }

    EnvSnippet m = EnvSnippet::fromShell(Snippets::readSmall(b.file));

    if (set)
    {
        m.vars[name] = value;
    }
    else
    {
        m.vars.erase(name);
    }

    if (!Snippets::commit(env, set ? "EnvSet" : "EnvDelete", { scope, name }, b, m, err))
    {
        return false;
    }

    if (set)
    {
        env.logInstall("envvar", name, scope);
    }

    return true;
}

} // namespace updraft::uds
