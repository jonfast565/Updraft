// +--------------------------------------------------------------------------------------------------+
// | File:        PolicyTarget.h                                                                      |
// | Description: What a signed policy says about one product on a machine beyond its target version, |
// |              for the agent and the clients for old systems.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"
#include "updraft/model/ChannelTarget.h"
#include "updraft/model/Export.h"
#include "updraft/model/Policy.h"
#include "updraft/model/Resolution.h"
#include "updraft/model/ResolveContext.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// What a signed policy says about one product on a machine beyond its target version, for the agent and the clients for
// old systems.
class UPDRAFT_MODEL_EXPORT PolicyTarget
{
public:
    // The channel's install_at and the host groups' schedules: a floor under everything else that gates installing.
    std::vector<InstallSchedule> publisher;
    std::optional<base::TimePoint> floor; // the channel's install_at
    int forceAfterHours = -1;             // how long the target may wait for approval

    // The first moment at or after `now` that every publisher schedule allows (`now` when they all do).
    base::TimePoint nextAllowed(base::TimePoint now) const;
    std::optional<base::TimePoint> waitsUntil(base::TimePoint now) const; // the same, nullopt when that is now

    // The schedules and approval deadline for `res`'s target on `ctx`'s channel and host groups.
    static PolicyTarget of(const Policy& policy, const ResolveContext& ctx, const Resolution& res);

    // A version to download ahead of time, with why: "next" (announced) or "rollout" (the staged rollout has not
    // reached this machine). Never a recalled version, one not newer than the installed one, the target itself, or one
    // that failed here before.
    struct Ahead
    {
        base::Version version;
        std::string why;
    };

    static std::optional<Ahead> fetchAhead(const Policy& policy, const ResolveContext& ctx, const Resolution& res,
                                           std::string_view failedVersion);

private:
    static const ChannelTarget* channel(const Policy& policy, const ResolveContext& ctx);
    static std::vector<InstallSchedule> schedulesFor(const Policy& policy, const ResolveContext& ctx);
    bool moveOn(base::TimePoint* time) const; // past every schedule that doesn't allow it, once; false: all do
};

} // namespace updraft
