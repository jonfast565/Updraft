#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/NetbootConfig.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/Netboot.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent {

// The boot profiles of one netboot command and how far each machine got. Each profile installs once: only the
// installer's own call to its done address marks it done; an unanswered one is never counted as passed.
struct UPDRAFT_AGENT_EXPORT NetbootPlan {
    enum class Step { Waiting, Booted, Config, Done, TimedOut };
    std::string commandId;
    base::TimePoint expires{};
    fleet::Netboot netboot;
    std::vector<std::string> tokens;   // per profile, 32 hex digits: the config and done addresses
    std::vector<Step> steps;           // per profile
    std::int64_t seq = 0;              // the last output number sent
    bool verified = false;             // its files matched their hashes; until then its machines boot locally

    static NetbootPlan make(const std::string &commandId, base::TimePoint expires, const fleet::Netboot &netboot);
    int indexOfMac(std::string_view mac) const;       // -1 when not listed
    int indexOfToken(std::string_view token) const;   // -1 when unknown
    bool installs(int index, base::TimePoint now) const;   // verified, not expired, not done yet
    bool finished() const;                             // every profile is done
    std::vector<std::string> unfinished() const;       // host names
    static std::string stepName(Step s);
    base::Json toJson() const;
    static std::optional<NetbootPlan> fromJson(const base::Json &o);
};

// A line of dnsmasq's log about a lease it handed out.
struct UPDRAFT_AGENT_EXPORT DhcpLease {
    std::string mac, address, hostname;
};

// The text files of the boot server, as pure functions: dnsmasq's config and hosts file, the iPXE scripts, and the
// installer answer files rendered from a profile.
class UPDRAFT_AGENT_EXPORT BootFiles {
public:
    struct Paths {
        std::string hostsFile, tftpRoot, leaseFile, pidFile;
    };
    static std::string dnsmasqConfig(const NetbootConfig &c, const Paths &p);
    static std::string hostsFile(const fleet::Netboot &n);       // "mac,hostname" per profile
    static std::string baseUrl(const NetbootConfig &c);          // http://serve_as:port
    // The first script every iPXE client gets: it asks again with its MAC in the path.
    static std::string chainScript(const NetbootConfig &c);
    // Install when the plan says this MAC installs now; otherwise boot the local disk (exit on UEFI, sanboot on BIOS).
    static std::string bootScript(const NetbootConfig &c, const NetbootPlan *plan, std::string_view mac, base::TimePoint now);
    static std::string localBootScript();
    static std::string kernelArgs(const NetbootConfig &c, const fleet::BootProfile &p, const std::string &token);
    // The answer file `name` for a profile ("" when the kind has no such file): user-data and meta-data (ubuntu),
    // preseed.cfg (debian), ks.cfg (rhel). Placeholders: {{hostname}}, {{mac}}, {{server}}, {{done_url}}.
    static std::optional<std::string> answerFile(const NetbootConfig &c, const fleet::BootProfile &p, const std::string &token,
                                                 std::string_view name);
    static std::string macFromHyphens(std::string_view hexhyp);   // 52-54-00-.. -> 52:54:00:.. ("" when not a MAC)
    static std::optional<DhcpLease> leaseFromLog(std::string_view line);
};

} // namespace updraft::agent
