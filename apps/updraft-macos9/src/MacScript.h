#pragma once
#include "updraft/legacy/Host.h"

#include <cstddef>
#include <functional>
#include <string>

namespace updraft::macos9
{

// Mac OS 9's batch file: an AppleScript as plain text. It ends with 0, or with the number of the error that stopped it
// (`error number 5`), which is judged like an installer's exit code.
class MacScript
{
public:
    static constexpr std::size_t kMaxBytes = 256 * 1024;
    static legacy::RunResult run(const std::string& source, int timeoutSeconds,
                                 const std::function<void()>& idle); // idle: called now and then meanwhile
};

} // namespace updraft::macos9
