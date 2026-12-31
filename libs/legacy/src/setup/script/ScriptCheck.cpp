#include "ScriptCheck.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <set>
#include <utility>

namespace updraft::legacy
{

using base::Text;
using uds::Instr;

ScriptCheck::ScriptCheck(const Ground& ground, const PackageFile& package, const ScriptCommands& commands,
                         std::vector<std::string> sections)
    : m_ground(ground),
      m_package(package),
      m_program(*package.program),
      m_commands(commands),
      m_sections(std::move(sections))
{}

std::string ScriptCheck::codeRefusal(const std::vector<Instr>& code) const
{
    static const std::set<std::string> control = { "__jmp", "__jf", "Call", "Return", "Abort", "Quit" };
    for (const Instr& i : code)
    {
        if (control.count(i.op) || i.nofail)
        {
            continue; // one that may fail is skipped when it runs
        }

        if (!m_commands.find(i.op))
        {
            return "Its script uses " + i.op + ", which this client does not have";
        }

        if (const std::string why = m_ground.computer.lacks(i.op); !why.empty())
        {
            return "Its script uses " + i.op + ": " + why;
        }
    }

    return {};
}

bool ScriptCheck::isLeftOut(const uds::SectionIR& section) const
{
    return section.optional && !section.required &&
           std::find(m_sections.begin(), m_sections.end(), section.id) == m_sections.end();
}

bool ScriptCheck::isOfLeftOutPart(const uds::RequirementIR& r) const
{
    for (const auto& section : m_program.sections)
    {
        if (!r.section.empty() && base::Text::equalsIgnoreCase(section.id, r.section))
        {
            return isLeftOut(section);
        }
    }

    return false;
}

std::string ScriptCheck::requirementRefusal(const uds::RequirementIR& r)
{
    static const std::set<std::string> known = { "os", "diskspace", "check" };

    return known.count(r.kind) ? std::string()
                               : "It asks for a " + r.kind + (r.args.empty() ? "" : " (" + r.args[0] + ")") +
                                     ", which this client cannot look for";
}

std::string ScriptCheck::pageRefusal(const uds::PageIR& page)
{
    for (const auto& field : page.fields)
    {
        if (field.required && field.showIf.empty() && (field.kind == "check" ? field.def != "1" : field.def.empty()))
        {
            return "It needs an answer (" + field.label + "), and this client cannot ask";
        }
    }

    return {};
}

std::string ScriptCheck::pathRefusal(const std::string& path) const
{
    for (const std::string& part : Text::split(path, '/'))
    {
        if (const std::string why = m_ground.impossible(part); !why.empty())
        {
            return "The name " + part + " " + why;
        }
    }

    return {};
}

std::string ScriptCheck::refusal() const
{
    if (m_program.execLevel == "admin" && !m_ground.computer.administrator())
    {
        return "It needs an administrator";
    }

    if (m_program.activation.enabled())
    {
        return "It has to be activated, which this client cannot do";
    }

    for (const auto& requirement : m_program.requirements)
    {
        if (isOfLeftOutPart(requirement))
        {
            continue;
        }

        if (const std::string why = requirementRefusal(requirement); !why.empty())
        {
            return why;
        }
    }

    for (const auto& section : m_program.sections)
    {
        if (const std::string why = isLeftOut(section) ? "" : codeRefusal(section.code); !why.empty())
        {
            return why;
        }
    }

    for (const auto& function : m_program.functions)
    {
        if (const std::string why = codeRefusal(function.code); !why.empty())
        {
            return why;
        }
    }

    for (const auto& page : m_program.pages)
    {
        if (const std::string why = pageRefusal(page); !why.empty())
        {
            return why;
        }
    }

    for (const auto& [path, item] : m_package.items)
    {
        if (const std::string why = pathRefusal(path); !why.empty())
        {
            return why;
        }
    }

    return {};
}

} // namespace updraft::legacy
