// +--------------------------------------------------------------------------------------------------+
// | File:        OwnFile.h                                                                           |
// | Description: Changes of a machine's own settings from its window (`updraftd settings-apply`):    |
// |              run by an administrator for a machine-wide agent, by its user for a user's own.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/settings/SettingsEdit.h"

#include <string>
#include <string_view>

namespace updraft::agent
{

// Changes of a machine's own settings from its window (`updraftd settings-apply`): run by an administrator for a
// machine-wide agent, by its user for a user's own. What it reads comes from somebody who may be neither, so everything
// is checked again here.
class UPDRAFT_AGENT_EXPORT OwnFile
{
public:
    using Edit = settings::SettingsEdit;

    enum Exit
    {
        Done = 0,
        Refused = 1,
        Stale = 4
    }; // Stale: the file was changed since the window read it

    // "" = it would work; nothing is written.
    static std::string check(const std::string& configFile, const Edit& edit)
    {
        return change(configFile, edit, false);
    }

    static std::string apply(const std::string& configFile, const Edit& edit) { return change(configFile, edit, true); }

    // `changes`: a file with a SettingsEdit, read once; `sha256`: what the window wrote into it. Prints why not.
    static int run(const std::string& configFile, const std::string& changes, const std::string& sha256);
    // An agent that runs with that file is told to read it again. False when none answers: it will read it when it
    // starts.
    static bool tell(const std::string& configFile);
    // The file with `text` in it, its group and rights as before. "" or why not.
    static std::string write(const std::string& configFile, std::string_view text);
    // Takes one key out, if it is there. "" or why not.
    static std::string without(const std::string& configFile, const std::string& key);

private:
    static std::string change(const std::string& configFile, const Edit& edit, bool writes);
};

} // namespace updraft::agent
