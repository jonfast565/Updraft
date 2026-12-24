#pragma once
#include "updraft/lite/Address.h"
#include "updraft/lite/Export.h"
#include "updraft/lite/Paths.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::lite {

struct UPDRAFT_LITE_EXPORT Product {
    std::string name;
    std::string channel = "stable";
    std::string tagPrefix = "v";       // release folder = tagPrefix + version
    bool automatic = false;            // install_mode "auto": installs without being asked
};

// The machine owner's settings: the agent's own key names (README), as many as this client can honour. Any other key is an
// error, so nobody believes in a setting that does nothing here.
struct UPDRAFT_LITE_EXPORT Config {
    static constexpr std::size_t kMaxBytes = 256 * 1024;

    std::string rootKey;               // the key in root_certificate, 32 raw bytes: its trust file says who may sign
    Address updates;                   // what source.url names
    std::string policyPath = "channels.json";
    std::int64_t minPolicySerial = 0;
    std::string machineId;             // "" = made from the computer's name
    std::vector<std::string> hostGroups;
    std::string applications;          // Macs: where applications from archives go, "" = the system's own folder
    std::vector<Product> products;

    struct ExternalInstallers {        // off until the owner names the products
        bool enabled = false;
        std::vector<std::string> products, licenses;
    } external;

    const Product *product(std::string_view name) const;
    static std::optional<Config> fromJson(std::string_view json, const Paths &paths, std::string *error);
};

} // namespace updraft::lite
