// +--------------------------------------------------------------------------------------------------+
// | File:        Policy.h                                                                            |
// | Description: channels.json from the policy repo: the central push / recall control plane.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"
#include "updraft/model/CarriedStepBack.h"
#include "updraft/model/ChannelTarget.h"
#include "updraft/model/Export.h"
#include "updraft/model/PackagePolicy.h"
#include "updraft/model/PackageTarget.h"
#include "updraft/model/ProductPolicy.h"
#include "updraft/model/Resolution.h"
#include "updraft/model/ResolveContext.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// channels.json from the policy repo: the central push / recall control plane.
struct UPDRAFT_MODEL_EXPORT Policy
{
    std::int64_t serial = 0;
    // Written only when a newer key is used (install_at, predownload, next, schedules). An agent refuses a policy whose
    // format is newer than it understands, so it never installs at the wrong time because it ignored a key.
    int format = 1;
    static constexpr int kSupportedFormat = 2;
    // From then on nothing new is done because of this policy. An older agent ignores the key, so it needs no newer
    // format.
    std::optional<base::TimePoint> expires;
    std::map<std::string, ProductPolicy> products;
    std::map<std::string, PackagePolicy> packages; // "packages": package products, by product name
    static constexpr std::size_t kMaxStepBacks = 100;
    std::vector<CarriedStepBack> stepBacks; // well-formed; whether one counts is for GoingBack to say

    const ProductPolicy* product(std::string_view name) const;
    static std::optional<Policy> fromJson(std::string_view json, std::string* error = nullptr);

    bool expired(base::TimePoint now) const { return expires && now >= *expires; }

    // Why nothing may be installed by it, "" = it may. Whoever can only hold back newer policies, or hand a fresh
    // machine an old one, gets no further than this. `least`: min_policy_serial of the machine's own settings.
    std::string refusal(std::int64_t least, base::TimePoint now) const;
    // Precedence: machine pin > host-group pin > platform override > channel (+ staged rollout).
    // Recalled versions are never targeted; machines running one are moved to `previous`.
    Resolution resolve(const ResolveContext& ctx) const;
    // The same precedence for a package product (no rollout): machine pin > host-group pin > platform > channel.
    PackageTarget packageTarget(const ResolveContext& ctx) const;

    static std::string readStepBacks(const base::Json& list, std::vector<CarriedStepBack>* out);
    static std::optional<Policy> failed(std::string* error, const std::string& msg);

private:
    // The steps of resolve(). Those that return false have the last word: the machine stays as it is, for `reason`.
    static std::optional<base::Version> pinned(const ProductPolicy& policy, const ResolveContext& ctx,
                                               std::string* reason);
    static bool fromChannel(const ProductPolicy& policy, const ChannelTarget& channel, const ResolveContext& ctx,
                            std::optional<base::Version>* target, std::string* reason);
    static bool fromPlatformOrChannel(const ProductPolicy& policy, const ChannelTarget* channel,
                                      const ResolveContext& ctx, std::optional<base::Version>* target,
                                      std::string* reason);
    static Resolution::Action actionFor(const base::Version& target, const std::optional<base::Version>& installed);
};

} // namespace updraft
