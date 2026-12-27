#include "CommandJson.h"

#include "updraft/base/Json.h"
#include "updraft/fleet/Script.h"
#include "updraft/fleet/ScriptCheck.h"

#include <cctype>

namespace updraft::fleet
{

base::Json CommandJson::stringArray(const std::vector<std::string>& items)
{
    base::Json a = base::Json::Array{};

    for (const std::string& s : items)
    {
        a.push(s);
    }

    return a;
}

base::Json CommandJson::scriptJson(const Script& s)
{
    base::Json checks = base::Json::Array{};

    for (const ScriptCheck& k : s.checks)
    {
        base::Json o;
        o.set("name", k.name).set("kind", Script::kindName(k.kind)).set("value", k.value);

        if (!k.args.empty())
        {
            o.set("args", stringArray(k.args));
        }

        checks.push(std::move(o));
    }

    base::Json o;
    o.set("interpreter", s.interpreter).set("body", s.body).set("timeout_sec", s.timeoutSec);

    if (!s.args.empty())
    {
        o.set("args", stringArray(s.args));
    }

    if (!s.checks.empty())
    {
        o.set("checks", std::move(checks));
    }

    return o;
}

} // namespace updraft::fleet
