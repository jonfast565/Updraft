#pragma once
#include "updraft/lite/Address.h"
#include "updraft/lite/Export.h"
#include "updraft/lite/Paths.h"
#include "updraft/lite/Proxy.h"
#include "updraft/model/InstallSchedule.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::lite {

struct UPDRAFT_LITE_EXPORT Product {
    bool self = false;                 // this client itself
    std::string name;
    std::string channel = "stable";
    std::string tagPrefix = "v";       // release folder = tagPrefix + version
    bool automatic = false;            // install_mode "auto": installs without being asked
    InstallSchedule schedule;          // its own instead of the settings'
    std::vector<std::string> healthCheck;   // a program and its arguments, run after an install; it has to end with 0
    int healthCheckSeconds = 60;
};

// The machine owner's settings: the agent's own key names (README), as many as this client can honour. Any other key is an
// error, so nobody believes in a setting that does nothing here.
struct UPDRAFT_LITE_EXPORT Config {
    static constexpr std::size_t kMaxBytes = 256 * 1024;

    std::string publicKey;             // base64 Ed25519
    Address updates;                   // what source.url names
    std::string policyPath = "channels.json";
    std::int64_t minPolicySerial = 0;
    std::string machineId;             // "" = made from the computer's name
    std::vector<std::string> hostGroups;
    std::string applications;          // Macs: where applications from archives go, "" = the system's own folder
    std::vector<Product> products;
    InstallSchedule schedule;          // when what installs by itself may
    MaintenanceWindow window;
    std::optional<Proxy> proxy;        // instead of the system's

    struct ExternalInstallers {        // off until the owner names the products
        bool enabled = false;
        std::vector<std::string> products, licenses, hosts;   // hosts: vendors' servers, https only
    } external;

    const Product *product(std::string_view name) const;
    static std::optional<Config> fromJson(std::string_view json, const Paths &paths, std::string *error, bool secure = false);
};

} // namespace updraft::lite
