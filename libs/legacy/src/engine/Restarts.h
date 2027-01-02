// +--------------------------------------------------------------------------------------------------+
// | File:        Restarts.h                                                                          |
// | Description: Restarting this computer for a signed command, by the same rules as the agent       |
// |              (fleet::RestartPlan).                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Common.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/JobControl.h"
#include "updraft/fleet/RestartPlan.h"
#include "updraft/legacy/Commands.h"

#include <optional>
#include <string>

namespace updraft::legacy
{

// Restarting this computer for a signed command, by the same rules as the agent (fleet::RestartPlan). This client has
// no clock of its own: what is due is looked at with each check, and isDue() asks for one.
class Restarts
{
public:
    explicit Restarts(Common& common);

    void open(); // after the commands: a restart from before is settled
    Commands::Outcome order(const fleet::Command& command, const fleet::ApprovedBy& by);
    std::optional<Commands::Outcome> control(const fleet::JobControl& job); // nothing: it is about something else
    bool isDue() const;
    void look();               // warns, or restarts
    std::string words() const; // "2027-01-03 22:10, by Ada", "" = none is planned

private:
    static constexpr int kStands = 50; // seconds for one notice; what the fleet has to say is heard between two
    static constexpr int kEvery = 60;

    fleet::RestartPlan::Host around();
    bool warns() const; // it is time to tell whoever is here
    void warn();
    void save(const std::string& plan);

    Common& m_common;
    std::optional<fleet::RestartPlan> m_plan;
};

} // namespace updraft::legacy
