#include "updraft/fleet/AuditPage.h"

#include "AuditFields.h"
#include "updraft/fleet/AuditEntry.h"
#include "updraft/fleet/AuditQuery.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Json;

Json AuditPage::toJson() const
{
    Json list = Json::Array{};

    for (const AuditEntry& e : entries)
    {
        list.push(e.toJson());
    }

    Json json;

    json.set("entries", std::move(list))
        .set("next", next)
        .set("first", first)
        .set("more", more)
        .set("source", "server")
        .set("verified", false);
    return keptDays > 0 ? json.set("kept_days", keptDays) : json;
}

std::optional<AuditPage> AuditPage::fromJson(const Json& j, std::string* why)
{
    AuditPage page;

    if (!j["entries"].isArray() || j["entries"].size() > std::size_t(AuditQuery::kMaxLimit))
    {
        return AuditFields::refuse<AuditPage>(why, "expected a list of at most 500 entries");
    }

    for (const Json& v : j["entries"].array())
    {
        auto entry = AuditEntry::fromJson(v, why);

        if (!entry)
        {
            return std::nullopt;
        }

        if (!page.entries.empty() && entry->id <= page.entries.back().id)
        {
            return AuditFields::refuse<AuditPage>(why, "entries must be in order");
        }

        page.entries.push_back(std::move(*entry));
    }

    const auto next = j["next"].integer();
    const auto first = j["first"].integer();

    if (!next || !first || *next < 0 || *first < 0 || *next > AuditFields::kMaxId)
    {
        return AuditFields::refuse<AuditPage>(why, "next and first must be entry numbers");
    }

    if (!page.entries.empty() && *next < page.entries.back().id)
    {
        return AuditFields::refuse<AuditPage>(why, "next must not go back");
    }

    page.next = *next;
    page.first = *first;
    page.more = j["more"].asBool();

    if (page.more && page.entries.empty())
    {
        return AuditFields::refuse<AuditPage>(why, "more must come with entries");
    }

    page.keptDays = int(std::clamp<std::int64_t>(j["kept_days"].asInt(), 0, 36500));
    return page;
}

} // namespace updraft::fleet
