#include "CommandJson.h"

#include "updraft/base/Json.h"
#include "updraft/fleet/Script.h"
#include "updraft/fleet/ScriptCheck.h"

#include <cctype>

namespace updraft::fleet
{

base::Json CommandJson::stringArray(const std::vector<std::string>& items)
{
    base::Json array = base::Json::Array{};

    for (const std::string& s : items)
    {
        array.push(s);
    }

    return array;
}

base::Json CommandJson::scriptJson(const Script& s)
{
    base::Json checks = base::Json::Array{};

    for (const ScriptCheck& k : s.checks)
    {
        base::Json json;

        json.set("name", k.name).set("kind", Script::kindName(k.kind)).set("value", k.value);

        if (!k.args.empty())
        {
            json.set("args", stringArray(k.args));
        }

        checks.push(std::move(json));
    }

    base::Json json;

    json.set("interpreter", s.interpreter).set("body", s.body).set("timeout_sec", s.timeoutSec);

    if (!s.args.empty())
    {
        json.set("args", stringArray(s.args));
    }

    if (!s.checks.empty())
    {
        json.set("checks", std::move(checks));
    }

    return json;
}

} // namespace updraft::fleet
