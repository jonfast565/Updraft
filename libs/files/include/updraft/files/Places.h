// +--------------------------------------------------------------------------------------------------+
// | File:        Places.h                                                                            |
// | Description: Folders that every system has under a path of its own: "{logs}" is "/var/log" here  |
// |              and "C:/Windows/Logs" there.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Export.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace updraft::files
{

// Folders that every system has under a path of its own: "{logs}" is "/var/log" here and "C:/Windows/Logs" there. So
// one operation fits machines of different systems, and a file browser knows where people look first.
class UPDRAFT_FILES_EXPORT Places
{
public:
    static const std::vector<std::string>& all(); // their names: "programs", "logs"

    // `system` as base::Platform::osName says it. "" when that system has none.
    static std::string path(const std::string& place, const std::string& system);

    using Find = std::function<std::string(const std::string& place)>; // "": there is none

    // "{logs}/updraft" with the folder in place of its name, and any other path as it is; nothing when this system
    // doesn't have that place.
    static std::optional<std::string> filled(const std::string& path, const std::string& system);
    static std::optional<std::string> filled(const std::string& path, const Find& find);
};

} // namespace updraft::files
