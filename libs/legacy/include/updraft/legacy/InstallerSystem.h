// +--------------------------------------------------------------------------------------------------+
// | File:        InstallerSystem.h                                                                   |
// | Description: What an installer needs of its system beyond legacy::Host: where the client goes,   |
// |              whether it runs, and what no package can do (a service, a group of icons).          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"

#include <string>
#include <vector>

namespace updraft::legacy
{

// What an installer needs of its system beyond legacy::Host: where the client goes, whether it runs, and what no
// package can do (a service, a group of icons).
class UPDRAFT_LEGACY_EXPORT InstallerSystem
{
public:
    virtual ~InstallerSystem() = default;

    virtual std::string refusal() const { return {}; } // "" or why this installer isn't for this system

    virtual std::string folder() const = 0;                                 // where the client is, or where it would go
    virtual std::string folderProblem(const std::string& folder) const = 0; // "" or why it can't go there
    virtual std::string installed(const std::string& folder) const = 0; // the version of the client there, "" = none

    virtual std::string fleetFile() const { return {}; } // a config.jsn beside the installer

    virtual std::string startLabel() const { return "&Check for updates at every start"; }

    virtual std::string noStart() const { return {}; } // "" or why it can't do that here

    // The optional sections of the client's package to install here.
    virtual std::vector<std::string> sections(bool starts) const = 0;

    // Closes the client, its window and its service, so that their files can be replaced: "" or why not.
    virtual std::string stop(const std::string& folder) = 0;
    // Runs again what stop() closed.
    virtual void resume(const std::string& folder) = 0;
    // Makes the folder, for administrators only where the system knows them: "" or why not.
    virtual std::string prepare(const std::string& folder) = 0;
    // The new program was asked, and it answered with this version: "" or why not.
    virtual std::string proof(const std::string& folder, const std::string& version) = 0;
    // The service or the group of icons, new or as it is: "" or why not.
    virtual std::string settle(const std::string& folder, bool starts) = 0;

    // What settle() could not do and a person can do without: said at the end.
    virtual std::string advice() const { return {}; }

    // Where the log goes when there is no Updraft to keep it: "" = where files for a while are.
    virtual std::string logFolder() const { return {}; }

    // Takes both away again.
    virtual void unsettle(const std::string& folder) = 0;
};

} // namespace updraft::legacy
