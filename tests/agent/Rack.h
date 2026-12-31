// +--------------------------------------------------------------------------------------------------+
// | File:        Rack.h                                                                              |
// | Description: Three made-up services, one of them fixed, behind the agent's service handling.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FakeMachine.h"
#include "updraft/machine_care/SystemServices.h"

using namespace updraft;
using namespace updraft::agent;

struct Rack
{
    std::vector<manage::Service> all
    {
        {
            "nginx.service",
            "",
            manage::ServiceState::Running,
            manage::AtStart::On,
            0,
            ""
        },
        {
            "cups.service",
            "",
            manage::ServiceState::Stopped,
            manage::AtStart::Off,
            0,
            ""
        },
        {
            "dbus.service",
            "",
            manage::ServiceState::Running,
            manage::AtStart::Fixed,
            0,
            "system-service"
        }
    };
    std::vector<std::string> told;
    std::string trouble;

    std::shared_ptr<SystemServices> services()
    {
        return std::make_shared<SystemServices>(std::make_unique<FakeMachine>(all, told, trouble));
    }
};
