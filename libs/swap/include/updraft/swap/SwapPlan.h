// +--------------------------------------------------------------------------------------------------+
// | File:        SwapPlan.h                                                                          |
// | Description: What the agent leaves for its updater helper: package, folder, versions, and how to |
// |              stop and restart it.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/swap/Export.h"
#include "updraft/uds/SystemContext.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace updraft::selfswap
{

struct UPDRAFT_SWAP_EXPORT SwapPlan
{
    std::string product;
    std::string package;
    std::string instDir;
    std::string from;
    std::string to;
    std::string mode;
    std::int64_t agentPid = 0;               // 0: do not wait (the caller guarantees it is gone)
    std::vector<std::string> restartCommand; // starts the (new or old) agent; empty = rely on the service manager
    std::vector<std::string> stopCommand;    // stops the agent before a rollback; empty = none
    int waitExitMs = 60000;
    int confirmTimeoutMs = 180000;
    std::optional<uds::SystemContext> system;
    bool allowForeignTarget = false;
    std::string installer;      // msiexec.exe or apt-get: this installs the package; "" = it is one of ours
    std::string format = "msi"; // which kind of package the installer takes: "msi" or "deb"
    std::string previous;       // the package of the version that is installed, to put back
    int busyMs = 900000;        // how long to wait for another program's installation
    std::string sha256;         // of the package, from the signed manifest; the install refuses any other file

    base::Json toJson() const;
    static std::optional<SwapPlan> fromJson(const base::Json& o, std::string* err);
    static base::Json systemToJson(const uds::SystemContext& s);
    static uds::SystemContext systemFromJson(const base::Json& o);
};

} // namespace updraft::selfswap
