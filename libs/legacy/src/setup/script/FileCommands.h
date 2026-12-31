// +--------------------------------------------------------------------------------------------------+
// | File:        FileCommands.h                                                                      |
// | Description: Files and folders.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CommandGroup.h"

#include <string>

namespace updraft::legacy
{

// Files and folders.
class FileCommands : public CommandGroup
{
public:
    using CommandGroup::CommandGroup;

    Commands commands() override;

private:
    std::string setOutPath(const ScriptCall& c);
    std::string file(const ScriptCall& c);
    std::string deleteFile(const ScriptCall& c);
    std::string rmDir(const ScriptCall& c);
    std::string rename(const ScriptCall& c);
    std::string copyFiles(const ScriptCall& c);
    std::string createDirectory(const ScriptCall& c);
    std::string chmod(const ScriptCall& c);
    std::string symlink(const ScriptCall& c);
    std::string addPlace(const base::Json& entry, std::vector<FileChanges::Place>* files); // or makes the folder it is
};

} // namespace updraft::legacy
