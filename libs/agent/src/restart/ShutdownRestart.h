// +--------------------------------------------------------------------------------------------------+
// | File:        ShutdownRestart.h                                                                   |
// | Description: macOS and Haiku: one program that is always there.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "RestartTool.h"

#include <string>
#include <utility>
#include <vector>

namespace updraft::agent
{

// macOS and Haiku: one program that is always there.
class ShutdownRestart : public RestartTool
{
public:
    explicit ShutdownRestart(std::vector<std::string> command)
        : m_command(std::move(command))
    {}

    std::vector<std::string> command() const override { return m_command; }

private:
    std::vector<std::string> m_command;
};

} // namespace updraft::agent
