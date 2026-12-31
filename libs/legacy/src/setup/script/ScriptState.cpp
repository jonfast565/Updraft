#include "ScriptState.h"

#include "updraft/base/Text.h"
#include "updraft/uds/Strings.h"

#include <utility>

namespace updraft::legacy
{

using base::Text;
using uds::Strings;

std::string ScriptState::var(const std::string& name) const
{
    const auto it = m_vars.find(name);

    return it == m_vars.end() ? std::string() : it->second;
}

void ScriptState::setFolder(const std::string& name, std::string value)
{
    set(name, std::move(value));
    isFolderVar(name);
}

std::optional<int> ScriptState::takeJump()
{
    return std::exchange(m_jump, std::nullopt);
}

void ScriptState::result(const std::string& name, const std::optional<std::string>& value)
{
    set(name, Text::sanitizeUtf8(value.value_or(std::string())));
    set("LASTERROR", value ? "0" : "1");
}

std::optional<std::string> ScriptState::expand(const std::string& text, std::string* why, bool command) const
{
    const auto value = [this](const std::string& n) -> std::optional<std::string>
    {
        const auto it = m_vars.find(n);

        return it == m_vars.end() ? std::nullopt : std::optional<std::string>(it->second);
    };

    if (!command)
    {
        return Strings::interpolate(text, value, why);
    }

    auto line = Strings::interpolateCommand(text, value, why);

    if (!line || m_ground.host.paths().style() != Paths::Style::Windows)
    {
        return line;
    }

    if (*why = Strings::batchProblem(text, *line, value); !why->empty())
    {
        line.reset();
    }

    return line;
}

// Relative to $OUTDIR.
std::string ScriptState::path(const std::string& given) const
{
    if (Ground::absolute(given))
    {
        return Ground::clean(given);
    }

    return Ground::clean((var("OUTDIR").empty() ? var("INSTDIR") : var("OUTDIR")) + "/" + given);
}

std::string ScriptState::nativePaths(std::string text) const
{
    for (const std::string& name : m_folderVars)
    {
        if (const std::string currentVar = var(name); currentVar.size() > 3)
        {
            text = Text::replaceAll(text, currentVar, m_ground.written(currentVar));
        }
    }

    return text;
}

} // namespace updraft::legacy
