#include "updraft/agent/Chosen.h"

namespace updraft::agent
{

using base::Json;

namespace
{

constexpr const char* kChosen = "chosen";

}

Json Chosen::toJson(const Entry& e)
{
    Json json;

    json.set("by", byName(e.by)).set("name", e.name).set("since", base::Time::toIso(e.since));

    if (e.product.repo.isValid())
    {
        json.set("repo", e.product.repo.toString());
    }

    if (!e.product.package.empty())
    {
        json.set("system", e.product.package).set("version", e.systemVersion);
    }

    return json;
}

std::unique_ptr<Chosen::Entry> Chosen::read(const std::string& id, const Json& o)
{
    const auto since = base::Time::parseIso(o["since"].asString());

    if (!Grant::validId(id) || !o.isObject() || !since)
    {
        return nullptr;
    }

    auto entry = std::make_unique<Entry>();
    entry->id = id;
    entry->by = o["by"].asString() == byName(By::Fleet) ? By::Fleet : By::Person;
    entry->name = o["name"].asString();
    entry->since = *since;
    entry->systemVersion = o["version"].asString();
    entry->product.name = id;
    entry->product.repo = RepoRef::parse(o["repo"].asString());
    entry->product.package = o["system"].asString();

    if (!entry->product.package.empty() && !Grant::validSystemName(entry->product.package))
    {
        return nullptr;
    }

    return entry;
}

bool Chosen::load(std::string* err)
{
    const auto text = m_db.readSetting(kChosen);

    if (text && text->empty())
    {
        return true;
    }

    const auto parsed = text ? Json::parse(*text) : std::nullopt;

    if (!parsed || !parsed->isObject())
    {
        *err = "the record of chosen software is damaged";

        return false;
    }

    for (const auto& [id, value] : parsed->object())
    {
        auto content = read(id, value);

        if (!content)
        {
            *err = "the record of chosen software is damaged";

            return false;
        }

        m_entries[id] = std::move(content);
    }

    return true;
}

void Chosen::save()
{
    if (m_entries.empty())
    {
        m_db.setSetting(kChosen, {});
        return;
    }

    Json json;

    for (const auto& [id, e] : m_entries)
    {
        json.set(id, toJson(*e));
    }

    m_db.setSetting(kChosen, json.dump());
}

const Chosen::Entry* Chosen::find(const std::string& id) const
{
    const auto it = m_entries.find(id);

    return it == m_entries.end() ? nullptr : it->second.get();
}

std::vector<const Chosen::Entry*> Chosen::all() const
{
    std::vector<const Entry*> out;

    for (const auto& [id, e] : m_entries)
    {
        out.push_back(e.get());
    }

    return out;
}

const Chosen::Entry* Chosen::add(const Catalog::Package& p, const Grant& g, By by, const std::string& systemName,
                                 base::TimePoint now)
{
    std::unique_ptr<Entry>& entry = m_entries[p.id];

    if (!entry)
    {
        entry = std::make_unique<Entry>();
        entry->id = p.id;
        entry->by = by;
        entry->since = now;
        entry->product.name = p.id;
    }

    if (by == By::Fleet)
    {
        entry->by = by;
    }

    entry->name = p.name;
    entry->product.repo = RepoRef::parse(g.repo);
    entry->product.package = systemName;
    save();
    return entry.get();
}

void Chosen::setSystemVersion(const std::string& id, const std::string& version)
{
    const auto it = m_entries.find(id);

    if (it == m_entries.end() || it->second->systemVersion == version)
    {
        return;
    }

    it->second->systemVersion = version;
    save();
}

void Chosen::forget(const std::string& id)
{
    if (m_entries.erase(id) > 0)
    {
        save();
    }
}

} // namespace updraft::agent
