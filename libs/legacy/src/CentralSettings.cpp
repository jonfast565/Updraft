#include "updraft/legacy/CentralSettings.h"

#include "updraft/legacy/Files.h"
#include "updraft/legacy/StateFile.h"
#include "updraft/legacy/SystemSettings.h"
#include "updraft/model/HomeFleet.h"

#include <algorithm>
#include <utility>

namespace updraft::legacy
{

using base::Json;

// A fleet names its products once for all its machines; the agent's own fields mean nothing here.
Json CentralSettings::plainProducts(const Json& list)
{
    Json out = Json::Array{};

    for (const Json& product : list.array())
    {
        out.push(plainProduct(product));
    }

    return out;
}

Json CentralSettings::plainProduct(const Json& product)
{
    Json out = Json::Object{};

    for (const char* key : { "name", "channel", "tag_prefix", "install_mode", "install_schedule", "self" })
    {
        if (product.contains(key))
        {
            out.set(key, product[key]);
        }
    }

    return out;
}

bool CentralSettings::follows(std::string_view path, const Host& host)
{
    if (path == "self_service.programs")
    {
        return host.listsPrograms();
    }

    if (path == "self_service.services")
    {
        return host.restartsServices();
    }

    if (path.substr(0, 7) == "system.")
    {
        return SystemSettings::possible(path, host);
    }

    const auto& all = Config::followed();

    return std::find(all.begin(), all.end(), path) != all.end();
}

std::string CentralSettings::beyond(const Config& own, const Json& file, const Host& host)
{
    if (!own.selfService.services.empty() && !host.restartsServices())
    {
        return "self_service.services: there is no service here that people could restart";
    }

    for (const auto* e : SettingsSchema::in(file))
    {
        if (std::string_view(e->path).substr(0, 7) == "system." && !follows(e->path, host))
        {
            return std::string(e->path) + ": this system has nothing like it";
        }
    }

    return file["self_service"]["programs"].asBool(false) && !host.listsPrograms()
               ? "self_service.programs: this system cannot tell what runs"
               : "";
}

bool CentralSettings::alone(const Json& own, const Host& host, std::string* why)
{
    const auto config = Config::fromJson(own.dump(), host.paths(), why, host.speaksHttps());

    if (!config)
    {
        return false;
    }

    const std::string more = beyond(*config, own, host);

    if (!more.empty())
    {
        *why = more;
    }

    return more.empty();
}

Json CentralSettings::merged(const Json& own, const SettingsKeeper& keeper, const Host& host)
{
    const Json fleet = keeper.over(Json(Json::Object{}));
    Json all = keeper.over(own);

    for (const auto* e : SettingsSchema::in(fleet))
    {
        if (!follows(e->path, host))
        {
            SettingsSchema::set(&all, e->path, SettingsSchema::at(own, e->path));
        }
    }

    if (!fleet["products"].isNull() && all["products"] == fleet["products"])
    {
        all.set("products", plainProducts(fleet["products"]));
    }

    return all;
}

std::vector<std::string> CentralSettings::ignored(const SettingsKeeper& keeper, const Host& host)
{
    std::vector<std::string> out;

    for (const auto* e : SettingsSchema::in(keeper.over(Json(Json::Object{}))))
    {
        if (!follows(e->path, host))
        {
            out.push_back(e->path);
        }
    }

    return out;
}

std::optional<Config> CentralSettings::with(const std::string& own, const SettingsKeeper& keeper, const Host& host,
                                            std::string* why)
{
    auto config = Config::fromJson(merged(Json::parse(own).value_or(Json()), keeper, host).dump(), host.paths(), why,
                                   host.speaksHttps());

    if (config)
    {
        config->own = own;
    }

    return config;
}

std::string CentralSettings::home(const Host& host)
{
    const HomeFleet fleet = HomeFleet::builtIn();

    return fleet.there() && host.speaksHttps() ? fleet.oldConfig().dump(2) + "\n" : std::string();
}

std::optional<Config> CentralSettings::load(Host& host, const std::string& folder, bool starting, std::string* why)
{
    const std::string file = fileOf(host, folder);

    const std::string next = host.paths().join(folder, "config.new");
    if (!Files::exists(host, file) && Files::exists(host, next))
    {
        host.rename(next, file); // it stopped while the code was taken out
    }

    if (!Files::exists(host, file))
    {
        const std::string home = CentralSettings::home(host);

        *why = home.empty() ? kNoneYet : "";

        return home.empty() ? std::nullopt : Config::fromJson(home, host.paths(), why, host.speaksHttps());
    }

    const auto text = Files::read(host, file, Config::kMaxBytes, why);
    auto own = text ? Config::fromJson(*text, host.paths(), why, host.speaksHttps()) : std::nullopt;

    if (!own)
    {
        return std::nullopt;
    }

    if (*why = beyond(*own, Json::parse(*text).value_or(Json()), host); !why->empty())
    {
        return std::nullopt;
    }

    own->own = *text;

    std::string trouble;
    const StateFile records(host, folder);
    auto state = records.load(&trouble);

    if (!state || state->settings.empty())
    {
        return own; // damaged records are the engine's to tell
    }

    auto keeper = SettingsKeeper::parse(state->settings);
    const std::string before = keeper.dump();

    if (starting)
    {
        keeper.started(); // too many starts without the server: undone, and reported
    }

    auto both = with(*text, keeper, host, &trouble);

    if (!both && keeper.undo(trouble))
    {
        both = with(*text, keeper, host, &trouble);
    }

    if (starting && keeper.dump() != before)
    {
        state->settings = keeper.dump();
        records.save(*state, &trouble);
    }

    return both ? both : own;
}

} // namespace updraft::legacy
