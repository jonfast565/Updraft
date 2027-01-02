// +--------------------------------------------------------------------------------------------------+
// | File:        MacScript.h                                                                         |
// | Description: Mac OS 9's batch file: an AppleScript as plain text.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/RunResult.h"

#include <cstddef>
#include <functional>
#include <string>

namespace updraft::macos9
{

class AppleScript;

// Mac OS 9's batch file: an AppleScript as plain text. It ends with 0, or with the number of the error that stopped it
// (`error number 5`), which is judged like an installer's exit code.
class MacScript
{
public:
    static constexpr std::size_t kMaxBytes = 256 * 1024;
    static legacy::RunResult run(const std::string& source, int timeoutSeconds,
                                 const std::function<void()>& idle); // idle: called now and then meanwhile

private:
    static constexpr std::size_t kMostShown = 64 * 1024;

    static std::string shown(AppleScript& as, unsigned long value); // as the Script Editor would show it
};

} // namespace updraft::macos9
