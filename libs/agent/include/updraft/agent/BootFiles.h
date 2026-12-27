// +--------------------------------------------------------------------------------------------------+
// | File:        BootFiles.h                                                                         |
// | Description: The text files of the boot server, as pure functions: the iPXE scripts and the      |
// |              installer answer files rendered from a profile. dnsmasq's are                       |
// |              boot_net::DnsmasqConfig's.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/NetbootConfig.h"
#include "updraft/agent/NetbootPlan.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/BootProfile.h"
#include "updraft/fleet/FileRef.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent
{

// The text files of the boot server, as pure functions: the iPXE scripts and the installer answer files rendered from a
// profile. dnsmasq's are boot_net::DnsmasqConfig's.
class UPDRAFT_AGENT_EXPORT BootFiles
{
public:
    // The first script every iPXE client gets: it asks again with its MAC in the path.
    static std::string chainScript(const NetbootConfig& c); // for the VM boot disks, which stay in it until it succeeds
    static std::string networkScript(const NetbootConfig& c); // for machines that boot from the network
    // Install when the plan says this MAC installs now; otherwise boot the local disk (exit on UEFI, sanboot on BIOS).
    // A windows machine network-boots once: Setup reboots it several times before it calls done, so once WinPE has
    // fetched its files the machine boots its disk.
    static std::string bootScript(const NetbootConfig& c, const NetbootPlan* plan, std::string_view mac,
                                  base::TimePoint now);
    static std::string localBootScript();
    static std::string kernelArgs(const NetbootConfig& c, const fleet::BootProfile& p, const std::string& token);
    // wimboot with WinPE's files, the WinPE scripts and answer file under the profile's token, and the drivers.
    static std::string windowsBootScript(const NetbootConfig& c, const fleet::BootProfile& p, const std::string& token);
    static const fleet::FileRef& wimbootFor(const NetbootConfig& c, const fleet::BootProfile& p);
    // updraft.cmd, run by WinPE: load the drivers, map the share, pick the largest disk for {{disk}}, run Setup.
    static std::string winpeScript(const NetbootConfig& c, const fleet::BootProfile& p);
    static std::string winpeShell(); // winpeshl.ini: WinPE runs updraft.cmd instead of its own shell
    // {{guest_tools}} on windows: the profile's tools .zip, unpacked and installed (VMware Tools' setup, or the
    // drivers inside through pnputil); "rem" when there is nothing to install.
    static std::string windowsGuestTools(const NetbootConfig& c, const fleet::BootProfile& p);
    // {{agent_install}}: fetch the profile's agent.json and agent package from the boot server and install them.
    static std::string agentInstall(const NetbootConfig& c, const fleet::BootProfile& p, const std::string& token);
    static std::string proxmoxFirstBoot(const NetbootConfig& c, const fleet::BootProfile& p, const std::string& token);
    static std::vector<std::string> proxmoxMacs(std::string_view body); // from what Proxmox's installer posts
    static std::string agentConfigFile(const NetbootConfig& c, const fleet::BootProfile& p);
    // The answer file `name` for a profile ("" when the kind has no such file): user-data and meta-data (ubuntu),
    // preseed.cfg (debian), ks.cfg (rhel), autounattend.xml, updraft.cmd and winpeshl.ini (windows), answer.toml and
    // first-boot (proxmox). Placeholders:
    // {{hostname}}, {{mac}}, {{server}}, {{done_url}}, {{first_boot_url}}, {{guest_tools}}, {{agent_install}}; in
    // autounattend.xml their values are XML-escaped, and {{disk}} is left for WinPE to fill.
    static std::optional<std::string> answerFile(const NetbootConfig& c, const fleet::BootProfile& p,
                                                 const std::string& token, std::string_view name);
    static std::string macFromHyphens(std::string_view hexhyp); // 52-54-00-.. -> 52:54:00:.. ("" when not a MAC)

private:
    static std::string xmlEscape(const std::string& text);
    static std::string crlf(const std::string& text);
    static std::string shareHost(const std::string& unc);
    // The profile's own text with its placeholders replaced.
    static std::string filledIn(const NetbootConfig& c, const fleet::BootProfile& p, const std::string& token);
};

} // namespace updraft::agent
