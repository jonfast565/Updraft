// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsSource.h                                                                     |
// | Description: Where windows profiles get Windows from: wimboot (to boot WinPE) and the SMB share  |
// |              holding the install ISO's files, which WinPE maps with a lab account to run Setup.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/Export.h"
#include "updraft/fleet/FileRef.h"

#include <string>
#include <string_view>

namespace updraft::agent
{

// Where windows profiles get Windows from: wimboot (to boot WinPE) and the SMB share holding the install ISO's files,
// which WinPE maps with a lab account to run Setup. The account's password travels in clear text on the lab network
// (in the WinPE script the boot server hands out), so it is a read-only account for this share only.
struct UPDRAFT_AGENT_CONFIG_EXPORT WindowsSource
{
    // wimboot.arm64 and wimboot (x86_64 UEFI) from the downloads folder
    fleet::FileRef wimbootArm64;
    fleet::FileRef wimbootAmd64;
    std::string share; // \\host\name
    int sharePort = 0; // 0: 445; another port needs Windows 11 24H2 or later (net use /TCPPORT)
    std::string shareUser;
    std::string sharePassword;

    bool configured() const { return !share.empty(); }

    // Text that lands in a cmd script: printable ASCII without cmd's special characters or quotes.
    static bool cmdSafe(std::string_view text);
    static bool validShare(std::string_view unc);
};

} // namespace updraft::agent
