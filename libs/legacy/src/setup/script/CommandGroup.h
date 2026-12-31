// +--------------------------------------------------------------------------------------------------+
// | File:        CommandGroup.h                                                                      |
// | Description: Some commands of a setup script that belong together.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../Ground.h"
#include "../Journal.h"
#include "../PackageFile.h"
#include "FileChanges.h"
#include "RegistryChanges.h"
#include "ScriptCommand.h"
#include "ScriptState.h"

#include <functional>
#include <map>
#include <string>

namespace updraft::legacy
{

// Some commands of a setup script that belong together. A new command is a line in the commands() of one of them, a new
// group one in ScriptCommands. They mean what they mean in libs/uds_runtime.
class CommandGroup
{
public:
    using Commands = std::map<std::string, ScriptCommand>;

    struct Tools
    {
        Ground& ground;
        Journal& journal;
        const PackageFile& package;
        ScriptState& state;
        FileChanges& files;
        RegistryChanges& registry;
        std::string work; // a private folder, as the system writes it
        int seconds;      // the most a program it starts may take
    };

    explicit CommandGroup(const Tools& tools)
        : m_ground(tools.ground),
          m_journal(tools.journal),
          m_package(tools.package),
          m_state(tools.state),
          m_files(tools.files),
          m_registry(tools.registry),
          m_work(tools.work),
          m_seconds(tools.seconds)
    {}

    CommandGroup(const CommandGroup&) = delete;
    CommandGroup& operator=(const CommandGroup&) = delete;
    virtual ~CommandGroup() = default;

    virtual Commands commands() = 0;

protected:
    // A method of the group as what runs a command.
    template <class Group>
    static std::function<std::string(const ScriptCall&)> by(Group* group,
                                                            std::string (Group::*method)(const ScriptCall&))
    {
        return [group, method](const ScriptCall& call)
        {
            return (group->*method)(call);
        };
    }

    Ground& m_ground;
    Journal& m_journal;
    const PackageFile& m_package;
    ScriptState& m_state;
    FileChanges& m_files;
    RegistryChanges& m_registry;
    std::string m_work;
    int m_seconds;
};

} // namespace updraft::legacy
