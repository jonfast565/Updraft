#include "updraft/lite/CentralSettings.h"

#include "updraft/lite/Files.h"
#include "updraft/lite/State.h"

#include <algorithm>
#include <utility>

namespace updraft::lite {

using base::Json;

namespace {
bool followed(std::string_view path, bool secure) { const auto &all = Config::followed(secure); return std::find(all.begin(), all.end(), path) != all.end(); }

// A fleet names its products once for all its machines; the agent's own fields mean nothing here.
Json plainProducts(const Json &list)
{
    Json out = Json::Array{};
    for (const Json &p : list.array()) {
        Json one = Json::Object{};
        for (const char *key : {"name", "channel", "tag_prefix", "install_mode", "install_schedule", "self"}) if (p.contains(key)) one.set(key, p[key]);
        out.push(std::move(one));
    }
    return out;
}
}

Json CentralSettings::merged(const Json &own, const SettingsKeeper &keeper, bool secure)
{
    const Json fleet = keeper.over(Json(Json::Object{}));
    Json all = keeper.over(own);
    for (const auto *e : SettingsSchema::in(fleet)) if (!followed(e->path, secure)) SettingsSchema::set(&all, e->path, SettingsSchema::at(own, e->path));
    if (!fleet["products"].isNull() && all["products"] == fleet["products"]) all.set("products", plainProducts(fleet["products"]));
    return all;
}

std::vector<std::string> CentralSettings::ignored(const SettingsKeeper &keeper, bool secure)
{
    std::vector<std::string> out;
    for (const auto *e : SettingsSchema::in(keeper.over(Json(Json::Object{})))) if (!followed(e->path, secure)) out.push_back(e->path);
    return out;
}

std::optional<Config> CentralSettings::with(const std::string &own, const SettingsKeeper &keeper, const Paths &paths, bool secure, std::string *why)
{
    auto c = Config::fromJson(merged(Json::parse(own).value_or(Json()), keeper, secure).dump(), paths, why, secure);
    if (c) c->own = own;
    return c;
}

std::optional<Config> CentralSettings::load(Host &host, const std::string &folder, bool starting, std::string *why)
{
    const std::string file = fileOf(host, folder), next = host.paths().join(folder, "config.new");
    if (!Files::exists(host, file) && Files::exists(host, next)) host.rename(next, file);   // it stopped while the code was taken out
    const auto text = Files::read(host, file, Config::kMaxBytes, why);
    auto own = text ? Config::fromJson(*text, host.paths(), why, host.speaksHttps()) : std::nullopt;
    if (!own) return std::nullopt;
    own->own = *text;

    std::string trouble;
    const StateFile records(host, folder);
    auto state = records.load(&trouble);
    if (!state || state->settings.empty()) return own;     // damaged records are the engine's to tell
    auto keeper = SettingsKeeper::parse(state->settings);
    const std::string before = keeper.dump();
    if (starting) keeper.started();                        // too many starts without the server: undone, and reported
    auto both = with(*text, keeper, host.paths(), host.speaksHttps(), &trouble);
    if (!both && keeper.undo(trouble)) both = with(*text, keeper, host.paths(), host.speaksHttps(), &trouble);
    if (starting && keeper.dump() != before) {
        state->settings = keeper.dump();
        records.save(*state, &trouble);
    }
    return both ? both : own;
}

} // namespace updraft::lite
