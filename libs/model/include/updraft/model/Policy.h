#pragma once
#include "updraft/model/Export.h"
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"
#include "updraft/model/InstallSchedule.h"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace updraft {

struct UPDRAFT_MODEL_EXPORT ChannelTarget {
    base::Version version;
    int rolloutPct = 100;                   // 0..100
    std::optional<base::Version> previous;  // where machines outside the rollout / recalled go
    // Machines that ask before installing (agent install_mode "ask" / "download-only") install this version anyway once
    // it has waited this long for approval (a security fix). -1 = never forced.
    int forceAfterHours = -1;
    // Scheduled install: machines download this version at once but do not install it before this moment (a date and
    // time; without a UTC offset it is each machine's local time). The publisher's floor: nothing overrides it.
    std::optional<base::TimePoint> installAt;
    // Machines outside the staged rollout download the target anyway and hold it, so widening the rollout installs at once.
    bool predownload = false;
    // A version to download and hold without making it the target yet (announce now, release later).
    std::optional<base::Version> next;
};

struct UPDRAFT_MODEL_EXPORT ProductPolicy {
    std::map<std::string, ChannelTarget> channels;                                    // "stable" -> target
    std::set<std::string> recalled;                                                   // version strings without build metadata
    std::map<std::string, base::Version> pins;                                        // "machine:<id>" | "host-group:<g>"
    std::map<std::string, std::map<std::string, base::Version>> platformOverrides;    // platform -> channel -> version
    std::map<std::string, InstallSchedule> schedules;                                 // "host-group:<g>" -> when its machines may install

    bool isRecalled(const base::Version &v) const { return recalled.count(v.withoutBuild().toString()) > 0; }
};

struct UPDRAFT_MODEL_EXPORT ResolveContext {
    std::string product;
    std::string channel = "stable";
    std::string platform;              // currentPlatformId()
    std::string machineId;
    std::vector<std::string> hostGroups;
    std::optional<base::Version> installed;
};

struct UPDRAFT_MODEL_EXPORT Resolution {
    enum class Action { None, Install, Upgrade, Downgrade, Blocked };
    Action action = Action::None;
    std::optional<base::Version> target;
    std::string reason;
};

// channels.json from the policy repo: the central push / recall control plane.
struct UPDRAFT_MODEL_EXPORT Policy {
    std::int64_t serial = 0;
    // Written only when a newer key is used (install_at, predownload, next, schedules). An agent refuses a policy whose
    // format is newer than it understands, so it never installs at the wrong time because it ignored a key.
    int format = 1;
    static constexpr int kSupportedFormat = 2;
    std::map<std::string, ProductPolicy> products;

    const ProductPolicy *product(std::string_view name) const;
    static std::optional<Policy> fromJson(std::string_view json, std::string *error = nullptr);

    // Precedence: machine pin > host-group pin > platform override > channel (+ staged rollout).
    // Recalled versions are never targeted; machines running one are moved to `previous`.
    Resolution resolve(const ResolveContext &ctx) const;
};

} // namespace updraft
