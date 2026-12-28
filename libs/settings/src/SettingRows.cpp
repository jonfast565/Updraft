#include "updraft/settings/SettingRows.h"

#include "updraft/settings/SettingRow.h"

#include "updraft/settings/LocalSettings.h"
#include "updraft/settings/OwnSettings.h"

#include <algorithm>
#include <iterator>

namespace updraft::settings
{

using base::Json;
using Source = SettingRow::Source;

namespace
{

constexpr const char* kSources[] = { "default", "here", "fleet", "kept" };

}

std::string SettingRows::lockOf(const std::string& path, const std::vector<std::string>& locks)
{
    const auto matches = [&](const std::string& l)
    {
        return SettingsSchema::locked(path, { l });
    };

    const auto it = std::find_if(locks.begin(), locks.end(), matches);

    return it == locks.end() || !SettingsSchema::find(path) ? std::string() : *it;
}

const char* SettingRows::sourceName(Source s)
{
    return kSources[std::size_t(s)];
}

SettingRows SettingRows::of(const Json& own, const SettingsKeeper& fleet, const std::vector<std::string>& paths,
                            const InForce& inForce)
{
    SettingRows all;
    all.version = OwnSettings::version(own);
    std::string ignored;
    const auto locks = SettingsKeeper::locksOf(own, &ignored);
    Json theirs = fleet.over(Json::Object{});

    if (const auto put = fleet.assigned({}); !put.empty())
    {
        theirs.set("assigned", AssignedSoftware::toJson(put));
    }

    for (const std::string& path : paths)
    {
        const Json mine = SettingsSchema::at(own, path);
        const Json made = SettingsSchema::at(theirs, path);
        SettingRow row;
        row.path = path;
        row.lock = lockOf(path, locks);
        row.own = LocalSettings::shown(path, mine);
        row.fleet = LocalSettings::shown(path, made);
        row.source = !row.lock.empty() ? Source::Kept
                     : !made.isNull()  ? Source::Fleet
                     : !mine.isNull()  ? Source::Here
                                       : Source::Default;
        const Json raw = row.source == Source::Fleet ? made : !mine.isNull() ? mine : inForce ? inForce(path) : Json();
        row.value = LocalSettings::shown(path, raw);

        all.rows.push_back(std::move(row));
    }

    return all;
}

const SettingRow* SettingRows::find(std::string_view path) const
{
    const auto hasPath = [&](const SettingRow& r)
    {
        return r.path == path;
    };

    const auto it = std::find_if(rows.begin(), rows.end(), hasPath);

    return it == rows.end() ? nullptr : &*it;
}

Json SettingRows::toJson() const
{
    Json list = Json::Array{};

    for (const SettingRow& row : rows)
    {
        list.push(rowJson(row));
    }

    return Json().set("version", version).set("rows", std::move(list));
}

Json SettingRows::rowJson(const SettingRow& row)
{
    Json json = Json().set("path", row.path).set("source", sourceName(row.source));

    for (const auto& [key, value] :
         { std::pair<const char*, const Json*>{ "value", &row.value }, { "own", &row.own }, { "fleet", &row.fleet } })
    {
        if (!value->isNull())
        {
            json.set(key, *value);
        }
    }

    if (!row.lock.empty())
    {
        json.set("lock", row.lock);
    }

    if (!row.system.empty())
    {
        json.set("system", SystemReport::toJson(row.system));
    }

    return json;
}

std::optional<SettingRows> SettingRows::fromJson(const Json& o)
{
    if (!o["version"].isString() || !o["rows"].isArray())
    {
        return std::nullopt;
    }

    SettingRows all;
    all.version = o["version"].asString();

    for (const Json& one : o["rows"].array())
    {
        const auto source = std::find(std::begin(kSources), std::end(kSources), one["source"].asString());

        if (source == std::end(kSources) || !LocalSettings::any(one["path"].asString()))
        {
            return std::nullopt;
        }

        all.rows.push_back(
        {
            one["path"].asString(), Source(source - std::begin(kSources)), one["value"], one["own"], one["fleet"],
            one["lock"].asString(), SystemReport::statesFrom(one["system"]).value_or(SystemReport::States{})
        });
    }

    return all;
}

} // namespace updraft::settings
