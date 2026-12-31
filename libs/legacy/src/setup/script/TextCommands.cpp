#include "TextCommands.h"

#include "updraft/base/Text.h"
#include "updraft/uds/IniText.h"
#include "updraft/uds/JsonPath.h"

#include <optional>
#include <utility>

namespace updraft::legacy
{

using base::Json;
using base::Text;
using uds::IniText;
using uds::JsonPath;

CommandGroup::Commands TextCommands::commands()
{
    return
    {
        { "FileWrite", { by(this, &TextCommands::fileWrite) } },
        { "FileReplace", { by(this, &TextCommands::fileReplace) } },
        { "WriteINIStr", { by(this, &TextCommands::writeIni) } },
        { "ReadINIStr", { by(this, &TextCommands::readIni), { 0 } } },
        { "DeleteINIStr", { by(this, &TextCommands::deleteIni) } },
        { "JsonSet", { by(this, &TextCommands::jsonSet) } },
        { "JsonGet", { by(this, &TextCommands::jsonGet), { 0 } } },
    };
}

std::string TextCommands::fileWrite(const ScriptCall& c)
{
    const std::string currentPath = m_state.path(c.a[0]);
    std::string why;
    const auto before = c.has("append") ? m_files.text(currentPath, &why) : std::optional<std::string>(std::string());

    return before ? m_files.store(currentPath, *before + c.a[1]) : why;
}

std::string TextCommands::fileReplace(const ScriptCall& c)
{
    const std::string currentPath = m_state.path(c.a[0]);
    std::string why;

    if (c.a[1].empty())
    {
        return "the text to find is empty";
    }

    if (!m_files.isFile(currentPath))
    {
        return currentPath + " does not exist";
    }

    const auto before = m_files.text(currentPath, &why);

    if (!before)
    {
        return why;
    }

    return Text::contains(*before, c.a[1]) ? m_files.store(currentPath, Text::replaceAll(*before, c.a[1], c.a[2]))
                                           : std::string();
}

std::string TextCommands::writeIni(const ScriptCall& c)
{
    const std::string currentPath = m_state.path(c.a[0]);
    std::string why;

    if (c.a[1].empty() || c.a[2].empty())
    {
        return "a section and a key are needed";
    }

    const auto before = m_files.text(currentPath, &why);

    if (!before)
    {
        return why;
    }

    IniText ini = IniText::parse(*before);

    ini.set(c.a[1], c.a[2], c.a[3]);
    return m_files.store(currentPath, ini.serialize());
}

std::string TextCommands::deleteIni(const ScriptCall& c)
{
    const std::string currentPath = m_state.path(c.a[0]);
    std::string why;
    const auto before = m_files.text(currentPath, &why);

    if (!before)
    {
        return why;
    }

    IniText ini = IniText::parse(*before);

    return ini.get(c.a[1], c.a[2]) ? (ini.remove(c.a[1], c.a[2]), m_files.store(currentPath, ini.serialize()))
                                   : std::string();
}

std::string TextCommands::readIni(const ScriptCall& c)
{
    const std::string currentPath = m_state.path(c.a[1]);
    std::string why;
    const auto now = m_files.text(currentPath, &why);

    m_state.result(c.a[0], now ? IniText::parse(*now).get(c.a[2], c.a[3]) : std::nullopt);
    return {};
}

std::string TextCommands::jsonSet(const ScriptCall& c)
{
    const std::string currentPath = m_state.path(c.a[0]);
    std::string why;
    const auto at = JsonPath::parse(c.a[1], &why);
    auto value = at ? JsonPath::value(c.a[2], &why) : std::nullopt;

    if (!value)
    {
        return why;
    }

    const auto before = m_files.text(currentPath, &why);

    if (!before)
    {
        return why;
    }

    auto doc = m_ground.there(currentPath) ? JsonPath::document(*before, &why) : std::optional<Json>(Json::Object{});

    if (!doc)
    {
        return currentPath + " is not valid JSON: " + why;
    }

    return at->set(*doc, std::move(*value), &why) ? m_files.store(currentPath, JsonPath::write(*doc)) : why;
}

std::string TextCommands::jsonGet(const ScriptCall& c)
{
    std::string why;
    const auto at = JsonPath::parse(c.a[2], &why);

    if (!at)
    {
        return why;
    }

    const std::string currentPath = m_state.path(c.a[1]);
    const auto now = m_files.isFile(currentPath) ? m_files.text(currentPath, &why) : std::nullopt;
    const auto doc = now ? JsonPath::document(*now, &why) : std::nullopt;
    const Json* json = doc ? at->get(*doc) : nullptr;

    m_state.result(c.a[0], json ? std::optional<std::string>(JsonPath::text(*json)) : std::nullopt);
    return {};
}

} // namespace updraft::legacy
