// +--------------------------------------------------------------------------------------------------+
// | File:        PostureParser.h                                                                     |
// | Description: Strictly reads what system tools and files say about protection settings; anything  |
// |              unclear is unknown.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/PostureFact.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// What the operating system's own tools and files say about its protection settings, read strictly: "on" and "off" both
// need text the parser knows in full. Anything else (localised, cut off, a newer version's wording) is unknown with a
// reason. Nothing here runs a program or touches the disk, so every OS's parser is tested on every platform.

namespace updraft::agent
{

class UPDRAFT_AGENT_EXPORT PostureParser
{
public:
    // macOS
    static PostureFact fileVault(std::string_view text);   // fdesetup status; on only when nothing is left to encrypt
    static PostureFact macFirewall(std::string_view text); // socketfilterfw --getglobalstate, by its state number
    static PostureFact sip(std::string_view text);         // csrutil status; a custom configuration is unknown
    static PostureFact gatekeeper(std::string_view text);  // spctl --status

    // Linux
    struct Mount
    {
        std::string device; // "253:0"
        std::string type;   // "ext4"
        std::string source; // "/dev/mapper/root"
    };

    static std::optional<Mount> rootMount(std::string_view mountinfo); // /proc/self/mountinfo
    static PostureFact secureBootVariable(std::string_view bytes);     // efivars: 4 bytes of attributes, then 0 or 1
    static std::optional<bool> ufwEnabled(std::string_view conf);      // /etc/ufw/ufw.conf
    static PostureFact nftRuleset(std::string_view text); // nft list ruleset: on = IPv4 input is dropped by default
    static PostureFact needsRestarting(int exitCode, std::string_view text); // needs-restarting -r
    static PostureFact aptSimulation(std::string_view text); // apt-get -s dist-upgrade: how many packages upgrade
    static PostureFact dnfCheckUpdate(int exitCode, std::string_view text);    // dnf -C check-update
    static std::optional<std::int64_t> bootSeconds(std::string_view procStat); // btime, seconds since 1970

    // Windows: what its APIs returned, nullopt for a call that failed
    static PostureFact
    bitLocker(std::optional<std::int64_t> protectionStatus); // Win32_EncryptableVolume.ProtectionStatus
    static PostureFact windowsFirewall(std::optional<bool> domain, std::optional<bool> privateNet,
                                       std::optional<bool> publicNet);
    static PostureFact windowsSecureBoot(std::optional<std::int64_t> enabled, bool legacyBios);

private:
    static std::vector<std::string> linesOf(std::string_view text);
    static std::vector<std::string> words(std::string_view line);
    static std::optional<std::int64_t> numberBetween(std::string_view s, std::string_view before,
                                                     std::string_view after);

    static PostureFact inputChain(std::string_view header, std::string_view rules);
};

} // namespace updraft::agent
