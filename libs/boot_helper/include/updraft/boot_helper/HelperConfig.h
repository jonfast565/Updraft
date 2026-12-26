#pragma once
#include "updraft/base/Json.h"
#include "updraft/boot_helper/Export.h"
#include "updraft/boot_net/BootNetwork.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace updraft::boot_helper {

// Where the helper's things are. All of it belongs to root.
struct UPDRAFT_BOOT_HELPER_EXPORT HelperPlaces {
    std::string folder;       // the program, its config and the iPXE files
    std::string work;         // dnsmasq's files, written anew at each start
    std::string serviceFile;
    std::string logFile;      // launchd's; "" = the system's journal
    std::string socket;
    std::function<bool(const std::string &)> safe;   // whether only administrators can change it; empty: TrustedPath's word

    static HelperPlaces ofSystem();
    std::string program() const { return folder + "/updraft-boot-helper"; }
    std::string config() const { return folder + "/config.json"; }
    std::string files() const { return folder + "/files"; }
    bool changeable(const std::string &path) const;
};

// What setup decided and the agent can't change: the one network, and the one account whose agent may use the helper.
struct UPDRAFT_BOOT_HELPER_EXPORT HelperConfig {
    std::int64_t uid = -1;
    std::string user;   // the account's name, for people
    boot_net::BootNetwork network;

    // Everything is checked, and a key that is not known is refused.
    static bool read(const base::Json &o, HelperConfig *out, std::string *why);
    base::Json toJson() const;
    // From its file, when nobody but administrators can change that.
    static std::optional<HelperConfig> load(const HelperPlaces &places, std::string *why);
};

} // namespace updraft::boot_helper
