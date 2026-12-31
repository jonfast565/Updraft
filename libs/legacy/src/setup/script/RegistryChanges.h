// +--------------------------------------------------------------------------------------------------+
// | File:        RegistryChanges.h                                                                   |
// | Description: Changes the registry for a setup script, with what was there in the journal first.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../Ground.h"
#include "../Journal.h"
#include "FileChanges.h"
#include "updraft/legacy/Registry.h"
#include "updraft/legacy/RegValue.h"

#include <string>

namespace updraft::legacy
{

// Changes the registry for a setup script, with what was there in the journal first. A system without one says so.
class RegistryChanges
{
public:
    RegistryChanges(Ground& ground, Journal& journal, FileChanges& files)
        : m_ground(ground),
          m_journal(journal),
          m_files(files)
    {}

    std::string write(const std::string& key, const std::string& name, const RegValue& value); // "" or why not
    std::string removeValue(const std::string& key, const std::string& name);
    std::string removeKey(const std::string& top);                                    // with all that is in it
    bool takeAway(const std::string& key, const std::string& name, std::string* why); // and the key, empty then

private:
    Ground& m_ground;
    Journal& m_journal;
    FileChanges& m_files;
};

} // namespace updraft::legacy
