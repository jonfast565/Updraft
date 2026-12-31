#include "ScriptCommands.h"

#include <initializer_list>

namespace updraft::legacy
{

ScriptCommands::ScriptCommands(const CommandGroup::Tools& tools)
    : m_flow(tools),
      m_file(tools),
      m_text(tools),
      m_registry(tools),
      m_program(tools),
      m_system(tools)
{
    for (CommandGroup* const group :
         std::initializer_list<CommandGroup*>{ &m_flow, &m_file, &m_text, &m_registry, &m_program, &m_system })
    {
        m_all.merge(group->commands());
    }
}

const ScriptCommand* ScriptCommands::find(const std::string& name) const
{
    const auto it = m_all.find(name);

    return it == m_all.end() ? nullptr : &it->second;
}

} // namespace updraft::legacy
