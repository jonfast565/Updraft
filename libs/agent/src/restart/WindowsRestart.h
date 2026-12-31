// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsRestart.h                                                                    |
// | Description: Windows: shutdown.exe, and the marks its updates leave.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "RestartTool.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// Windows: shutdown.exe, and the marks its updates leave.
class WindowsRestart : public RestartTool
{
public:
    std::vector<std::string> command() const override;
    bool wanted() const override;
};

} // namespace updraft::agent
