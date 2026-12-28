// +--------------------------------------------------------------------------------------------------+
// | File:        SetupSystem.h                                                                       |
// | Description: Where the client goes on System 6 to Mac OS 9, and what goes with it: an alias in   |
// |              the Startup Items folder.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/InstallerSystem.h"

#include <Files.h>
#include <string>
#include <vector>

namespace updraft::macos9
{

// Where the client goes on System 6 to Mac OS 9, and what goes with it: an alias in the Startup Items folder.
class SetupSystem : public legacy::InstallerSystem
{
public:
    std::string refusal() const override;
    std::string folder() const override;
    std::string folderProblem(const std::string& folder) const override;
    std::string installed(const std::string& folder) const override;
    std::string fleetFile() const override;

    std::string noStart() const override;
    std::string logFolder() const override;
    std::vector<std::string> sections(bool starts) const override;
    std::string stop(const std::string& folder) override;

    void resume(const std::string&) override {} // whoever quit it opens it again

    std::string prepare(const std::string& folder) override;
    std::string proof(const std::string& folder, const std::string& version) override;
    std::string settle(const std::string& folder, bool starts) override;
    std::string advice() const override;
    void unsettle(const std::string& folder) override;

    static std::vector<std::string> disks(); // those the client can go on, the System's first
    static std::string folderOn(const std::string& disk);
    static std::string open(const std::string& folder); // the client: "" or why not

private:
    static constexpr const char* kClient = "Updraft";
    static bool usable(const HParamBlockRec& about);
    static bool systemLocked();                        // the disk this Mac started from
    static std::string known(const std::string& disk); // where the Finder last saw the client there
    static std::string startAlias();                   // "" = this system starts nothing by itself
    static std::string removeAlias();
};

} // namespace updraft::macos9
