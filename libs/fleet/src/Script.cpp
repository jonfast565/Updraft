#include "updraft/fleet/Script.h"

#include "CommandJson.h"
#include "CommandKindName.h"
#include "ScriptReader.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/ScriptCheck.h"
#include "updraft/script_text/ScriptLanguages.h"

#include <cctype>

namespace updraft::fleet
{

using base::Json;

namespace
{

const CommandKindName kKinds[] =
{
    {
        ScriptCheck::Kind::ExitCode,
        "exit-code"
    },
    {
        ScriptCheck::Kind::OutputContains,
        "output-contains"
    },
    {
        ScriptCheck::Kind::FileExists,
        "file-exists"
    },
    {
        ScriptCheck::Kind::Program,
        "program"
    },
};

}

const std::vector<std::string>& Script::interpreters()
{
    return ScriptLanguages::ids();
}

bool Script::read(const Json& o, Script* out, std::string* why)
{
    Script script;

    if (!ScriptReader::parts(o, &script, why))
    {
        return false;
    }

    *out = std::move(script);

    return true;
}

Json Script::toJson(const Script& s)
{
    return CommandJson::scriptJson(s);
}

std::string Script::kindName(ScriptCheck::Kind k)
{
    for (const CommandKindName& x : kKinds)
    {
        if (x.k == k)
        {
            return x.name;
        }
    }

    return {};
}

std::optional<ScriptCheck::Kind> Script::kindFromName(std::string_view name)
{
    for (const CommandKindName& x : kKinds)
    {
        if (name == x.name)
        {
            return x.k;
        }
    }

    return std::nullopt;
}

} // namespace updraft::fleet
