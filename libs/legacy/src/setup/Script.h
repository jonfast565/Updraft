// +--------------------------------------------------------------------------------------------------+
// | File:        Script.h                                                                            |
// | Description: Runs a package's compiled script, silently, with everything it changes in the       |
// |              journal first: its sections, jumps and conditions.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Installed.h"
#include "Journal.h"
#include "PackageFile.h"
#include "script/FileChanges.h"
#include "script/RegistryChanges.h"
#include "script/ScriptCheck.h"
#include "script/ScriptCommands.h"
#include "script/ScriptState.h"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace updraft::legacy
{

// Runs a package's compiled script, silently, with everything it changes in the journal first: its sections, jumps and
// conditions. The commands are in groups (script/ScriptCommands.h); docs/old-systems.md lists the ones that are not
// here.
class Script
{
public:
    struct Run
    {
        std::string mode;                       // install | upgrade | downgrade | repair
        std::string previous;                   // the version before
        std::string work;                       // a private folder, as the system writes it
        int seconds = 3600;                     // the most a program it starts may take
        std::string into = {};                  // goes before the script's own InstallDir
        std::string applications = {};          // the owner's folder for applications, "" = the system's
        std::vector<std::string> sections = {}; // the optional ones that were chosen
    };

    Script(Ground& ground, Journal& journal, const PackageFile& package, Run run);
    Script(const Script&) = delete;
    Script& operator=(const Script&) = delete;

    std::string refusal() const { return m_check.refusal(); } // "" or why not; asked before anything is changed

    bool run(std::string* why);
    bool takeAway(const std::string& dir, const std::set<Installed>& items, std::string* why); // instead of run()

    std::string folder() const { return m_state.var("INSTDIR"); }

    bool restart() const { return m_state.var("REBOOT_REQUIRED") == "1"; }

    FileChanges& files() { return m_files; }

private:
    enum class Flow
    {
        Next,
        Return,
        Quit,
        Fail
    };

    void setUp(Run run);
    std::string requirement(const uds::RequirementIR& r);
    std::string systems(const uds::RequirementIR& r) const;
    std::string space(const uds::RequirementIR& r);
    Flow code(const std::vector<uds::Instr>& code, int depth);
    Flow step(const uds::Instr& in, int depth, int* at); // `at`: becomes the number of the next one
    Flow call(const std::string& function);
    Flow execute(const uds::Instr& in);
    Flow stopped(const uds::Instr& in, const std::string& why);
    bool addFlag(const std::string& name, const std::vector<std::string>& values, ScriptCall* call,
                 std::string* why) const;
    std::optional<bool> condition(const base::Json& c, std::string* why) const;
    std::optional<bool> conditions(const base::Json& list, bool all, std::string* why) const;

    Ground& m_ground;
    const uds::Program& m_program;
    std::string m_into;
    std::string m_why;
    std::int64_t m_steps = 0;
    ScriptState m_state;
    FileChanges m_files;
    RegistryChanges m_registry;
    ScriptCommands m_commands;
    ScriptCheck m_check;
};

} // namespace updraft::legacy
