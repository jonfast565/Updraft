// +--------------------------------------------------------------------------------------------------+
// | File:        InstallGate.h                                                                       |
// | Description: When a release may install by itself, for the agent and the clients for old         |
// |              systems.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/model/Export.h"
#include "updraft/model/InstallSchedule.h"
#include "updraft/model/MaintenanceWindow.h"

#include <optional>
#include <string>

namespace updraft
{

// When a release may install by itself, for the agent and the clients for old systems. In this order:
//   1. never before the publisher's date;
//   2. in ask / download-only mode, approval (or the policy's force_after_hours running out);
//   3. a time the user chose;
//   4. otherwise the admin's install schedule, else the maintenance window.
class UPDRAFT_MODEL_EXPORT InstallGate
{
public:
    struct Inputs
    {
        base::TimePoint now;
        std::optional<base::TimePoint> publisherNext; // the publisher's next allowed time, when it is still ahead
        bool automatic = false;                       // install mode "auto"
        bool approved = false;
        std::optional<base::TimePoint> since;      // when the release started waiting
        std::optional<base::TimePoint> floor;      // the publisher's floor, where the force clock starts
        int forceAfterHours = -1;                  // < 0: never forced
        std::optional<base::TimePoint> chosen;     // the time the user approved it for
        const InstallSchedule* schedule = nullptr; // the admin's, when set
        const MaintenanceWindow* window = nullptr;
    };

    struct Result
    {
        std::string reason; // "" = may install now, else scheduled, approval or window
        std::optional<base::TimePoint> until;
    };

    static Result decide(const Inputs& in);

private:
    static std::optional<Result> approval(const Inputs& in);
    static Result slot(const Inputs& in);
};

} // namespace updraft
