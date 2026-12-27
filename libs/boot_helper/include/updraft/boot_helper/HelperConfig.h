// +--------------------------------------------------------------------------------------------------+
// | File:        HelperConfig.h                                                                      |
// | Description: What setup decided and the agent can't change: the one network, and the one account |
// |              whose agent may use the helper.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/boot_helper/Export.h"
#include "updraft/boot_helper/HelperPlaces.h"
#include "updraft/boot_net/BootNetwork.h"

#include <cstdint>
#include <optional>
#include <string>

namespace updraft::boot_helper
{

// What setup decided and the agent can't change: the one network, and the one account whose agent may use the helper.
struct UPDRAFT_BOOT_HELPER_EXPORT HelperConfig
{
    std::int64_t uid = -1;
    std::string user; // the account's name, for people
    boot_net::BootNetwork network;

    // Everything is checked, and a key that is not known is refused.
    static bool read(const base::Json& o, HelperConfig* out, std::string* why);
    base::Json toJson() const;
    // From its file, when nobody but administrators can change that.
    static std::optional<HelperConfig> load(const HelperPlaces& places, std::string* why);

    static bool refuse(std::string* why, const std::string& msg);
    static bool onlyKeys(const base::Json& o, const std::vector<std::string>& known, std::string* why);
};

} // namespace updraft::boot_helper
