// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxBackends.h                                                                     |
// | Description: The Linux backends this build has; the others are not declared to exist (see        |
// |              DeskLinux.cmake).                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Desktop.h"

namespace updraft::desk
{

// The Linux backends this build has; the others are not declared to exist (see DeskLinux.cmake).
class LinuxBackends
{
public:
    static std::unique_ptr<Desktop> x11(std::string* why); // null and why when it cannot be used
    static std::unique_ptr<Desktop> wayland(const std::string& stateDir, std::string* why);
};

} // namespace updraft::desk
