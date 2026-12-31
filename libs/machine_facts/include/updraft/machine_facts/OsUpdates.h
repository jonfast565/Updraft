// +--------------------------------------------------------------------------------------------------+
// | File:        OsUpdates.h                                                                         |
// | Description: The updates macOS and Windows make for themselves, with strict reading of what      |
// |              their tools say.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// The updates macOS and Windows make for themselves: Apple's softwareupdate, and Windows Update through its own API.
// (Linux gets its system from packages, so there the package manager's upgrade is the same thing.) What the tools say
// is read strictly here, without running anything, so both are tested on every platform.

#include "updraft/base/Environment.h"
#include "updraft/base/Process.h"
#include "updraft/base/Time.h"
#include "updraft/machine_facts/Export.h"
#include "updraft/machine_facts/PostureFact.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent
{

class UPDRAFT_MACHINE_FACTS_EXPORT OsUpdates
{
public:
    enum class Os
    {
        Linux,
        Mac,
        Windows
    };
    static Os here();

    struct MacItem
    {
        std::string label; // what softwareupdate --install takes
        std::string title;
        bool restart = false; // macOS itself: needs a restart, and on Apple silicon a person's password
    };

    // softwareupdate --list: every item, none, or nullopt when any part of it is not understood.
    static std::optional<std::vector<MacItem>> macList(std::string_view text);
    // From macOS' own last check: how many updates it recommends, and when it last looked.
    static PostureFact macWaiting(std::string_view count, std::string_view lastCheck, base::TimePoint now);

    // Fixed scripts for Windows PowerShell. Values reach them only as UPDRAFT_WU_* environment variables (KB numbers,
    // days and the policy key), never inside the text. None ever restarts the machine.
    static const char* const kWindowsInstall; // ONLY: these KBs, held back or not ("" = all); SKIP: the held ones
    static const char* const
        kWindowsHolds; // makes Windows match UpdateHolds::values(); POLICY: the registry key to use
    static const char* const kWindowsPolicy;  // where Windows reads the pause of a group policy
    static const char* const kWindowsWaiting; // from Windows' own last check, without going online

    struct WindowsResult
    {
        // missing: asked for by number and neither offered nor installed
        int installed = 0;
        int failed = 0;
        int left = 0;
        int missing = 0;
        bool restart = false;
    };

    static std::optional<WindowsResult> windowsResult(std::string_view output); // kWindowsInstall's last line

    struct WindowsHolds
    {
        // waiting: not offered yet, so there is nothing to hide
        int held = 0;
        int waiting = 0;
        int failed = 0;
        std::string pause; // none | set | cleared | managed (somebody else's setting is there)
    };

    static std::optional<WindowsHolds> windowsHolds(std::string_view output); // kWindowsHolds' last line
    static PostureFact windowsWaiting(int exitCode, std::string_view output);
    static PostureFact windowsWaitingKbs(int exitCode, std::string_view output); // "KB5127648, KB5127690" or "none"

    // Whether Windows' updates are paused now: by its own status, a policy's start date or the end date Settings
    // writes.
    static PostureFact windowsPaused(std::optional<std::int64_t> status, std::string_view policyStart,
                                     std::string_view settingsEnd, base::TimePoint now);

    static std::vector<std::string> powerShellArgs(const std::string& script);
    static constexpr std::size_t kMaxKbs = 10; // named in a report: the server refuses text over 120 characters
    static constexpr int kFreshDays = 7;       // an older check would say "nothing waiting" wrongly

private:
    static std::optional<int> numbered(const std::string& word, const std::string& name);
    static std::string lastLine(std::string_view output);
};

} // namespace updraft::agent
