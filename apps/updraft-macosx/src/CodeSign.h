// +--------------------------------------------------------------------------------------------------+
// | File:        CodeSign.h                                                                          |
// | Description: Asks the system who signed something.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::macosx
{

// Asks the system who signed something. Every answer is "" when it is this team, over unchanged contents, else why not.
class CodeSign
{
public:
    static bool isTeam(const std::string& team);
    static bool readsPackages();     // Mac OS X 10.7 and later
    static bool readsApplications(); // 10.9.5: before, the system does not look at all of an application
    static std::string package(const std::string& file, const std::string& team);
    static std::string application(const std::string& path, const std::string& team);
};

} // namespace updraft::macosx
