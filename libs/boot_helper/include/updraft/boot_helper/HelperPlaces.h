// +--------------------------------------------------------------------------------------------------+
// | File:        HelperPlaces.h                                                                      |
// | Description: Where the helper's things are.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/boot_helper/Export.h"

#include <functional>
#include <string>

namespace updraft::boot_helper
{

// Where the helper's things are. All of it belongs to root.
struct UPDRAFT_BOOT_HELPER_EXPORT HelperPlaces
{
    std::string folder; // the program, its config and the iPXE files
    std::string work;   // dnsmasq's files, written anew at each start
    std::string serviceFile;
    std::string logFile; // launchd's; "" = the system's journal
    std::string socket;
    std::function<bool(const std::string&)>
        safe; // whether only administrators can change it; empty: TrustedPath's word

    static HelperPlaces ofSystem();

    std::string program() const { return folder + "/updraft-boot-helper"; }

    std::string config() const { return folder + "/config.json"; }

    std::string files() const { return folder + "/files"; }

    bool changeable(const std::string& path) const;
};

} // namespace updraft::boot_helper
