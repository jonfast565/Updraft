// +--------------------------------------------------------------------------------------------------+
// | File:        SystemProbe.h                                                                       |
// | Description: What `Requires` asks of the real machine, and how it compares versions.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_runtime/Export.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::uds
{

// What `Requires` asks of the real machine, and how it compares versions. Facts only: an unknown answer is
// "" or -1, never a pass.
class UPDRAFT_UDS_RUNTIME_EXPORT SystemProbe
{
public:
    // Dotted version numbers compared the way the Qt code compared them: the leading numeric segments
    // ("14.38.33130.00" -> 14.38.33130.0, "1.2abc" -> 1.2); a longer version is newer than its prefix (1.2.0 > 1.2).
    using Segments = std::vector<std::uint64_t>;
    static Segments segments(std::string_view text);
    static int compare(const Segments& a, const Segments& b);
    static std::string format(const Segments& v);
    static bool atLeast(const std::string& have, const std::string& need); // need "" = anything
    // The first run of dotted digits in some program's output ("Python 3.11.2" -> "3.11.2").
    static std::string firstVersion(std::string_view text);
    // From `dotnet --list-runtimes`: the newest runtime of `family`, of major version `major` (-1 = any).
    static std::string newestRuntime(std::string_view listing, const std::string& family, int major);

    // The running OS: macOS and Windows major.minor.patch/build, Linux the kernel release.
    static std::string osVersion();
    // The OS product version as QSysInfo::productVersion gave it to scripts (OSVersion): macOS "major.minor.patch",
    // Linux the os-release VERSION_ID, Windows "10" / "11" for desktop releases (unverified); "unknown" when
    // unreadable.
    static std::string productVersion();
    // Whether windows can be shown here. `sysRoot`: the sandbox's root, "" = this computer.
    static bool hasDesktop(std::string_view os, const std::string& sysRoot);
    // What a detection command prints (stdout and stderr, at most 64 KiB), "" if it cannot run or takes over 15 s.
    static std::string commandOutput(const std::string& command);
    // `path` with the platform's separators, for messages.
    static std::string nativeSeparators(std::string path);

private:
    static bool isDigit(char c) { return c >= '0' && c <= '9'; }

    // Where the number that starts at `at` ends; *dotted when it has more than one part.
    static std::size_t numberEnd(std::string_view text, std::size_t at, bool* dotted);
    static std::vector<std::string> wordsOf(const std::string& line);
};

} // namespace updraft::uds
