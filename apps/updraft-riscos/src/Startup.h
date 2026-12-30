// +--------------------------------------------------------------------------------------------------+
// | File:        Startup.h                                                                           |
// | Description: Whether Updraft starts with the desktop: a file of ours in the Tasks folder of the  |
// |              boot choices, as !Boot uses it.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

namespace updraft::riscos
{

// Whether Updraft starts with the desktop: a file of ours in the Tasks folder of the boot choices, as !Boot uses it.
class Startup
{
public:
    static constexpr const char* kQuietly = "-boot"; // only the icon on the icon bar

    static bool is();
    static std::string set(bool on, const std::string& program); // "" or why not; `program`: the application's folder

private:
    static std::string file(); // "" when this computer has no such folder
};

} // namespace updraft::riscos
