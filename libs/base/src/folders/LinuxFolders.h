// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxFolders.h                                                                      |
// | Description: Linux: the usual places of the system, and XDG's for an account.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/AppFolders.h"

#include <string>

namespace updraft::base
{

// Linux: the usual places of the system, and XDG's for an account.
class LinuxFolders : public AppFolders
{
public:
    using AppFolders::AppFolders;

    std::string systemState() const override { return "/var/lib/updraft"; }

    std::string systemCache() const override { return "/var/cache/updraft"; }

    std::string systemLogs() const override { return "/var/log/updraft"; }

    std::string systemConfig() const override { return "/etc/updraft/agent.json"; }

    std::string systemSocket() const override { return "/run/updraft.sock"; }

    std::string userData() const override { return xdg("XDG_DATA_HOME", home() + "/.local/share"); }

    std::string userCache() const override { return xdg("XDG_CACHE_HOME", home() + "/.cache"); }

    std::string userConfig() const override;
    std::string userSocket() const override;

private:
    std::string xdg(const std::string& name, const std::string& fallback) const;
};

} // namespace updraft::base
