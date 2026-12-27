#include "updraft/settings/SettingRows.h"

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

std::string lockOf(const std::string& path, const std::vector<std::string>& locks)
{
    const auto it = std::find_if(locks.begin(), locks.end(),
                                 [&](const std::string& l)
                                 {
                                     return SettingsSchema::locked(path, { l });
                                 });
    return it == locks.end() || !SettingsSchema::find(path) ? std::string() : *it;
}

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
        const Json mine = SettingsSchema::at(own, path), made = SettingsSchema::at(theirs, path);
        SettingRow r;
        r.path = path;
        r.lock = lockOf(path, locks);
        r.own = LocalSettings::shown(path, mine);
        r.fleet = LocalSettings::shown(path, made);
        r.source = !r.lock.empty()  ? Source::Kept
                   : !made.isNull() ? Source::Fleet
                   : !mine.isNull() ? Source::Here
                                    : Source::Default;
        const Json raw = r.source == Source::Fleet ? made : !mine.isNull() ? mine : inForce ? inForce(path) : Json();
        r.value = LocalSettings::shown(path, raw);
        all.rows.push_back(std::move(r));
    }

    return all;
}

const SettingRow* SettingRows::find(std::string_view path) const
{
    const auto it = std::find_if(rows.begin(), rows.end(),
                                 [&](const SettingRow& r)
                                 {
                                     return r.path == path;
                                 });
    return it == rows.end() ? nullptr : &*it;
}

Json SettingRows::toJson() const
{
    Json list = Json::Array{};

    for (const SettingRow& r : rows)
    {
        Json o = Json().set("path", r.path).set("source", sourceName(r.source));

        for (const auto& [key, v] :
             { std::pair<const char*, const Json*>{ "value", &r.value }, { "own", &r.own }, { "fleet", &r.fleet } })
        {
            if (!v->isNull())
            {
                o.set(key, *v);
            }
        }

        if (!r.lock.empty())
        {
            o.set("lock", r.lock);
        }

        if (!r.system.empty())
        {
            o.set("system", SystemReport::toJson(r.system));
        }

        list.push(std::move(o));
    }

    return Json().set("version", version).set("rows", std::move(list));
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
