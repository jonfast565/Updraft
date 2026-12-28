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
    Backend backend;

    if (!Snippets::backendFor(env, scope, true, &backend, err))
    {
        return false;
    }

    const std::string dir = base::Fs::cleanPath(Strings::normalizePath(dirIn));

    if (dir.empty() || dir.find('\n') != std::string::npos)
    {
        *err = "invalid PATH entry '" + dirIn + "'";

        return false;
    }

    EnvSnippet snippet = Snippets::load(backend);
    const bool removing = how == "remove";

    if (!removing && snippet.hasPath(dir))
    {
        if (env.insideInstDir(dir))
        {
            env.logInstall("envpath", dir, scope);
        }

        return true;
    }

    if (removing)
    {
        snippet.removePath(dir);
    }
    else
    {
        (how == "prepend" ? snippet.prepend : snippet.append).push_back(dir);
    }

    if (!Snippets::commit(env, "EnvPath" + how, { scope, dir }, backend, snippet, err))
    {
        return false;
    }

    if (!removing)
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

    Backend backend;

    if (!Snippets::backendFor(env, scope, false, &backend, err))
    {
        return false;
    }

    EnvSnippet snippet = EnvSnippet::fromShell(Snippets::readSmall(backend.file));

    if (set)
    {
        snippet.vars[name] = value;
    }
    else
    {
        snippet.vars.erase(name);
    }

    if (!Snippets::commit(env, set ? "EnvSet" : "EnvDelete", { scope, name }, backend, snippet, err))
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
