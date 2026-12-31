// +--------------------------------------------------------------------------------------------------+
// | File:        OsVersion.h                                                                         |
// | Description: The operating system's name and version as Qt's QSysInfo spelled them ("macOS       |
// |              Sequoia (15.2)", "macOS 27.2.1", "Ubuntu 24.04.1 LTS", "Windows 11 Version 24H2"),  |
// |              so telemetry facts and the rules written against them stay the same.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <functional>
#include <string>

namespace updraft::base
{

// The operating system's name and version as Qt's QSysInfo spelled them ("macOS Sequoia (15.2)", "macOS 27.2.1",
// "Ubuntu 24.04.1 LTS", "Windows 11 Version 24H2"), so telemetry facts and the rules written against them stay the
// same.
class UPDRAFT_BASE_EXPORT OsVersion
{
public:
    static std::string prettyName();
    static std::string kernelVersion(); // uname -r; Windows: major.minor.build

    // The pieces, for tests: macOS from its version numbers; Linux from the release files `read` returns ("" = missing)
    // and the uname "sysname release" fallback.
    static std::string macPrettyName(int major, int minor, int micro);
    static std::string linuxPrettyName(const std::function<std::string(const std::string& path)>& read,
                                       const std::string& unameFallback);
    static std::string readAll(const std::string& path); // "" when it can't be read

private:
    struct Release
    {
        std::string type;
        std::string version;
        std::string pretty;
    };

    static bool readEtcFile(const std::string& content, const std::string& idKey, const std::string& versionKey,
                            const std::string& prettyKey, Release& r);
    static const char* macCodename(int major, int minor);
};

} // namespace updraft::base
