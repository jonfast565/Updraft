#include "updraft/model/SystemRecord.h"

#include "updraft/model/SystemItem.h"
#include "updraft/model/SystemItems.h"
#include "updraft/model/SystemState.h"

namespace updraft
{

using base::Json;

bool SystemRecord::damaged(std::string_view text)
{
    if (text.empty())
    {
        return false;
    }

    const Json parsed = Json::parse(text).value_or(Json());

    return !parsed["entries"].isObject() || parse(text).all().size() != parsed["entries"].size();
}

SystemRecord SystemRecord::parse(std::string_view text)
{
    SystemRecord record;

    const Json parsed = Json::parse(text).value_or(Json());
    for (const auto& [id, e] : parsed["entries"].object())
    {
        if (!e.isObject() || id.empty() || id.size() > SystemItems::kMostId)
        {
            continue;
        }

        Entry one
        {
            e["wanted"],
            e["before"],
            e["ours"],
            e["set"].asBool(),
            e["trial"],
            { SystemState::of(e["state"].asString()).value_or(SystemState::Is::Unknown), e["why"].asString() },
            {},
            e["tried"].asInt()
        };

        for (const Json& t : e["changed_back"].array())
        {
            one.changedBack.push_back(t.asInt());
        }

        record.m_entries[id] = std::move(one);
    }

    return record;
}

std::string SystemRecord::dump() const
{
    if (m_entries.empty())
    {
        return {};
    }

    Json all = Json::Object{};

    for (const auto& [id, e] : m_entries)
    {
        Json times = Json::Array{};

        for (const std::int64_t t : e.changedBack)
        {
            times.push(t);
        }

        all.set(id, Json()
                        .set("wanted", e.wanted)
                        .set("before", e.before)
                        .set("ours", e.ours)
                        .set("set", e.set)
                        .set("trial", e.trial)
                        .set("state", SystemState::word(e.state.is))
                        .set("why", e.state.why)
                        .set("changed_back", times)
                        .set("tried", e.tried));
    }

    return Json().set("format", 1).set("entries", all).dump(1) + "\n";
}

SystemRecord::Entry* SystemRecord::find(const std::string& id)
{
    const auto it = m_entries.find(id);

    return it == m_entries.end() ? nullptr : &it->second;
}

const SystemRecord::Entry* SystemRecord::find(const std::string& id) const
{
    return const_cast<SystemRecord*>(this)->find(id);
}

SystemRecord::Entry& SystemRecord::begin(const SystemItem& item, const Json& before, std::int64_t now)
{
    const auto [it, fresh] = m_entries.try_emplace(item.id());
    Entry& entry = it->second;

    if (fresh)
    {
        entry.before = before;
    }

    entry.wanted = item.wanted();
    entry.set = false;
    entry.tried = now;
    return entry;
}

void SystemRecord::rename(const std::string& from, const std::string& to)
{
    auto node = m_entries.extract(from);

    if (node.empty() || m_entries.contains(to))
    {
        return;
    }

    node.key() = to;
    m_entries.insert(std::move(node));
}

bool SystemRecord::mayPutBack(const std::string& id, std::int64_t now)
{
    Entry* entry = find(id);

    if (!entry)
    {
        return true;
    }

    auto matches = [now](std::int64_t t)
    {
        return t > now || now - t >= kDay;
    };

    std::erase_if(entry->changedBack,
                  std::move(matches)); // a clock that was set back must not block it for ever

    if (int(entry->changedBack.size()) >= kFights && now >= entry->tried && now - entry->tried < kDay)
    {
        return false;
    }

    entry->changedBack.push_back(now);
    return true;
}

} // namespace updraft
