// +--------------------------------------------------------------------------------------------------+
// | File:        SystemdSession.h                                                                    |
// | Description: The fleet server as a unit of the person's own systemd, on Linux.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "OwnSession.h"

#include <string>
#include <vector>

namespace updraft::fleet_setup
{

// The fleet server as a unit of the person's own systemd, on Linux.
class SystemdSession : public OwnSession
{
public:
    void stop() override;

protected:
    std::string file() const override;
    std::string unit(const Spec& s) const override;
    std::string missing() const override;
    std::string begin() override;
    std::string again() override;

private:
    static std::string systemctl(std::vector<std::string> args);
};

} // namespace updraft::fleet_setup
