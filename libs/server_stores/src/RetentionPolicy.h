// +--------------------------------------------------------------------------------------------------+
// | File:        RetentionPolicy.h                                                                   |
// | Description: How long the server keeps what agents and admins sent it.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// How long the server keeps what agents and admins sent it. A limit that was never set keeps everything, as the server
// did before there were limits; 0 is the owner saying so.
struct RetentionPolicy
{
    // A staged rollout is judged from the reports, commands and results stored here, and the server cannot tell which
    // rollouts are running (their plans are on the operator's machine), so an owner cannot set those ages lower than
    // this.
    static constexpr int kRolloutDays = 30;

    std::optional<int> outputDays;              // script output and install log text
    std::optional<int> reportsDays;             // install reports, and the list of install logs
    std::optional<int> commandsDays;            // finished commands and their results
    std::optional<int> auditDays;               // the server's record of admin actions
    std::optional<std::int64_t> outputCapBytes; // all stored output together
    int changesDays = 400; // what changed on machines (MachineChanges): limited unless the owner says otherwise

    int helpDays = 90; // requests for help (HelpStore), after the last thing that happened to them: the same

    static bool limited(const std::optional<int>& days) { return days.value_or(0) > 0; }

    bool capped() const { return outputCapBytes.value_or(0) > 0; }

    bool removesOutput() const { return limited(outputDays) || capped(); }

    bool removesAnything() const
    {
        return removesOutput() || limited(reportsDays) || limited(commandsDays) || limited(auditDays) ||
               changesDays > 0 || helpDays > 0;
    }
};
