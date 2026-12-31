// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptCheck.h                                                                       |
// | Description: What in a package this system or this client cannot do: asked before anything is    |
// |              changed.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../Ground.h"
#include "../PackageFile.h"
#include "ScriptCommands.h"

#include <string>
#include <vector>

namespace updraft::legacy
{

// What in a package this system or this client cannot do: asked before anything is changed.
class ScriptCheck
{
public:
    ScriptCheck(const Ground& ground, const PackageFile& package, const ScriptCommands& commands,
                std::vector<std::string> sections);

    std::string refusal() const; // "" or why it can't be installed here

    // Only an installer has somebody to choose optional parts; an update by the client has none.
    bool isLeftOut(const uds::SectionIR& section) const;
    bool isOfLeftOutPart(const uds::RequirementIR& r) const; // what only such a part needs doesn't matter

private:
    std::string codeRefusal(const std::vector<uds::Instr>& code) const;
    static std::string requirementRefusal(const uds::RequirementIR& r);
    static std::string pageRefusal(const uds::PageIR& page);
    std::string pathRefusal(const std::string& path) const;

    const Ground& m_ground;
    const PackageFile& m_package;
    const uds::Program& m_program;
    const ScriptCommands& m_commands;
    std::vector<std::string> m_sections; // the optional ones that were chosen
};

} // namespace updraft::legacy
