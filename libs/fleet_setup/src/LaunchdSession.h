// +--------------------------------------------------------------------------------------------------+
// | File:        LaunchdSession.h                                                                    |
// | Description: The fleet server as a LaunchAgent, on macOS.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "OwnSession.h"

#include <string>
#include <vector>

namespace updraft::fleet_setup
{

// The fleet server as a LaunchAgent, on macOS.
class LaunchdSession : public OwnSession
{
public:
    void stop() override;

protected:
    std::string file() const override;
    std::string unit(const Spec& s) const override;
    std::string begin() override;
    std::string again() override;

private:
    static std::string launchctl(const std::vector<std::string>& args);
    static std::string domain();
};

} // namespace updraft::fleet_setup
