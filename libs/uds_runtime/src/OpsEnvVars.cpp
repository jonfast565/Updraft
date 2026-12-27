#include "BuiltinOps.h"
#include "Platform.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/uds/EnvSnippet.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/Strings.h"

#include <algorithm>
#include <map>

// Persistent environment changes on macOS/Linux. Each product and scope owns one generated file:
//   user:   <home>/.config/updraft/profile.d/<id>.sh            (sourced from the user's profile)
//   system: <root>/etc/profile.d/updraft-<id>.sh   (Linux)     /   <root>/etc/paths.d/updraft-<id> (macOS, PATH only)
// The file is regenerated from a small model stored in its second line, so every change is idempotent
// and Updraft never has to parse hand-edited shell.
namespace updraft::uds
{

namespace
{

struct Backend
{
    std::string file;
    bool pathsD = false;
};

bool asciiAlpha(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

bool asciiAlnum(char c)
{
    return asciiAlpha(c) || (c >= '0' && c <= '9');
}

// The snippet files of one product, and the rules for what goes into them.
class Snippets
{
public:
    // The product id with anything but [A-Za-z0-9_.-] replaced, one '_' per UTF-16 unit.
    static std::string productId(const OpEnv& env)
    {
        if (env.prog.product.empty())
        {
            return "default";
        }

        std::u16string id = base::Text::toUtf16(env.prog.product);

        for (char16_t& c : id)
        {
            if (!(c < 0x80 && (asciiAlnum(char(c)) || c == u'_' || c == u'.' || c == u'-')))
            {
                c = u'_';
            }
        }

        return base::Text::fromUtf16(id);
    }

    static bool backendFor(const OpEnv& env, const std::string& scope, bool forPath, Backend* b, std::string* err)
    {
        const std::string os = env.prog.os(), id = productId(env);

        if (scope == "user")
        {
            b->file = env.sys.home + "/.config/updraft/profile.d/" + id + ".sh";
            return true;
        }

        if (scope == "system" && os == "linux")
        {
            b->file = env.sys.sysRoot + "/etc/profile.d/updraft-" + id + ".sh";
            return true;
        }

        if (scope == "system" && os == "macos")
        {
            if (!forPath)
            {
                *err = "system-wide environment variables are not supported on macOS (only PATH entries)";
                return false;
            }

            b->file = env.sys.sysRoot + "/etc/paths.d/updraft-" + id;
            b->pathsD = true;
            return true;
        }

        *err = scope == "user" || scope == "system"
                   ? "environment changes are not available for target '" + env.prog.target + "'"
                   : "scope must be 'user' or 'system', not '" + scope + "'";
        return false;
    }

    static std::string readSmall(const std::string& file)
    {
        std::string raw, err;
        return Files::readFileLimited(file, 1 << 20, &raw, &err) ? raw : std::string();
    }

    static EnvSnippet load(const Backend& b)
    {
        const std::string raw = readSmall(b.file);
        return b.pathsD ? EnvSnippet::fromPathsD(raw) : EnvSnippet::fromShell(raw);
    }

    // Journaled write of the generated file; removes it when the model became empty.
    static bool commit(OpEnv& env, const std::string& op, const std::vector<std::string>& args, const Backend& b,
                       const EnvSnippet& m, std::string* err)
    {
        OpOutcome out;
        bool existed = false;

        if (!env.beginWrite(op, args, b.file, &existed, &out))
        {
            *err = out.error; // an injected crash is signalled through env.crashed, checked by the op
            return false;
        }

        if (m.empty())
        {
            if (existed)
            {
                Files::removeFileOrLink(b.file);
            }
        }
        else if (!Files::writeFile(b.file, b.pathsD ? m.toPathsD() : m.toShell(productId(env)),
                                   existed ? Files::modeOf(b.file) : -1, err))
        {
            return false;
        }

        env.done();
        return true;
    }
};

// Strategy implementation for macOS and Linux (managed snippet files, see the file comment).
class PosixSnippetBackend : public EnvBackend
{
public:
    bool changePath(OpEnv& env, const std::string& how, const std::string& scope, const std::string& dirIn,
                    std::string* err) override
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

    bool changeVar(OpEnv& env, bool set, const std::string& scope, const std::string& name, const std::string& value,
                   std::string* err) override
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
};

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

} // namespace

bool EnvBackend::validVarName(const std::string& n)
{
    if (n.empty() || !(asciiAlpha(n[0]) || n[0] == '_'))
    {
        return false;
    }

    return std::all_of(n.begin(), n.end(),
                       [](char c)
                       {
                           return asciiAlnum(c) || c == '_';
                       });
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
    m.add("envset",
          [](OpEnv& env, const OpArgs& a)
          {
              return varOp(env, a, true);
          });
    m.add("envdelete",
          [](OpEnv& env, const OpArgs& a)
          {
              return varOp(env, a, false);
          });
    m.add("envpathappend",
          [](OpEnv& env, const OpArgs& a)
          {
              return pathOp(env, a, "append");
          });
    m.add("envpathprepend",
          [](OpEnv& env, const OpArgs& a)
          {
              return pathOp(env, a, "prepend");
          });
    m.add("envpathremove",
          [](OpEnv& env, const OpArgs& a)
          {
              return pathOp(env, a, "remove");
          });
}

} // namespace updraft::uds
