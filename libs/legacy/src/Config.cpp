#include "updraft/legacy/Config.h"

#include "Reader.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/Collect.h"
#include "updraft/legacy/Product.h"
#include "updraft/model/EnrollCode.h"
#include "updraft/model/Trust.h"

#include <algorithm>

namespace updraft::legacy
{

using base::Json;

const std::vector<std::string_view>& Config::followed()
{
    static const std::vector<std::string_view> all =
    {
        "host_groups", "categories", "install_mode", "install_schedule", "maintenance_window", "report.state",
        "report.telemetry", "report.disks", "report.identify", "report.details", "messages.enabled", "restart.enabled",
        "restart.defer_hours", "restart.warn_minutes", "restart.window", "automation.enabled",
        "automation.build_folder", "products", "undo_window_hours", "source.url", "external_installers.enabled",
        "external_installers.without_grant", "portal.enabled", "report.software", "report.requests", "report.commands",
        "report.live", "scripts.enabled", "scripts.interpreters", "scripts.max_output_kib", "collect.enabled",
        "collect.max_kib", "collect.entries", "files.enabled", "files.change", "files.folders", "files.at_once",
        "files.max_minutes", "files.max_gib", "desktop.enabled", "desktop.control", "desktop.ask",
        "desktop.max_minutes", "desktop.max_fps", "self_service.health", "self_service.programs", "self_service.help",
        "self_service.services", "system.apply", "system.files", "system.registry", "system.services",
        "self_update.enabled"
    };

    return all;
}

std::vector<std::string> Config::audiences() const
{
    std::vector<std::string> all = hostGroups;

    all.insert(all.end(), categories.begin(), categories.end());
    return all;
}

const Product* Config::product(std::string_view name) const
{
    const auto hasName = [&](const Product& p)
    {
        return p.name == name;
    };

    const auto it = std::find_if(products.begin(), products.end(), hasName);

    return it == products.end() ? nullptr : &*it;
}

std::optional<Config> Config::fromJson(std::string_view json, const Paths& paths, std::string* error, bool secure)
{
    std::string why;
    const auto doc = json.size() > kMaxBytes ? std::nullopt : Json::parse(json, &why);

    if (!doc)
    {
        *error = "config is not valid JSON: " + (why.empty() ? std::string("too large") : why);

        return std::nullopt;
    }

    return Reader(*doc, paths, secure).read(error);
}

} // namespace updraft::legacy
