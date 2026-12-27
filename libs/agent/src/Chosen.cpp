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
    Json o;
    o.set("by", byName(e.by)).set("name", e.name).set("since", base::Time::toIso(e.since));

    if (e.product.repo.isValid())
    {
        o.set("repo", e.product.repo.toString());
    }

    if (!e.product.package.empty())
    {
        o.set("system", e.product.package).set("version", e.systemVersion);
    }

    return o;
}

std::unique_ptr<Chosen::Entry> Chosen::read(const std::string& id, const Json& o)
{
    const auto since = base::Time::parseIso(o["since"].asString());

    if (!Grant::validId(id) || !o.isObject() || !since)
    {
        return nullptr;
    }

    auto e = std::make_unique<Entry>();
    e->id = id;
    e->by = o["by"].asString() == byName(By::Fleet) ? By::Fleet : By::Person;
    e->name = o["name"].asString();
    e->since = *since;
    e->systemVersion = o["version"].asString();
    e->product.name = id;
    e->product.repo = RepoRef::parse(o["repo"].asString());
    e->product.package = o["system"].asString();

    if (!e->product.package.empty() && !Grant::validSystemName(e->product.package))
    {
        return nullptr;
    }

    return e;
}

bool Chosen::load(std::string* err)
{
    const auto text = m_db.readSetting(kChosen);

    if (text && text->empty())
    {
        return true;
    }

    const auto o = text ? Json::parse(*text) : std::nullopt;

    if (!o || !o->isObject())
    {
        *err = "the record of chosen software is damaged";
        return false;
    }

    for (const auto& [id, value] : o->object())
    {
        auto e = read(id, value);

        if (!e)
        {
            *err = "the record of chosen software is damaged";
            return false;
        }

        m_entries[id] = std::move(e);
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

    Json o;

    for (const auto& [id, e] : m_entries)
    {
        o.set(id, toJson(*e));
    }

    m_db.setSetting(kChosen, o.dump());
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
    std::unique_ptr<Entry>& e = m_entries[p.id];

    if (!e)
    {
        e = std::make_unique<Entry>();
        e->id = p.id;
        e->by = by;
        e->since = now;
        e->product.name = p.id;
    }

    if (by == By::Fleet)
    {
        e->by = by;
    }

    e->name = p.name;
    e->product.repo = RepoRef::parse(g.repo);
    e->product.package = systemName;
    save();
    return e.get();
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
