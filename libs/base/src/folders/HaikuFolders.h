// +--------------------------------------------------------------------------------------------------+
// | File:        HaikuFolders.h                                                                      |
// | Description: Haiku: /boot/system and the home folder's config.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/AppFolders.h"

#include <string>

namespace updraft::base
{

// Haiku: /boot/system and the home folder's config.
class HaikuFolders : public AppFolders
{
public:
    using AppFolders::AppFolders;

    std::string systemState() const override { return "/boot/system/var/updraft"; }

    std::string systemCache() const override { return "/boot/system/cache/updraft"; }

    std::string systemLogs() const override { return "/boot/system/var/log/updraft"; }

    std::string systemConfig() const override { return "/boot/system/settings/updraft/agent.json"; }

    std::string systemSocket() const override { return systemState() + "/updraft.sock"; } // there is no /run

    std::string userData() const override { return home() + "/config/settings"; }

    std::string userCache() const override { return home() + "/config/cache"; }
};

} // namespace updraft::base
