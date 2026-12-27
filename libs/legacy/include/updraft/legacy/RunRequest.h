// +--------------------------------------------------------------------------------------------------+
// | File:        RunRequest.h                                                                        |
// | Description: What to run for an install on an old system: the verified file, its arguments,      |
// |              folder and time limit.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/model/InstallerSpec.h"

#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

namespace updraft::legacy
{

struct UPDRAFT_LEGACY_EXPORT RunRequest
{
    std::string file;   // the verified private copy
    std::string folder; // a private folder to run it in
    InstallerSpec::Type type = InstallerSpec::Type::Custom;
    std::vector<std::string> args;
    int timeoutSeconds = 3600;
    std::int64_t size = 0;    // of the file, 0 = not said
    bool attended = false;    // start it and return: its window is the point
    std::string applications; // where an application from an archive goes, "" = the system's own folder
    std::string output = {};  // a script's: the file, already there, that gets what it prints; "" = nowhere
    std::optional<InstallerSpec::Signer>
        signer = {};          // of the application in an archive, which signerProblem cannot see
    std::string startIn = {}; // the folder a program starts in, "" = `folder`

    const std::string& start() const { return startIn.empty() ? folder : startIn; }
};

} // namespace updraft::legacy
