// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptBuild.h                                                                       |
// | Description: Makes packages of a script that is open: one to install, or one that only shows the |
// |              wizard.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ide_ui/Export.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Diagnostic.h"
#include "updraft/uds/Host.h"
#include "updraft/uds/Program.h"
#include "updraft/uds/RequirementStatus.h"

#include <functional>
#include <string>
#include <vector>

namespace updraft::ide_ui
{

// Makes packages of a script that is open: one to install, or one that only shows the wizard.
class UPDRAFT_IDE_UI_EXPORT ScriptBuild
{
public:
    struct Script
    {
        // what messages call it, and its text
        std::string name;
        std::string text;
        std::string folder;  // where !include looks; "" = nowhere
        std::string payload; // the folder with the files to install; "" = not chosen
    };

    struct Made
    {
        std::string error; // "" when it worked
        std::vector<uds::Diagnostic> diagnostics;
        bool there = false; // the file exists, and nobody said to replace it

        bool ok() const { return error.empty(); }
    };

    struct Checked
    {
        std::string error; // "" when it could be checked
        std::vector<uds::RequirementStatus> results;
    };

    static std::vector<uds::Diagnostic> check(const Script& s); // on every system, without looking at the payload

    // Who waits for a build, asked from its thread.
    struct Host
    {
        std::function<bool(std::int64_t done, std::int64_t total)> progress; // false stops it; nothing is left then
        std::function<bool()> commit; // the last moment to stop: false when it was
        bool replace = false;
    };

    // The file appears when it is whole.
    static Made package(const Script& s, const std::string& platform, const std::string& file, const Host& host);
    // What its file is called: "form-1.0.0-macos-arm64.upkg"; "" when the script has problems on that system.
    static std::string fileName(const Script& s, const std::string& platform);
    // For this computer, without the files, the requirements and the activation: enough to walk through the wizard.
    // Only the licence text and the wizard's pictures are taken from the payload.
    static Made preview(const Script& s, const std::string& file);
    static Checked checkHere(const Script& s); // this computer against the requirements; installs nothing

private:
    static uds::CompileOptions options(const Script& s, const std::string& platform);
    static Made write(const uds::Program& p, const std::string& payload, const std::string& file, const Host& host);
    static void copyShown(const uds::Program& p, const std::string& from, const std::string& to);
};

} // namespace updraft::ide_ui
