#pragma once
// The updates macOS and Windows make for themselves: Apple's softwareupdate, and Windows Update through its own API.
// (Linux gets its system from packages, so there the package manager's upgrade is the same thing.) What the tools say is
// read strictly here, without running anything, so both are tested on every platform.

#include "updraft/agent/Export.h"
#include "updraft/agent/PostureParser.h"
#include "updraft/base/Process.h"
#include "updraft/base/Time.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent {

class UPDRAFT_AGENT_EXPORT OsUpdates {
public:
    enum class Os { Linux, Mac, Windows };
    static Os here();

    struct MacItem {
        std::string label;      // what softwareupdate --install takes
        std::string title;
        bool restart = false;   // macOS itself: needs a restart, and on Apple silicon a person's password
    };
    // softwareupdate --list: every item, none, or nullopt when any part of it is not understood.
    static std::optional<std::vector<MacItem>> macList(std::string_view text);
    // From macOS' own last check: how many updates it recommends, and when it last looked.
    static PostureFact macWaiting(std::string_view count, std::string_view lastCheck, base::TimePoint now);

    // Fixed scripts for Windows PowerShell; they take no values. Neither ever restarts the machine.
    static const char *const kWindowsInstall;
    static const char *const kWindowsWaiting;   // from Windows' own last check, without going online
    struct WindowsResult {
        int installed = 0, failed = 0, left = 0;
        bool restart = false;
    };
    static std::optional<WindowsResult> windowsResult(std::string_view output);   // kWindowsInstall's last line
    static PostureFact windowsWaiting(int exitCode, std::string_view output);

    static std::vector<std::string> powerShellArgs(const std::string &script);
    static constexpr int kFreshDays = 7;        // an older check would say "nothing waiting" wrongly
};

} // namespace updraft::agent
