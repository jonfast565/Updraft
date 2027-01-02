// +--------------------------------------------------------------------------------------------------+
// | File:        PretendRestarter.h                                                                  |
// | Description: Starts a made-up computer again, or doesn't: then a program holds it up.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FakeMachine.h"
#include "updraft/legacy/Restarter.h"

namespace updraft::test
{

// Starts a made-up computer again, or doesn't: then a program holds it up.
class PretendRestarter : public legacy::Restarter
{
public:
    explicit PretendRestarter(FakeMachine& machine)
        : m_machine(machine)
    {
        machine.starter = this;
    }

    bool may() const override { return allowed; }

    std::string restart() override
    {
        ++asked;

        if (goesDown)
        {
            m_machine.uptime = 20;
        }

        return why;
    }

    int asked = 0;
    bool allowed = true;
    bool goesDown = true;
    std::string why;

private:
    FakeMachine& m_machine;
};

} // namespace updraft::test
