// +--------------------------------------------------------------------------------------------------+
// | File:        GoingBack.h                                                                         |
// | Description: Whether a machine may do as the policy says when that takes it back.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"
#include "updraft/model/Export.h"
#include "updraft/model/Policy.h"
#include "updraft/model/Resolution.h"
#include "updraft/model/ResolveContext.h"
#include "updraft/model/Trust.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace updraft
{

// Whether a machine may do as the policy says when that takes it back. A person's policy may; one that a server signed
// only with a StepBack. The one rule of the agent and of the clients for old systems. What a person orders by a
// command, or undoes at the machine, doesn't ask here.
class UPDRAFT_MODEL_EXPORT GoingBack
{
public:
    // `signer`: whose word the policy is (AcceptedSerials::newestBy).
    GoingBack(const Trust& trust, const Policy& policy, std::string_view signer, std::string machineId,
              base::TimePoint now);

    // Whether the first version is older than the second; nothing when that can't be told.
    using Older = std::function<std::optional<bool>(const std::string&, const std::string&)>;
    bool allowed(const ResolveContext& ctx, const std::string& had, const std::string& to, const Older& older) const;
    // `r`, or Blocked with a reason. `had`: the version installed now, or the last one before it was removed:
    // installing an older one afterwards is going back, too.
    Resolution check(Resolution r, const ResolveContext& ctx, const std::optional<base::Version>& had) const;
    static std::string reason(const std::string& had, const std::string& to);

private:
    bool meantForIt(const ResolveContext& ctx, const std::string& to) const;
    const Trust& m_trust;
    const Policy& m_policy;
    std::string m_machine;
    base::TimePoint m_now;
    bool m_byPerson;
};

} // namespace updraft
