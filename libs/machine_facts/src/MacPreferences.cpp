#include "updraft/machine_facts/MacPreferences.h"

#include "updraft/base/Text.h"

namespace updraft::agent
{

using base::Json;
using base::Text;

namespace
{

constexpr const char* kDefaults = "/usr/bin/defaults";

}

// "There is no such value" in the words of macOS up to 26, and of 27. Everything else is a failure, and what is there
// stays unknown.
bool MacPreferences::saysNone(const std::string& said)
{
    return Text::contains(said, "does not exist") || Text::contains(said, "Could not find key '") ||
           (Text::contains(said, "Error: Domain '") && Text::contains(said, "' not found"));
}

MacPreferences::Value MacPreferences::get(const std::string& file, const std::string& key) const
{
    const std::string path = "/Library/Preferences/" + file;
    const auto kind = m_host.exec()(kDefaults, { "read-type", path, key });

    if (!kind.started || kind.timedOut || kind.cancelled)
    {
        return { false, {} };
    }

    if (!kind.ok())
    {
        return { saysNone(kind.output), {} };
    }

    const auto value = m_host.ask(kDefaults, { "read", path, key });

    if (!value)
    {
        return { false, {} };
    }

    const std::string type = Text::trimmed(Text::replaceAll(kind.output, "Type is ", ""));
    return
    {
        true,
        Json().set("type", type).set("value", value->ends_with('\n') ? value->substr(0, value->size() - 1) : *value)
    };
}

std::string MacPreferences::set(const std::string& file, const std::string& key, const Json& value) const
{
    const std::string path = "/Library/Preferences/" + file;
    const std::string type = value["type"].asString();
    const std::string text = value["value"].asString();

    if (value.isNull())
    {
        return get(file, key).now.isNull() ? "" : m_host.tell(kDefaults, { "delete", path, key });
    }

    static const std::map<std::string, std::string> flags
    {
        {
            "string",
            "-string"
        },
        {
            "integer",
            "-int"
        },
        {
            "float",
            "-float"
        },
        {
            "boolean",
            "-bool"
        }
    };

    const auto flag = flags.find(type);

    if (flag == flags.end())
    {
        return "other-kind";
    }

    return m_host.tell(
        kDefaults, { "write", path, key, flag->second, type == "boolean" ? (text == "1" ? "true" : "false") : text });
}

bool MacPreferences::managed(const std::string& file, const std::string& key) const
{
    const std::string path = "/Library/Managed Preferences/" + file;

    return m_host.has(path + ".plist") && m_host.exec()(kDefaults, { "read", path, key }).ok();
}

} // namespace updraft::agent
