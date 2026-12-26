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
    // Those in the machine's own file, where the fleet may have set others: only by these does a person's policy take a machine back.
    std::optional<std::vector<std::string>> ownGroups = std::nullopt;
    static std::vector<std::string> groupsIn(std::string_view ownFile);   // the text of agent.json, or an old client's
};

struct UPDRAFT_MODEL_EXPORT Resolution {
    enum class Action { None, Install, Upgrade, Downgrade, Blocked };
    Action action = Action::None;
    std::optional<base::Version> target;
    std::string reason;
    bool needsPerson = false;   // Blocked only because a person has to allow going back (StepBack.h)
};

// A StepBack as the policy carries it: the text that was signed, and its signatures as in a .sig file.
struct UPDRAFT_MODEL_EXPORT CarriedStepBack {
    std::string document, signatures;
};

// An OS package the agent installs through the machine's package manager (agent config: a product with "package").
// Its versions are the distro's own strings (2:12.5.0-1~deb13u1), never semver, so they are kept raw; the package
// manager compares them. A channel names one version or "latest"; there is no staged rollout, recall or schedule.
struct UPDRAFT_MODEL_EXPORT PackagePolicy {
    std::map<std::string, std::string> channels;                                    // channel -> version | "latest"
    std::map<std::string, std::string> pins;                                        // "machine:<id>" | "host-group:<g>"
    std::map<std::string, std::map<std::string, std::string>> platformOverrides;    // platform -> channel -> version
    // Letters, digits and + . _ - : ~, starting with a letter or digit, at most 128; or "latest".
    static bool validVersion(std::string_view v);
};

struct UPDRAFT_MODEL_EXPORT PackageTarget {
    std::string version;   // "" = the policy names none for this machine
    std::string reason;
};

// channels.json from the policy repo: the central push / recall control plane.
struct UPDRAFT_MODEL_EXPORT Policy {
    std::int64_t serial = 0;
    // Written only when a newer key is used (install_at, predownload, next, schedules). An agent refuses a policy whose
    // format is newer than it understands, so it never installs at the wrong time because it ignored a key.
    int format = 1;
    static constexpr int kSupportedFormat = 2;
    // From then on nothing new is done because of this policy. An older agent ignores the key, so it needs no newer format.
    std::optional<base::TimePoint> expires;
    std::map<std::string, ProductPolicy> products;
    std::map<std::string, PackagePolicy> packages;   // "packages": package products, by product name
    static constexpr std::size_t kMaxStepBacks = 100;
    std::vector<CarriedStepBack> stepBacks;          // well-formed; whether one counts is for GoingBack to say

    const ProductPolicy *product(std::string_view name) const;
    static std::optional<Policy> fromJson(std::string_view json, std::string *error = nullptr);

    bool expired(base::TimePoint now) const { return expires && now >= *expires; }
    // Why nothing may be installed by it, "" = it may. Whoever can only hold back newer policies, or hand a fresh machine an old one, gets no
    // further than this. `least`: min_policy_serial of the machine's own settings.
    std::string refusal(std::int64_t least, base::TimePoint now) const;
    // Precedence: machine pin > host-group pin > platform override > channel (+ staged rollout).
    // Recalled versions are never targeted; machines running one are moved to `previous`.
    Resolution resolve(const ResolveContext &ctx) const;
    // The same precedence for a package product (no rollout): machine pin > host-group pin > platform > channel.
    PackageTarget packageTarget(const ResolveContext &ctx) const;
};

} // namespace updraft
