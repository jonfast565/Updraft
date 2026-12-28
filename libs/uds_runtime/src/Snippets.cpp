#include "Snippets.h"

#include "Backend.h"
#include "updraft/base/Text.h"
#include "updraft/uds/EnvSnippet.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/OpEnv.h"

namespace updraft::uds
{

std::string Snippets::productId(const OpEnv& env)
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

bool Snippets::backendFor(const OpEnv& env, const std::string& scope, bool forPath, Backend* b, std::string* err)
{
    const std::string os = env.prog.os();
    const std::string id = productId(env);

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

bool Snippets::commit(OpEnv& env, const std::string& op, const std::vector<std::string>& args, const Backend& b,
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

} // namespace updraft::uds
