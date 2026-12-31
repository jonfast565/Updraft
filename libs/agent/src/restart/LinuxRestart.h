// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxRestart.h                                                                      |
// | Description: Linux: systemd's way where it runs, else shutdown.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "RestartTool.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// Linux: systemd's way where it runs, else shutdown.
class LinuxRestart : public RestartTool
{
public:
    std::vector<std::string> command() const override;
    bool wanted() const override;
};

} // namespace updraft::agent
